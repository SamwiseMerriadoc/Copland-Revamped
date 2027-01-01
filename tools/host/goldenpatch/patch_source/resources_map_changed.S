# resources_map_changed (F-66): a change the program has withdrawn is not written; mapChanged is set as on 7.5.5.
#
# File changed:  :System Libraries:Resources (PEF, D11E4).
# Patched by:    rmc_patch() in ../stage4b.c; the code is built word by word in rmc_stubs().
#
# What was wrong: D11E4 never set mapChanged (0x20) in the file record's attributes (+24), so CloseResFile and the
# end of a program wrote every change, also one withdrawn by clearing the bit, and GetResFileAttrs never showed it.
#
# What this code does: ChangedResource, SetResAttrs and SetResInfo set 0x20; AddResource and RemoveResource set
# 0x60. The update keeps 0x60 out of the container's attributes and clears it after a good RMCUpdateResFile; NewFile
# masks it on load. CloseResFile and RsrcFile_TermNormal call the update only while 0x20 is set; otherwise only the
# data WriteResource has already taken (the entry's committed data) is written and the container is flushed. A
# read-only file is left alone. An explicit UpdateResFile is not gated.
#
# Where: appended to the code section; BASE 0x20000 is an example. Each site becomes a "bl" to its piece:
#   0x1E30 ChangedResource    0x1490 SetResAttributes  0x1F08 SetResInfo          0x1D64 AddResource
#   0x1FF0 RemoveResource     0xA410, 0xA434 RsrcFile_Update   0xA78C NewFile
#   0x292C CloseResFile       0x99B8 RsrcFile_TermNormal
# Records: +4 the container, +20 the directory, +24 attributes. Directory: +4 first type. Type: +4 first entry,
# +12 next type. Entry: +6 attributes, +20 committed data, +29 removed, +30 added, +32 next entry.

	.set	rSP, 1
	.set	rTOC, 2
	.set	REC_ATTRS, 24
	.set	MAP_CHANGED, 0x20
	.set	MAP_CHANGED_ADD, 0x60

# SYM SetFileAttributes=0x11478
# SYM UpdateResFile=0x11460
# SYM FileUpdate=0xA394
# SYM IsReadOnly=0xA610
# SYM WriteResourceToContain=0x8834
# SYM RMCUpdateResFile=0x11310

	# set \bits in the attributes of the file record in r4, and return
	.macro	MARK bits
	lbz	0, REC_ATTRS(4)
	ori	0, 0, \bits
	stb	0, REC_ATTRS(4)
	blr
	.endm

# BUILT stubs IN rmc_stubs FILE stage4b.c BASE 0x20000 CPU ppc SHA256 b519a488ea9178c509ed995a1b3455410a8a45c6232e63ef3037ac8adb0fba2f
	.text
changed_resource:			# after all paths: mark if the call succeeded
	lwz	3, 64(rSP)		# the replaced instruction
	cmpwi	3, 0
	bnelr
	lwz	4, 56(rSP)
	MARK	MAP_CHANGED

set_attributes:
	lwz	3, 56(rSP)		# the replaced instruction
	cmpwi	3, 0
	bnelr
	lwz	4, 60(rSP)
	MARK	MAP_CHANGED

set_info:				# r3 = RsrcDir_SetInfo's result
	sth	3, 64(rSP)		# the replaced instruction
	extsh.	0, 3
	bnelr
	lwz	4, 56(rSP)
	MARK	MAP_CHANGED

add_resource:				# success path only
	lwz	4, 60(rSP)
	lwz	3, 104(rSP)		# the replaced instruction
	MARK	MAP_CHANGED_ADD

remove_resource:			# r3 = RsrcDir_RemoveEntry's result
	stw	3, 56(rSP)		# the replaced instruction
	cmpwi	3, 0
	bnelr
	lwz	4, 60(rSP)
	MARK	MAP_CHANGED_ADD

update_set_attributes:			# the container does not get 0x60
	rlwinm	4, 4, 0, 27, 24
	b	SetFileAttributes	# the replaced call

update_written:				# written, so no longer changed
	sth	3, 56(rSP)		# the replaced instruction
	extsh.	0, 3
	bnelr
	lwz	4, 88(rSP)
	lbz	0, REC_ATTRS(4)
	rlwinm	0, 0, 0, 27, 24
	stb	0, REC_ATTRS(4)
	blr

new_file:				# drop 0x60 loaded from the file
	lwz	4, 56(rSP)
	lbz	0, REC_ATTRS(4)
	rlwinm	0, 0, 0, 27, 24
	stb	0, REC_ATTRS(4)
	lwz	3, 88(rSP)		# the replaced instruction
	blr

close_file:				# r3 = refNum, the file record is at 56(r1)
	lwz	11, 56(rSP)
	lbz	12, REC_ATTRS(11)
	andi.	0, 12, MAP_CHANGED
	beq	close_unchanged
	b	UpdateResFile		# the replaced call
close_unchanged:
	stw	rTOC, 20(rSP)		# the caller reloads r2 from here
	mr	3, 11
	b	flush

term_normal:				# r3 = the file record
	lbz	12, REC_ATTRS(3)
	andi.	0, 12, MAP_CHANGED
	beq	flush
	b	FileUpdate		# the replaced call

# flush(record): committed data only, then the container. r31 record, r30 directory, r29 type, r28 entry;
# 56(r1) keeps an entry's attributes.
flush:
	mflr	0
	stw	0, 8(rSP)
	stwu	rSP, -80(rSP)
	stw	rTOC, 20(rSP)
	stw	28, 64(rSP)
	stw	29, 68(rSP)
	stw	30, 72(rSP)
	stw	31, 76(rSP)
	mr	31, 3
	bl	IsReadOnly
	cmpwi	3, 0
	bne	flush_out
	lwz	30, 20(31)		# directory
	lwz	29, 4(30)		# first type
next_type_check:
	cmplwi	29, 0
	beq	update_container
	lwz	28, 4(29)
next_entry_check:
	cmplwi	28, 0
	beq	type_done
	lwz	0, 20(28)
	cmpwi	0, 0
	beq	entry_done		# nothing committed
	lbz	0, 29(28)
	cmpwi	0, 0
	bne	entry_done		# removed
	lbz	0, 30(28)
	cmpwi	0, 0
	bne	entry_done		# added
	lha	0, 6(28)
	stw	0, 56(rSP)
	rlwinm	0, 0, 0, 31, 29		# clear resChanged, so that the committed bytes are written
	sth	0, 6(28)
	mr	3, 30
	mr	4, 28
	bl	WriteResourceToContain
	lha	0, 6(28)
	lwz	4, 56(rSP)
	rlwimi	0, 4, 0, 30, 30		# and give the flag back
	sth	0, 6(28)
entry_done:
	lwz	28, 32(28)
	b	next_entry_check
type_done:
	lwz	29, 12(29)
	b	next_type_check
update_container:
	lwz	3, 4(31)
	bl	RMCUpdateResFile
	lwz	rTOC, 20(rSP)
flush_out:
	lwz	28, 64(rSP)
	lwz	29, 68(rSP)
	lwz	30, 72(rSP)
	lwz	31, 76(rSP)
	addi	rSP, rSP, 80
	lwz	0, 8(rSP)
	mtlr	0
	blr
