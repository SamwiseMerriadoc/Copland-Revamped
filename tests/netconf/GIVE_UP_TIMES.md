# What does a program see when the other side is gone, and after how long?

lwIP 2.2.1 with our port options (`source/copland/net/port/lwipopts.h`, state of the design decisions of 2026-12-23 (this document): `TCP_MAXRTX 7`,
`TCP_SYNMAXRTX 6`, `LWIP_TCP_KEEPALIVE 1` with idle 60 s / interval 10 s / count 6, `TCP_LISTEN_BACKLOG 1`; both profiles, the low-memory
profile only changes the sizing table) and the third_party/lwip/2.2.1 tree plus our patches (SYN back-off, patch 0105, is needed for the SYN
numbers). Every number below is either **derived** from the source lines named, or **measured** (marked "measured") with the netconf runner
(virtual time, `clock step=50`, the scripts `tcp_retransmit_backoff`, `tcp_retransmit_warm`, `tcp_syn_retransmit`) or with the host test
`tests/net/lwip_host/patch_tests/o0002_keepalive_defaults.c`, and then checked against the derivation. Where a number depends on the
measured round-trip time, both ends of the range are given. Options we do not set keep lwIP's default (`opt.h`): `DNS_MAX_RETRIES 4`,
`DNS_MAX_SERVERS 2`. Before the decisions the options were lwIP's defaults (`TCP_MAXRTX 12`, keep-alive off, constants fixed); the
old numbers are kept in the tables as "was" so the change can be seen.

## What the program is told

The raw API reports a lost connection through the `tcp_err` callback (`tcp.c` line 1413, `TCP_EVENT_ERR(last_state, err_fn, err_arg, ERR_ABRT)`
at the end of the `pcb_remove` branch of `tcp_slowtmr`). The pcb is already freed when the callback runs.

| situation | error code the callback gets | source |
|---|---|---|
| data never acknowledged (`nrtx >= TCP_MAXRTX`) | `ERR_ABRT` | `tcp.c` 1235, 1413 |
| SYN never answered (`nrtx >= TCP_SYNMAXRTX`, state SYN_SENT) | `ERR_ABRT` | `tcp.c` 1232, 1413 |
| zero-window probes unanswered (`persist_probe >= TCP_MAXRTX`) | `ERR_ABRT` | `tcp.c` 1242, 1413 |
| keep-alive probes unanswered (only if the program enabled `SOF_KEEPALIVE`) | `ERR_ABRT`, and lwIP sends an RST | `tcp.c` 1337-1342, 1397-1400, 1413 |
| the peer sent an RST | `ERR_RST` | `tcp_in.c` 447 |
| the peer answered the SYN with an RST | `ERR_RST` (connect refused) | `tcp_in.c` 447 |

The netconf plug-in turns `ERR_RST` after the connection was up into the event `reset` and every other error into `error`
(`plugins/lwip_stack.c`, `cb_tcp_err`); a program of ours would see the same two codes.

## TCP, connection with unacknowledged data

Timer: `tcp_slowtmr` runs every `TCP_SLOW_INTERVAL` = 2 x `TCP_TMR_INTERVAL` = 500 ms; `pcb->rto` is in these ticks (`tcp.h` 304).
Retransmission (`tcp.c` 1291-1292): `rto = ((sa >> 3) + sv) << tcp_backoff[nrtx]` with
`tcp_backoff[13] = {1,2,3,4,5,6,7,7,7,7,7,7,7}` (`tcp.c` 163). The table is used as a **shift**, so after retransmission number *k* (k >= 1)
the next wait is `base * 2^min(k,7)`: 2x, 4x, 8x ... 128x the base, then 128x for ever. The base is the smoothed RTT estimate:

* cold connection (no data segment of the connection has been acknowledged yet): initial `sv = LWIP_TCP_RTO_TIME / 500 ms = 6` ticks
  (`opt.h` 1375, `tcp.c` 1906-1907), `sa = 0`: **base 3 s**. The handshake does not take a round-trip sample: measured with the handshake
  answered after 1 ms, 1 s and 2 s the give-up is the same 381.25 s (with a 3 s handshake the SYN is retransmitted first and the script's first
  interval check fails, so that case is not a usable variant);
* after traffic on a LAN (RTT below one tick): `sv` falls until `sv >> 2` is 0, i.e. it stops at 3 ticks: **base 1.5 s** (`tcp_in.c` 1359-1366).
  Measured: 30 one-byte exchanges, then silence: retransmissions at 1.25, 4.25, 10.25, 22.25, 46.25, 94.25, 190.25, 382.25, 574.25 ... s
  (with `TCP_MAXRTX 12`). The warm LAN number should be the shortest give-up lwIP can show (the smoothed deviation stops at 3 ticks,
  `tcp_in.c` 1359-1366); the warm script measures with a 20 ms round trip, a faster link was not measured.

The k-th retransmission is sent at `T(k) = base * (1 + 2 + 4 + ... + 2^min(k-1,7)...)`, in closed form for k <= 8: `T(k) = base * (2^k - 1)`; for k > 8 add
128 x base per further retransmission. The connection is dropped at the first slow tick after retransmission number `TCP_MAXRTX`
(`nrtx >= TCP_MAXRTX`, `tcp.c` 1235), i.e. about 0.25-0.5 s after `T(TCP_MAXRTX)`.

| TCP_MAXRTX | arithmetic (base 3 s, cold) | give-up, cold (3 s) | give-up, warm LAN (1.5 s) |
|---|---|---|---|
| 5 | 3 x (2^5 - 1) = 3 x 31 | 93 s (derived) | 46.5 s (derived) |
| 6 | 3 x 63 | 189 s (derived) | 94.5 s (derived) - below R2 = 100 s |
| **7 (set 2026-12-23)** | 3 x 127 | **381 s (6.4 min), measured 381.25 s** | **190.5 s (3.2 min), measured 190.75 s** |
| 8 | 3 x 255 | 765 s (derived) | 382.5 s (derived) |
| 10 | 3 x (255 + 2 x 128) = 3 x 511 | 1533 s (derived) | 766.5 s (derived) |
| 12 (was, lwIP default) | 3 x (255 + 4 x 128) = 3 x 767 | 2301 s (38.4 min), measured 2301.25 s | 1150 s (19.2 min), measured 1150.25 s |

Measured with `TCP_MAXRTX 7` (both with the full patch set, plain and SAN=1 identical): `tcp_retransmit_backoff` (cold) prints
**381.25 s**; `tcp_retransmit_warm` (30 one-byte exchanges acknowledged after 20 ms, then silence) prints **190.75 s** and the script
checks that no failure is reported before 100 s (RFC 1122 4.2.3.5 R2 >= 100 s): the warm number is 90.75 s above that limit.
The R2 limit stays met down to a base RTO of 0.8 s (127 x 0.8 = 101.6 s).

Measured (earlier, `TCP_MAXRTX 12`): cold: retransmissions at 2.75, 8.75, 20.75, 44.75, 92.75, 188.75, 380.75, 764.75, 1148.75, 1532.75, 1916.75,
2300.75 s, the `error` event 0.5 s later: **2301.25 s**. The suite script `tcp_retransmit_backoff` prints this number as an INFO line.
(The first retransmission comes at 2.75 s, not 3.0, because the slow timer's phase is not aligned with the send.)
Warm LAN, measured (earlier, 12): 12th retransmission at 1150.25 s. A runner step of 100 ms instead of 50 ms gave 2752 s in one run: the RTT sample
(0 or 1 tick) taken during the handshake shifts the base; the suite therefore only checks the lower bound.

Persist timer (peer announces window 0, then disappears): `tcp_persist_backoff[7] = {3,6,12,24,48,96,120}` ticks (`tcp.c` 166), one
probe per slot, the slot index rises after each probe, aborted when `persist_probe >= TCP_MAXRTX` (`tcp.c` 1242). Waits in seconds:
1.5, 3, 6, 12, 24, 48, then 60: with `TCP_MAXRTX 12` 94.5 + 6 x 60 = 455 s (7.6 min) (was); with **`TCP_MAXRTX 7`** the seven probes
take 94.5 + 60 = **about 155 s (2.6 min)** (derived, not measured).

## TCP, idle connection, peer gone

`LWIP_TCP_KEEPALIVE` is 1 (since 2026-12-23) but a program still has to call `ip_set_option(pcb, SOF_KEEPALIVE)` (or the socket option) to
switch keep-alive on (`tcp.c` 1333): **by default nothing is sent on an idle connection, so a program never learns that the peer is gone**
until it sends data (then the 381 s / 190.5 s above apply) or the peer's RST arrives. This matches RFC 1122 4.2.3.6 (keep-alive is optional,
default off). Measured by `o0002_keepalive_defaults`: a new connection has `SOF_KEEPALIVE` clear and sends nothing in 10 minutes of silence.
A connection that turns it on gets (per connection; `pcb->keep_idle`, `keep_intvl`, `keep_cnt` can be changed by the program) the project
defaults `TCP_KEEPIDLE_DEFAULT` 60 000 ms, `TCP_KEEPINTVL_DEFAULT` 10 000 ms, `TCP_KEEPCNT_DEFAULT` 6: **measured** probes at 60.25, 70.25, 80.25,
90.25, 100.25, 110.25 s of idle time, then the program gets `ERR_ABRT` at **120.25 s** (60 + 6 x 10 = 120 s, plus the slow-timer phase) and an
RST is sent. Cost: 8 bytes per pcb (`keep_intvl`, `keep_cnt`). Was (`LWIP_TCP_KEEPALIVE 0`, fixed constants): first probe after 7 200 s, every
75 s, `TCP_MAXIDLE` = 9 x 75 s, abort after 7 200 + 675 = 7 875 s (2 h 11 min 15 s) (`tcp_priv.h` 138-150, `tcp.c` 1337).

## TCP, active open to a dead or silent host

* Host reachable on the LAN, SYN unanswered (derived and measured): SYN retransmissions every 3 s with **no back-off** (`tcp.c` 1290:
  the doubling is skipped in SYN_SENT, finding F-4); `TCP_SYNMAXRTX` 6; retransmissions at 2.75, 5.75, 8.75, 11.75, 14.75, 17.75 s,
  `error` event at **18.25 s**.
* Host does not answer ARP (dead host on the LAN, our peer simulator answering nothing): measured **30.75 s** until `error` (not derived: the
  SYN waits in the ARP queue, which drops it after `ARP_MAXPENDING` seconds, so retransmissions are separated by more than 3 s).
* RFC 1122 4.2.3.5 says R2 for a SYN **MUST** allow retransmission for at least 3 minutes (180 s). Unpatched lwIP gives up after 18 s, ten times
  too early. With the SYN back-off repaired the same table as for data applies: 6 retransmissions = 3 x 63 = 189 s. Our patch 0105 does
  that: **measured** with `TCP_SYNMAXRTX 6` and patch 0105 (`tcp_syn_retransmit`, the 180 s limit is checked and passes) **189.25 s**; the host test
  t0105 agrees. `TCP_SYNMAXRTX` is written into `lwipopts.h` as 6 so it cannot drift; **it only works together with patch 0105**.
  The SYN limit stays 180 s (design decision, this document).

## DNS

`dns_check_entry` runs once a second (`DNS_TMR_INTERVAL` 1000). `tmr = retries` (`dns.c` 1111), `DNS_MAX_RETRIES 4`: queries at 0, 1, 2, 4 s and the
failure (callback with no address) at **7 s** with one server (measured: queries at 0, 1.0, 2.0, 4.0 s, `dns_fail` at 7.0 s). With a second
server configured (`DNS_MAX_SERVERS 2`, both come from DHCP when the server gives two) the same 7 s are spent on the backup server first
(`dns.c` 1091-1100), so **14 s**. The plug-in sets one server, so 7 s. The program sees `NULL` in the `found` callback; there is no error code.

