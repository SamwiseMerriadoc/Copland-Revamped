# netconf -- level-0 TCP/IP conformance suite

A suite of **data** (87 script files, `scripts/*.nct`) plus a small **C99 host runner** that
feeds them to **any** TCP/IP stack through one function-pointer table (`include/netstack_ops.h`).
Nothing here is a real stack and nothing here touches a network: the runner opens no socket, uses no
raw access, reads no real clock and writes no files except its reports. All frames are built in memory
from symbolic script lines; all checksums are computed by the runner; time is virtual.

Level 0 means: pure host-side, deterministic, no emulator, no second machine.

```
make check                                  # runner self-test + syntax/key check of every script (no stack needed)
make PLUGIN=plugins/toy_stack.c run         # build runner + plug-in, run all scripts, TAP output
make PLUGIN=plugins/toy_stack.c SAN=1 run   # same under AddressSanitizer + UBSan + LeakSanitizer
build/nct_toy_stack -v scripts/arp_request_reply.nct   # one script, verbose (frame trace)
build/nct_toy_stack --no-fork FILE          # run in-process (debugger friendly)
make report                                 # both reference plug-ins, plain and sanitized -> build/result_*.txt
```

Needs only a C99 compiler and POSIX (`fork`, `pipe`, `alarm`, `dirent`); not portable to MSVC as is.
Plug-ins are built with `-std=c99 -pedantic -Wall -Wextra -Werror`.
Runner exit status: 0 when no script FAILs (SKIPs do not fail), 1 otherwise.
Expected results of the two reference plug-ins: `EXPECTED_RESULTS.txt`; of lwIP: `EXPECTED_RESULTS_lwip.txt`; what a program sees when the other side is gone: `GIVE_UP_TIMES.md`.

## Output

TAP version 13: `ok N - name.nct`, `ok N - name.nct # SKIP reason`, `not ok N - name.nct # FAIL line L: reason`,
then `# summary: P pass, F fail, S skip, I info (of N) -- stack; K INFO line(s) in total`. A failure prints the script line, the expectation, and the latest
unconsumed frames the stack emitted. Each script runs in its own child process (fork) with a 180 s
wall-clock watchdog; a crash, signal, hang or sanitizer abort is reported as FAIL, never as a runner crash.

* **PASS** every expectation held.
* **FAIL** an expectation did not hold; or the stack emitted a malformed frame (bad checksum/length, checked
  automatically on **every** transmitted frame); or `memory_in_use()` exceeded `mem=`; or crash/hang.
* **INFO** an observation that is neither PASS nor FAIL (`ok N - name.nct # INFO text`): a script that says `informational` because no RFC
  sentence decides the behaviour (today `bad_icmp_echo_code`: echo request with code != 0, and `bad_tcp_synfin`: SYN+FIN to a listening port). Counted apart from PASS/FAIL/SKIP; never fails the run.
  Independently, `# INFO ...` lines printed by the `info` command inside a PASS/FAIL script carry a measured value (the stack's real give-up
  time in `tcp_retransmit_backoff` (cold connection) / `tcp_retransmit_warm` (warm connection) / `tcp_syn_retransmit`); they do not change the verdict and are counted as "INFO line(s)".
* **SKIP** an op the script `NEEDS` is NULL in the plug-in ("op not provided: tcp_connect"); or a script marked
  `optional` failed (RFC SHOULD behaviour). A SKIP is never hidden inside a pass count.

## Plug-in interface (`include/netstack_ops.h`)

A plug-in exports `const ns_ops *ns_plugin_ops(void)` returning a static table.

