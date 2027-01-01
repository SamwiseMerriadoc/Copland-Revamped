# gx_reset_public_entry_depth: QuickDraw GX keeps the right public-entry depth after an error recovery.
#
# File changed:  :System Libraries:GXCoreGraphics, ResetPublicEntry (code+0x3F68C), a leaf routine.
# Patched by:    apply_gx_reset_public_entry_depth() in ../stage4b.c, table gxdepth_words[].
#
# What was wrong: the routine stored the public-entry depth the wrong way round. It returns 1 for recovery value 1
# (abort: the caller returns without DoPublicExit) and 0 otherwise (retry: the body runs again and ends with
# DoPublicExit); D11E4 stored depth 1 on abort and 0 on retry.
# What the code does: the depth is (value != 1); the return value is the same. DEVIATION from D11E4.
# The three words after the new blr are unreachable and left as they were.
#
# Registers (worked out from the instructions): r5 the recovery value, r3 the result, r11 the depth.
#
# Apple's words are not written here: "# GAP n" = n words left as they are, "# MOVED n [FROM 0x..]" = n of Apple's
# instructions that the table puts at this place (FROM = their old offset; none = a branch with a new distance).

	.set	rSP, 1
	.set	rTOC, 2

# TABLE gxdepth_words IN - FILE stage4b.c BASE 0x3F6DC CPU ppc
	.text
	# Apple's three loads of the record that holds the depth, moved up
# MOVED 3 FROM 0x3F6E4
	# r3 = (value == 1), without a branch
	xori	3,5,1
	cntlzw	3,3
	srwi	3,3,5
	# the depth is the opposite of the result
	xori	11,3,1
# MOVED 1 FROM 0x3F6F4
