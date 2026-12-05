| GestaltProbe.s -- Beta B3 probe for comparison defect D12 (Copland's Gestalt 'mach' = 112 where native
| System 7.5.5 on the same emulated Power Mac 7500 reports 68).  (Copland Reconstruction Project, B3
| "Piedmont", plan B3-NATIVE-CMP-01.)
|
| An ordinary 68K APPL (CODE 0 / CODE 1, A5 world).  It calls _Gestalt (0xA1AD) for every selector named
| in the D11E4 Gestalt.h plus a few later System 7.5.x selectors, and records "sel=value" (or "sel:error")
| in a window and in "GestaltProbe Log" in the default directory, then quits after 10 s (or a click).
| Unknown selectors just return gestaltUndefSelectorErr (-5551 = $EA51).  The log is rewritten after every
| 16 selectors, so a selector that is fatal on one machine still leaves the earlier results on disk.
|
| Build: tests/b3_native_reference/gestaltprobe/build.sh   (GNU as for m68k + tools/mac68k/mk68kapp.c)

        .equ    logbuf,   -8192         | 6000-byte text buffer (A5-relative; BELOW_A5 = 8192)
        .equ    loglen,   -2048         | word
        .equ    wptr,     -2044         | long
        .equ    pb,       -2040         | 128-byte parameter block (to -1912)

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

        lea     s_head(pc),a0
        bsr     appstr
        movea.w #0x15A,a1               | SysVersion
        move.w  (a1),d0
        bsr     apphex4
        bsr     appcr

| ---- S (1.4): SysEnvirons and _PopUpMenuSelect availability (D10); Standard File start folder (D8) --------
| "S env=err rec[16] tool0B=... tool9F=..."  -- Disinfectant draws its drive popup only when
| systemVersion >= $0410, machineType <> -1 and _GetToolTrapAddress($0B) <> _GetToolTrapAddress($9F).
| "SF 214=SFSaveDisk 398=CurDirStore 210=BootDrive app=vRefNum/parID" -- the app's own folder from
| _PBGetFCBInfo(CurApRefNum); 7.5.5 opens Standard File in the application's folder.
        lea     s_env(pc),a0
        bsr     appstr
        lea     pb(a5),a0
        moveq   #2,d0
        .short  0xA090                  | _SysEnvirons(2, A0) -> D0 = OSErr
        bsr     apphex4
        lea     pb(a5),a1
        moveq   #3,d5
1:      move.b  #0x20,d1
        bsr     appch
        move.l  (a1)+,d0
        bsr     apphex
        dbra    d5,1b
        lea     s_t0b(pc),a0
        bsr     appstr
        move.w  #0x000B,d0
        .short  0xA746                  | _GetToolTrapAddress(_PopUpMenuSelect)
        move.l  a0,d0
        bsr     apphex
        lea     s_t9f(pc),a0
        bsr     appstr
        move.w  #0x009F,d0
        .short  0xA746                  | _GetToolTrapAddress(_Unimplemented)
        move.l  a0,d0
        bsr     apphex
        bsr     appcr
| HyperCard 2.3's PowerPC glue passes $0EA4 (Toolbox entry $29) and $0E58 ($16, _Pack8) to CallUniversalProc:
| show what _GetToolTrapAddress returns for both and the first 16 bytes there (D3 remainder, trap-table mirror).
        bsr     writelog                | keep the line above if a read below faults
