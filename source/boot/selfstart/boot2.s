| SPDX-License-Identifier: MIT
|
| boot2.s -- 'boot' 2 of Copland's System file, for PCI Power Macs (our own code).
|
| The ROM's boot block loads it with GetResource('boot', 2) and jumps to its first byte with
| A3 = the handle and A0 = the code.  It writes Copland's Open Firmware start settings into NVRAM and
| restarts the machine once; then Open Firmware starts Copland and this code is not reached again.
| It never returns: every path ends in a restart or in a message and a halt.
|
| Rules that prevent an endless restart: the settings are compared by value, not by layout; if they are
| already there, nothing is written and nothing is restarted.  Before the restart a mark is put in
| extended PRAM (byte MARKAT, lost with the same battery): if the next start finds the settings missing
| and the mark set, the firmware did not keep them; the mark is cleared and nothing else is done.  The
| mark is also cleared whenever the settings are found in place.
|
| Position independent; 68020.  Power Patcher (tools/power-patcher/gp_selfstart.c) appends the
| settings table at the label "table" when it builds a disk; the file config/boot/selfstart/
| SelfStartBoot2.bin holds the code only (`make selfstart` in tools/power-patcher builds it).
|
| Registers in the main line:  A2 = this machine's settings set   A5 = table   A4 = area as read (2 KB)
|                              A3 = wanted area (2 KB)            D7 = NVRAM address of the area

        .equ    AREA,      0x800        | size of Open Firmware's area
        .equ    NVSIZE,    0x2000
        .equ    HEADER,    0x5C         | first byte the string heap may use
        .equ    STRS,      0x34         | ten (address.w, length.w) pairs
        .equ    S_MASK,    0            | one settings set: 32 bytes
        .equ    S_FLAGS,   4
        .equ    S_HASBASE, 8
        .equ    S_BASE,    12
        .equ    S_NVOFF,   16           | text offsets are from "table"; length -1 = leave as it is
        .equ    S_NVLEN,   20
        .equ    S_BCOFF,   24
        .equ    S_BCLEN,   28
        .equ    SETSIZE,   32
        .equ    MARKAT,    0x000100D7   | _ReadXPRam / _WriteXPRam: one byte at extended PRAM $D7
        .equ    MARK,      0xC7

        .text
        .globl  _start
_start:
        movea.l %a3,%a0
        .short  0xA029                  | _HLock: the code must not move while it allocates
        move.l  #0x6D616368,%d0         | 'mach'
        .short  0xA1AD                  | _Gestalt
        lea     mMachine(%pc),%a1
        tst.w   %d0
        bne.w   message
        move.l  %a0,%d0
        lea     table(%pc),%a5
        movea.l %a5,%a2
        cmpi.l  #67,%d0                 | 9500
        beq.s   1f
        cmpi.l  #68,%d0                 | 7500
        beq.s   1f
        cmpi.l  #69,%d0                 | 8500
        beq.s   1f
        cmpi.l  #108,%d0                | 7200
        beq.s   1f
        cmpi.l  #510,%d0                | beige G3
        bne.w   message
        lea     SETSIZE(%a5),%a2
1:
        move.w  #0xAAF3,%d0             | is the NVRAM call there?
        .short  0xA746                  | _GetToolTrapAddress
        move.l  %a0,%d3
        move.w  #0xA89F,%d0             | _Unimplemented
        .short  0xA746
        lea     mNoCall(%pc),%a1
        cmp.l   %a0,%d3
        beq.w   message

        move.l  #2*AREA,%d0
        .short  0xA71E                  | _NewPtr ,Sys,Clear
        lea     mMemory(%pc),%a1
        tst.w   %d0
        bne.w   message
        movea.l %a0,%a4
        lea     AREA(%a0),%a3

| ---- find the area: $1275, version 5, 8 pages, at a multiple of 256, checksum and strings right
        moveq   #0,%d7
find:   move.l  %d7,%d1
        bsr.w   nvread
        cmpi.b  #0x12,%d0
        bne.s   next
        addq.l  #1,%d1
        bsr.w   nvread
        cmpi.b  #0x75,%d0
        bne.s   next
        addq.l  #1,%d1
        bsr.w   nvread
        cmpi.b  #5,%d0
        bne.s   next
        addq.l  #1,%d1
        bsr.w   nvread
        cmpi.b  #AREA/256,%d0
        bne.s   next
        bsr.w   readarea
        bsr.w   valid
        beq.s   found
