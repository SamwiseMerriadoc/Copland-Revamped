| layer_dispatch_stub.s -- gLayerDispatchStub, the 68K front end installed as the _LayerDispatch trap address
| by source/copland/system/blue_box_68k_exception_vectors.c (FBB-4; 68K toolchain Phase 2 step 4, B4). The
| Makefile assembles this file and turns it into build/gen/m68k/layer_dispatch_stub.h with stub2h.
|
| The selector is in D0. Selectors 3 (GetCurLayer) and 6 (GetSubWindows) go to our descriptors; every other
| selector goes to D11E4's descriptor. All three addresses are written at install time.

        .text
        cmpi.w  #3,d0
        beq.s   getCurLayer
        cmpi.w  #6,d0
        beq.s   getSubWindows
        .word   0x4EF9                  | jmp (xxx).L to D11E4's routine descriptor
patch_theirs:
        .long   0
getCurLayer:
        .word   0x4EF9                  | jmp (xxx).L to gLayerDescriptors[0]
patch_curLayer:
        .long   0
getSubWindows:
        .word   0x4EF9                  | jmp (xxx).L to gLayerDescriptors[1]
patch_subWindows:
        .long   0
