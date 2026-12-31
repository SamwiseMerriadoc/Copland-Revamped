/* freestanding/stdlib.h -- only for the Copland PowerPC build. netif.c (netif_find) is the only
 * upstream user, and only of atoi. See net_libc.h. */
#ifndef NET_FREESTANDING_STDLIB_H
#define NET_FREESTANDING_STDLIB_H
int atoi(const char *s);
#endif
