| crt0.S -- start-up code for a single-segment classic 68K program wrapped by tools/mac68k/mk68kapp
| (68K toolchain Phase 3 preparation, B4; 2026-12-23). Preprocessed with the host cc, assembled with GNU as.
|
| Link it FIRST (ld -Ttext=0): mk68kapp's CODE 0 jump table has one entry, offset 0 of CODE 1, so the
| Segment Loader enters at _start. At that point the Segment Loader has made the A5 world: A5 = CurrentA5,
| with the program's globals below it (BELOW_A5 bytes, mk68kapp's argument) and the jump table above.
|
| The program provides:
|   main68k             its main routine (C: void main68k(void))
|   a5_globals_bytes    an absolute symbol (.equ, .globl): how many bytes below A5 it uses, even, at most
|                       BELOW_A5 and at least 256 (the QuickDraw globals, thePort at -4(A5) downwards)
| crt0 clears those bytes (nothing promises that they are zero), starts QuickDraw and the other managers,
| calls main68k and leaves through _ExitToShell.

#include "atraps.h"

        .text
        .globl  _start
_start:
        movea.l a5,a0
        move.l  #a5_globals_bytes,d0
        lsr.l   #1,d0                   | words
1:      clr.w   -(a0)
        subq.l  #1,d0
        bne.s   1b
        .word   kTrapMaxApplZone
        pea     -4(a5)
        .word   kTrapInitGraf           | InitGraf(@thePort)
        .word   kTrapInitFonts
        .word   kTrapInitWindows
        .word   kTrapInitMenus
        .word   kTrapTEInit
        clr.l   -(sp)
        .word   kTrapInitDialogs        | InitDialogs(nil)
        .word   kTrapInitCursor
        bsr.w   main68k
        .word   kTrapExitToShell
