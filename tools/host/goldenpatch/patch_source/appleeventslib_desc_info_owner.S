# appleeventslib_desc_info_owner (F-44 step 1): a byte copy of an Apple event no longer frees shared data.
#
# File changed:  :System Libraries:AppleEventsBundle:AppleEventsLib (after appleeventslib_handler_result_sign).
# Patched by:    apply_appleeventslib_desc_info_owner() in ../stage4b.c, table aeowner_words[] (57 words).
#
# What was wrong: D11E4 keeps a pointer to a native info block at data+4 inside the event's handle. A program that
# copies an event byte by byte gets a copy sharing the block; disposing either one freed it under the other.
# What the code does: the first handle becomes the block's owner and only the owner frees it (the magic and owner
# words are wiped first); a failed conversion clears its result and the two readers that used it test for that.
# A copy that outlives the original reads as -1704. DEVIATION from D11E4.
#
# The info block (worked out from the instructions): +0 a magic word 0x949A9396, +4 the owning handle, +12 a
# pointer that is released first. The routine names are not recorded.
#
# Apple's words are not written here: "# GAP n" = n words left as they are, "# MOVED n [FROM 0x..]" = n of Apple's
# instructions that the table puts at this place (FROM = their old offset; none = a branch with a new distance).

	.set	rSP, 1
	.set	rTOC, 2

# TABLE aeowner_words IN - FILE stage4b.c BASE 0x1048 CPU ppc
# SYM no_info=0x1220
	.text
	# a reader: the conversion left nothing, take the failure path
	bne	no_info

# TABLE aeowner_words IN - FILE stage4b.c BASE 0x10E4 CPU ppc
# SYM no_info=0x1220
	.text
	# the other reader, the same test
	bne	no_info

# TABLE aeowner_words IN - FILE stage4b.c BASE 0x1B44 CPU ppc
# SYM code_1F78=0x1F78
# SYM code_29A4=0x29A4
	.text
	# calls code+0x29A4 with the word at 172(r1) and goes on at code+0x1F78 (meaning not recorded)
	lwz	3,172(rSP)
	bl	code_29A4
	b	code_1F78

# TABLE aeowner_words IN - FILE stage4b.c BASE 0x2E38 CPU ppc
# SYM no_block=0x2E20
	.text
	# hand out the block only if there is one and it carries the magic word
	cmplwi	7,0
	beq	no_block
	lwz	9,0(7)
	lis	10,0x949A
	ori	10,10,0x9396
	cmplw	9,10
	bne	no_block
	# store it where the caller asked (the first word here is Apple's load of that address)
# MOVED 1 FROM 0x2E64
	stw	7,0(12)
	# spare words
	nop
	nop
	nop
	nop

# TABLE aeowner_words IN - FILE stage4b.c BASE 0x2F80 CPU ppc
	.text
	# put the block into the handle (data+4); the first handle to get it becomes its owner
	lwz	5,4(3)
# MOVED 1 FROM 0x3000
	stw	4,4(6)
	lwz	0,4(4)
	cmplwi	0,0
	bne	has_owner
	stw	5,4(4)
has_owner:

# TABLE aeowner_words IN - FILE stage4b.c BASE 0x2FDC CPU ppc
	.text
	# release: fetch the handle and its block, and do nothing unless the block is ours and this is its owner
# MOVED 1
	cmpwi	3,0
	beq	released
# MOVED 3 FROM 0x2FF8
	lwz	31,4(6)
	cmplwi	31,0
	beq	released
	lwz	9,0(31)
	lis	10,0x949A
	ori	10,10,0x9396
	cmplw	9,10
	bne	released
	lwz	11,4(31)
	cmplw	11,5
	bne	released
	# wipe magic and owner first, so that a stale copy reads as not valid
	li	0,0
	stw	0,0(31)
	stw	0,4(31)
	# release what the block points at, if anything
	lwz	3,12(31)
	cmplwi	3,0
	beq	free_block
# MOVED 1
	lwz	rTOC,20(rSP)
free_block:
	# then free the block (Apple's calls, moved)
# MOVED 1 FROM 0x3048
# MOVED 1
	lwz	rTOC,20(rSP)
# GAP 2
# MOVED 1 FROM 0x3048
# MOVED 1
	lwz	rTOC,20(rSP)
	nop
released:
