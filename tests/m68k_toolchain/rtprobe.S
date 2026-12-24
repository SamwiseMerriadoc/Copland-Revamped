| rtprobe.S -- "M68K RT Probe": uses crt0.S, both directions of pascal.inc and every trap of atraps.h
| (68K toolchain Phase 3 preparation, B4; 2026-12-23). Assembler only; no C compiler is needed. To run on
| Copland's Blue Box and on System 7.5.5. It draws one line per test in a window and keeps the same lines in
| the text file "M68K RT Log" (default directory), rewritten after every line so that a crash leaves the
| earlier ones. It ends after a click or 10 seconds.
|
| A failed test shows "FAIL" and a hex mask of the failed checks (bit numbers are given at each check).
| The "C functions" here are assembler written to GCC's m68k convention (arguments at 4(sp), 8(sp), ...).

#include "atraps.h"
#include "pascal.inc"

| A5-relative globals; -256(a5) and above belong to QuickDraw.
        .equ    a5_globals_bytes, 2048
        .globl  a5_globals_bytes
        .equ    g_log,    -1280         | 1024 bytes of log text
        .equ    g_loglen, -1282         | word
        .equ    g_passes, -1284         | word
        .equ    g_fails,  -1286         | word
        .equ    g_y,      -1288         | word: next line in the window
        .equ    g_win,    -1292         | long
        .equ    g_pb,     -1420         | 128-byte parameter block
        .equ    g_line,   -1500         | Pascal string being built (80 bytes)
        .equ    g_procs,  -1556         | QDProcs (13 pointers, 52 bytes)
        .equ    g_rec,    -1596         | 8 longs a callback records into
        .equ    g_calls,  -1598         | word: callbacks made
        .equ    g_a5ok,   -1600         | word: callbacks entered with A5 = CurrentA5
        .equ    CurrentA5, 0x904
        .equ    grafProcsOff, 104       | in a GrafPort

| CHECK bit: set bit \bit of D7 unless the preceding compare was equal.
        .macro  CHECK bit
        beq.s   90f
        bset    #\bit,d7
90:
        .endm

| SEED / CHECKSEED: D3-D6 and A2-A4 must survive a call, and SP (kept in A6) must balance.
        .macro  SEED
        move.l  #0x33333333,d3
        move.l  #0x44444444,d4
        move.l  #0x55555555,d5
        move.l  #0x66666666,d6
        movea.l #0x22222222,a2
        movea.l #0x2AAAAAAA,a3
        movea.l #0x2BBBBBBB,a4
        movea.l sp,a6
        .endm
        .macro  CHECKSEED bit
        cmpa.l  sp,a6
        CHECK   \bit
        cmpi.l  #0x33333333,d3
        CHECK   \bit
        cmpi.l  #0x44444444,d4
        CHECK   \bit
        cmpi.l  #0x55555555,d5
        CHECK   \bit
        cmpi.l  #0x66666666,d6
        CHECK   \bit
        cmpa.l  #0x22222222,a2
        CHECK   \bit
        cmpa.l  #0x2AAAAAAA,a3
        CHECK   \bit
        cmpa.l  #0x2BBBBBBB,a4
        CHECK   \bit
        .endm

        .text
        .globl  main68k
main68k:
        movem.l d3-d7/a2-a4/a6,-(sp)
        clr.l   -(sp)                   | NewWindow result
        clr.l   -(sp)                   | wStorage = nil
        pea     s_bounds(pc)
        pea     s_title(pc)
        move.b  #1,-(sp)                | visible
        clr.w   -(sp)                   | documentProc
        moveq   #-1,d0
        move.l  d0,-(sp)                | behind = (WindowPtr)-1
        clr.b   -(sp)                   | goAwayFlag
        clr.l   -(sp)                   | refCon
        .word   kTrapNewWindow
        move.l  (sp)+,g_win(a5)
        move.l  g_win(a5),-(sp)
        .word   kTrapSetPort
        move.w  #4,-(sp)
        .word   kTrapTextFont           | Monaco
        move.w  #9,-(sp)
        .word   kTrapTextSize
        move.w  #14,g_y(a5)

        lea     s_head(pc),a0
        bsr.w   line_text

| ---- T1: the A5 world. Bits: 0 A5 = CurrentA5, 1 thePort = our window, 2 globals were cleared.
        moveq   #0,d7
        cmpa.l  CurrentA5.w,a5
        CHECK   0
        movea.l (a5),a0                 | 0(a5) holds @thePort (set by InitGraf)
        movea.l (a0),a0                 | thePort
        cmpa.l  g_win(a5),a0
        CHECK   1
        tst.l   g_rec(a5)
        CHECK   2
        lea     s_t1(pc),a0
        bsr.w   line_result

