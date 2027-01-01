# sound_input_install: the Sound Manager's recording calls go to the project's library "SoundInput".
#
# File changed:  :System Libraries:SoundBundle, fragment "Sound", appended to its code section. Each of 22 SPB/Snd
#                input routines starts with "li r11,4+4*i; li r0,err; b shell" (sb_input_shell[] in ../stage4b.c),
#                and the "bl InitSoundMgr" of INIT_Sound (code+0xF258) becomes "bl announce".
# Built by:      sb_input_code() and sb_announce_code() in ../stage4b.c.
#
# What the code does: the library is a weak import, a table "SoundInputTable" of a count and transition vectors.
# shell: with the library, call entry r11 of the table with the caller's arguments. Without it, answer r0, except
# that SPBVersion still stores the version through r3 and SPBVersionTrap still returns it.
# announce: run InitSoundMgr, then call the library's SoundInputAnnounce (entry 22) if the table has it.
#
# Example values in this listing: the import slot is TOC+0x10008; the code starts at 0x1D4F4.

	.set	rSP, 1
	.set	rTOC, 2
	.set	SLOT_HI, 1
	.set	SLOT_LO, 8
	.set	VERSION, 0x01048000
	.set	OFF_SPBVersion, 72		# 4 + 4 * 17
	.set	OFF_SPBVersionTrap, 76		# 4 + 4 * 18
	.set	ANNOUNCE, 22
	.set	OFF_Announce, 4 + 4 * ANNOUNCE

# BUILT shell IN sb_input_code FILE stage4b.c BASE 0x1D4F4 CPU ppc SHA256 857665e83fc16fa029febce09d80dd47e2839c679c68e45300482eab8603ed94
	.text
shell:
	addis	12, rTOC, SLOT_HI		# the table, nil without the library
	lwz	12, SLOT_LO(12)
	cmpwi	12, 0
	beq	no_library
	lwzx	12, 12, 11			# the transition vector at table + r11
	mflr	0
	stw	0, 8(rSP)
	stwu	rSP, -64(rSP)
	stw	rTOC, 20(rSP)
	lwz	0, 0(12)
	mtctr	0
	lwz	rTOC, 4(12)
	bctrl
	lwz	rTOC, 20(rSP)
	addi	rSP, rSP, 64
	lwz	0, 8(rSP)
	mtlr	0
	blr
no_library:
	cmpwi	11, OFF_SPBVersion
	beq	version_through_r3
	cmpwi	11, OFF_SPBVersionTrap
	beq	version_returned
	mr	3, 0				# the routine's own error
	blr
version_through_r3:
	lis	12, VERSION >> 16
	ori	12, 12, VERSION & 0xFFFF
	stw	12, 0(3)
	blr
version_returned:
	lis	3, VERSION >> 16
	ori	3, 3, VERSION & 0xFFFF
	blr

# BUILT announce IN sb_announce_code FILE stage4b.c BASE 0x1D570 CPU ppc SHA256 21f4ac18826f868a3624492d1e4c9a3476f034341186eaadec7f10f36d84a8b2
# SYM InitSoundMgr=0x88BC
	.text
announce:
	mflr	0
	stw	0, 8(rSP)
	stwu	rSP, -64(rSP)
	bl	InitSoundMgr			# what the replaced call did
	addis	12, rTOC, SLOT_HI
	lwz	12, SLOT_LO(12)
	cmpwi	12, 0
	beq	done
	lwz	0, 0(12)			# the table's count
	cmplwi	0, ANNOUNCE + 1
	blt	done				# an older library without the entry
	lwz	12, OFF_Announce(12)
	stw	rTOC, 20(rSP)
	lwz	0, 0(12)
	mtctr	0
	lwz	rTOC, 4(12)
	bctrl
	lwz	rTOC, 20(rSP)
done:
	addi	rSP, rSP, 64
	lwz	0, 8(rSP)
	mtlr	0
	blr
