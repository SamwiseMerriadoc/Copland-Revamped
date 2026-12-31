# lwIP 2.2.1 findings from the netconf level-0 suite

Source: `make -C tests/netconf PLUGIN=lwip [SAN=1]` with the plug-in `plugins/lwip_stack.c`, our `lwipopts.h` and port files.
Upstream was not changed. All reproducers are scripts in the suite's own language (put them in any directory next to a
`lib` link, run with `build/nct_lwip FILE`).  Verdicts per script: `EXPECTED_RESULTS_lwip.txt` (state 2026-12-23 night: 87 scripts; pristine 77 PASS, 8 FAIL, 2 INFO; patched 0001-0013 + 0101-0107: 85 PASS, 0 FAIL, 2 INFO; the table below was reviewed against it).

## Sanitizers: nothing found

* ASan + UBSan + LSan, pristine and patched tree, all 87 scripts, plus 240 extra fuzz runs (the six `bad_fuzz_*` scripts with
  seeds 7..46, 100,000 frames each = 24 million frames): no report, no leak, no UBSan hit.
* Second sanitizer build with lwIP's own pools replaced by libc malloc (`MEM_LIBC_MALLOC 1`, `MEMP_MEM_MALLOC 1`, experimental
  `lwipopts.h` copy passed with `LWEXTRAINC=-I<dir>`), so ASan sees every pbuf/pcb as its own allocation: same result, no report.
* Limit: ASan cannot see reads of stale bytes INSIDE one pool buffer (F-5 is such a case); MSan was not run.

## Conformance findings (behaviour differs from the RFC text; none is a memory error)

| id | where | what | RFC | reproducer / evidence |
|---|---|---|---|---|
| F-1 | `core/udp.c` udp_input | the UDP length field is never read; a datagram whose length field is 100, 7, 0 or 0xFFFF in a 13-byte payload is delivered with the IP-derived length (5 bytes); a length shorter than the payload does not trim | 768 (Length), 1122 4.1.3.x | script `udp_length_rules` line 24; minimal: `app udp_open name=U port=7000` / `send udp sport=1 dport=7000 data="hello" ulen=0xFFFF csum=0` / `app udp_recv name=U none=1` |
| F-2 | `core/dns.c` dns_recv | the source port of a DNS response is ignored (`LWIP_UNUSED_ARG(port)`); the source address is checked | 5452 9.1 | script `dns_spoof_resistance` line 21 (response from the right address with source port 5353 completes the query) |
| F-3 | `core/tcp_out.c` tcp_rst | every reset carries ACK; for a segment that has an ACK the reset must be `<SEQ=SEG.ACK><CTL=RST>` without ACK | 793 3.4 (p.36), 9293 3.10.7.1 | scripts `tcp_syn_closed_port` line 12, `tcp_abort`, `tcp_close_passive`, `tcp_passive_syn_rcvd`, `tcp_time_wait` (observed `flags=RA seq=555 ack=101` for a segment with ACK=555). Patches 0104 (no pcb / LISTEN) and 0107 (SYN_RCVD, SYN_SENT bad ACK; fixes `tcp_passive_syn_rcvd`) repair these cases: all five scripts pass on the patched tree (re-run 2026-12-23 night) |
| F-4 | `core/tcp.c` tcp_slowtmr (line 1290) | no back-off for SYN retransmission in SYN_SENT: every 3.0 s; with `TCP_SYNMAXRTX 6` the connect fails after 18.25 s (30.75 s when ARP is unanswered), RFC 1122 4.2.3.5 requires a SYN to be retried for at least 3 minutes; patch 0105 repairs it: 189.25 s measured (`tcp_syn_retransmit` passes patched) | 6298 5.5, 5.7; 1122 4.2.3.5 | script `tcp_syn_retransmit` (SYNs at 0, 3, 6 s ...; the 180 s lower limit is behind the back-off check); numbers in `GIVE_UP_TIMES.md` |
| F-5 | `core/ipv4/etharp.c` etharp_input | no length check: an ARP request truncated to 38 bytes is answered from stale bytes of the reused pool buffer (known upstream, later commit dc08cf7; our patch 0001 repairs it, patched tree: no reply) | 826 | below |
| F-6 | `core/ipv4/icmp.c` icmp_input | echo requests with code != 0 are answered (not a finding: RFC 792 defines only code 0 and the RFCs are silent; reported as INFO since 2026-12-23) | 792 | INFO script `bad_icmp_echo_code` |
| F-7 | `core/tcp.c` | not a defect any more: the RFC has only a lower limit for R2 (>= 100 s); lwIP with the default `TCP_MAXRTX 12` retransmitted for 2301 s (38 min, cold, base RTO 3 s) or about 1150 s (warm LAN, base 1.5 s) before reporting `ERR_ABRT`; our `lwipopts.h` has `TCP_MAXRTX 7` since 2026-12-23: 381.25 s cold and 190.75 s warm, measured (R2 >= 100 s holds); `tcp_retransmit_backoff` (cold) and `tcp_retransmit_warm` only check the lower limit and print the number | 1122 4.2.3.5 | scripts `tcp_retransmit_backoff`, `tcp_retransmit_warm` (INFO lines); `GIVE_UP_TIMES.md` |

Our own options that cost verdicts (not upstream defects): `IP_REASSEMBLY 0`, `LWIP_BROADCAST_PING 0` (both are policies of the suite's scripts
and pass); `IP_OPTIONS_ALLOWED` was 0 in the first run (packets with IP options dropped, RFC 1122 3.2.1.8: options must be processed) and is 1
since commit fe36b49, so `ipv4_options_accepted` passes now.  The earlier suite-wide "ARP before first reply" difference is gone: the scripted
peer now answers lwIP's ARP request like a real host (design decision, see README Script rules).  SYN+FIN to a listener is answered with a SYN-ACK:
since the design decision of 2026-12-23 (README Script rules) that is the INFO script `bad_tcp_synfin` (RFC 793 3.9 allows it, nothing requires it; lwIP unchanged), and
`bad_tcp_flag_combos` checks only the other combinations (all pass).  DHCP: the old
"DHCP FAILs" were the scripts' 2 s limit (RFC 5227 probing takes 7.1 s) and 60 s coarse-timer arithmetic, see "DHCP timers" in `EXPECTED_RESULTS_lwip.txt`:
lwIP rounds T0/T1/T2 to the nearest minute and fires them on a free-running 60 s tick (dhcp.c 116-125, 510-536), so they can be up to a
minute early or late: a documented design limit (dhcp.c 15-16), not a defect.

## F-5 reproducer (pristine tree: the second request is answered)

```
# SCRIPT runt_arp
# PURPOSE a truncated ARP request must not be answered
# RFC 826
# MILESTONE M4
arp_auto off
start
flush
send arp op=request
expect arp op=reply within=100
send arp op=request trunc=38
expect_none arp op=reply for=200
```

`bad_runt_frames` passes on the pristine tree only by luck (which stale bytes sit behind the truncated frame depends on the order
of earlier frames; with the experiment switch `NCT_LWIP_LEARN_MAC=1` the order changes and it fails at frame 90, a request cut to
38 bytes). The suite would catch this deterministically with the script above (a full request first, then the runt).
