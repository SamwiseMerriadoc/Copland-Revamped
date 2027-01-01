# quickdraw_gqg_guard (FBB-6): _eGetQDGlobals returns usable globals when the 68K A5 world is not.
#
# File changed:  :System Libraries:Quickdraw (D11E4 with the F-01 and F-24q patches).
# Patched by:    quickdraw_gqg_guard() and apply_quickdraw_gqg_guard() in ../stage4b.c. The code is built word by word
#                (la_w), so there is no C array; the block below is compared with a hash of what that function builds.
#
# What was wrong: on an exception exit a 68K A5 can be left pointing one byte past CurrentA5, and the CFM
# termination routines that run during ExitTask read the QuickDraw globals through it and fault. Every reader goes
# through _eGetQDGlobals.
#
# What this code does: it returns *A5 - 0xCA when A5 is even and mapped, *A5 is even and the globals are mapped, and
# private, valid globals otherwise. The last good (A5, *A5) pair is cached, so the mapping calls are made only when
# it changes. "Mapped" is decided by the Kernel's CurrentAddressSpaceID and GetAreaFromAddress.
#
# Where: appended at the end of the code section. A branch at code+0xAB30, which replaces "lwz r4,0(r3)", leads
# here; the code returns by branching to the function's own epilogue at code+0xAB48.
#
# Registers: in r3 = the 68K A5; out r3 = the globals. r4, r5, r6, r0, r12, CTR, LR, cr0 are used.
# Stack: 56(r1) keeps A5 and 60(r1) keeps *A5 in _eGetQDGlobals' frame; is_mapped makes its own 80-byte frame, with
# the argument at 60(r1) and the area ID at 64(r1).
#
# Values known only when the patcher runs. The block uses these EXAMPLE values, as the hash does:
#   BASE 0x10000       the real base is the old end of the code section
#   dCache  = -0x100   TOC offset of the new 8-byte cache (A5, *A5); the private globals follow it
#   dBlock  = -0x200   TOC offset of the private globals (332 bytes of new zero-filled data)
#   dSpaceID = -0x300  TOC offset of the import CurrentAddressSpaceID
#   dGetArea = -0x400  TOC offset of the import GetAreaFromAddress

	.set	dCache, -0x100
	.set	dBlock, -0x200
	.set	dSpaceID, -0x300
	.set	dGetArea, -0x400

	.set	rSP, 1
	.set	rTOC, 2
	.set	GLOBALS_BELOW_A5PTR, 0xCA	# globals = *A5 - 0xCA; thePort is at globals + 0xCA
	.set	SAVE_A5, 56
	.set	SAVE_PTR, 60

	# layout of the private globals
	.set	RANDSEED, 0x4C
	.set	ARROW, 0x5E			# the arrow cursor, 34 halfwords
	.set	THEPORT, 0xCA
	.set	PORT, 208			# an all-zero port, except what is set below
	.set	PORT_VISRGN, PORT + 24
	.set	PORT_CLIPRGN, PORT + 28
	.set	REGION, 316			# an empty region (rgnSize 10)
	.set	MASTER, 328			# its master pointer; nonzero = the globals are set up

	# store the next halfword of the arrow cursor
	.macro	CURSOR value
	li	0, (\value ^ 0x8000) - 0x8000
	sth	0, cursorAt(6)
	.set	cursorAt, cursorAt + 2
	.endm

	# call through the transition vector at TOC offset \slot; the callee returns to the caller of this glue
	.macro	GLUE slot
	lwz	12, \slot(rTOC)
	stw	rTOC, 20(rSP)
	lwz	0, 0(12)
	lwz	rTOC, 4(12)
	mtctr	0
	bctr
	.endm

