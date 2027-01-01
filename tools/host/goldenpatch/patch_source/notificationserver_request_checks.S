# notificationserver_request_checks (F-73): NotificationServer answers requests it does not know.
#
# File changed:  :Extensions:NotificationServer (PEF, D11E4).
# Patched by:    srvq_patch() in ../stage4b.c: ns_sites[] with the routines ns_unknown_w[], ns_nomatch_w[] and
#                their branch lists ns_unknown_fix[], ns_nomatch_fix[].
#
# What was wrong: an unknown selector, and reply data for a request nobody has, were never answered; the second
# also left the queue lock taken.
#
# What this code does: both are answered with -50, and the second releases the lock first. The cancel selector
# 0x80000000 is left alone (a program cannot send it: bit 31 marks the kernel's).
#
# The routines are appended to the code section; the offset is read from the file at run time and is not recorded,
# so each block says BASE 0x0. Every branch out of a routine is 0 in the array and filled in by the patcher.
# Calls: code+0x5124 is the reply (ReplyToMessage(message ID, status, buffer, size), a reading of its arguments),
# code+0x4228 releases the queue lock. The stack words named below are read from the instructions.

	.set	rTOC, 2
	.set	SAVED_TOC, 20
	.set	paramErr, -50

# ARRAY ns_unknown_w IN - FILE stage4b.c BASE 0x0 CPU ppc
	.text
# ---- from code+0x754 and code+0x768 (MessagingTask), one routine for both: a selector it does not know
# 108(r1) = selector, 84(r1) = message ID. The kernel's own selectors (bit 31 set) get no reply, as before.
answer_unknown:
	lwz	3, 108(1)
	cmpwi	3, 0
	blt	1f
	lwz	3, 84(1)
	li	4, paramErr
	li	5, 0
	li	6, 0
	.long	0x48000001	# filled in by the patcher: bl code+0x5124 (reply)
	lwz	rTOC, SAVED_TOC(1)
1:	.long	0x48000000	# filled in by the patcher: b code+0x7A8 (where both sites branched)

# ARRAY ns_nomatch_w IN - FILE stage4b.c BASE 0x0 CPU ppc
	.text
# ---- from code+0x105C (ProcessReplyDataRequest): no request matches the reply data
# Release the queue lock (its address is the word 6608 bytes past r2), answer -50. 120(r1) points at the message,
# whose first word is the message ID.
answer_no_match:
	addi	3, rTOC, 6608
	lwz	3, 0(3)
	.long	0x48000001	# filled in by the patcher: bl code+0x4228 (unlock)
	lwz	3, 120(1)
	lwz	3, 0(3)
	li	4, paramErr
	li	5, 0
	li	6, 0
	.long	0x48000001	# filled in by the patcher: bl code+0x5124 (reply)
	lwz	rTOC, SAVED_TOC(1)
	.long	0x48000000	# filled in by the patcher: b code+0x113C (where the site branched)
