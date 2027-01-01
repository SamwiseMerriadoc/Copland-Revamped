# nameregistry_message_sizes (F-73): NameRegistryServer refuses a message shorter than its selector needs.
# File changed: :System Libraries:NameRegistryServer, acceptorFunction. Patched by nreg_patch() in ../stage4b.c;
# the words are built in nreg_code(). 16 words and a 41-byte table (nreg_min[], plus 3 zero bytes) are appended to
# the code section; the word at code+0xC4 becomes a branch to them.
# What was wrong: each selector's arguments were read at fixed offsets without looking at the message's size.
# 56(r1) the message contents, 104(r1) the message control block (+32: contents size).
# RESUME = code+0x00C8, REFUSE = code+0x06D0 (the function's own -50).
# The code is appended at the end of the code section; BASE 0x1000 is an example value for that offset.
# SYM RESUME=0xC8
# SYM REFUSE=0x6D0
# BUILT nreg IN nreg_code FILE stage4b.c BASE 0x1000 CPU ppc SHA256 d22bd37e4cc71110575ce32137a7c5213d1fcca05cc17dda54243690f6a3c423
	.text
check:
	lwz	4, 104(1)
	lwz	6, 32(4)
	cmplwi	6, 2			# room for the selector
	blt	refuse
	lwz	4, 56(1)		# the replaced instruction
	lhz	5, 0(4)			# selector
	cmplwi	5, 40
	bgt	refuse
	bl	here			# position-independent address of the table
here:
	mflr	7
	add	7, 7, 5
	lbz	7, table-here(7)	# the minimum size of this selector
	cmplw	6, 7
	blt	refuse
	b	RESUME
refuse:
	b	REFUSE
table:
	.byte	24, 16, 20, 20, 16, 20, 32, 8,  16, 16, 20, 8,  32, 20, 24, 28
	.byte	28, 20, 8,  24, 8,  8,  8,  8,  2,  2,  2,  2,  2,  2,  8,  8
	.byte	12, 20, 32, 12, 12, 16, 16, 24, 24
	.byte	0, 0, 0
