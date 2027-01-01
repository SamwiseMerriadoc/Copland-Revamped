# finder_recent_items: the Finder tells the "AppleMenuOptions" library what was opened, so that the Apple menu can
# list recent programs and documents, and reads the Apple menu's folder again when it has changed.
#
# File changed:  :Mac OS Folder:Finder (PEF, D11E4), after finder_apple_menu_folder_alias_submenu.
# Patched by:    finder_recent_fork() in ../stage4b.c; built by finder_recent_glue() (three calls: AMONote, AMOTidy,
#                AMOSubmenusOn) and finder_recent_caves(). DEVIATION from D11E4.
#
# The three calls are imported weakly: without the library the Finder behaves as before. Every call is followed by
# the TOC reload from 20(r1); only volatile registers are used.
#
# Where: appended to the code section. BASE 0x200000 (glue) and 0x200084 (pieces) and the TOC displacement 0x1000
# are example values. Sites, each replaced by a branch to its piece:
#   0x29CC4  "lwz r3,-29232(r2)"  TAppl::HandleCommand, after LaunchApplication
#   0x299F0  "b code+0x29FF8"     the same function, when the program was running and got the event
#   0x14BA78 "lwz r0,136(r1)"     TsmAppl::LaunchNoDocuments
#   0x14BD0C "lwz r0,248(r1)"     TsmAppl::LaunchWithDocuments
#   0x14AF1C "bl AddAppleMenuItems"  TAppleMenu::MenuPreflightProc
#   0x14ACC0 "beq .+0x58"         TAppleMenu::AddAppleMenuItems, a folder item

	.set	rSP, 1
	.set	rTOC, 2
	.set	importSlot, 0x1000		# example: the import's word, relative to r2

	# call an import through its transition vector; if the weak import is unresolved, return \without
	.macro	GLUE without
	addis	12, rTOC, 0
	lwz	12, importSlot(12)
	stw	rTOC, 20(rSP)
	cmplwi	12, 0
	bne	.+12
	li	3, \without
	blr
	lwz	0, 0(12)
	lwz	rTOC, 4(12)
	mtctr	0
	bctr
	.endm

# SYM AMONote=0x200000
# SYM AMOTidy=0x20002C
# SYM AMOSubmenusOn=0x200058
# SYM HandleCommand_next=0x29CC8
# SYM running_next=0x29FF8
# SYM LaunchNoDocuments_next=0x14BA7C
# SYM LaunchWithDocuments_next=0x14BD10
# SYM LastModified=0x14C1A0
# SYM CountItems=0x14BFEC
# SYM operator_new=0x1528C
# SYM TsmFolder_ctor=0x14BD5C
# SYM BuildFolder=0x14BEBC
# SYM TsmFolder_dtor=0x14BE24
# SYM AddAppleMenuItems=0x14AAA4
# SYM Preflight_next=0x14AF20
# SYM not_submenu=0x14AD18
# SYM submenu=0x14ACC4
# BUILT glue IN finder_recent_glue FILE stage4b.c BASE 0x200000 CPU ppc SHA256 3a7378e8a735ae4a41e571f4beb1c052df16b474a01230f81714a4757052119e
	.text
AMONote_glue:
	GLUE	0
AMOTidy_glue:
	GLUE	0
AMOSubmenusOn_glue:
	GLUE	1			# without the library folder aliases keep their submenus


# BUILT pieces IN finder_recent_caves FILE stage4b.c BASE 0x200084 CPU ppc SHA256 a91040cdf7038ca49423d29d026d8022fa503c1c4130c50b73e9af63edb6c463
	.text
launched:				# r23 = LaunchApplication's result
	extsh.	0, 23
	bne	launched_done		# launch failed
	addi	3, rSP, 1140		# the program's FSSpec
	addi	4, rSP, 1920		# the list of documents
	bl	AMONote
	lwz	rTOC, 20(rSP)
launched_done:
	lwz	3, -29232(rTOC)		# the replaced instruction
	b	HandleCommand_next

sent_to_running:
	li	3, 0			# no program to note
	addi	4, rSP, 1920
	bl	AMONote
	lwz	rTOC, 20(rSP)
	b	running_next		# the replaced branch

apple_menu_program:
	extsh.	0, 3
	bne	no_documents_done
	addi	3, 30, 8		# the program
	li	4, 0
	bl	AMONote
	lwz	rTOC, 20(rSP)
	li	3, 0			# the function returns LaunchApplication's noErr
no_documents_done:
	lwz	0, 136(rSP)		# the replaced instruction
	b	LaunchNoDocuments_next

apple_menu_documents:
	extsh.	0, 3
	bne	documents_done
	addi	3, 31, 8
	addi	4, rSP, 200		# the list (the launch turns the Apple event into other parameters)
	bl	AMONote
	lwz	rTOC, 20(rSP)
	li	3, 0
documents_done:
	lwz	0, 248(rSP)		# the replaced instruction
	b	LaunchWithDocuments_next

# MenuPreflightProc: tidy, then read the menu's folder again if its date or item count changed. D11E4 read it only
# when the Finder started. r31: where the TAppleMenu is; its TsmFolder is at +20, kept at 60(r1), the new one at
# 64(r1). TsmFolder: +8 item count, +16 volume, +20 directory, +24 modification date.
preflight:
	bl	AMOTidy
	lwz	rTOC, 20(rSP)
	lwz	3, 0(31)
	lwz	3, 20(3)
	stw	3, 60(rSP)
	cmplwi	3, 0
	beq	draw
	bl	LastModified
	lwz	4, 60(rSP)
	lwz	0, 24(4)
	cmpw	3, 0
	bne	read_again
	mr	3, 4
	bl	CountItems
	lwz	4, 60(rSP)
	lwz	0, 8(4)
	cmpw	3, 0
	beq	draw			# unchanged
read_again:				# as D11E4's MenuSelectionChangedProc does it
	li	3, 32
	bl	operator_new
	cmplwi	3, 0
	beq	draw
	stw	3, 64(rSP)
	lwz	5, 60(rSP)
	li	4, 0
	lwz	6, 20(5)		# directory
	lha	5, 16(5)		# volume
	bl	TsmFolder_ctor
	lwz	3, 64(rSP)
	bl	BuildFolder
	lwz	3, 0(31)
	lwz	4, 64(rSP)
	stw	4, 20(3)		# the menu gets the new folder
	lwz	3, 60(rSP)
	li	4, 1
	bl	TsmFolder_dtor		# and the old one is disposed of
draw:
	lwz	3, 0(31)
	bl	AddAppleMenuItems	# the replaced call
	b	Preflight_next

folder_item:				# cr0 from the test "is a folder"
	bne	.+8
	b	not_submenu		# the replaced branch's taken case
	bl	AMOSubmenusOn
	lwz	rTOC, 20(rSP)
	cmpwi	3, 0
	bne	.+8
	b	not_submenu
	b	submenu
