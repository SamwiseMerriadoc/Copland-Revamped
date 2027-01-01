# adbserver_request_size (F-73): ADBServer refuses a request that is too short.
#
# File changed:  :Mac OS Folder:Hardware Support:ADBServer, ADBAcceptProc (code+0x1EE0, before the lock).
# Patched by:    adbsrv_size_code() and srvp_patch() in ../stage4b.c. Built word by word; no C array.
#
# What was wrong: the fields of a request were used without a look at its size.
# What this code does: no message, or a body under 25 bytes (what selector 15 reads; ADB.pef and DeskBus.pef always
# send 28), is refused with -50, answered, without taking the lock.
#
# Where: appended to the code section; the patcher writes the branch at code+0x1EE0, which replaces "lwz r3,-28(r2)"
# (the lock). Registers: r3, r4. Frame: ADBAcceptProc's.
# Value known only when the patcher runs: the base. The EXAMPLE value 0x8000 is used.

	.set	rSP, 1
	.set	rTOC, 2

# BUILT stub IN adbsrv_size_code FILE stage4b.c BASE 0x8000 CPU ppc SHA256 978c118a97f1f49b6fd94dabf2b544aa2657c7ca13758605493f31f70220e28f
# SYM back=0x1EE4
# SYM reply_without_lock=0x20D8
	.text
	lwz	3, 60(rSP)			# the body
	cmplwi	3, 0
	beq	refuse
	lwz	4, 504(rSP)			# the control block
	lwz	3, 32(4)			# the body size
	cmplwi	3, 25
	blt	refuse
	lwz	3, -28(rTOC)			# the replaced instruction: the lock
	b	back
refuse:
	li	3, -50
	stw	3, 464(rSP)
	b	reply_without_lock
