#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
#
# package_linux.sh OUT_DIR — the Linux download: the two programs and the three helper programs.
# GTK 4 (4.10 or later, for its file dialogs) and glib-networking come from the user's system;
# desktop installations of Fedora and Ubuntu have them. Built on an older system than the users'
# (GitHub's Ubuntu 24.04), so it runs on the newer ones.
#
# Run in tools/golden-patcher-proto after `make` and `make gui`, with the helper programs beside
# them. Writes OUT_DIR/Golden-Patcher-Linux-x86_64.tar.gz.
set -eu
out=$1
. ./package/common.sh
name=Golden-Patcher-Linux-x86_64
d=$out/$name
rm -rf "$d" "$out/$name.tar.gz"
mkdir -p "$d"
for f in golden-patcher golden-patcher-cli goldenpatch enduserpatch mkcfmapp; do
    cp -p "$f" "$d/"
    strip "$d/$f"
done

# the newest C library version any of them asks for, and the GTK it was built with
glibc=$(for f in "$d"/*; do objdump -T "$f"; done | sed -n 's/.*GLIBC_\([0-9.]*\).*/\1/p' | sort -t. -k1,1n -k2,2n | tail -1)
gtk=$(pkg-config --modversion gtk4)

write_sources_head "$d/SOURCES.txt"
echo "GTK 4, GLib and the other libraries come from your own system; this download holds none." >> "$d/SOURCES.txt"
cp -p COPYING "$d/COPYING"
write_readme "$d/README.txt" "Linux (x86_64; C library glibc $glibc or later, GTK 4.10 or later): run ./golden-patcher
in this folder. It needs GTK 4 and glib-networking from your system: Fedora 40 and later and
Ubuntu 24.04 and later have them on the desktop (if not: Fedora \"sudo dnf install gtk4
glib-networking\", Ubuntu \"sudo apt install libgtk-4-1 glib-networking\"). golden-patcher-cli
is the same program for the command line. (Built with GTK $gtk.)"

tar -C "$out" -czf "$out/$name.tar.gz" "$name"
echo "$out/$name.tar.gz: glibc $glibc or later, built with GTK $gtk, $(du -sh "$d" | cut -f1) unpacked, $(du -h "$out/$name.tar.gz" | cut -f1) packed"
