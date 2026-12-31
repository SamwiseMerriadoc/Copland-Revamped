/*
 * lwipopts.h -- lwIP 2.2.1 configuration for Copland Revamped (project file, not upstream).
 *
 * Proposals for a 32 MB Mac with a minimum-memory goal. Every number is in the table directly
 * below and can be changed by the owner; everything after the table only follows from it.
 * Nothing here has been measured on a Mac: the static RAM figure is arithmetic from the table
 * and is checked by a later measurement, not claimed.
 *
 * One task owns the whole stack (NO_SYS=1): lwIP is not thread safe and is never called from an
 * interrupt handler; frames and timers are handed to that one task.
 */
#ifndef NET_LWIPOPTS_H
#define NET_LWIPOPTS_H

#include <stdint.h>
#include "net_port.h"

/* ==============================  SIZING TABLE (the proposals)  ==============================
 *
 * name                     value   reason
 * MEM_ALIGNMENT            4       PowerPC target: 32-bit pointers, 4 keeps pools small (8 on a 64-bit host, see below)
 * TCP_MSS                  1460    1500-byte Ethernet MTU - 20 (IP) - 20 (TCP)
 * MEM_SIZE                 32768   heap for outgoing data (PBUF_RAM): TCP send buffers (5840 each at saturation),
 *                                  DHCP/DNS/ICMP replies. 32 KB carries ~4 saturated connections; the rest queue
 * PBUF_POOL_BUFSIZE        1516    one received frame in one buffer: 1460+40+14 rounded to 4 (no chain walking)
 * PBUF_POOL_SIZE           12      4 x MSS window of one busy connection + out-of-order + ARP/ICMP bursts (~18 KB)
 * MEMP_NUM_PBUF            8       ROM/REF pbufs only (zero-copy sends and pbuf_take of static data); small
 * MEMP_NUM_TCP_PCB         8       simultaneous open connections incl. TIME_WAIT (a Mac is a client, mostly)
 * MEMP_NUM_TCP_PCB_LISTEN  4       a few listening servers (file sharing style programs)
 * MEMP_NUM_TCP_SEG         32      TCP_SND_QUEUELEN (16) for one busy sender + room for ooseq and a second connection
 * MEMP_NUM_UDP_PCB         8       DHCP 1 + DNS source ports 4 (randomised per query) + 3 for programs
 * ARP_TABLE_SIZE           10      one LAN segment; entries are 28 bytes, so 10 is cheap (upstream default)
 * DNS_TABLE_SIZE           4       outstanding or cached names; also the number of DNS source ports
 * DNS_MAX_NAME_LENGTH      256     full RFC 1035 name (upstream default); 4 entries x 256 = 1 KB
 * MEMP_NUM_SYS_TIMEOUT     internal+4  one per module that arms a timer (LWIP_NUM_SYS_TIMEOUT_INTERNAL) + 4 for our code
 * TCP_WND                  5840    4 x MSS receive window: enough for a 10/100 LAN without window scaling
 * TCP_SND_BUF              5840    4 x MSS send buffer (see MEM_SIZE)
 * TCP_SND_QUEUELEN         16      >= 2*TCP_SND_BUF/TCP_MSS (=8) required by lwIP; 16 allows small writes to queue
 * TCP_OOSEQ_MAX_PBUFS      4       caps out-of-order data per connection (memory pinned by an attacker)
 * TCP_OOSEQ_MAX_BYTES      2920    2 x MSS, same reason
 * LWIP_NETIF count         up to 3 (MEMP_NUM_NETIF is not in the pool; netifs are caller-owned storage)
 *
 * Static RAM at rest (arithmetic, upstream struct sizes not yet measured):
 *   heap 32768 + pbuf pool 12 x (1516 + ~16) = ~18.4 KB + pcbs, segs, timers, tables: a few KB
 *   => about 55-60 KB, well under the 128 KB limit.
 */
/* A profile may predefine any value of this table (every one below is #ifndef-guarded):
 *   -DNET_LWIPOPTS_PROFILE='"lwipopts_lowmem.h"'   the low-memory profile (see tests/net/lwip_host/SIZE_AND_MEMORY.md)
 * Without it the table below is the default profile. */
#ifdef NET_LWIPOPTS_PROFILE
#  include NET_LWIPOPTS_PROFILE
#endif

