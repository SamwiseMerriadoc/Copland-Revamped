| qt_open68.s -- the 68K call of open_68k() in qt_runner.c: OpenMovieFile(spec, &refNum, fsRdPerm) as a
| classic program makes it (Movies.h: 303C 0192 AAAA; Pascal stack: room for the OSErr, then the arguments left
| to right, the SInt8 in the high half of a word); returns the OSErr in d0. The two longwords 0x11111111 and
| 0x22222222 are placeholders, words 2-3 and 5-6, which the C code fills with the addresses. Assembled into
| build/gen/m68k/qt_open68.h (68K toolchain, B4).
        .text
        subq.w  #2,sp
        move.l  #0x11111111,-(sp)       | spec
        move.l  #0x22222222,-(sp)       | &refNum
        move.b  #1,-(sp)                | fsRdPerm
        move.w  #0x0192,d0
        .short  0xAAAA                  | _QuickTimeDispatch
        move.w  (sp)+,d0
        ext.l   d0
        rts
