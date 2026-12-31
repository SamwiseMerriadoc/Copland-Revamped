# NetStack (host library) — DRAFT

lwIP 2.2.1 (`NO_SYS=1`) behind two functions:

    int ns_submit(ns_t *ns, const ns_msg *m, size_t len);              /* 0 = accepted, -NS_E_x = nothing consumed */
    int ns_poll  (ns_t *ns, ns_event *out, uint32_t timeout_ms);       /* 0 = one event in *out, 1 = none */

The message set is SHIM_DESIGN v2 section 2. **`ns_abi.h` (ABI version 0x0001) is a DRAFT**: the header layout, the
type numbers, the error numbers and the event fields may still change until the module (step D) is built against it.
Everything is host-tested here (step D added the Ethernet side: frames, DHCP, DNS, ping); nothing has run in an emulator or in the kernel.

Files: `ns_abi.h` (the wire format), `ns.h` (public API and `ns_t`), `ns_priv.h`, `ns_core.c` (lifecycle, validation, dispatch,
event generation, loopback drive), `ns_handles.c` (handle table, receive-ring slabs, event queue, `ns_check`),
`ns_tcp.c`, `ns_udp.c`, `ns_eth.c`, `ns_dhcp.c`, `ns_dns.c`, `ns_ping.c`, `lwipopts.h` (the project options plus the 127.0.0.1 loop interface; `source/copland/net/port/`
is unchanged). Tests: `tests/net/stack/` (`make run`, `make check`, `make ppc-check be-check`).

## ns_transport_note

* **Threading.** One thread owns every `ns_*` call (and lwIP). The kernel-port transport and the in-module transport
  must each funnel their messages to that thread; `ns_submit` and `ns_poll` are not re-entrant and not thread safe.
  lwIP callbacks run inside `ns_poll`/`ns_submit` on that same thread and only queue events.
* **Kernel-port transport.** The port's receive loop copies a request into an `ns_msg` (header + payload, length
  exactly `40 + hdr.len`), calls `ns_submit`; then loops `ns_poll(ns, &ev, wait)` and sends each event as a message.
  `ns_submit` returning `-NS_E_AGAIN` means the event queue (32 headers) is full: nothing was consumed, poll first.
* **In-module transport.** Same two calls, the module's own loop playing the part of the port; events are handed to the
  module's code directly.
* **Clock.** The stack reads time only through `net_port_millis()` (port hook). `ns_poll` runs lwIP's timers; if nothing
  is ready and `timeout_ms > 0` it calls the idle hook set with `ns_set_idle_hook(ns, fn, ctx)` (`fn(ctx, ms)`, asked for
  at most min(next lwIP timeout, remaining, 100 ms)). Host tests supply a virtual clock (`net_port_host_time_advance_ms`).
  Entropy comes from the port (`net_port_rand*`), unchanged.
* **Byte order.** Header fields and addresses (IPv4 as host-order `u32`, 127.0.0.1 = `0x7F000001`) are native; both
  sides of the transport are on the same machine. `be_ns.c` runs the library big-endian under qemu-ppc-static.

## Behaviour that the module can rely on (all tested)

* Every request is validated before any lwIP call: length (`len == 40 + hdr.len`, payload ≤ 1460), ABI, epoch, request
  type, handle + generation + owner, state legality. Rejections post `ERROR` (except length/ABI/epoch, which post
  nothing and return an error code); a rejected message never reaches lwIP (`st.dispatched` proves it, the fuzzer checks it).
* TX credit is cumulative (`SEND_CREDIT` carries the total granted); `SEND` beyond it is `ERROR(NOBUFS)`.
  RX: at most 2 data events in flight per endpoint, `CONSUME` is cumulative, lwIP's window only reopens on `CONSUME`.
  `ORDREL_IND` only after every data event was consumed-or-delivered; `DISCONNECTED(graceful)` after both FINs.
* Incoming connections are PENDING handles the module cannot address; `CONN_IND` → `ACCEPT(response handle)` / `REJECT`;
  no data before `ACCEPT`; 10 s without `ACCEPT` aborts (RST) and sends `CONN_CANCEL(TIMEDOUT)`; listener backlog 1..2.
* Restart: `ns_destroy` then `ns_create(ns, epoch+1)` (same epoch → `-NS_E_INVAL`). lwIP has no deinit: `ns_destroy` closes
  everything and drains lwIP's pcb lists and the loop queue; the tests prove heap and pools return to the start values.
  `STOP` closes/aborts everything at once (the grace period of the design is **not** implemented: STOP is immediate).
* Memory: `ns_t` is 64 320 bytes on the host (about the same on PowerPC, no heap of its own); lwIP's own heap/pools are
  as configured by the port's options.

## Ethernet side (step D): what is done

