#!/bin/sh
# check_harness.sh ROOT: the network tests hold up on a bare system and beside another checkout.
#   1. san_run.sh runs the sanitizer pass with a compiler that links it, and skips it loudly with one that does not;
#   2. without cmp the notice checks say that cmp is missing, not that a file differs;
#   3. no Makefile of tests/net empties a fixed directory in /tmp;
#   4. the Fedora 40 job of CI installs what these tests need.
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

line=$(sed -n '/^  fedora-container-build:/,/^  fedora-toolchain-eq:/p' "$root/.github/workflows/build-linux.yml" | grep 'dnf install')
for p in diffutils libasan libubsan; do
    case " $line " in *" $p "*) ;; *) bad "the fedora-container-build job does not install $p" ;; esac
done

[ $fail -eq 0 ] && echo "PASS  the network test harness" || exit 1
