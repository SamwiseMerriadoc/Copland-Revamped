#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
#
# package_windows.sh OUT_DIR — the Windows download: one folder with the two programs, the three
# helper programs, GLib's TLS module (for the HTTPS download) and every DLL they load, taken from
# MSYS2's UCRT64 packages, so nothing else needs to be installed. GLib finds lib\gio\modules and
# share\ beside its own DLLs.
#
# Run in an MSYS2 UCRT64 shell, in tools/golden-patcher-proto, after `make CC=gcc`,
# `make CC=gcc gui` and with the helper programs beside them. Needs ntldd and zip
# (pacman: mingw-w64-ucrt-x86_64-ntldd, zip). Writes OUT_DIR/Golden-Patcher-Windows-x64.zip.
set -eu
out=$1
. ./package/common.sh
name=Golden-Patcher-Windows-x64
d=$out/$name
rm -rf "$d" "$out/$name.zip"
mkdir -p "$d/lib/gio/modules" "$d/share/glib-2.0/schemas" "$d/licenses"

for f in golden-patcher.exe golden-patcher-cli.exe goldenpatch.exe enduserpatch.exe mkcfmapp.exe; do
    cp -p "$f" "$d/"
done
cp -p /ucrt64/lib/gio/modules/*.dll "$d/lib/gio/modules/"
cp -p /ucrt64/share/glib-2.0/schemas/gschemas.compiled "$d/share/glib-2.0/schemas/"

# every DLL from UCRT64 that the programs and the TLS module load, the whole chain (ntldd -R)
for f in "$d"/*.exe "$d"/lib/gio/modules/*.dll; do
    ntldd -R "$f"
done | tr '\\' '/' | sed -n 's#^.* => \(.*/ucrt64/bin/[^ ]*\.dll\) .*$#\1#p' | sort -u > "$out/dlls.txt"
while read -r w; do
    cp -p "$(cygpath -u "$w")" "$d/"
done < "$out/dlls.txt"

# what each library is and where its source is: the MSYS2 package that installed it
{
    for f in "$d"/*.dll "$d"/lib/gio/modules/*.dll; do
        base=$(basename "$f")
        src=/ucrt64/bin/$base
        [ -f "$src" ] || src=/ucrt64/lib/gio/modules/$base
        pacman -Qqo "$src"
    done
} | sort -u > "$out/packages.txt"

write_sources_head "$d/SOURCES.txt"
{
    echo "The libraries in this folder (GTK 4, GLib and what they use) are MSYS2's UCRT64 packages,"
    echo "unchanged. MSYS2 keeps the source of each version at https://repo.msys2.org/mingw/sources/"
    echo "and its build recipes at https://github.com/msys2/MINGW-packages. Each package's licence"
    echo "files are in licenses\\<package>."
    echo
    while read -r p; do
        pacman -Qi "$p" | awk -v p="$p" '
            /^Version/  {v = $3}
            /^Licenses/ {sub(/^Licenses *: */, ""); l = $0}
            /^URL/      {u = $3}
            END         {printf "  %-48s %-16s %s\n                                                   %s\n", p, v, l, u}'
        if [ -d "/ucrt64/share/licenses/${p#mingw-w64-ucrt-x86_64-}" ]; then
            cp -rp "/ucrt64/share/licenses/${p#mingw-w64-ucrt-x86_64-}" "$d/licenses/"
        fi
    done < "$out/packages.txt"
} >> "$d/SOURCES.txt"

cp -p COPYING "$d/COPYING.txt"
write_readme "$d/README.txt" "Windows (64-bit, Windows 10 or later): open golden-patcher.exe in this folder; keep
the folder together. The program is not signed, so Windows may say it is from an unknown
publisher: choose \"More info\", then \"Run anyway\". golden-patcher-cli.exe is the same
program for the command line."
# Windows line endings for the text files, so Notepad shows them as written
for f in "$d/README.txt" "$d/SOURCES.txt" "$d/COPYING.txt"; do
    sed -i 's/$/\r/' "$f"
done

(cd "$out" && zip -q -r -9 "$name.zip" "$name")
echo "$out/$name.zip: $(wc -l < "$out/dlls.txt") DLLs from $(wc -l < "$out/packages.txt") packages, $(du -sh "$d" | cut -f1) unpacked, $(du -h "$out/$name.zip" | cut -f1) zipped"
