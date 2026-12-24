| cst14_lin.s -- k68_lin in guest/cst_bluebox.c: int32_t f(a, b) = 3a + b (C stack convention: arguments at
| 4(sp) and 8(sp), result in D0). Assembled into build/gen/m68k/cst14_lin.h (68K toolchain, B4).
        .text
        move.l  4(sp),d0
        move.l  8(sp),d1
        movea.l d0,a1
        add.l   d0,d0
        add.l   a1,d0
        add.l   d1,d0
        rts
