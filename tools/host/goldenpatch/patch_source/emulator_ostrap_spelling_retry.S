# emulator_ostrap_spelling_retry (FBB-23): accept the other spellings of GetTrapAddress and SetTrapAddress.
#
# File changed:  :System Libraries:68kEnvironment:Emulator (D11E4; on the beige G3 after the F-20 pre-patch).
# Patched by:    emulator_spelling_fork() in ../stage4b.c, which holds this routine as spell_routine[].
#
# What was wrong: the library's Mixed Mode records list only some spellings of the two traps. For any other
# the search failed with Mixed Mode error 28, which is fatal. System 7.5.5 accepts those spellings.
#
# What this code does: appended at code+0x13E0 and reached by a branch at code+0x116C (formerly the way to the
# fatal error, code+0xF68). For an OS call it maps the trap word to the listed spelling that System 7.5.5
# treats the same and searches the record once more. Anything still unknown ends in the same error.
#
# Registers, set up by the library's own code (read from the instructions and the words stage4b.c checks):
# r7 the routine record, r6 the trap word asked for, r8 68K D0. r7+7 selectorInfo, r7+8 entry count - 1,
# entries of 20 bytes whose selector words start at r7+26. On success r5 and cr5 are left as the library's
# search leaves them and control returns to code+0xE4C.

	.set	rCount, 3
	.set	rTmp, 4
	.set	rEntry, 5
	.set	rTrap, 6
	.set	rRecord, 7
	.set	rD0, 8
	.set	rSpelling, 27

	.set	REC_SELECTOR_INFO, 7
	.set	REC_LAST_INDEX, 8
	.set	ENTRY_SIZE, 20
	.set	OS_CALL, 0x8B
	.set	TRAP_GROUP_MASK, 0xF6FE		# ignores bits 0x0800, 0x0100 and 0x0001
	.set	TRAP_GROUP_A446, 0xA446
	.set	OS_SET_SPELLING, -23993		# 0xA247
	.set	TOOL_GET_SPELLING, -22714	# 0xA746
	.set	OS_GET_SPELLING, -23738		# 0xA346

# ARRAY spell_routine IN - FILE stage4b.c BASE 0x13E0 CPU ppc
# SYM fatal_error=0xF68
# SYM search_done=0xE4C
	.text
	# only this kind of record is repaired
	lbz	rTmp, REC_SELECTOR_INFO(rRecord)
	cmplwi	4, rTmp, OS_CALL
	bne	4, fatal_error

	# default mapping: toggle bit 0x0100, which drops it from an unlisted spelling
	andi.	rTmp, rTrap, TRAP_GROUP_MASK
	xori	rSpelling, rTrap, 0x0100
	cmplwi	4, rTmp, TRAP_GROUP_A446
	bne	4, search

	# the A546-style forms: odd trap word = set, even = get
	andi.	rTmp, rTrap, 1
	li	rSpelling, OS_SET_SPELLING
	bne	search
	# get: bit 11 of the trap number in D0 says whether it is a Toolbox trap
	li	rSpelling, TOOL_GET_SPELLING
	rlwinm.	rTmp, rD0, 0, 20, 20
	bne	search
	li	rSpelling, OS_GET_SPELLING

search:
	lhz	rCount, REC_LAST_INDEX(rRecord)
	addi	rCount, rCount, 1
	mtctr	rCount
	addi	rEntry, rRecord, 6
1:	lwzu	rTmp, ENTRY_SIZE(rEntry)
	cmpw	4, rTmp, rSpelling
	bdnzf	4*cr4+eq, 1b
	# back from the selector word to the entry pointer the library expects
	addi	rEntry, rEntry, -16
	bne	4, fatal_error
	lbz	rTmp, 5(rEntry)
	cmplwi	5, rTmp, 1
	b	search_done
