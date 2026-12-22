| SPDX-License-Identifier: MIT
|
| loader.s -- a type-1 SCSI driver that only loads the SCSI Manager 4.3 driver (our own code).
| Power Patcher puts it on every disk it builds (the disk then starts by itself).  The built bytes
| are config/boot/selfstart/SelfStartLoader.bin; build them with `make selfstart` in
| tools/power-patcher.
|
| The ROM reads this from the driver-map entry of type 1, checks it against its partition map
| entry and calls it, saving D1-A6 around the call:
|   +8  if the partition type has "43" at byte 12 (Apple_Driver43): D5 = DeviceIdent
|   +0  otherwise: D5 = SCSI ID
| D7 = sbData of block 0, A0 = the Apple_HFS partition entry, A1 = the address called,
| A2 = block 0, A3 = the start of the driver.
| The loader finds the driver-map entry of type $FFFF on the same disk, reads that driver into
| the system heap, checks it against its own partition map entry, and goes to it at the same
| offset with every register as the ROM gave it, except A1 and A3, which point into the new
| driver.  The driver returns straight to the ROM.  Any failure returns with D0 = -36.
| Position independent.
|
| +0 reads with the original SCSI Manager (_SCSIDispatch), READ(6).  +8 reads with SCSI
| Manager 4.3 (_SCSIAction), addressed by the whole DeviceIdent: READ(6), or READ(10) from
| block 2^21 up.  512-byte blocks.

        .equ    _SCSIDispatch, 0xA815
        .equ    _NewPtrSysClear, 0xA71E
        .equ    _DisposePtr, 0xA01F
        .equ    _SCSIAction, 0xA089
        .equ    jCacheFlush, 0x6F4

        .equ    BUF, -512               | one block
        .equ    CDB, -520
        .equ    TIB, -540               | two transfer instructions
        .equ    STAT, -542
        .equ    MSG, -544
        .equ    PBP, -548               | 4.3 parameter block, or 0
        .equ    ENTRY, -552             | entry offset, 0 or 8
        .equ    FRAME, -552
        .equ    INQSIZE, 172            | bus inquiry parameter block
        .equ    TRIES, 10
        .equ    MAXBLK, 128             | largest driver taken: 64 KB

        | A6-relative places of the saved registers, after LINK
        .equ    SAVED_A1, 4+36
        .equ    SAVED_A3, 4+44
        .equ    TARGET, 4+60

        .text
        .globl  _start
_start:
        bra.w   entry0                  | +0
        .ascii  "CLdr"
        bra.w   entry8                  | +8

entry0: subq.l  #4,%sp                  | where the final RTS goes
        movem.l %d0-%d7/%a0-%a6,-(%sp)
        link    %a6,#FRAME
        clr.l   ENTRY(%a6)
        clr.l   PBP(%a6)
        moveq   #7,%d7
        and.w   %d5,%d7                 | D7 = SCSI ID
        bra.s   common

entry8: subq.l  #4,%sp
        movem.l %d0-%d7/%a0-%a6,-(%sp)
        link    %a6,#FRAME
        moveq   #8,%d0
        move.l  %d0,ENTRY(%a6)
        clr.l   PBP(%a6)
        move.l  %d5,%d7                 | D7 = DeviceIdent

| ---- ask the bus how big a parameter block it wants, and get one ----
        lea     BUF(%a6),%a2
        move.l  %a2,%a0
        moveq   #INQSIZE/4-1,%d0
0:      clr.l   (%a0)+
        dbf     %d0,0b
        move.w  #INQSIZE,6(%a2)
        move.b  #3,8(%a2)               | SCSIBusInquiry
        move.l  %d7,12(%a2)
        move.l  %a2,%a0
        moveq   #1,%d0
        .word   _SCSIAction
        tst.w   10(%a2)
        bne     fail
        moveq   #0,%d0
        move.w  46(%a2),%d0             | scsiIOpbSize
        cmpi.w  #INQSIZE,%d0
        bcs     fail
        move.l  %d0,%d3
        .word   _NewPtrSysClear
        move.l  %a0,PBP(%a6)
        beq     fail
        move.w  %d3,6(%a0)

common:

| ---- driver map: the first entry of type $FFFF ----
        lea     BUF(%a6),%a2
        moveq   #0,%d0
        moveq   #1,%d1
        bsr     read
        bne     fail
        cmpi.w  #0x4552,(%a2)           | 'ER'
        bne     fail
        move.w  16(%a2),%d2             | number of entries
        cmpi.w  #61,%d2
        bhi     fail
        lea     18(%a2),%a0
1:      subq.w  #1,%d2
        bmi     fail
        cmpi.w  #-1,6(%a0)
        beq.s   2f
        addq.l  #8,%a0
        bra.s   1b
2:      move.l  (%a0),%d3               | D3 = first block
        moveq   #0,%d4
        move.w  4(%a0),%d4              | D4 = blocks
        beq     fail
        cmpi.w  #MAXBLK,%d4
        bhi     fail

| ---- its partition map entry: boot size and checksum ----
        moveq   #1,%d5
3:      move.l  %d5,%d0
        moveq   #1,%d1
        bsr     read
        bne     fail
        cmpi.w  #0x504D,(%a2)           | 'PM'
        bne     fail
        cmp.l   8(%a2),%d3              | starts where the driver map says
        bne.s   4f
        cmpi.l  #0x4170706C,48(%a2)     | 'Appl'
        bne.s   4f
        cmpi.l  #0x655F4472,52(%a2)     | 'e_Dr'
        bne.s   4f
        cmpi.l  #0x69766572,56(%a2)     | 'iver'
        beq.s   5f
4:      addq.l  #1,%d5
        cmp.l   4(%a2),%d5              | entries in the map
        bls.s   3b
        bra     fail
5:      move.l  96(%a2),%d6             | D6 = bytes the checksum covers
        beq     fail
        move.l  %d4,%d0
        lsl.l   #8,%d0
        add.l   %d0,%d0                 | D0 = bytes to read
        cmp.l   %d0,%d6
        bhi     fail
        move.l  116(%a2),%d5            | D5 = checksum

| ---- read it ----
        .word   _NewPtrSysClear
        move.l  %a0,%d0
        beq     fail
        move.l  %a0,%a3                 | A3 = the driver
        move.l  %a3,%a2
        move.l  %d3,%d0
        move.l  %d4,%d1
        bsr     read
        bne.s   drop

        move.l  %a3,%a0
        move.l  %d6,%d1
        moveq   #0,%d0
        moveq   #0,%d2
6:      move.b  (%a0)+,%d2
        add.w   %d2,%d0
        rol.w   #1,%d0
        subq.l  #1,%d1
        bne.s   6b
        tst.w   %d0
        bne.s   7f
        moveq   #-1,%d0
7:      cmp.w   %d5,%d0
        bne.s   drop

        move.l  jCacheFlush.w,%a0
        jsr     (%a0)
        move.l  %a3,SAVED_A3(%a6)
        move.l  %a3,%d0
        add.l   ENTRY(%a6),%d0
        move.l  %d0,SAVED_A1(%a6)
        move.l  %d0,TARGET(%a6)
        bsr     dropPB
        unlk    %a6
        movem.l (%sp)+,%d0-%d7/%a0-%a6
        rts                             | into the driver; the ROM's return address is below

drop:   move.l  %a3,%a0
        .word   _DisposePtr
fail:   bsr     dropPB
        unlk    %a6
        movem.l (%sp)+,%d0-%d7/%a0-%a6
        addq.l  #4,%sp
        moveq   #-36,%d0                | ioErr
        rts

dropPB: move.l  PBP(%a6),%d0
        beq.s   9f
        move.l  %d0,%a0
        .word   _DisposePtr
9:      rts

| ---- read D1 blocks (1..255) from block D0 of the disk D7 to (A2) ----
| Z set on success.  Changes D0-D2, A0-A1.
read:
        tst.l   ENTRY(%a6)
        bne     read43
        move.l  %d0,%d2
        andi.l  #0xFFE00000,%d2         | READ(6) cannot reach it
        bne.s   9b                      | RTS with Z clear
        movem.l %d3-%d5,-(%sp)
        ori.l   #0x08000000,%d0         | READ(6), 21-bit block number
        move.l  %d0,CDB(%a6)
        move.b  %d1,CDB+4(%a6)
        clr.b   CDB+5(%a6)
        moveq   #0,%d3
        move.b  %d1,%d3
        lsl.l   #8,%d3
        add.l   %d3,%d3                 | D3 = bytes
        move.w  #1,TIB(%a6)             | scInc  buffer, count
        move.l  %a2,TIB+2(%a6)
        move.l  %d3,TIB+6(%a6)
        move.w  #7,TIB+10(%a6)          | scStop
        clr.l   TIB+12(%a6)
        clr.l   TIB+16(%a6)
        moveq   #TRIES-1,%d4

