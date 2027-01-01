# quickdrawtext_narrow_glyphs (F-56): narrow glyphs drawn over their background on 2- and 4-bit screens.
#
# File changed:  :System Libraries:QuickdrawText (D11E4), the four drawing routines of TBMonoTo2And4.
# Patched by:    qdtext_fork() in ../stage4b.c, which holds these words as qdtext_new_words[].
#
# What was wrong: text drawn over its background (srcOr) was garbled on 2- and 4-bit screens; copy mode was
# correct. A 1-bit glyph at most 8 pixels wide has ONE byte per row. TBMonoTo1 and TBMonoTo8 have a branch for
# that, TBMonoTo2And4 has none, so its four routines read a halfword and advance by 2: rows 1, 3, 5, ... and then
# the next glyph's bytes.
#
# What this code does: each routine is replaced by our own leaf routine inside its old space (the traceback
# tables stay; the patcher fills the rest of the old routine with nops, which are not in the array). For a width of
# 8 or less it reads one byte per row into the upper half of the halfword and advances by 1. No read beyond the
# last row. The old code is checked by the file's hash and is not copied here.
#
# Each block below is one routine. BASE is its offset in the code section (which starts at offset 0xB30 of the
# file); PART is its share of the array.
#
#   routine       code offset   old length   screen   glyph data per row
#   WordFast2     0x31F8        0xC8         2-bit    makes 1 destination word
#   BigWordFast2  0x3088        0x150        2-bit    makes 2 destination words
#   WordFast4     0x3B3C        0xDC         4-bit    makes 2 destination words
#   BigWordFast4  0x39B4        0x168        4-bit    makes 4 destination words
#
# Arguments (the same as the old routines): r3 destination, r4 source, r5 destination row bytes, r6 shift,
# r7 rows. The glyph width is read at 112(r1), where TBMonoTo2And4 keeps it; it is the only caller.
# Registers: r8 width, r9 the row's glyph bits, r10 expansion table, r11, r12 table indexes and pixels, r0 the
# destination word, CTR rows left, cr1 "wider than 8". No stack frame.
#
# The expansion table turns 8 one-bit pixels into 16 bits (2-bit screen) or 32 bits (4-bit screen), with one entry
# per byte value. It is reached through the TOC slot at -8(r2) by the loads written below; the name of the table
# in Apple's library is not recorded.

	.set	rDst, 3
	.set	rSrc, 4
	.set	rRowBytes, 5
	.set	rShift, 6
	.set	rRows, 7
	.set	rWidth, 8
	.set	rBits, 9
	.set	rTable, 10
	.set	rPix, 11
	.set	rPix2, 12

	.set	CALLER_WIDTH, 112
	.set	tocTable, -8
	.set	TABLE_2BIT, 0		# offset of the table pointer in the record reached through the TOC
	.set	TABLE_4BIT, 4

	# nothing to do for no rows; else count rows in CTR and remember in cr1 whether the glyph is wide
	.macro	ENTER
	cmpwi	rRows, 0
	blelr
	lwz	rWidth, CALLER_WIDTH(1)
	mtctr	rRows
	cmplwi	1, rWidth, 8
	.endm

	# the next row's bits in rBits, left-justified in a halfword, whatever the width
	.macro	FETCH_ROW
	bgt	1, 1f
	lbz	rBits, 0(rSrc)
	addi	rSrc, rSrc, 1
	slwi	rBits, rBits, 8
	b	2f
1:	lhz	rBits, 0(rSrc)
	addi	rSrc, rSrc, 2
2:
	.endm

	.macro	LOAD_TABLE which
	lwz	rTable, tocTable(2)
	lwz	rTable, 0(rTable)
	lwz	rTable, \which(rTable)
	.endm

	# OR rPix into the destination word at \offset (srcOr)
	.macro	OR_WORD offset
	lwz	0, \offset(rDst)
	or	0, 0, rPix
	stw	0, \offset(rDst)
	.endm

	# 2-bit: expand two bytes of rBits (rotations rot_hi, rot_lo give byte * 2) into the word at \offset
	.macro	PIXELS2 rot_hi, rot_lo, offset
	rlwinm	rPix, rBits, \rot_hi, 23, 30
	rlwinm	rPix2, rBits, \rot_lo, 23, 30
	lhzx	rPix, rTable, rPix
	lhzx	rPix2, rTable, rPix2
	slwi	rPix, rPix, 16
	add	rPix, rPix, rPix2
	OR_WORD	\offset
	.endm

	# 4-bit: expand one byte of rBits (rotation rot gives byte * 4) into the word at \offset
	.macro	PIXELS4 rot, offset
	rlwinm	rPix, rBits, \rot, 22, 29
	lwzx	rPix, rTable, rPix
	OR_WORD	\offset
	.endm

	.macro	NEXT_ROW
	add	rDst, rDst, rRowBytes
	bdnz	row
	blr
	.endm

# ARRAY qdtext_new_words IN - FILE stage4b.c BASE 0x31F8 CPU ppc PART 0 112
# WordFast2: 16 pixels per row, one destination word
	.text
	ENTER
row:	FETCH_ROW
	srw	rBits, rBits, rShift
	LOAD_TABLE TABLE_2BIT
	PIXELS2	25, 1, 0		# bits 16..23 and 24..31 of rBits
	NEXT_ROW

# ARRAY qdtext_new_words IN - FILE stage4b.c BASE 0x3088 CPU ppc PART 112 152
# BigWordFast2: the shifted row can spill into a second destination word
	.text
	ENTER
row:	FETCH_ROW
	slwi	rBits, rBits, 16	# left-justify in the word before shifting
	srw	rBits, rBits, rShift
	LOAD_TABLE TABLE_2BIT
	PIXELS2	9, 17, 0		# bits 0..15
	PIXELS2	25, 1, 4		# bits 16..31
	NEXT_ROW

# ARRAY qdtext_new_words IN - FILE stage4b.c BASE 0x3B3C CPU ppc PART 264 116
# WordFast4: 16 pixels per row, two destination words
	.text
	ENTER
row:	FETCH_ROW
	srw	rBits, rBits, rShift
	LOAD_TABLE TABLE_4BIT
	PIXELS4	26, 0			# bits 16..23
	PIXELS4	2, 4			# bits 24..31
	NEXT_ROW

# ARRAY qdtext_new_words IN - FILE stage4b.c BASE 0x39B4 CPU ppc PART 380 160
# BigWordFast4: 32 pixels after the shift, four destination words
	.text
	ENTER
row:	FETCH_ROW
	slwi	rBits, rBits, 16
	srw	rBits, rBits, rShift
	LOAD_TABLE TABLE_4BIT
	PIXELS4	10, 0
	PIXELS4	18, 4
	PIXELS4	26, 8
	PIXELS4	2, 12
	NEXT_ROW
