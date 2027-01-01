# appearancebundle_frame_rings (F-57): pop-ups and push buttons have a frame in black and white.
#
# File changed:  :System Libraries:AppearanceBundle, FrameLoop, code+0xA554 (12 words, in place).
# Patched by:    apply_appearancebundle_frame_rings() in ../stage4b.c, table frame_words[].
#
# What was wrong: at depth 1 FrameLoop draws the SECOND ring description of a 'frme' resource, and that one has 0
# rings in all 76 frames of "Default Theme".
# What the code does: at depth 1 the second description is used only when its ring count (+6) is not 0, else the
# color rings. DEVIATION from D11E4.
#
# Registers: r12 the first description, r10 the ring size; r4 the second description, r5 its ring count.
#
# Apple's words are not written here: "# GAP n" = n words left as they are, "# MOVED n [FROM 0x..]" = n of Apple's
# instructions that the table puts at this place (FROM = their old offset; none = a branch with a new distance).

	.set	rSP, 1
	.set	rTOC, 2

# TABLE frame_words IN - FILE stage4b.c BASE 0xA560 CPU ppc
	.text
	# find the second description: behind the rings of the first one, plus its 8-byte head
	lhz	8,6(12)
	mullw	8,10,8
	add	4,12,8
	lhz	5,14(4)
	# it has no rings: keep the pointer to the color rings
	cmpwi	7,5,0
	beq	7,keep_color_rings
# MOVED 1 FROM 0xA564
	# Apple's words that finish the address and select it
# MOVED 1 FROM 0xA580
	nop
keep_color_rings:
