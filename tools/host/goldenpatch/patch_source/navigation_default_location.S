# navigation_default_location (D8): Navigation dialogs start in the last folder used.
#
# File changed:  :System Libraries:Navigation (D11E4), MetaNavigationPanel::GetDefaultLocation.
# Patched by:    apply_navigation_default_location() in ../stage4b.c; navigation_default_location() builds the
#                code with the label assembler (la_w).
#
# What was wrong: D11E4's routine always returns the Desktop.
#
# What this code does: the routine's first instruction branches to this new body. It returns, as an 'fss '
# descriptor in the result (r5), the folder named by SFSaveDisk and CurDirStore, checked with FSMakeFSSpec; if
# they are unset or invalid it returns the Desktop, as before.
#
# BASE is an example value (the end of the code section). Frame (160 bytes): 56 FSSpec, 136 vRefNum,
# 140 empty name.

	.set	rResult, 31
	.set	SPEC, 56
	.set	VREFNUM, 136
	.set	EMPTY_NAME, 140

# BUILT default_location IN navigation_default_location FILE stage4b.c BASE 0x70000 CPU ppc SHA256 a8cf424a4d642298ae7f117439ff1c4e9dd68378c0900488964fbff1134bb769
# SYM LMGetSFSaveDisk=0x5F364
# SYM LMGetCurDirStore=0x5F6DC
# SYM FSMakeFSSpec=0x60954
# SYM AECreateDesc=0x5F484
# SYM DesktopIconInfo_ctor=0x196C
# SYM DesktopIconInfo_MakeAEDesc=0x2124
	.text
	mflr	0
	stw	rResult, -4(1)
	stw	0, 8(1)
	stwu	1, -160(1)
	mr	rResult, 5

	# SFSaveDisk holds the negated volume reference number
	bl	LMGetSFSaveDisk
	lwz	2, 20(1)
	extsh	3, 3
	neg	3, 3
	sth	3, VREFNUM(1)
	bl	LMGetCurDirStore
	lwz	2, 20(1)
	mr.	4, 3			# directory ID 0: nothing stored yet
	beq	desktop
	lha	3, VREFNUM(1)
	cmpwi	3, 0			# a volume reference number is negative
	bge	desktop

	# does that folder still exist?
	li	0, 0
	stb	0, EMPTY_NAME(1)
	addi	5, 1, EMPTY_NAME
	addi	6, 1, SPEC
	bl	FSMakeFSSpec
	lwz	2, 20(1)
	cmpwi	3, 0
	bne	desktop

	# AECreateDesc('fss ', &spec, 70, result)
	lis	3, 0x6673
	ori	3, 3, 0x7320
	addi	4, 1, SPEC
	li	5, 70
	mr	6, rResult
	bl	AECreateDesc
	lwz	2, 20(1)
	cmpwi	3, 0
	beq	done

desktop:
	# what D11E4 did: a DesktopIconInfo made into the result descriptor
	addi	3, 1, SPEC
	bl	DesktopIconInfo_ctor
	nop
	addi	3, 1, SPEC
	mr	4, rResult
	li	5, 0
	li	6, 0
	bl	DesktopIconInfo_MakeAEDesc
	nop
done:
	addi	1, 1, 160
	lwz	0, 8(1)
	mtlr	0
	lwz	rResult, -4(1)
	blr
