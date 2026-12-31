#!/bin/bash
# run_check.sh -- build every patch test against (a) the pristine lwIP tree, (b) the patched copy and
# (c) the patched copy WITHOUT the patch the test belongs to, run them under ASan+UBSan, print a table.
# Called by `make patch-check` from tests/net/lwip_host. Needs no network.
#   LOO=0 make patch-check     skips column (c)
cd "$(dirname "$0")/.." || exit 2
LOO=${LOO:-1}
R=build/ptres
rm -rf "$R"; mkdir -p "$R"
MK="make --no-print-directory -s SAN=1"
TS_TEST=t0009_tcp_timestamp_byteorder
TESTS=$(cd patch_tests && ls t[0-9]*.c | sed 's/\.c$//' | sort)

echo "== building and running: unpatched"
$MK PATCHED=0 pt-run PT_OUT=$R/unpatched || exit 2
$MK PATCHED=0 TS=1 pt-run PT_OUT=$R/unpatched || exit 2
echo "== building and running: patched (all patches)"
$MK PATCHED=1 pt-run PT_OUT=$R/patched || exit 2
$MK PATCHED=1 TS=1 pt-run PT_OUT=$R/patched || exit 2
if [ "$LOO" = 1 ]; then
  for t in $TESTS; do
    n=${t#t}; n=${n%%_*}
    ts=0; [ "$t" = "$TS_TEST" ] && ts=1
    echo "== patched without $n: $t"
    skip=$n; [ "$n" = 0104 ] && skip="0104 0107"    # 0107 builds on 0104's tcp_rst_common(); it cannot be applied without it
    $MK PATCHED=1 PATCH_SKIP="$skip" TS=$ts PT_LIST=$t pt-run PT_OUT=$R/minus_$n || exit 2
  done
fi
echo "== big-endian PowerPC (qemu-ppc-static), timestamp test"
make --no-print-directory -s PATCHED=0 TS=1 be-pt PT_OUT=$R/be_unpatched >/dev/null 2>&1 || echo "  (be-pt unpatched build failed)"
make --no-print-directory -s PATCHED=1 TS=1 be-pt PT_OUT=$R/be_patched   >/dev/null 2>&1 || echo "  (be-pt patched build failed)"

# result word for one run
word() {   # dir test
  local rc f="$1/$2.rc"
  [ -f "$f" ] || { echo "-"; return; }
  rc=$(cat "$f")
  case $rc in
    0) echo "PASS" ;;
    1) echo "FAIL(check)" ;;
    3) echo "n/a" ;;
    77) if grep -q AddressSanitizer "$1/$2.log"; then echo "FAIL(ASan)"; else echo "FAIL(UBSan)"; fi ;;
    134|99) echo "FAIL(assert)" ;;
    *) echo "FAIL(rc=$rc)" ;;
  esac
}
why() {    # dir test : short reason
  local f="$1/$2.log" l
  [ -f "$f" ] || return
  l=$(grep -m1 -o 'AddressSanitizer: [a-z-]*\|lwIP assertion "[^"]*"\|runtime error: [^:]*\|FAIL  *[^(]*' "$f")
  echo "$l"
}
bad=0
printf '\n%-6s %-34s %-14s %-14s %-16s\n' patch test unpatched patched "patched-minus-it"
printf '%-6s %-34s %-14s %-14s %-16s\n' ------ ---------------------------------- -------------- -------------- ----------------
for t in $TESTS; do
  n=${t#t}; n=${n%%_*}
  u=$(word $R/unpatched $t); p=$(word $R/patched $t); m=$(word $R/minus_$n $t)
  printf '%-6s %-34s %-14s %-14s %-16s\n' "$n" "${t#t[0-9][0-9][0-9][0-9]_}" "$u" "$p" "$m"
  [ "$p" = PASS ] || [ "$p" = n/a ] || bad=1
  # The unpatched tree and the leave-one-out run must show the bug: a test that does not fail there proves nothing.
  # Named exceptions (and only these):
  #   0009: the little-endian host cannot see the byte-order bug (n/a); its big-endian run below must fail unpatched.
  #   0011: passes unpatched BY DESIGN (2.2.1's memset hides the bug); it fails in the leave-one-out run (0012 without 0011).
  case "$n" in
    0009) ;;                                                        # n/a expected on this host, checked on big-endian below
    0011) ;;                                                        # unpatched PASS is the design
    *) case "$u" in FAIL*) ;; *) echo "CHECK PROBLEM: $n passes (or did not run) on the UNPATCHED tree: $u"; bad=1 ;; esac ;;
  esac
  if [ "$LOO" = 1 ]; then
    case "$n" in
      0009) [ "$m" = n/a ] || [ "$m" = "FAIL(check)" ] || { echo "CHECK PROBLEM: 0009 leave-one-out result: $m"; bad=1; } ;;
      *) case "$m" in FAIL*) ;; *) echo "CHECK PROBLEM: $n passes (or did not run) on the patched tree WITHOUT its patch: $m"; bad=1 ;; esac ;;
    esac
  fi
done
echo
echo "reasons (unpatched run):"
for t in $TESTS; do
  n=${t#t}; n=${n%%_*}; w=$(why $R/unpatched $t)
  [ -n "$w" ] && printf '  %s  %s\n' "$n" "$w"
done
echo
echo "big-endian PowerPC under qemu-ppc-static, timestamps ON (0009):"
printf '  unpatched: %s   patched: %s\n' "$(word $R/be_unpatched $TS_TEST)" "$(word $R/be_patched $TS_TEST)"
grep -h "TSecr in our" $R/be_unpatched/$TS_TEST.log $R/be_patched/$TS_TEST.log 2>/dev/null | sed 's/^/    /'
[ "$(word $R/be_patched $TS_TEST)" = PASS ] || bad=1
case "$(word $R/be_unpatched $TS_TEST)" in FAIL*) ;; *) echo "CHECK PROBLEM: 0009 does not fail on the UNPATCHED tree under big-endian: $(word $R/be_unpatched $TS_TEST)"; bad=1 ;; esac
echo
echo "notes: n/a = the test cannot show the bug in that configuration (0009 on this little-endian host: ntohl hides it)."
echo "       0011 passes unpatched on purpose: 2.2.1's memset hides the problem; it fails when 0012 is applied without it (last column)."
if [ $bad = 0 ]; then echo "patch-check: every test passes patched and fails unpatched / without its patch (exceptions 0009, 0011 named above)"
else echo "patch-check: FAILED (a test fails on the patched tree, or does not fail where it must; see CHECK PROBLEM lines)"; fi
exit $bad
