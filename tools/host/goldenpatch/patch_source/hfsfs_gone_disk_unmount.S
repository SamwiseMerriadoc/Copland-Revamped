# hfsfs_gone_disk_unmount (B4 2.10): a volume whose disk has been taken away can still be put away.
#
# File changed:  :System Libraries:HFSFileSystem (PEF, D11E4): VolumeUnmount and HFSWriteBlockSGProc.
# Patched by:    hfsgd_patch() in ../stage4b.c; the words are ask[], leave[] and guard[] in hfsgd_code().
#
# What was wrong: VolumeUnmount flushes first and gives up on the error for ever, so a volume whose disk is gone
# could be put away only while nothing was unwritten.
#
# What this code does (a deviation from D11E4): VolumeUnmount asks the store for its information; the disk server
# answers 0x6CF10002 for a store that is gone, and only then. Such a volume is noted in one of four new data words.
# While it is noted, HFSWriteBlockSGProc returns 0 without writing, so the flushes succeed, the cache empties
# itself by its own code and the volume goes. What was not written is lost with the disk. Every exit of
# VolumeUnmount frees the word.
#
# Where: 47 words appended to the code section (its offset depends on the operations before, so BASE counts from
# the first appended word). Three branches reach them, each replacing one instruction:
#   code+0x0D920  "lwz r4,68(r1)"   -> b ask      (comes back to code+0x0D924)
#   code+0x0DD24  "addi r1,r1,96"   -> b leave    (comes back to code+0x0DD28)
#   code+0x1C48C  "mflr r0"         -> b guard    (comes back to code+0x1C490)
# If hfsfs_busy_unmount_mark (F-54) ran first, the word at code+0x1C48C is already its branch: guard then branches
# on to that routine, and the two words marked "guard_on" become "b <F-54 routine>; nop".
#
# VolumeUnmount's frame: the volume at 68(r1), its store connection at 72(r1).
# Registers: r0, r11, r12 scratch.

	.set	rSP, 1
	.set	rTOC, 2
	.set	VOLUME, 68			# in VolumeUnmount's frame
	.set	CONNECTION, 72
	.set	UNMOUNT_FRAME, 96
	.set	SLOTS, 4

	.set	FRAME, 0x260			# room for the store's information
	.set	INFO, 0x40			# 0x208 bytes
	.set	SAVE_TOC, 20
	.set	tocSlots, 0			# filled in: offset of the four new data words from r2

# ARRAY ask IN hfsgd_code FILE stage4b.c BASE 0x0 CPU ppc
	.text
ask:
	# ask the store whether it is still there
	stwu	rSP, -FRAME(rSP)
	lwz	3, CONNECTION+FRAME(rSP)
	addi	4, rSP, INFO
	.long	0x00000000		# filled in by the patcher: bl BSStoreConnGetInfo (code+0x221E4)
	lwz	rTOC, SAVE_TOC(rSP)
	addis	12, 3, -0x6CF1		# r12 = 2 only for the status 0x6CF10002, "gone"
	cmplwi	12, 2
	bne	ask_out			# the disk is there: nothing changes

	# note the volume in a free data word
	lwz	5, VOLUME+FRAME(rSP)
	addi	11, rTOC, tocSlots	# filled in: r2 offset of the words
	li	0, SLOTS
	mtctr	0
ask_loop:
	lwz	12, 0(11)
	cmpwi	12, 0
	beq	ask_free
	addi	11, 11, 4
	bdnz	ask_loop
	b	ask_out			# no word free: the volume behaves as in D11E4
ask_free:
	stw	5, 0(11)
ask_out:
	addi	rSP, rSP, FRAME
	lwz	4, VOLUME(rSP)		# the replaced instruction
	.long	0x00000000		# filled in by the patcher: b code+0x0D924

# ARRAY leave IN hfsgd_code FILE stage4b.c BASE 0x58 CPU ppc
	.text
leave:
	# forget this volume, whether or not it was noted (r3 holds VolumeUnmount's result and is not touched)
	lwz	4, VOLUME(rSP)
	addi	11, rTOC, tocSlots	# filled in: r2 offset of the words
	li	0, SLOTS
	mtctr	0
leave_loop:
	lwz	12, 0(11)
	cmplw	12, 4
	bne	leave_next
	li	0, 0
	stw	0, 0(11)
leave_next:
	addi	11, 11, 4
	bdnz	leave_loop
	addi	rSP, rSP, UNMOUNT_FRAME	# the replaced instruction
	.long	0x00000000		# filled in by the patcher: b code+0x0DD28

# ARRAY guard IN hfsgd_code FILE stage4b.c BASE 0x8C CPU ppc
	.text
guard:
	# in front of the write routine: r3 = the volume
	addi	11, rTOC, tocSlots	# filled in: r2 offset of the words
	li	12, SLOTS
	mtctr	12
guard_loop:
	lwz	12, 0(11)
	cmplw	12, 3
	beq	guard_gone
	addi	11, 11, 4
	bdnz	guard_loop
guard_on:
	mflr	0			# the replaced instruction (or: filled in with b <F-54 routine>)
	.long	0x00000000		# filled in by the patcher: b code+0x1C490 (or a nop, not reached)
guard_gone:
	li	3, 0			# the disk is gone: report the block as written
	blr
