#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# fetch_libhfs.sh — fetch and build GNU libhfs (hfsutils 3.2.6) for the Golden Patcher PROTOTYPE.
# The code comes from the distribution's own source package, with the distribution's fixes:
#   Fedora, RHEL:    dnf download --source
#   Ubuntu, Debian:  apt-get source
# No root needed. Result: $DEPS/hfsutils-3.2.6/libhfs/libhfs.a
set -eu
DEPS=${1:?usage: fetch_libhfs.sh <deps-dir>}
TARBALL_SHA256=bc9d22d6d252b920ec9cdf18e00b7655a6189b3f34f42e58d5bb152957289840
mkdir -p "$DEPS"
DEPS=$(cd "$DEPS" && pwd)
cd "$DEPS"

fetch_rpm() {
    ls hfsutils-*.src.rpm >/dev/null 2>&1 || dnf download --source hfsutils
    rm -rf srpm
    mkdir srpm
    (cd srpm && rpm2cpio ../hfsutils-*.src.rpm | cpio -idm --quiet)
    echo "$TARBALL_SHA256  srpm/hfsutils-3.2.6.tar.gz" | sha256sum -c -
    tar xzf srpm/hfsutils-3.2.6.tar.gz
    # Fedora's C99/errno/largefile fixes (the Tcl patches are not needed for libhfs)
    for p in errno largefile configure-c99 include-c99; do
        (cd hfsutils-3.2.6 && patch -p1 -s < "../srpm/hfsutils-3.2.6-$p.patch")
    done
}

fetch_deb() {
    # Source packages are switched off in a fresh system's package sources, and switching them on
    # needs root. Instead, apt gets a private copy of the system's sources with source packages
    # switched on, and private state folders. It checks the archive's signatures as it always does.
    apt=$DEPS/apt
    rm -rf "$apt"
    mkdir -p "$apt/parts" "$apt/lists/partial" "$apt/cache/archives/partial"
    for f in /etc/apt/sources.list.d/*.sources; do # deb822 files (Ubuntu 24.04 and later, Debian 12 and later)
        [ -f "$f" ] && sed 's/^Types:.*/Types: deb-src/' "$f" >"$apt/parts/$(basename "$f")"
    done
    : >"$apt/sources.list"
    for f in /etc/apt/sources.list /etc/apt/sources.list.d/*.list; do # one-line files
        [ -f "$f" ] && sed -n 's/^deb[[:space:]]/deb-src /p' "$f" >>"$apt/sources.list"
    done
    set -- -o "Dir::Etc::sourcelist=$apt/sources.list" -o "Dir::Etc::sourceparts=$apt/parts" \
        -o "Dir::State::lists=$apt/lists" -o "Dir::Cache=$apt/cache" -o Debug::NoLocking=1
    apt-get "$@" -q update ||
        echo "note: a package source gave no source list; going on with the others" >&2
    command -v dpkg-source >/dev/null 2>&1 || {
        echo "ERROR: dpkg-source is missing (install the package dpkg-dev, or build-essential)" >&2
        exit 1
    }
    rm -f hfsutils_*.dsc hfsutils_*.tar.* # one source package only, the one apt fetches now
    apt-get "$@" -q source hfsutils # downloads, checks and unpacks it, the distribution's fixes applied
    echo "$TARBALL_SHA256  $(ls hfsutils_3.2.6.orig.tar.*)" | sha256sum -c -
}

if [ ! -f libhfs.stamp ]; then
    rm -rf hfsutils-3.2.6
    if command -v dnf >/dev/null 2>&1; then
        fetch_rpm
    elif command -v apt-get >/dev/null 2>&1; then
        fetch_deb
    else
        echo "ERROR: this script knows Fedora, RHEL, Ubuntu and Debian (dnf or apt-get); neither was found" >&2
        exit 1
    fi
    # libhfs's old configure script takes no CFLAGS argument; it builds with its own "-g -O2"
    (cd hfsutils-3.2.6/libhfs && ./configure -q && make -s)
    touch libhfs.stamp
fi
ls -l "$DEPS/hfsutils-3.2.6/libhfs/libhfs.a"
