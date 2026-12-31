/*
 * lwipopts_lowmem.h -- the LOW-MEMORY profile for lwipopts.h (project file, not upstream).
 *
 * Select with  -DNET_LWIPOPTS_PROFILE='"lwipopts_lowmem.h"'  (it only predefines values of the sizing table in
 * lwipopts.h; everything not set here keeps its default). Purpose: a stack that fits in about 30 KB of static
 * RAM instead of about 55 KB, for a Mac with very little free memory. What it costs is written next to each
 * value and measured in tests/net/lwip_host/SIZE_AND_MEMORY.md. Nothing here has been run on a Mac.
 *
 * name                     default  low     cost of the low value
 * MEM_SIZE                 32768    12288   send data of at most ~3 busy connections at once (2920 B + pbuf overhead each)
 * PBUF_POOL_BUFSIZE        1516     512     a 1514-byte frame needs 3 chained buffers (a little more CPU); headers fit in the first
 * PBUF_POOL_SIZE           12       16      16 x 512 = 8 KB of received data in flight (about 5 full frames), was 12 x 1516
 * MEMP_NUM_PBUF            8        4       fewer zero-copy (ROM/REF) pbufs at once
 * MEMP_NUM_TCP_PCB         8        4       4 connections at once (TIME_WAIT included)
 * MEMP_NUM_TCP_PCB_LISTEN  4        2       2 listening ports
 * MEMP_NUM_TCP_SEG         32       16      TCP_SND_QUEUELEN (8) for one busy sender + room for ooseq
 * MEMP_NUM_UDP_PCB         8        5       DHCP 1 + DNS 2 + 2 for programs
 * ARP_TABLE_SIZE           10       6       6 neighbours cached
 * DNS_TABLE_SIZE           4        2       2 names in flight (also 2 source ports)
 * MEMP_NUM_SYS_TIMEOUT     int+4    int+3   one timer fewer for our code
 * TCP_WND                  5840     2920    receive window 2 MSS: bulk receive on a path with round trip r is at most
 *                                           2920/r (23 Mbit/s at 1 ms, 2.3 Mbit/s at 10 ms) instead of 5840/r
 * TCP_SND_BUF              5840     2920    same bound for sending
 * TCP_SND_QUEUELEN         16       8       lwIP needs >= 2*TCP_SND_BUF/TCP_MSS = 4; 8 allows small writes to queue
 * TCP_OOSEQ_MAX_PBUFS      4        2       out-of-order data pinned per connection
 * TCP_OOSEQ_MAX_BYTES      2920     1460    ditto
 * (TCP_MSS stays 1460 and DNS_MAX_NAME_LENGTH stays 256: smaller values would break full-size frames and legal names.)
 * The give-up and keep-alive options (TCP_MAXRTX 7, TCP_SYNMAXRTX 6, LWIP_TCP_KEEPALIVE 1 with 60 s / 10 s / 6, TCP_LISTEN_BACKLOG 1) are not part of the
 * sizing table: they are set in lwipopts.h and are the same in both profiles.
 */
#ifndef NET_LWIPOPTS_LOWMEM_H
#define NET_LWIPOPTS_LOWMEM_H

#define MEM_SIZE                   12288
#define PBUF_POOL_BUFSIZE          512
#define PBUF_POOL_SIZE             16
#define MEMP_NUM_PBUF              4
#define MEMP_NUM_TCP_PCB           4
#define MEMP_NUM_TCP_PCB_LISTEN    2
#define MEMP_NUM_TCP_SEG           16
#define MEMP_NUM_UDP_PCB           5
#define ARP_TABLE_SIZE             6
#define DNS_TABLE_SIZE             2
#define MEMP_NUM_SYS_TIMEOUT       (LWIP_NUM_SYS_TIMEOUT_INTERNAL + 3)
#define TCP_WND                    (2 * 1460)
#define TCP_SND_BUF                (2 * 1460)
#define TCP_SND_QUEUELEN           8
#define TCP_OOSEQ_MAX_PBUFS        2
#define TCP_OOSEQ_MAX_BYTES        1460

#endif /* NET_LWIPOPTS_LOWMEM_H */