next:   addi.l  #0x100,%d7
        cmpi.l  #NVSIZE-AREA,%d7
        ble.s   find
        lea     mNoArea(%pc),%a1
        bsr.w   lost                    | with the mark set, say that instead
        bra.w   message

found:  bsr.w   build
        beq.s   1f
        lea     mFull(%pc),%a1
        bsr.w   lost
        bra.w   message
1:      bsr.w   same
        bne.s   1f
        bsr.w   markset                 | in place: the next loss of the settings is repaired again
        bne.s   4f
        moveq   #0,%d1
        bsr.w   markwrite
4:      lea     mSame(%pc),%a1
        bra.w   message
1:      bsr.w   markset                 | missing again after we wrote them: write nothing
        bne.s   1f
        lea     mLost(%pc),%a1
        bsr.w   lost
        bra.w   message
1:

| ---- write the bytes that differ; the checksum last, so that a cut-off write leaves a bad checksum
        moveq   #0,%d4
1:      cmpi.w  #4,%d4
        beq.s   2f
        cmpi.w  #5,%d4
        beq.s   2f
        bsr.w   putbyte
2:      addq.w  #1,%d4
        cmpi.w  #AREA,%d4
        blt.s   1b
        moveq   #4,%d4
        bsr.w   putbyte
        moveq   #5,%d4
        bsr.w   putbyte

        bsr.w   readarea                | read everything back and compare
        movea.l %a4,%a0
        movea.l %a3,%a1
        move.w  #AREA-1,%d0
3:      cmpm.b  (%a0)+,(%a1)+
        dbne    %d0,3b
        lea     mVerify(%pc),%a1
        bne.w   message

        move.b  #MARK,%d1
        bsr.w   markwrite
        bsr.w   markset                 | without the mark there is no restart by ourselves
        lea     mRestart(%pc),%a1
        bne.w   message

        move.w  #2,-(%sp)               | restart
        .short  0xA895                  | _ShutDown
        lea     mRestart(%pc),%a1       | (it does not come back)
        bra.w   message

putbyte:                                | D4 = offset in the area
        move.b  0(%a3,%d4.w),%d2
        cmp.b   0(%a4,%d4.w),%d2
        beq.s   1f
        moveq   #0,%d1
        move.w  %d4,%d1
        add.l   %d7,%d1
        bsr.w   nvwrite
1:      rts

| ---- the mark.  All registers but the named ones are kept.
lost:                                   | if the mark is set: clear it, A1 = mLost
        bsr.s   markset
        bne.s   1f
        moveq   #0,%d1
        bsr.s   markwrite
        lea     mLost(%pc),%a1
1:      rts
markset:                                | Z set if the mark is there
        movem.l %d0-%d3/%a0-%a3,-(%sp)
        subq.w  #2,%sp
        movea.l %sp,%a0
        clr.w   (%a0)
        move.l  #MARKAT,%d0
        .short  0xA051                  | _ReadXPRam
        move.b  (%sp),%d0
        addq.w  #2,%sp
        cmpi.b  #MARK,%d0
        movem.l (%sp)+,%d0-%d3/%a0-%a3   | keeps the condition codes
        rts
markwrite:                              | D1.b = value
        movem.l %d0-%d3/%a0-%a3,-(%sp)
        subq.w  #2,%sp
        movea.l %sp,%a0
        move.b  %d1,(%a0)
        move.l  #MARKAT,%d0
        .short  0xA052                  | _WriteXPRam
        addq.w  #2,%sp
        movem.l (%sp)+,%d0-%d3/%a0-%a3
        rts

| ---- NVRAM.  _ReadNVRAM / _WriteNVRAM: trap $AAF3, D0 = $022E / $032F (high byte = words of arguments,
| ---- which the call removes).  All registers are kept here, whatever the ROM routine does with them.
nvread:                                 | D1 = address  ->  D0.b
        movem.l %d1-%d7/%a0-%a6,-(%sp)
        subq.w  #2,%sp                  | the result
        move.l  %d1,-(%sp)
        move.w  #0x022E,%d0
        .short  0xAAF3
        moveq   #0,%d0
        move.b  (%sp)+,%d0
        movem.l (%sp)+,%d1-%d7/%a0-%a6
        rts
nvwrite:                                | D1 = address, D2.b = value
        movem.l %d0-%d7/%a0-%a6,-(%sp)
        move.l  %d1,-(%sp)
        move.b  %d2,-(%sp)
        move.w  #0x032F,%d0
        .short  0xAAF3
        movem.l (%sp)+,%d0-%d7/%a0-%a6
        rts

