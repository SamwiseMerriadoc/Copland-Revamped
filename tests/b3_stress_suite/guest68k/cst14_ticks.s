| cst14_ticks.s -- k68_ticks in guest/cst_bluebox.c: f() = TickCount() through the A-trap dispatcher.
| Assembled into build/gen/m68k/cst14_ticks.h (68K toolchain, B4).
        .text
        clr.l   -(sp)
        .word   0xA975                  | _TickCount
        move.l  (sp)+,d0
        rts
