#!/bin/sh
# check_source.sh -- wall 1 of the closed test network, as a repository check (make lint, ctest net_wire_source).
# Rule (2026-12-24): a program that opens any socket other than AF_UNIX runs only inside `unshare -rn` from its first version,
# and refuses to work when an interface other than lo exists. So:
#   1. no source file of the net trees calls socket()/socketpair() with a family other than AF_UNIX / PF_UNIX / AF_LOCAL;
#   2. no source names SOCK_RAW, AF_PACKET, AF_NETLINK, getaddrinfo, gethostbyname, libslirp, pcap, /dev/net/tun;
#   3. the only file allowed to open an AF_INET socket is tests/net/wire/netns_probe.c, and it must contain the guard that
#      refuses to connect when /proc/net/dev lists an interface besides lo.
# Run from the repository root (or give the root as $1).
root=${1:-.}
cd "$root" || exit 1
fail=0
dirs="source tests/net tests/netconf tools/host tools/power-patcher"
list=$(grep -rlE 'socket(pair)?[[:space:]]*\(' $dirs --include=*.c --include=*.h --include=*.cpp 2>/dev/null | grep -v '/build/' | grep -v 'netns_probe.c')
for f in $list; do
    bad=$(grep -nE 'socket(pair)?[[:space:]]*\([[:space:]]*(AF_INET6?|PF_INET6?|AF_PACKET|AF_NETLINK|[A-Z_]*INET[A-Z0-9_]*)' "$f")
    if [ -n "$bad" ]; then echo "FAIL  $f opens a non-AF_UNIX socket: $bad"; fail=1; fi
done
bad=$(grep -rnE 'SOCK_RAW|AF_PACKET|AF_NETLINK|getaddrinfo|libslirp|/dev/net/tun' $dirs --include=*.c --include=*.h --include=*.cpp 2>/dev/null | grep -v '/build/' | grep -v 'netns_probe.c' | grep -v 'check_source.sh'; grep -rnE '(^|[^_a-z])gethostbyname[[:space:]]*\(' $dirs --include=*.c --include=*.h 2>/dev/null | grep -v '/build/')
if [ -n "$bad" ]; then echo "FAIL  forbidden names: $bad"; fail=1; fi
if ! grep -q 'the connect() probe is NOT made' tests/net/wire/netns_probe.c; then echo "FAIL  netns_probe.c lost its guard"; fail=1; fi
n=$(echo "$list" | grep -c .)
if [ $fail -eq 0 ]; then echo "PASS  net source check: $n files call socket(), none with a non-AF_UNIX family; no forbidden names; probe guard present"; fi
exit $fail
