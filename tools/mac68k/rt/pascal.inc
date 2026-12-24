| pascal.inc -- Pascal callback thunks between the Toolbox convention and GCC's m68k C convention
| (68K toolchain Phase 3 preparation, B4; 2026-12-23). GNU as macros; include in a .S file.
|
| Pascal (Toolbox): the caller pushes space for a function result, then the arguments from first to last
| (INTEGER and Boolean take 2 bytes, a Boolean or byte in the high byte; LongInt and pointers 4); the
| callee pops the arguments; D0-D2 and A0-A1 are scratch.
| GCC m68k (SVR4): arguments from last to first, 4 bytes each (a short or Boolean widened), the caller
| pops; the result in D0, a pointer result in A0; D0, D1, A0 and A1 are scratch.
|
| Sizes are b (Boolean or byte), w (16 bits) or l (32 bits or pointer). Results are none, b, w, l (32-bit
| integer, in D0) or p (pointer, in A0).

| PASCAL_IN name, cfunc, result, sizes: a routine "name" that the Toolbox (or any Pascal caller) calls and
| that calls the C function cfunc with the same parameters in the same order.
| SIZES RUN FROM THE LAST PASCAL PARAMETER TO THE FIRST (the order in which they lie on the stack).
        .macro  PASCAL_IN name, cfunc, result, sizes:vararg
\name:
        .set    pasc_off, 0             | bytes of Pascal arguments passed over
        .set    pasc_pushed, 0          | bytes pushed for the C call
        .irp    s, \sizes
        .ifc    \s,l
        move.l  4+pasc_off+pasc_pushed(sp),-(sp)
        .set    pasc_off, pasc_off+4
        .endif
        .ifc    \s,w
        move.w  4+pasc_off+pasc_pushed(sp),d0
        ext.l   d0
        move.l  d0,-(sp)
        .set    pasc_off, pasc_off+2
        .endif
        .ifc    \s,b
        moveq   #0,d0
        move.b  4+pasc_off+pasc_pushed(sp),d0
        move.l  d0,-(sp)
        .set    pasc_off, pasc_off+2
        .endif
        .ifnb   \s
        .set    pasc_pushed, pasc_pushed+4
        .endif
        .endr
        bsr.w   \cfunc
        .if     pasc_pushed
        lea     pasc_pushed(sp),sp
        .endif
        .ifc    \result,b
        move.b  d0,4+pasc_off(sp)
        .endif
        .ifc    \result,w
        move.w  d0,4+pasc_off(sp)
        .endif
        .ifc    \result,l
        move.l  d0,4+pasc_off(sp)
        .endif
        .ifc    \result,p
        move.l  a0,4+pasc_off(sp)
        .endif
        movea.l (sp)+,a0                | return address
        .if     pasc_off
        lea     pasc_off(sp),sp         | the callee pops the arguments
        .endif
        jmp     (a0)
        .endm

| PASCAL_OUT name, result, sizes: a C function "name(proc, a1, a2, ...)" that calls the Pascal routine at
| proc with a1, a2, ... and returns its result. SIZES RUN FROM THE FIRST PARAMETER TO THE LAST.
| D2 is saved around the call (scratch for Pascal, preserved in C).
        .macro  PASCAL_OUT name, result, sizes:vararg
\name:
        move.l  d2,-(sp)
        .set    pasc_res, 0
        .ifc    \result,b
        .set    pasc_res, 2
        .endif
        .ifc    \result,w
        .set    pasc_res, 2
        .endif
        .ifc    \result,l
        .set    pasc_res, 4
        .endif
        .ifc    \result,p
        .set    pasc_res, 4
        .endif
        .if     pasc_res
        subq.l  #pasc_res,sp            | room for the result
        .endif
        .set    pasc_arg, 12            | a1 lies above saved D2, the return address and proc
        .set    pasc_pushed, 0
        .irp    s, \sizes
        .ifc    \s,l
        move.l  pasc_arg+pasc_res+pasc_pushed(sp),-(sp)
        .set    pasc_pushed, pasc_pushed+4
        .endif
        .ifc    \s,w
        move.w  pasc_arg+2+pasc_res+pasc_pushed(sp),-(sp)
        .set    pasc_pushed, pasc_pushed+2
        .endif
        .ifc    \s,b
        move.b  pasc_arg+3+pasc_res+pasc_pushed(sp),-(sp)   | A7 stays even: the byte is the high one
        .set    pasc_pushed, pasc_pushed+2
        .endif
        .ifnb   \s
        .set    pasc_arg, pasc_arg+4
        .endif
        .endr
        movea.l 8+pasc_res+pasc_pushed(sp),a0               | proc
        jsr     (a0)
        .ifc    \result,b
        moveq   #0,d0
        move.b  (sp)+,d0
        .endif
        .ifc    \result,w
        move.w  (sp)+,d0
        ext.l   d0
        .endif
        .ifc    \result,l
        move.l  (sp)+,d0
        .endif
        .ifc    \result,p
        movea.l (sp)+,a0
        move.l  a0,d0
        .endif
        move.l  (sp)+,d2
        rts
        .endm
