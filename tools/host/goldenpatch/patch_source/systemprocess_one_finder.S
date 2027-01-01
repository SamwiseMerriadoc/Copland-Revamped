# systemprocess_one_finder (F-55): only one Finder is started.
#
# File changed:  :System Libraries:SystemProcess (PEF, D11E4), function LaunchFinderApp (code+0xF8).
# Patched by:    systemprocess_one_finder_fork() in ../stage4b.c, which holds these words as sp_words[].
#
# What was wrong: a program that ends before the Finder has installed itself makes the program list ask
# SystemProcess for a Finder ('sys ' 'fndr'); LaunchFinderApp started a second one without looking.
#
# What this code does: it keeps the process serial number (PSN) of the last successful launch, and LaunchFinderApp
# returns noErr without launching while GetProcessInformation (a new import from Processes) still knows that
# process. A Finder that has ended is launched again.
#
# The code is 48 words appended at code+0x918 (the old end of the code section), in two parts:
#   check_finder   reached by a branch at code+0x0F8, which replaces "mflr r0"
#   keep_psn       reached by a branch at code+0x29C, which replaces "sth r3,128(r1)"
# The patcher writes those two branches itself; they are not part of the array.
#
# Data: the new import's slot is data+1428 and 8 new zero bytes at data+1432 hold the PSN (0,0 = none yet).
# The TOC register r2 points at data+0x54.
#
# Registers: r0, r11, r12 scratch; r3 result; r3..r6 are LaunchFinderApp's arguments, saved around the call.
# Stack frame of check_finder (144 bytes): ProcessInfoRec at 56(r1), 60 bytes; r3..r6 at 120..132(r1).
# keep_psn runs in LaunchFinderApp's own frame: the launch result is stored at 128(r1) and the launch parameter
# block is at 244(r1).

	.set	rSP, 1
	.set	rTOC, 2

	.set	TOC_BASE, 0x54				# r2 = data + this
	.set	tocGetProcessInfo, 1428 - TOC_BASE	# the import's slot: pointer to its transition vector
	.set	tocFinderPSN, 1432 - TOC_BASE		# highLongOfPSN; lowLongOfPSN follows

	.set	SAVE_LR, 8				# in the caller's frame
	.set	SAVE_TOC, 20
	.set	FRAME, 144
	.set	INFO, 56				# ProcessInfoRec
	.set	INFO_SIZE, 60
	.set	INFO_NAME, INFO + 4			# processName
	.set	INFO_APPSPEC, INFO + 56			# processAppSpec
	.set	SAVE_ARGS, 120

	.set	LAUNCH_RESULT, 128			# LaunchFinderApp's frame
	.set	LAUNCH_BLOCK, 244
	.set	LAUNCH_PSN, LAUNCH_BLOCK + 20		# launchProcessSN

# ARRAY sp_words IN - FILE stage4b.c BASE 0x918 CPU ppc
	.text

# ---- entry from code+0xF8
check_finder:
	# no launch remembered: go straight on with the launch
	lwz	11, tocFinderPSN(rTOC)
	lwz	12, tocFinderPSN+4(rTOC)
	or.	0, 11, 12
	beq	do_launch

	# make a frame and keep LaunchFinderApp's arguments
	mflr	0
	stw	0, SAVE_LR(rSP)
	stwu	rSP, -FRAME(rSP)
	stw	3, SAVE_ARGS(rSP)
	stw	4, SAVE_ARGS+4(rSP)
	stw	5, SAVE_ARGS+8(rSP)
	stw	6, SAVE_ARGS+12(rSP)

	# a ProcessInfoRec that asks for neither the name nor the file
	li	0, 0
	li	12, INFO_SIZE
	stw	12, INFO(rSP)
	stw	0, INFO_NAME(rSP)
	stw	0, INFO_APPSPEC(rSP)

	# GetProcessInformation(&savedPSN, &info), a call through the transition vector
	addi	3, rTOC, tocFinderPSN
	addi	4, rSP, INFO
	lwz	12, tocGetProcessInfo(rTOC)
	stw	rTOC, SAVE_TOC(rSP)
	lwz	0, 0(12)
	lwz	rTOC, 4(12)
	mtctr	0
	bctrl
	lwz	rTOC, SAVE_TOC(rSP)

	# cr0 = the OSErr; it stays valid over the restore below
	extsh.	0, 3
	lwz	3, SAVE_ARGS(rSP)
	lwz	4, SAVE_ARGS+4(rSP)
	lwz	5, SAVE_ARGS+8(rSP)
	lwz	6, SAVE_ARGS+12(rSP)
	addi	rSP, rSP, FRAME
	lwz	0, SAVE_LR(rSP)
	mtlr	0
	bne	do_launch		# the process is gone

	# that Finder is still there: return noErr to LaunchFinderApp's caller
	li	3, 0
	blr

do_launch:
	mflr	0			# the replaced instruction
	.long	0x00000000		# filled in by the patcher: b code+0xFC

# ---- entry from code+0x29C, after LaunchApplication; r3 = its result
keep_psn:
	sth	3, LAUNCH_RESULT(rSP)	# the replaced instruction
	extsh.	0, 3
	bne	keep_done		# the launch failed: remember nothing
	lwz	11, LAUNCH_PSN(rSP)
	lwz	12, LAUNCH_PSN+4(rSP)
	stw	11, tocFinderPSN(rTOC)
	stw	12, tocFinderPSN+4(rTOC)
keep_done:
	.long	0x00000000		# filled in by the patcher: b code+0x2A0

	# the last two words of the array are padding
	nop
	nop
