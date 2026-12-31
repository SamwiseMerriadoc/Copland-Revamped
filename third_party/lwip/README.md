# lwIP in Copland Revamped

**What it is.** lwIP ("a Lightweight TCP/IP stack"), the small TCP/IP implementation by Adam Dunkels and the
Swedish Institute of Computer Science, now maintained by a worldwide group of developers. Owner decision of
2026-12-23: this is the project's TCP/IP stack. It will later be wrapped as one Open Transport module; that
wrapper is not part of this directory.

| | |
|---|---|
| Version | 2.2.1 (release tag `STABLE-2_2_1_RELEASE`) |
| Upstream | https://github.com/lwip-tcpip/lwip (download page: https://savannah.nongnu.org/projects/lwip/) |
| Archive used | `lwip-2.2.1.zip`, SHA-256 `7b622662dba2383d71f874f2e494b54ae948531559c17acbe75797966d646878` (recorded next to the downloaded archive in the working tree; not committed) |
| Licence | BSD, 3-clause (`2.2.1/COPYING`). The notice stays in every file; nothing was removed. |
| What we take | the IPv4 core (IP, ICMP, ARP/Ethernet, DHCP with the address-conflict check, DNS, UDP, TCP): 24 `.c` files and the 68 headers that compiling them needs, plus `COPYING` and `README`. |
| What we do not take | PPP code, `apps/`, `contrib/`, IPv6 code, the sockets / netconn / netif API, raw sockets, AUTOIP, IGMP code, ALTCP, SNMP, `bridgeif`, 6LoWPAN. |

## Rules

1. **Upstream files are never edited.** `2.2.1/` is byte-identical to the archive: `cd 2.2.1 && sha256sum -c MANIFEST.sha256`
   (94 files), and every file was also compared with `cmp` against the unpacked archive.
2. **Our changes are separate numbered patches** in `patches/` (`NNNN-name.patch`, each with a header giving the upstream bug
   number and commit hash), applied at build time, and **our port files** in `source/copland/net/port/`.
   The release archive uses CRLF line ends; they are kept. `third_party/lwip/.gitattributes` marks `2.2.1/**` as `-text` so git
   never converts them (the repository default is `text=auto eol=lf`, which would break the manifest in every checkout).
3. If a new upstream file is needed, copy it with `cp`, check it with `cmp`, add it to `MANIFEST.sha256` and to the table below.

## Layout

| Path | Contents |
|---|---|
| `third_party/lwip/2.2.1/` | the unmodified upstream subset, upstream relative paths (`src/core/...`, `src/include/...`), `MANIFEST.sha256` |
| `third_party/lwip/patches/` | `NNNN-name.patch`, 14 so far (list in its README) |
| `source/copland/net/port/` | our port files: `lwipopts.h` (all sizes in one table), `arch/cc.h`, `net_port.h`, `net_port_rand.c`, `net_siphash.c/.h`, `port_sys.c`, `port_host_*.c` (host tests only), `port_copland_time.c` (PowerPC only), `net_libc.h`, `freestanding/` (headers for the freestanding build) |
| `tests/net/lwip_host/` | host tests and `Makefile` (smoke test now; more tests come from other work) |

## How the subset was found

The 24 sources are the ones named by the task. The headers are the include closure of those sources, compiled with our
`lwipopts.h` (`gcc -MM`, then a real compile of the copied tree, then the closure computed again from the copy:
identical). Notes:

- `src/core/ipv4/acd.c` is taken: with `LWIP_DHCP=1`, `LWIP_DHCP_DOES_ACD_CHECK` defaults to 1 and `dhcp.c` then calls the
  address-conflict check before it binds an address. `autoip.c`, `igmp.c`, `raw.c`, `altcp*.c` are not taken; their headers
  (`autoip.h`, `igmp.h`, `raw.h`, `altcp.h`, `api.h`, `sockets.h`, ...) are, because upstream `.c` files include them
  unconditionally, so they cannot be left out.
- `netif/ppp/ppp_opts.h` (included by `opt.h`, `memp.c`, `ethernet.c`) and `netif/ppp/ppp_impl.h` (included by `init.c`) are
  taken as headers only: no PPP code is compiled (`PPP_SUPPORT` is 0).
- `src/include/netif/etharp.h` is **not** taken: no taken file includes it (`lwip/etharp.h` is). It is a one-line wrapper;
  copy it if later code wants `<netif/etharp.h>`.
- The closure is for the options in `lwipopts.h`. Switching `LWIP_IPV6` on needs the IPv6 sources and more headers
  (`ip6*.h`, `nd6`, `mld6` are present as headers only because `ip_addr.h` and `ip.h` include them unconditionally).

## Copyright holders, file by file

Extracted with a script from the first 6000 bytes of each file (`Copyright` lines, and `Author:` where there is no
copyright line). 90 of the 92 files under `src/` carry a 3-clause BSD text: 89 with the standard wording (the name of "the author" may not
be used to endorse), and `igmp.h` with the same clauses naming CITEL Technologies Ltd.

**Files WITHOUT the standard notice:**

- `src/include/lwip/priv/memp_std.h` has **no copyright or licence text of its own** (only a `@file` comment). Upstream does not
  say anything about it in particular; it is part of the lwIP source tree and is covered by the repository-level
  `COPYING` (3-clause, "Copyright (c) 2001, 2002 Swedish Institute of Computer Science") and by the statement in
  `README`: "lwIP is freely available under a BSD license." `COPYING` itself contains only the licence text and
  does not list files.
- `src/include/netif/ppp/ppp_impl.h` has a **different notice**: "Copyright (c) 2003 by Marc Boucher, Services Informatiques
  (MBSI) inc.; portions Copyright (c) 1997 Global Election Systems Inc." with a permissive grant ("permission to use, copy,
  modify, distribute, and license this software ... for any purpose, provided that existing copyright notices are retained
  in all copies and that this notice and the following disclaimer are included verbatim in any distributions"). It is
  compatible with the project's use and the notice is retained because the file is untouched. It is the only taken file
  whose notice is not the SICS-style one. It is needed only because `init.c` includes it; with `PPP_SUPPORT=0` it
  contributes nothing to any object. (`netif/etharp.h`, which the task expected to lack a notice, is not taken.)
- `src/include/lwip/dns.h`, `src/include/lwip/netdb.h`, `src/include/netif/ppp/ppp_opts.h` carry the standard 3-clause text
  but no `Copyright` line (dns.h names the author Jim Pettinato and says it was ported from uIP `resolv.c`,
  Copyright (c) 2002-2003 Adam Dunkels; netdb.h names Simon Goldschmidt; ppp_opts.h names nobody).

