/*
 * lwipopts.h (NetStack) -- the project's lwIP options plus what the NetStack itself adds.
 *
 * Found BEFORE source/copland/net/port/lwipopts.h because the NetStack build puts this directory
 * first on the include path; it includes the project file unchanged and then
 *  - switches on the 127.0.0.1 loop interface (LWIP_NETIF_LOOPBACK / LWIP_HAVE_LOOPIF), which the project file leaves
 *    off ("a separate, later decision"); the loop interface is polled by the NetStack itself (NO_SYS=1);
 *  - installs LWIP_HOOK_IP4_INPUT for ns_ping.c (ICMP echo replies; lwIP's core answers echo requests but has no sender and
 *    the project's subset has no raw API);
 *  - lets DHCP hand the DNS servers (option 6) to lwIP's DNS client (LWIP_DHCP_MAX_DNS_SERVERS 2).
 * LWIP_DNS stays ON as in the project file (step C had turned it off for want of strcmp; the port now has one).
 * Nothing in source/copland/net/port/ is edited by this file.
 */
#ifndef NS_LWIPOPTS_H
#define NS_LWIPOPTS_H

#include "../port/lwipopts.h"

/* SO_REUSE: lets tcp_bind ignore TIME_WAIT connections for a pcb with SOF_REUSEADDR (BSD SO_REUSEADDR).  Used for the re-bind of an endpoint whose connection just
 * ended (TLI: the endpoint stays bound to its port; the closing side's old connection sits in TIME_WAIT on that port). */
#undef  SO_REUSE
#define SO_REUSE                   1

#undef  LWIP_NETIF_LOOPBACK
#define LWIP_NETIF_LOOPBACK        1
#undef  LWIP_HAVE_LOOPIF
#define LWIP_HAVE_LOOPIF           1
#undef  LWIP_LOOPBACK_MAX_PBUFS
#define LWIP_LOOPBACK_MAX_PBUFS    0

/* ICMP echo replies are taken by a hook that sees every IPv4 packet first (ns_ping.c); the project has no raw.c and LWIP_RAW stays 0. */
struct pbuf; struct netif;
int ns_ip4_input_hook(struct pbuf *p, struct netif *inp);
#define LWIP_HOOK_IP4_INPUT(p, inp) ns_ip4_input_hook((p), (inp))

#define LWIP_DHCP_MAX_DNS_SERVERS  2

#endif /* NS_LWIPOPTS_H */