again:  clr.w   -(%sp)                  | the result word, used by every call below
        move.w  #1,-(%sp)               | SCSIGet
        .word   _SCSIDispatch
        tst.w   (%sp)
        bne.s   retry
        move.w  %d7,-(%sp)
        move.w  #2,-(%sp)               | SCSISelect
        .word   _SCSIDispatch
        tst.w   (%sp)
        bne.s   retry
        pea     CDB(%a6)
        move.w  #6,-(%sp)
        move.w  #3,-(%sp)               | SCSICmd
        .word   _SCSIDispatch
        move.w  (%sp),%d5
        bne.s   8f
        pea     TIB(%a6)
        move.w  #5,-(%sp)               | SCSIRead
        .word   _SCSIDispatch
        move.w  (%sp),%d5
8:      move.w  #-1,STAT(%a6)
        pea     STAT(%a6)
        pea     MSG(%a6)
        move.l  #300,-(%sp)             | ticks
        move.w  #4,-(%sp)               | SCSIComplete
        .word   _SCSIDispatch
        or.w    (%sp),%d5
        or.w    STAT(%a6),%d5           | good status is 0
        bne.s   retry
        addq.l  #2,%sp
        movem.l (%sp)+,%d3-%d5
        moveq   #0,%d0
        rts
retry:  addq.l  #2,%sp
        dbf     %d4,again
        movem.l (%sp)+,%d3-%d5
        moveq   #1,%d0
        rts

read43:
        movem.l %d3-%d4/%a3-%a4,-(%sp)
        move.l  PBP(%a6),%a4
        lea     68(%a4),%a3             | the CDB
        moveq   #0,%d3
        move.b  %d1,%d3                 | D3 = blocks
        move.l  %d0,%d2
        andi.l  #0xFFE00000,%d2
        bne.s   1f
        ori.l   #0x08000000,%d0         | READ(6)
        move.l  %d0,(%a3)+
        move.b  %d3,(%a3)+
        clr.b   (%a3)
        moveq   #6,%d0
        bra.s   2f
1:      move.w  #0x2800,(%a3)+          | READ(10)
        move.l  %d0,(%a3)+
        clr.b   (%a3)+
        clr.b   (%a3)+
        move.b  %d3,(%a3)+
        clr.b   (%a3)
        moveq   #10,%d0
2:      move.b  %d0,53(%a4)             | CDB length
        lsl.l   #8,%d3
        add.l   %d3,%d3
        move.l  %d3,44(%a4)             | bytes
        move.l  %a2,40(%a4)             | buffer
        move.b  #1,8(%a4)               | SCSIExecIO
        move.l  %d7,12(%a4)             | DeviceIdent
        clr.l   16(%a4)                 | no completion: wait here
        move.l  #0x60040000,20(%a4)     | flags, as the ROM sets them
        move.w  #2,94(%a4)              | I/O flags, as the ROM sets them
        move.b  #1,103(%a4)             | transfer type: polled
        moveq   #TRIES-1,%d4
3:      clr.b   60(%a4)                 | SCSI status
        move.l  %a4,%a0
        moveq   #1,%d0
        .word   _SCSIAction
        move.w  10(%a4),%d0
        beq.s   4f
        cmpi.w  #0xE112,%d0             | data run error: the ROM takes it, the checksum judges
        bne.s   5f
4:      tst.b   60(%a4)
        bne.s   5f
        movem.l (%sp)+,%d3-%d4/%a3-%a4
        moveq   #0,%d0
        rts
5:      eori.w  #4,94(%a4)              | the ROM's other setting, for older disks
        dbf     %d4,3b
        movem.l (%sp)+,%d3-%d4/%a3-%a4
        moveq   #1,%d0
        rts
