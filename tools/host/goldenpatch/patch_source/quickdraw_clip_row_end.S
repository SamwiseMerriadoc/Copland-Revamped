# quickdraw_clip_row_end (F-59): clipped rows no longer write one word past the right edge.
#
# File changed:  :System Libraries:Quickdraw (after the gqg guard), 18 row routines, in place.
# Patched by:    apply_quickdraw_clip_row_end() in ../stage4b.c, table clip_row_words[].
#
# What was wrong: with a picture whose right edge ends on a word boundary, the count of free dots is back at "dots
# per word" after the last full store, and the code after the loop, meant for a half-filled word, only asked
# whether that count was above 0.
# What the code does: it runs only when a dot has gone into the word since the last full store. DEVIATION from
# D11E4. The names of the 12 routines with the "last dot?" branch are not recorded.
#
# Apple's words are not written here: "# GAP n" = n words left as they are, "# MOVED n [FROM 0x..]" = n of Apple's
# instructions that the table puts at this place (FROM = their old offset; none = a branch with a new distance).

	.set	rSP, 1
	.set	rTOC, 2

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x54D40 CPU ppc
# SYM code_54DD0=0x54DD0
	.text
	# "last dot?" after the full store: go to the row end, not into the partial-word code (1st of 12 routines)
	beq	code_54DD0

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x552BC CPU ppc
# SYM code_5534C=0x5534C
	.text
	# 2nd
	beq	code_5534C

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x5583C CPU ppc
# SYM code_558CC=0x558CC
	.text
	# 3rd
	beq	code_558CC

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x55DB8 CPU ppc
# SYM code_55E48=0x55E48
	.text
	# 4th
	beq	code_55E48

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x56208 CPU ppc
# SYM code_56298=0x56298
	.text
	# 5th
	beq	code_56298

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x566C0 CPU ppc
# SYM code_5674C=0x5674C
	.text
	# 6th
	beq	code_5674C

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x56B9C CPU ppc
# SYM code_56C2C=0x56C2C
	.text
	# 7th
	beq	7,code_56C2C

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x573C8 CPU ppc
# SYM code_575D8=0x575D8
	.text
	# SBIdxToAnySlabClip / SBDirToIdxClip (first of the two): a width of 0 or less goes to the row end
	blt	code_575D8

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x57530 CPU ppc
# SYM code_573CC=0x573CC
# SYM code_575D8=0x575D8
	.text
	# shorter loop end: one dot less, store the count, next dot
	addi	3,3,-1
# MOVED 1 FROM 0x5753C
	cmpwi	6,3,0
	bge	6,code_573CC
	nop
	nop
	nop
# MOVED 1 FROM 0x57550
	# tail: a word is pending only if fewer dots are free than a word holds
	lwz	12,116(rSP)
	cmpw	7,4,12
	bge	7,code_575D8

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x57AD0 CPU ppc
# SYM code_57B60=0x57B60
	.text
	# "last dot?" branch (8th)
	beq	7,code_57B60

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x57EB0 CPU ppc
# SYM code_58134=0x58134
	.text
	# the second of the two: width of 0 or less
	blt	code_58134

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x5808C CPU ppc
# SYM code_57EB4=0x57EB4
# SYM code_58134=0x58134
	.text
	# the same shorter loop end
	addi	3,3,-1
# MOVED 1 FROM 0x58098
	cmpwi	6,3,0
	bge	6,code_57EB4
	nop
	nop
	nop
# MOVED 1 FROM 0x580AC
	lwz	12,112(rSP)
	# the same tail test
	cmpw	7,4,12
	bge	7,code_58134

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x58AF4 CPU ppc
# SYM code_58B84=0x58B84
	.text
	# "last dot?" branch (9th)
	beq	7,code_58B84

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x59570 CPU ppc
# SYM code_59600=0x59600
	.text
	# "last dot?" branch (10th)
	beq	7,code_59600

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x5990C CPU ppc
# SYM code_59BD0=0x59BD0
	.text
	# SBDirToBitMapClip: width of 0 or less
	blt	code_59BD0

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x59B4C CPU ppc
# SYM code_59BD0=0x59BD0
	.text
	# SBDirToBitMapClip: a word holds 32 dots
	cmpwi	7,4,32
	bge	7,code_59BD0

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x5A758 CPU ppc
# SYM code_5A7E8=0x5A7E8
	.text
	# "last dot?" branch (11th)
	beq	7,code_5A7E8

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x5AA68 CPU ppc
# SYM code_5AC90=0x5AC90
	.text
	# SBDir32To16Clip: width of 0 or less
	blt	code_5AC90

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x5AC0C CPU ppc
# SYM code_5AC90=0x5AC90
	.text
	# SBDir32To16Clip: a word holds 2 dots
	cmpwi	7,4,2
	bge	7,code_5AC90

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x5B424 CPU ppc
# SYM code_5B4B4=0x5B4B4
	.text
	# "last dot?" branch (12th)
	beq	7,code_5B4B4

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x5B720 CPU ppc
# SYM code_5B9C4=0x5B9C4
	.text
	# SBDir16To32Clip: width of 0 or less
	blt	code_5B9C4

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x5B944 CPU ppc
# SYM code_5B9C4=0x5B9C4
	.text
	# SBDir16To32Clip: a word holds 1 dot
	cmpwi	7,4,1
	bge	7,code_5B9C4

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x5D774 CPU ppc
# SYM code_5D944=0x5D944
	.text
	# SBAntiAliasIndOr16Clip: width of 0 or less
	ble	code_5D944

# TABLE clip_row_words IN - FILE stage4b.c BASE 0x5D8E8 CPU ppc
# SYM code_5D778=0x5D778
# SYM code_5D944=0x5D944
	.text
	# SBAntiAliasIndOr16Clip, loop end and tail: same comparison as above
	cmpwi	6,8,0
	bgt	6,code_5D778
# MOVED 1 FROM 0x5D8F8
	lwz	11,68(rSP)
	cmpw	7,10,11
	beq	7,code_5D944
	nop
# GAP 1
	# the tail takes the mask word of the word it writes: the pointers have already moved on by 4
	lwz	11,-4(7)
# GAP 5
	lwz	3,-4(6)
