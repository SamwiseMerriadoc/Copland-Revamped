# windows_dead_stack_windows (FBB-11): windows left on a quitting program's stack are skipped.
#
# File changed:  :System Libraries:Windows:Windows (after the F-23 fix).
# Patched by:    apply_windows_dead_stack_windows() in ../stage4b.c; windows_dead_stub_append() builds the code.
#
# What was wrong: MacDraw Pro keeps a DialogRecord on its 68K stack and quits with it linked. The native
# ExitToShell path reuses that stack before the Window Manager cleans up, so the window routines read (and one
# writes) native stack frames.
#
# What this code does: six places each branch to a 12-word stub. The stub does the replaced work, loads the
# window's port from its WindowData, and treats the window as gone when the port lies in [low, high).
# 68kExceptionVectors sets low/high to the quitting program's task stack; while they are zero nothing changes.
# low and high are two new data words at TOC+0x8E90 and TOC+0x8E94.
#
# BASE is an example value (the end of the code section). The first instruction of each stub is the one D11E4
# instruction the patcher replaced with the branch, carried out here; the rest is ours.

	.set	rTOC, 2
	.set	WD_PORT, 8
	.set	LOW, 0x8E90
	.set	HIGH, 0x8E94

	# go to \dead if low <= port < high, else to \live
	.macro	RANGE_TEST port, tmp, dead, live
	addis	\tmp, rTOC, 1
	lwz	\tmp, LOW - 0x10000(\tmp)
	cmplw	\port, \tmp
	blt	1f
	addis	\tmp, rTOC, 1
	lwz	\tmp, HIGH - 0x10000(\tmp)
	cmplw	\port, \tmp
	bge	1f
	b	\dead
1:	b	\live
	.endm

# BUILT window_stubs IN windows_dead_stub_append FILE stage4b.c BASE 0x20000 CPU ppc SHA256 746864b1d2c8bf53a2a4983091de3dd190cc69adbc3abc60fd709417fe2e32af
# SYM dead1=0xA44
# SYM live1=0x9FC
# SYM dead2=0x36FC
# SYM live2=0x36B0
# SYM dead3=0x31E4
# SYM live3=0x31BC
# SYM dead4=0x5A04
# SYM live4=0x59E8
# SYM live5=0x59FC
# SYM dead6=0x594C
# SYM live6=0x595C
	.text
# TerminateAction (from code+0x9F8)
	lwz	9, 56(1)		# the replaced instruction
	lwz	10, WD_PORT(9)
	RANGE_TEST 10, 11, dead1, live1
# ShowHideLayer, hide loop (from code+0x36AC)
	lwz	3, 60(1)		# the replaced instruction
	lwz	12, WD_PORT(3)
	RANGE_TEST 12, 11, dead2, live2
# CalculateLayerAggregate (from code+0x31B4)
	lwz	6, 60(1)		# the replaced instruction
	lwz	7, WD_PORT(6)
	RANGE_TEST 7, 11, dead3, live3
# SET_NextWindowData, the next window (from code+0x59E0)
	lwz	10, 88(1)		# the replaced instruction
	lwz	11, WD_PORT(10)
	RANGE_TEST 11, 9, dead4, live4
# SET_NextWindowData, no next window (from code+0x59F4)
	lwz	3, 88(1)		# the replaced instruction
	lwz	4, WD_PORT(3)
	RANGE_TEST 4, 5, dead4, live5
# GET_NextWindowData (from code+0x5958)
	lwz	3, 88(1)		# the replaced instruction
	lwz	12, WD_PORT(3)
	RANGE_TEST 12, 11, dead6, live6
