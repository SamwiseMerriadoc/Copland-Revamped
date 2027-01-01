# memory_handle_check (FBB-5): a fake handle is ignored instead of crashing the Memory Manager.
#
# File changed:  :System Libraries:Memory (D11E4).
# Patched by:    memory_handle_check_pef() in ../stage4b.c; memory_checked_lookup() builds this code. The
#                8-word stub each of the 12 call sites also gets is built by memory_site_stub(), which has the
#                instructions in its comments.
#
# What was wrong: HyperCard 2.3 builds fake handles for its definition procedures and the Window Manager calls
# HGetState/HLock/HSetState on them. Copland's debug Memory library looks the block up and faults.
#
# What this code does: it stands in front of GetHandleHeap (r3 = handle h, r4 = &heap, r5 = &block). h is real
# when it lies in a zone (system, application, temporary, or the classic ApplZone/SysZone), the heap found for
# it holds its master pointer's block, and that heap's type is 3 or 7. Heaps outside every zone (shared Toolbox
# heaps) are checked by structure instead. A real handle goes on to GetHandleHeap unchanged; anything else
# returns 1 with heap = TheZone and block = 0.
#
# BASE is an example value (the end of the code section) and 0x100 an example TOC offset of the new
# GetAreaFromAddress import. The master pointer p = *h; the block header word at p-4 leads back to its heap.
# Frame (80 bytes): 56 h, 60 &heap, 64 &block, 68 area ID, 72 address space ID, 76 candidate heap.

	.set	rTOC, 2
	.set	H, 56
	.set	HEAP_OUT, 60
	.set	BLOCK_OUT, 64
	.set	AREA, 68
	.set	SPACE, 72
	.set	HEAP2, 76
	.set	ZONE_LOW, 0x18			# heap bounds and type in a zone header
	.set	ZONE_HIGH, 0x40
	.set	ZONE_TYPE, 0x1E
	.set	tocGetAreaFromAddress, 0x100

# BUILT checked_lookup IN memory_checked_lookup FILE stage4b.c BASE 0x20000 CPU ppc SHA256 80e308d6e04cc67f67b761b7f6b5741b0eaf0e439a89e3984a204e90ee1c0948
# SYM IsAddressInSysZone=0x669C
# SYM IsAddressInAppZone=0x672C
# SYM IsAddressInTempZone=0x67BC
# SYM GetSystemZone=0x10C18
# SYM GetApplicationZone=0x109AC
# SYM GetTempZone=0x10AF0
# SYM GetTheZone=0x10D54
# SYM FindInHeapTree=0x5B90
# SYM LMGetApplZone=0x16B00
# SYM LMGetSysZone=0x16B18
# SYM CurrentAddressSpaceID=0x168F0
# SYM GetHandleHeap=0x4DF4
	.text
	mflr	0
	stw	0, 8(1)
	stwu	1, -0x50(1)
	stw	3, H(1)
	stw	4, HEAP_OUT(1)
	stw	5, BLOCK_OUT(1)

	# which of the process's zones holds h?
	bl	IsAddressInSysZone
	cmpwi	3, 0
	beq	try_app
	bl	GetSystemZone
	b	in_zone
try_app:
	lwz	3, H(1)
	bl	IsAddressInAppZone
	cmpwi	3, 0
	beq	try_temp
	bl	GetApplicationZone
	b	in_zone
try_temp:
	lwz	3, H(1)
	bl	IsAddressInTempZone
	cmpwi	3, 0
	beq	try_lm_appl
	bl	GetTempZone
	b	in_zone
	# a classic program's partition heap is not one of its Copland process's zones
try_lm_appl:
	bl	LMGetApplZone
	lwz	rTOC, 20(1)
	cmpwi	3, 0
	beq	try_lm_sys
	lwz	7, H(1)
	lwz	8, ZONE_LOW(3)
	cmplw	7, 8
	blt	try_lm_sys
	lwz	8, ZONE_HIGH(3)
	cmplw	7, 8
	bge	try_lm_sys
	b	in_zone
try_lm_sys:
	bl	LMGetSysZone
	lwz	rTOC, 20(1)
	cmpwi	3, 0
	beq	outside_zones
	lwz	7, H(1)
	lwz	8, ZONE_LOW(3)
	cmplw	7, 8
	blt	outside_zones
	lwz	8, ZONE_HIGH(3)
	cmplw	7, 8
	bge	outside_zones

