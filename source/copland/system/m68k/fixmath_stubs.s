| fixmath_stubs.s -- gFixMathStubs[4][10], the 68K stubs for _Fix2X, _X2Fix, _Frac2X and _X2Frac (in this
| order) installed by source/copland/system/blue_box_68k_exception_vectors.c (FBB-3; 68K toolchain Phase 2
| step 4, B4). The Makefile assembles this file and runs tools/mac68k/stub2h with --rows 4, giving
| build/gen/m68k/fixmath_stubs.h.
|
| _Fix2X / _Frac2X:  PEA result; MOVE.L x,-(SP); _Fix2X; ADDQ.L #4,SP
|   The callee pops only x; the result address stays for the caller. The stub passes both to our native
|   routine as a Pascal procedure (result, x), then pops x and returns.
| _X2Fix / _X2Frac:  CLR.L -(SP); PEA x; _X2Fix; MOVE.L (SP)+,result
|   A Pascal function the callee pops; the stub is only a jump to the descriptor.
|
| Each stub fills one row of 10 words (the jump stubs are padded with zeros). The descriptor address is
| written at install time, into the word named by patch_call (rows 0 and 2) or patch_jump (rows 1 and 3).
| stub2h takes patch offsets from the start of a row, so they are given as differences.

        .macro  call_stub n
call_\n:
        move.l  8(sp),-(sp)             | result address
        move.l  8(sp),-(sp)             | x
        .word   0x4EB9                  | jsr (xxx).L to our routine descriptor
call_address_\n:
        .long   0                       | written at install time
        movea.l (sp)+,a0                | return address (A0 is scratch for Toolbox traps)
        addq.l  #4,sp                   | pop x
        jmp     (a0)
        .endm

        .macro  jump_stub n
jump_\n:
        .word   0x4EF9                  | jmp (xxx).L to our routine descriptor
jump_address_\n:
        .long   0                       | written at install time
        .space  14                      | pad the row to 10 words
        .endm

        .text
        call_stub 0                     | _Fix2X
        jump_stub 1                     | _X2Fix
        call_stub 2                     | _Frac2X
        jump_stub 3                     | _X2Frac

        .set    patch_call, call_address_0 - call_0
        .set    patch_jump, jump_address_1 - jump_1
