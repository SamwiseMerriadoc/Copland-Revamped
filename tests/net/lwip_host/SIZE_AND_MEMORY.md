# lwIP on PowerPC: code size and memory

What the lwIP 2.2.1 stack costs in our configuration: `third_party/lwip/2.2.1` with all 20 patches (0001-0013 upstream fixes,
0101-0107 our own), our port files (`source/copland/net/port/`) and `lwipopts.h`, compiled for PowerPC. **Re-measured 2026-12-23 (night) after the
design decisions of that day (see tests/netconf/GIVE_UP_TIMES.md)** (`TCP_MAXRTX 7`, `LWIP_TCP_KEEPALIVE 1` with 60 s / 10 s / 6, `TCP_LISTEN_BACKLOG 1`, section 8); the earlier numbers
(old options, 0001-0014 + 0101-0106, so some differences also come from the changed patch set) are not kept except where a comparison says so. Everything below is
**measured** (object files, `size`, `nm`, a program run under `qemu-ppc-static`) unless it says "estimate".

Reproduce: sizes are read with `size -A` and `nm -S --size-sort` from the objects of `make ppc-check` (built at `-O2`; the `-O1`, `-Os` and profile figures
were recorded with the same flags and another level or define, by a helper script that is not kept), and
`make PATCHED=1 mem-be [MEM_DEFS=... MEM_TAG=...]` (memory in use, `memtest.c`); both in `tests/net/lwip_host/`. Option tests (keep-alive defaults, listen backlog): `make opt-check`.

## 1. Method and limits

- Compiler: `powerpc64-linux-gnu-gcc` (GCC 16.2.1, Fedora cross compiler), flags of `make ppc-check`:
  `-m32 -mbig-endian -mcpu=601 -msoft-float -maix-struct-return -msdata=none -ffixed-r2 -ffixed-r13 -fno-pic -ffreestanding -std=c99`,
  optimisation level as stated. 28 objects: the 24 lwIP files of `LWIP_SRC` (Makefile) and `net_siphash`, `net_port_rand`, `port_sys`,
  `port_copland_time`. No driver, no netif glue, no libc (the libc functions listed below are provided by the Copland side).
- ".text" = code, ".rodata" = constants and strings (assert messages included), ".data/.bss" = static RAM. Not counted because a PEF
  would not load them: debug info, `.eh_frame`, comments. A PEF container adds its own headers and relocations (not measured).
- **The Copland PowerPC build may not use GCC.** Other compilers (and the real flags of the Copland build) give other numbers; the
  GCC numbers are a good first measure, not a promise.
- **libgcc helpers.** At `-O1` and `-O2` the objects need **no** libgcc function (the `ppc-check` target also fails the build if one
  appears). At `-Os` GCC calls out-of-line helpers: `__ashldi3`, `__lshrdi3` (64-bit shifts in `net_siphash.c`, `net_port_rand.c`,
  `port_copland_time.c`) and the register restore routines `_restgpr_14_x` ... `_restgpr_31_x` (every file). So **`-Os` is not usable
  under the "no libgcc helpers" rule unless we supply those routines ourselves** (a few hundred bytes of assembly or C, not written
  here). The `-Os` column is what the stack would weigh then, helpers not included.
- qemu runs the memory test as a 750, not a 601 (instruction set only; sizes of data are the same for both).
- Libc symbols still needed by the objects (all at any level): `atoi memcmp memcpy memmove memset strlen strncmp`, our hooks
  `net_port_assert`, and the Mac calls `UpTime`, `AddDurationToAbsolute` (from `port_copland_time.c`).

## 2. Code size (default profile)

Bytes, patched stack, per object (`size`-style sections summed):

