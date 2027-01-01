# textcommon_nil_out_guard (D4): NIL output pointers do not write to low memory.
#
# File changed:  :System Libraries:TextCommon (D11E4), VerifyScriptInfoParams.
# Patched by:    apply_textcommon_nil_out_guard() in ../stage4b.c; pef_nil_out_guard() builds this code.
#
# What was wrong: the function stores through r8 and r9 unconditionally, and a caller passes NIL for the one it does
# not need, so every application launch wrote a zero halfword to address $0000.
#
# What this code does: the function's first instruction becomes a branch here. Each NIL output pointer is
# replaced by the address of a private zero-filled scratch word in the data section (2 new words), then the
# function goes on at its second instruction.
#
# BASE is an example value (the end of the code section), and 0x300 is an example TOC offset of the first
# scratch word; both are computed by the patcher.

	.set	rTOC, 2
	.set	SCRATCH, 0x300

# BUILT nil_out_stub IN pef_nil_out_guard FILE stage4b.c BASE 0x10000 CPU ppc SHA256 97e5bd73b0fa49a063de3a720a7bdb7b177eadaeaf78ed6694f3bc13a08695a6
# SYM after_entry=0x20C
	.text
	cmpwi	8, 0			# first output pointer
	bne	1f			# a real pointer stays as it is
	addi	8, rTOC, SCRATCH
1:	cmpwi	9, 0		# second output pointer
	bne	2f
	addi	9, rTOC, SCRATCH + 4
2:	mflr	0			# the replaced instruction
	b	after_entry