| File (under `2.2.1/src/`) | Copyright / author as found in the header | Note |
|---|---|---|
| `core/def.c` | 2001-2004 Swedish Institute of Computer Science; Author: Simon Goldschmidt |  |
| `core/dns.c` | 2002-2003, Adam Dunkels |  |
| `core/inet_chksum.c` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `core/init.c` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `core/ip.c` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `core/ipv4/acd.c` | 2007 Dominik Spies <kontakt@dspies.de>; 2018 Jasper Verschueren <jasper.verschueren@apart-audio.com>; Author: Jasper Verschueren <jasper.verschueren@apart-audio.com>; Dominik Spies <kontakt@dspies.de> |  |
| `core/ipv4/dhcp.c` | 2001-2004 Leon Woestenberg <leon.woestenberg@gmx.net>; 2001-2004 Axon Digital Design B.V., The Netherlands; Author: Leon Woestenberg <leon.woestenberg@gmx.net> |  |
| `core/ipv4/etharp.c` | 2001-2003 Swedish Institute of Computer Science; 2003-2004 Leon Woestenberg <leon.woestenberg@axon.tv>; 2003-2004 Axon Digital Design B.V., The Netherlands |  |
| `core/ipv4/icmp.c` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `core/ipv4/ip4.c` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `core/ipv4/ip4_addr.c` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `core/ipv4/ip4_frag.c` | 2001-2004 Swedish Institute of Computer Science; Author: Jani Monoses <jani@iv.ro> |  |
| `core/mem.c` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `core/memp.c` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `core/netif.c` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `core/pbuf.c` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `core/stats.c` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `core/sys.c` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `core/tcp.c` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `core/tcp_in.c` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `core/tcp_out.c` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `core/timeouts.c` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `core/udp.c` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/acd.h` | 2007 Dominik Spies <kontakt@dspies.de>; 2018 Jasper Verschueren <jasper.verschueren@apart-audio.com>; Author: Jasper Verschueren <jasper.verschueren@apart-audio.com>; Dominik Spies <kontakt@dspies.de> |  |
| `include/lwip/altcp.h` | 2017 Simon Goldschmidt; Author: Simon Goldschmidt <goldsimon@gmx.de> |  |
| `include/lwip/api.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/arch.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/autoip.h` | 2007 Dominik Spies <kontakt@dspies.de>; Author: Dominik Spies <kontakt@dspies.de> |  |
| `include/lwip/debug.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/def.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/dhcp.h` | 2001-2004 Leon Woestenberg <leon.woestenberg@gmx.net>; 2001-2004 Axon Digital Design B.V., The Netherlands; Author: Leon Woestenberg <leon.woestenberg@gmx.net> |  |
| `include/lwip/dhcp6.h` | 2018 Simon Goldschmidt; Author: Simon Goldschmidt <goldsimon@gmx.de> |  |
| `include/lwip/dns.h` | Author: Jim Pettinato | standard 3-clause text, no copyright line |
| `include/lwip/err.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/etharp.h` | 2001-2003 Swedish Institute of Computer Science; 2003-2004 Leon Woestenberg <leon.woestenberg@axon.tv>; 2003-2004 Axon Digital Design B.V., The Netherlands; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/icmp.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/icmp6.h` | 2010 Inico Technologies Ltd; Author: Ivan Delamer <delamer@inicotech.com> |  |
| `include/lwip/igmp.h` | 2002 CITEL Technologies Ltd | 3-clause BSD, CITEL name |
| `include/lwip/inet_chksum.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/init.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/ip.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/ip4.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/ip4_addr.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/ip4_frag.h` | 2001-2004 Swedish Institute of Computer Science; Author: Jani Monoses <jani@iv.ro> |  |
| `include/lwip/ip6.h` | 2010 Inico Technologies Ltd; Author: Ivan Delamer <delamer@inicotech.com> |  |
| `include/lwip/ip6_addr.h` | 2010 Inico Technologies Ltd; Author: Ivan Delamer <delamer@inicotech.com> |  |
| `include/lwip/ip6_frag.h` | 2010 Inico Technologies Ltd; Author: Ivan Delamer <delamer@inicotech.com> |  |
| `include/lwip/ip_addr.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/mem.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/memp.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/mld6.h` | 2010 Inico Technologies Ltd; Author: Ivan Delamer <delamer@inicotech.com> |  |
| `include/lwip/nd6.h` | 2010 Inico Technologies Ltd; Author: Ivan Delamer <delamer@inicotech.com> |  |
| `include/lwip/netbuf.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/netdb.h` | Author: Simon Goldschmidt | standard 3-clause text, no copyright line |
| `include/lwip/netif.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/opt.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/pbuf.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/priv/api_msg.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/priv/mem_priv.h` | 2018 Swedish Institute of Computer Science; Author: Simon Goldschmidt <goldsimon@gmx.de> |  |
| `include/lwip/priv/memp_priv.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/priv/memp_std.h` | (none in the file) | no notice of its own |
| `include/lwip/priv/nd6_priv.h` | 2010 Inico Technologies Ltd; Author: Ivan Delamer <delamer@inicotech.com> |  |
| `include/lwip/priv/raw_priv.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/priv/sockets_priv.h` | 2017 Joel Cunningham, Garmin International, Inc. <joel.cunningham@garmin.com>; Author: Joel Cunningham <joel.cunningham@me.com> |  |
| `include/lwip/priv/tcp_priv.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/priv/tcpip_priv.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/prot/acd.h` | 2007 Dominik Spies <kontakt@dspies.de>; 2018 Jasper Verschueren <jasper.verschueren@apart-audio.com>; Author: Jasper Verschueren <jasper.verschueren@apart-audio.com>; Dominik Spies <kontakt@dspies.de> |  |
| `include/lwip/prot/dhcp.h` | 2001-2004 Leon Woestenberg <leon.woestenberg@gmx.net>; 2001-2004 Axon Digital Design B.V., The Netherlands; Author: Leon Woestenberg <leon.woestenberg@gmx.net> |  |
| `include/lwip/prot/dns.h` | 2002-2003, Adam Dunkels | standard 3-clause text, no copyright line |
| `include/lwip/prot/etharp.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/prot/ethernet.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/prot/iana.h` | 2017 Dirk Ziegelmeier; Author: Dirk Ziegelmeier <dziegel@gmx.de> |  |
| `include/lwip/prot/icmp.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/prot/icmp6.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/prot/ieee.h` | 2017 Dirk Ziegelmeier; Author: Dirk Ziegelmeier <dziegel@gmx.de> |  |
| `include/lwip/prot/ip.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/prot/ip4.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/prot/tcp.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/prot/udp.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/raw.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/snmp.h` | 2001-2004 Swedish Institute of Computer Science; Author: Dirk Ziegelmeier <dziegel@gmx.de> |  |
| `include/lwip/sockets.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/stats.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/sys.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/tcp.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/tcpbase.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/timeouts.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/lwip/udp.h` | 2001-2004 Swedish Institute of Computer Science; Author: Adam Dunkels <adam@sics.se> |  |
| `include/netif/ethernet.h` | 2001-2003 Swedish Institute of Computer Science; 2003-2004 Leon Woestenberg <leon.woestenberg@axon.tv>; 2003-2004 Axon Digital Design B.V., The Netherlands; Author: Adam Dunkels <adam@sics.se> |  |
| `include/netif/ppp/ppp_impl.h` | 2003 by Marc Boucher, Services Informatiques (MBSI) inc | different notice (see below) |
| `include/netif/ppp/ppp_opts.h` |  | standard 3-clause text, no copyright line |
| `netif/ethernet.c` | 2001-2003 Swedish Institute of Computer Science; 2003-2004 Leon Woestenberg <leon.woestenberg@axon.tv>; 2003-2004 Axon Digital Design B.V., The Netherlands |  |