| op | required | meaning |
|---|---|---|
| `create(cfg)` / `destroy(s)` | yes | new stack instance for one script (MAC, ip/mask/gw/dns or `use_dhcp`, mtu, `mem_limit`, policy flags) |
| `rx_frame(s, frame, len)` | yes | an Ethernet frame arrives (buffer valid only during the call) |
| `tx_frame(s, buf, cap, &len)` | yes | fetch next frame the stack wants to send; return 0 when none |
| `tick(s, ms)` | yes | virtual time advanced; the stack must have no other time source |
| `udp_open/sendto/recv` | no | UDP socket-level access (`NS_NODATA` = nothing queued) |
| `tcp_listen/connect/send/recv/close/abort` | no | TCP; close = FIN after queued data, abort = RST |
| `poll_event(s, &ev)` | no | events: CONNECTED, ACCEPT, DATA, CLOSED, RESET, ERROR, DNS_DONE, DNS_FAIL |
| `dns_resolve(s, name)` | no | query handle; answer arrives as an event |
| `memory_in_use(s)` | no | bytes allocated by the stack (leak / flood checks) |
| `get_ip(s)` | no | current IPv4 address, 0 = none (DHCP) |

Conventions: IPv4 addresses and ports are host order; handles are non-negative ints chosen by the stack,
negative = error; the stack is single-threaded. Missing optional op => the scripts that need it SKIP.
Missing `memory_in_use` => the memory checks SKIP *only if nothing else failed*.

### Wiring in a real stack

1. Write one file `my_stack_plugin.c` with `#include "netstack_ops.h"`, thin wrappers that translate each op to
   your stack's calls, and `ns_plugin_ops()`. Make `tx_frame` pull from your driver's output queue
   (a loopback "netif" whose `output()` appends to a ring), and `rx_frame` call your input function.
2. Drive time only from `tick()` (e.g. advance your timer wheel by `ms`; call the periodic handlers).
3. Fill optional ops as far as the stack goes; start with ARP + ICMP (milestone M1).
4. `make PLUGIN=path/to/my_stack_plugin.c CFLAGS+=-I... LDFLAGS+="... libmystack.a" run`
   (stack sources can simply be added to `PLUGIN=`; it is passed to the compiler verbatim).
5. Every FAIL line names the script line; read the script header (`PURPOSE`, `RFC`, `POLICY`) first.
   A header `POLICY` line says where the script took a choice that no RFC dictates.

## Milestones

| Milestone | Scripts (prefix) | Count | Plug-in ops used |
|---|---|---|---|
| **M1** ARP + ICMP + UDP | `arp_*`, `icmp_*`, `ipv4_*`, `udp_*` | 20 | base ops, udp_*, memory_in_use |
| **M2** + DNS + DHCP | `dns_*`, `dhcp_*` | 18 | + dns_resolve, poll_event, get_ip (`use_dhcp`) |
| **M3** + TCP | `tcp_*` (3 are `optional`) | 25 | + tcp_*, poll_event |
| **M4** malformed / fuzz, all protocols | `bad_*` (incl. 6 fuzz scripts with fixed seeds 1-6; `bad_icmp_echo_code` and `bad_tcp_synfin` are the INFO scripts) | 24 | the ops of the protocols present; fuzz needs only the base ops |

(Counts by script header `MILESTONE`: M1 20, M2 18, M3 25 incl. 3 optional, M4 24.)

## Script language (`*.nct`; fragments `lib/*.nci` via `include`)

One command per line; `#` starts a comment; tokens are `key=value` (also `key!=v`, `key>=v`, `key<=v`);
quoted strings accept `\n \r \t \0 \xHH \\ \"`. Every script starts with a header:
`SCRIPT`, `PURPOSE`, `RFC`, `MILESTONE`, optional `POLICY`, `NEEDS`, `MEMORY`.

**Values.** `$var` (set by `set`, `repeat var=`, or captured), `@var` (capture the value of that field in the
matched frame), builtin `$now` (virtual ms). Expressions: `+`/`-` over numbers (decimal/0x), dotted IPs,
MACs and symbols (`echo`, `SYN`, `DISCOVER`, ...); arithmetic is 64-bit, masked to the field width.
Match values: `*` any, `none` field absent, `a..b` range, `a|b` alternatives, plain value = equality.

