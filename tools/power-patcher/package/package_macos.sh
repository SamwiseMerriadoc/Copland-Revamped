#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
#
# package_macos.sh OUT_DIR — the Mac OS X download: "Power Patcher.app" with the two programs, the
# three helper programs, and GTK 4, GLib and what they use from Homebrew inside the app
# (Contents/Frameworks), with GLib's TLS module and settings schemas (Contents/Resources; the
# program points GLib at them, gp_bundle_env()). The app is signed ad hoc only, not by Apple.
#
# Run in tools/power-patcher after `make` and `make gui`, with the helper programs beside
# them. Needs jq, and Homebrew's dylibbundler (arm64) or the conda-forge environment PP_CONDA
# with micromamba's package folder PP_PKGS and the MACOSX_DEPLOYMENT_TARGET the programs were built for
# (x86_64). Writes OUT_DIR/Power-Patcher-Mac-OS-X-<arch>.zip for
# the machine it runs on (arm64: Apple silicon; x86_64: Intel).
set -eu
out=$1
. ./package/common.sh
arch=$(uname -m)
case "$arch" in
    arm64) cpu="Apple silicon" tested= ;;
    x86_64) cpu="Intel" tested=';
tested on Mac OS X 15 only' ;; # GitHub builds and tries it there
    *) echo "unknown Mac architecture: $arch"; exit 1 ;;
esac
name=Power-Patcher-Mac-OS-X-$arch
top="$out/Power Patcher"
app="$top/Power Patcher.app"
c="$app/Contents"
# where the libraries come from
if [ "$arch" = x86_64 ]; then
    : "${PP_CONDA:?the conda-forge environment of package/conda-osx-64.txt}" "${PP_PKGS:?its packages}"
    prefix=$PP_CONDA
    . ./package/conda_macos.sh
else
    brew=$(brew --prefix)
    prefix=$brew
fi
rm -rf "$top" "$out/$name.zip"
mkdir -p "$c/MacOS" "$c/Frameworks" "$c/Resources/lib/gio/modules" "$c/Resources/share/glib-2.0/schemas"

for f in power-patcher power-patcher-cli goldenpatch enduserpatch mkcfmapp; do
    cp -p "$f" "$c/MacOS/"
done
cp -p "$prefix"/lib/gio/modules/*.so "$c/Resources/lib/gio/modules/"
if [ "$arch" = x86_64 ]; then # compiled here: conda's environment need not hold a compiled file
    "$PP_CONDA/bin/glib-compile-schemas" --targetdir="$c/Resources/share/glib-2.0/schemas" \
        "$PP_CONDA/share/glib-2.0/schemas"
    ca="$PP_CONDA/ssl/cacert.pem"
else
    cp -p "$brew"/share/glib-2.0/schemas/gschemas.compiled "$c/Resources/share/glib-2.0/schemas/"
    ca="$brew/etc/ca-certificates/cert.pem"
fi
# the trusted certificates for the HTTPS download: the TLS library (Homebrew's GnuTLS, conda's
# OpenSSL) reads its own list, which users do not have; the program loads this copy instead
# (Mozilla's list, MPL-2.0)
mkdir -p "$c/Resources/share/ca-certificates"
cp -p "$ca" "$c/Resources/share/ca-certificates/cacert.pem"

if [ "$arch" = x86_64 ]; then
    bundle_conda
    check_conda
else
    # copy every Homebrew library the programs and the modules load into Frameworks, and make them
    # load from there
    set --
    for f in "$c"/MacOS/* "$c"/Resources/lib/gio/modules/*.so; do
        if otool -L "$f" | tail -n +2 | grep -q "$brew"; then
            set -- "$@" -x "$f"
        fi
    done
    dylibbundler -of -b -cd -d "$c/Frameworks" -p @executable_path/../Frameworks/ "$@" > "$out/dylibbundler.log" 2>&1 ||
        { tail -30 "$out/dylibbundler.log"; exit 1; }
    if otool -L "$c"/MacOS/* "$c"/Frameworks/* "$c"/Resources/lib/gio/modules/*.so | grep "$brew"; then
        echo "a Homebrew path is left (above)"; exit 1
    fi
fi

. ./package/minos_macos.sh
: > "$out/minos.log"
for f in "$c"/MacOS/* "$c"/Frameworks/* "$c"/Resources/lib/gio/modules/*.so; do
    v=$(file_minos "$f" | highest)
    [ -n "$v" ] || { echo "no minimum system version found in $f"; exit 1; }
    echo "$v ${f#"$c"/}" >> "$out/minos.log"
done
minos=$(awk '{print $1}' "$out/minos.log" | highest)
if [ "$arch" = x86_64 ]; then # our programs must be built for the target the workflow read from the libraries
    target=${MACOSX_DEPLOYMENT_TARGET:?the oldest system the programs are built for}
    for f in "$c"/MacOS/*; do
        v=$(file_minos "$f" | highest)
        [ "$(printf '%s\n%s\n' "$v" "$target" | highest)" = "$target" ] ||
            { echo "${f##*/} asks for Mac OS X $v, newer than the target $target"; exit 1; }
    done
