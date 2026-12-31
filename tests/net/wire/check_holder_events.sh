#!/bin/sh
# check_holder_events.sh -- the TCP/IP holder must RECEIVE the 'quit' high-level event (round 32d). WaitNextEvent delivers a high-level event only if the mask has
# highLevelEventMask (0x0400; kHighLevelEvent = 23 is the event NUMBER, the mask bit is 0x0400 for historical reasons; Inside Macintosh: Toolbox Essentials). The
# holder's mask was (1<<15) = 0x8000 = app4Evt (suspend/resume): no high-level event could ever reach it. The Shut Down helper uses 0xFFFF for the same reason.
# Evidence class: the documented mask layout (STRONGLY SUPPORTED); the live effect on D11E4 is what the otmod40 run shows.
set -eu
here=$(cd "$(dirname "$0")" && pwd -P); root=$(cd "$here/../../.." && pwd -P)
src=$root/source/copland/net/otmod/tcpip_holder.c
expr=$(sed -n 's/.*WaitNextEvent(\(.*\), &ev, [0-9][0-9]*, 0).*/\1/p' "$src" | head -1)
[ -n "$expr" ] || { echo "FAIL  no WaitNextEvent(mask, &ev, N, 0) call found in tcpip_holder.c"; exit 1; }
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
printf '#include <stdio.h>\nint main(void){ unsigned m = (unsigned)(%s); printf("mask 0x%%04x\\n", m); return (m & 0x0400u) ? 0 : 1; }\n' "$expr" > "$tmp/t.c"
cc -std=c99 -o "$tmp/t" "$tmp/t.c"
if "$tmp/t"; then echo "PASS  the holder's WaitNextEvent mask includes highLevelEventMask (0x0400)"; else echo "FAIL  the holder's WaitNextEvent mask ($expr) has no highLevelEventMask 0x0400: the quit event can never be delivered"; exit 1; fi