| Command | Meaning |
|---|---|
| `config key=v ...` | before `start`: `dhcp=1 mem=BYTES reassemble=0\|1 bcast_echo=0\|1` (also `mac= ip= mask= gw= dns= mtu=`) |
| `peer ip= mac=` | the simulated remote host (default 192.168.1.2 / 02:00:00:00:00:02); stack default: 192.168.1.10 / 02:aa:bb:cc:dd:01 |
| `assume ip= mask=` / `arp_auto on\|off [also=IP]` | `assume`: stack configured as if DHCP gave that address; `arp_auto` (default **on**): the simulated peer answers the stack's ARP requests like a real host, i.e. only for its own address, the configured gateway and DNS server (and `also=IP`), never for probes (spa 0) or gratuitous requests; scripts that test ARP itself switch it off |
| `clock step=ms` / `advance ms=N` | virtual time; the runner ticks the stack in `step`-ms steps (default 10) and collects frames; `advance` also accepts `s=` |
| `start` / `restart` / `stop` | create / recreate (fresh state) / destroy the stack |
| `informational held=".." broke=".."` | the script's outcome is INFO (never PASS/FAIL): `held` is printed when every expectation held, `broke` plus the first failed expectation otherwise. Invalid frames, memory growth and script errors still FAIL |
| `info text=".." [ms=EXPR] [when=EXPR] [whenzero=EXPR]` | print a `# INFO` line with a measured value (ms and s); never changes the verdict |
| `require ops=a,b` / `optional reason="..."` / `onfail text` | skip unless the ops exist; failure of an `optional` script is reported as SKIP; text printed on failure |
| `set var=expr` / `log text` / `mark name=` | variables, notes, a named time stamp |
| `flush` | discard every queued, unconsumed outgoing frame and event |
| `send PROTO k=v ...` | build and inject a frame (see below) |
| `expect PROTO k=v ...` | a not-yet-consumed frame matching all keys must appear (waits up to `within=`); the first match is consumed, non-matching frames stay queued |
| `expect_none PROTO ... for=ms` | no unconsumed frame matching may appear within the window (`expect_none eth for=200` = "must not send anything"; earlier unconsumed frames count) |
| `expect_count PROTO ... n=a..b for=ms` | between a and b matching frames in the window |
| `either CMD \|\| CMD` | one line; passes if the first alternative passes, else tries the next |
| `app OP k=v` | stack-API call (below) |
| `fuzz seed=N count=M mode=random\|mutate\|mixed [udp_port=P] [tcp_port=P] max_growth=B` | deterministic fuzz (xorshift64*); templates use the open ports; tx frames validated and discarded |
| `repeat n=N var=i` ... `endrepeat` | loop, `$i` = 0..N-1 |
| `include file` | splice a fragment (path relative to the script) |

**Timing keys** (on `expect`): `within=ms` (from now), `delta=a..b` / `delta=>prev` (since the previous matched
frame; `>prev` = strictly longer than the previous interval, for back-off), `at=a..b` (absolute virtual time),
`for=ms` (window of `expect_none`/`expect_count`). Frames that do not match stay queued; use `flush` to discard them.

**`send` protocols** `arp icmp udp tcp ip eth|raw dns dhcp`. Common keys: `src= dst= sport= dport= ttl= id=
data="..." hex=...`. Builder overrides to create broken frames: `ipid ver ihl totlen df mf frag ipopts ipcsum
csum ulen doff tcpopts trunc pad frame= fill= n=`. Frames are padded to 60 bytes unless `pad=0`.
TCP: `seq= ack= flags=SAFRPU win= mss=`. DNS: `id= qname= qtype= rcode= tc=1 an=TYPE,NAME,TTL,RDATA`
(`NAME` `@` = question name, `ptr:N` compression pointer, `RDATA` `hex:..`). DHCP: `type=OFFER\|ACK\|NAK xid= yiaddr= lease= mask= rawopts="hex" dlen= noend=1 cookie=`.

