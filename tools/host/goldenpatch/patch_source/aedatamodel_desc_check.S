# aedatamodel_desc_check (F-32): a descriptor that is not the library's own fails with -1704 instead of
# faulting. This file covers the appended code: entry stubs A and B, the test Valid(desc), and the stubs C1..C7.
#
# File changed:  :System Libraries:AEDataModel (D11E4).
# Patched by:    aedm_desc_check_pef() in ../stage4b.c; aedm_stub() holds these words as w[].
#
# What was wrong: the library reads dataHandle+8 unchecked, so a descriptor whose dataHandle is not one of its
# own 0x18-byte records takes a task exception.
#
# What this code does: Valid(desc) accepts a dataHandle D that is word aligned, readable for 0x18 bytes
# (Kernel:CheckUserAccess, a new import), starts with 'aevt', and whose root D+8 is 0 or a readable aligned word.
#   A  reached from code+0xDC84; replaces "lwz r4,56(r1)"; on refusal leaves through the epilogue with -1704
#   B  reached from code+0xDB68; replaces "lwz r7,56(r1)"; on refusal takes the function's own -1704 exit
# The caller has already tested for a null descriptor, so dataHandle 0 is never probed.
#
# Valid: in r3 = the descriptor; out r3 = 0 good, 1 bad. Frame of 64 bytes; D is kept at 56(r1).

	.set	rTOC, 2
	.set	SAVE_LR, 8
	.set	SAVE_TOC, 20
	.set	FRAME, 64
	.set	SAVE_D, 56
	.set	DESC_DATA_HANDLE, 4
	.set	REC_TAG, 0
	.set	REC_ROOT, 8
	.set	REC_SIZE, 0x18
	.set	errAENotAEDesc, -1704
	.set	tocCheckUserAccess, 0		# filled in by the patcher: the new import's TOC offset

	# call the imported function through its transition vector
	.macro	CHECK_USER_ACCESS
	lwz	12, tocCheckUserAccess(rTOC)
	stw	rTOC, SAVE_TOC(1)
	lwz	0, 0(12)
	lwz	rTOC, 4(12)
	mtctr	0
	bctrl
	lwz	rTOC, SAVE_TOC(1)
	.endm

# ARRAY w IN aedm_stub FILE stage4b.c BASE 0xF4D8 CPU ppc PART 0 248
# LET slot_disp=0x0
	.text

# ---- A: entry from code+0xDC84
stub_a:
	lwz	3, 88(1)		# the descriptor
	.long	0x00000000		# filled in by the patcher: bl valid
	cmpwi	3, 0
	.long	0x00000000		# filled in by the patcher: bne refused_a
	lwz	4, 56(1)		# the replaced instruction
	.long	0x00000000		# filled in by the patcher: b code+0xDC88

# ---- B: entry from code+0xDB68
stub_b:
	lwz	3, 88(1)
	.long	0x00000000		# filled in by the patcher: bl valid
	cmpwi	3, 0
	.long	0x00000000		# filled in by the patcher: bne code+0xDB40
	lwz	7, 56(1)		# the replaced instruction
	.long	0x00000000		# filled in by the patcher: b code+0xDB6C

refused_a:
	li	3, errAENotAEDesc
	.long	0x00000000		# filled in by the patcher: b code+0xDCD4

# ---- Valid(desc)
valid:
	mflr	0
	stw	0, SAVE_LR(1)
	stwu	1, -FRAME(1)
	# D must be word aligned before anything is read through it
	lwz	4, DESC_DATA_HANDLE(3)
	andi.	5, 4, 3
	.long	0x00000000		# filled in by the patcher: bne bad
	# is the whole record readable?
	stw	4, SAVE_D(1)
	mr	3, 4
	li	4, REC_SIZE
	li	5, 1
	CHECK_USER_ACCESS
	cmpwi	3, 0
	.long	0x00000000		# filled in by the patcher: bne bad
	# the library's one allocator stores 'aevt' in every record
	lwz	4, SAVE_D(1)
	lwz	5, REC_TAG(4)
	lis	6, 0x6165		# 'ae'
	ori	6, 6, 0x7674		# 'vt'
	cmplw	5, 6
	.long	0x00000000		# filled in by the patcher: bne bad
	# no root is fine; address 0 is not probed
	lwz	3, REC_ROOT(4)
	cmplwi	3, 0
	.long	0x00000000		# filled in by the patcher: beq good
	andi.	5, 3, 3
	.long	0x00000000		# filled in by the patcher: bne bad
	li	4, 4
	li	5, 1
	CHECK_USER_ACCESS
	cmpwi	3, 0
	.long	0x00000000		# filled in by the patcher: bne bad