| FCB table as MPW's inline GetVRefNum glue sees it (D10, Disinfectant): "FCB 34E=FCBSPtr 3F6=FCBLen len=*FCBSPtr
| map=CurMap/glue-vRefNum apr=CurApRefNum/glue-vRefNum" (glue: refNum mod FCBLen = 2, refNum < table length,
| vRefNum = word at fcbVPtr(+$14) + $4E; FFFF = rejected by the glue's checks)
        lea     s_fcb(pc),a0
        bsr     appstr
        movea.w #0x34E,a1
        move.l  (a1),d0
        bsr     apphex
        lea     s_fcblen(pc),a0
        bsr     appstr
        movea.w #0x3F6,a1
        move.w  (a1),d0
        bsr     apphex4
        lea     s_fcbtl(pc),a0
        bsr     appstr
        movea.w #0x34E,a1
        movea.l (a1),a1
        move.w  (a1),d0
        bsr     apphex4
        lea     s_fcbmap(pc),a0
        bsr     appstr
        movea.w #0xA5A,a1
        move.w  (a1),d0
        bsr     fcbglue
        lea     s_fcbapr(pc),a0
        bsr     appstr
        movea.w #0x900,a1
        move.w  (a1),d0
        bsr     fcbglue
        bsr     appcr
        bsr     writelog
        move.w  #0x0029,d0
        bsr     tooldump
        move.w  #0x0016,d0
        bsr     tooldump
        lea     s_sf(pc),a0
        bsr     appstr
        movea.w #0x214,a1
        move.w  (a1),d0
        bsr     apphex4
        lea     s_sf398(pc),a0
        bsr     appstr
        movea.w #0x398,a1
        move.l  (a1),d0
        bsr     apphex
        lea     s_sf210(pc),a0
        bsr     appstr
        movea.w #0x210,a1
        move.w  (a1),d0
        bsr     apphex4
        lea     s_sfapp(pc),a0
        bsr     appstr
        bsr     clrpb                   | ioNamePtr = nil (clrpbf would point it at fname)
        lea     pb(a5),a0
        movea.w #0x900,a1
        move.w  (a1),24(a0)             | ioRefNum = CurApRefNum
        moveq   #8,d0                   | selector 8 = GetFCBInfo
        .short  0xA260                  | _HFSDispatch: PBGetFCBInfo (ioFCBIndx = 0)
        bsr     apphex4
        move.b  #0x20,d1
        bsr     appch
        lea     pb(a5),a1
        move.w  52(a1),d0               | ioFCBVRefNum
        bsr     apphex4
        move.b  #0x2F,d1
        bsr     appch
        move.l  58(a1),d0               | ioFCBParID
        bsr     apphex
        bsr     appcr
        bsr     drawlog
        bsr     writelog

| ---- Z: what a NIL pointer reads: low memory $0000-$003F (vectors 0-15), 4 longs per line ---------------
        lea     s_zero(pc),a0
        bsr     appstr
        suba.l  a1,a1
        moveq   #15,d5
1:      move.l  (a1)+,d0
        bsr     apphex
        move.b  #0x20,d1
        bsr     appch
        move.l  a1,d0
        andi.w  #15,d0
        bne.s   2f
        bsr     appcr
2:      dbra    d5,1b
        bsr     drawlog
        bsr     writelog

        lea     sels(pc),a2             | selector list, 0-terminated
        moveq   #0,d6                   | selectors done
        moveq   #0,d7                   | entries on this line
1:      move.l  (a2)+,d3
        beq.s   8f
        move.l  d3,d0
        bsr     app4cc
        move.l  d3,d0
        suba.l  a0,a0
        .short  0xA1AD                  | _Gestalt: D0 = selector -> D0 = OSErr, A0 = response
        tst.w   d0
        bne.s   2f
        moveq   #61,d1                  | '='
        bsr     appch
        move.l  a0,d0
        bsr     apphex
        bra.s   3f
2:      moveq   #58,d1                  | ':'
        bsr     appch
        bsr     apphex4
3:      addq.w  #1,d7
        cmpi.w  #6,d7
        blt.s   4f
        bsr     appcr
        moveq   #0,d7
        bra.s   5f
4:      moveq   #32,d1
        bsr     appch
5:      addq.w  #1,d6
        moveq   #15,d0
        and.w   d6,d0
        bne.s   1b
        bsr     writelog                | checkpoint every 16 selectors
        bra.s   1b
8:      bsr     appcr
        bsr     writelog

