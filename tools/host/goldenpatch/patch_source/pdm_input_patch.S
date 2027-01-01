# pdm_input_patch: sound input for the Power Mac 7100 beside D11E4's sound plug-in.
#
# File changed:  "AwacsPlugIn", the fragment the sound family loads (Power Mac 7100 only).
# Patched by:    ch_pdm_input_patch() in ../pdm_input_patch.c. The code is built word by word, so there is no C array;
#                the block is compared with a hash of what that function's lines build.
#
# What was wrong: not recorded as a fault; D11E4's plug-in is kept as it is and given a call to our input routine.
# What this code does: the plug-in gets one WEAK import, AwacsPDMInput of the library of that name
# (source/copland/drivers/awacs_pdm_input.c), and three branches to this added code. Each piece does nothing but run
# the instruction it replaced when the import's slot is 0, so without the library the plug-in works as before. No
# instruction of the plug-in's output code is changed.
#
#   AwacsPDMInput(what, a, b, c, toc, result); what = 0 init, 1 before SetInfo, 2 after SetInfo.
#
# Registers and frame: SoundPlugInInit keeps the registry entry at r1+104; SoundPlugInSetInfo keeps selector, info
# and third argument at r1+88, +92, +96. Both saved the link register in their caller's frame, so a call of our own
# may use it, and r1+20 is their slot for r2 around calls. No frame of our own.
#
# Values known only when the patcher runs. The block uses these EXAMPLE values, as the hash does:
#   BASE 0x2000     the real base is the old end of the code section
#   SLOT = 0x100    TOC offset of the weak import's slot

	.set	rSP, 1
	.set	rTOC, 2
	.set	SLOT, 0x100

	# go to \missing when the library is not there
	.macro	IF_NO_LIBRARY missing
	lwz	12, SLOT(rTOC)		# the transition vector, or 0
	cmpwi	12, 0
	beq	\missing
	.endm

	# call through the transition vector in r12
	.macro	CALL_LIBRARY
	stw	rTOC, 20(rSP)
	lwz	0, 0(12)
	lwz	rTOC, 4(12)
	mtctr	0
	bctrl
	lwz	rTOC, 20(rSP)
	.endm

# BUILT hooks IN ch_pdm_input_patch FILE pdm_input_patch.c BASE 0x2000 CPU ppc SHA256 786c3003e1132ce46b6c46ce4cac37cc032788d773a6ae7a82a774fab30e8c58
# SYM after_init=0x0AA4
# SYM after_set_start=0x12C8
# SYM set_end_site=0x14D4
# SYM after_set_end=0x14D8
	.text
# ---- end of SoundPlugInInit, site 0x0AA0: AwacsPDMInput(0, entry)
init_end:
	IF_NO_LIBRARY init_done
	li	3, 0
	lwz	4, 104(rSP)		# the registry entry
	mr	7, rTOC
	CALL_LIBRARY
init_done:
	li	3, 0			# the replaced instruction
	b	after_init

# ---- start of SoundPlugInSetInfo, site 0x12C4: r = AwacsPDMInput(1, selector, info, third); r != 0 is returned
set_start:
	IF_NO_LIBRARY set_start_done
	li	3, 1
	lwz	4, 88(rSP)
	lwz	5, 92(rSP)
	lwz	6, 96(rSP)
	mr	7, rTOC
	CALL_LIBRARY
	cmpwi	3, 0
	bne	set_end_site		# to the end with r3; the hook there sees it too
set_start_done:
	lwz	3, 88(rSP)		# the replaced instruction
	b	after_set_start

# ---- its end, site 0x14D4: r3 = AwacsPDMInput(2, selector, info, third, toc, r3)
set_end:
	IF_NO_LIBRARY set_end_done
	mr	8, 3			# the result so far
	li	3, 2
	lwz	4, 88(rSP)
	lwz	5, 92(rSP)
	lwz	6, 96(rSP)
	mr	7, rTOC
	CALL_LIBRARY
set_end_done:
	addi	rSP, rSP, 64		# the replaced instruction
	b	after_set_end