## The options and port files

`source/copland/net/port/lwipopts.h` holds every size in one table at the top, each with a one-line reason; the numbers are
proposals that the owner can change. Summary (target = PowerPC, 4-byte alignment; the host build uses 8 because UBSan found
4-byte alignment wrong for 8-byte pointers):

`NO_SYS=1`, IPv4 only (`LWIP_IPV6=0`, switch kept), TCP, UDP (no UDP-Lite), ICMP, ARP, Ethernet, DHCP, DNS on; AUTOIP, IGMP,
RAW, SNMP, SOCKET, NETCONN, NETIF_API, ALTCP off; statistics only with `-DNET_LWIP_STATS`; `IP_REASSEMBLY=0`, `IP_FRAG=0`;
TCP timestamps, window scaling, SACK off; software checksums everywhere; `MEM_SIZE` 32768, `PBUF_POOL_SIZE` 12 x 1516,
`MEMP_NUM_TCP_PCB` 8, `_LISTEN` 4, `_TCP_SEG` 32, `UDP_PCB` 8, `ARP_TABLE_SIZE` 10, `DNS_TABLE_SIZE` 4, `TCP_MSS` 1460,
`TCP_WND` = `TCP_SND_BUF` = 5840, `TCP_SND_QUEUELEN` 16. Arithmetic estimate of static RAM at rest: about 55-60 KB
(not measured).