good:
	li	3, 0
	.long	0x00000000		# filled in by the patcher: b out
bad:
	li	3, 1
out:
	addi	1, 1, FRAME
	lwz	0, SAVE_LR(1)
	mtlr	0
	blr

# ---- The stubs C1..C7 (code+0xF5D8), built word by word by aedm_cstubs(). Each is: load the descriptor, call
# Valid, and on refusal leave through the function's own failure path. The one instruction each site replaced
# is carried out before the branch back.
#   C1 _eAEDuplicateDesc            C2 _eAEDisposeDesc           C3 _eAEConvertDescToAEDF
#   C4 AddUnusedParameter           C5 RemoveUnusedParameter     C6 _eAECreateStreamToAppendDescList
#   C7 AEConvertDescToAppleEvent
# BUILT cstubs IN aedm_cstubs FILE stage4b.c BASE 0xF5D8 CPU ppc SHA256 13617922bd41fcbeffb7585f41bff7ad52684e243cc92e1114c798426975d482
# SYM valid_fn=0xF510
# SYM c1_resume=0x78BC
# SYM c1_fail=0x79FC
# SYM c2_resume=0x7788
# SYM c2_clear=0xEEC4
# SYM c2_exit=0x7840
# SYM c3_resume=0x660C
# SYM c3_fail=0x6600
# SYM c4_resume=0x4EC8
# SYM c4_fail=0x4EBC
# SYM c5_resume=0x5090
# SYM c5_fail=0x5084
# SYM c6_resume=0xBFA0
# SYM c6_exit=0xC1CC
# SYM c7_resume=0x43B4
# SYM c7_exit=0x4764
	.text
	# load the descriptor from \slot and go to \fail unless Valid accepts it
	.macro	GUARD slot, fail
	lwz	3, \slot(1)
	bl	valid_fn
	cmpwi	3, 0
	bne	\fail
	.endm

# C1: refusal puts -1704 in the result slot and takes the function's error tail
	GUARD	120, 1f
	lwz	3, 120(1)		# replaced instruction
	b	c1_resume
1:	li	3, errAENotAEDesc
	stw	3, 56(1)
	b	c1_fail
# C2: refusal still clears the descriptor, then returns -1704
	GUARD	88, 2f
	lwz	4, 88(1)		# replaced instruction
	b	c2_resume
2:	lwz	3, 88(1)
	bl	c2_clear
	lwz	rTOC, SAVE_TOC(1)
	li	3, errAENotAEDesc
	b	c2_exit
# C3, C4, C5: refusal takes the function's own exit
	GUARD	120, 3f
	lwz	3, 120(1)		# replaced instruction
	b	c3_resume
3:	b	c3_fail
	GUARD	120, 4f
	lwz	3, 120(1)		# replaced instruction
	b	c4_resume
4:	b	c4_fail
	GUARD	104, 5f
	lwz	3, 104(1)		# replaced instruction
	b	c5_resume
5:	b	c5_fail
# C6: a null dataHandle fails too; refusal sets *stream = 0
	lwz	3, 104(1)		# the list descriptor
	lwz	4, DESC_DATA_HANDLE(3)
	cmplwi	4, 0
	beq	6f
	bl	valid_fn
	cmpwi	3, 0
	bne	6f
	lwz	3, 108(1)		# replaced instruction
	b	c6_resume
6:	lwz	4, 112(1)		# the stream pointer
	li	5, 0
	stw	5, 0(4)
	li	3, errAENotAEDesc
	b	c6_exit
# C7: at the top of AEConvertDescToAppleEvent, before anything is allocated
	lwz	3, 128(1)		# the target descriptor
	lwz	4, DESC_DATA_HANDLE(3)
	cmplwi	4, 0
	beq	7f
	bl	valid_fn
	cmpwi	3, 0
	bne	7f
	li	3, 0			# replaced instruction
	b	c7_resume
7:	li	3, errAENotAEDesc
	b	c7_exit
