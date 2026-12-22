# SPDX-License-Identifier: GPL-2.0-or-later
# conda_macos.sh — the Intel Mac download's libraries, from the conda-forge environment of
# conda-osx-64.txt (sourced by package_macos.sh, POSIX sh). Homebrew has no prebuilt Intel GTK 4,
# and conda libraries name each other as @rpath/..., so they are copied and renamed here.
# Uses: c (the app's Contents), out, PP_CONDA (the environment), PP_PKGS (micromamba's packages).

tab=$(printf '\t')

# the libraries a file names (in an otool -L listing each is on a line that starts with a tab)
deps() { otool -L "$1" | sed -n "s/^$tab\(.*\) (compatibility version.*/\1/p"; }

app_files() {
    for f in "$c"/MacOS/* "$c"/Frameworks/* "$c"/Resources/lib/gio/modules/*.so; do
        if [ -f "$f" ]; then echo "${f#"$c"/}"; fi
    done
}

# copy every library the programs and the modules load into Frameworks, until nothing is missing,
# and make them all load from there
bundle_conda() {
    for f in "$c"/Resources/lib/gio/modules/*.so; do
        chmod u+w "$f"
        install_name_tool -id "@executable_path/../Resources/lib/gio/modules/$(basename "$f")" "$f"
    done
    new=1
    while [ "$new" = 1 ]; do
        new=0
        for f in "$c"/MacOS/* "$c"/Frameworks/* "$c"/Resources/lib/gio/modules/*.so; do
            [ -f "$f" ] || continue # Frameworks is empty on the first round
            for d in $(deps "$f"); do # conda's library names have no spaces
                case "$d" in
                    /usr/lib/* | /System/Library/* | @executable_path/*) continue ;;
                    @rpath/* | @loader_path/* | "$PP_CONDA"/lib/*) ;;
                    *) echo "unexpected library $d in $f"; exit 1 ;;
                esac
                b=${d##*/}
                if [ ! -f "$c/Frameworks/$b" ]; then
                    [ -f "$PP_CONDA/lib/$b" ] || { echo "$d (in $f) is not in $PP_CONDA/lib"; exit 1; }
                    cp -L "$PP_CONDA/lib/$b" "$c/Frameworks/$b"
                    chmod u+w "$c/Frameworks/$b"
                    install_name_tool -id "@executable_path/../Frameworks/$b" "$c/Frameworks/$b"
                    new=1
                fi
                install_name_tool -change "$d" "@executable_path/../Frameworks/$b" "$f"
            done
        done
    done
    # the search paths the files were linked with are not used any more
    app_files | while read -r rel; do
        otool -l "$c/$rel" | awk '$1=="cmd"{k=$2} k=="LC_RPATH" && $1=="path"{print $2}' |
            while read -r p; do install_name_tool -delete_rpath "$p" "$c/$rel"; done
    done
}

# fail unless every file is Intel code, names only the system's and the app's own libraries, and
# holds no load command that points into the conda folder; no library may be in the app twice
check_conda() {
    app_files > "$out/app_files.log"
    while read -r rel; do
        f="$c/$rel"
        lipo "$f" -verify_arch x86_64 || { echo "no x86_64 code in $rel"; exit 1; }
        if otool -l "$f" | grep -v ':$' | grep -F "$PP_CONDA"; then
            echo "$rel points into the conda folder (above)"; exit 1
        fi
        for d in $(deps "$f"); do
            case "$d" in
                /usr/lib/* | /System/Library/* | @executable_path/../Resources/lib/gio/modules/*) ;;
                @executable_path/../Frameworks/*)
                    [ -f "$c/Frameworks/${d##*/}" ] || { echo "$rel: $d is missing"; exit 1; } ;;
                *) echo "$rel: unexpected library $d"; exit 1 ;;
            esac
        done
    done < "$out/app_files.log"
    twice=$(for f in "$c"/Frameworks/*; do realpath "$PP_CONDA/lib/${f##*/}"; done | sort | uniq -d)
    [ -z "$twice" ] || { echo "in the app under two names: $twice"; exit 1; }
}

# write_sources_conda SOURCES.txt LICENCES-DIR: name, version, licence and source address of each
# library's package, from conda-meta and the package's info folder; its licence files are copied
write_sources_conda() {
    {
        echo "The libraries in Power Patcher.app/Contents/Frameworks and Contents/Resources/lib (GTK 4,"
        echo "GLib and what they use) are conda-forge's builds, changed only where they look for each"
        echo "other. Their versions, licences and sources, as the packages state them (ca-certificates:"
        echo "the list of trusted certificates in Contents/Resources/share/ca-certificates, used for the"
        echo "download); each package's licence files are in licenses/<package>:"
        echo
    } >> "$1"
    : > "$out/conda_packages.log"
    app_files | grep -v '^MacOS/' | while read -r rel; do
        case "$rel" in
            Frameworks/*) in_env="lib/${rel##*/}" ;;
            *) in_env=${rel#Resources/} ;;
        esac
        p=$(jq -r --arg f "$in_env" 'select(.files | index($f)) | "\(.name)-\(.version)-\(.build)"' \
                "$PP_CONDA"/conda-meta/*.json)
        [ -n "$p" ] || { echo "no conda package holds $in_env"; exit 1; }
        echo "$p"
    done >> "$out/conda_packages.log"
    jq -r 'select(.name == "ca-certificates") | "\(.name)-\(.version)-\(.build)"' \
        "$PP_CONDA"/conda-meta/*.json >> "$out/conda_packages.log"
    sort -u "$out/conda_packages.log" | while read -r p; do
        meta="$PP_CONDA/conda-meta/$p.json"
        # micromamba unpacks each package in a folder named after its address
        url=$(jq -r .url "$meta")
        url=${url%%#*}
        case "$url" in
            https://*.conda) ;;
            *) echo "$p: unexpected package address $url" >&2; exit 1 ;;
        esac
        folder=${url#https://}
        info="$PP_PKGS/https/${folder%.conda}/info"
        [ -d "$info" ] || { echo "$p: no info folder at $info" >&2; exit 1; }
        name=$(jq -r .name "$meta")
        licence=$(jq -r '.license // ""' "$meta")
        recipe="$info/recipe/rendered_recipe.yaml"
        [ -f "$recipe" ] || recipe="$info/recipe/meta.yaml"
        urls=$(awk -f package/source_urls.awk "$recipe" | grep -v 'conda\.anaconda\.org' | sort -u)
        [ -n "$licence" ] && [ -n "$urls" ] || { echo "$p: licence or source address not stated" >&2; exit 1; }
        echo "  $name $(jq -r .version "$meta")  $licence"
        echo "$urls" | sed 's/^/      /'
        echo "      package: $url"
        # the package's licence files; for the two known to carry none, the copy kept here, for
        # that version only
        texts="$info/licenses"
        if [ ! -d "$texts" ] || [ -z "$(ls "$texts")" ]; then
            texts="package/licenses_conda/$name-$(jq -r .version "$meta")"
            [ -d "$texts" ] || { echo "$p: no licence text, in the package or in $texts" >&2; exit 1; }
            echo "      (the package carries no licence file; the one in licenses/$name is the project's own copy)"
        fi
        mkdir -p "$2/$name"
        cp -Rp "$texts/." "$2/$name/"
    done >> "$1"
}
