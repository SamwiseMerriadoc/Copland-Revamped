/*
 * usb_test_bare.h: the few things the USB tests need from a C library. With -DUSB_TEST_BARE they are here
 * instead (freestanding PowerPC under qemu-ppc). Include once per test program.
 */
#include <stddef.h>
#include <stdint.h>

#ifdef USB_TEST_BARE
#include <stdarg.h>
void *memset(void *d, int c, size_t n)
{
    unsigned char *p = (unsigned char *)d;
    while (n-- > 0u)
        *p++ = (unsigned char)c;
    return d;
}
void *memcpy(void *d, const void *s, size_t n)
{
    unsigned char *p = (unsigned char *)d;
    const unsigned char *q = (const unsigned char *)s;
    while (n-- > 0u)
        *p++ = *q++;
    return d;
}
int memcmp(const void *a, const void *b, size_t n)
{
    const unsigned char *p = (const unsigned char *)a, *q = (const unsigned char *)b;
    for (; n > 0u; n--, p++, q++)
        if (*p != *q)
            return *p - *q;
    return 0;
}
static long system_call(long number, long a, long b, long c)
{
    register long r0 __asm__("r0") = number;
    register long r3 __asm__("r3") = a;
    register long r4 __asm__("r4") = b;
    register long r5 __asm__("r5") = c;
    __asm__ volatile("sc" : "+r"(r0), "+r"(r3), "+r"(r4), "+r"(r5)
                     : : "r6", "r7", "r8", "r9", "r10", "r11", "r12", "cr0", "ctr", "memory");
    return r3;
}
void t_print(const char *text)
{
    long n = 0;
    while (text[n] != '\0')
        n++;
    (void)system_call(4, 1, (long)text, n);
}
/* ---- what the class drivers' tests use besides: enough of printf, strcmp and setjmp ------------- */
int strcmp(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}
/* %d %u %X %c %s, with an optional zero-filled width: what these tests print. */
static size_t t_format(char *to, size_t room, const char *format, va_list list)
{
    size_t at = 0u;
    for (; *format != '\0'; format++) {
        char digits[12];
        const char *text = digits;
        unsigned value = 0u, base = 10u, width = 0u, n = 11u, minus = 0u;
        if (*format != '%') {
            if (at + 1u < room)
                to[at++] = *format;
            continue;
        }
        for (format++; *format >= '0' && *format <= '9'; format++)
            width = width * 10u + (unsigned)(*format - '0');
        digits[11] = '\0';
        if (*format == 's') {
            text = va_arg(list, const char *);
        } else if (*format == 'c') {
            digits[10] = (char)va_arg(list, int);
            text = digits + 10;
        } else {
            if (*format == 'd') {
                int v = va_arg(list, int);
                minus = v < 0 ? 1u : 0u;
                value = minus != 0u ? 0u - (unsigned)v : (unsigned)v;
            } else {
                value = va_arg(list, unsigned);
                base = *format == 'X' ? 16u : 10u;
            }
            do {
                digits[--n] = "0123456789ABCDEF"[value % base];
                value /= base;
            } while (value != 0u);
            while (11u - n < width && n > 1u)
                digits[--n] = '0';
            if (minus != 0u)
                digits[--n] = '-';
            text = digits + n;
        }
        while (*text != '\0' && at + 1u < room)
            to[at++] = *text++;
    }
    if (room != 0u)
        to[at] = '\0';
    return at;
}
int snprintf(char *to, size_t room, const char *format, ...)
{
    va_list list;
    size_t n;
    va_start(list, format);
    n = t_format(to, room, format, list);
    va_end(list);
    return (int)n;
}
int printf(const char *format, ...)
{
    char line[512];
    va_list list;
    size_t n;
    va_start(list, format);
    n = t_format(line, sizeof line, format, list);
    va_end(list);
    t_print(line);
    return (int)n;
}
/* The compiler's own: enough for the stand-in kernel, which leaves a task with longjmp. */
typedef void *jmp_buf[5];
#define setjmp(b) __builtin_setjmp(b)
#define longjmp(b, v) __builtin_longjmp(b, 1)
#ifdef USB_TEST_BARE_HEAP
#define T_BLOCKS 40u      /* the stop test keeps a unit and its buffer per place */
#define T_BLOCK  (68u * 1024u)
static unsigned char t_heap[T_BLOCKS][T_BLOCK] __attribute__((aligned(8)));
static unsigned char t_used[T_BLOCKS];
void *malloc(size_t size)
{
    uint32_t i;
    for (i = 0u; i < T_BLOCKS && size <= T_BLOCK; i++)
        if (t_used[i] == 0u) {
            t_used[i] = 1u;
            return t_heap[i];
        }
    return NULL;
}
void free(void *p)
{
    if (p != NULL)
        t_used[(size_t)((unsigned char *)p - &t_heap[0][0]) / T_BLOCK] = 0u;
}
#endif
#ifdef USB_TEST_BARE_MAIN
int main(void);
void _start(void);
void _start(void)
{
    (void)system_call(1, (long)main(), 0, 0);
}
#endif
#else
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void t_print(const char *text) { fputs(text, stdout); }
#endif