Everything below is host-tested (`tests/net/stack`, see "Tests"); nothing has run in an emulator or the kernel.
New ABI items, **all still DRAFT** (`ns_abi.h`, ABI 0x0001): requests `IFACE_GET/SET/UP/DOWN` (18, 19, 24, 25), `DNS_QUERY` (20),
`SUSPEND` (21), `RESUME` (22), `FRAME_IN` (23), `SET_ADDR` (26), `LINK` (27), `PING` (28); events `DNS_RESULT` 0x90,
`IFACE_EVENT` 0x91, `FRAME_OUT` 0x92, `PING_RESULT` 0x93; errors `NS_E_DNS_*`; `ns_msg` payload 1516 bytes (one Ethernet frame
without CRC fits a `FRAME_IN/FRAME_OUT`).

* `ns_eth.c`: one lwIP netif; `FRAME_IN` (runts, oversize, foreign/multicast/own-MAC and VLAN frames are dropped and counted),
  `FRAME_OUT` (queue of 8 frames, overflow counted and reported in the next `FRAME_OUT`), interface events (ring of 16, overflow
  counted, `IFACE_GET` always tells the truth), link up/down, static address (`SET_ADDR`, 16 kinds of bad input refused),
  `SUSPEND/RESUME` (state kept, timers stopped; after `RESUME` a gratuitous ARP, and DHCP INIT-REBOOT when the lease is still
  valid, a new DISCOVER when it is not).
* `ns_dhcp.c`: lwIP's DHCP client with ACD (3 probes, 2 announcements, conflict -> DECLINE with back-off), renewal at T1,
  rebinding at T2, NAK, silent server (back-off), DHCPRELEASE on `IFACE_DOWN(release)`.
* `ns_dns.c`: A queries, up to 4 at once, answers filtered before lwIP sees them (`ns_dns_validate`: id, source address and
  port, question, name compression loops, record counts, truncation; rejected answers are counted in `dns_filtered`).
* `ns_ping.c`: ICMP echo both ways (we answer requests for our address; `PING` sends, 2 at once, reply matched by id/sequence/payload).
* No IP reassembly (fragments are dropped), no IGMP/multicast, no VLAN, no IPv6.

## Tests (`tests/net/stack`, `make run`; `make check` runs plain, SAN=1, SAN=1 PATCHED=1, SAN=1 PROFILE=lowmem)

| program | what | size / time |
|---|---|---|
| `ns_tests`, `ns_many`, `ns_fuzz` | step C (TCP/UDP/handles, message fuzzer) | 177 / 34 checks, 8 seeds x 200000 |
| `ns_eth_tests` | DHCP (basic, ACD, renewal, rebinding, NAK, silent server, conflict, release), static, ARP, ICMP both ways (6 bad-reply kinds), DNS (A/NXDOMAIN/SERVFAIL/CNAME/silent, 19 BAD-answer kinds, name limits, 4 slots), SUSPEND/RESUME, link, queues, FRAME_IN checks | 552 checks (runs fully in every profile), 0.06 s plain |
| `ns_two` | two NetStack processes (fork, socketpair relay, frames only) with drop 5 %, duplicate 2 %, reorder 3 %, corrupt 2 % (`--heavy`: 15 / 6 / 12 / 6 %); 256 KB + 64 KB TCP byte-exact, UDP, pings; every corrupted frame is rejected by a checksum/length counter, none delivered | 20 checks, seeds 1..3 in `make run`, 0.2 s each (SAN) |
| `ns_efuzz` | frame fuzzer: generated and mutated Ethernet/ARP/IPv4/ICMP/UDP/TCP/DHCP/DNS frames (runts, oversize, bad IHL/length/version/TTL, options, fragments, VLAN, multicast, bad checksums, repaired checksums), peer replies mutated, a TCP peer so connections really open, module requests, clock jumps up to 2 h, 8 restart cycles per run with `ns_check()` every 128 iterations and heap/pool equality after each `ns_destroy` | 8 seeds x 200 000 iterations in `make run` (0.14 s plain, 0.4 s SAN per seed); also run: seeds 1..80 x 200 000 and 4 x 3 000 000 under ASan+UBSan; seeds 1..12 in lowmem and patched variants |

`make run` takes 2.5 s plain, 4.5 s with SAN=1 PATCHED=1, 8 s with SAN=1 PROFILE=lowmem; `make check` (all four) 21 s.

## Bugs found by the tests in the stack, and how they were fixed

| # | found by | bug | fix |
|---|---|---|---|
| 1 | `ns_eth_tests` 1f | DHCPRELEASE was lost on `IFACE_DOWN(release)` / `SET_ADDR` when the server's ARP entry was missing: lwIP parks the one packet waiting for ARP and `netif_remove` follows | learn the server MAC from its DHCP frames (`ns_dhcp_note_frame`) and seed an ARP entry at BOUND and before the release |
| 2 | `ns_eth_tests` 7b | a static address was never announced (gratuitous ARP) at link up, because `LWIP_ACD` disables lwIP's own report | `do_link` sends the gratuitous ARP when `static_cfg` is set |
| 3 | `ns_eth_tests` 5 | DNS names of 254 and 255 characters were accepted although their wire form is longer than 255 bytes | `name_ok` checks the wire length |
| 4 | `ns_efuzz` seeds 2, 103 | 88 bytes left in lwIP's heap after `ns_destroy`: a packet addressed to our own address (e.g. the RST answering a spoofed SYN, or the RST of a TCP pcb aborted inside `netif_remove`) sits in the loop queue of the netif, and `netif_remove` does not free it | `loop_drop()` before and after `netif_remove` |
| 5 | `ns_efuzz` (with 4) | frames from the wire whose source address is our own, 0.x, 127.x or multicast/class E were answered by lwIP (ICMP echo reply, TCP RST), often to ourselves | `ns_ip4_input_hook` drops them for FRAME_IN frames and counts `st.martian_src` (the loop interface is not touched) |

