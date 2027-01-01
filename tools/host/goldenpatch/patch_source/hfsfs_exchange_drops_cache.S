# hfsfs_exchange_drops_cache (F-76): after ObjectExchange the disk cache holds no block of the old contents.
#
# File changed:  :System Libraries:HFSFileSystem (PEF, D11E4): ObjectExchange and SwapForkControlBlockLists.
# Patched by:    hfsxd_patch() in ../stage4b.c; the words are code[] in hfsxd_code().
#
# What was wrong: ObjectExchange swaps the contents of two files in their catalog records and keeps their file
# numbers. The disk cache keys a block by file number and keeps the blocks of a closed fork, so readers got the
# other content's old blocks, and a write into one of them put old bytes on the disk.
#
# What this code does (a deviation from D11E4): before the catalog records are read, for both files and both forks:
# take the fork's control block (the open one, or one made from the catalog record), write its lengths and dirty
# blocks, and drop every cached block up to its physical length, rounded up to the cache block. A failure ends the
# call; nothing is swapped. Only property version 2 is walked (every fork control block of the File Manager has it).
# A second entry writes the first catalog record back if the second catalog write fails (D11E4 left both files
# with the same blocks).
#
# Where: 98 words appended to the code section (BASE counts from the first appended word). Reached by
#   code+0x062AC  "lwz r3,72(r1)" (object A; volume write lock held)  -> bl drop_cache
#   code+0x06514  "b <error exit>" after the second replace failed    -> b undo_first (drop_cache + 0x174)
# The same operation also exchanges "lwz r4,120(r1)" and "lwz r4,124(r1)" at code+0x05C08 and code+0x05D54, so
# that an open fork's lengths go into the record that describes its content after the swap.
#
# ObjectExchange's frame (the caller's; our frame is 304 bytes, so its offset n is n+304 here):
#   68 the volume (my reading), 72 object A, 76 object B, 80 the status, 88 and 428 what CatalogReplaceRecord gets
#   for the first record.
# Loop counter i = 0..3: bit 1 picks the object, bit 0 the fork.

	.set	rSP, 1
	.set	rTOC, 2
	.set	FRAME, 304
	.set	SAVE_LR, 8
	.set	SAVE_TOC, 20
	.set	I, 88
	.set	OBJECT, 84
	.set	STATUS, 92
	.set	FCB, 96				# the fork control block GrabOpenCBs returns
	.set	GRAB_FLAG, 100			# byte; not 0: the fork's control block is the open one
	.set	SELECTOR, 104			# two words: 0x00020000 + fork (1 or 2), 0
	.set	ITERATOR, 112
	.set	RECORD, 176
	.set	NAME_BYTES, 58			# bytes copied from the object's catalog position
	.set	OBJECT_POSITION, 40		# in the object: pointer to those bytes

	.set	CALLER_VOLUME, FRAME + 68
	.set	CALLER_OBJECT_A, FRAME + 72
	.set	CALLER_OBJECT_B, FRAME + 76

	.set	FCB_PHYSICAL_LENGTH, 88
	.set	FCB_CACHE_INFO, 96		# pointer; the cache block size is at +8 of it (my reading)

# ARRAY code IN hfsxd_code FILE stage4b.c BASE 0x0 CPU ppc
	.text
drop_cache:
	mflr	0
	stw	0, SAVE_LR(rSP)
	stwu	rSP, -FRAME(rSP)
	li	3, 0
	stw	3, I(rSP)

next_fork:
	# which object and which fork
	lwz	4, I(rSP)
	andi.	0, 4, 2
	lwz	5, CALLER_OBJECT_A(rSP)
	beq	have_object
	lwz	5, CALLER_OBJECT_B(rSP)
