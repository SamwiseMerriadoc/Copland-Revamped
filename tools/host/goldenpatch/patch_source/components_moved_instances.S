# components_moved_instances (F-75, gray screen at the start): no stale instance table pointers.
#
# File changed:  :System Libraries:Components (after components_moved_table), in place, same length.
# Patched by:    apply_components_moved_instances() in ../stage4b.c, table cmi_words[].
#
# What was wrong: the instance table (0x20-byte records) grows by allocating a new block and freeing the old one.
# Functions kept an instance pointer in their frame while code that may register components ran.
# What the code does: PowerPCCallComponent and _DelegateComponentCall take the component's A5 (instance+12) before
# the call into a free frame slot and restore A5 by that copy. _CloseComponent derives the instance again from its
# ID (_ValidComponentInstance, a leaf) after the calls; nil = the close routine closed it: nothing is changed.
#
# Apple's words are not written here: "# GAP n" = n words left as they are, "# MOVED n [FROM 0x..]" = n of Apple's
# instructions that the table puts at this place (FROM = their old offset; none = a branch with a new distance).

	.set	rSP, 1
	.set	rTOC, 2

# TABLE cmi_words IN - FILE stage4b.c BASE 0xEC CPU ppc
	.text
	# PowerPCCallComponent: copy the A5 value before the call
	lwz	9,12(6)
	stw	9,92(rSP)

# TABLE cmi_words IN - FILE stage4b.c BASE 0x144 CPU ppc
	.text
	# after the call: use the copy, not the instance
	lwz	5,92(rSP)
	nop

# TABLE cmi_words IN - FILE stage4b.c BASE 0x298 CPU ppc
	.text
	# _DelegateComponentCall: the same two steps
	lwz	9,12(6)
	stw	9,64(rSP)

# TABLE cmi_words IN - FILE stage4b.c BASE 0x2F0 CPU ppc
	.text
	# after the call: use the copy
	lwz	5,64(rSP)
	nop

# TABLE cmi_words IN - FILE stage4b.c BASE 0x7028 CPU ppc
# SYM _ValidComponentInstance=0x40A4
	.text
	# _CloseComponent: look the instance up again by its ID
	lwz	3,104(rSP)
	bl	_ValidComponentInstance
	cmpwi	3,0
	beq	closed
	# one instance fewer (Apple's words for the count)
# MOVED 4 FROM 0x7034
# GAP 1
	# free the record: clear its first word
	stw	9,0(3)
	# give the slot a new generation: the low 7 bits of byte 5 go up, skipping 0; bit 7 is set
	lbz	4,5(3)
	addi	4,4,1
	clrlwi.	4,4,25
	bne	mark
	li	4,1
mark:
	ori	4,4,0x80
	stb	4,5(3)
	b	closed
	# the old copy of this code is gone
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
closed:
