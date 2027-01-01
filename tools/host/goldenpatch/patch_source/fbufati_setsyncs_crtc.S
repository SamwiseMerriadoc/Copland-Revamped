# fbufati_setsyncs_crtc: lets the display of a Rage card (Beige G3) go dark.
#
# File changed:  :Hardware Support:FBufATIPlugin, HALSetSyncs(card, state) at code+0x3308 (15 words).
# Patched by:    apply_fbufati_setsyncs_crtc() in ../stage4b.c, table setsyncs_words[].
#
# What was wrong: the old body only reached the external DAC of the older ATI cards, so a Rage card never went dark.
# What the code does: first it writes the low byte of CRTC_GEN_CNTL (register base at card+0xF4, register 0x1C):
# HSYNC_DIS (bit 2) and VSYNC_DIS (bit 3) follow state bits 0 and 1, DISPLAY_DIS (bit 6) is set if either is set;
# composite (state bit 2) is ignored. Then it branches to DAC_Programming with the arguments the old body passed.
# No frame. DEVIATION from D11E4.
#
# Registers: r3 card, r4 state (both arguments); r5 the two sync bits, r6 the register byte, r7 the register base.
#
# Apple's words are not written here: "# GAP n" = n words left as they are, "# MOVED n [FROM 0x..]" = n of Apple's
# instructions that the table puts at this place (FROM = their old offset; none = a branch with a new distance).

	.set	rSP, 1
	.set	rTOC, 2

# TABLE setsyncs_words IN - FILE stage4b.c BASE 0x3308 CPU ppc
# SYM DAC_Programming=0x3494
	.text
	# read the register byte, keeping all bits but the three this routine owns (mask 0xB3)
	lwz	7,244(3)
	clrlwi	5,4,30
	lbz	6,28(7)
	andi.	6,6,179
	# state bits 0 and 1 go to HSYNC_DIS and VSYNC_DIS
	rlwimi	6,5,2,28,29
	cmpwi	5,0
	# either sync off: blank the display too
	beq	store
	ori	6,6,0x40
store:
	# write it, in order
	stb	6,28(7)
	eieio
	# hand on to the DAC routine with the old body's arguments (r4 = -1, Apple's word)
# MOVED 1 FROM 0x3320
	b	DAC_Programming
	nop
	nop
	nop
