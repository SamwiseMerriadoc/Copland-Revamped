# resources_renamed_lookup (F-68): a resource given a new ID is found, and saved, under it.
#
# File changed:  :System Libraries:Resources (PEF, D11E4), after resources_map_changed.
# Patched by:    rn_patch() in ../stage4b.c; the code is built word by word in rn_stubs().
#
# What was wrong: RsrcDir_SetInfo writes a new ID over the old one in the directory entry; the container learns it
# only at UpdateResFile. Every lookup until then, and the update itself, asked the container for the new ID: the
# rename was never saved, data written after it was lost, and a RemoveResource after it removed nothing.
#
# What this code does: the entry grows from 36 to 44 bytes: +36 the ID the container has, +38 a flag (not 0: they
# differ), +40 the ID the container had when this update began. SetInfo remembers the first; renaming back clears
# the flag; lookups use +36 while the flag is set. RsrcDir_Update, before it adds or writes anything, gives all
# renamed resources their new IDs. The container silently does not insert a second record of one key, so:
#   1. each renamed record goes to a free ID from 16384 up (two can then swap IDs);
#   2. a new ID that stays taken is refused (it belongs to a resource not renamed away, to one being added, or to
#      an earlier renamed one wanting the same ID); a refused one goes back, which can refuse another in turn. If
#      its old ID was meanwhile given to an added resource, it keeps the free ID in the file;
#   3. the others get their new IDs.
# A refused resource keeps the program's ID in memory and its flag. A failing step puts every ID back and
# RsrcFile_Update answers the error.
#
# Where: appended to the code section; BASE 0x20000 is an example. Sites:
#   0x7858, 0x7A80  "li r6,36"  -> li r6,44 (entry allocated and disposed)
#   0x78DC  "stw r6,12(r11)"    -> bl init_entry       (NewResourceEntry)
#   0x4FBC  "sth r5,4(r6)"      -> bl set_info         (RsrcDir_SetInfo)
#   0x4CE0  bl AddMarkedResourcesToContainer -> bl move_ids   (RsrcDir_Update)
#   0xA3FC  "nop"               -> bl move_error       (RsrcFile_Update)
#   "lha r5,4(rX)", eleven places (ten container lookups and the information pass) -> bl lookup_rX
#     r6: 0x5F14, 0x886C, 0x8FC0, 0x9020   r7: 0x5334, 0x57FC   r8: 0x50EC, 0x56C8, 0x5934
#     r9: 0x5BD8, 0x8CB4
# Directory: +0 the container, +4 first type. Type node: +0 the type, +4 first entry, +12 next type.
# Entry: +4 ID, +29 removed, +30 being added, +32 next entry.
# In the move: r31 directory, r30 entry, r29 type node, r28 next free ID to try, r27 a second entry, r26 "one was
# refused" or the error. The flag at +38 while here: 1 untouched, 2 at a free ID and undecided, 3 refused, 4 at
# its new ID.

	.set	rSP, 1
	.set	rTOC, 2
	.set	ENT_ID, 4
	.set	ENT_REMOVED, 29
	.set	ENT_ADDED, 30
	.set	ENT_NEXT, 32
	.set	ENT_CONT_ID, 36
	.set	ENT_MOVED, 38
	.set	ENT_ID_BEFORE, 40
	.set	NOT_FOUND, -192		# resNotFound
	.set	NO_FREE_ID, -194
	.set	FIRST_TEMP_ID, 0x4000

# SYM RMCFindResourceByID=0x112E0
# SYM RMCSetResourceInfo=0x11748
# SYM AddMarkedResources=0x8DA0
# SYM UpdateExit=0x4D04

	# a frame that keeps r2 at 20(r1) for the glue
	.macro	ENTER size
	mflr	0
	stw	0, 8(rSP)
	stwu	rSP, -\size(rSP)
	stw	rTOC, 20(rSP)
	.endm

	.macro	LEAVE size
	addi	rSP, rSP, \size
	lwz	0, 8(rSP)
	mtlr	0
	.endm

	# RMCFindResourceByID(container, type, id in r5, &56(r1)); r3 = its result
	.macro	FIND
	lwz	3, 0(31)
	lwz	4, 0(30)
	addi	6, rSP, 56
	bl	RMCFindResourceByID
	lwz	rTOC, 20(rSP)
	extsh	3, 3
	.endm

	# loop over every renamed entry that is not removed (closed by EACH_END with the same number)
	.macro	EACH n
	lwz	29, 4(31)
type_loop\n:
	cmplwi	29, 0
	beq	each_done\n
	lwz	30, 4(29)
