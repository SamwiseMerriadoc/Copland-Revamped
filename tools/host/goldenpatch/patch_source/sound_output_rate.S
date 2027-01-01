# sound_output_rate (44.1 kHz output): setting the output rate reaches the chip and the mixer.
#
# File changed:  :System Libraries:SoundBundle, fragment "Sound", appended to its code section. The patcher turns
#                the word at code+0xE5B8 (SetInfo, case 'srat') into a branch to set_rate and the word at
#                code+0xE750 (SetInfo's default case) into a branch to guard_source. It also swaps two blocks of
#                OpenOutputDevice (Apple's instructions, not written here).
# Built by:      sb_rate_code() and sb_guard_code() in ../stage4b.c.
#
# What was wrong: the component only stored the rate; neither the mixer nor the chip heard of it.
# What the code does: set_rate asks the chip first, with SoundFamilySetOutputInfo('crat', rate). Only the project's
# plug-in knows 'crat'. Taken: the rate is stored and the mixer, if there is one, gets 'srat'. Refused and 44100:
# the old rate stays, result -225, no debugger message. Refused, any other rate: D11E4's code, unchanged.
# guard_source answers -205 for a selector SetInfo does not know with source 0, where there may be no mixer.
# DEVIATION from D11E4.
#
# Stack (SetInfo's frame): 116(r1) the rate, 104(r1) the component's storage, 108(r1) the source, 56(r1) result.

	.set	rSP, 1
	.set	rTOC, 2
	.set	RESULT, 56
	.set	STORAGE, 104
	.set	SOURCE, 108
	.set	RATE, 116
	.set	STORED_RATE, 60			# storage+56+4
	.set	DESC_RATE, 32			# storage+20+12
	.set	MIXER, 12

# BUILT set_rate IN sb_rate_code FILE stage4b.c BASE 0x1D470 CPU ppc SHA256 e2d3f8a4d8cb9d13a16cfb3e2219f6d6c1ebda6b69645318da19dfcea41e254e
# SYM SoundFamilySetOutputInfo=0x1D454
# SYM pass_to_mixer=0xE754
# SYM rate_case=0xE5BC
# SYM set_done=0xE774
# SYM set_error=0xE790
	.text
set_rate:
	lis	3, 0x6372			# 'crat'
	ori	3, 3, 0x6174
	lwz	4, RATE(rSP)
	bl	SoundFamilySetOutputInfo
	lwz	rTOC, 20(rSP)
	cmpwi	3, 0
	bne	refused
	# taken: store the rate and put it into the output description
	lwz	4, RATE(rSP)
	lwz	12, STORAGE(rSP)
	stw	4, STORED_RATE(12)
	stw	4, DESC_RATE(12)
	# tell the mixer, which updates each playing sound and the sound clock
	lwz	3, MIXER(12)
	cmpwi	3, 0
	beq	no_mixer
	b	pass_to_mixer
no_mixer:
	stw	3, RESULT(rSP)			# r3 = 0 = noErr
	b	set_done
refused:
	lwz	4, RATE(rSP)
	lis	5, 0xAC44			# 44100 Hz as a Fixed number
	cmpw	4, 5
	beq	bad_rate
	lwz	11, RATE(rSP)			# the replaced instruction
	b	rate_case			# D11E4's own handling
bad_rate:
	li	3, -225				# siInvalidSampleRate
	stw	3, RESULT(rSP)
	b	set_error

# BUILT guard_source IN sb_guard_code FILE stage4b.c BASE 0x1D4D8 CPU ppc SHA256 34b69887e6c62f0bd74c57c31ceacc0b4ea5c3510dca5bd21369ed1e7742559a
# SYM pass_to_mixer=0xE754
# SYM store_result=0xE76C
	.text
guard_source:
	lwz	3, SOURCE(rSP)
	cmpwi	3, 0
	beq	no_source
	lwz	12, STORAGE(rSP)		# the replaced instruction
	b	pass_to_mixer
no_source:
	li	3, -205				# badChannel, as the mixer's GetInfo answers
	b	store_result
