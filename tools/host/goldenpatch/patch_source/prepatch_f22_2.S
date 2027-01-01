# prepatch_f22_2 (F-22): PSMotherboard keeps Grand Central's registers mapped with DBAT3 (Beige G3).
#
# File changed:  PSMotherboard, in the dead F-21 "/platinum" branch, code+0x60DC (image offset 0x2250A9C).
# Patched by:    ch_golden_prepatches[] in ../golden_prepatches.c, entry 11 (40 bytes).
# Reached by:    prepatch_f22_1, "b" at code+0x47C4 in place of "li r3,0" at initializeInterruptTree's exit.
#
# What was wrong: above 128 MB of RAM the mapping of gGrandCentralBase was lost and DisableInts faulted.
# What this code does: DBAT3 maps gGrandCentralBase to 0xF3000000, cache-inhibited and guarded, read/write, 256 KB.
# The "ori ... 7" also allows user mode; the later operation psmotherboard_gc_bat_supervisor makes it 6 (F-69).
# Offsets below are image offsets, as in the table.

	.set	rTOC, 2
	.set	PHYS_ATTR, 0x2A			# WIMG = 0101, PP = 10
	.set	BAT_FLAGS, 7			# BL = 256 KB, Vs = 1, Vp = 1

# TABLE ch_golden_prepatches IN - FILE golden_prepatches.c BASE 0x2250A9C CPU ppc WORDS 11 1
	.text
	lis	3, 0xF300		# physical 0xF3000000
	ori	3, 3, PHYS_ATTR
	mtdbatl	3, 3
	lwz	3, -0x28(rTOC)		# PSMotherboard's globals
	lwz	3, 8(3)			# gGrandCentralBase
	ori	3, 3, BAT_FLAGS
	mtdbatu	3, 3
	isync
	li	3, 0			# the replaced instruction: the function's return value
	b	.-0x1938		# back to code+0x47C8