Behaviour of lwIP that the tests documented but that is **not** fixed (not a stack bug): lwIP counts a corrupted ICMP echo
*reply* checksum nowhere (only echo requests are checksummed in `icmp_input`; replies are matched by our own code, which checks);
`ip4_route` skips a netif whose link is down, so `PING` with the cable out fails at once with `NETUNREACH`, not `TIMEDOUT`.

## Not done

`OPTION_GET/SET` and the mapping to TPI (`T_CONN_IND` etc.), the Copland module and the supervisor, IPv6, IGMP, IP reassembly,
DHCP options other than address/mask/router/DNS/lease, DNS over TCP, AAAA/PTR, more than one interface, real hardware or emulator
runs (no emulator, no real network in these tests; the in-test peer and the socketpair relay are the only wires).
`STOP` is immediate (no grace period). MSVC itself has not been run (the sources follow its rules: C99, no VLAs).

## Measured size (PowerPC, `make ppc-check`, gcc 32-bit big-endian, `-O2`; `be-check` passes)

NetStack objects (code + rodata): ns_core 5 390 B, ns_handles 3 220, ns_tcp 9 004, ns_udp 3 088, ns_eth 11 290, ns_dhcp 2 552,
ns_dns 4 450, ns_ping 2 652 = **40 646 B** (low-memory profile 40 190 B). lwIP + port objects 112 164 B text, 55 570 B bss
(low-memory profile: 112 096 B, 23 306 B); everything **153 810 B text, 4 B data, 55 680 B bss** (low-memory profile:
153 406 B text, 23 416 B bss). Stack static RAM itself: 110 B bss (ns_eth 92, ns_dns 2, ns_core 16); plus the caller's `ns_t`
(64 320 B on the host, about the same on PowerPC). No libgcc helpers; libc needs are only
`atoi memcmp memcpy memmove memset strlen strncmp` and the port hooks (`AddDurationToAbsolute`, `UpTime`, `net_port_assert`).

## Limits and known gaps (please read)

* **One instance per process**: lwIP's state is global. `ns_create` refuses a second live instance.
* **Receive ring = 5840 bytes (`TCP_WND`), not 4 KB.** lwIP hands over a coalesced chain of up to `TCP_WND` bytes in one
  callback and cannot be given a part of it; with a 4 KB ring a full window stalled the connection (found by test 1).
  `#error` guards enforce `NS_RX_RING >= TCP_WND`. The pending-connection data cap is therefore also the ring size.
* **lwIP 2.2.1 zero-window ACK storm.** With `rcv_wnd == 0` a zero-length segment at `rcv_nxt` fails the window test in
  `tcp_in.c` (≈ line 1897) and is ACKed; two lwIP ends of a *loopback* connection that both have a zero window answer
  each other's pure ACKs forever inside one `netif_poll_all`. NetStack therefore drives the loop netif itself
  (`loop_poll`, ≤ 64 packets per half drive, a copy of `netif_poll` using public struct members → depends on 2.2.1
  internals). The CPU burn is bounded per `ns_poll`, but two never-consuming ends still spin at one budget per poll
  (local DoS inside the module's own loopback). Proposed lwIP patch (**not applied**, patches are not touched here):
  in `tcp_receive`'s acceptability test, accept a zero-length segment with `seqno == rcv_nxt` when `rcv_wnd == 0`.
* Quota: handles per owner are limited; PENDING children are not charged to the owner but to their listener
  (≤ 2 each), so *listeners × 2* extra pcbs can be in use.
* Loopback needs two pcbs per connection; ns_many (test 5) therefore runs with larger pools (`VARIANT=big`).
* `make PROFILE=lowmem run` skips tests 6, 8, 9, 10 of `ns_tests` (4 pcbs / few UDP pcbs; they open several endpoints at once); the
  fuzzers, `ns_eth_tests`, `ns_two` and tests 1–4, 7 run in that profile.
* Ethernet side: the frame queue (8) and the interface-event ring (16) drop silently, with counters (`FRAME_OUT` carries the
  number dropped); DNS returns at most one address and cannot tell NXDOMAIN, SERVFAIL and timeout apart (all `DNS_FAILED`);
  2 ping and 4 DNS slots; ARP has no checksum, so a corrupted ARP frame can be accepted as a different valid one; `PING` while
  suspended times out only after `RESUME`; the DHCP server's MAC learned from its own frames is trusted for the release
  (frames with the server's IP as source, UDP 67 -> 68).
* The sources are C99 with `-pedantic -Werror` (gcc, clang); MSVC itself has not been run.
