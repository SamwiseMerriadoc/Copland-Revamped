| call_check.s -- card_ext.s called as the panel calls it, under qemu-m68k (no Toolbox here, so only the
| messages that make no trap): the result lands where Pascal wants it and the callee takes its 28 bytes off.
| Exit status 0, or the number of the check that failed. MESSAGE, VALUE and WANT come from --defsym.
        .text
        .globl  _start
_start:
        move.l  %sp,%d7
        clr.l   -(%sp)                  | result
        move.w  #MESSAGE,-(%sp)
        move.w  #0,-(%sp)               | item
        move.w  #3,-(%sp)               | numItems
        move.l  #VALUE,-(%sp)
        move.l  #0,-(%sp)               | dialog
        move.l  #0,-(%sp)               | event
        move.w  #1,-(%sp)               | screen
        move.l  #0,-(%sp)               | screens
        move.l  #0,-(%sp)               | changed
        move.l  #0x11223344,%d3
        movea.l #0x55667788,%a2
        jsr     entry
        moveq   #1,%d1
        move.l  (%sp)+,%d0
        cmp.l   %d7,%sp                 | the stack is where it was
        bne.s   out
        moveq   #2,%d1
        cmp.l   #WANT,%d0
        bne.s   out
        moveq   #3,%d1
        cmp.l   #0x11223344,%d3         | registers kept
        bne.s   out
        cmpa.l  #0x55667788,%a2
        bne.s   out
        moveq   #0,%d1
out:    moveq   #1,%d0
        trap    #0
