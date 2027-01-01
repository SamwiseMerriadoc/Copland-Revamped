# navigation_documents_folder: the Open and Save panels can start in the "Documents" folder.
#
# File changed:  :System Libraries:Navigation, appended to its code section. The patcher turns the first word of
#                MetaNavigationPanelGetDefaultLocation (code+0x41A44, a branch to the earlier default-name wrapper)
#                into a branch here.
# Built by:      navigation_documents_wrapper() in ../stage4b.c.
#
# What the code does: if the file "Documents Folder On" is in the Preferences folder, the default location is the
# folder "Documents" at the root of the system disk (it is made if it is missing), returned as an 'fss '
# descriptor. In every other case, or on any error ("Documents" being a file is one), the arguments are restored
# and the earlier wrapper runs. All calls are ones Navigation already imports.
#
# Frame (0xD0): 0x38 vRefNum, 0x3C dirID, 0x40 new folder's ID, 0x44..0x4C r3..r5, 0x50 FSSpec of the folder (and
# first of the setting file), 0x98 the setting file's name, 0xB0 "Documents", 0xBC FInfo.
#
# Example values in this listing: BASE 0x60000 (really the end of the code section) and earlier_wrapper 0x5F800.

	.set	rSP, 1
	.set	rTOC, 2
	.set	VREF, 0x38
	.set	DIRID, 0x3C
	.set	NEWID, 0x40
	.set	SAVE_ARGS, 0x44
	.set	SPEC, 0x50
	.set	SETTING, 0x98
	.set	DOCS, 0xB0
	.set	FINFO, 0xBC
	.set	FRAME, 0xD0

	# store four bytes of a string on the stack
	.macro	STORE word, off
	lis	0, \word >> 16
	ori	0, 0, \word & 0xFFFF
	stw	0, \off(rSP)
	.endm
	.macro	CALL target
	bl	\target
	lwz	rTOC, 20(rSP)
	.endm
	.macro	LEAVE
	addi	rSP, rSP, FRAME
	lwz	0, 8(rSP)
	mtlr	0
	.endm

# BUILT navigation_documents IN navigation_documents_wrapper FILE stage4b.c BASE 0x60000 CPU ppc SHA256 9d4d5027b5cdd943475b0b75a72653b960ff57b95094e3528aa5d122662c8afe
# SYM FindFolder=0x5F034
# SYM FSMakeFSSpec=0x60954
# SYM FSpGetFInfo=0x5FC4C
# SYM FSpDirCreate=0x5F13C
# SYM AECreateDesc=0x5F484
# SYM earlier_wrapper=0x5F800
	.text
start:
	mflr	0
	stw	0, 8(rSP)
	stwu	rSP, -FRAME(rSP)
	stw	3, SAVE_ARGS(rSP)
	stw	4, SAVE_ARGS+4(rSP)
	stw	5, SAVE_ARGS+8(rSP)
	# the two names, as Pascal strings
	STORE	0x13446F63, SETTING		# "\023Documents Folder On"
	STORE	0x756D656E, SETTING+4
	STORE	0x74732046, SETTING+8
	STORE	0x6F6C6465, SETTING+12
	STORE	0x72204F6E, SETTING+16
	STORE	0x09446F63, DOCS		# "\011Documents"
	STORE	0x756D656E, DOCS+4
	STORE	0x74730000, DOCS+8
	# FindFolder(kOnSystemDisk, 'pref', false, &vRefNum, &dirID)
	li	3, -32768
	lis	4, 0x7072
	ori	4, 4, 0x6566
	li	5, 0
	addi	6, rSP, VREF
	addi	7, rSP, DIRID
	CALL	FindFolder
	cmpwi	3, 0
	bne	original
	# is the setting file there?
	lha	3, VREF(rSP)
	lwz	4, DIRID(rSP)
	addi	5, rSP, SETTING
	addi	6, rSP, SPEC
	CALL	FSMakeFSSpec
	cmpwi	3, 0
	bne	original
	# FSMakeFSSpec(vRefNum, root directory, "Documents", &spec)
	lha	3, VREF(rSP)
	li	4, 2
	addi	5, rSP, DOCS
	addi	6, rSP, SPEC
	CALL	FSMakeFSSpec
	cmpwi	3, -43				# fnfErr: make the folder
	beq	make_folder
	cmpwi	3, 0
	bne	original
	# it exists: FSpGetFInfo succeeds only for a file, which is an error here
	addi	3, rSP, SPEC
	addi	4, rSP, FINFO
	CALL	FSpGetFInfo
	cmpwi	3, 0
	beq	original
	b	give_result
make_folder:
	addi	3, rSP, SPEC
	li	4, 0
	addi	5, rSP, NEWID
	CALL	FSpDirCreate
	cmpwi	3, 0
	bne	original
give_result:
	# AECreateDesc('fss ', &spec, 70, the caller's descriptor)
	lis	3, 0x6673
	ori	3, 3, 0x7320
	addi	4, rSP, SPEC
	li	5, 70
	lwz	6, SAVE_ARGS+8(rSP)
	CALL	AECreateDesc
	cmpwi	3, 0
	bne	original
	LEAVE
	blr
original:
	lwz	3, SAVE_ARGS(rSP)
	lwz	4, SAVE_ARGS+4(rSP)
	lwz	5, SAVE_ARGS+8(rSP)
	LEAVE
	b	earlier_wrapper