| ---- T: low-memory trap tables vs. the trap dispatcher ----------------------------------------------------
| For each table (Toolbox: 1024 entries at $0E00, _GetToolTrapAddress $A746; OS: 256 entries at $0400,
| _GetOSTrapAddress $A346; d6 selects the getter): count entries equal to the dispatcher's address, entries = $FFFFFFFF and other
| differences, then list the first 12 differing entries as "n:lowmem/dispatcher".
        lea     s_lm(pc),a0             | pass 1: low memory only (no trap calls)
        bsr     appstr
        move.w  #0x0E00,d4
        move.w  #1023,d5
        bsr     lmscan
        lea     s_lmos(pc),a0
        bsr     appstr
        move.w  #0x0400,d4
        move.w  #255,d5
        bsr     lmscan
        bsr     writelog
        lea     s_ttool(pc),a0          | pass 2: against the dispatcher
        bsr     appstr
        move.w  #0x0E00,d4              | table base
        move.w  #1023,d5                | last index
        move.w  #0xA746,d6              | getter: Toolbox
        bsr     ttscan
        lea     s_tos(pc),a0
        bsr     appstr
        move.w  #0x0400,d4
        move.w  #255,d5
        move.w  #0xA346,d6
        bsr     ttscan
        bsr     appcr
        lea     s_end(pc),a0
        bsr     appstr
        bsr     appcr
        bsr     drawlog
        bsr     writelog
        move.l  #600,d3
        bsr     waitclick
        .short  0xA9F4                  | _ExitToShell

| ---- trap table scan: d4 = low-memory base, d5 = last index, d6 = getter trap word -------------------------
ttscan:
        movem.l d2-d7/a2-a4,-(sp)
        move.w  d6,d2                   | getter selector (OS traps preserve D1/D2/A1)
        moveq   #0,d3                   | index
        suba.l  a2,a2                   | equal count
        suba.l  a3,a3                   | $FFFFFFFF count
        suba.l  a4,a4                   | other differences
        moveq   #0,d7                   | listed differences
1:      moveq   #31,d0
        and.w   d3,d0
        bne.s   9f
        moveq   #91,d1                  | "[nnnn]" progress mark + checkpoint every 32 entries
        bsr     appch
        move.w  d3,d0
        bsr     apphex4
        moveq   #93,d1
        bsr     appch
        bsr     drawlog                 | (the screen keeps the last mark if a trap is fatal)
        bsr     writelog
9:      move.w  d3,d0
        lsl.w   #2,d0
        movea.w d4,a1
        move.l  0(a1,d0.w),d6           | low-memory entry
        move.w  d3,d0
        cmpi.w  #0xA746,d2
        bne.s   7f
        .short  0xA746                  | _GetToolTrapAddress: D0 = trap number -> A0 = address
        bra.s   8f
7:      .short  0xA346                  | _GetOSTrapAddress
8:
        cmpa.l  d6,a0
        bne.s   2f
        addq.l  #1,a2
        bra.s   4f
2:      cmpi.l  #-1,d6
        bne.s   3f
        addq.l  #1,a3
        bra.s   5f
3:      addq.l  #1,a4
5:      cmpi.w  #12,d7
        bge.s   4f
        addq.w  #1,d7
        moveq   #32,d1
        bsr     appch
        move.w  d3,d0
        bsr     apphex4
        moveq   #58,d1
        bsr     appch
        move.l  d6,d0
        bsr     apphex
        moveq   #47,d1
        bsr     appch
        move.l  a0,d0
        bsr     apphex
        cmpi.w  #3,d7
        beq.s   6f
        cmpi.w  #7,d7
        beq.s   6f
        cmpi.w  #11,d7
        bne.s   4f
6:      bsr     appcr
4:      addq.w  #1,d3
        cmp.w   d5,d3
        ble     1b
        bsr     appcr
        lea     s_teq(pc),a0
        bsr     appstr
        move.l  a2,d0
        bsr     apphex4
        lea     s_tff(pc),a0
        bsr     appstr
        move.l  a3,d0
        bsr     apphex4
        lea     s_tdf(pc),a0
        bsr     appstr
        move.l  a4,d0
        bsr     apphex4
        bsr     appcr
        bsr     writelog
        movem.l (sp)+,d2-d7/a2-a4
        rts

