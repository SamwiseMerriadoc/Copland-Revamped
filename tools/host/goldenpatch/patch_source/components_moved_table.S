# components_moved_table (F-75, gray screen at the start): stubs that follow a component table that has moved.
#
# File changed:  :System Libraries:Components (after components_connection_list), appended to its code section. The
#                patcher turns the "bl" at each of 13 call sites (cmt_sites[]) into a bl to one of these stubs.
# Built by:      cmt_stub_words() in ../stage4b.c, once for each entry of cmt_stubs[].
#
# What was wrong: the registered-component table (0x54-byte records, base G+0x18, G = the pointer at 0x28A) grows
# by allocating a new block and freeing the old one. Functions kept a record pointer in their frame while code
# that may register components ran, and then used the freed block.
# What a stub does: remember the table base, call the original target (only r0, r11, r12 changed before: the
# arguments are intact), and add new base - old base to the named stack slots of the CALLER's frame (a slot that
# holds 0 where marked stays 0). Where the site reloads r2, the stub saves it there. _LoadComponent's stub also
# keeps the record's generation byte (+0x29); if the component was unregistered while it loaded, it writes nothing
# and leaves by _LoadComponent's own failure exit.
#
# Stub frame (64 bytes): 56(r1) the old table base, 60(r1) the generation byte.
# Example value in this listing: the stubs start at 0x10000 (really the end of the code section).

	.set	rSP, 1
	.set	rTOC, 2
	.set	LM_G, 0x28A
	.set	TABLE, 0x18
	.set	GENERATION, 0x29
	.set	OLD_BASE, 56
	.set	OLD_GEN, 60

	# add the table's movement (r11) to the caller's slot at \slot
	.macro	FOLLOW slot, may_be_nil
	lwz	12, \slot(rSP)
	.if \may_be_nil
	cmpwi	12, 0
	beq	9f
	.endif
	add	12, 12, 11
	stw	12, \slot(rSP)
9:
	.endm

	# glue: the site is followed by a TOC reload; check: _LoadComponent's generation test
	.macro	STUB target, slot0, slot1=0, nil0=0, glue=0, check=0
	mflr	0
	stw	0, 8(rSP)
	.if \glue
	stw	rTOC, 20(rSP)
	.endif
	stwu	rSP, -64(rSP)
	lwz	12, LM_G(0)
	lwz	12, TABLE(12)
	stw	12, OLD_BASE(rSP)
	.if \check
	lbz	11, GENERATION(3)
	stw	11, OLD_GEN(rSP)
	.endif
	bl	\target
	.if \glue
	lwz	rTOC, 20(rSP)
	.endif
	lwz	12, LM_G(0)
	lwz	12, TABLE(12)
	lwz	11, OLD_BASE(rSP)
	subf	11, 11, 12
	.if \check
	lwz	0, OLD_GEN(rSP)
	.endif
	addi	rSP, rSP, 64
	FOLLOW	\slot0, \nil0
	.if \slot1
	FOLLOW	\slot1, 0
	.endif
	.if \check
	lbz	12, GENERATION(12)
	cmpw	12, 0
	bne	8f
	.endif
	lwz	0, 8(rSP)
	mtlr	0
	blr
	.if \check
8:	b	load_failed
	.endif
	.endm

# BUILT stubs IN cmt_stub_words FILE stage4b.c BASE 0x10000 CPU ppc SHA256 e326499e2f0bfed7e8da455c3ecf15c14919ed16c1823ebe077dcac01f9d5868
# SYM ResolveFromDisk=0x8138
# SYM ResolveFromMemory=0x8150
# SYM CallComponentUnregister=0x7C28
# SYM CloseComponentConnection=0x5540
# SYM CloseComponent=0x7928
# SYM getComponentVersion=0x5C14
# SYM DestroyComponent=0x7FE8
# SYM ResolveComponentMainRoutine=0x55B0
# SYM load_failed=0x5824
	.text
	# ResolveCodeFragment, GetDiskFragment
	STUB	ResolveFromDisk, 0x1B8, glue=1
	# ResolveCodeFragment, GetMemFragment
	STUB	ResolveFromMemory, 0x1B8, glue=1
	# _UnregisterComponent, CallComponentUnregister
	STUB	CallComponentUnregister, 0x38, glue=1
	# _UnloadComponent, CloseComponentConnection
	STUB	CloseComponentConnection, 0x3C
	# _DestroyComponent, CloseComponent
	STUB	CloseComponent, 0x38, glue=1
	# DestroyOlder, getComponentVersion
	STUB	getComponentVersion, 0x38, 0x68, nil0=1
	# DestroyOlder, DestroyComponent
	STUB	DestroyComponent, 0x38, 0x68, nil0=1, glue=1
	# KillHeapComponents, DestroyComponent
	STUB	DestroyComponent, 0x38, nil0=1, glue=1
	# _LoadComponent, ResolveComponentMainRoutine
	STUB	ResolveComponentMainRoutine, 0x3C, check=1
