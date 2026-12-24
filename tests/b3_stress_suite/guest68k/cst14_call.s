| cst14_call.s -- k68_call in guest/cst_bluebox.c: f(upp, x) = upp(x) + 1 (68K -> Mixed Mode -> PowerPC;
| C stack convention). Assembled into build/gen/m68k/cst14_call.h (68K toolchain, B4).
        .text
        move.l  8(sp),-(sp)             | push x
        movea.l 8(sp),a0                | upp
        jsr     (a0)
        addq.l  #4,sp
        addq.l  #1,d0
        rts