**`expect` protocols** `eth arp ip icmp udp tcp dns dhcp` with every decoded field available as a key
(`src dst ttl proto id sport dport seq ack win len data flags flagsx mss op spa tpa msgtype xid ciaddr
yiaddr opt=N ...`). `flags=` compares the F/S/R/A mask only (ignores PSH/URG), `flagsx=` is exact,
`flags=+X` means "contains". `opt=N` tests presence of DHCP option N. `@var` captures.

**`app` ops** `udp_open udp_sendto udp_recv(none= drain= from_ip= from_port= len= data=)
tcp_listen tcp_connect tcp_send(sent=) tcp_recv(data= len= none=) tcp_close tcp_abort dns_resolve
expect_event expect_no_event wait_event(type= within= var=: waits, never fails; var = ms waited, 0 = none) expect_ip mem_baseline mem_check(max_growth=)`.

**Strictness of the script reader.** Every `key=value` must be consumed by the command; an unknown or unused
key is a `SCRIPT ERROR`. `--check` parses every script in a dry run (repeat counts capped at 2) against a
synthetic packet, so typos are caught without any stack.

## Automatic invariants (apply to every script)

* every transmitted frame is decoded; checksum / length errors (IP header, ICMP, UDP, TCP) are counted and fail the script;
* `memory_in_use()` (if provided) must never exceed `mem=` (default 1 MiB);
* the fuzz scripts and `bad_*` scripts additionally assert growth over a declared bound
  (`app mem_baseline` ... `app mem_check max_growth=B`; header line `MEMORY`);
* the malformed-input scripts end with `include lib/alive.nci`: after the abuse, a normal ARP request and
  echo request must still be answered (a dead or wedged stack fails).

## Script rules (design decisions 2026-12-23)

1. **ARP first.** The simulated peer answers ARP requests for its own address like a real host (RFC 826), in every script; the reply
   to a datagram from a new peer therefore follows an ARP exchange that takes no virtual time. Only the scripts that test ARP behaviour
   (`arp_*`, `bad_arp_fields`, `dhcp_option_router_mask`) switch the answer off.
2. **No script demands an address within 2 s of a DHCP ACK.** RFC 5227 2.1.1 probing (and RFC 2131 4.4.1, "SHOULD probe") takes about 7 s;
   `lib/dhcp_bind.nci` gives the bind 30 s of virtual time and checks that no IPv4 packet and no ARP request leaves FROM the offered address
   before the stack owns it. The T1/T2/lease timers are measured from the ACK with a tolerance of one coarse timer period (60 s, see
   `EXPECTED_RESULTS_lwip.txt`, "DHCP timers").
3. **No policy upper limits where the RFC has none.** R2 (RFC 1122 4.2.3.5) has a lower limit only: `tcp_retransmit_backoff` (cold connection) and
   `tcp_retransmit_warm` (a connection with RTT samples, the shortest give-up) require that a stack keeps retransmitting for at least 100 s, `tcp_syn_retransmit` at least 180 s for a SYN; the real give-up time is printed as INFO. The
   interval growth (RFC 6298 5.5) is still checked.
4. **Behaviour the RFC does not define is INFO, not PASS/FAIL** (`bad_icmp_echo_code`; `bad_tcp_synfin`, design decision 2026-12-23: RFC 793 3.9 lets a listener answer SYN+FIN with a SYN-ACK and does not require it).
5. Every script that was changed names, in its header, the RFC sentence the expectation rests on (`# RFC BASIS`, `# RFC`, `# POLICY`).

## Policies (strict, safe option chosen; also in each script header)