| object | -O1 .text | -O1 .rodata | -Os .text | -Os .rodata | .data | .bss |
|---|---:|---:|---:|---:|---:|---:|
| core/def.o | 924 | 0 | 708 | 0 | 0 | 0 |
| core/dns.o | 6192 | 219 | 3300 | 190 | 0 | 1162 |
| core/inet_chksum.o | 1256 | 150 | 936 | 149 | 0 | 0 |
| core/init.o | 56 | 0 | 52 | 0 | 0 | 0 |
| core/ip.o | 0 | 0 | 0 | 0 | 0 | 24 |
| core/mem.o | 2484 | 495 | 1588 | 479 | 0 | 32800 |
| core/memp.o | 676 | 330 | 560 | 329 | 0 | 20983 |
| core/netif.o | 2808 | 310 | 2064 | 252 | 0 | 12 |
| core/pbuf.o | 6460 | 705 | 4400 | 653 | 0 | 1 |
| core/stats.o | 0 | 0 | 0 | 0 | 0 | 0 |
| core/sys.o | 0 | 0 | 0 | 0 | 0 | 0 |
| core/tcp.o | 10456 | 1619 | 8356 | 1478 | 2 | 26 |
| core/tcp_in.o | 10884 | 1178 | 8152 | 950 | 0 | 56 |
| core/tcp_out.o | 10104 | 1911 | 7588 | 1724 | 0 | 0 |
| core/timeouts.o | 1296 | 306 | 1056 | 303 | 0 | 12 |
| core/udp.o | 3648 | 298 | 2596 | 289 | 2 | 4 |
| ipv4/acd.o | 1908 | 199 | 1480 | 197 | 0 | 0 |
| ipv4/dhcp.o | 11428 | 1200 | 7560 | 731 | 0 | 64 |
| ipv4/etharp.o | 5032 | 550 | 3504 | 516 | 0 | 241 |
| ipv4/icmp.o | 1148 | 288 | 840 | 282 | 0 | 0 |
| ipv4/ip4.o | 2204 | 193 | 1684 | 193 | 0 | 2 |
| ipv4/ip4_addr.o | 1316 | 182 | 1056 | 179 | 0 | 16 |
| ipv4/ip4_frag.o | 0 | 0 | 0 | 0 | 0 | 0 |
| netif/ethernet.o | 628 | 201 | 500 | 198 | 0 | 0 |
| port/net_siphash.o | 1772 | 0 | 1652 | 0 | 0 | 0 |
| port/net_port_rand.o | 1960 | 20 | 1476 | 20 | 0 | 64 |
| port/port_sys.o | 32 | 0 | 4 | 0 | 0 | 0 |
| port/port_copland_time.o | 792 | 0 | 616 | 0 | 0 | 16 |
| **total** | **85464** | **10354** | **61728** | **9112** | **4** | **55483** |

Totals:

| level | .text | .rodata | code + rodata | static RAM (.data + .bss) | libgcc helpers |
|---|---:|---:|---:|---:|---|
| -O1 | 85464 | 10354 | **95818 B = 93.6 KB** | 55487 B = 54.2 KB | none |
| -O2 (what `ppc-check` uses) | 88300 | 9847 | 98147 B = 95.8 KB | 55490 B | none |
| -Os | 61728 | 9112 | 70840 B = 69.2 KB | 55487 B | `__ashldi3 __lshrdi3 _restgpr_*` |
| -O1, `-DNET_NO_ASSERT` | 73092 | 982 | 74074 B = 72.3 KB | 55487 B | none |
| -Os, `-DNET_NO_ASSERT` | 52928 | 461 | 53389 B = 52.1 KB | 55487 B | as -Os |

- **Asserts cost 21.2 KB at -O1** (`LWIP_ASSERT` code and message strings; 17.0 KB at -Os). `lwipopts.h` keeps them on; `-DNET_NO_ASSERT`
  removes them. A stack that is still being tested should keep them on.
- **What the patches cost:** pristine 2.2.1 + port (same options) at -O1 is 93838 B code+rodata, patched 95818 B: **+1980 B (+2.1 %)**;
  at -Os 69691 B vs 70840 B: +1149 B.
- **What the 2026-12-23 option changes cost** (same patched tree, old options against new, section 8): code + rodata **+608 B at -O1**
  (95210 to 95818), +522 B at -Os (70318 to 70840), +704 B at -O2 (97443 to 98147); static RAM +80 B (55407 to 55487).
- Biggest users (-O1 .text): `dhcp.o` 11.4 KB, `tcp_in.o` 10.9 KB, `tcp.o` 10.5 KB, `tcp_out.o` 10.1 KB, `pbuf.o` 6.5 KB, `dns.o` 6.2 KB,
  `etharp.o` 5.0 KB, `udp.o` 3.6 KB. TCP in total (tcp, tcp_in, tcp_out) is 31.4 KB of the 85.5 KB; DHCP + ACD 13.3 KB; DNS 6.2 KB.
  Switching a feature off (for example DNS or DHCP) saves about that much; none is switched off in this profile.

