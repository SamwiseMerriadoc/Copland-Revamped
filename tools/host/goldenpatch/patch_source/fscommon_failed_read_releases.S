# fscommon_failed_read_releases (B4 2.10): a block the cache could not read is given back.
#
# File changed:  :System Libraries:FSCommon (PEF, D11E4): GetBlkAndDoIO and SatisfyRead (mapped files).
# Patched by:    fsrr_patch() in ../stage4b.c; the words are getblk[] and satisfy[].
#
# What was wrong: a block the cache could not read stayed held for ever. GetBlkAndDoIO released it only for one
# status, SatisfyRead not at all. The fork's cache block could then never be deleted: the close answered
# 0xF5000401, every later close 0xF5000402, and the volume stayed "in use" (seen with a disk that was taken away).
#
# What this code does (a deviation from D11E4): after any failed read the block is released the way D11E4 releases
# it for that one status (DoBlockRelease, flags 4: not valid, thrown away), and the same error is returned.
# DoBlockRelease comes back with the buffer's lock held; each routine's own way out gives it up, so the "locked"
# byte at 68(r1) is left alone. (A first form cleared it: the lock was never given up and the next user of that
# buffer header waited for ever.) Nothing changes while reads succeed.
#
# Where: 15 words appended to the code section (BASE counts from the first appended word). Reached by
#   code+0x0CDCC  "b code+0x0CE1C", GetBlkAndDoIO's way out after an error  -> b release_getblk
#   code+0x0C944  "b code+0x0C9E0", SatisfyRead's way out after an error    -> b release_satisfy
#
# The status that GetBlkAndDoIO already handles is 0xF500FFD8 (the C code calls it eofErr).
# Registers: r3, r4, r5 arguments of DoBlockRelease.

	.set	rSP, 1
	.set	RELEASE_INVALID, 4		# DoBlockRelease flags

	.set	GETBLK_ERROR, 104		# GetBlkAndDoIO's frame
	.set	GETBLK_BUFFER, 108
	.set	GETBLK_ARG1, 200		# first argument of DoBlockRelease; meaning not recorded
	.set	SATISFY_ARG1, 132		# SatisfyRead's frame: the same argument
	.set	SATISFY_BUFFER, 136

# ARRAY getblk IN fsrr_patch FILE stage4b.c BASE 0x0 CPU ppc
	.text
release_getblk:
	lwz	4, GETBLK_ERROR(rSP)
	li	5, -40			# r5 = 0xF500FFD8
	addis	5, 5, -2815
	cmpw	4, 5
	beq	getblk_out		# D11E4 has released it already: not twice
	lwz	3, GETBLK_ARG1(rSP)
	lwz	4, GETBLK_BUFFER(rSP)
	li	5, RELEASE_INVALID
	.long	0x00000000		# filled in by the patcher: bl DoBlockRelease (code+0x0F27C)
getblk_out:
	.long	0x00000000		# filled in by the patcher: b code+0x0CE1C (gives up the buffer's lock)

# ARRAY satisfy IN fsrr_patch FILE stage4b.c BASE 0x28 CPU ppc
	.text
release_satisfy:
	lwz	3, SATISFY_ARG1(rSP)
	lwz	4, SATISFY_BUFFER(rSP)
	li	5, RELEASE_INVALID
	.long	0x00000000		# filled in by the patcher: bl DoBlockRelease
	.long	0x00000000		# filled in by the patcher: b code+0x0C9E0 (gives up the buffer's lock)
