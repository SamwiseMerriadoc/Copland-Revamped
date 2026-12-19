#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-or-later
# fetch_libhfs.sh — fetch and build GNU libhfs (hfsutils 3.2.6) for the Golden Patcher PROTOTYPE.
# Fedora only (uses `dnf download --source`); no root needed. Result: $DEPS/hfsutils-3.2.6/libhfs/libhfs.a
set -eu
DEPS=${1:?usage: fetch_libhfs.sh <deps-dir>}
TARBALL_SHA256=bc9d22d6d252b920ec9cdf18e00b7655a6189b3f34f42e58d5bb152957289840
mkdir -p "$DEPS"
cd "$DEPS"
if [ ! -f libhfs.stamp ]; then
    ls hfsutils-*.src.rpm >/dev/null 2>&1 || dnf download --source hfsutils
    rm -rf srpm hfsutils-3.2.6
    mkdir srpm
    (cd srpm && rpm2cpio ../hfsutils-*.src.rpm | cpio -idm --quiet)
    echo "$TARBALL_SHA256  srpm/hfsutils-3.2.6.tar.gz" | sha256sum -c -
    tar xzf srpm/hfsutils-3.2.6.tar.gz
    # Fedora's C99/errno/largefile fixes (the Tcl patches are not needed for libhfs)
    for p in errno largefile configure-c99 include-c99; do
        (cd hfsutils-3.2.6 && patch -p1 -s < "../srpm/hfsutils-3.2.6-$p.patch")
    done
    (cd hfsutils-3.2.6/libhfs && ./configure -q CFLAGS="-O2 -fPIC" && make -s)
    touch libhfs.stamp
fi
ls -l "$DEPS/hfsutils-3.2.6/libhfs/libhfs.a"
