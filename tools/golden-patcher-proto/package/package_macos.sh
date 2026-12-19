#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
#
# package_macos.sh OUT_DIR — the Mac OS X download: "Golden Patcher.app" with the two programs, the
# three helper programs, and GTK 4, GLib and what they use from Homebrew inside the app
# (Contents/Frameworks), with GLib's TLS module and settings schemas (Contents/Resources; the
# program points GLib at them, gp_bundle_env()). The app is signed ad hoc only, not by Apple.
#
# Run in tools/golden-patcher-proto after `make` and `make gui`, with the helper programs beside
# them. Needs Homebrew's dylibbundler and jq. Writes OUT_DIR/Golden-Patcher-Mac-OS-X-arm64.zip.
set -eu
out=$1
. ./package/common.sh
name=Golden-Patcher-Mac-OS-X-arm64
top="$out/Golden Patcher"
app="$top/Golden Patcher.app"
c="$app/Contents"
brew=$(brew --prefix)
rm -rf "$top" "$out/$name.zip"
mkdir -p "$c/MacOS" "$c/Frameworks" "$c/Resources/lib/gio/modules" "$c/Resources/share/glib-2.0/schemas"

for f in golden-patcher golden-patcher-cli goldenpatch enduserpatch mkcfmapp; do
    cp -p "$f" "$c/MacOS/"
done
cp -p "$brew"/lib/gio/modules/*.so "$c/Resources/lib/gio/modules/"
cp -p "$brew"/share/glib-2.0/schemas/gschemas.compiled "$c/Resources/share/glib-2.0/schemas/"
# the trusted certificates for the HTTPS download: Homebrew's GnuTLS reads Homebrew's own list,
# which users do not have; the program loads this copy instead (Mozilla's list, MPL-2.0)
mkdir -p "$c/Resources/share/ca-certificates"
cp -p "$brew/etc/ca-certificates/cert.pem" "$c/Resources/share/ca-certificates/cacert.pem"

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

# the oldest Mac OS X the libraries run on (their build target)
minos=$(for f in "$c"/MacOS/* "$c"/Frameworks/* "$c"/Resources/lib/gio/modules/*.so; do
            otool -l "$f" | awk '/LC_BUILD_VERSION/{b=1} b && $1=="minos"{print $2; b=0}'
        done | sort -t. -k1,1n -k2,2n | tail -1)
cat > "$c/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>Golden Patcher</string>
  <key>CFBundleDisplayName</key><string>Golden Patcher</string>
  <key>CFBundleIdentifier</key><string>io.github.samwisemerriadoc.copland.goldenpatcher</string>
  <key>CFBundleExecutable</key><string>golden-patcher</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>$(sed -n 's/^#define GP_VERSION "\(.*\)"$/\1/p' gp_core.c)</string>
  <key>LSMinimumSystemVersion</key><string>$minos</string>
  <key>NSHighResolutionCapable</key><true/>
</dict>
</plist>
EOF

# ad-hoc signatures (Apple silicon runs nothing unsigned): libraries first, then the app
find "$c/Frameworks" "$c/Resources/lib" -type f -exec codesign --force --sign - {} \; 2> "$out/codesign.log"
for f in "$c"/MacOS/*; do codesign --force --sign - "$f" 2>> "$out/codesign.log"; done
codesign --force --sign - "$app" 2>> "$out/codesign.log"
codesign --verify --deep --strict "$app"

# what each library is and where its source is: the Homebrew formula it came from
write_sources_head "$top/SOURCES.txt"
{
    echo "The libraries in Golden Patcher.app/Contents/Frameworks and Contents/Resources/lib (GTK 4,"
    echo "GLib and what they use) are Homebrew's builds, unchanged except where they look for each"
    echo "other. Their source, as Homebrew builds it (ca-certificates: the list of trusted"
    echo "certificates in Contents/Resources/share/ca-certificates, Mozilla's, used for the download):"
    echo
    for f in "$c"/Frameworks/* "$c"/Resources/lib/gio/modules/*.so; do
        base=$(basename "$f")
        orig=$(find "$brew/Cellar" -name "$base" 2>/dev/null | head -1)
        [ -n "$orig" ] && echo "$orig" | sed "s#^$brew/Cellar/\([^/]*\)/.*#\1#"
    done | { sort -u; echo ca-certificates; } | while read -r formula; do
        brew info --json=v2 "$formula" | jq -r '.formulae[0] |
            "  \(.name) \(.versions.stable)  \(.license // "licence not stated")\n      \(.urls.stable.url)"'
    done
} >> "$top/SOURCES.txt"

cp -p COPYING "$top/COPYING.txt"
write_readme "$top/README.txt" "Mac OS X ($minos or later, Apple silicon): open Golden Patcher.app. It is not signed
by Apple, so the first time Mac OS X will not open it: open System Settings > Privacy &
Security and choose \"Open Anyway\" beside its name, then open it again. The command-line
form is Golden Patcher.app/Contents/MacOS/golden-patcher-cli."

(cd "$out" && ditto -c -k --sequesterRsrc --keepParent "Golden Patcher" "$name.zip")
echo "$out/$name.zip: $(ls "$c/Frameworks" | wc -l | tr -d ' ') libraries, Mac OS X $minos or later, $(du -sh "$top" | cut -f1) unpacked, $(du -h "$out/$name.zip" | cut -f1) zipped"
