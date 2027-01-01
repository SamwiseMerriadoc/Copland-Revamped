# nvram_heathrow_direct: NVRAM on the Beige G3 (Heathrow) is addressed directly.
#
# File changed:  :Hardware Support:NVRAMCudaPluginGrC, NVRAMPluginInit (code+0x0).
# Patched by:    apply_nvram_heathrow_direct() in ../stage4b.c, table nvramdirect_words[].
#
# What was wrong: the routine chose direct addressing only for the root "compatible" "AAPL,e407". With the banked
# scheme the bank number lands in NVRAM byte 0 of a G3, and a parameter memory write waits for ever.
# What the code does: direct if the sixth character of "compatible" is 'e' or 'G'; the string buffer (r1+80..103)
# is offered as 24 bytes instead of 20, which holds "AAPL,Gossamer\0MacRISC\0". CStrCmp is no longer called.
# DEVIATION from D11E4.
#
# Registers (worked out from the instructions): r3 the sixth character, r7 the flag (1 direct, 0 banked).
#
# Apple's words are not written here: "# GAP n" = n words left as they are, "# MOVED n [FROM 0x..]" = n of Apple's
# instructions that the table puts at this place (FROM = their old offset; none = a branch with a new distance).

	.set	rSP, 1
	.set	rTOC, 2

# TABLE nvramdirect_words IN - FILE stage4b.c BASE 0x5C CPU ppc
	.text
	# the larger buffer size
	li	4,24

# TABLE nvramdirect_words IN - FILE stage4b.c BASE 0xA0 CPU ppc
	.text
	# character 5 of the string at r1+80; Apple's word sets the address of the globals
	lbz	3,85(rSP)
# MOVED 1 FROM 0xCC
	li	7,1
	cmpwi	3,101
	# 'e' (AAPL,e...) or 'G' (AAPL,G...): keep the flag at 1
	beq	store_flag
	cmpwi	3,71
	beq	store_flag
# MOVED 1 FROM 0xD0
store_flag:
	# Apple's store of the flag at globals+4
# MOVED 1 FROM 0xD4
	# the old test is gone
	nop
	nop
	nop
	nop
	nop
