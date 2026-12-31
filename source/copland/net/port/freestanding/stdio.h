/* freestanding/stdio.h -- only for the Copland PowerPC build. Upstream mem.c and ppp_impl.h include
 * <stdio.h> unconditionally; with our options nothing from it is used (snprintf appears only in
 * code that LWIP_DEBUG / MEM_OVERFLOW_CHECK enable). Deliberately empty: if a later option needs
 * printf, the build fails here instead of silently linking a printf. */
#ifndef NET_FREESTANDING_STDIO_H
#define NET_FREESTANDING_STDIO_H
#endif
