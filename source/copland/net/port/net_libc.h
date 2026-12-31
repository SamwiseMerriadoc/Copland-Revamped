/*
 * net_libc.h -- the C library functions that lwIP 2.2.1 (our subset) and our port files need.
 *
 * The Copland target is freestanding: no libc. Result of `make libc-list` in tests/net/lwip_host
 * (every object compiled with -ffreestanding -fno-builtin -O0, `nm -u` minus the symbols the
 * objects define themselves; generated list in tests/net/lwip_host/libc_needed.txt):
 *
 *   function  used by (upstream file)                              Copland source
 *   memcpy    dns, pbuf, tcp, tcp_out, ethernet, acd, etharp, icmp  BootUtilities (imported by config/pef/local_diagnostics.json)
 *   memmove   def (lwip_strnstr-style helpers)                       own C99 loop
 *   memset    dns, mem, netif, tcp, udp, dhcp                        BootUtilities (config/pef import lists, see below)
 *   memcmp    ethernet, acd                                          own C99 loop
 *   strlen    def, dns, pbuf, dhcp                                   BootUtilities (named from driver imports)
 *   strncmp   def                                                    BootUtilities (same)
 *   strcmp    dns (the "localhost" test, LWIP_HAVE_LOOPIF)                   own, net_libc.c (4 lines; a BootUtilities export is not known)
 *   atoi      netif (netif_find: `#include <stdlib.h>`)              own, 6 lines; 7-digit numbers never needed:
 *                                                                    only the 1-3 digit unit number of "en0"
 *
 * plus two things that are not libc: net_port_assert (net_port.h) and, from port_sys.c/net_port_rand.c,
 * net_port_millis / net_port_micros / net_port_micros64.
 *
 * Every other libc function is absent from the generated list and must stay absent: printf family,
 * malloc/free, qsort, rand, time, errno, ctype (LWIP_NO_CTYPE_H=1), math. strncpy is NOT needed.  (strcmp was added for the NetStack: the DNS client of step D.)
 * The build (`make ppc-check`) also fails if the PowerPC objects need a libgcc helper such as
 * __udivdi3 (64-bit division).
 *
 * Headers: the upstream sources include <string.h> and (netif.c) <stdlib.h>. <stddef.h>, <stdint.h>,
 * <limits.h>, <stdarg.h> are compiler headers and exist freestanding. For the two others the target
 * build adds `-I source/copland/net/port/freestanding`, whose string.h / stdlib.h declare only the
 * functions above. The host build uses the system headers.
 *
 * VERIFIED in this worktree: config/pef/*.json import memcpy (and the lines above name memset) from
 * BootUtilities. NOT verified here: strlen, strncmp (named in the task from driver imports), and that
 * memmove and memcmp exist in BootUtilities at all; until checked, the glue supplies them.
 */
#ifndef NET_LIBC_H
#define NET_LIBC_H
/* intentionally no declarations: see freestanding/string.h and freestanding/stdlib.h */
#endif