### Top 20 symbols by size, -O1 (functions and data)

| # | bytes | type | symbol | object |
|---:|---:|---|---|---|
| 1 | 32787 | B | `ram_heap` | mem.o |
| 2 | 18387 | B | `memp_memory_PBUF_POOL_base` | memp.o |
| 3 | 5360 | T | `tcp_input` | tcp_in.o |
| 4 | 4012 | t | `tcp_receive` | tcp_in.o |
| 5 | 3516 | t | `dhcp_recv` | dhcp.o |
| 6 | 2740 | T | `tcp_write` | tcp_out.o |
| 7 | 2536 | t | `dns_recv` | dns.o |
| 8 | 1912 | T | `tcp_slowtmr` | tcp.o |
| 9 | 1772 | T | `net_siphash24` | net_siphash.o |
| 10 | 1692 | T | `tcp_output` | tcp_out.o |
| 11 | 1400 | T | `dns_gethostbyname_addrtype` | dns.o |
| 12 | 1347 | B | `memp_memory_TCP_PCB_base` | memp.o |
| 13 | 1264 | T | `udp_input` | udp.o |
| 14 | 1172 | T | `ip4_input` | ip4.o |
| 15 | 1088 | b | `dns_table` | dns.o |
| 16 | 948 | T | `mem_trim` | mem.o |
| 17 | 880 | T | `etharp_query` | etharp.o |
| 18 | 852 | T | `dhcp_coarse_tmr` | dhcp.o |
| 19 | 836 | T | `icmp_input` | icmp.o |
| 20 | 816 | T | `tcp_split_unsent_seg` | tcp_out.o |

### Top 20 symbols by size, -Os

| # | bytes | type | symbol | object |
|---:|---:|---|---|---|
| 1 | 32787 | B | `ram_heap` | mem.o |
| 2 | 18387 | B | `memp_memory_PBUF_POOL_base` | memp.o |
| 3 | 4160 | T | `tcp_input` | tcp_in.o |
| 4 | 3080 | t | `tcp_receive` | tcp_in.o |
| 5 | 1968 | T | `tcp_write` | tcp_out.o |
| 6 | 1652 | T | `net_siphash24` | net_siphash.o |
| 7 | 1636 | T | `tcp_slowtmr` | tcp.o |
| 8 | 1580 | t | `dhcp_recv` | dhcp.o |
| 9 | 1347 | B | `memp_memory_TCP_PCB_base` | memp.o |
| 10 | 1264 | T | `tcp_output` | tcp_out.o |
| 11 | 1088 | b | `dns_table` | dns.o |
| 12 | 1068 | t | `dns_recv` | dns.o |
| 13 | 912 | T | `udp_input` | udp.o |
| 14 | 908 | T | `dns_gethostbyname_addrtype` | dns.o |
| 15 | 800 | T | `ip4_input` | ip4.o |
| 16 | 604 | t | `tcp_close_shutdown` | tcp.o |
| 17 | 588 | T | `icmp_input` | icmp.o |
| 18 | 576 | T | `dhcp_coarse_tmr` | dhcp.o |
| 19 | 568 | T | `ip4addr_aton` | ip4_addr.o |
| 20 | 560 | T | `etharp_input` | etharp.o |

## 3. Static RAM (default profile), exact

Taken from the `.bss` objects of the PowerPC build (`nm -S` lists them; sizes include 3 bytes of alignment slack per pool):

| object | bytes | = |
|---|---:|---|
| `ram_heap` (heap for outgoing data, `MEM_SIZE`) | 32787 | 32768 + 19 bookkeeping |
| `memp_memory_PBUF_POOL_base` | 18387 | 12 x (1516 + 16 pbuf header) = 12 x 1532 |
| `memp_memory_TCP_PCB_base` | 1347 | 8 x 168 (`sizeof(struct tcp_pcb)` = 168 since keep-alive adds `keep_intvl` and `keep_cnt`, was 160) |
| `dns_table` | 1088 | 4 x 272 |
| `memp_memory_TCP_SEG_base` | 515 | 32 x 16 |
| `memp_memory_UDP_PCB_base` | 259 | 8 x 32 |
| `arp_table` | 240 | 10 x 24 |
| `memp_memory_SYS_TIMEOUT_base` | 163 | 10 x 16 |
| `memp_memory_TCP_PCB_LISTEN_base` | 147 | 4 x 36 (was 4 x 32: the listen pcb gains `backlog` and `accepts_pending`) |
| `memp_memory_PBUF_base` | 131 | 8 x 16 |
| everything else (module state, entropy pool, ...) | 423 | |
| **total .bss + .data** | **55487 B = 54.2 KB** | (was 55407 B: +80 B from the two option changes) |

