# hfsfs_busy_unmount_mark (F-54): the start-up disk gets its "unmounted cleanly" mark at Shut Down.
#
# File changed:  :System Libraries:HFSFileSystem (PEF, D11E4): VolumeUnmount and the two write procedures.
# Patched by:    hfsum_patch() in ../stage4b.c; the code is built word by word in hfsum_stubs().
#
# What was wrong: at Shut Down open files keep VolumeUnmount from closing the start-up disk, so HFS never set
# drAtrb's "unmounted cleanly" bit, although it had just flushed the disk.
#
# What this code does (a deviation from D11E4): VolumeUnmount's "busy" exit writes the bit to the MDB on the disk
# (the VCB stays without it), and the next block written to that volume first takes it off again, because catalog
# and bitmap reach the disk without an MDB merge. No mark: a locked or read-only volume, a volume with a "No
# Copland Mount" marker, any error on the way. Marked volumes are kept in 8 new data words; with all in use a
# further volume gets no mark.
#
# Where: appended to the code section; BASE 0x30000 and the data offset 0x1000 are example values. Sites:
#   code+0x0DAB8  "b code+0xDCD0" (busy exit)   -> b busy_exit
#   code+0x1C48C  "mflr r0" (HFSWriteBlockSGProc)  -> b guard_sg
#   code+0x1C5A0  "mflr r0" (asynchronous write)   -> b guard_async
# VolumeUnmount's frame: 56(r1) flags, 68(r1) the volume, 76(r1) the VCB.
# Our frames: 0x40 the MDB (512 bytes), 0x240.. saved values.

	.set	rSP, 1
	.set	rTOC, 2
	.set	tocSlots, 0x1000		# example: the 8 data words, relative to r2
	.set	SLOTS, 8

	.set	UM_FLAGS, 56
	.set	UM_VOLUME, 68
	.set	UM_VCB, 76
	.set	VCB_ATTRIBUTES, 142
	.set	VOL_ATTRIBUTES, 44
	.set	VOL_BLOCK_SIZE, 104
	.set	VOL_CONNECTION, 116

	.set	MDB, 0x40
	.set	MDB_SIGNATURE, MDB
	.set	MDB_ATTRIBUTES, MDB + 0x0A	# drAtrb
	.set	CLEAN, 0x0100
	.set	SAVE_VOLUME, 0x240
	.set	SAVE_SLOT, 0x244

# SYM HFSUM_BUSY_EXIT=0xDCD0
# SYM VolumeFlush_CBFields=0x1E448
# SYM VolumeFlush_Cache=0x1E79C
# SYM ReadMDBRaw=0xD4A4
# SYM BSStoreConnWrite=0x21BFC
# SYM BSStoreConnFlush=0x220AC
# SYM WriteBlockSGProc_next=0x1C490
# SYM WriteBlockAsync_next=0x1C5A4

	# write the MDB buffer over the primary MDB of the volume at \volume(r1) (block 2, past the cache), then flush
	.macro	WRITE_MDB volume, fail
	lwz	5, \volume(rSP)
	lwz	3, VOL_CONNECTION(5)
	li	4, 0
	lwz	5, VOL_BLOCK_SIZE(5)
	slwi	5, 5, 1
	li	6, 512
	addi	7, rSP, MDB
	bl	BSStoreConnWrite
	lwz	rTOC, 20(rSP)
	cmpwi	3, 0
	bne	\fail
	lwz	5, \volume(rSP)
	lwz	3, VOL_CONNECTION(5)
	bl	BSStoreConnFlush
	lwz	rTOC, 20(rSP)
	cmpwi	3, 0
	bne	\fail
	.endm

	# read the MDB of the volume r3 from the disk; go to \fail on an error or if it is not an HFS MDB
	.macro	READ_MDB fail
	addi	4, rSP, MDB
	bl	ReadMDBRaw
	cmpwi	3, 0
	bne	\fail
	lhz	0, MDB_SIGNATURE(rSP)
	cmpwi	0, 0x4244		# 'BD'
	bne	\fail
	.endm

	# in front of a write procedure: r3 = the volume; r3..r6 are its arguments
	.macro	GUARD next
	addi	11, rTOC, tocSlots
	li	0, SLOTS
	mtctr	0