entry_loop\n:
	cmplwi	30, 0
	beq	next_type\n
	lbz	0, ENT_MOVED(30)
	cmpwi	0, 0
	beq	next_entry\n
	lbz	0, ENT_REMOVED(30)
	cmpwi	0, 0
	bne	next_entry\n
	.endm

	.macro	EACH_END n
next_entry\n:
	lwz	30, ENT_NEXT(30)
	b	entry_loop\n
next_type\n:
	lwz	29, 12(29)
	b	type_loop\n
each_done\n:
	.endm

	.macro	SAVE_REGS
	stw	25, 64(rSP)
	stw	26, 68(rSP)
	stw	27, 72(rSP)
	stw	28, 76(rSP)
	stw	29, 80(rSP)
	stw	30, 84(rSP)
	stw	31, 88(rSP)
	.endm

	.macro	RESTORE_REGS
	lwz	25, 64(rSP)
	lwz	26, 68(rSP)
	lwz	27, 72(rSP)
	lwz	28, 76(rSP)
	lwz	29, 80(rSP)
	lwz	30, 84(rSP)
	lwz	31, 88(rSP)
	.endm

	# a lookup: r5 = the ID the container has for the entry in \reg
	.macro	LOOKUP reg
	lbz	0, ENT_MOVED(\reg)
	cmpwi	0, 0
	lha	5, ENT_ID(\reg)		# the replaced instruction
	beqlr
	lha	5, ENT_CONT_ID(\reg)
	blr
	.endm

# BUILT stubs IN rn_stubs FILE stage4b.c BASE 0x20000 CPU ppc SHA256 86a2c4e24c5d9fd7b0f9af86da2804dedda93ae07788637d537a30a99c54247b
	.text
init_entry:				# r6 = 0
	stw	6, 12(11)		# the replaced instruction
	stw	6, ENT_CONT_ID(11)	# the new fields too
	stw	6, ENT_ID_BEFORE(11)
	blr

set_info:				# r6 = entry, r5 = new ID
	lbz	0, ENT_ADDED(6)
	cmpwi	0, 0
	bne	store_id		# not in the container yet: nothing to remember
	lbz	0, ENT_MOVED(6)
	cmpwi	0, 0
	bne	renamed_again
	lha	0, ENT_ID(6)
	cmpw	0, 5
	beq	store_id		# same ID
	sth	0, ENT_CONT_ID(6)	# first rename: remember the container's ID
	li	0, 1
	stb	0, ENT_MOVED(6)
	b	store_id
renamed_again:
	lha	0, ENT_CONT_ID(6)
	cmpw	0, 5
	bne	store_id
	li	0, 0
	stb	0, ENT_MOVED(6)		# back to the container's ID
store_id:
	sth	5, ENT_ID(6)		# the replaced instruction
	blr

move_error:				# an error of the move is the update's result
	cmpwi	3, 0
	beqlr
	sth	3, 56(rSP)
	blr

# ---- in place of RsrcDir_Update's call of AddMarkedResourcesToContainer, r3 = directory
move_ids:
	ENTER	112
	SAVE_REGS
	mr	31, 3
	li	28, FIRST_TEMP_ID
	# remember where each renamed record is now
	EACH	0
	lha	0, ENT_CONT_ID(30)
	sth	0, ENT_ID_BEFORE(30)
	li	0, 1
	stb	0, ENT_MOVED(30)
	EACH_END 0
	# step 1: each to a free ID
	EACH	1
	bl	to_free_id
	cmpwi	3, 0
	bne	move_failed
	li	0, 2
	stb	0, ENT_MOVED(30)
	EACH_END 1
	# step 2: refuse what cannot have its new ID, until nothing changes
decide_again:
	li	26, 0
	EACH	2
	lbz	0, ENT_MOVED(30)
	cmpwi	0, 2
	bne	next_entry2
	lha	5, ENT_ID(30)
	bl	id_taken
	cmpwi	3, 0
	blt	move_failed
	bgt	refused
	lwz	27, 4(29)		# an earlier undecided one wants the same ID?
earlier_loop:
	cmplw	27, 30
	beq	next_entry2
	lbz	0, ENT_MOVED(27)
	cmpwi	0, 2
	bne	earlier_next
	lbz	0, ENT_REMOVED(27)
	cmpwi	0, 0
	bne	earlier_next
	lha	0, ENT_ID(27)
	lha	5, ENT_ID(30)
	cmpw	0, 5
	beq	refused
earlier_next:
	lwz	27, ENT_NEXT(27)
	b	earlier_loop
