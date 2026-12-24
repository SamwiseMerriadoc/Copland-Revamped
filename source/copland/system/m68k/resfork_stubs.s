| resfork_stubs.s -- gResForkStubs[4][45], the 68K stubs installed as the _Read, _GetEOF, _GetFPos and
| _SetFPos trap addresses by source/copland/system/blue_box_68k_exception_vectors.c (Resource Manager
| refNums in File Manager calls, owner decision 2026-12-06; 68K toolchain Phase 2 step 4, B4). The four stubs
| are the same code; each gets its own descriptor addresses at install time. The Makefile assembles this
| file and runs tools/mac68k/stub2h with --rows 4, giving build/gen/m68k/resfork_stubs.h.
|
| On entry: A0 = parameter block, D1 = trap word. The stub calls D11E4's own routine first. Only when that
| returns rfNumErr (-51) on a synchronous call does it look the refNum up with _GetFCBInfo (in the
| application's context, which only 68K code has) and hand the result to our native routine.
| An OS trap preserves D1, D2, A0 and A1. The stack block is 148 bytes: the caller's parameter block
| pointer, a parameter block for PBGetFCBInfo (80 bytes) and a name (64 bytes).

        .macro  resfork_stub n
stub_\n:
        move.l  a0,-(sp)
        move.w  d1,-(sp)
        .word   0x4EB9                  | jsr (xxx).L to D11E4's routine descriptor
theirs_\n:
        .long   0                       | written at install time
        move.w  (sp)+,d1
        movea.l (sp)+,a0
        cmpi.w  #-51,d0                 | rfNumErr
        bne.s   2f
        btst    #10,d1                  | async bit of the trap word
        bne.s   2f
        movem.l d1-d2/a0-a1,-(sp)
        lea     -148(sp),sp             | the block: PB pointer, FCB PB [80], name [64]
        move.l  a0,(sp)                 | the caller's PB
        lea     4(sp),a0                | the FCB PB
        moveq   #19,d2                  | 20 longs = 80 bytes
        movea.l a0,a1
1:      clr.l   (a1)+
        dbra    d2,1b
        lea     80(a0),a1
        move.l  a1,18(a0)               | ioNamePtr
        movea.l (sp),a1
        move.w  24(a1),24(a0)           | ioRefNum (ioFCBIndx and ioVRefNum stay 0)
        moveq   #8,d0
        .word   0xA260                  | _HFSDispatch: PBGetFCBInfoSync
        movea.l sp,a0                   | the block
        .word   0x4EB9                  | jsr (xxx).L to our routine descriptor
ours_\n:
        .long   0                       | written at install time
        lea     148(sp),sp
        movem.l (sp)+,d1-d2/a0-a1
2:      tst.w   d0
        rts
        .endm

        .text
        resfork_stub 0                  | _Read
        resfork_stub 1                  | _GetEOF
        resfork_stub 2                  | _GetFPos
        resfork_stub 3                  | _SetFPos

        .set    patch_theirs, theirs_0 - stub_0
        .set    patch_ours, ours_0 - stub_0
