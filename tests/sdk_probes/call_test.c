/*
 * call_test.c -- test of the developer kit's SDK_CallTVector on a PowerPC user-mode emulator
 * ("make sdk-call-test"; needs qemu-ppc-static). No Apple file and no Copland is involved.
 *
 * The target behaves as a CFM routine may: it stores its eight argument registers into the caller's
 * parameter area and its return address at 8(r1), and notes the TOC (r2) it was given.
 * Exit status 0 = all checks passed, otherwise the number of the failed check.
 */
#include "sdk_call.h"

uint32_t toc_seen;
extern void target(void);
extern void target9(void); /* returns the ninth argument word, found where a CFM routine looks for it */

__asm__("    .text\n"
        "    .align 2\n"
        "target9:\n"
        "    lwz 3,56(1)\n"
        "    blr\n");

__asm__("    .text\n"
        "    .align 2\n"
        "target:\n"
        "    mflr 0\n"
        "    stw 0,8(1)\n"
        "    stw 3,24(1)\n"
        "    stw 4,28(1)\n"
        "    stw 5,32(1)\n"
        "    stw 6,36(1)\n"
        "    stw 7,40(1)\n"
        "    stw 8,44(1)\n"
        "    stw 9,48(1)\n"
        "    stw 10,52(1)\n"
        "    lis 11,toc_seen@ha\n"
        "    stw 2,toc_seen@l(11)\n"
        /* result: each argument word as one hexadecimal digit, first argument highest */
        "    slwi 3,3,4\n"
        "    add 3,3,4\n"
        "    slwi 3,3,4\n"
        "    add 3,3,5\n"
        "    slwi 3,3,4\n"
        "    add 3,3,6\n"
        "    slwi 3,3,4\n"
        "    add 3,3,7\n"
        "    slwi 3,3,4\n"
        "    add 3,3,8\n"
        "    slwi 3,3,4\n"
        "    add 3,3,9\n"
        "    slwi 3,3,4\n"
        "    add 3,3,10\n"
        "    li 2,0\n" /* a CFM routine need not keep r2 */
        "    lwz 0,8(1)\n"
        "    mtlr 0\n"
        "    blr\n");

static uint32_t read_r2(void)
{
    uint32_t v;
    __asm__ volatile("mr %0,2" : "=r"(v));
    return v;
}

static __attribute__((noreturn)) void leave(uint32_t status)
{
    register uint32_t number __asm__("r0") = 1; /* exit */
    register uint32_t first __asm__("r3") = status;
    __asm__ volatile("sc" : : "r"(number), "r"(first));
    for (;;) {
    }
}

void _start(void)
{
    static uint32_t tvector[2];
    volatile uint32_t before_word = 0x5AFE5AFEu;
    tvector[0] = (uint32_t)(uintptr_t)target;
    tvector[1] = 0x00C0FFEEu;
    __asm__ volatile("lis 2,0x1234\n\tori 2,2,0x5678");
    uint32_t got = SDK_CallTVector(tvector, 1, 2, 3, 4, 5, 6, 7, 8);
    if (got != 0x12345678u)
        leave(1);
    if (toc_seen != 0x00C0FFEEu)
        leave(2);
    if (read_r2() != 0x12345678u)
        leave(3);
    if (before_word != 0x5AFE5AFEu)
        leave(4);
    static uint32_t tvector9[2];
    tvector9[0] = (uint32_t)(uintptr_t)target9;
    tvector9[1] = 0x00C0FFEEu;
    if (SDK_CallTVector9(tvector9, 1, 2, 3, 4, 5, 6, 7, 8, 0x99u) != 0x99u)
        leave(5);
    if (read_r2() != 0x12345678u)
        leave(6);
    tvector[1] = 0x00C0FFEEu;
    if (SDK_CallTVector9(tvector, 1, 2, 3, 4, 5, 6, 7, 8, 9) != 0x12345678u)
        leave(7);
    leave(0);
}