| ---- T2: PASCAL_IN, called the Pascal way. Bits: 0 arguments, 1 none, 2 b, 3 w, 4 l, 5 p results,
| 6 registers and stack.
        moveq   #0,d7
        SEED
        move.w  #-2,-(sp)               | a: INTEGER
        move.b  #1,-(sp)                | b: Boolean
        move.l  #0x01020304,-(sp)       | c: LongInt
        bsr.w   in_none
        bsr.w   check_args
        CHECK   0
        cmpi.w  #1,g_calls(a5)
        CHECK   1
        CHECKSEED 6
        SEED
        subq.l  #2,sp
        move.w  #-2,-(sp)
        move.b  #1,-(sp)
        move.l  #0x01020304,-(sp)
        bsr.w   in_bool
        cmpi.b  #1,(sp)+
        CHECK   2
        bsr.w   check_args
        CHECK   0
        CHECKSEED 6
        SEED
        subq.l  #2,sp
        move.w  #-2,-(sp)
        move.b  #1,-(sp)
        move.l  #0x01020304,-(sp)
        bsr.w   in_word
        cmpi.w  #0x1234,(sp)+
        CHECK   3
        CHECKSEED 6
        SEED
        subq.l  #4,sp
        move.w  #-2,-(sp)
        move.b  #1,-(sp)
        move.l  #0x01020304,-(sp)
        bsr.w   in_long
        cmpi.l  #0x12345678,(sp)+
        CHECK   4
        CHECKSEED 6
        SEED
        subq.l  #4,sp
        move.w  #-2,-(sp)
        move.b  #1,-(sp)
        move.l  #0x01020304,-(sp)
        bsr.w   in_ptr
        movea.l (sp)+,a0
        lea     g_rec(a5),a1
        cmpa.l  a1,a0
        CHECK   5
        CHECKSEED 6
        lea     s_t2(pc),a0
        bsr.w   line_result

| ---- T3: PASCAL_OUT, C caller to a Pascal routine that trashes D0-D2/A0-A1. Bits: 0 arguments, 1 none,
| 2 b, 3 w, 4 l, 5 p, 6 registers (D2 too) and stack.
        moveq   #0,d7
        SEED
        move.l  #0x77777777,d2
        pea     pas_none(pc)
        bsr.w   call_out_none
        CHECK   1
        CHECKSEED 6
        SEED
        pea     pas_bool(pc)
        bsr.w   call_out_bool
        cmpi.l  #1,d0
        CHECK   2
        CHECKSEED 6
        SEED
        pea     pas_word(pc)
        bsr.w   call_out_word
        cmpi.l  #0xFFFF8001,d0
        CHECK   3
        CHECKSEED 6
        SEED
        pea     pas_long(pc)
        bsr.w   call_out_long
        cmpi.l  #0x12345678,d0
        CHECK   4
        CHECKSEED 6
        SEED
        pea     pas_ptr(pc)
        bsr.w   call_out_ptr
        lea     g_rec(a5),a1
        cmpa.l  a1,a0
        CHECK   5
        CHECKSEED 6
        cmpi.l  #0x77777777,d2
        CHECK   6
        lea     s_t3(pc),a0
        bsr.w   line_result

| ---- T4: round trip, C -> PASCAL_OUT -> PASCAL_IN -> C. Bits: 0 arguments, 1 result, 2 registers.
        moveq   #0,d7
        clr.l   g_rec(a5)
        SEED
        pea     in_long(pc)
        bsr.w   call_out_long
        cmpi.l  #0x12345678,d0
        CHECK   1
        bsr.w   check_args
        CHECK   0
        CHECKSEED 2
        lea     s_t4(pc),a0
        bsr.w   line_result

        lea     s_b5(pc),a0
        bsr.w   line_text

