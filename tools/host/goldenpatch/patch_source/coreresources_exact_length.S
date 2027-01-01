# coreresources_exact_length (FBB-20 part 2), stub B: a resource container that grew gets its length on disk.
#
# File changed:  :System Libraries:CoreResources, UpdateResFile__16TModernContainer.
# Patched by:    coreres_exact_length_fork() in ../stage4b.c; coreres_length_stub() builds this code.
#                The two same-length windows of this operation (code+0x195B4 and +0x167BC) have assembly beside
#                each word in stage4b.c (window_new, attr_new) and are not repeated here.
#
# What was wrong: UpdateResFile leaves a file that really grew at its old length until the close.
#
# What this code does: the branch at code+0x17068 (b +4) goes to this appended stub. When the container
# changed, and its resource fork is shorter than the container, the fork is grown to that length (never
# truncated while the area is mapped). An earlier error is kept. Then back to code+0x1706C.
#
# BASE 0x24F80 is where the stub lands with the expected input file.
# Frame: the function's own, with 104(r1) = this; the stub adds 80 bytes of its own.

	.set	CHANGED, 119		# byte in the container object
	.set	LENGTH_NEEDED, 96
	.set	OBJECT_REF, 40		# FSObjectRef
	.set	MAPPED_REF, 84

# BUILT length_stub IN coreres_length_stub FILE stage4b.c BASE 0x24F80 CPU ppc SHA256 05048794960c1164e86e947e637c0edd9301e6adf17c674639caea3ab36d4a75
# SYM RMCGetForkLengthFromRef=0x3F30
# SYM FSMappedFileSetAbsoluteEOF_glue=0x1A874
# SYM resume=0x1706C
	.text
	lwz	31, 104(1)		# this
	lbz	0, CHANGED(31)
	cmplwi	0, 0
	beq	out			# nothing changed
	mr	30, 3			# keep the flush status
	stwu	1, -80(1)
	lwz	3, OBJECT_REF(31)
	cmplwi	3, 0
	beq	keep			# no file behind this container
	li	4, 2			# the resource fork
	addi	5, 1, 56		# where the length comes back
	bl	RMCGetForkLengthFromRef
	cmpwi	3, 0
	bne	keep
	lwz	0, 56(1)		# present length
	lwz	4, LENGTH_NEEDED(31)
	cmplw	0, 4
	bge	keep			# long enough: never truncate
	# the new end of file as a 64-bit value at 64(r1)
	stw	4, 68(1)
	li	0, 0
	stw	0, 64(1)
	lwz	3, MAPPED_REF(31)
	addi	4, 1, 64
	addi	5, 1, 72
	bl	FSMappedFileSetAbsoluteEOF_glue
	lwz	2, 20(1)
	cmpwi	30, 0
	bne	keep			# an earlier error wins
	mr	30, 3
keep:
	mr	3, 30
	addi	1, 1, 80
out:
	b	resume