| ---- low-memory table scan: d4 = base, d5 = last index.  Counts $FFFFFFFF / zero / other entries and
| prints the first 8 entries and entry $29 / $16 ("n=value").
lmscan:
        movem.l d2-d7/a2-a4,-(sp)
        moveq   #0,d3
        suba.l  a2,a2                   | $FFFFFFFF
        suba.l  a3,a3                   | zero
        suba.l  a4,a4                   | other
1:      move.w  d3,d0
        lsl.w   #2,d0
        movea.w d4,a1
        move.l  0(a1,d0.w),d6
        cmpi.l  #-1,d6
        bne.s   2f
        addq.l  #1,a2
        bra.s   4f
2:      tst.l   d6
        bne.s   3f
        addq.l  #1,a3
        bra.s   4f
3:      addq.l  #1,a4
4:      cmpi.w  #8,d3
        blt.s   5f
        cmpi.w  #0x16,d3
        beq.s   5f
        cmpi.w  #0x29,d3
        bne.s   6f
5:      moveq   #32,d1
        bsr     appch
        move.w  d3,d0
        bsr     apphex4
        moveq   #61,d1
        bsr     appch
        move.l  d6,d0
        bsr     apphex
6:      addq.w  #1,d3
        cmp.w   d5,d3
        ble.s   1b
        bsr     appcr
        lea     s_tff(pc),a0
        bsr     appstr
        move.l  a2,d0
        bsr     apphex4
        lea     s_tzero(pc),a0
        bsr     appstr
        move.l  a3,d0
        bsr     apphex4
        lea     s_tdf(pc),a0
        bsr     appstr
        move.l  a4,d0
        bsr     apphex4
        bsr     appcr
        movem.l (sp)+,d2-d7/a2-a4
        rts

| ---- parameter block -----------------------------------------------------------------------------------
clrpb:  lea     pb(a5),a0
        moveq   #31,d0
1:      clr.l   (a0)+
        dbra    d0,1b
        lea     pb(a5),a0
        rts

| fcbglue: d0.w = refNum -> "refNum/vRefNum" by the MPW GetVRefNum glue's rules (FFFF = rejected)
fcbglue:
        movem.l d0-d2/a0-a1,-(sp)
        move.w  d0,d2
        bsr     apphex4
        moveq   #47,d1                  | '/'
        bsr     appch
        moveq   #0,d1
        move.w  d2,d1
        movea.w #0x3F6,a1
        move.w  (a1),d0
        beq.s   8f
        divu.w  d0,d1
        swap    d1
        cmpi.w  #2,d1
        bne.s   8f
        movea.w #0x34E,a1
        movea.l (a1),a0
        cmp.w   (a0),d2
        bcc.s   8f
        movea.l 0x14(a0,d2.w),a0
        move.l  a0,d0
        beq.s   8f
        btst    #0,d0
        bne.s   8f
        move.w  0x4E(a0),d0
        bra.s   9f
8:      move.w  #0xFFFF,d0
9:      bsr     apphex4
        movem.l (sp)+,d0-d2/a0-a1
        rts

| tooldump: d0.w = Toolbox trap number -> "tNN=address: 16 bytes" line
tooldump:
        movem.l d0-d5/a0-a1,-(sp)
        move.w  d0,d4
        moveq   #116,d1                 | 't'
        bsr     appch
        move.w  d4,d0
        bsr     apphex2x
        moveq   #61,d1                  | '='
        bsr     appch
        move.w  d4,d0
        .short  0xA746                  | _GetToolTrapAddress
        move.l  a0,d0
        movea.l a0,a1
        bsr     apphex
        moveq   #58,d1                  | ':'
        bsr     appch
        move.l  a1,d0
        btst    #0,d0
        bne.s   2f                      | odd address: do not read
        moveq   #3,d5
1:      move.b  #0x20,d1
        bsr     appch
        move.l  (a1)+,d0
        bsr     apphex
        dbra    d5,1b
2:      bsr     appcr
        movem.l (sp)+,d0-d5/a0-a1
        rts