| Policy | Chosen | Why |
|---|---|---|
| IP fragments | dropped (`ipv4_fragments_dropped`, `bad_ip_fragments`) | reassembly is a DoS surface; set `policy_reassemble=1` to opt out of those scripts |
| echo to broadcast/multicast | no reply | RFC 1122 3.2.2.6 permits either; smurf-safe |
| bytes after the UDP length | ignored | RFC 768 silent |
| SYN+RST, all-flags, no-flag, FIN-only, XMAS segments | no reply at all | RST is ignored in LISTEN, the others are discarded (RFC 793 3.9); avoids reflection. SYN+FIN is NOT in this row: it is the INFO script `bad_tcp_synfin` |
| duplicate UDP bind | second `udp_open` fails | interface rule, not an RFC rule |
| ARP resolution | give up within 60 s | RFC 1122 2.3.2.1 only says "limit" |
| TCP | no window scaling, MSS 1460 for MTU 1500, RTO >= 150 ms, growing back-off, R2 >= 100 s (data) and >= 180 s (SYN) with no upper limit (give-up time printed as INFO), TIME_WAIT 30 s..10 min, delayed ACK <= 500 ms | numbers chosen by the suite author inside RFC 6298 / 1122 / 793 bounds; the R2 limits are the RFC's |
| DHCP | DISCOVER within 11 s of start; option 55 present; address owned within 30 s of the ACK; T1/T2/lease within +-60 s (one coarse timer period) | RFC 2131 gives T1=0.5, T2=0.875 of the lease and a 4 s..64 s back-off but no timer precision; tolerances are ours |

## Known weaknesses (read before trusting a PASS)

* The DNS, DHCP and TCP scripts were first validated by syntax check, by failing on the null stack, and by
  running them against a throw-away ~600-line stack written solely for that (not committed, not a
  conformance claim). Since 2026-12-23 lwIP 2.2.1 has been run through them as well (`EXPECTED_RESULTS_lwip.txt`).
* Many numeric expectations are our choice (table above); a stack that is correct but differs in policy will FAIL. A stack whose timers tick
  every 500 ms (lwIP) must be given a `clock step` well below that; the long-running scripts use 50 ms.
* Three TCP scripts are `optional`: failure reports SKIP. Our own sequence wraparound cannot be forced
  from outside (the stack picks the ISS), so `tcp_seq_wraparound` exercises the peer side only.
* Out-of-order TCP tests accept `ack=rcv+5|rcv+10` in one script by design.
* Fuzz is pseudo-random, fixed seeds, template-based; it shows no crash on 100,000 frames, not absence of bugs.
* TC=1 DNS answers accept "retry over TCP or report failure" because no TCP DNS path is assumed.
* No IPv6, no IP reassembly tests, no path-MTU, no options-heavy TCP (SACK, timestamps, window scale) tests.

## Real stack: lwIP 2.2.1 (`PLUGIN=lwip`)

```
make PLUGIN=lwip [SAN=1] run                                         # pristine tree third_party/lwip/2.2.1
make PLUGIN=lwip LWIPDIR=../net/lwip_host/build/lwip_patched LWIPTAG=_patched [SAN=1] run   # patched tree
# the patched tree is made by:  make -C ../net/lwip_host patched-tree   (0001-0013 + 0101-0107)
```
`lwip.mk` builds lwIP with `source/copland/net/port/` (flags `-std=c99 -Wall -Wextra -Werror`, `-DNET_LWIP_STATS`) next to the runner; the
plug-in is `plugins/lwip_stack.c` (design decisions in its header). Results and the reason for every FAIL: `EXPECTED_RESULTS_lwip.txt`;
upstream findings: `LWIP_FINDINGS.md`. One stack instance per process (the runner forks per script; `restart` is not supported).
Debug switches (environment): `NCT_LWIP_TRACE=1` prints events, transmitted frames and the memory figure; `NCT_LWIP_LEARN_MAC=1` is an
experiment that lets lwIP learn the peer MAC from IPv4 frames (not part of the results).
