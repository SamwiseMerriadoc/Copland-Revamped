# hfsfs_mapped_append (D2): a program can append to its own file while its code is mapped.
#
# File changed:  :System Libraries:HFSFileSystem (D11E4).
# Patched by:    apply_hfsfs_mapped_append() in ../stage4b.c; hfsfs_mapped_append_stubs() builds this code.
#
# What was wrong: the Code Fragment Manager maps a running program's data fork read-only, so a classic program
# could not append to its own file (ClarisWorks personalization).
#
# What this code does: a non-mapped open may now coexist with a mapped-file path, and every write or EOF change
# by any other path into the mapped range [0, EOF at mapping) is refused. Four stubs, four patch sites:
#   P1  code+0x0E10 (bl)  keep the flag store, then remember the fork's logical EOF in the mapped path
#   P2  code+0xB2D4 (b)   a mapped path does not conflict with a new non-mapped path
#   P3  code+0x91D4 (bl)  ConvertToAbsolute, then refuse a write starting inside a mapped range
#   P4  code+0xC0E4 (bl)  refuse an end-of-file below a mapped range
# A path's flag 0x20000000 at +0x2C marks a mapping; +0x64/+0x68 hold the remembered EOF. A fork's paths form a
# ring whose head is at +0x34 of the fork record (read from the instructions).
#
# BASE is an example value (the end of the grown code section).

	.set	FLAGS, 0x2C
	.set	MAPPED_HI, 0x2000		# bit 0x20000000, tested with andis.
	.set	MAP_EOF_HI, 0x64
	.set	MAP_EOF, 0x68
	.set	RING_HEAD, 0x34
	.set	wrPermErr_full, 0xF500FFCA	# the error value returned for a refused write

# BUILT hfsfs_mapped_append IN hfsfs_mapped_append_stubs FILE stage4b.c BASE 0x20000 CPU ppc SHA256 b97e9a4284ea15b359dd1ec050758250be03f878909922bfa02acefda5a485d5
# SYM priv_next=0xB3CC
# SYM priv_continue=0xB2D8
# SYM ConvertToAbsolute=0x1DEF0
	.text
# ---- P1: r5 = the path, +0x38 its fork record, whose +0x4C/+0x50 hold the logical EOF
p1:
	stw	6, FLAGS(5)		# the replaced instruction
	lwz	7, 0x38(5)
	lwz	0, 0x4C(7)
	stw	0, MAP_EOF_HI(5)
	lwz	0, 0x50(7)
	stw	0, MAP_EOF(5)
	blr

# ---- P2: in CheckPrivileges; 84(r1) the existing path, 136(r1) the request for the new one
p2:
	lwz	8, 84(1)		# the replaced instruction
	lwz	0, FLAGS(8)
	andis.	0, 0, MAPPED_HI
	beq	p2_check		# not a mapping: the normal privilege check
	lwz	11, 136(1)
	lwz	11, FLAGS(11)
	andis.	11, 11, MAPPED_HI
	bne	p2_check		# both are mappings: check as usual
	b	priv_next		# mapping against ordinary open: no conflict
p2_check:
	b	priv_continue

# ---- P3: own frame of 64 bytes around ConvertToAbsolute
p3:
	mflr	0
	stw	0, 8(1)
	stwu	1, -0x40(1)
	bl	ConvertToAbsolute
	cmpwi	3, 0
	bne	p3_out			# it failed: return its error
	# from StreamWrite's frame: the fork record, the absolute start position, the writing path
	lwz	11, 0x88(1)
	lwz	10, 0x98(1)
	addi	12, 11, RING_HEAD
	lwz	9, 0(12)
	lwz	8, 0x84(1)
p3_loop:
	cmplw	9, 12			# back at the head: no mapping covers the start
	beq	p3_out
	cmplw	9, 8			# a mapping never restricts its own path
	beq	p3_next
	lwz	0, FLAGS(9)
	andis.	0, 0, MAPPED_HI
	beq	p3_next
	lwz	0, MAP_EOF(9)
	cmplw	10, 0
	bge	p3_next			# the write starts past the mapped range
	li	3, -54			# low half of 0xF500FFCA
	addis	3, 3, -2815		# high half
	b	p3_out
p3_next:
	lwz	9, 0(9)
	b	p3_loop
p3_out:
	addi	1, 1, 0x40
	lwz	0, 8(1)
	mtlr	0
	blr

# ---- P4: r5 = the access test the replaced compare made; 112(r1) the new EOF, 60(r1) the writing path
p4:
	cmplwi	1, 5, 0			# the replaced instruction
	beqlr	1			# access already refused
	lwz	6, 112(1)
	lwz	7, 60(1)
	lwz	8, 0x38(7)
	addi	9, 8, RING_HEAD
	lwz	10, 0(9)
p4_loop:
	cmplw	10, 9
	beqlr				# no mapping above the new EOF: allowed
	cmplw	10, 7			# the path's own mapping does not count (a file compacting itself)
	beq	p4_next
	lwz	0, FLAGS(10)
	andis.	0, 0, MAPPED_HI
	beq	p4_next
	lwz	0, MAP_EOF(10)
	cmplw	6, 0
	bge	p4_next
	cmplw	1, 0, 0			# make cr1 "equal", so the caller refuses the change
	blr
p4_next:
	lwz	10, 0(10)
	b	p4_loop
