| BusErrProbe.s -- Beta B3 native-reference probe: what does a classic 68K application see when it
| takes a bus error under System 7.5.5?  (Copland Reconstruction Project, B3 "agnostic" criterion, F-24.)
|
| Runs as an ordinary 68K APPL (CODE 0 / CODE 1, A5 world). Results go to a window and to the text file
| "BusErrProbe Log" in the default directory (the application's folder).
|
|   T1  report the 68K exception vectors at 0x8 (bus error) and 0xC (address error), CPUFlag, SysVersion
|   T2  handled LOADS from candidate unmapped addresses with a private handler installed at vector 0x8;
|       a fault is recorded (stack-frame format/vector, SR, PC, fault address, first 32 frame bytes) and the
|       handler resumes at a continuation label by rewriting the frame as a format-0 frame + RTE
|   T3  handled STORE to the first address that faulted in T2
|   T4  UNHANDLED load from that address with the system's own vector 0x8 in place; the program does
|       nothing else, so whatever happens next (alert, bomb, quit, hang) is the system's native behaviour
|
| Build: tests/b3_native_reference/busprobe/build.sh   (GNU as for m68k + tools/mac68k/mk68kapp.c)

        .equ    logbuf,   -4096         | 2040-byte text buffer (A5-relative)
        .equ    loglen,   -2048         | word
        .equ    hSR,      -2046         | word
        .equ    hPC,      -2044         | long
        .equ    hFV,      -2040         | word  (format/vector-offset word)
        .equ    hFA,      -2038         | long  (fault address, where the frame format has one)
        .equ    hHits,    -2034         | long
        .equ    hNew,     -2030         | long
        .equ    contAddr, -2026         | long
        .equ    savedVec, -2022         | long
        .equ    firstFlt, -2018         | long
        .equ    wptr,     -2014         | long
        .equ    hFrame,   -2008         | 32 bytes
        .equ    pb,       -1968         | 80-byte File Manager parameter block (to -1888)

        .text
        .globl  _start
_start:
        pea     -4(a5)
        .short  0xA86E                  | _InitGraf(@thePort)
        .short  0xA8FE                  | _InitFonts
        .short  0xA912                  | _InitWindows
        .short  0xA930                  | _InitMenus
        .short  0xA9CC                  | _TEInit
        clr.l   -(sp)
        .short  0xA97B                  | _InitDialogs(nil)
        .short  0xA850                  | _InitCursor
        clr.w   loglen(a5)
        clr.l   firstFlt(a5)

        clr.l   -(sp)                   | NewWindow result
        clr.l   -(sp)                   | wStorage = nil
        pea     wrect(pc)
        pea     wtitle(pc)
        move.b  #1,-(sp)                | visible
        clr.w   -(sp)                   | procID = documentProc
        moveq   #-1,d0
        move.l  d0,-(sp)                | behind = (WindowPtr)-1
        clr.b   -(sp)                   | goAwayFlag = false
        clr.l   -(sp)                   | refCon
        .short  0xA913                  | _NewWindow
        movea.l (sp)+,a0
        move.l  a0,wptr(a5)
        move.l  a0,-(sp)
        .short  0xA873                  | _SetPort
        move.w  #4,-(sp)
        .short  0xA887                  | _TextFont(monaco)
        move.w  #9,-(sp)
        .short  0xA88A                  | _TextSize(9)

| ---- T1: vectors and machine facts -----------------------------------------------------------------
        lea     s_head(pc),a0
        bsr     appstr
        bsr     appcr
        lea     s_t1(pc),a0
        bsr     appstr
        movea.w #8,a0
        move.l  (a0),d0
        bsr     apphex
        lea     s_v0c(pc),a0
        bsr     appstr
        movea.w #0xC,a0
        move.l  (a0),d0
        bsr     apphex
        lea     s_cpu(pc),a0
        bsr     appstr
        movea.w #0x12F,a0               | CPUFlag (byte)
        moveq   #0,d0
        move.b  (a0),d0
        bsr     apphex2
        lea     s_sys(pc),a0
        bsr     appstr
        movea.w #0x15A,a0               | SysVersion (word)
        moveq   #0,d0
        move.w  (a0),d0
        bsr     apphex4
        bsr     appcr

| ---- T2: handled loads -----------------------------------------------------------------------------
        lea     addrtab(pc),a2
t2loop: move.l  (a2)+,d3
        beq     t2done
        lea     s_t2(pc),a0
        bsr     appstr
        move.l  d3,d0
        bsr     apphex
        bsr     arm
        lea     t2after(pc),a0
        move.l  a0,contAddr(a5)
        movea.l d3,a1
        move.l  (a1),d4                 | <-- probe load (may bus-error)
        bsr     disarm
        lea     s_nofault(pc),a0
        bsr     appstr
        move.l  d4,d0
        bsr     apphex
        bsr     appcr
        bra     t2loop
t2after:
        bsr     disarm
        tst.l   firstFlt(a5)
        bne.s   1f
        move.l  d3,firstFlt(a5)
1:      bsr     appfault
        bra     t2loop
t2done:

| ---- T3: handled store to the first faulting address -----------------------------------------------
        move.l  firstFlt(a5),d3
        beq.s   t3skip
        lea     s_t3(pc),a0
        bsr     appstr
        move.l  d3,d0
        bsr     apphex
        bsr     arm
        lea     t3after(pc),a0
        move.l  a0,contAddr(a5)
        movea.l d3,a1
        move.l  #0x5AA55AA5,(a1)        | <-- probe store (may bus-error)
        nop                             | 68040: let a pending write fault surface here
        bsr     disarm
        lea     s_nofault(pc),a0
        bsr     appstr
        bsr     appcr
        bra.s   t3done
t3after:
        bsr     disarm
        bsr     appfault
        bra.s   t3done
t3skip: lea     s_t3skip(pc),a0
        bsr     appstr
        bsr     appcr
t3done:

| ---- T4: unhandled bus error ------------------------------------------------------------------------
        move.l  firstFlt(a5),d3
        beq     t4skip
        lea     s_t4a(pc),a0
        bsr     appstr
        move.l  d3,d0
        bsr     apphex
        lea     s_t4b(pc),a0
        bsr     appstr
        movea.w #8,a0
        move.l  (a0),d0
        bsr     apphex
        lea     s_t4c(pc),a0
        bsr     appstr
        bsr     appcr
        bsr     drawlog
        bsr     writelog
        move.l  #600,d3                 | 10 s or a mouse click
        bsr     waitclick
        move.l  firstFlt(a5),d3
        movea.l d3,a1
        move.l  (a1),d4                 | <-- UNHANDLED probe load: the system decides what happens
        lea     s_t4surv(pc),a0
        bsr     appstr
        move.l  d4,d0
        bsr     apphex
        bsr     appcr
        bra.s   finish
t4skip: lea     s_t4skip(pc),a0
        bsr     appstr
        bsr     appcr
finish: lea     s_end(pc),a0
        bsr     appstr
        bsr     appcr
        bsr     drawlog
        bsr     writelog
        move.l  #600,d3
        bsr     waitclick
        .short  0xA9F4                  | _ExitToShell

| ---- exception handling -----------------------------------------------------------------------------
arm:    movea.w #8,a0
        move.l  (a0),savedVec(a5)
        lea     handler(pc),a1
        move.l  a1,(a0)
        clr.l   hHits(a5)
        rts
disarm: movea.w #8,a0
        move.l  savedVec(a5),(a0)
        rts

| Bus-error handler: record the frame, then return to contAddr in the interrupted mode by replacing the
| frame with a format-0 frame that ends where the original frame ended.
handler:
        movem.l d0-d1/a0-a1,-(sp)
        lea     16(sp),a0               | a0 = exception frame
        addq.l  #1,hHits(a5)
        move.w  (a0),hSR(a5)
        move.l  2(a0),hPC(a5)
        move.w  6(a0),d0
        move.w  d0,hFV(a5)
        lea     hFrame(a5),a1
        moveq   #7,d1
1:      move.l  0(a0,d1.w*4),0(a1,d1.w*4)
        dbra    d1,1b
        clr.l   hFA(a5)
        moveq   #0,d1
        move.w  d0,d1
        lsr.w   #8,d1
        lsr.w   #4,d1                   | d1 = frame format
        cmpi.w  #7,d1                   | 68040 access error: fault address at +0x14
        bne.s   2f
        move.l  0x14(a0),hFA(a5)
        bra.s   4f
2:      cmpi.w  #0xA,d1                 | 68020/030 short/long bus fault: data fault address at +0x10
        beq.s   3f
        cmpi.w  #0xB,d1
        bne.s   4f
3:      move.l  0x10(a0),hFA(a5)
4:      lea     fsizes(pc),a1
        moveq   #0,d0
        move.b  0(a1,d1.w),d0           | frame size in bytes
        lea     0(a0,d0.w),a1           | end of the original frame
        subq.l  #8,a1                   | new format-0 frame
        move.w  hSR(a5),(a1)
        move.l  contAddr(a5),2(a1)
        move.w  #0x0008,6(a1)
        move.l  a1,hNew(a5)
        movem.l (sp)+,d0-d1/a0-a1
        movea.l hNew(a5),sp
        rte
fsizes: .byte   8,8,12,12,16,8,8,60,8,20,32,92,8,8,8,8

| append " FAULT fv=.... sr=.... pc=........ fa=........ frame=<32 bytes>"
appfault:
        movem.l d5/a2,-(sp)
        lea     s_fault(pc),a0
        bsr     appstr
        moveq   #0,d0
        move.w  hFV(a5),d0
        bsr     apphex4
        lea     s_sr(pc),a0
        bsr     appstr
        moveq   #0,d0
        move.w  hSR(a5),d0
        bsr     apphex4
        lea     s_pc(pc),a0
        bsr     appstr
        move.l  hPC(a5),d0
        bsr     apphex
        lea     s_fa(pc),a0
        bsr     appstr
        move.l  hFA(a5),d0
        bsr     apphex
        bsr     appcr
        lea     s_frame(pc),a0
        bsr     appstr
        lea     hFrame(a5),a2
        moveq   #7,d5
1:      move.l  (a2)+,d0
        bsr     apphex
        moveq   #32,d1
        bsr     appch
        dbra    d5,1b
        bsr     appcr
        movem.l (sp)+,d5/a2
        rts

| ---- text buffer --------------------------------------------------------------------------------------
appch:  movem.l d0/a0,-(sp)             | d1.b = character
        move.w  loglen(a5),d0
        cmpi.w  #2040,d0
        bge.s   1f
        lea     logbuf(a5),a0
        move.b  d1,0(a0,d0.w)
        addq.w  #1,loglen(a5)
1:      movem.l (sp)+,d0/a0
        rts
appstr: move.l  d1,-(sp)                | a0 = C string
1:      move.b  (a0)+,d1
        beq.s   2f
        bsr     appch
        bra.s   1b
2:      move.l  (sp)+,d1
        rts
appcr:  move.l  d1,-(sp)
        moveq   #13,d1
        bsr     appch
        move.l  (sp)+,d1
        rts
apphex: moveq   #7,d2                   | d0 = value, 8 digits
        bra.s   hexn
apphex4:
        swap    d0                      | low word, 4 digits
        moveq   #3,d2
        bra.s   hexn
apphex2:
        ror.l   #8,d0                   | low byte, 2 digits
        moveq   #1,d2
hexn:   movem.l d1/a0,-(sp)
1:      rol.l   #4,d0
        moveq   #0xF,d1
        and.w   d0,d1
        lea     hexd(pc),a0
        move.b  0(a0,d1.w),d1
        bsr     appch
        dbra    d2,1b
        movem.l (sp)+,d1/a0
        rts

| ---- window output ----------------------------------------------------------------------------------
drawlog:
        movem.l d3-d7/a2,-(sp)
        movea.l wptr(a5),a0
        pea     16(a0)                  | portRect
        .short  0xA8A3                  | _EraseRect
        lea     logbuf(a5),a2
        moveq   #0,d5                   | index
        moveq   #0,d6                   | start of current line
        moveq   #12,d7                  | baseline
1:      cmp.w   loglen(a5),d5
        bge.s   3f
        cmpi.b  #13,0(a2,d5.w)
        bne.s   2f
        bsr.s   dline
        move.w  d5,d6
        addq.w  #1,d6
        addi.w  #11,d7
2:      addq.w  #1,d5
        bra.s   1b
3:      bsr.s   dline
        movem.l (sp)+,d3-d7/a2
        rts
dline:  move.w  #4,-(sp)                | MoveTo(4, d7); DrawText(logbuf, d6, d5-d6)
        move.w  d7,-(sp)
        .short  0xA893                  | _MoveTo
        pea     logbuf(a5)
        move.w  d6,-(sp)
        move.w  d5,d0
        sub.w   d6,d0
        move.w  d0,-(sp)
        .short  0xA885                  | _DrawText
        rts

| ---- log file ("BusErrProbe Log", TEXT/ttxt, default directory) ------------------------------------------
clrpb:  lea     pb(a5),a0
        moveq   #19,d0
1:      clr.l   (a0)+
        dbra    d0,1b
        lea     pb(a5),a0
        lea     fname(pc),a1
        move.l  a1,18(a0)               | ioNamePtr
        rts
writelog:
        movem.l d3/a2,-(sp)
        bsr     clrpb
        .short  0xA008                  | _Create (dupFNErr is fine)
        bsr     clrpb
        .short  0xA00C                  | _GetFileInfo
        tst.w   d0
        bne.s   1f
        lea     pb(a5),a0
        move.l  #0x54455854,32(a0)      | 'TEXT'
        move.l  #0x74747874,36(a0)      | 'ttxt'
        clr.w   28(a0)
        .short  0xA00D                  | _SetFileInfo
1:      bsr     clrpb
        move.b  #3,27(a0)               | ioPermssn = fsRdWrPerm
        .short  0xA000                  | _Open
        tst.w   d0
        bne.s   9f
        move.w  24(a0),d3               | ioRefNum
        clr.l   28(a0)                  | ioMisc = 0 -> SetEOF(0)
        .short  0xA012                  | _SetEOF
        lea     pb(a5),a0
        move.w  d3,24(a0)
        lea     logbuf(a5),a1
        move.l  a1,32(a0)               | ioBuffer
        moveq   #0,d0
        move.w  loglen(a5),d0
        move.l  d0,36(a0)               | ioReqCount
        move.w  #1,44(a0)               | ioPosMode = fsFromStart
        clr.l   46(a0)
        .short  0xA003                  | _Write
        lea     pb(a5),a0
        move.w  d3,24(a0)
        .short  0xA001                  | _Close
        lea     pb(a5),a0
        clr.l   18(a0)
        clr.w   22(a0)
        .short  0xA013                  | _FlushVol
9:      movem.l (sp)+,d3/a2
        rts

| ---- wait for a mouse click or d3 ticks --------------------------------------------------------------
waitclick:
        clr.l   -(sp)
        .short  0xA975                  | _TickCount
        move.l  (sp)+,d4
        add.l   d3,d4
1:      .short  0xA9B4                  | _SystemTask
        clr.w   -(sp)
        .short  0xA974                  | _Button
        move.b  (sp)+,d0
        bne.s   2f
        clr.l   -(sp)
        .short  0xA975
        move.l  (sp)+,d0
        cmp.l   d4,d0
        blt.s   1b
2:      rts

| ---- constants ----------------------------------------------------------------------------------------
        .even
addrtab:
        .long   0xFC000000              | NuBus slot C standard slot space (empty on a Quadra 800 / q800)
        .long   0xF9000000              | NuBus slot 9 standard slot space
        .long   0x60000000              | NuBus super slot space
        .long   0x00000000
wrect:  .short  42, 6, 474, 634         | top, left, bottom, right
wtitle: .byte   11
        .ascii  "BusErrProbe"
fname:  .byte   15
        .ascii  "BusErrProbe Log"
hexd:   .ascii  "0123456789ABCDEF"
s_head: .asciz  "BusErrProbe 1.0 - Copland B3 native reference (bus-error delivery)"
s_t1:   .asciz  "T1 vec08="
s_v0c:  .asciz  " vec0C="
s_cpu:  .asciz  " CPUFlag="
s_sys:  .asciz  " SysVersion="
s_t2:   .asciz  "T2 handled load  "
s_t3:   .asciz  "T3 handled store "
s_t3skip: .asciz "T3 skipped: no address faulted in T2"
s_nofault: .asciz " -> no fault, value="
s_fault: .asciz " -> FAULT fv="
s_sr:   .asciz  " sr="
s_pc:   .asciz  " pc="
s_fa:   .asciz  " fa="
s_frame: .asciz "   frame: "
s_t4a:  .asciz  "T4 UNHANDLED load from "
s_t4b:  .asciz  " with system vec08="
s_t4c:  .asciz  " in 10 s (or click)..."
s_t4surv: .asciz "T4 RESULT: execution continued after the load, value="
s_t4skip: .asciz "T4 skipped: no address faulted in T2"
s_end:  .asciz  "END (window closes in 10 s or on click)"
        .even
