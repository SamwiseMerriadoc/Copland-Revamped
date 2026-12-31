#!/bin/sh
# check_shipping_pefs.sh [--stored|--built|--notices|--all] ROOT
#   The network files that goldenpatch installs on a disk (network group, stage4b.c) are the SHIPPING builds: no
#   debugger text in them (the strings the test builds print: OTMOD:, TCPHOLDER:, NETTEST:, STARTUP:, SHD:, dprintf,
#   INPUTSTAT, INPUTEV) and not built with DEBUG_LINES=1 (that build carries those strings).
#   --stored   the tracked files in config/pef/canonical: always checked; a hit is a FAIL (exit 1).
#   --built    the files `make pef` leaves in build/pef: checked when they are there; when they are not (no PowerPC
#              cross compiler here, or `make pef` has not run) it says so loudly and exits 77 (CTest: SKIPPED), never 0.
#              A built file that differs from the stored one is only a NOTE (another compiler gives other bytes).
#   --notices  THIRD_PARTY_NOTICES.md holds config/notices/third_party_notices.txt unchanged.
set -eu
mode=${1:---all}
case "$mode" in --stored|--built|--notices|--all) shift ;; *) mode=--all ;; esac
root=${1:-.}
# the 8 network files, the InputDevices library with the timing hook, the start-up program of the network group, the Shut Down Helper (SHD: lines) and the "TCP/IP" control panel
names="OTNetConfiguratorLib OTNetStackLib OTInetClientLib OTModl_tcp OTModl_udp OTModl_rawip OTModl_dnr TCPIPHolder InputDevicesEntropy ControlPanelsStartupNet ShutdownHelper TCPIPPanel"
built_names="OTNetConfiguratorLib OTNetStackLib OTInetClientLib OTModl_tcp OTModl_udp OTModl_rawip OTModl_dnr TCPIPHolder InputDevices ControlPanelsStartup ShutdownHelper TCPIPPanel"
pattern='OTMOD:|TCPHOLDER:|NETTEST:|STARTUP:|SHD:|dprintf|INPUTSTAT|INPUTEV'
fail=0

scan() { # file
    if grep -a -q -E "$pattern" "$1"; then
        echo "FAIL  $1 contains debugger text (built with DEBUG_LINES=1?):"
        grep -a -o -E "[ -~]{0,20}($pattern)[ -~]{0,20}" "$1" | head -3
        return 1
    fi
    return 0
}

stored() {
    for n in $names; do
        f="$root/config/pef/canonical/$n.pef"
        if [ ! -f "$f" ]; then echo "FAIL  $f is missing"; fail=1; continue; fi
        scan "$f" || fail=1
    done
    [ $fail -eq 0 ] && echo "PASS  the stored network files carry no debugger text"
}

need_cmp() {
    command -v cmp >/dev/null 2>&1 || { echo "FAIL  cmp is not installed (package diffutils): nothing was compared"; exit 1; }
}

built() {
    need_cmp
    missing=0
    for n in $built_names; do [ -f "$root/build/pef/$n.pef" ] || missing=1; done
    if [ $missing -eq 1 ]; then
        echo "SKIP (LOUD)  the network files are not built (build/pef/*.pef missing): the built files were NOT checked."
        echo "             Run 'make pef' (needs a PowerPC cross compiler) to check them."
        exit 77
    fi
    set -- $names
    for n in $built_names; do
        s=$1; shift
        scan "$root/build/pef/$n.pef" || fail=1
        cmp -s "$root/build/pef/$n.pef" "$root/config/pef/canonical/$s.pef" ||
            echo "NOTE  build/pef/$n.pef differs from config/pef/canonical/$s.pef (another compiler, or the source changed: refresh the pins, see config/pef/canonical/README.md)"
    done
    [ $fail -eq 0 ] && echo "PASS  the built network files carry no debugger text"
}

notices() {
    need_cmp
    a="$root/config/notices/third_party_notices.txt"
    m="$root/THIRD_PARTY_NOTICES.md"
    [ -f "$a" ] && [ -f "$m" ] || { echo "FAIL  $a or $m is missing"; fail=1; return; }
    # the text between the lines of three backticks in the .md file
    awk '/^```/ { n++; next } n == 1 { print }' "$m" > "$m.check.$$"
    if cmp -s "$a" "$m.check.$$"; then echo "PASS  THIRD_PARTY_NOTICES.md holds the notice text of config/notices"
    else echo "FAIL  THIRD_PARTY_NOTICES.md differs from config/notices/third_party_notices.txt"; fail=1; fi
    rm -f "$m.check.$$"
}

case "$mode" in
--stored) stored ;;
--built) built ;;
--notices) notices ;;
--all) stored; notices; rc=0; ( built ) || rc=$?; [ $rc -eq 0 ] || [ $rc -eq 77 ] || fail=1
       [ $rc -eq 77 ] && echo "SKIP (loud)  built files not checked" ;;
esac
[ $fail -eq 0 ] || exit 1
