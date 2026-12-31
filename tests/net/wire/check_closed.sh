#!/bin/sh
# check_closed.sh -- shows that the closed test network cannot reach a real network.  Prints PASS or FAIL per wall; exit 1 on any FAIL.
#   wall 1: the wire peer's source names no address family but AF_UNIX
#   wall 2: the wire peer runs and answers (self-test) with nothing but a file-system socket
#   wall 3: under `unshare -rn` the namespace holds only `lo`, and an IPv4 connect() to a public address fails
# Wall 3 needs unprivileged user namespaces (Fedora: yes). If they are off the script says SKIP for wall 3 and exits 2: a run line must
# then not be used (it would run without the third wall).
set -u
here=$(dirname "$0")
cd "$here" || exit 1
fail=0
run=build/run
mkdir -p "$run"
echo "== wall 1: the source of the wire peer"
bad=$(grep -nE 'AF_INET|AF_INET6|AF_PACKET|AF_NETLINK|SOCK_RAW|PF_INET|getaddrinfo|gethostbyname|libslirp|pcap|/dev/net/tun' wire_peer.c || true)
fams=$(grep -cE 'socket\(AF_UNIX, SOCK_DGRAM, 0\)' wire_peer.c)
nsock=$(grep -cE '\bsocket\(' wire_peer.c)
if [ -z "$bad" ]; then echo "PASS  no IP, raw, packet or netlink name in wire_peer.c"; else echo "FAIL  $bad"; fail=1; fi
if [ "$nsock" = "$fams" ] && [ "$fams" -ge 2 ]; then echo "PASS  every socket() call of the file is the AF_UNIX one ($nsock of $nsock)"; else echo "FAIL  $nsock socket() calls, $fams of them AF_UNIX"; fail=1; fi
echo "== wall 2: self-test over the file-system socket"
if build/wire_peer --selftest "$run" > "$run/out.txt" 2>&1; then echo "PASS  $(tail -1 "$run/out.txt")"; else cat "$run/out.txt"; echo "FAIL  self-test"; fail=1; fi
echo "== wall 3: a private network namespace"
if unshare -rn true 2>/dev/null; then
    unshare -rn build/netns_probe > "$run/netns.txt" 2>&1; r=$?
    cat "$run/netns.txt"
    if [ $r -eq 0 ]; then echo "PASS  only the loopback exists inside the namespace and connect() to a public address fails"; else echo "FAIL  the namespace is not closed"; fail=1; fi
    if unshare -rn build/wire_peer --selftest "$run" > "$run/out2.txt" 2>&1; then echo "PASS  the wire peer works inside the namespace (AF_UNIX needs no interface): $(tail -1 "$run/out2.txt")"; else cat "$run/out2.txt"; echo "FAIL  self-test inside the namespace"; fail=1; fi
else
    echo "SKIP  unprivileged user namespaces are not available here"; exit 2
fi
if [ $fail -eq 0 ]; then echo "ALL WALLS PASS"; else echo "SOME WALL FAILED"; fi
exit $fail
