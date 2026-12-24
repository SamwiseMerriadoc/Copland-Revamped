| card_ext.s -- our own card maker's extension ('mntr'), the test piece for "Sounds & Monitors" "Options..."
| (source/copland/system/sm_options.h says what the panel passes). It has no Apple code.
|
| function(message, item, numItems: integer; value: longint; dialog; var event; screen: integer; screens;
|          var changed: boolean): longint        -- Pascal: the callee takes the 28 bytes off the stack
|
| What it shows in its dialog, so that a picture proves it ran: a title, a check box, and a line that reads
| "Started on screen 1" (or 2), then "Box on, click 1", "Box off, click 2", ... The click count travels in the
| value the panel keeps for it. Assembled with FAILS=1 it answers its set-up message with error 7.
|
| Position independent: build.sh refuses any relocation.

        .equ    OldA6, 0
        .equ    Changed, 8
        .equ    Screens, 12
        .equ    Screen, 16
        .equ    Event, 18
        .equ    Dialog, 22
        .equ    Value, 26
        .equ    NumItems, 30
        .equ    Item, 32
        .equ    Message, 34
        .equ    Result, 36

        .equ    Type, -2                | locals: GetDItem's answers and the status line
        .equ    Hand, -6
        .equ    Box, -14
        .equ    Line, -48

        .equ    BoxItem, 2              | our own item numbers, from 1
        .equ    LineItem, 3

        .equ    _GetDItem, 0xA98D
        .equ    _SetIText, 0xA98F
        .equ    _GetCtlValue, 0xA960
        .equ    _SetCtlValue, 0xA963

        .text
        .globl  entry
entry:
        link.w  %a6,#-48
        movem.l %d3-%d4/%a2,-(%sp)
        move.l  Value(%a6),Result(%a6)  | unless said otherwise: keep the value
        move.w  Message(%a6),%d0
        cmpi.w  #1,%d0
        beq.s   setup
        cmpi.w  #4,%d0
        beq     click
        cmpi.w  #9,%d0
        beq     key
        bra     done

setup:
.ifdef FAILS
        moveq   #7,%d0
        move.l  %d0,Result(%a6)
        bra     done
.endif
        move.l  #0x10000,Result(%a6)    | a value outside 1..255, with no clicks yet
        lea     started(%pc),%a2
        bsr     copy
        cmpi.w  #1,Screen(%a6)
        beq.s   1f
        move.b  #'2',-1(%a0)            | the string's last character is the screen's number
1:      bra     show

click:
        move.w  Item(%a6),%d0
        sub.w   NumItems(%a6),%d0
        cmpi.w  #BoxItem,%d0
        bne     done
        moveq   #BoxItem,%d3
        bsr     get_item
        clr.w   -(%sp)                  | room for GetControlValue's answer
        move.l  Hand(%a6),-(%sp)
        .short  _GetCtlValue
        move.w  (%sp)+,%d4
        eori.w  #1,%d4
        move.l  Hand(%a6),-(%sp)
        move.w  %d4,-(%sp)
        .short  _SetCtlValue
        move.l  Value(%a6),%d3          | one more click
        addq.l  #1,%d3
        move.l  %d3,Result(%a6)
        lea     now_off(%pc),%a2
        tst.w   %d4
        beq.s   2f
        lea     now_on(%pc),%a2
2:      bsr     copy
        andi.l  #7,%d3                  | the count shown: 1..7, then from 0 again
        addi.b  #'0',%d3
        move.b  %d3,-1(%a0)
        bra     show

key:
        lea     key_seen(%pc),%a2
        bsr     copy

show:                                   | the line at Line(%a6) into our third item
        moveq   #LineItem,%d3
        bsr     get_item
        move.l  Hand(%a6),-(%sp)
        pea     Line(%a6)
        .short  _SetIText
done:
        movem.l (%sp)+,%d3-%d4/%a2
        unlk    %a6
        movea.l (%sp)+,%a0
        lea     28(%sp),%sp
        jmp     (%a0)

| The Pascal string at a2 to Line(a6); a0 is left one past its end.
copy:
        lea     Line(%a6),%a0
        moveq   #0,%d0
        move.b  (%a2),%d0
1:      move.b  (%a2)+,(%a0)+
        dbf     %d0,1b
        rts

| GetDialogItem of our item d3 (the dialog's item NumItems + d3).
get_item:
        move.w  NumItems(%a6),%d0
        add.w   %d3,%d0
        move.l  Dialog(%a6),-(%sp)
        move.w  %d0,-(%sp)
        pea     Type(%a6)
        pea     Hand(%a6)
        pea     Box(%a6)
        .short  _GetDItem
        rts

started:  .byte 19
          .ascii "Started on screen 1"
now_on:   .byte 15
          .ascii "Box on, click 0"
now_off:  .byte 16
          .ascii "Box off, click 0"
key_seen: .byte 8
          .ascii "Key seen"
        .even