The heap and the pbuf pool are 92 % of it. Not in the table: the stack of the task that calls lwIP, the netif driver's own buffers,
data programs keep. The earlier hand estimate in `lwipopts.h` ("55-60 KB") holds.

## 4. Memory in use (`memtest.c` under qemu-ppc-static, lwIP counters on)

Peer's SYN carries MSS 1460 (like a real peer); peer window 4096; send data is written with `TCP_WRITE_FLAG_COPY`. "In use" = lwIP's own
`used` counters times the PowerPC element sizes. The pools and the heap are static (section 3); this is how much of them is occupied.

| situation (default profile) | heap in use | pools in use | total in use |
|---|---:|---:|---:|
| after `lwip_init`, netif up, nothing open | 0 | 80 B (5 timers) | **80 B** |
| + 1 listening port | 0 | 116 B | 116 B |
| 1 TCP connection open, idle | 0 | 300 B (pcb 168 + listener 36 + 6 timers 96) | **300 B** |
| 1 connection, send buffer full (5840 B queued) | 6160 B | 364 B (4 segments) | 6524 B |
| 8 connections open (the pool limit), all idle but one | 6160 B | 1540 B | 7700 B |
| 16 connections open (measured with `MEMP_NUM_TCP_PCB` 16), all idle but one | 6160 B | 2884 B | 9044 B (+168 B per idle connection) |
| 8 connections, every send buffer written | 30800 B in use, **3 of 7 further `tcp_write` calls failed** | 1796 B | 32596 B |
| 16 connections, every send buffer written | 30800 B in use, 11 of 15 `tcp_write` calls failed | 3140 B | 33940 B |

Findings:

- An **idle connection costs 168 B** (one `tcp_pcb`), no heap. A connection with a full send buffer pins **6160 B** of heap (5840 data +
  4 pbuf headers and allocator overhead): `MEM_SIZE` 32768 holds **5 saturated connections**, not more; the 6th `tcp_write` fails with
  `ERR_MEM` (the connection keeps working, the program must wait for `sent` callbacks). That is the intended behaviour of a fixed heap.
- Received data is not stored in the pbuf pool at rest: the pool entries are only occupied while a frame is processed (counter 0 after
  each frame, high-water mark 1 in these runs), unless a program holds on to received pbufs or segments arrive out of order
  (limited by `TCP_OOSEQ_MAX_PBUFS` 4 / `TCP_OOSEQ_MAX_BYTES` 2920 per connection).
- The send queue needs `MEMP_NUM_TCP_SEG` entries: 4 per saturated connection (5840 / 1460), so 32 entries are enough for 8 saturated connections.
- Reaching 16 connections needs `MEMP_NUM_TCP_PCB` 16 (default 8): +1344 B of static RAM for 8 more.

## 5. What this means on a Power Mac 7100

Facts used: the 7100/80 ships with 8 MB of RAM (known product data, not measured here); the task description names 16-32 MB as the usual test setup;
how much RAM Copland itself needs was **not measured here** and is not claimed.

| quantity | default profile | low-memory profile (section 6) |
|---|---:|---:|
| code + rodata, GCC -O1 (no helpers needed) | 93.6 KB | 93.4 KB |
| static RAM | 54.2 KB | 22.7 KB |
| **both together** | **148 KB** | **116 KB** |
| share of 8 MB | 1.8 % | 1.4 % |
| share of 16 MB | 0.9 % | 0.7 % |
| share of 32 MB | 0.45 % | 0.35 % |
| memory in use with 1 idle connection, nothing queued | 300 B | 300 B |

- The stack is **small against any of these RAM sizes** (under 2 % even with 8 MB); the cost that matters is not lwIP's tables but the
  programs' own buffers and Copland's. Whether 148 KB is "affordable" depends on how much of the 8 MB Copland leaves free, which this
  measurement cannot say. *Estimate:* if Copland's system heap is already tight on 8 MB, the low-memory profile gives back about 31 KB
  (static RAM 54.2 to 22.7 KB) at the price listed in section 6; it does not change the code size. Code size can be cut by about 21 KB with
  `-DNET_NO_ASSERT` (not recommended before the stack is tested) or about 25 KB by `-Os` (needs the helper routines, see section 1).
