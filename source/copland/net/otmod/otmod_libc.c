/*
 * otmod_libc.c -- the C library functions the module's objects need (lwIP, NetStack, TPI), written here so the fragment imports nothing
 * for them (net_libc.h lists the needs; BootUtilities is a system library and not assured to be reachable from the OT kernel task).
 * Freestanding C99.  Compiled with -fno-builtin -fno-tree-loop-distribute-patterns so no loop turns back into a call to itself.
 */
#include <stddef.h>
#include <stdint.h>

#pragma GCC optimize("no-tree-loop-distribute-patterns")

void *memcpy(void *d, const void *s, size_t n)
{
    unsigned char *dp = (unsigned char *)d;
    const unsigned char *sp = (const unsigned char *)s;
    if ((((uintptr_t)dp | (uintptr_t)sp) & 3u) == 0u) {
        uint32_t *dw = (uint32_t *)(void *)dp;
        const uint32_t *sw = (const uint32_t *)(const void *)sp;
        while (n >= 4u) { *dw++ = *sw++; n -= 4u; }
        dp = (unsigned char *)dw;
        sp = (const unsigned char *)sw;
    }
    while (n-- != 0u) *dp++ = *sp++;
    return d;
}

void *memmove(void *d, const void *s, size_t n)
{
    unsigned char *dp = (unsigned char *)d;
    const unsigned char *sp = (const unsigned char *)s;
    if (dp == sp || n == 0u) return d;
    if (dp < sp || dp >= sp + n) {
        while (n-- != 0u) *dp++ = *sp++;
    } else {
        dp += n;
        sp += n;
        while (n-- != 0u) *--dp = *--sp;
    }
    return d;
}

void *memset(void *d, int c, size_t n)
{
    unsigned char *dp = (unsigned char *)d;
    unsigned char b = (unsigned char)c;
    if (((uintptr_t)dp & 3u) == 0u && n >= 4u) {
        uint32_t w = (uint32_t)b * 0x01010101u;
        uint32_t *dw = (uint32_t *)(void *)dp;
        while (n >= 4u) { *dw++ = w; n -= 4u; }
        dp = (unsigned char *)dw;
    }
    while (n-- != 0u) *dp++ = b;
    return d;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *x = (const unsigned char *)a, *y = (const unsigned char *)b;
    while (n-- != 0u) {
        if (*x != *y) return (int)*x - (int)*y;
        x++;
        y++;
    }
    return 0;
}

size_t strlen(const char *s)
{
    size_t n = 0;
    while (s[n] != '\0') n++;
    return n;
}

int strncmp(const char *a, const char *b, size_t n)
{
    while (n-- != 0u) {
        unsigned char x = (unsigned char)*a++, y = (unsigned char)*b++;
        if (x != y) return (int)x - (int)y;
        if (x == 0u) break;
    }
    return 0;
}

/* atoi: only the one to three digit unit number of "en0" (net_libc.h) */
int atoi(const char *s)
{
    int v = 0, neg = 0;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '-') { neg = 1; s++; } else if (*s == '+') s++;
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; }
    return neg ? -v : v;
}
