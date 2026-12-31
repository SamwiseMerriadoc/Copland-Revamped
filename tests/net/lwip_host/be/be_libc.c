/*
 * be_libc.c -- just enough runtime to run smoke.c as a static, freestanding PowerPC (big-endian)
 * Linux program under qemu-ppc-static: _start, exit/write system calls, the seven libc functions of
 * net_libc.h, a tiny printf, and the net_port_diag / net_port_assert hooks.
 * Test support only; never part of the product.
 */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include "net_port.h"

extern int main(void);

static long sys3(long n, long a, long b, long c)
{
    register long r0 __asm__("r0") = n;
    register long r3 __asm__("r3") = a;
    register long r4 __asm__("r4") = b;
    register long r5 __asm__("r5") = c;
    __asm__ volatile("sc" : "+r"(r3) : "r"(r0), "r"(r4), "r"(r5)
                     : "memory", "cr0", "r6", "r7", "r8", "r9", "r10", "r11", "r12", "ctr");
    return r3;
}

static void out(const char *s, size_t n) { (void)sys3(4, 1, (long)s, (long)n); }
static void bye(int code) { for (;;) (void)sys3(1, code, 0, 0); }

void _start(void) { bye(main()); }

void *memcpy(void *d, const void *s, size_t n) { unsigned char *a = d; const unsigned char *b = s; size_t i; for (i = 0; i < n; i++) a[i] = b[i]; return d; }
void *memmove(void *d, const void *s, size_t n)
{
    unsigned char *a = d; const unsigned char *b = s; size_t i;
    if (a < b) for (i = 0; i < n; i++) a[i] = b[i];
    else for (i = n; i > 0; i--) a[i - 1] = b[i - 1];
    return d;
}
void *memset(void *d, int c, size_t n) { unsigned char *a = d; size_t i; for (i = 0; i < n; i++) a[i] = (unsigned char)c; return d; }
int memcmp(const void *x, const void *y, size_t n)
{
    const unsigned char *a = x, *b = y; size_t i;
    for (i = 0; i < n; i++) if (a[i] != b[i]) return a[i] < b[i] ? -1 : 1;
    return 0;
}
size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
int strncmp(const char *a, const char *b, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) { if (a[i] != b[i]) return (unsigned char)a[i] < (unsigned char)b[i] ? -1 : 1; if (!a[i]) break; }
    return 0;
}
int atoi(const char *s) { int v = 0; while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0'); return v; }
char *strstr(const char *h, const char *n) { size_t l = strlen(n); for (; *h; h++) if (!strncmp(h, n, l)) return (char *)h; return l ? 0 : (char *)h; }

static void put_num(char *buf, size_t *len, unsigned long v, unsigned base, int zero, int width)
{
    char t[24]; int n = 0, i;
    do { t[n++] = "0123456789abcdef"[v % base]; v /= base; } while (v);
    while (n < width && n < 23) t[n++] = zero ? '0' : ' ';
    for (i = n - 1; i >= 0; i--) buf[(*len)++] = t[i];
}

static int vprintf_tiny(const char *f, va_list ap)
{
    char line[256]; size_t len = 0;
    for (; *f && len < 200; f++) {
        if (*f != '%') { line[len++] = *f; continue; }
        {
            int zero = 0, width = 0;
            f++;
            if (*f == '0') { zero = 1; f++; }
            while (*f >= '0' && *f <= '9') width = width * 10 + (*f++ - '0');
            if (*f == 'l') f++;
            switch (*f) {
            case 'd': { long v = va_arg(ap, int); if (v < 0) { line[len++] = '-'; v = -v; } put_num(line, &len, (unsigned long)v, 10, zero, width); break; }
            case 'u': put_num(line, &len, va_arg(ap, unsigned), 10, zero, width); break;
            case 'x': put_num(line, &len, va_arg(ap, unsigned), 16, zero, width); break;
            case 's': { const char *s = va_arg(ap, const char *); while (*s && len < 240) line[len++] = *s++; break; }
            case '%': line[len++] = '%'; break;
            default: line[len++] = '?'; break;
            }
        }
    }
    out(line, len);
    return (int)len;
}

int printf(const char *fmt, ...) { va_list ap; int r; va_start(ap, fmt); r = vprintf_tiny(fmt, ap); va_end(ap); return r; }
void net_port_diag(const char *fmt, ...) { va_list ap; va_start(ap, fmt); (void)vprintf_tiny(fmt, ap); va_end(ap); }
void net_port_assert(const char *m, const char *file, int line)
{
    printf("lwIP assertion \"%s\" failed at line %d in %s\n", m, line, file);
    bye(99);
}
