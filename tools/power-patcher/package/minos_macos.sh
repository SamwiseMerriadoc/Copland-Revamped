# SPDX-License-Identifier: GPL-2.0-or-later
# minos_macos.sh — sourced by package_macos.sh and, on Intel, by the workflow (POSIX sh)

# the oldest Mac OS X each file runs on (its build target): LC_BUILD_VERSION, or in a file built
# for an older system LC_VERSION_MIN_MACOSX
file_minos() {
    otool -l "$1" | awk '$1=="cmd"{c=$2}
        c=="LC_BUILD_VERSION" && $1=="minos"{print $2}
        c=="LC_VERSION_MIN_MACOSX" && $1=="version"{print $2}'
}
highest() { sort -t. -k1,1n -k2,2n | tail -1; }
