| sound_dispatch_stub.s -- gSoundDispatchStub, the 68K stub installed as the _SoundDispatch trap address by
| source/copland/system/blue_box_68k_exception_vectors.c (FBB-2; 68K toolchain Phase 2 step 4, B4).
|
| The Makefile assembles this file with the host's GNU m68k binutils and turns it into
| build/gen/m68k/sound_dispatch_stub.h with tools/mac68k/stub2h. The header defines gSoundDispatchStub[12] and
| one kSoundDispatchStubPatch_<label>_WordOffset per patch_<label> symbol below.
|
| D11E4's _SoundDispatch descriptor has no record for selector 0x00000010 (D0), MACEVersion. It is called
| as  CLR.L -(SP); MOVE.L #$10,D0; _SoundDispatch, so the result slot is at 4(sp) on entry. The stub
| answers it with the value System 7.5.5 returns on the PowerPC reference (0x01028000) and passes every
| other selector to D11E4's descriptor, whose address is written at install time.

        .text
        cmpi.l  #0x00000010,d0
        bne.s   original
        move.l  #0x01028000,4(sp)      | kMACEVersion755PPC
        rts
original:
        .word   0x4EF9                  | jmp (xxx).L to D11E4's routine descriptor
patch_theirs:
        .long   0                       | written at install time