readarea:                               | NVRAM D7 .. D7+$7FF -> (A4)
        movem.l %d0-%d2/%a0,-(%sp)
        movea.l %a4,%a0
        move.l  %d7,%d1
        move.w  #AREA-1,%d2
1:      bsr.s   nvread
        move.b  %d0,(%a0)+
        addq.l  #1,%d1
        dbra    %d2,1b
        movem.l (%sp)+,%d0-%d2/%a0
        rts

checksum:                               | A0 = area  ->  D0.w = ones-complement sum of its 1024 words
        moveq   #0,%d0
        moveq   #0,%d1
        move.w  #AREA/2-1,%d2
1:      move.w  (%a0)+,%d1
        add.l   %d1,%d0
        dbra    %d2,1b
2:      move.l  %d0,%d1
        swap    %d1
        tst.w   %d1
        beq.s   3f
        andi.l  #0xFFFF,%d0
        andi.l  #0xFFFF,%d1
        add.l   %d1,%d0
        bra.s   2b
3:      rts

| D6 = offset of the string whose pair is at 0(A0); D5 = its length (both long)
pair:   moveq   #0,%d6
        move.w  (%a0),%d6
        sub.l   %d7,%d6
        moveq   #0,%d5
        move.w  2(%a0),%d5
        rts

valid:  movea.l %a4,%a0                 | Z set if (A4) is a good area
        bsr.s   checksum
        cmpi.w  #0xFFFF,%d0
        bne.s   9f
        moveq   #0,%d3
        move.w  6(%a4),%d3              | "here": the floor of the heap
        sub.l   %d7,%d3
        cmpi.l  #HEADER,%d3
        blt.s   9f
        cmpi.l  #AREA,%d3
        bgt.s   9f
        lea     STRS(%a4),%a0
        moveq   #9,%d4
1:      bsr.s   pair
        tst.l   %d5
        beq.s   2f
        cmp.l   %d3,%d6
        blt.s   9f
        add.l   %d5,%d6
        cmpi.l  #AREA,%d6
        bgt.s   9f
2:      addq.l  #4,%a0
        dbra    %d4,1b
        moveq   #0,%d0
        rts
9:      moveq   #1,%d0
        rts

| ---- (A3) = (A4) with our settings; the heap packed again from the top, in variable order, as Open
| ---- Firmware itself lays out a fresh area.  Z clear if the strings do not fit.
build:  movea.l %a4,%a0
        movea.l %a3,%a1
        move.w  #AREA/4-1,%d0
1:      move.l  (%a0)+,(%a1)+
        dbra    %d0,1b
        moveq   #0,%d3
        move.w  6(%a4),%d3
        sub.l   %d7,%d3                 | floor (offset)
        move.l  %d3,%d0
2:      cmpi.l  #AREA,%d0
        bge.s   3f
        clr.b   0(%a3,%d0.l)
        addq.l  #1,%d0
        bra.s   2b
3:      move.l  #AREA,%d2               | D2 = top of the free space (offset)
        moveq   #0,%d4                  | D4 = variable 0..9
4:      move.l  %d4,%d0
        lsl.l   #2,%d0
        lea     STRS(%a4),%a0
        adda.l  %d0,%a0
        bsr.w   pair
        lea     0(%a4,%d6.l),%a0        | source: the old string
        cmpi.w  #8,%d4                  | nvramrc
        bne.s   5f
        tst.l   S_NVLEN(%a2)
        bmi.s   6f
        movea.l %a5,%a0
        adda.l  S_NVOFF(%a2),%a0
        move.l  S_NVLEN(%a2),%d5
        bra.s   6f
5:      cmpi.w  #9,%d4                  | boot-command
        bne.s   6f
        tst.l   S_BCLEN(%a2)
        bmi.s   6f
        movea.l %a5,%a0
        adda.l  S_BCOFF(%a2),%a0
        move.l  S_BCLEN(%a2),%d5
6:      sub.l   %d5,%d2
        cmp.l   %d3,%d2
        blt.s   9f
        lea     0(%a3,%d2.l),%a1
        move.l  %d5,%d0
        bra.s   8f