#if UINTPTR_MAX > 0xffffffffu
#  define MEM_ALIGNMENT            8   /* host tests on a 64-bit machine: pool elements hold 8-byte pointers (UBSan found 4 wrong) */
#else
#  define MEM_ALIGNMENT            4   /* the PowerPC target (32-bit pointers) */
#endif
#ifndef TCP_MSS
#define TCP_MSS                    1460
#endif
#ifndef MEM_SIZE
#define MEM_SIZE                   32768
#endif
#ifndef PBUF_POOL_BUFSIZE
#define PBUF_POOL_BUFSIZE          1516
#endif
#ifndef PBUF_POOL_SIZE
#define PBUF_POOL_SIZE             12
#endif
#ifndef MEMP_NUM_PBUF
#define MEMP_NUM_PBUF              8
#endif
#ifndef MEMP_NUM_TCP_PCB
#define MEMP_NUM_TCP_PCB           8
#endif
#ifndef MEMP_NUM_TCP_PCB_LISTEN
#define MEMP_NUM_TCP_PCB_LISTEN    4
#endif
#ifndef MEMP_NUM_TCP_SEG
#define MEMP_NUM_TCP_SEG           32
#endif
#ifndef MEMP_NUM_UDP_PCB
#define MEMP_NUM_UDP_PCB           8
#endif
#ifndef ARP_TABLE_SIZE
#define ARP_TABLE_SIZE             10
#endif
#ifndef DNS_TABLE_SIZE
#define DNS_TABLE_SIZE             4
#endif
#ifndef DNS_MAX_NAME_LENGTH
#define DNS_MAX_NAME_LENGTH        256
#endif
#ifndef MEMP_NUM_SYS_TIMEOUT
#define MEMP_NUM_SYS_TIMEOUT       (LWIP_NUM_SYS_TIMEOUT_INTERNAL + 4)
#endif
#ifndef TCP_WND
#define TCP_WND                    (4 * TCP_MSS)
#endif
#ifndef TCP_SND_BUF
#define TCP_SND_BUF                (4 * TCP_MSS)
#endif
#ifndef TCP_SND_QUEUELEN
#define TCP_SND_QUEUELEN           16
#endif
#ifndef TCP_OOSEQ_MAX_PBUFS
#define TCP_OOSEQ_MAX_PBUFS        4
#endif
#ifndef TCP_OOSEQ_MAX_BYTES
#define TCP_OOSEQ_MAX_BYTES        (2 * TCP_MSS)
#endif

/* ==============================  structure of the stack  ============================== */

/* one task owns lwIP; no semaphores, mailboxes, threads, sockets, netconn or netif API */
#define NO_SYS                     1
#define SYS_LIGHTWEIGHT_PROT       0   /* no interrupt/other-task access to pools, so no sys_arch_protect() */
#define LWIP_TCPIP_CORE_LOCKING    0
#define LWIP_SOCKET                0
#define LWIP_NETCONN               0
#define LWIP_NETIF_API             0
#define LWIP_COMPAT_SOCKETS        0
#define LWIP_POSIX_SOCKETS_IO_NAMES 0
#define LWIP_TIMERS                1
#define LWIP_ALTCP                 0
#define LWIP_SNMP                  0
#define LWIP_MIB2_CALLBACKS        0
#define LWIP_AUTOIP                0
#define LWIP_IGMP                  0
#define LWIP_RAW                   0
#define LWIP_ERRNO_STDINCLUDE      0

/* protocols */
#define LWIP_IPV4                  1
#define LWIP_IPV6                  0   /* the switch stays; nothing else may assume it is 0 */
#define LWIP_TCP                   1
#define LWIP_UDP                   1
#define LWIP_UDPLITE               0
#define LWIP_ICMP                  1
#define LWIP_ARP                   1
#define LWIP_ETHERNET              1
#define LWIP_DHCP                  1   /* DHCP also runs the address-conflict check (acd.c) before binding */
#define LWIP_DNS                   1
#define LWIP_NETIF_HOSTNAME        1   /* DHCP option 12: the Mac's computer name */
#define LWIP_NETIF_STATUS_CALLBACK 1
#define LWIP_NETIF_LINK_CALLBACK   1
#define LWIP_HAVE_LOOPIF           0   /* 127.0.0.1 is a separate, later decision */
#define LWIP_NETIF_LOOPBACK        0

/* IP: fragments are dropped (matches tests/netconf: policy_reassemble=0); options are skipped, source routing (LSRR/SSRR) and malformed option lists are dropped (patch 0106) */
#define IP_REASSEMBLY              0
#define IP_FRAG                    0
#define IP_FORWARD                 0
#define IP_OPTIONS_ALLOWED         1
#define IP_DEFAULT_TTL             64
#define LWIP_BROADCAST_PING        0
#define LWIP_MULTICAST_PING        0
#define ETHARP_TRUST_IP_MAC        0   /* never learn a MAC from an IP packet, only from ARP */
#define ETHARP_SUPPORT_VLAN        0
#define ETHARP_SUPPORT_STATIC_ENTRIES 0
#define ETH_PAD_SIZE               0
#define LWIP_ICMP_ECHO_CHECK_INPUT_PBUF_LEN 1

