| pack7_stub.s -- gPack7Stub, the 68K stub installed as the _Pack7 trap address by
| source/copland/system/blue_box_68k_exception_vectors.c (68K toolchain Phase 2 pilot, B4; Claude, 2026-12-19).
|
| The Makefile assembles this file with the host's GNU m68k binutils and turns it into
| build/gen/m68k/pack7_stub.h with tools/mac68k/stub2h (owner decision 2026-12-19, option (a):
| generated headers live under build/ and are never committed). The header defines the C array
| gPack7Stub[10] and one kPack7StubPatch_<label>_WordOffset per patch_<label> symbol below.
|
| On entry the selector word is at 4(sp). Selectors 0 and 1 go on to D11E4's routine descriptor;
| 2 and up go to our gPack7Decimal descriptor. Both jump targets are written at install time.

        .text
        cmpi.w  #2,4(sp)
        bcs.s   original
        .word   0x4EF9          | jmp (xxx).L to gPack7Decimal
patch_ours:
        .long   0               | written at install time
original:
        .word   0x4EF9          | jmp (xxx).L to D11E4's routine descriptor
patch_theirs:
        .long   0               | written at install time
