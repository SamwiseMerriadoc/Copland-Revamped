#!/bin/sh
# check_harness.sh ROOT: the network tests hold up on a bare system and beside another checkout.
#   1. san_run.sh runs the sanitizer pass with a compiler that links it, and skips it loudly with one that does not;
#   2. without cmp the notice checks say that cmp is missing, not that a file differs;
#   3. no Makefile of tests/net empties a fixed directory in /tmp;
#   4. every CI job of build-linux.yml installs the programs that the network builds and tests call.
set -u
root=${1:-.}
tmp=$(mktemp -d) || exit 1
trap 'rm -rf "$tmp"' EXIT
fail=0
bad() { echo "FAIL  $*"; fail=1; }

out=$(sh "$root/tests/net/san_run.sh" true echo ran) || bad "san_run.sh failed with a compiler that links"
[ "$out" = ran ] || bad "san_run.sh did not run the command: $out"
out=$(sh "$root/tests/net/san_run.sh" false echo ran) || bad "san_run.sh failed where the sanitizers are missing"
case $out in "SKIP (LOUD)"*) ;; *) bad "san_run.sh did not skip loudly: $out" ;; esac

mkdir "$tmp/bin"
for t in sh awk sed grep tr cat rm mkdir find sort diff head wc dirname; do
    p=$(command -v $t) && ln -s "$p" "$tmp/bin/$t"
done
for c in "check_shipping_pefs.sh --notices" "check_lwip_notice.sh --stored"; do
    if out=$(PATH="$tmp/bin" sh "$root/tests/net/wire/${c% *}" "${c#* }" "$root" 2>&1); then bad "$c passed without cmp"; fi
    case $out in *"cmp is not installed"*) ;; *) bad "$c without cmp: $out" ;; esac
done

if grep -n 'rm -rf /tmp/[A-Za-z0-9]' "$root"/tests/net/*/Makefile; then bad "a fixed /tmp directory is emptied"; fi

# The programs that the builds and tests of tests/net and source/copland/net call, beyond what every image has (sh, bash,
# coreutils, grep, sed, awk, findutils, unshare): cmake, cc (gcc; as, ld and nm come with it), make, python3 (lint,
# check_path_colon.sh, check_pascal_lengths.sh), cmp and diff (diffutils), patch (the patched lwIP copy: otmod.mk and
# patches.mk), the sanitizer libraries (with gcc on Ubuntu, packages of their own on Fedora) and, where PEFs are built,
# the PowerPC cross gcc and the m68k binutils. A new program goes in here and on the install lines of the jobs.
wf=$root/.github/workflows/build-linux.yml
needs() { # job, its packages
    job=$1; shift
    line=$(sed -n "/^  $job:/,/^  [A-Za-z0-9_-]*:\$/p" "$wf" | grep -E '(dnf|apt-get) install -y')
    for p; do case " $line " in *" $p "*) ;; *) bad "the $job job does not install $p" ;; esac; done
}
# diffutils is part of every Ubuntu system (Essential), patch is not
needs ubuntu-build cmake gcc g++ make python3 patch gcc-powerpc-linux-gnu binutils-m68k-linux-gnu
needs fedora-container-build cmake gcc gcc-c++ make python3 diffutils patch libasan libubsan
needs fedora-toolchain-eq cmake gcc gcc-c++ make python3 diffutils patch gcc-powerpc64-linux-gnu binutils-m68k-linux-gnu
for job in $(sed -n '/^jobs:/,$s/^  \([A-Za-z0-9_-]*\):$/\1/p' "$wf"); do
    case $job in ubuntu-build|fedora-container-build|fedora-toolchain-eq) ;; *) bad "the programs of the $job job are not checked" ;; esac
done

[ $fail -eq 0 ] && echo "PASS  the network test harness" || exit 1
