# files_zero_write (D3): writing 0 bytes returns noErr.
#
# File changed:  :System Libraries:Files (D11E4), WriteComn.
# Patched by:    apply_files_zero_write() in ../stage4b.c; files_zero_write_stub() builds this code.
#
# What was wrong: the file cache rejects a 0-byte write with paramErr, so Clipboard's FSWrite of an empty
# scrap failed and HyperCard crashed. System 7.5.5 returns noErr.
#
# What this code does: WriteComn's call to FSStreamWrite (code+0x13420) goes to this appended stub. A write
# whose count is not 0 passes straight on to FSStreamWrite. A 0-byte write is answered here: noErr, and the
# position System 7.5.5 leaves for the fsOrigin mode.
#
# BASE is an example value (the end of the grown code section). Registers are FSStreamWrite's arguments as
# read from the instructions: r4 the request (+4 offset, +8 mode), r6 the count (64-bit, the word tested is at
# +4), r8 the result record (+0 error, +4 position); 64(r1) the FCB in the caller's frame (+8 EOF, +16 mark).

	.set	rEOF_OFF, 8
	.set	rMARK_OFF, 16

# BUILT files_zero_write_stub IN files_zero_write_stub FILE stage4b.c BASE 0x30000 CPU ppc SHA256 5f7fbdd25097603acbc4c6261e1af17365c928fede936f15fc44dd8e3baa181d
# SYM stream_write=0x260F0
	.text
	stw	2, 20(1)		# the TOC, as the replaced call's glue expects
	lwz	0, 4(6)
	cmpwi	0, 0
	bne	pass_on			# real data: do the write
	lwz	9, 64(1)
	lwz	10, rMARK_OFF(9)
	lwz	11, 8(4)
	lwz	12, 4(4)
	cmpwi	11, 1			# fsFromStart
	beq	from_start
	cmpwi	11, 2			# fsFromLEOF
	beq	from_eof
	cmpwi	11, 3			# fsFromMark
	bne	store			# fsAtMark: the mark stays
	add	10, 10, 12
	b	store
from_start:
	mr	10, 12
	b	store
from_eof:
	lwz	10, rEOF_OFF(9)
	add	10, 10, 12
store:
	li	0, 0			# noErr
	stw	0, 0(8)
	stw	10, 4(8)
	li	3, 0
	blr
pass_on:
	b	stream_write