apphex2x:                               | d0.w low byte, 2 digits (wrapper keeps d0)
        move.l  d0,-(sp)
        bsr     apphex2
        move.l  (sp)+,d0
        rts

| ---- text buffer --------------------------------------------------------------------------------------
appch:  movem.l d0/a0,-(sp)             | d1.b = character
        move.w  loglen(a5),d0
        cmpi.w  #6000,d0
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
apppstr:
        movem.l d1-d2/a0,-(sp)          | a0 = Pascal string
        moveq   #0,d2
        move.b  (a0)+,d2
        bra.s   2f
1:      move.b  (a0)+,d1
        bsr     appch
2:      dbra    d2,1b
        movem.l (sp)+,d1-d2/a0
        rts
app4cc: movem.l d0-d2,-(sp)             | d0 = OSType
        moveq   #3,d2
1:      rol.l   #8,d0
        move.b  d0,d1
        bsr     appch
        dbra    d2,1b
        movem.l (sp)+,d0-d2
        rts
appcr:  move.l  d1,-(sp)
        moveq   #13,d1
        bsr     appch
        move.l  (sp)+,d1
        rts
apphex: move.l  d2,-(sp)                | d0 = value, 8 digits
        moveq   #7,d2
        bra.s   hexn
apphex4:
        move.l  d2,-(sp)
        swap    d0                      | low word, 4 digits
        moveq   #3,d2
        bra.s   hexn
apphex2:
        move.l  d2,-(sp)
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
        move.l  (sp)+,d2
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

| ---- log file ("LaunchProbe Log", TEXT/ttxt, default directory) ------------------------------------------
clrpbf: bsr     clrpb
        lea     fname(pc),a1
        move.l  a1,18(a0)               | ioNamePtr
        rts
writelog:
        movem.l d3/a2,-(sp)
        bsr     clrpbf
        .short  0xA008                  | _Create (dupFNErr is fine)
        bsr     clrpbf
        .short  0xA00C                  | _GetFileInfo
        tst.w   d0
        bne.s   1f
        lea     pb(a5),a0
        move.l  #0x54455854,32(a0)      | 'TEXT'
        move.l  #0x74747874,36(a0)      | 'ttxt'
        clr.w   28(a0)
        .short  0xA00D                  | _SetFileInfo
1:      bsr     clrpbf
        move.b  #3,27(a0)               | ioPermssn = fsRdWrPerm
        .short  0xA000                  | _Open
        tst.w   d0
        bne.s   9f
        move.w  24(a0),d3               | ioRefNum
        lea     pb(a5),a0               | no SetEOF(0): the log only grows, and on Copland a truncate + rewrite
                                        | lost the data (runs 20261203_083951 on read back as zeros)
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
wrect:  .short  42, 6, 474, 634         | top, left, bottom, right
wtitle: .byte   12
        .ascii  "GestaltProbe"
fname:  .byte   16
        .ascii  "GestaltProbe Log"
hexd:   .ascii  "0123456789ABCDEF"
s_head: .asciz  "GestaltProbe 1.4 - B3 D12/D10/D8  SysVersion="
s_env:  .asciz  "S env="
s_t0b:  .asciz  " tool0B="
s_t9f:  .asciz  " tool9F="
s_sf:   .asciz  "SF 214="
s_sf398: .asciz " 398="
s_sf210: .asciz " 210="
s_sfapp: .asciz " app="
s_fcb:  .asciz  "FCB 34E="
s_fcblen: .asciz " 3F6="
s_fcbtl: .asciz " len="
s_fcbmap: .asciz " map="
s_fcbapr: .asciz " apr="
s_zero: .asciz  "$0000-$003F:"
s_lm:   .asciz  "LM Toolbox $0E00:"
s_lmos: .asciz  "LM OS $0400:"
s_tzero: .asciz " zero="
s_ttool: .asciz "T Toolbox $0E00 vs _GetToolTrapAddress:"
s_tos:  .asciz  "T OS $0400 vs _GetOSTrapAddress:"
s_teq:  .asciz  "  equal="
s_tff:  .asciz  " lowmem=FFFFFFFF:"
s_tdf:  .asciz  " other="
s_end:  .asciz  "END (window closes in 10 s or on click)"
        .even
sels:
        .ascii  "Appl"
        .ascii  "BSDa"
        .ascii  "Lcns"
        .ascii  "a/ux"
        .ascii  "addr"
        .ascii  "alis"
        .ascii  "ata "
        .ascii  "atkv"
        .ascii  "atlk"
        .ascii  "bclk"
        .ascii  "cfrg"
        .ascii  "cltn"
        .ascii  "cmta"
        .ascii  "cmtc"
        .ascii  "conn"
        .ascii  "cpkr"
        .ascii  "cpnt"
        .ascii  "cput"
        .ascii  "crm "
        .ascii  "csvr"
        .ascii  "ctbv"
        .ascii  "dbac"
        .ascii  "dict"
        .ascii  "ditl"
        .ascii  "dplv"
        .ascii  "dply"
        .ascii  "drag"
        .ascii  "easy"
        .ascii  "edtn"
        .ascii  "evnt"
        .ascii  "flpy"
        .ascii  "fndr"
        .ascii  "fold"
        .ascii  "font"
        .ascii  "fpu "
        .ascii  "fs  "
        .ascii  "fsm "
        .ascii  "fxfr"
        .ascii  "gfxa"
        .ascii  "grfx"
        .ascii  "hdwr"
        .ascii  "help"
        .ascii  "hrad"
        .ascii  "icmp"
        .ascii  "icon"
        .ascii  "kbd "
        .ascii  "lmem"
        .ascii  "lram"
        .ascii  "mach"
        .ascii  "micn"
        .ascii  "misc"
        .ascii  "mixd"
        .ascii  "mmu "
        .ascii  "mtlk"
        .ascii  "nlup"
        .ascii  "nmgr"
        .ascii  "nreg"
        .ascii  "nubs"
        .ascii  "opfw"
        .ascii  "os  "
        .ascii  "ostt"
        .ascii  "pclk"
        .ascii  "pcxg"
        .ascii  "pgsz"
        .ascii  "pop!"
        .ascii  "powr"
        .ascii  "ppc "
        .ascii  "proc"
        .ascii  "prty"
        .ascii  "qd  "
        .ascii  "qdrw"
        .ascii  "qtci"
        .ascii  "qtim"
        .ascii  "qtrs"
        .ascii  "ram "
        .ascii  "rbv "
        .ascii  "rom "
        .ascii  "romv"
        .ascii  "rsrc"
        .ascii  "rtmr"
        .ascii  "sccr"
        .ascii  "sccw"
        .ascii  "scr#"
        .ascii  "scra"
        .ascii  "scri"
        .ascii  "scsi"
        .ascii  "sdev"
        .ascii  "sdvr"
        .ascii  "ser "
        .ascii  "slot"
        .ascii  "slt1"
        .ascii  "sltc"
        .ascii  "snd "
        .ascii  "srad"
        .ascii  "srta"
        .ascii  "srtb"
        .ascii  "stdf"
        .ascii  "sysa"
        .ascii  "sysu"
        .ascii  "sysv"
        .ascii  "tbtt"
        .ascii  "te  "
        .ascii  "teat"
        .ascii  "tele"
        .ascii  "term"
        .ascii  "thds"
        .ascii  "tmTE"
        .ascii  "tmTV"
        .ascii  "tmgr"
        .ascii  "tsma"
        .ascii  "tsmv"
        .ascii  "ttsc"
        .ascii  "tv  "
        .ascii  "vers"
        .ascii  "via1"
        .ascii  "via2"
        .ascii  "vm  "
        .ascii  "xlat"
        .ascii  "xttt"
        .ascii  "otan"
        .ascii  "otvr"
        .ascii  "nvsv"
        .ascii  "appr"
        .ascii  "ppcf"
        .ascii  "sysd"
        .ascii  "cpuo"
        .ascii  "dosa"
        .ascii  "sclv"
        .ascii  "spkr"
        .ascii  "cmpr"
        .long   0
