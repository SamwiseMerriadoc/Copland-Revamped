# gossamer_identity: the Beige G3 is recognized by its own board name.
#
# File changed:  :Hardware Support:PSMotherboard (after the earlier PSMotherboard fixes), notificationHandler.
# Patched by:    psmotherboard_gossamer_pef() in ../stage4b.c; psmotherboard_stub() builds this code.
#
# What this code does: code+0x6CEC (where D11E4 stores box number 0 when no root "compatible" string matched)
# branches to this appended stub. It compares the root "compatible" string at 64(r1) with "AAPL,Gossamer",
# stores box 4 on a match and 0 otherwise, and resumes at code+0x6CF8. The patcher also changes the
# AAPL,7300 family entry in the data section to AAPL,Gossamer.
#
# BASE is an example value: the real one is the end of the grown code section.
# Registers: r3 the string, r4 the name, r5/r6 one byte of each, r7 the box number.

# BUILT psmotherboard_stub IN psmotherboard_stub FILE stage4b.c BASE 0x10000 CPU ppc SHA256 7292f354085805ce9a3e40f537ea07fb04de0c59593e89a1c802f2ab182a8aa6
# SYM resume=0x6CF8
	.text
	addi	3, 1, 0x40		# the root "compatible" buffer
	bl	have_name		# LR now points at the name stored right after this instruction
	.asciz	"AAPL,Gossamer"
	.space	2			# pad to 16 bytes
have_name:
	mflr	4
	li	7, 0			# box 0 unless the name matches (what D11E4's replaced store wrote)
compare:
	lbz	5, 0(3)
	lbz	6, 0(4)
	cmpw	5, 6
	bne	store_box
	cmpwi	6, 0			# both strings ended together: a match
	addi	3, 3, 1
	addi	4, 4, 1
	bne	compare
	li	7, 4			# the Gossamer box number
store_box:
	addi	6, 2, 0xA38		# where D11E4 keeps the box number
	stw	7, 0(6)
	b	resume