| ---- T5: the Toolbox calls a PASCAL_IN thunk: PaintRect with our rectProc bottleneck.
| Bits: 0 called once, 1 verb = paint (1), 2 the rectangle, 3 A5 in the callback, 4 stack.
        moveq   #0,d7
        bsr.w   install_procs
        lea     in_rectproc(pc),a0
        move.l  a0,g_procs+8(a5)        | rectProc
        clr.w   g_calls(a5)
        clr.w   g_a5ok(a5)
        movea.l sp,a6
        pea     s_paint(pc)
        .word   kTrapPaintRect
        cmpa.l  sp,a6
        CHECK   4
        bsr.w   remove_procs
        cmpi.w  #1,g_calls(a5)
        CHECK   0
        cmpi.l  #1,g_rec(a5)
        CHECK   1
        lea     s_paint(pc),a0
        move.l  (a0)+,d0
        cmp.l   g_rec+4(a5),d0
        CHECK   2
        move.l  (a0),d0
        cmp.l   g_rec+8(a5),d0
        CHECK   2
        cmpi.w  #1,g_a5ok(a5)
        CHECK   3
        lea     s_t5(pc),a0
        bsr.w   line_result

        lea     s_b6(pc),a0
        bsr.w   line_text

| ---- T6: the Toolbox calls a PASCAL_IN thunk with a result: TextWidth with our txMeasProc bottleneck.
| Bits: 0 called, 1 byteCount = 3, 2 the width it returned reached the caller, 3 A5, 4 stack.
        moveq   #0,d7
        bsr.w   install_procs
        lea     in_measproc(pc),a0
        move.l  a0,g_procs+40(a5)       | txMeasProc
        clr.w   g_calls(a5)
        clr.w   g_a5ok(a5)
        movea.l sp,a6
        clr.w   -(sp)                   | TextWidth result
        pea     s_abc(pc)
        clr.w   -(sp)                   | firstByte
        move.w  #3,-(sp)                | byteCount
        .word   kTrapTextWidth
        move.w  (sp)+,d3
        cmpa.l  sp,a6
        CHECK   4
        bsr.w   remove_procs
        tst.w   g_calls(a5)
        sne     d0
        cmpi.b  #-1,d0
        CHECK   0
        cmpi.l  #3,g_rec(a5)
        CHECK   1
        cmpi.w  #123,d3
        CHECK   2
        tst.w   g_a5ok(a5)
        sne     d0
        cmpi.b  #-1,d0
        CHECK   3
        lea     s_t6(pc),a0
        bsr.w   line_result

| ---- totals, then wait for a click or 10 s
        bsr.w   line_start
        lea     s_total(pc),a0
        bsr.w   add_cstr
        move.w  g_passes(a5),d0
        bsr.w   add_digit
        lea     s_passed(pc),a0
        bsr.w   add_cstr
        move.w  g_fails(a5),d0
        bsr.w   add_digit
        lea     s_failed(pc),a0
        bsr.w   add_cstr
        bsr.w   line_end
        move.w  #5,-(sp)
        .word   kTrapSysBeep
        clr.l   -(sp)
        .word   kTrapTickCount
        move.l  (sp)+,d3
        addi.l  #600,d3
1:      clr.w   -(sp)
        .word   kTrapButton
        tst.b   (sp)+
        bne.s   2f
        clr.l   -(sp)
        .word   kTrapTickCount
        cmp.l   (sp)+,d3
        bhi.s   1b
2:      movem.l (sp)+,d3-d7/a2-a4/a6
        rts

| ---- grafProcs: standard bottlenecks with one replaced by the caller.
install_procs:
        pea     g_procs(a5)
        .word   kTrapSetStdProcs
        movea.l g_win(a5),a0
        lea     g_procs(a5),a1
        move.l  a1,grafProcsOff(a0)
        rts
remove_procs:
        movea.l g_win(a5),a0
        clr.l   grafProcsOff(a0)
        rts

| ---- thunks under test (sizes: last Pascal parameter first)
        PASCAL_IN in_none, c_record_none, none, l,b,w
        PASCAL_IN in_bool, c_record_bool, b, l,b,w
        PASCAL_IN in_word, c_record_word, w, l,b,w
        PASCAL_IN in_long, c_record_long, l, l,b,w
        PASCAL_IN in_ptr, c_record_ptr, p, l,b,w
        PASCAL_IN in_rectproc, c_rect, none, l,b                        | (verb: GrafVerb; VAR r: Rect)
        PASCAL_IN in_measproc, c_meas, w, l,l,l,l,w    | (byteCount; textAddr; numer, denom, info) : INTEGER
        PASCAL_OUT out_none, none, w,b,l
        PASCAL_OUT out_bool, b, w,b,l
        PASCAL_OUT out_word, w, w,b,l
        PASCAL_OUT out_long, l, w,b,l
        PASCAL_OUT out_ptr, p, w,b,l

| ---- C callers: out_x(proc, -2, 1, 0x01020304), proc from 4(sp). call_out_none leaves Z set when the
| routine saw the right arguments; the others return the result.
        .macro  CALL_OUT name, thunk
\name:
        move.l  #0x01020304,-(sp)
        pea     1.w
        pea     -2.w
        move.l  16(sp),-(sp)            | proc
        bsr.w   \thunk
        lea     16(sp),sp
        movea.l (sp)+,a1                | return address
        addq.l  #4,sp                   | drop the caller's proc argument
        move.l  a1,-(sp)
        .endm
        CALL_OUT call_out_none, out_none
        move.l  d0,-(sp)
        bsr.w   check_args
        movem.l (sp)+,d0                | movem keeps the flags
        rts
        CALL_OUT call_out_bool, out_bool
        rts
        CALL_OUT call_out_word, out_word
        rts
        CALL_OUT call_out_long, out_long
        rts
        CALL_OUT call_out_ptr, out_ptr
        rts

| ---- Pascal routines (w, b, l): 4(sp) = the LongInt, 8(sp) = the Boolean, 10(sp) = the INTEGER, 12(sp) =
| result. They record the arguments and trash the scratch registers.
        .macro  PAS_BODY
        move.w  10(sp),d0
        ext.l   d0
        move.l  d0,g_rec(a5)
        moveq   #0,d0
        move.b  8(sp),d0
        move.l  d0,g_rec+4(a5)
        move.l  4(sp),g_rec+8(a5)
        moveq   #-1,d0
        moveq   #-1,d1
        moveq   #-1,d2
        movea.l d0,a1
        .endm
        .macro  PAS_RETURN
        movea.l (sp)+,a0
        lea     8(sp),sp
        jmp     (a0)
        .endm
pas_none:
        PAS_BODY
        PAS_RETURN
pas_bool:
        PAS_BODY
        move.b  #1,12(sp)
        PAS_RETURN
pas_word:
        PAS_BODY
        move.w  #0x8001,12(sp)
        PAS_RETURN
pas_long:
        PAS_BODY
        move.l  #0x12345678,12(sp)
        PAS_RETURN
pas_ptr:
        PAS_BODY
        lea     g_rec(a5),a1
        move.l  a1,12(sp)
        PAS_RETURN

| Z set when g_rec holds -2, 1, 0x01020304.
check_args:
        cmpi.l  #-2,g_rec(a5)
        bne.s   1f
        cmpi.l  #1,g_rec+4(a5)
        bne.s   1f
        cmpi.l  #0x01020304,g_rec+8(a5)
1:      rts

| ---- C functions (GCC convention). They trash D0/D1/A0/A1 as C may.
        .macro  C_RECORD name
\name:
        move.l  4(sp),g_rec(a5)
        move.l  8(sp),g_rec+4(a5)
        move.l  12(sp),g_rec+8(a5)
        moveq   #-1,d0
        moveq   #-1,d1
        movea.l d0,a0
        movea.l d0,a1
        .endm
c_record_none:
        clr.w   g_calls(a5)
        addq.w  #1,g_calls(a5)
        C_RECORD c_record_none_body
        rts
        C_RECORD c_record_bool
        move.l  #0xABCDEF01,d0          | only the low byte is the Boolean
        rts
        C_RECORD c_record_word
        move.l  #0xABCD1234,d0          | only the low word is the INTEGER
        rts
        C_RECORD c_record_long
        move.l  #0x12345678,d0
        rts
        C_RECORD c_record_ptr
        lea     g_rec(a5),a0            | a pointer result is returned in A0; D0 stays -1
        rts

| c_rect(int verb, const Rect *r): records verb and the rectangle. It reaches the globals through
| CurrentA5, so a wrong A5 is recorded instead of crashing.
c_rect:
        movea.l CurrentA5.w,a0
        cmpa.l  a5,a0
        bne.s   1f
        addq.w  #1,g_a5ok(a0)
1:      addq.w  #1,g_calls(a0)
        move.l  4(sp),g_rec(a0)
        movea.l 8(sp),a1
        move.l  (a1)+,g_rec+4(a0)
        move.l  (a1),g_rec+8(a0)
        rts
| c_meas(int byteCount, ...): records byteCount and returns 123.
c_meas:
        movea.l CurrentA5.w,a0
        cmpa.l  a5,a0
        bne.s   1f
        addq.w  #1,g_a5ok(a0)
1:      addq.w  #1,g_calls(a0)
        move.l  4(sp),g_rec(a0)
        moveq   #123,d0
        rts

| ---- output
| line_text: A0 = C string; draw and log it.
line_text:
        movea.l a0,a2
        bsr.w   line_start
        movea.l a2,a0
        bsr.w   add_cstr
        bra.w   line_end
