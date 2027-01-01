# b2s_Windows_F23a (F-23a): DefaultNudgeWindowHandler passed a ProcessInfoRec it had not filled in.
#
# File changed:  :System Libraries:Windows:Windows, code+0x12BB4..0x12BEB.
# Patched by:    b2s_op_12_patches[] in ../golden_b2s.c (56 bytes).
# Documented in: documentation/failures/F-23_windownudging-assert-cascade.md.
#
# What was wrong: GetProcessInformation returns paramErr unless processInfoLength is 0x3C, and the two pointers in
# the record are written through when they are not nil. None of the three was set, so the handler asserted on
# every nudge.
#
# What this code does: rewrites the window in the same space. The two byte flags are stored as one halfword, which
# makes room for the three record fields. All asserts stay. Words that are Apple's own instructions in a new place
# are left out here ("# MOVED").
# Offsets below count from code+0x12BB4 (BASE 0x0).

	.set	rSP, 1
	.set	FLAGS, 0x38			# two byte flags
	.set	INFO, 0x48			# ProcessInfoRec
	.set	INFO_NAME, INFO + 0x04		# processName
	.set	INFO_APPSPEC, INFO + 0x38	# processAppSpec
	.set	INFO_SIZE, 0x3C
	.set	OSERR, 0x44

# SYM GetCurrentProcess=0xE6AC
# TABLE b2s_op_12_patches IN - FILE golden_b2s.c BASE 0x0 CPU ppc WORDS 0 1
	.text
	li	0, 1
	sth	0, FLAGS(rSP)		# the flags 0 and 1, in one store
	li	0, INFO_SIZE
	stw	0, INFO(rSP)		# processInfoLength
	li	0, 0
	stw	0, INFO_NAME(rSP)	# no name wanted
	stw	0, INFO_APPSPEC(rSP)	# no file wanted
	# Apple's setting up of the argument, moved here from offset 0x10
# MOVED 1 FROM 0x10
	bl	GetCurrentProcess	# glue at code+0x21260; new displacement
	# Apple's TOC reload and store of the result, moved here from offsets 0x18 and 0x1C
# MOVED 2 FROM 0x18
	cmpwi	3, 0
	beq	.+0x38			# no error: on to GetProcessInformation (code+0x12C1C)
	addi	5, 2, 0x5D10		# the r5 that the following line-680 assert needs