1:	lwz	12, 0(11)
	cmplw	12, 3
	beq	2f
	addi	11, 11, 4
	bdnz	1b
	mflr	0			# the replaced instruction
	b	\next			# not marked
2:	mflr	0			# marked: take the mark off the disk before the block is written
	stw	0, 8(rSP)
	stwu	rSP, -0x280(rSP)
	stw	3, 0x240(rSP)
	stw	4, 0x244(rSP)
	stw	5, 0x248(rSP)
	stw	6, 0x24C(rSP)
	stw	11, 0x260(rSP)		# the volume's data word
	bl	remove_mark
	lwz	3, 0x240(rSP)
	lwz	4, 0x244(rSP)
	lwz	5, 0x248(rSP)
	lwz	6, 0x24C(rSP)
	addi	rSP, rSP, 0x280
	lwz	0, 8(rSP)
	mtlr	0			# r0 stays the return address, as after the replaced mflr
	b	\next
	.endm

# BUILT stubs IN hfsum_stubs FILE stage4b.c BASE 0x30000 CPU ppc SHA256 7e94133f06388eaf65965619f5a83a7dda593acd35294f1a59d08ef75e1f6dce
	.text
busy_exit:
	# only a Maxwell volume that is neither locked nor read-only gets the mark
	lwz	3, UM_FLAGS(rSP)
	andis.	0, 3, 0x1000		# IsMaxwellVolume
	beq	busy_out
	lwz	4, UM_VCB(rSP)
	lhz	0, VCB_ATTRIBUTES(4)
	andi.	0, 0, 0x8080		# locked
	bne	busy_out
	lwz	5, UM_VOLUME(rSP)
	lwz	0, VOL_ATTRIBUTES(5)
	andis.	0, 0, 0x2000		# read-only
	bne	busy_out
	stwu	rSP, -0x260(rSP)
	stw	5, SAVE_VOLUME(rSP)

	# a data word for the volume: its own, else a free one
	addi	7, rTOC, tocSlots
	li	0, SLOTS
	mtctr	0
find_own:
	lwz	8, 0(7)
	cmplw	8, 5
	beq	have_slot
	addi	7, 7, 4
	bdnz	find_own
	addi	7, rTOC, tocSlots
	mtctr	0
find_free:
	lwz	8, 0(7)
	cmpwi	8, 0
	beq	have_slot
	addi	7, 7, 4
	bdnz	find_free
	b	busy_pop		# all in use
have_slot:
	stw	7, SAVE_SLOT(rSP)
	mr	3, 5
	bl	VolumeFlush_CBFields	# merge the MDB into the cache
	cmpwi	3, 0
	bne	busy_pop
	lwz	3, SAVE_VOLUME(rSP)
	bl	VolumeFlush_Cache
	cmpwi	3, 0
	bne	busy_pop
	lwz	3, SAVE_VOLUME(rSP)
	READ_MDB busy_pop
	lhz	0, MDB_ATTRIBUTES(rSP)
	ori	0, 0, CLEAN
	sth	0, MDB_ATTRIBUTES(rSP)
	lwz	7, SAVE_SLOT(rSP)	# remember the volume BEFORE the write
	lwz	5, SAVE_VOLUME(rSP)
	stw	5, 0(7)
	WRITE_MDB SAVE_VOLUME, busy_pop
busy_pop:
	addi	rSP, rSP, 0x260
busy_out:
	b	HFSUM_BUSY_EXIT

guard_sg:
	GUARD	WriteBlockSGProc_next
guard_async:
	GUARD	WriteBlockAsync_next

	# called by both guards, on their frame: take the mark off the disk, then forget the volume
remove_mark:
	mflr	0
	stw	0, 0x264(rSP)
	READ_MDB remove_done
	lhz	0, MDB_ATTRIBUTES(rSP)
	andi.	12, 0, CLEAN
	beq	forget
	rlwinm	0, 0, 0, 24, 22		# clear the bit
	sth	0, MDB_ATTRIBUTES(rSP)
	WRITE_MDB 0x240, remove_done
forget:
	lwz	11, 0x260(rSP)
	li	0, 0
	stw	0, 0(11)
remove_done:
	lwz	0, 0x264(rSP)
	mtlr	0
	blr
