# fscommon_mapped_eof_growth (FBB-20, part 1): reading a mapped file no longer makes it longer.
#
# File changed:  :System Libraries:FSCommon (D11E4 plus fscommon_trash_closed_buffers), DoBackingRead.
# Patched by:    fscommon_eof_growth_fork() in ../stage4b.c, which holds these bytes as eofgrow_new[].
#
# What was wrong: a page-in raised the file's logical end-of-file when a flag test on the request passed.
#
# What this code does: 9 words rewritten in place at code+0xA600. The end-of-file is raised on a page-in only
# for a scratch (virtual memory) backing object. Both tests branch to code+0xA690, past the raise.
# Two of the 9 words are kept from D11E4, only moved, and are not written here: the load of the record
# pointer from the frame (block offset 0) and the load of the request pointer (block offset 20).
#
# Which field is which is read from the instructions only; the names of the two flag words and their bits are
# not recorded.

	.set	rRequest, 5
	.set	rFlags, 6
	.set	rObject, 8
	.set	rTmp, 9

# kept from D11E4 (moved, at code+0xA600): the load of rObject from the frame.

# ARRAY eofgrow_new IN - FILE stage4b.c BASE 0xA604 CPU ppc PART 4 16
# SYM keep_length=0xA690
	.text
	# test 1: bit 0x0002 in a word two pointers away
	lwz	rTmp, 96(rObject)
	lwz	rTmp, 44(rTmp)
	andi.	rTmp, rTmp, 0x0002
	beq	keep_length

# kept from D11E4 (moved, at code+0xA614): the load of rRequest from the frame.

# ARRAY eofgrow_new IN - FILE stage4b.c BASE 0xA618 CPU ppc PART 24 12
# SYM keep_length=0xA690
	.text
	# test 2: one of the bits 0x0C00 in the request's word at 88
	lwz	rFlags, 88(rRequest)
	andi.	rFlags, rFlags, 0x0C00
	beq	keep_length
