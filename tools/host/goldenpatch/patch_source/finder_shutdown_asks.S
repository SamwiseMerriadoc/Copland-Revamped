# finder_shutdown_asks (F-58): Shut Down and Restart start a helper program that asks, in place of
# ShutDownApplication.
#
# File changed:  :Mac OS Folder:Finder, appended to the end of its code section (at code+0x184604). The patcher also
#                turns the "bl ShutDownApplication" at code+0x32680 (in Command__12TApplication) into a bl here.
# Built by:      finder_shutdown_code() in ../stage4b.c.
#
# What the code does: it starts "Shut Down Helper" or "Restart Helper" from the "Mac OS Folder" with FindFolder,
# FSMakeFSSpec and LaunchApplication. When that fails it shows the Finder's alert 6900/17 ("The application ...
# can not be opened because an unexpected error occurred") with the helper's name, and the Mac stays on.
#
# Argument: r3 = 0 switch off, 1 restart. r31 = that argument, r30 = the helper's name (a Pascal string behind the
# code, reached from the code's own address).
# Frame (256 bytes): vRefNum 64(r1), dirID 68(r1), FSSpec 72(r1), LaunchParamBlockRec 144..187(r1).

	.set	rSP, 1
	.set	rTOC, 2
	.set	VREF, 64
	.set	DIRID, 68
	.set	SPEC, 72
	.set	PB, 144

	.macro	TOC_BACK
	lwz	rTOC, 20(rSP)
	.endm

# BUILT finder_shutdown IN finder_shutdown_code FILE stage4b.c BASE 0x184604 CPU ppc SHA256 bcc6e41ddee82a7f5353fb815fdcce2acbcbd65f1bd0938d735eabde545222e5
# SYM FindFolder=0x1763F0
# SYM FSMakeFSSpec=0x177548
# SYM LaunchApplication=0x176F48
# SYM DisplayAlert=0xA71D4
	.text
start:
	mflr	0
	stw	0, 8(rSP)
	stw	31, -4(rSP)
	stw	30, -8(rSP)
	stwu	rSP, -256(rSP)
	mr	31, 3
	# position independent: r30 = the address of "here"
	bl	here
here:	mflr	30
	cmpwi	31, 0
	beq	switch_off
	addi	30, 30, name_restart - here
	b	have_name
switch_off:
	addi	30, 30, name_shutdown - here
have_name:
	# FindFolder(kOnSystemDisk, 'macs', false, &vRefNum, &dirID)
	li	3, -32768
	lis	4, 0x6D61
	ori	4, 4, 0x6373
	li	5, 0
	addi	6, rSP, VREF
	addi	7, rSP, DIRID
	bl	FindFolder
	TOC_BACK
	extsh.	3, 3
	bne	failed
	# FSMakeFSSpec(vRefNum, dirID, name, &spec)
	lha	3, VREF(rSP)
	lwz	4, DIRID(rSP)
	mr	5, 30
	addi	6, rSP, SPEC
	bl	FSMakeFSSpec
	TOC_BACK
	extsh.	3, 3
	bne	failed
	# clear the parameter block, then: 'LC', extended length 32, flags continue | noFileFlags | dontSwitch,
	# and the spec
	li	0, 0
	.set	k, PB
	.rept	11
	stw	0, k(rSP)
	.set	k, k + 4
	.endr
	li	0, 0x4C43
	sth	0, PB+6(rSP)
	li	0, 32
	stw	0, PB+8(rSP)
	li	0, 0x4A00
	sth	0, PB+14(rSP)
	addi	0, rSP, SPEC
	stw	0, PB+16(rSP)
	addi	3, rSP, PB
	bl	LaunchApplication
	TOC_BACK
	extsh.	3, 3
	beq	done
failed:
	# DisplayAlert(6900, 17, name, 0, 0, 0, 0)
	li	3, 6900
	li	4, 17
	mr	5, 30
	li	6, 0
	li	7, 0
	li	8, 0
	li	9, 0
	bl	DisplayAlert
	nop
done:
	addi	rSP, rSP, 256
	lwz	31, -4(rSP)
	lwz	30, -8(rSP)
	lwz	0, 8(rSP)
	mtlr	0
	blr
# the two names, Pascal strings in 20 and 16 bytes
name_shutdown:
	.byte	16
	.ascii	"Shut Down Helper"
	.byte	0, 0, 0
name_restart:
	.byte	14
	.ascii	"Restart Helper"
	.byte	0