refused:				# back to the old ID if that is still free
	li	0, 3
	stb	0, ENT_MOVED(30)
	li	26, 1
	lha	5, ENT_ID_BEFORE(30)
	bl	id_taken
	cmpwi	3, 0
	blt	move_failed
	bne	next_entry2
	lha	5, ENT_ID_BEFORE(30)
	bl	retype
	cmpwi	3, 0
	bne	move_failed
	EACH_END 2
	cmpwi	26, 0
	bne	decide_again
	# step 3: the undecided ones get their new IDs
	EACH	3
	lbz	0, ENT_MOVED(30)
	cmpwi	0, 2
	bne	next_entry3
	lha	5, ENT_ID(30)
	bl	retype
	cmpwi	3, 0
	bne	move_failed
	li	0, 4
	stb	0, ENT_MOVED(30)
	EACH_END 3
	# at its new ID: the flag goes; refused: it stays
	EACH	4
	lbz	0, ENT_MOVED(30)
	cmpwi	0, 4
	li	0, 0
	beq	store_flag
	li	0, 1
store_flag:
	stb	0, ENT_MOVED(30)
	EACH_END 4
	mr	3, 31
	RESTORE_REGS
	LEAVE	112
	b	AddMarkedResources	# the replaced call

move_failed:				# every ID back where it was; RsrcDir_Update ends with the error
	mr	26, 3
	EACH	5
	lha	0, ENT_CONT_ID(30)
	lha	5, ENT_ID_BEFORE(30)
	cmpw	0, 5
	beq	next_entry5
	bl	to_free_id		# out of the way first
	EACH_END 5
	EACH	6
	lha	0, ENT_CONT_ID(30)
	lha	5, ENT_ID_BEFORE(30)
	cmpw	0, 5
	beq	keep_flag
	bl	retype			# then back
keep_flag:
	li	0, 1
	stb	0, ENT_MOVED(30)
	EACH_END 6
	mr	3, 26
	RESTORE_REGS
	LEAVE	112
	b	UpdateExit

# ---- give r30's record the ID r5; r3 = 0 or the error
retype:
	ENTER	64
	stw	5, 60(rSP)
	lha	5, ENT_CONT_ID(30)
	FIND
	cmpwi	3, 0
	bne	retype_out
	lwz	3, 0(31)
	lwz	4, 56(rSP)		# the record found
	lwz	5, 60(rSP)
	li	6, 0			# no name: keeps the name
	bl	RMCSetResourceInfo
	lwz	rTOC, 20(rSP)
	cmpwi	3, 0
	bne	retype_out
	lwz	0, 60(rSP)
	sth	0, ENT_CONT_ID(30)
retype_out:
	LEAVE	64
	blr

# ---- is the ID r5 taken? r3 = 0 no, 1 yes, negative an error
id_taken:
	ENTER	64
	stw	5, 60(rSP)
	lwz	27, 4(29)		# an entry being added will take its ID
added_loop:
	cmplwi	27, 0
	beq	ask_container
	lbz	0, ENT_ADDED(27)
	cmpwi	0, 0
	beq	added_next
	lha	0, ENT_ID(27)
	cmpw	0, 5
	beq	taken
added_next:
	lwz	27, ENT_NEXT(27)
	b	added_loop
ask_container:
	FIND
	cmpwi	3, 0
	beq	taken
	cmpwi	3, NOT_FOUND
	bne	taken_out		# another status: that error
	li	3, 0
	b	taken_out
taken:
	li	3, 1
taken_out:
	LEAVE	64
	blr

# ---- give r30's record a free ID; r3 = 0 or the error
to_free_id:
	ENTER	64
candidate:
	lwz	27, 4(29)		# no directory entry may have it ...
scan_loop:
	cmplwi	27, 0
	beq	ask_free
	lha	0, ENT_ID(27)
	cmpw	0, 28
	beq	id_used
	lwz	27, ENT_NEXT(27)
	b	scan_loop
ask_free:				# ... nor the container
	mr	5, 28
	FIND
	cmpwi	3, 0
	beq	id_used
	cmpwi	3, NOT_FOUND
	bne	free_out
	mr	5, 28
	addi	28, 28, 1
	bl	retype
	b	free_out
id_used:
	li	3, NO_FREE_ID		# the answer if no ID is left
	addi	28, 28, 1
	cmpwi	28, 0x7FFF
	bne	candidate
free_out:
	LEAVE	64
	blr

lookup_r6:
	LOOKUP	6
lookup_r7:
	LOOKUP	7
lookup_r8:
	LOOKUP	8
lookup_r9:
	LOOKUP	9