/* TCP: no timestamps, no window scaling, no SACK (smaller, simpler, less to attack) */
#define LWIP_TCP_TIMESTAMPS        0
#define LWIP_WND_SCALE             0
#define LWIP_TCP_SACK_OUT          0
#define TCP_QUEUE_OOSEQ            1
#define LWIP_TCP_KEEPALIVE         1   /* per-connection idle/interval/count (pcb->keep_idle, keep_intvl, keep_cnt: +8 bytes per pcb) */
#define TCP_LISTEN_BACKLOG         1   /* listeners count pending connections (SYN_RCVD + accepted-but-not-yet-taken) against a backlog; see below */
#define LWIP_CALLBACK_API          1

/* Give-up times (tests/netconf/GIVE_UP_TIMES.md, design decision, see GIVE_UP_TIMES.md):
 *  - TCP_MAXRTX 7: data is given up after about 190 s (warm LAN connection, 1.5 s base RTO) to 381 s (cold, 3 s base), always above
 *    RFC 1122 4.2.3.5's R2 >= 100 s (lwIP default 12 = 19-38 minutes; 6 would be 94.5 s warm = too short).
 *  - TCP_SYNMAXRTX 6 (the lwIP default, written down so it cannot drift): a SYN is retried 6 times; with patch 0105 (SYN back-off) that
 *    is 3 x (2^6 - 1) = 189 s >= RFC 1122's 180 s. WITHOUT patch 0105 lwIP gives up after 18 s whatever this value is.
 *  - Keep-alive is available (LWIP_TCP_KEEPALIVE 1) but OFF for every connection: SOF_KEEPALIVE is not set unless the program sets it
 *    (RFC 1122 4.2.3.6: default off). Defaults for a connection that turns it on: first probe after 60 s idle, then every 10 s,
 *    6 probes: a lost peer is reported (ERR_ABRT) after 60 + 6 x 10 = 120 s. Values are in milliseconds; a program may change
 *    pcb->keep_idle / keep_intvl / keep_cnt per connection. Probe timing is quantised by the 500 ms slow timer.
 *  - TCP_LISTEN_BACKLOG 1: tcp_listen() gives the default backlog 0xff (= no practical limit, same as before); a server that wants a
 *    limit calls tcp_listen_with_backlog(). Pending connections (SYN_RCVD, and accepted ones the program holds back with
 *    tcp_backlog_delayed() until tcp_backlog_accepted()) count against it; a SYN over the limit is dropped silently (no SYN-ACK, no RST). */
#define TCP_MAXRTX                 7
#define TCP_SYNMAXRTX              6
#define TCP_KEEPIDLE_DEFAULT       60000UL   /* ms */
#define TCP_KEEPINTVL_DEFAULT      10000UL   /* ms */
#define TCP_KEEPCNT_DEFAULT        6U

/* memory: fixed pools, no libc malloc */
#define MEM_LIBC_MALLOC            0
#define MEMP_MEM_MALLOC            0
#define MEM_USE_POOLS              0

/* checksums: generated and verified in software for every protocol; no offload */
#define CHECKSUM_GEN_IP            1
#define CHECKSUM_GEN_UDP           1
#define CHECKSUM_GEN_TCP           1
#define CHECKSUM_GEN_ICMP          1
#define CHECKSUM_CHECK_IP          1
#define CHECKSUM_CHECK_UDP         1
#define CHECKSUM_CHECK_TCP         1
#define CHECKSUM_CHECK_ICMP        1
#define LWIP_CHECKSUM_CTRL_PER_NETIF 0
#define LWIP_CHECKSUM_ON_COPY      0

/* DNS: random transaction ID, random source port per request, one outstanding request per name.
 * DNS_RAND_TXID is LWIP_RAND (upstream default when RAND_XID is on); the source port comes from
 * the same generator, accepted range 1024..65535 (upstream default, 16 bits of choice). */
#define LWIP_DNS_SECURE            7   /* RAND_XID | NO_MULTIPLE_OUTSTANDING | RAND_SRC_PORT */
#define DNS_LOCAL_HOSTLIST         0

/* randomness and sequence numbers: net_port_rand.c (see the entropy statement there) */
#define LWIP_RAND()                net_port_rand32()
#define LWIP_HOOK_TCP_ISN(lip, lport, rip, rport) net_port_tcp_isn((lip), (lport), (rip), (rport))

/* statistics: off; -DNET_LWIP_STATS turns the counters on for measurement */
#ifdef NET_LWIP_STATS
#  define LWIP_STATS               1
#  define LWIP_STATS_DISPLAY       0
#else
#  define LWIP_STATS               0
#endif

/* asserts stay on; -DNET_NO_ASSERT removes them for a size measurement */
#ifdef NET_NO_ASSERT
#  define LWIP_NOASSERT            1
#endif

/* no debug printing (LWIP_DEBUG undefined) */

#endif /* NET_LWIPOPTS_H */
