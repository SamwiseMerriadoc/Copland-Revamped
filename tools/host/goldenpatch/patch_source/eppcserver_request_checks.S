# eppcserver_request_checks (F-73): EPPCServer looks at a message's size before a handler reads it.
#
# File changed:  :Mac OS Folder:Server Libraries:EPPCServer, the dispatcher of its one receive loop (code+0x4D8).
# Patched by:    eppcsrv_checks_code() and srvp_patch() in ../stage4b.c. Built word by word; no C array.
#
# What was wrong: no handler looked at the size of a message.
# What this code does: a selector the server knows is refused with -50 when the body is shorter than its handler
# reads, when there is no body, or when a message sent by value was cut to the 0x20-byte receive buffer. No upper
# limit. Selectors the server does not know go on as before.
#
# Where: appended to the code section; the patcher writes the branch at code+0x4D8, which replaces "addi r4,r1,100".
# Registers: r5 = selector, r7 = body size, r8 scratch / minimum. Frame: the dispatcher's.
# Value known only when the patcher runs: the base. The EXAMPLE value 0x8000 is used.

	.set	rSP, 1
	.set	SELECTOR, 124
	.set	BODY_SIZE, 132
	.set	BODY, 128
	.set	SEND_OPTIONS, 120		# bit 30 = sent by value
	.set	MESSAGE, 100
	.set	BUFFER_SIZE, 0x20
	.set	ERR_PARAM, -50

	.macro	SELECTOR_MIN selector, least
	cmpwi	5, \selector
	li	8, \least
	beq	check_size
	.endm

# BUILT stub IN eppcsrv_checks_code FILE stage4b.c BASE 0x8000 CPU ppc SHA256 22c5626d458598af90a9238d6a20e0f18ea667ee7e8dc7d7d941317179873f2f
# SYM resume_at=0x4DC
# SYM reply_and_receive=0x6B4
	.text
	lwz	5, SELECTOR(rSP)
	lwz	7, BODY_SIZE(rSP)
	# the smallest body of each selector
	SELECTOR_MIN 1, 200
	SELECTOR_MIN 2, 8
	SELECTOR_MIN 8, 8
	SELECTOR_MIN 16, 72
	SELECTOR_MIN 32, 4
	SELECTOR_MIN 64, 4
	SELECTOR_MIN 128, 644
	SELECTOR_MIN 256, 8
	b	resume				# an unknown selector: the server's own -1
check_size:
	cmplw	7, 8
	blt	reject
	cmplwi	7, BUFFER_SIZE			# does it fit the receive buffer?
	ble	check_body
	lwz	8, SEND_OPTIONS(rSP)
	rlwinm.	8, 8, 0, 30, 30			# by value: cut off
	bne	reject
check_body:
	lwz	8, BODY(rSP)
	cmplwi	8, 0
	beq	reject
resume:
	addi	4, rSP, MESSAGE			# the replaced instruction
	b	resume_at
reject:
	lwz	3, MESSAGE(rSP)			# the message to answer
	li	4, ERR_PARAM
	b	reply_and_receive
