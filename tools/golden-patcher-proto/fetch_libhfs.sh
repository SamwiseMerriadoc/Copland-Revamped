#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# fetch_libhfs.sh — fetch and build GNU libhfs (hfsutils 3.2.6) for the Golden Patcher PROTOTYPE.
# On Linux the code comes from the distribution's own source package, with the distribution's fixes:
#   Fedora, RHEL:    dnf download --source
#   Ubuntu, Debian:  apt-get source
# Mac OS X and Windows (MSYS2) have no such package: there the script downloads the upstream archive
# (the same file, checked against the same SHA-256) and compiles libhfs directly.
# No root needed. Result: $DEPS/hfsutils-3.2.6/libhfs/libhfs.a
set -eu
DEPS=${1:?usage: fetch_libhfs.sh <deps-dir>}
TARBALL_SHA256=bc9d22d6d252b920ec9cdf18e00b7655a6189b3f34f42e58d5bb152957289840
HERE=$(cd "$(dirname "$0")" && pwd)
case $(uname -s) in
Darwin) SYS=mac ;;
MINGW* | MSYS* | CYGWIN*) SYS=win ;;
*) SYS=linux ;;
esac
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

sha256_check() { # <sha256> <file>
    if command -v sha256sum >/dev/null 2>&1; then
        echo "$1  $2" | sha256sum -c -
    else
        echo "$1  $2" | shasum -a 256 -c -
    fi
}

fetch_plain() {
    # the upstream archive as two public mirrors keep it; the SHA-256 check decides if it is the right file
    f=hfsutils-3.2.6.tar.gz
    if [ ! -f "$f" ] || ! sha256_check "$TARBALL_SHA256" "$f" >/dev/null 2>&1; then
        curl -fsSL --retry 3 -o "$f" https://deb.debian.org/debian/pool/main/h/hfsutils/hfsutils_3.2.6.orig.tar.gz ||
            curl -fsSL --retry 3 -o "$f" https://ftp.osuosl.org/pub/clfs/conglomeration/hfsutils/hfsutils-3.2.6.tar.gz
    fi
    sha256_check "$TARBALL_SHA256" "$f"
    tar xzf "$f"
}

build_plain() {
    # libhfs's configure script of 1998 fails with today's compilers unless a distribution has fixed
    # it. The library itself needs no fix: compile its twelve files directly, with the four settings
    # that script finds on a POSIX system and the script's own "-g -O2".
    cd hfsutils-3.2.6/libhfs
    printf '%s\n' '#define STDC_HEADERS 1' '#define HAVE_MKTIME 1' '#define HAVE_FCNTL_H 1' \
        '#define HAVE_UNISTD_H 1' >config.h
    if [ "$SYS" = win ]; then
        cp "$HERE/hfs_os_win.c" os.c # Windows: the patcher's own file-access layer for libhfs
        # libhfs.h declares errno itself, which Windows' C library does not allow: use its header
        sed 's/^extern int errno;$/#include <errno.h>/' libhfs.h >libhfs.h.new && mv libhfs.h.new libhfs.h
    else
        cp os/unix.c os.c
    fi
    for c in os data block low medium file btree node record volume hfs version; do
        ${CC:-cc} -g -O2 -DHAVE_CONFIG_H -I. -c "$c.c"
    done
    ${AR:-ar} rcs libhfs.a os.o data.o block.o low.o medium.o file.o btree.o node.o record.o volume.o hfs.o version.o
    cd ../..
}

if [ ! -f libhfs.stamp ]; then
    rm -rf hfsutils-3.2.6
    if [ "$SYS" != linux ]; then
        fetch_plain
        build_plain
    else
        if command -v dnf >/dev/null 2>&1; then
            fetch_rpm
        elif command -v apt-get >/dev/null 2>&1; then
            fetch_deb
        else
            echo "ERROR: on Linux this script knows Fedora, RHEL, Ubuntu and Debian (dnf or apt-get); neither was found" >&2
            exit 1
        fi
        # libhfs's old configure script takes no CFLAGS argument; it builds with its own "-g -O2"
        (cd hfsutils-3.2.6/libhfs && ./configure -q && make -s)
    fi
    touch libhfs.stamp
fi
ls -l "$DEPS/hfsutils-3.2.6/libhfs/libhfs.a"
