/* be_shims.c -- big-endian check only: a bump allocator (free is a no-op; the mock counts live blocks itself), abort, setvbuf stubs. */
#include <stddef.h>
#include <stdint.h>
#include "stdio.h"

static uint8_t g_arena[24u * 1024u * 1024u] __attribute__((aligned(16)));
static size_t g_used;

void *malloc(size_t n)
{
    void *p;
    n = (n + 15u) & ~(size_t)15u;
    if (g_used + n > sizeof g_arena) { printf("be_shims: arena exhausted\n"); return NULL; }
    p = g_arena + g_used;
    g_used += n;
    return p;
}
void *calloc(size_t n, size_t m) { return malloc(n * m); }     /* the arena is zero at start and memory is never reused */
void free(void *p) { (void)p; }
extern void be_exit(int code);
void abort(void) { be_exit(98); for (;;) { } }

void be_exit(int code)
{
    register long r0 __asm__("r0") = 1;
    register long r3 __asm__("r3") = code;
    __asm__ volatile("sc" : "+r"(r3) : "r"(r0) : "memory", "cr0", "r4", "r5", "r6", "r7", "r8", "r9", "r10", "r11", "r12", "ctr");
}
