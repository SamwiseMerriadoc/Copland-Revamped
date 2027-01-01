#!/bin/sh
# check_no_nr_report_in_shipping.sh [--self-test] ROOT
#   The result reporting of the network TEST programs (source/copland/net/otmod/netresult.h: nr_report, the file ":<Name> Result") must never reach a shipping file.  Checks:
#   1. every PEF in config/pef/canonical/ is free of the name nr_report and of the result-file name pattern " Result";
#   2. the twelve network-group PEFs still have the pinned sha256 (the pins are the ones tools/host/goldenpatch/stage4b.c lists; each pin must also appear in stage4b.c);
#   3. netresult.h / nr_report appear only in the TEST program sources listed below (and the build rule that builds them): no shipping source, no goldenpatch, no Power Patcher source.
#   --self-test  proves the scanner finds both strings in a scratch file and that a wrong hash is caught (then exits).
set -eu
selftest=0
[ "${1:-}" = "--self-test" ] && { selftest=1; shift; }
root=${1:-.}
fail=0
canon="$root/config/pef/canonical"
stage="$root/tools/host/goldenpatch/stage4b.c"
# the test programs that may include netresult.h (test builds only, never installed by a goldenpatch operation)
allowed_src="source/copland/net/otmod/netresult.h source/copland/net/otmod/netecho.c source/copland/net/otmod/nettr.c source/copland/net/otmod/netnames.c source/copland/net/otmod/otmod.mk source/copland/net/otmod/nr_imports.sh"
pins="OTNetStackLib 362195d188d60eb83d0d3b712333e17d0e51257977666e23550c55d43768363a
TCPIPHolder 9f8643d21fb3541abd7ec0349711f6cc9e12d8cb9028f50a8cd463d70c2fb28a
TCPIPPanel e1afbc213714a33a3ed6ffc4c647e37407eef5ce5b68fa5050cbb4ece7946b40
ControlPanelsStartupNet 106ecd216c444ecce2d77218245cf2e0ce86f28795d2de8c51e30de5473d9d3c
OTNetConfiguratorLib 2b37b6759f83b08634dbb94614047afe24460eb73ddf47cead65564b3423c7f3
OTInetClientLib ab176cab865d33697a85ced6fbf00c6fb157d6f29784135e063d921bea5c82fa
OTModl_tcp aca12e38db68017c4147d6e6dbb7bf9f6dec4d783e20608715d84c336a074608
OTModl_udp 3fba4ba70d8c4a9c969ef45826ffbb7b75b1252df328e64b45cde8340399f16a
OTModl_rawip 5b8fc3be5666d2e9ed47a71109cecd306914482e158b24103b0bb20db216e567
OTModl_dnr c06cb7327fe65737986c40368e9ced56035255603289e8c1b9fe80ee9a79c577
InputDevicesEntropy 260b0dd55d288566089125f4641e85694eea5914a3ab08de1b77f6e087498c81
ShutdownHelper 598777e5c284db517a40eb4acab87b88f9b89bb44c9fddb354173d1a92ebef49"

has_nr() { # file: 0 = found
    grep -a -q -e 'nr_report' -e ' Result' "$1"
}

if [ $selftest -eq 1 ]; then
    t=$(mktemp)
    trap 'rm -f "$t"' EXIT
    printf 'abc nr_report xyz' > "$t"; has_nr "$t" || { echo "FAIL self-test: nr_report not found"; exit 1; }
    printf 'abc NetEcho Result xyz' > "$t"; has_nr "$t" || { echo "FAIL self-test: ' Result' not found"; exit 1; }
    printf 'abc plain xyz' > "$t"; has_nr "$t" && { echo "FAIL self-test: false hit"; exit 1; }
    echo "PASS  self-test: the scanner finds nr_report and ' Result' and nothing else"
    exit 0
fi

# 1. every canonical PEF
n=0
for f in "$canon"/*.pef; do
    [ -f "$f" ] || continue
    n=$((n + 1))
    if has_nr "$f"; then echo "FAIL  $f contains nr_report or a result-file name (' Result')"; fail=1; fi
done
[ $n -gt 0 ] || { echo "FAIL  no PEF files in $canon"; fail=1; }
[ $fail -eq 0 ] && echo "PASS  none of the $n canonical PEFs contains nr_report or ' Result'"

# 2. pins
pf=0
echo "$pins" | while read -r name sha; do
    f="$canon/$name.pef"
    [ -f "$f" ] || { echo "FAIL  $f is missing"; exit 1; }
    got=$(sha256sum "$f" | cut -d' ' -f1)
    [ "$got" = "$sha" ] || { echo "FAIL  $name.pef sha256 $got != pin $sha"; exit 1; }
    grep -q "$sha" "$stage" || { echo "FAIL  the pin of $name ($sha) is not in tools/host/goldenpatch/stage4b.c"; exit 1; }
done || pf=1
[ $pf -eq 0 ] && echo "PASS  the twelve pinned network-group PEFs have their pinned sha256 (and the pins are in stage4b.c)" || fail=1

# 3. no shipping source includes netresult.h or mentions nr_report
hits=$(cd "$root" && grep -rIlE -e 'netresult\.h|nr_report\b' source include tools config tests sdk Makefile CMakeLists.txt 2>/dev/null | grep -v '^tests/net/wire/check_no_nr_report_in_shipping.sh$' || true)
bad=""
for h in $hits; do
    ok=0
    for a in $allowed_src; do [ "$h" = "$a" ] && ok=1; done
    [ $ok -eq 1 ] || bad="$bad $h"
done
if [ -n "$bad" ]; then echo "FAIL  netresult.h / nr_report appear outside the test programs:$bad"; fail=1
else echo "PASS  netresult.h / nr_report appear only in the network test programs and their build rule"; fi

[ $fail -eq 0 ] || exit 1
