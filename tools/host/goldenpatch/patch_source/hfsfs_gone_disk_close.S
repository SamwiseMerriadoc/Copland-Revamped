# hfsfs_gone_disk_close (B4 2.10): a changed file of a disk that is gone can be closed.
#
# File changed:  :System Libraries:HFSFileSystem (PEF, D11E4): StreamClose and MappedFileCloseCommon.
# Patched by:    hfsgc_patch() in ../stage4b.c; the words are flush[] and leave[] in hfsgc_code().
#
# What was wrong: both routines flush the file first and give up on an error, so such a file could never be closed.
#
# What this code does (a deviation from D11E4): when that flush fails AND the store answers 0x6CF10002 to
# BSStoreConnGetInfo (it is gone; a disk that is there never answers that), the volume is noted in one of the four
# words of hfsfs_gone_disk_unmount, so that its writes are answered 0 without writing. The flush is run again, the
# word is freed and the close goes on. At its way out the close returns the FIRST error. For every disk that is
# there, the result is what D11E4 returns. Runs after hfsfs_gone_disk_unmount.
#
# Where: 90 words appended to the code section (BASE counts from the first appended word): flush_gone (60 words),
# then two copies of close_exit (15 words each). Reached by
#   code+0x08598  bl FlushPath in StreamClose             -> bl flush_gone
#   code+0x00FA8  bl FlushPath in MappedFileCloseCommon   -> bl flush_gone
#   code+0x088F8  "addi r1,r1,96" (StreamClose)           -> b close_exit, path at 64(r1),  frame 96
#   code+0x01314  "addi r1,r1,80" (MappedFileCloseCommon) -> b close_exit, path at 104(r1), frame 80
#
# New data: four words "gone volumes" (from the unmount operation) and four pairs {path, first error}.
# flush_gone: r3 = the path (FlushPath's argument) in, FlushPath's result out. Frame 0x280.
# close_exit: r3 is the close's result; it is replaced only for a path with a stored first error.

	.set	rSP, 1
	.set	rTOC, 2
	.set	FRAME, 0x280
	.set	INFO, 0x40			# the store's information, 0x208 bytes
	.set	SAVE_PATH, 0x250
	.set	SAVE_ERROR, 0x254
	.set	SAVE_WORD, 0x258		# the "gone volume" word taken
	.set	SAVE_PAIR, 0x25C		# the {path, error} pair taken
	.set	SAVE_LR, 8
	.set	SAVE_TOC, 20

	.set	PATH_VOLUME, 64			# in the path record
	.set	VOLUME_CONNECTION, 116		# in the volume: its store connection
	.set	SLOTS, 4
	.set	PAIR_SIZE, 8
	.set	tocSlots, 0			# filled in: r2 offset of the unmount operation's words
	.set	tocPending, 0			# filled in: r2 offset of the four pairs
	.set	PATH, 0				# filled in per copy
	.set	CLOSE_FRAME, 0			# filled in per copy

# ARRAY flush IN hfsgc_code FILE stage4b.c BASE 0x0 CPU ppc
	.text
flush_gone:
	mflr	0
	stw	0, SAVE_LR(rSP)
	stwu	rSP, -FRAME(rSP)
	stw	3, SAVE_PATH(rSP)
	.long	0x00000000		# filled in by the patcher: bl FlushPath (code+0x1D5C8)
	cmpwi	3, 0
	beq	flush_out		# the usual case
	stw	3, SAVE_ERROR(rSP)

	# is the store gone?
	lwz	4, SAVE_PATH(rSP)
	lwz	5, PATH_VOLUME(4)
	lwz	3, VOLUME_CONNECTION(5)
	addi	4, rSP, INFO
	.long	0x00000000		# filled in by the patcher: bl BSStoreConnGetInfo (code+0x221E4)
	lwz	rTOC, SAVE_TOC(rSP)
	addis	12, 3, -0x6CF1		# 0x6CF10002: gone
	cmplwi	12, 2
	bne	flush_fail

	# a free "gone volume" word and a free pair are both needed, else fail as D11E4 does
	addi	11, rTOC, tocSlots	# filled in
	li	0, SLOTS
	mtctr	0
find_word:
	lwz	12, 0(11)
	cmpwi	12, 0
	beq	got_word
	addi	11, 11, 4
	bdnz	find_word
	b	flush_fail
got_word:
	stw	11, SAVE_WORD(rSP)
	addi	11, rTOC, tocPending	# filled in
	li	0, SLOTS
	mtctr	0
find_pair:
	lwz	12, 0(11)
	cmpwi	12, 0
	beq	got_pair
	addi	11, 11, PAIR_SIZE
	bdnz	find_pair
	b	flush_fail
got_pair:
	stw	11, SAVE_PAIR(rSP)

	# flush again with the volume noted: its writes now succeed without writing
	lwz	4, SAVE_PATH(rSP)
	lwz	5, PATH_VOLUME(4)
	lwz	11, SAVE_WORD(rSP)
	stw	5, 0(11)
	lwz	3, SAVE_PATH(rSP)
	.long	0x00000000		# filled in by the patcher: bl FlushPath
	lwz	11, SAVE_WORD(rSP)
	li	0, 0
	stw	0, 0(11)		# free the word at once, whatever the result
	cmpwi	3, 0
	bne	flush_fail

	# remember the first error for the close's way out, and let the close go on
	lwz	11, SAVE_PAIR(rSP)
	lwz	4, SAVE_PATH(rSP)
	stw	4, 0(11)
	lwz	4, SAVE_ERROR(rSP)
	stw	4, 4(11)
	li	3, 0
	b	flush_out
flush_fail:
	lwz	3, SAVE_ERROR(rSP)	# the first error, as D11E4 returns it
flush_out:
	addi	rSP, rSP, FRAME
	lwz	0, SAVE_LR(rSP)
	mtlr	0
	blr

# The template of close_exit. The patcher makes two copies of it (StreamClose, MappedFileCloseCommon) and fills in
# PATH (64 / 104), the pairs' offset, CLOSE_FRAME (96 / 80) and the branch back (code+0x088FC / code+0x01318).

# ARRAY leave IN hfsgc_code FILE stage4b.c BASE 0xF0 CPU ppc
	.text
close_exit:
	lwz	4, PATH(rSP)		# filled in
	addi	11, rTOC, tocPending	# filled in
	li	0, SLOTS
	mtctr	0
find_path:
	lwz	12, 0(11)
	cmplw	12, 4
	bne	next_pair
	lwz	3, 4(11)		# this close had an error: return it
	li	0, 0
	stw	0, 0(11)		# the pair is free again
	b	close_leave
next_pair:
	addi	11, 11, PAIR_SIZE
	bdnz	find_path
close_leave:
	addi	rSP, rSP, CLOSE_FRAME	# the replaced instruction; the frame size is filled in
	.long	0x00000000		# filled in by the patcher: b back
