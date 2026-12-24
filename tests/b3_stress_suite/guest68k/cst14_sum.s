| cst14_sum.s -- k68_sum in guest/cst_bluebox.c: f(n) = n + (n-1) + ... + 1 for n > 0, mod 2^32 (C stack
| convention). Assembled into build/gen/m68k/cst14_sum.h (68K toolchain, B4).
        .text
        move.l  4(sp),d1
        moveq   #0,d0
1:      add.l   d1,d0
        subq.l  #1,d1
        bne.s   1b
        rts
