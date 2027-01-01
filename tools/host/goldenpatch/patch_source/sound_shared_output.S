# sound_shared_output (F-62, shared sound output): one program quitting no longer takes the others down.
#
# File changed:  :System Libraries:SoundBundle, fragment "Sound" (after sound_component_volume).
# Patched by:    apply_sound_shared_output() in ../stage4b.c, table shared_init_words[].  The same operation also
#                sets a termination routine and changes five words of the 'nift' mixer resource (shared_mixer_words[]).
#
# What was wrong: all programs share one open sound output, but it belonged to the program that used it first;
# when that one quit, the others crashed.
# What the code does:
#   - INIT_Sound goes on only in the first process (SystemProcess, which never quits); it then calls preload.
#   - preload (it replaces the body of TryRomBeep) opens every 'sift' and 'sdec' converter once and keeps them,
#     then opens one silent sampledSynth channel that it keeps too. TryRomBeep now returns 0.
#   - __MakeSoundComponentChain no longer calls CurResFile or UseResFile.
#   - save_registers takes the place of SetStatusRegister and its traceback table (0xC3A8..0xC418), which nothing
#     calls. It calls a program's routine and restores all its 68K registers (mask -1: 17 longs) with the
#     MixedMode of the calling instance. Seven CallUniversalProc calls go through it.
# DEVIATION from D11E4.
#
# preload frame (96 bytes): ComponentDescription at 56(r1), last component at 76(r1), channel pointer at 80(r1).
# save_registers frame (144 bytes): the call's arguments at 56(r1), 68K registers at 72(r1), result at 140(r1).
#
# Apple's words are not written here: "# GAP n" = n words left as they are, "# MOVED n [FROM 0x..]" = n of Apple's
# instructions that the table puts at this place (FROM = their old offset; none = a branch with a new distance).

	.set	rSP, 1
	.set	rTOC, 2

# TABLE shared_init_words IN - FILE stage4b.c BASE 0x365C CPU ppc
# SYM save_registers=0xC3A8
	.text
	# CloseCompletionCommon
	bl	save_registers

# TABLE shared_init_words IN - FILE stage4b.c BASE 0x5ECC CPU ppc
	.text
	# no CurResFile
	nop
	nop

# TABLE shared_init_words IN - FILE stage4b.c BASE 0x6304 CPU ppc
	.text
	# no UseResFile
	nop
	nop

# TABLE shared_init_words IN - FILE stage4b.c BASE 0x634C CPU ppc
	.text
	# no UseResFile
	nop
	nop

# TABLE shared_init_words IN - FILE stage4b.c BASE 0x7CC0 CPU ppc
# SYM save_registers=0xC3A8
	.text
	# ProcessCmd, callBackCmd
	bl	save_registers

# TABLE shared_init_words IN - FILE stage4b.c BASE 0xB4B0 CPU ppc
# SYM save_registers=0xC3A8
	.text
	# DoubleBufferComplete
	bl	save_registers

# TABLE shared_init_words IN - FILE stage4b.c BASE 0xB684 CPU ppc
# SYM save_registers=0xC3A8
	.text
	# NextDoubleBuffer, two calls
	bl	save_registers
# GAP 10
	bl	save_registers

# TABLE shared_init_words IN - FILE stage4b.c BASE 0xB7A8 CPU ppc
# SYM save_registers=0xC3A8
	.text
	# NextDoubleBuffer, two more
	bl	save_registers
# GAP 10
	bl	save_registers

# TABLE shared_init_words IN - FILE stage4b.c BASE 0xC180 CPU ppc
# SYM SndNewChannel=0x3CAC
# SYM FindNextComponent=0x1C888
# SYM OpenComponent=0x1D1B8
	.text
	# TryRomBeep is still a routine that returns 0 (__SysBeep calls it twice)
	li	3,0
	blr
preload:
	# make a frame (two of Apple's words save LR)
# MOVED 2 FROM 0xC180
	stwu	rSP,-96(rSP)
	# clear subtype, manufacturer, flags and mask
	li	0,0
	stw	0,60(rSP)
	stw	0,64(rSP)
	stw	0,68(rSP)
	stw	0,72(rSP)
	# component type 'sift'
	lis	3,0x7369
	ori	3,3,0x6674
# MOVED 1 FROM 0xC194
each_type:
	# from the first component of the type: last = 0
	li	3,0
	stw	3,76(rSP)
each_component:
	# FindNextComponent(last, &description)
	lwz	3,76(rSP)
# MOVED 1 FROM 0xC3BC
	bl	FindNextComponent
	lwz	rTOC,20(rSP)
	stw	3,76(rSP)
	# none left
	cmpwi	3,0
	beq	type_done
	# OpenComponent, kept open on purpose
	bl	OpenComponent
	lwz	rTOC,20(rSP)
	b	each_component
type_done:
	# after 'sift' do the same with 'sdec'; after 'sdec' go on
	lwz	3,56(rSP)
	lis	4,0x7364
	ori	4,4,0x6563
	stw	4,56(rSP)
	cmpw	3,4
	bne	each_type
	# SndNewChannel(&chan, sampledSynth, 0, 0): a channel that stays
	li	0,0
	stw	0,80(rSP)
	addi	3,rSP,80
	li	4,5
	li	5,0
	li	6,0
	bl	SndNewChannel
	# return (Apple's epilogue words)
	nop
	addi	rSP,rSP,96
# MOVED 3 FROM 0xC3E8

# TABLE shared_init_words IN - FILE stage4b.c BASE 0xC3B0 CPU ppc
# SYM SetEmulatorRegisterMultiple=0x1D338
# SYM GetEmulatorRegisterMultiple=0x1D368
	.text
	# save_registers: the first two words (save LR) are already there.  Keep the TOC the caller reloads.
	stw	rTOC,20(rSP)
	stwu	rSP,-144(rSP)
	# keep procedure, procInfo and arguments
# MOVED 1 FROM 0xC194
	stw	4,60(rSP)
	stw	5,64(rSP)
	stw	6,68(rSP)
	# read all 68K registers of this instance
	li	3,-1
	addi	4,rSP,72
	bl	GetEmulatorRegisterMultiple
	lwz	rTOC,20(rSP)
	# call the routine (CallUniversalProc) and keep its result
	lwz	3,56(rSP)
	lwz	4,60(rSP)
	lwz	5,64(rSP)
	lwz	6,68(rSP)
# MOVED 1
	lwz	rTOC,20(rSP)
	stw	3,140(rSP)
	# put the registers back
	li	3,-1
	addi	4,rSP,72
	bl	SetEmulatorRegisterMultiple
	lwz	rTOC,20(rSP)
	# return the result
	lwz	3,140(rSP)
	addi	rSP,rSP,144
# MOVED 3 FROM 0xC3E8

# TABLE shared_init_words IN - FILE stage4b.c BASE 0xF0A0 CPU ppc
# SYM init_return=0xF260
	.text
	# INIT_Sound: a later process returns at once
	bne	init_return

# TABLE shared_init_words IN - FILE stage4b.c BASE 0xF220 CPU ppc
# SYM preload=0xC188
	.text
	# RegisterComponent: register for everyone (global = 1)
	li	5,1
# GAP 14
	# after InitSoundMgr: run preload
	bl	preload
