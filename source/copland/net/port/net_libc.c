/*
 * net_libc.c -- the one libc function the freestanding Copland build needs that nothing else provides: strcmp.
 *
 * lwIP's dns.c calls strcmp(hostname, "localhost") when the loop interface is on (LWIP_HAVE_LOOPIF).  Compiled only for
 * the PowerPC target and the big-endian check (tests/net/stack Makefile: ppc-check, be-check); the host build uses the
 * system's strcmp and does not link this file.  tests/net/stack/ns_tests.c compiles it under another name
 * (-Dstrcmp=net_port_strcmp_test) and compares it with the system strcmp.
 * Like the C standard: bytes are compared as unsigned char.
 */
#include <stddef.h>

int strcmp(const char *a, const char *b)
{
    const unsigned char *x = (const unsigned char *)a, *y = (const unsigned char *)b;
    while (*x != 0 && *x == *y) { x++; y++; }
    return (int)*x - (int)*y;
}