in_zone:
	# the innermost heap in that zone that contains h
	mr	4, 3
	lwz	3, H(1)
	bl	FindInHeapTree
	cmpwi	3, 0
	beq	fake
	mr	6, 3
	lwz	7, H(1)
	lwz	8, 0(7)			# p = *h
	cmpwi	8, 0
	beq	real			# an empty handle is GetHandleHeap's business
	# p - 16 .. p must lie inside the heap
	lwz	9, ZONE_LOW(6)
	lwz	10, ZONE_HIGH(6)
	addi	11, 8, -0x10
	cmplw	11, 9
	blt	fake
	cmplw	8, 10
	bge	fake
	# heap2 = h - (offset in the block header): the heap that claims this master pointer
	lwz	11, -4(8)
	subf	11, 11, 7
	andi.	12, 11, 3
	bne	fake
	cmplw	11, 6			# the same heap
	beq	check_type
	cmplw	11, 9			# or a heap inside it that also contains h
	blt	fake
	cmplw	11, 10
	bge	fake
	lwz	12, ZONE_LOW(11)
	cmplw	7, 12
	blt	fake
	lwz	12, ZONE_HIGH(11)
	cmplw	7, 12
	bge	fake
check_type:
	lbz	12, ZONE_TYPE(11)	# the test GetHandleHeap itself makes
	cmpwi	12, 3
	beq	real
	cmpwi	12, 7
	bne	fake

real:
	lwz	3, H(1)
	lwz	4, HEAP_OUT(1)
	lwz	5, BLOCK_OUT(1)
	addi	1, 1, 0x50
	lwz	0, 8(1)
	mtlr	0
	b	GetHandleHeap		# tail call: it returns to our caller

outside_zones:
	# check the handle's own structure, probing each address before reading it
	bl	CurrentAddressSpaceID
	lwz	rTOC, 20(1)
	stw	3, SPACE(1)
	lwz	7, H(1)
	lwz	8, 0(7)
	cmpwi	8, 0
	beq	real
	andi.	12, 8, 3
	bne	fake
	# is the header word at p - 4 mapped?
	lwz	3, SPACE(1)
	addi	4, 8, -4
	addi	5, 1, AREA
	bl	get_area
	lwz	rTOC, 20(1)
	cmpwi	3, 0
	bne	fake
	lwz	7, H(1)
	lwz	8, 0(7)
	lwz	11, -4(8)
	subf	11, 11, 7
	andi.	12, 11, 3		# heap2 must be aligned, below h and within 64 MB of it
	bne	fake
	cmplw	11, 7
	bge	fake
	subf	12, 11, 7
	lis	0, 0x400
	cmplw	12, 0
	bge	fake
	stw	11, HEAP2(1)
	# is the start of that heap header mapped, and its end?
	lwz	3, SPACE(1)
	mr	4, 11
	addi	5, 1, AREA
	bl	get_area
	lwz	rTOC, 20(1)
	cmpwi	3, 0
	bne	fake
	lwz	3, SPACE(1)
	lwz	4, HEAP2(1)
	addi	4, 4, 0x40
	addi	5, 1, AREA
	bl	get_area
	lwz	rTOC, 20(1)
	cmpwi	3, 0
	bne	fake
	lwz	7, H(1)
	lwz	8, 0(7)
	lwz	11, HEAP2(1)
	lbz	12, ZONE_TYPE(11)
	cmpwi	12, 3
	beq	check_bounds
	cmpwi	12, 7
	bne	fake
check_bounds:
	# it must hold both h and the block around p
	lwz	9, ZONE_LOW(11)
	lwz	10, ZONE_HIGH(11)
	cmplw	7, 9
	blt	fake
	cmplw	7, 10
	bge	fake
	addi	11, 8, -0x10
	cmplw	11, 9
	blt	fake
	cmplw	8, 10
	bge	fake
	b	real

fake:
	bl	GetTheZone
	lwz	4, HEAP_OUT(1)
	stw	3, 0(4)
	li	0, 0
	lwz	5, BLOCK_OUT(1)
	stw	0, 0(5)
	li	3, 1			# "not a handle" (real error codes are 0 or negative)
	addi	1, 1, 0x50
	lwz	0, 8(1)
	mtlr	0
	blr

# the call to the imported GetAreaFromAddress through its transition vector
get_area:
	lwz	12, tocGetAreaFromAddress(rTOC)
	stw	rTOC, 20(1)
	lwz	0, 0(12)
	lwz	rTOC, 4(12)
	mtctr	0
	bctr