7:      move.b  (%a0)+,(%a1)+
8:      subq.l  #1,%d0
        bpl.s   7b
        move.l  %d4,%d0
        lsl.l   #2,%d0
        lea     STRS(%a3),%a1
        adda.l  %d0,%a1
        move.l  %d7,%d0
        add.l   %d2,%d0
        move.w  %d0,(%a1)+
        move.w  %d5,(%a1)
        addq.l  #1,%d4
        cmpi.w  #10,%d4
        blt.s   4b
        move.l  %d7,%d0
        add.l   %d2,%d0
        move.w  %d0,8(%a3)              | "top"
        move.l  S_MASK(%a2),%d0
        not.l   %d0
        and.l   12(%a3),%d0
        or.l    S_FLAGS(%a2),%d0
        move.l  %d0,12(%a3)
        tst.l   S_HASBASE(%a2)
        beq.s   1f
        move.l  S_BASE(%a2),0x20(%a3)   | load-base
1:      clr.w   4(%a3)
        movea.l %a3,%a0
        bsr.w   checksum
        not.w   %d0
        move.w  %d0,4(%a3)
        moveq   #0,%d0
        rts
9:      moveq   #1,%d0
        rts

| ---- Z set if (A3) and (A4) hold the same settings: flags and numbers, and every string's text.
same:   lea     12(%a3),%a0
        lea     12(%a4),%a1
        moveq   #STRS-12-1,%d0
1:      cmpm.b  (%a0)+,(%a1)+
        dbne    %d0,1b
        bne.s   9f
        moveq   #9,%d4
        lea     STRS(%a3),%a0
        lea     STRS(%a4),%a1
2:      bsr.w   pair                    | wanted
        move.l  %d5,%d2
        move.l  %d6,%d1
        exg     %a0,%a1
        bsr.w   pair                    | present
        exg     %a0,%a1
        cmp.l   %d5,%d2
        bne.s   9f
        tst.l   %d5
        beq.s   5f
        movem.l %a0-%a1,-(%sp)
        lea     0(%a3,%d1.l),%a0
        lea     0(%a4,%d6.l),%a1
        subq.l  #1,%d5
3:      cmpm.b  (%a0)+,(%a1)+
        dbne    %d5,3b
        movem.l (%sp)+,%a0-%a1          | keeps the condition codes
        bne.s   9f
5:      addq.l  #4,%a0
        addq.l  #4,%a1
        dbra    %d4,2b
        moveq   #0,%d0
        rts
9:      moveq   #1,%d0
        rts

| ---- message: A1 = Pascal string.  Draws it in a port of its own, with QuickDraw globals of its own on
| ---- the stack (the way the ROM draws its start-up icons), and halts.
message:
        movea.l %a1,%a4
        move.b  0x8F3,%d3               | QDExist: leave it as it was
        lea     -4(%sp),%a5
        suba.w  #346,%sp
        pea     -4(%a5)
        .short  0xA86E                  | _InitGraf
        move.b  %d3,0x8F3
        suba.w  #108,%sp
        move.l  %sp,-(%sp)
        .short  0xA86F                  | _OpenPort
        .short  0xA8FE                  | _InitFonts
        move.l  #0x0060026C,-(%sp)      | Rect: bottom 96, right 620
        move.l  #0x00140014,-(%sp)      |       top 20, left 20
        move.l  %sp,%a3
        move.l  %a3,-(%sp)
        .short  0xA8A3                  | _EraseRect
        move.l  %a3,-(%sp)
        .short  0xA8A1                  | _FrameRect
        move.l  #0x002C0020,-(%sp)      | Point: v 44, h 32
        .short  0xA893                  | _MoveTo
        pea     mTitle(%pc)
        .short  0xA884                  | _DrawString
        move.l  #0x00480020,-(%sp)      | v 72, h 32
        .short  0xA893
        move.l  %a4,-(%sp)
        .short  0xA884
halt:   bra.s   halt

        .macro  PSTR label, text
\label: .byte   \label\()_e - \label - 1
        .ascii  "\text"
\label\()_e:
        .endm
        PSTR    mTitle,   "Copland could not set up this Mac to start by itself."
        PSTR    mMachine, "This model of Mac is not supported. Nothing was changed."
        PSTR    mNoCall,  "This ROM has no NVRAM call. Nothing was changed."
        PSTR    mMemory,  "Not enough memory. Nothing was changed."
        PSTR    mNoArea,  "No valid Open Firmware settings found. Nothing was changed."
        PSTR    mFull,    "No room for the settings in NVRAM. Nothing was changed."
        PSTR    mSame,    "The settings are in place, but Open Firmware did not start Copland."
        PSTR    mVerify,  "NVRAM did not keep the settings. Turn the Mac off."
        PSTR    mRestart, "The settings are saved. Please restart the Mac."
        PSTR    mLost,    "The start settings were lost again. Restart the Mac to try once more."
        .even
table:                                  | Power Patcher appends two sets and their texts here