- *Estimate, not measured:* on a 7100 the built-in Ethernet is 10 Mbit/s (about 1.2 MB/s). TCP window / round trip time bounds the
  rate of one connection (window x 8 / round trip): the default window of 5840 B fills 10 Mbit/s up to a round trip of 4.7 ms, the low-memory
  window of 2920 B up to 2.3 ms; on a LAN (round trip well under 1 ms) both fill the wire, on longer paths the window is the limit (section 6).

## 6. Low-memory profile

`source/copland/net/port/lwipopts_lowmem.h`, selected with `-DNET_LWIPOPTS_PROFILE='"lwipopts_lowmem.h"'` (the default table in `lwipopts.h` is
unchanged and every value there is now `#ifndef`-guarded so a profile can predefine it). Built and measured the same way as the default
(`size -A` on the objects, `make mem-be MEM_DEFS=...`); **not run on a Mac**.

| value | default | low-memory | what the low value costs |
|---|---:|---:|---|
| `MEM_SIZE` | 32768 | 12288 | 3 saturated connections' send data at once (measured: 3 x 3080 B fit, the 4th `tcp_write` fails) instead of 5 |
| `PBUF_POOL_BUFSIZE` x `PBUF_POOL_SIZE` | 1516 x 12 | 512 x 16 | a full frame takes 3 chained buffers (a little more CPU and copying); 8 KB of frames in flight instead of 18 KB |
| `TCP_WND` / `TCP_SND_BUF` | 5840 | 2920 | one connection moves at most window / round trip: |
| | | | at 1 ms: 23 Mbit/s instead of 47 Mbit/s; at 10 ms 2.3 instead of 4.7 Mbit/s; at 50 ms 0.47 instead of 0.93 Mbit/s |
| `TCP_SND_QUEUELEN` | 16 | 8 | lwIP's minimum for this window is 4 |
| `MEMP_NUM_TCP_PCB` | 8 | 4 | 4 connections at once (TIME_WAIT included) |
| `MEMP_NUM_TCP_PCB_LISTEN` | 4 | 2 | 2 listening ports |
| `MEMP_NUM_TCP_SEG` | 32 | 16 | |
| `MEMP_NUM_UDP_PCB` | 8 | 5 | DHCP 1 + DNS 2 + 2 programs |
| `DNS_TABLE_SIZE` | 4 | 2 | 2 names in flight, 2 source ports |
| `ARP_TABLE_SIZE` | 10 | 6 | 6 neighbours |
| `MEMP_NUM_PBUF` | 8 | 4 | |
| `TCP_OOSEQ_MAX_PBUFS` / `_BYTES` | 4 / 2920 | 2 / 1460 | less out-of-order data kept (a lost segment then costs a retransmission of more data) |
| `MEMP_NUM_SYS_TIMEOUT` | int+4 | int+3 | |

Measured result: static RAM **23223 B = 22.7 KB** (heap 12307, pbuf pool 8451, TCP pcbs 675, DNS table 544, TCP segments 259, UDP 163, timers 147, ARP 144, listen pcbs 75, ...) against
55487 B: **-58 %** (-32.3 KB). Memory in use at rest, with 1 idle connection and with 1 full send buffer (3080 B heap) is as in section 4, scaled: 80 B, 300 B, 3412 B.
Code size unchanged (the same functions; 95634 B code + rodata at -O1, 184 B less than the default profile). What stays the same: MSS 1460, DNS name length 256, all protocols, all patches. What it does not protect against:
more concurrent connections than 4 or listeners than 2 are refused (`tcp_new`/`tcp_listen` return NULL; programs see an error), the window arithmetic above
is an upper bound for LAN/Internet paths, not a throughput measurement.

## 7. IP options (`IP_OPTIONS_ALLOWED` 1 instead of 0, patch 0106)

`ip4.o` `.text` bytes, PowerPC, same flags (measured; `-O2` is the `ppc-check` level):