## DHCP

* No server at all: `dhcp_discover` sends DISCOVER at once and then waits `(tries < 6 ? 1 << tries : 60)` s: 2, 4, 8, 16, 32, then 60 s for ever
  (`dhcp.c` 499). It **never gives up**; the interface keeps address 0.0.0.0 and the program sees nothing but the missing address.
* Server vanishes after OFFER: REQUESTING retries (`tries <= 5`, same back-off), then `dhcp_release_and_stop` + `dhcp_start` (`dhcp.c` 591-596): about
  2+4+8+16+32 = 62 s, then the whole cycle starts again.
* Server vanishes while the address is held: renew at T1, rebind at T2, address dropped at lease end (`dhcp_coarse_tmr`, `dhcp.c` 510-537). All of
  T0, T1, T2 are counted in coarse ticks of 60 s (`DHCP_COARSE_TIMER_SECS`) and rounded to the nearest minute, so they can be up to a minute early or
  late (see `dhcp_renew_t1` in `EXPECTED_RESULTS_lwip.txt`).
* Address conflict check: RFC 5227 probing makes the address available about 7.1 s after the ACK (measured).

## ARP, TIME_WAIT and friends (for completeness)

ARP entry pending: dropped after `ARP_MAXPENDING` (5) one-second ticks; TIME_WAIT 2 x `TCP_MSL` = 120 s (`tcp.c` 1449); FIN_WAIT_2 (fully closed) 20 s;
SYN_RCVD 20 s; LAST_ACK 120 s (`tcp_priv.h` 128-134, `tcp.c` 1325, 1368, 1376).

## Design decisions (2026-12-23, this document) and what they changed

| option | was | now | effect |
|---|---|---|---|
| `TCP_MAXRTX` | 12 (default) | **7** | data is given up after 190.75 s (warm LAN, measured) to 381.25 s (cold, measured), always above RFC 1122's R2 >= 100 s, instead of 19-38 min. **6 would be too short**: warm LAN 94.5 s violates the 100 s minimum. |
| `TCP_SYNMAXRTX` | 6 (default) | 6, written down | 189.25 s measured with patch 0105 (SYN back-off), which meets RFC 1122's 3 minutes; without the patch lwIP gives up after 18 s whatever the value. |
| keep-alive | off, constants fixed | `LWIP_TCP_KEEPALIVE 1`, **off for every connection by default**; defaults idle 60 s, interval 10 s, 6 probes | a program (file sharing, remote debugger) that sets `SOF_KEEPALIVE` notices a lost peer after 120.25 s (measured) with `ERR_ABRT`; ordinary programs keep RFC 1122 4.2.3.6's "default off". |
| `TCP_LISTEN_BACKLOG` | 0 | 1 | listeners count pending connections; `tcp_listen()` keeps no practical limit (0xff); `tcp_listen_with_backlog(pcb, n)` limits it: a SYN over the limit is dropped silently (no SYN-ACK, no RST), see `o0001_listen_backlog` and `SIZE_AND_MEMORY.md`. Needed for the later accept design: connections the program has not taken yet (`tcp_backlog_delayed`) must not fill the pcb pool. |
| DNS | 7 s per server | leave | fails fast enough; 14 s with two servers. |
| DHCP | never gives up | leave | right for a client that must keep trying; the program needs a "no address yet" indication in the user interface. |

RTO floor: lwIP has no RFC 6298 2.4 minimum RTO of 1 s (the warm base is 1.5 s here; on a very fast link it could fall to one tick = 0.5 s,
and R2 scales with it: `TCP_MAXRTX 7` keeps R2 above 100 s down to a base of 0.8 s). `tcp_retransmit_warm` would catch a violation.