fi
cat > "$c/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>Power Patcher</string>
  <key>CFBundleDisplayName</key><string>Power Patcher</string>
  <key>CFBundleIdentifier</key><string>io.github.samwisemerriadoc.copland.goldenpatcher</string>
  <key>CFBundleExecutable</key><string>power-patcher</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>$(sed -n 's/^#define GP_VERSION "\(.*\)"$/\1/p' gp_core.c)</string>
  <key>LSMinimumSystemVersion</key><string>$minos</string>
  <key>NSHighResolutionCapable</key><true/>
</dict>
</plist>
EOF
# the plist must not promise an older system than a file in the app needs
plist=$(plutil -extract LSMinimumSystemVersion raw "$c/Info.plist")
[ "$(printf '%s\n%s\n' "$plist" "$minos" | highest)" = "$plist" ] ||
    { echo "Info.plist says Mac OS X $plist, the app needs $minos (see minos.log)"; exit 1; }

# ad-hoc signatures (Apple silicon runs nothing unsigned): inside first, then the app. codesign
# signs the main program (CFBundleExecutable) together with the app, and only once everything
# beside it is signed; on Intel, unlike Apple silicon, the linker has signed nothing already.
: > "$out/codesign.log"
sign() { codesign --force --sign - "$1" 2>> "$out/codesign.log" || { tail -5 "$out/codesign.log"; exit 1; }; }
for f in "$c"/Frameworks/* "$c"/Resources/lib/gio/modules/*.so "$c"/MacOS/*; do
    [ "$f" = "$c/MacOS/power-patcher" ] || sign "$f"
done
sign "$app"
codesign --verify --deep --strict "$app"
if [ "$arch" = x86_64 ]; then # install_name_tool broke the signatures: each file must verify again
    # "+", not ";": find then fails when codesign does
    find "$c/Frameworks" "$c/Resources/lib" "$c/MacOS" -type f -exec codesign --verify --strict {} +
fi

# what each library is and where its source is: the Homebrew formula it came from
write_sources_head "$top/SOURCES.txt"
if [ "$arch" = x86_64 ]; then
    write_sources_conda "$top/SOURCES.txt" "$top/licenses"
else
    # each library's keg is the one it was copied from: the Cellar file with the same LC_UUID
    # (neither install_name_tool nor codesign changes it)
    uuid() { otool -l "$1" | awk '$1=="cmd"{c=$2} c=="LC_UUID" && $1=="uuid"{print $2}'; }
    : > "$out/kegs.log"
    for f in "$c"/Frameworks/* "$c"/Resources/lib/gio/modules/*.so; do
        id=$(uuid "$f")
        keg=
        for orig in $(find "$brew/Cellar" -name "${f##*/}"); do
            if [ -n "$id" ] && [ "$(uuid "$orig")" = "$id" ]; then
                keg=$(echo "$orig" | sed "s#^\($brew/Cellar/[^/]*/[^/]*\)/.*#\1#")
                break
            fi
        done
        [ -n "$keg" ] || { echo "no Homebrew keg holds the library ${f##*/}"; exit 1; }
        echo "$keg" >> "$out/kegs.log"
    done
    # the licence texts of keg $1: at its top, and in a LICENSES folder there
    keg_texts() {
        find -L "$1" -maxdepth 1 -type f \( -iname 'COPYING*' -o -iname 'LICENSE*' -o -iname 'LICENCE*' \
            -o -iname 'COPYRIGHT*' -o -iname 'NOTICE*' \)
        if [ -d "$1/LICENSES" ]; then find -L "$1/LICENSES" -type f; fi
    }
    # each keg's texts go to licenses/<formula>/. For a keg with none, the project's copy in
    # package/licenses_brew/<formula>/ is used while brew states the licence written beside it
    # (license_expression). Every keg is checked before the script stops.
    : > "$out/own_licences.log"
    missing=
    for keg in $(sort -u "$out/kegs.log"); do
        formula=${keg%/*}
        formula=${formula##*/}
        dest=$top/licenses/$formula
        if [ -n "$(keg_texts "$keg")" ]; then
            keg_texts "$keg" | while IFS= read -r t; do
                into=$dest
                case "$t" in "$keg"/LICENSES/*) into=$dest/${t#"$keg"/}; into=${into%/*} ;; esac
                mkdir -p "$into"
                cp -L "$t" "$into/"
            done
            for t in $(find -L "$keg" -maxdepth 1 -type f -iname 'AUTHORS*'); do
                cp -L "$t" "$dest/"
            done
            continue
        fi
        own=package/licenses_brew/$formula
        info=$(brew info --json=v2 "$formula")
        expression=$(echo "$info" | jq -r '.formulae[0].license // ""')
        if [ -f "$own/license_expression" ] && [ "$expression" = "$(cat "$own/license_expression")" ]; then
            mkdir -p "$dest"
            cp "$own/COPYING" "$dest/"
            echo "$formula" >> "$out/own_licences.log"
        else
            missing=yes
            echo "no licence text for $formula ${keg##*/} ($keg); brew states: ${expression:-no licence}"
            echo "  at its top: $(ls -A "$keg" | tr '\n' ' ')"
            echo "  licence-named, deeper:"
            find "$keg" -mindepth 2 -maxdepth 4 \( -iname 'COPYING*' -o -iname 'LICENSE*' -o -iname 'LICENCE*' \
                -o -iname 'COPYRIGHT*' -o -iname 'NOTICE*' \) | sed "s#^$keg/#    #"
        fi
    done
    [ -z "$missing" ] || { echo "no licence text for the formulae listed above"; exit 1; }
    # ca-certificates is no library, and its keg may hold no text: then its terms are named
    mkdir -p "$top/licenses/ca-certificates"
    for t in $(find "$brew/opt/ca-certificates/." -maxdepth 1 \( -iname 'COPYING*' -o -iname 'LICENSE*' \
            -o -iname 'LICENCE*' \)); do
        cp -RL "$t" "$top/licenses/ca-certificates/"
    done
    [ -n "$(ls "$top/licenses/ca-certificates")" ] || cat > "$top/licenses/ca-certificates/TERMS.txt" <<EOF
