# menus_nil_out_guard (D4): NIL output pointers do not write to low memory.
#
# File changed:  :System Libraries:MenusBundle, member Menus (D11E4), _ePtInMenus.
# Patched by:    apply_menus_nil_out_guard() in ../stage4b.c; pef_nil_out_guard() builds this code.
#
# What was wrong: the function stores the menu and item through r4 and r5, and its caller passes NIL for the item,
# so menu tracking wrote item numbers to address $0000.
#
# What this code does: the function's first instruction becomes a branch here. Each NIL output pointer is
# replaced by the address of a private zero-filled scratch word in the data section (2 new words), then the
# function goes on at its second instruction.
#
# BASE is an example value (the end of the code section), and 0x300 is an example TOC offset of the first
# scratch word; both are computed by the patcher.

	.set	rTOC, 2
	.set	SCRATCH, 0x300

# BUILT nil_out_stub IN pef_nil_out_guard FILE stage4b.c BASE 0x20000 CPU ppc SHA256 39f51bf08c28fb5f0484578ce98d9c3abd21f74a3d1f26ef80b22627874f3840
# SYM after_entry=0xF1E4
	.text
	cmpwi	4, 0			# first output pointer
	bne	1f			# a real pointer stays as it is
	addi	4, rTOC, SCRATCH
1:	cmpwi	5, 0		# second output pointer
	bne	2f
	addi	5, rTOC, SCRATCH + 4
2:	mflr	0			# the replaced instruction
	b	after_entry