| | -O2 | -Os | -O1 |
|---|---:|---:|---:|
| pristine 2.2.1, option 0 (drop every packet with options) | 2357 | 1888 | 2409 |
| pristine 2.2.1, option 1 (skip options, no parsing) | 2269 | 1880 | 2357 |
| patched tree (0001-0106), option 0 | 2465 | 1966 | 2601 |
| patched tree, option 1 **without** 0106 (options skipped) | 2473 | 1959 | 2549 |
| patched tree, option 1 **with** 0106 (skip, drop LSRR/SSRR/malformed) | 2637 | 2094 | 2745 |

So skipping options costs nothing by itself (+8 B at -O2 compared with dropping them); the **source-route check of patch 0106 costs 164 B at -O2 (135 B at -Os,
196 B at -O1)**. Total change from option 0 to 1 with 0106: +172 B (-O2), +128 B (-Os), +144 B (-O1). No RAM (the check walks the header in place).

NOTE (2026-12-23, night): the numbers of this section were measured before the last revision of patch 0106 and the addition of 0107 and were **not
re-measured**; the whole `ip4.o` is now 2204 B .text at -O1 (0001-0013 + 0101-0107, option 1) in the size report, below the 2745 B of the last row.
Section 7 is therefore out of date in its absolute numbers; the order of the rows is expected to hold.

## 8. Options decided on 2026-12-23: keep-alive, listen backlog, `TCP_MAXRTX`

`lwipopts.h` (both profiles): `TCP_MAXRTX 7`, `TCP_SYNMAXRTX 6`, `LWIP_TCP_KEEPALIVE 1` (defaults 60 s / 10 s / 6, off per connection),
`TCP_LISTEN_BACKLOG 1`. Measured the same way as above, same patched tree (0001-0013 + 0101-0107), old options against new:

| | old options | new options | change |
|---|---:|---:|---:|
| code + rodata, -O1 | 95210 B | 95818 B | **+608 B** (+0.6 %) |
| code + rodata, -Os | 70318 B | 70840 B | +522 B |
| code + rodata, -O2 | 97443 B | 98147 B | +704 B |
| code + rodata, -O1, low-memory profile | 95026 B | 95634 B | +608 B |
| static RAM, default profile | 55407 B | 55487 B | +80 B |
| static RAM, low-memory profile | 23183 B | 23223 B | +40 B |
| `sizeof(struct tcp_pcb)` | 160 B | 168 B | +8 B (keep_intvl, keep_cnt) per connection |
| listen pcb | 32 B | 36 B | +4 B per listener (backlog, accepts_pending) |
| memory in use, 1 idle connection + 1 listener | 288 B | 300 B | +12 B |

The code is the keep-alive timer arithmetic and the listen backlog bookkeeping (`tcp.o` +492 B .text and +72 B .rodata, `tcp_in.o` +44 B .text; no other
object changes; the old and the new baseline were built from trees at paths of equal length because the `__FILE__` strings of the asserts sit in .rodata); the low-memory profile gains the same code. `TCP_MAXRTX` and `TCP_SYNMAXRTX`
change no size.

What the listen backlog does in lwIP 2.2.1 (tested by `patch_tests/o0001_listen_backlog.c`, `make opt-check`; source `tcp.c`, `tcp_in.c`):
a listener counts `accepts_pending`: +1 when a SYN creates a SYN_RCVD pcb, -1 when the handshake completes, +1 again if the accept callback calls
`tcp_backlog_delayed(pcb)` (program has not taken the connection yet), -1 on `tcp_backlog_accepted(pcb)` or when that pcb is closed or aborted. A SYN
that arrives with `accepts_pending >= backlog` is **dropped silently** (no SYN-ACK, no RST): the peer's SYN timer retries, so it is "refused for now",
not "reset". Test: backlog 2, two handshakes held back by the program, the third SYN (and its retransmission) gets nothing; after
`tcp_backlog_accepted` of one connection the third handshake succeeds; aborting a held connection frees its slot too; half-open (SYN_RCVD) pcbs count as
well (so a SYN flood against one listener stops at its backlog instead of draining the pcb pool, but also keeps that one listener busy).
`tcp_listen()` uses the backlog 0xff (no practical limit, same as before the option); `tcp_listen_with_backlog(pcb, 0)` means 1. Compiled with
`TCP_LISTEN_BACKLOG 0` (test `NOBL=1`): the backlog argument is ignored, `tcp_backlog_delayed/accepted` compile to nothing, all three handshakes complete
and the only limit is `MEMP_NUM_TCP_PCB`.