The list of trusted certificates in Power Patcher.app (Contents/Resources/share/ca-certificates/
cacert.pem) is Mozilla's CA certificate list, under the Mozilla Public License 2.0:
https://mozilla.org/MPL/2.0/
Where it comes from: SOURCES.txt.
EOF
    {
        echo "The libraries in Power Patcher.app/Contents/Frameworks and Contents/Resources/lib (GTK 4,"
        echo "GLib and what they use) are Homebrew's builds, unchanged except where they look for each"
        echo "other. Each formula's licence files are in licenses/<formula> (ca-certificates, the list of"
        echo "trusted certificates in Contents/Resources/share/ca-certificates, Mozilla's, used for the"
        echo "download: MPL-2.0). Their source, as Homebrew builds it:"
        echo
        while read -r formula; do
            echo "($formula's keg carries no licence file; the one in licenses/$formula is the project's own copy)"
        done < "$out/own_licences.log"
        { sed "s#^$brew/Cellar/\([^/]*\)/.*#\1#" "$out/kegs.log" | sort -u; echo ca-certificates; } |
        while read -r formula; do
            info=$(brew info --json=v2 "$formula")
            echo "$info" | jq -er '.formulae[0] |
                "  \(.name) \(.versions.stable)  \(.license // "licence not stated")\n      \(.urls.stable.url)"'
        done
    } >> "$top/SOURCES.txt"
fi

cp -p COPYING "$top/COPYING.txt"
write_readme "$top/README.txt" "Mac OS X ($minos or later, $cpu$tested): open Power Patcher.app. It is not signed
by Apple, so the first time Mac OS X will not open it: open System Settings > Privacy &
Security and choose \"Open Anyway\" beside its name, then open it again. The command-line
form is Power Patcher.app/Contents/MacOS/power-patcher-cli."

(cd "$out" && ditto -c -k --sequesterRsrc --keepParent "Power Patcher" "$name.zip")
echo "$out/$name.zip: $(ls "$c/Frameworks" | wc -l | tr -d ' ') libraries, Mac OS X $minos or later, $(du -sh "$top" | cut -f1) unpacked, $(du -h "$out/$name.zip" | cut -f1) zipped"
