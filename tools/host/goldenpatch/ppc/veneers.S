/* F-77: the calls of hfs_exchange_extents.c into HFSFileSystem. The C code follows the System V frame layout,
 * the fragment Apple's: each veneer gives the callee a frame of its own. The "bl ." of each is set by
 * goldenpatch to the routine's address. */
        .macro  GLUE name
        .globl  \name
\name:
        mflr    0
        stwu    1,-64(1)
        stw     0,60(1)
        .globl  call_\name
call_\name:
        bl      .
        lwz     2,20(1)
        lwz     0,60(1)
        mtlr    0
        addi    1,1,64
        blr
        .endm
        .macro  LOCAL_CALL name
        .globl  \name
\name:
        mflr    0
        stwu    1,-64(1)
        stw     0,60(1)
        .globl  call_\name
call_\name:
        bl      .
        lwz     0,60(1)
        mtlr    0
        addi    1,1,64
        blr
        .endm
        .text
        GLUE    v_search
        GLUE    v_iterate
        GLUE    v_insert
        GLUE    v_replace
        GLUE    v_delete
        GLUE    v_information
        GLUE    v_free
        LOCAL_CALL v_catalog_search
        LOCAL_CALL v_catalog_replace
        LOCAL_CALL v_flush_extents
        LOCAL_CALL v_flush_system_file
/* PoolAllocate(the fragment's pool, size, 1) */
        .globl  v_allocate
v_allocate:
        mflr    0
        stwu    1,-64(1)
        stw     0,60(1)
        mr      4,3
        lwz     3,14032(2)
        li      5,1
        .globl  call_v_allocate
call_v_allocate:
        bl      .
        lwz     2,20(1)
        lwz     0,60(1)
        mtlr    0
        addi    1,1,64
        blr
	.section .note.GNU-stack,"",@progbits
