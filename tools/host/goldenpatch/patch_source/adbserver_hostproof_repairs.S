# adbserver_hostproof_repairs (F-73, item A3): selector 3 ignored a failed CreateEventGroup and marked the slot open.
# NOT in the operation table: only a host test shows the defect.
#
# File changed:  :Mac OS Folder:Hardware Support:ADBServer, on the output of adbserver_request_size.
# Patched by:    adbsrv_hostproof_code() and srvp_patch() in ../stage4b.c. Built word by word; no C array.
#
# What this code does: on a non-zero status the request is answered and the slot stays closed.
# Where: appended to the code section; the patcher writes the branch at code+0xE4C, which replaces "addi r4,r2,44".
# Registers: r3 = CreateEventGroup's status (already stored at 60(r1)), r4.
# Value known only when the patcher runs: the base. The EXAMPLE value 0x8000 is used.

	.set	rTOC, 2

# BUILT stub IN adbsrv_hostproof_code FILE stage4b.c BASE 0x8000 CPU ppc SHA256 6f26b2803812ddbe7affdfe0dcb46c7543093837b79f2f68b89aff243394feda
# SYM answer_status=0xEC0
# SYM back=0xE50
	.text
	cmpwi	3, 0
	bne	answer_status
	addi	4, rTOC, 44			# the replaced instruction
	b	back
