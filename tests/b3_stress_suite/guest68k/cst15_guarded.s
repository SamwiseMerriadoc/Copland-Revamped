| cst15_guarded.s -- CST-15 (revised 2026-12-01) 68K guarded access with the program's own bus-error handler.
|
|   int32_t f(uint32_t op, uint32_t addr, uint32_t value, cst68_rec *rec)    (C stack convention, result in D0)
|     op 0: load  *addr   -> D0 (0 if the access faulted)
|     op 1: store value -> *addr
|     op 2: value-preserving store: *addr = *addr
|   rec (longs): +0 hits, +4 format/vector word, +8 fault address, +12 faulting PC, +16 SR,
|                +20 previous vector 0x8 (restored before return), +24 scratch (new frame pointer)
|
| Like a native 7.5.5 program (BusErrProbe), the routine points vector 0x8 at its own handler for the one
| access. The handler records the frame and resumes at `cont` by replacing the frame with a format-0
| frame that ends where the original one ended, then RTE. A1 holds rec across the access (exceptions do
| not change data/address registers). Position-independent; copied into a heap block with BlockMove.
| The Makefile assembles it into build/gen/m68k/cst15_guarded.h (k68_guarded in guest/cst_bluebox.c); build.sh
| assembles it too, for the listing.
        .text
        .globl  _start
_start:
        movem.l d2/a2,-(sp)
        movea.l 24(sp),a1               | rec
        movea.l 16(sp),a0               | addr
        move.l  20(sp),d1               | value
        move.l  12(sp),d2               | op
        clr.l   (a1)
        movea.w #8,a2
        move.l  (a2),20(a1)             | save vector 0x8
        lea     handler(pc),a2
        move.l  a2,(8).w                | install own bus-error handler
        moveq   #0,d0
        tst.l   d2
        bne.s   1f
        move.l  (a0),d0                 | <-- probe load
        bra.s   cont
1:      subq.l  #1,d2
        bne.s   2f
        move.l  d1,(a0)                 | <-- probe store
        bra.s   cont
2:      move.l  (a0),d1
        move.l  d1,(a0)                 | <-- value-preserving probe store
cont:   move.l  20(a1),(8).w            | restore vector 0x8
        movem.l (sp)+,d2/a2
        rts

handler:
        movem.l d0-d1/a0-a1,-(sp)
        lea     16(sp),a0               | exception frame
        addq.l  #1,(a1)
        moveq   #0,d0
        move.w  (a0),d0
        move.l  d0,16(a1)               | SR
        move.l  2(a0),12(a1)            | PC
        move.w  6(a0),d0
        move.l  d0,4(a1)                | format/vector word
        clr.l   8(a1)
        moveq   #0,d1
        move.w  d0,d1
        lsr.w   #8,d1
        lsr.w   #4,d1                   | frame format
        cmpi.w  #7,d1                   | 68040 access error: fault address at +0x14
        bne.s   3f
        move.l  0x14(a0),8(a1)
        bra.s   5f
3:      cmpi.w  #0xA,d1                 | 68020/030 short/long bus fault: data fault address at +0x10
        beq.s   4f
        cmpi.w  #0xB,d1
        bne.s   5f
4:      move.l  0x10(a0),8(a1)
5:      lea     fsizes(pc),a1
        moveq   #0,d0
        move.b  0(a1,d1.w),d0           | frame size in bytes
        lea     0(a0,d0.w),a1           | end of the original frame
        subq.l  #8,a1                   | new format-0 frame
        move.w  (a0),(a1)               | SR
        lea     cont(pc),a0
        move.l  a0,2(a1)                | resume PC
        move.w  #0x0008,6(a1)           | format 0, vector offset 8
        movea.l 12(sp),a0               | rec (saved A1)
        move.l  a1,24(a0)
        movem.l (sp)+,d0-d1/a0-a1
        movea.l 24(a1),sp
        rte
fsizes: .byte   8,8,12,12,16,8,8,60,8,20,32,92,8,8,8,8
