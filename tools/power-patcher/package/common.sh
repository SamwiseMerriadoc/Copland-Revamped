# SPDX-License-Identifier: GPL-2.0-or-later
# common.sh — shared by the three packaging scripts (sourced, POSIX sh).
#
# A download holds the Power Patcher, its three helper programs and, on Windows and Mac OS X, the
# libraries they need; never any Apple or Copland file: the user gives the program their own
# "Copland D11E4.sit" and ROM. Each download carries this README, the GPL (COPYING) and
# SOURCES.txt, which says where the source of everything in it is.

REPO_URL=https://github.com/SamwiseMerriadoc/Copland-Revamped
HFSUTILS_SHA256=bc9d22d6d252b920ec9cdf18e00b7655a6189b3f34f42e58d5bb152957289840

# write_readme FILE SYSTEM-NOTES: the user's README for one system
write_readme() {
    cat > "$1" <<EOF
Power Patcher (prototype, version $(sed -n 's/^#define GP_VERSION "\(.*\)"$/\1/p' gp_core.c))
=================================

Makes a Copland start-up disk for your Macintosh, or for an emulator, from your own copy of the
Copland D11E4 release. It contains no Apple or Copland files: you need your own
"Copland D11E4.sit" (the original archive) and your Macintosh's ROM.

Open the program, choose your files, your Macintosh and its memory, and press Build Disk. When it
needs them, the program downloads the project's patch files and documentation from GitHub
($REPO_URL); it connects at no other time.

$2

This is a prototype: on Windows and Mac OS X it has not yet built a disk on a real computer of
that kind (the project checked those builds under Wine and on GitHub's machines).

Project: $REPO_URL
Licence: GPL-2.0-or-later (see COPYING); where the source of every part is: SOURCES.txt.
EOF
}

# write_sources_head FILE: the part of SOURCES.txt every system shares
write_sources_head() {
    commit=$(git rev-parse HEAD 2>/dev/null || echo "${GITHUB_SHA:-unknown}")
    cat > "$1" <<EOF
Where the source of this download is
====================================

The Power Patcher and its helper programs (goldenpatch, enduserpatch, mkcfmapp):
  $REPO_URL, commit $commit
  (the patcher: tools/power-patcher, GPL-2.0-or-later; the helpers: tools/host, MIT).

libhfs, built into the patcher: hfsutils 3.2.6 (GPL-2.0-or-later), the upstream archive
  hfsutils-3.2.6.tar.gz, SHA-256 $HFSUTILS_SHA256,
  attached to the project's release on GitHub beside this download.

The StuffIt reader (gp_sit.c) holds format constants from The Unarchiver's XADMaster
  (XADStuffIt13Handle.m, LGPL-2.1-or-later): https://github.com/MacPaw/XADMaster

EOF
}
