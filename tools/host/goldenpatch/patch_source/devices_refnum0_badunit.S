# devices_refnum0_badunit (F-27): Read, Write, Control and Status with ioRefNum 0 return badUnitErr (-21).
#
# File changed:  :System Libraries:Devices (D11E4), the common I/O routine (Io_Common).
# Patched by:    apply_devices_refnum0_badunit() in ../stage4b.c, which holds these bytes as devices_new[].
#
# What was wrong: a call with ioRefNum 0 did not fail with badUnitErr as the classic Device Manager does.
#
# What this code does: 10 words rewritten in place at code+0x69C4. It loads -21 as the result, and only when
# ioRefNum is not 0 makes the lookup call that the original made. Same size.
#
# The meanings below are read from the instructions: r3 is the parameter block and r4 the trap word on entry,
# 6 and 24 are the block's ioTrap and ioRefNum fields, 120(r1) and 56(r1) belong to Apple's frame. The name of
# the routine the block calls (code+0x5734) is not recorded.
# Those four words (block offsets 20..35: load the block pointer, set the second argument, the call, store the
# result) are kept from D11E4, only moved, so they are described here and not written out.

	.set	rBlock, 3
	.set	rResult, 3
	.set	rTrap, 4
	.set	rRefNum, 0

	.set	PB_IOTRAP, 6
	.set	PB_IOREFNUM, 24
	.set	badUnitErr, -21

# ARRAY devices_new IN - FILE stage4b.c BASE 0x69C4 CPU ppc PART 0 20
# SYM have_result=0x69E4
	.text
	sth	rTrap, PB_IOTRAP(rBlock)
	# read ioRefNum before r3 is reused for the result
	lha	rRefNum, PB_IOREFNUM(rBlock)
	li	rResult, badUnitErr
	cmpwi	rRefNum, 0
	# refNum 0 names no driver: keep -21 and skip the lookup
	beq	have_result

# kept from D11E4 (moved to code+0x69D8..0x69E7, not written here): the lookup call with its two arguments,
# then the store of the result. have_result is the store.

# ARRAY devices_new IN - FILE stage4b.c BASE 0x69E8 CPU ppc PART 36 4
	.text
	# set cr0 from the result for Apple's code that follows
	cmpwi	rResult, 0
