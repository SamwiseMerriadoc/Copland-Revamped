# b2s_Finder, patch "F-02": Finder TCopy::CheckBeingCopied used a freed object (STRESS-03).
#
# File changed:  :Mac OS Folder:Finder (PEF, D11E4). The patch is found by a unique byte search; its code offset is
# not recorded.
# Patched by:    b2s_op_07_patches[] in ../golden_b2s.c, entry 0 (16 bytes). The other entries of that operation
#                change one instruction each and are not in this file.
#
# What this code does (my reading of the instructions): the pointer at 40(r3) is followed only if it is at least
# 0x00100000 and below 0x80000000; D11E4 tested it only for zero. Any other value takes the function's own
# branch for "nothing there".
# Offsets below count from the first byte of the 16-byte pattern (BASE 0x0).

# TABLE b2s_op_07_patches IN - FILE golden_b2s.c BASE 0x0 CPU ppc WORDS 0 1
	.text
	# Apple's load of the pointer, moved to the front: the register is tested, not just compared with zero
# MOVED 1 FROM 0xC
	rlwinm.	0, 3, 0, 0, 11		# keep the top 12 bits
	ble	.+0x1C			# none set (null or low), or the top bit set (negative): skip
	nop				# was the second load