Hooks used instead of editing upstream: `LWIP_RAND()`, `LWIP_HOOK_TCP_ISN` (RFC 6528 keyed hash), `LWIP_PLATFORM_DIAG/ASSERT`,
`sys_now()`. Not available as hooks in 2.2.1 and therefore open: the IP identification field (a plain counter in `ip4.c`;
upstream commit 13d7ac3 is NOT applied, see patches/unused/0014: it needs DF, and we have no path-MTU discovery) and per-connection random TCP/UDP source ports (lwIP 2.2.1 randomises only the
start of the range and then counts up; our patch 0101 fixes that).

## Entropy on a Mac (summary; the full statement is the comment block at the top of `net_port_rand.c`)

A Mac of this era has no hardware random number generator. Available: real-time-clock seconds (the attacker knows the boot
time roughly), `UpTime` at several points (a few bits of jitter), the MAC address (public on the wire: separates machines,
adds no secrecy), heap and object addresses (nearly the same each boot), frame arrival jitter (best source, needs a fine clock),
user input timing (not there before the user acts). A 32-bit counter is not entropy.

Mixing: SipHash-2-4 (written for this project from the published description, C99, no tables, byte-order independent; chosen
over SHA-256 for size and speed on a 32-bit CPU; it is a keyed PRF, not a collision-resistant hash, which is all we use it
as). Pool = 128-bit key; every sample re-keys it with two SipHash runs; output = SipHash(pool, counter), then the pool is
ratcheted. Credit counts what the platform vouches for; ready at 64 bits (an estimate, not a measurement).

Honest statement: right after boot outputs are guessable by an attacker who knows the boot time within seconds and the MAC;
first source ports, DNS transaction IDs, DHCP xid and the first ISNs may be predictable. Mitigations: the ISN is a keyed hash of
the 4-tuple (RFC 6528) plus a 4 microsecond clock; the platform wrapper should wait for `net_port_entropy_ready()` before the
first DHCP/DNS/TCP; `net_port_rand_unready_draws()` counts draws made before. Not claimed: cryptographic strength of keys.

## C library needs

From `make libc-list` (objects built with `-ffreestanding -fno-builtin -O0`, `nm -u` minus own symbols), 2026-12-23:
`atoi` (netif.c), `memcmp`, `memcpy`, `memmove`, `memset`, `strlen`, `strncmp`, and from us `net_port_assert`,
`net_port_millis`, `net_port_micros`, `net_port_micros64`. No printf, malloc, qsort, ctype, no 64-bit division helper
(`make ppc-check` fails if a libgcc helper appears). Upstream files include `<string.h>`, `<stdlib.h>` (netif.c) and `<stdio.h>`
(mem.c, ppp_impl.h): the target build uses `source/copland/net/port/freestanding/`. Details: `source/copland/net/port/net_libc.h`.

## Tests

```
cd tests/net/lwip_host
make               # smoke test, plain
make SAN=1         # AddressSanitizer + UBSan
make check         # both
make ppc-check     # PowerPC compile (-mcpu=601 flags of the project Makefile) and link-need check
make be-check      # the smoke test as a big-endian PowerPC program under qemu-ppc-static
make PATCHED=1 check        # the same against build/lwip_patched (pristine copy + patches/); also SAN=1, be-check, ppc-check
make patch-check            # one test per patch: unpatched / patched / patched-without-it table
make verify-manifest        # sha256sum -c of the pristine tree
make libc-list
```

lwIP has process-global state (heap, pools, timers, netif list): two stacks cannot exist in one process, so a TCP
connect / transfer / close between two netifs is not possible in one process. The smoke test only feeds hand-built frames in
and checks the frames that come out. No sockets, no network, no raw sockets.
