# sound_component_volume: the main volume and the mute reach the sound chip.
#
# File changed:  :System Libraries:SoundBundle, fragment "Sound", appended to its code section (at code+0x1D3C4).
#                The patcher turns five old words into branches (code+0xE33C, 0xE340, 0xE3C4, 0xE73C; and the
#                conditional branch at 0xE49C is aimed anew).
# Built by:      sound_component_volume_fork() in ../stage4b.c (sb_selector, sb_glue).
#
# What was wrong: the output device component kept 'hvol' in its own storage and dropped 'hmut', so neither
# reached the chip and the value was gone when the component closed.
# What the code does: __SoundComponentGetInfo reads both with SoundFamilyGetOutputInfo, __SoundComponentSetInfo
# passes them to SoundFamilySetOutputInfo ('hvol' is still kept at storage+0x38). Both calls are new imports from
# SoundFPI (the project's library). Their results are not passed on. DEVIATION from D11E4.
#
# Stack (the component routine's frame): 116(r1) the info pointer or value, 104(r1) the component's storage,
# 64(r1) free in __SoundComponentGetInfo's frame.
# Example values in this listing: the two import slots are TOC+0x10000 and TOC+0x10004. Their real places are set
# by the patcher; they are more than 32 KB from the TOC base, hence two instructions to load one.

	.set	rSP, 1
	.set	rTOC, 2
	.set	INFO, 116
	.set	STORAGE, 104
	.set	SCRATCH, 64

	.macro	SELECTOR value
	lis	3, \value >> 16
	ori	3, 3, \value & 0xFFFF
	.endm
	# call an import through its transition vector; the caller reloads r2
	.macro	GLUE slot
	addis	12, rTOC, 1
	lwz	12, \slot(12)
	stw	rTOC, 20(rSP)
	lwz	0, 0(12)
	lwz	rTOC, 4(12)
	mtctr	0
	bctr
	.endm

# BUILT sound_volume IN sound_component_volume_fork FILE stage4b.c BASE 0x1D3C4 CPU ppc SHA256 84e05b69f57efa9f98601cbe83dea874aa52d1473b36c0e68b003ce3602b9db1
# SYM get_done=0xE3F8
# SYM set_done=0xE774
	.text
read_volume:
	SELECTOR 0x68766F6C			# 'hvol' into *info
	lwz	4, INFO(rSP)
	bl	get_glue
	lwz	rTOC, 20(rSP)
	b	get_done
read_mute:
	SELECTOR 0x686D7574			# 'hmut': read a long, give back a short
	addi	4, rSP, SCRATCH
	bl	get_glue
	lwz	rTOC, 20(rSP)
	lwz	3, SCRATCH(rSP)
	lwz	4, INFO(rSP)
	sth	3, 0(4)
	b	get_done
set_volume:
	# keep the value in the storage as D11E4 did, then set it
	lwz	4, INFO(rSP)
	lwz	11, STORAGE(rSP)
	stw	4, 56(11)
	SELECTOR 0x68766F6C
	bl	set_glue
	lwz	rTOC, 20(rSP)
	b	set_done
set_mute:
	SELECTOR 0x686D7574
	lwz	4, INFO(rSP)
	bl	set_glue
	lwz	rTOC, 20(rSP)
	b	set_done
get_glue:
	GLUE	0				# SoundFamilyGetOutputInfo
set_glue:
	GLUE	4				# SoundFamilySetOutputInfo