| line_result: A0 = test name, D7 = mask of failed checks.
line_result:
        movea.l a0,a2
        bsr.w   line_start
        movea.l a2,a0
        bsr.w   add_cstr
        tst.l   d7
        bne.s   1f
        addq.w  #1,g_passes(a5)
        lea     s_pass(pc),a0
        bsr.w   add_cstr
        bra.w   line_end
1:      addq.w  #1,g_fails(a5)
        lea     s_fail(pc),a0
        bsr.w   add_cstr
        moveq   #7,d1
2:      rol.l   #4,d7
        move.w  d7,d0
        andi.w  #15,d0
        bsr.w   add_digit
        dbra    d1,2b
        bra.w   line_end
line_start:
        clr.b   g_line(a5)
        rts
add_cstr:                               | A0 = C string
        move.b  (a0)+,d0
        beq.s   1f
        bsr.s   add_char
        bra.s   add_cstr
1:      rts
add_digit:                              | D0.w = 0..15
        andi.w  #15,d0
        lea     s_hex(pc),a0
        move.b  0(a0,d0.w),d0
add_char:                               | D0.b
        lea     g_line(a5),a1
        moveq   #0,d2
        move.b  (a1),d2
        addq.b  #1,(a1)
        move.b  d0,1(a1,d2.w)
        rts
line_end:
        move.w  #8,-(sp)                | h
        move.w  g_y(a5),-(sp)           | v
        .word   kTrapMoveTo
        pea     g_line(a5)
        .word   kTrapDrawString
        addi.w  #12,g_y(a5)
        lea     g_line(a5),a0           | append to the log, with a CR
        moveq   #0,d0
        move.b  (a0)+,d0
        move.w  g_loglen(a5),d1
        lea     g_log(a5),a1
        adda.w  d1,a1
        add.w   d0,d1
        addq.w  #1,d1
        move.w  d1,g_loglen(a5)
        bra.s   2f
1:      move.b  (a0)+,(a1)+
2:      dbra    d0,1b
        move.b  #13,(a1)
        | falls into write_log

write_log:
        bsr.w   clear_pb
        .word   kTrapCreate             | dupFNErr is fine
        bsr.w   clear_pb
        move.b  #3,27(a0)               | fsRdWrPerm
        .word   kTrapOpen
        tst.w   d0
        bne.s   9f
        move.w  24(a0),d3               | ioRefNum
        bsr.w   clear_pb
        move.w  d3,24(a0)
        .word   kTrapSetEOF             | ioMisc = 0
        bsr.w   clear_pb
        move.w  d3,24(a0)
        lea     g_log(a5),a1
        move.l  a1,32(a0)               | ioBuffer
        moveq   #0,d0
        move.w  g_loglen(a5),d0
        move.l  d0,36(a0)               | ioReqCount
        move.w  #1,44(a0)               | fsFromStart
        .word   kTrapWrite
        bsr.w   clear_pb
        move.w  d3,24(a0)
        .word   kTrapClose
        bsr.w   clear_pb
        clr.l   18(a0)
        .word   kTrapFlushVol
9:      rts
clear_pb:                               | A0 = cleared parameter block with the log's name
        lea     g_pb(a5),a0
        movea.l a0,a1
        moveq   #31,d0
1:      clr.l   (a1)+
        dbra    d0,1b
        lea     s_logname(pc),a1
        move.l  a1,18(a0)               | ioNamePtr
        rts

s_bounds:  .word 60, 20, 220, 460
s_paint:   .word 140, 300, 150, 340
s_title:   .byte 13
           .ascii "M68K RT Probe"
s_logname: .byte 11
           .ascii "M68K RT Log"
s_abc:     .ascii "abc"
s_hex:     .ascii "0123456789ABCDEF"
s_head:    .asciz "M68K RT Probe 1.0"
s_t1:      .asciz "T1 a5-world"
s_t2:      .asciz "T2 pascal-in"
s_t3:      .asciz "T3 pascal-out"
s_t4:      .asciz "T4 round-trip"
s_b5:      .asciz "T5 begin"
s_t5:      .asciz "T5 toolbox-rectProc"
s_b6:      .asciz "T6 begin"
s_t6:      .asciz "T6 toolbox-txMeasProc"
s_total:   .asciz "TOTAL "
s_passed:  .asciz " passed, "
s_failed:  .asciz " failed"
s_pass:    .asciz " PASS"
s_fail:    .asciz " FAIL "
        .even