have_object:
	stw	5, OBJECT(rSP)
	lis	6, 2
	clrlwi	7, 4, 31
	addi	7, 7, 1
	or	6, 6, 7
	stw	6, SELECTOR(rSP)
	li	7, 0
	stw	7, SELECTOR+4(rSP)

	mr	3, 5
	addi	4, rSP, SELECTOR
	addi	5, rSP, FCB
	addi	6, rSP, GRAB_FLAG
	.long	0x00000000		# filled in: bl GrabOpenCBs (code+0x0AFF0)
	cmpwi	3, 0
	bne	fail
	lbz	0, GRAB_FLAG(rSP)
	cmpwi	0, 0
	bne	open_fork

	# a closed fork: fill the control block from the catalog record and open it in the cache
	lwz	5, OBJECT(rSP)
	lwz	6, OBJECT_POSITION(5)
	addi	4, rSP, ITERATOR
	li	7, NAME_BYTES
copy_position:				# halfwords, from the last down to offset 0
	addic.	7, 7, -2
	lhzx	8, 6, 7
	sthx	8, 4, 7
	bne	copy_position
	lwz	3, CALLER_VOLUME(rSP)
	addi	5, rSP, RECORD
	.long	0x00000000		# filled in: bl CatalogSearchRecord (code+0x114C8)
	cmpwi	3, 0
	bne	clean_up
	lwz	3, FCB(rSP)
	addi	4, rSP, RECORD
	.long	0x00000000		# filled in: bl InitForkCB (code+0x1E098)
	lwz	3, FCB(rSP)
	li	4, 72			# second argument; meaning not recorded
	.long	0x00000000		# filled in: bl CacheOpenFork (glue, code+0x21D64)
	lwz	rTOC, SAVE_TOC(rSP)
	cmpwi	3, 0
	bne	clean_up
	b	flush_and_drop

open_fork:
	# an open fork may be ahead of the catalog: write its lengths first
	lwz	3, FCB(rSP)
	lwz	4, OBJECT(rSP)
	li	5, 0
	.long	0x00000000		# filled in: bl FlushForkFileCB (code+0x1D6F0)
	cmpwi	3, 0
	bne	clean_up

flush_and_drop:
	lwz	3, FCB(rSP)
	.long	0x00000000		# filled in: bl CacheFlushFork (glue, code+0x21F14)
	lwz	rTOC, SAVE_TOC(rSP)
	cmpwi	3, 0
	bne	clean_up

	# drop the cached blocks from 0 to (physical length + cache block - 1)
	lwz	3, FCB(rSP)
	lwz	6, FCB_PHYSICAL_LENGTH(3)
	lwz	7, FCB_CACHE_INFO(3)
	lwz	7, 8(7)
	add	6, 6, 7
	addi	6, 6, -1
	li	4, 0
	li	5, 0
	.long	0x00000000		# filled in: bl CacheTrashRange (glue, code+0x219D4)
	lwz	rTOC, SAVE_TOC(rSP)

clean_up:
	# give the control block back; the status of the steps above is kept
	stw	3, STATUS(rSP)
	lwz	3, FCB(rSP)
	lwz	4, OBJECT(rSP)
	lbz	5, GRAB_FLAG(rSP)
	.long	0x00000000		# filled in: bl CleanUpOpenCBs (code+0x0B1A8)
	lwz	3, STATUS(rSP)
	cmpwi	3, 0
	bne	fail
	lwz	4, I(rSP)
	addi	4, 4, 1
	stw	4, I(rSP)
	cmpwi	4, 4
	blt	next_fork

	# all four done: go on with ObjectExchange
	addi	rSP, rSP, FRAME
	lwz	0, SAVE_LR(rSP)
	mtlr	0
	lwz	3, 72(rSP)		# the replaced instruction
	blr

fail:
	# leave through ObjectExchange's own exit, with the error as its status
	addi	rSP, rSP, FRAME
	stw	3, 80(rSP)
	.long	0x00000000		# filled in: b code+0x065B8

# ---- second entry (offset 0x174), on ObjectExchange's frame: the second catalog write failed
undo_first:
	lwz	3, 68(rSP)
	addi	4, rSP, 88
	addi	5, rSP, 428
	.long	0x00000000		# filled in: bl CatalogReplaceRecord (code+0x109A4)
	.long	0x00000000		# filled in: b code+0x065B8