# BUILT guard IN quickdraw_gqg_guard FILE stage4b.c BASE 0x10000 CPU ppc SHA256 abe168d73b3ad012648889f153b9b45f2412bac8f4ccf226add85187e35560ce
# SYM epilogue=0xAB48
	.text
	.set	cursorAt, ARROW

	# an odd A5 cannot be a real one
	andi.	0, 3, 1
	bne	private_globals

	# fast path: the same A5 holding the same pointer was checked before
	lwz	5, dCache(rTOC)
	cmplw	3, 5
	bne	check_a5
	lwz	4, 0(3)
	lwz	5, dCache+4(rTOC)
	cmplw	4, 5
	bne	check_a5
	addi	3, 4, -GLOBALS_BELOW_A5PTR
	b	epilogue

check_a5:
	# both ends of the longword at A5 must be mapped before it is read
	stw	3, SAVE_A5(rSP)
	mr	4, 3
	bl	is_mapped
	bne	private_globals
	lwz	4, SAVE_A5(rSP)
	addi	4, 4, 3
	bl	is_mapped
	bne	private_globals

	# the pointer stored there must be even
	lwz	3, SAVE_A5(rSP)
	lwz	4, 0(3)
	andi.	0, 4, 1
	bne	private_globals

	# the globals it points to must be mapped: the byte at *A5 - 0xCA, and a second byte
	stw	4, SAVE_PTR(rSP)
	addi	4, 4, -GLOBALS_BELOW_A5PTR
	bl	is_mapped
	bne	private_globals
	lwz	4, SAVE_PTR(rSP)
	addi	4, 4, 3			# as built: *A5 + 3, not the globals' start + 3
	bl	is_mapped
	bne	private_globals

	# all good: remember the pair and return the program's own globals
	lwz	3, SAVE_A5(rSP)
	stw	3, dCache(rTOC)
	lwz	4, SAVE_PTR(rSP)
	stw	4, dCache+4(rTOC)
	addi	3, 4, -GLOBALS_BELOW_A5PTR
	b	epilogue

private_globals:
	addi	6, rTOC, dBlock
	lwz	0, MASTER(6)
	cmpwi	0, 0
	bne	return_private		# set up by an earlier call

	li	0, 1
	stw	0, RANDSEED(6)

	# the standard arrow: 16 rows of data, 16 of mask, the hot spot
	.irp	row, 0x0000,0x4000,0x6000,0x7000,0x7800,0x7C00,0x7E00,0x7F00,0x7F80,0x7C00,0x6C00,0x4600,0x0600,0x0300,0x0300,0x0000
	CURSOR	\row
	.endr
	.irp	row, 0xC000,0xE000,0xF000,0xF800,0xFC00,0xFE00,0xFF00,0xFF80,0xFFC0,0xFFE0,0xFE00,0xEF00,0xCF00,0x8780,0x0780,0x0380
	CURSOR	\row
	.endr
	.irp	spot, 0x0001,0x0001
	CURSOR	\spot
	.endr

	# an empty region, reached through its master pointer, as the port's visible and clip regions
	li	0, 10
	sth	0, REGION(6)
	addi	5, 6, REGION
	addi	0, 6, MASTER
	stw	0, PORT_VISRGN(6)
	stw	0, PORT_CLIPRGN(6)

	# thePort = &port, written as two halfwords because +0xCA is not word aligned
	addi	0, 6, PORT
	sth	0, THEPORT+2(6)
	srwi	0, 0, 16
	sth	0, THEPORT(6)

	# written last: from here on the globals count as set up
	stw	5, MASTER(6)

return_private:
	mr	3, 6
	b	epilogue

# in: r4 = an address. out: cr0 "equal" when it is mapped in the current address space.
is_mapped:
	mflr	0
	stw	0, 8(rSP)
	stwu	rSP, -80(rSP)
	stw	4, 60(rSP)
	bl	current_space_id
	lwz	rTOC, 20(rSP)
	lwz	4, 60(rSP)
	addi	5, rSP, 64		# receives the area ID, which is not used
	bl	get_area
	lwz	rTOC, 20(rSP)
	cmpwi	3, 0			# noErr = mapped
	addi	rSP, rSP, 80
	lwz	0, 8(rSP)
	mtlr	0
	blr

current_space_id:
	GLUE	dSpaceID
get_area:
	GLUE	dGetArea
