# notificationserver_request_checks_host_only (F-73): repairs proven only by the host tests.
# NOT in the default operation list; takes the output of notificationserver_request_checks.
#
# File changed:  :Extensions:NotificationServer (PEF, D11E4).
# Patched by:    srvq_patch() in ../stage4b.c: ns_host_sites[] with the routines ns_fail_w[], ns_noqueue_w[],
#                ns_notify_w[], ns_empty_w[], ns_replysize_w[] and their ns_*_fix[] lists.
#
# What was wrong: several exits left the sender without a reply; size 0, null contents and short reply data were
# accepted; a copy was not freed on two early failures and on every remove; a remove of the wrong size only
# asserted.
#
# What this code does: each such exit now replies (-108, -1, -50 or a call's own status) and then goes where D11E4
# went. No upper size limit: the largest legal one is not known. The patcher also writes two single words:
# code+0x303C and code+0x3148 leave a remove of the wrong size before a second word is read.
#
# NOT LISTED HERE: ns_free_early_w[] (sites 0x21D8 and 0x2240) and ns_free_remove_w[] (site 0x1F3C), which free the
# copy. Their words 0..9 repeat D11E4's own words at code+0x2244..0x2268: word 8, a call, is re-aimed from its new
# address at the same routine (code+0x4DF4); in ns_free_remove_w the r1 stack offset of word 2 is 56, not 120.
# Word 10 is our branch back (to code+0x2568 or 0x2540; for the remove, 0x1F90).
#
# The routines are appended to the code section; the offset is read from the file at run time and is not recorded,
# so each block says BASE 0x0. Every branch out of a routine is 0 in the array and filled in by the patcher.
# Call: code+0x5124 is the reply (ReplyToMessage(message ID, status, buffer, size), a reading of its arguments).
# 104(r1) or 120(r1) points at the message, whose first word is the message ID; +28 contents, +32 size.

	.set	rTOC, 2
	.set	SAVED_TOC, 20
	.set	MSG, 104
	.set	REPLY_MSG, 120
	.set	paramErr, -50
	.set	memFullErr, -108

# ARRAY ns_fail_w IN - FILE stage4b.c BASE 0x0 CPU ppc
	.text
# ---- an allocation failed: answer -108. One copy of this routine for each of four sites:
#   from code+0x96C  (ns_fail_q), on to code+0xB08
#   from code+0x9FC  (ns_fail_r), on to code+0xAE4
#   from code+0xD40  (ns_fail_c), on to code+0xEE8
#   from code+0xDD0  (ns_fail_n), on to code+0xEC4
# Each target is where that site branched before.
answer_no_memory:
	lwz	3, MSG(1)
	lwz	3, 0(3)
	li	4, memFullErr
	li	5, 0
	li	6, 0
	.long	0x48000001	# filled in by the patcher: bl code+0x5124 (reply)
	lwz	rTOC, SAVED_TOC(1)
	.long	0x48000000	# filled in by the patcher: b to the site's old target

# ARRAY ns_noqueue_w IN - FILE stage4b.c BASE 0x0 CPU ppc
	.text
# ---- from code+0xCC8: the queue is missing: answer -1, the status the function returns
answer_no_queue:
	lwz	3, MSG(1)
	lwz	3, 0(3)
	li	4, -1
	li	5, 0
	li	6, 0
	.long	0x48000001	# filled in by the patcher: bl code+0x5124 (reply)
	lwz	rTOC, SAVED_TOC(1)
	.long	0x48000000	# filled in by the patcher: b code+0xEE8

# ARRAY ns_notify_w IN - FILE stage4b.c BASE 0x0 CPU ppc
	.text
# ---- from code+0xE90: NotifyKernelQueue failed: answer with its status, kept at 56(r1)
answer_notify_status:
	lwz	3, MSG(1)
	lwz	3, 0(3)
	lwz	4, 56(1)
	li	5, 0
	li	6, 0
	.long	0x48000001	# filled in by the patcher: bl code+0x5124 (reply)
	lwz	rTOC, SAVED_TOC(1)
	.long	0x48000000	# filled in by the patcher: b code+0xE9C

# ARRAY ns_empty_w IN - FILE stage4b.c BASE 0x0 CPU ppc
	.text
# ---- from code+0x970 (QueueMessage): size 0 or a null pointer: -50, and the block is freed
check_not_empty:
	lwz	3, MSG(1)			# the replaced instruction
	lwz	4, 32(3)
	cmplwi	4, 0
	beq	1f
	lwz	4, 28(3)
	cmplwi	4, 0
	beq	1f
	.long	0x48000000	# filled in by the patcher: b code+0x974
1:	lwz	3, 0(3)
	li	4, paramErr
	stw	4, 60(1)			# the function's status
	li	5, 0
	li	6, 0
	.long	0x48000001	# filled in by the patcher: bl code+0x5124 (reply)
	lwz	rTOC, SAVED_TOC(1)
	.long	0x48000000	# filled in by the patcher: b code+0xAE4 (the exit that frees the block)

# ARRAY ns_replysize_w IN - FILE stage4b.c BASE 0x0 CPU ppc
	.text
# ---- from code+0xF8C (ProcessReplyDataRequest): fewer than 4 bytes or a null pointer: -50
check_reply_size:
	lwz	4, REPLY_MSG(1)			# the replaced instruction
	lwz	5, 32(4)
	cmplwi	5, 4
	blt	1f
	lwz	5, 28(4)
	cmplwi	5, 0
	beq	1f
	.long	0x48000000	# filled in by the patcher: b code+0xF90
1:	lwz	3, 0(4)
	li	4, paramErr
	li	5, 0
	li	6, 0
	.long	0x48000001	# filled in by the patcher: bl code+0x5124 (reply)
	lwz	rTOC, SAVED_TOC(1)
	li	3, paramErr
	stw	3, 56(1)			# the status to return
	.long	0x48000000	# filled in by the patcher: b code+0x113C
