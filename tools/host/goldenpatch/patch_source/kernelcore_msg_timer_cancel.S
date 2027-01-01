# kernelcore_msg_timer_cancel (F-71): cancel the time limit of a message wait when its process is deleted.
#
# File changed:  :System Libraries:KernelCore (D11E4 after kernelcore_evnt_max), code section.
# Patched by:    kernelcore_timer_fork() in ../stage4b.c, which holds these bytes as kc_timer_stub_new[],
#                kc_timer_recv_new[] and kc_timer_send_new[]. Same size, three sites, all or none.
#
# What was wrong: a kernel process can be deleted while one of its tasks is blocked in ReceiveMessageSync or
# SendMessageSync with a finite time limit. TerminationHandlerForMsgReceiveQueue (code+0x57564) and
# TerminationHandlerForMsgSendQueue (code+0x571E4) never canceled the task's sync timer, so the timer element
# stayed queued after the task block was freed and reused.
#
# What this code does: a 28-byte routine in unused zero padding between two exception-vector handlers does what
# TerminateQueueBlocked (code+0xFDD8) does: H = the word at 68(r1); if the byte H+12 is not 0, it calls
# CancelSyncTimer(56(r1), 60(r1)). Both termination handlers call it at the point where they have won the atomic
# termination bit. DEVIATION from D11E4.
#
# The stub runs in its caller's frame (no frame of its own) and uses r3..r6 and cr0. It returns with beqlr, or
# branches to CancelSyncTimer, which returns to the stub's caller. LR is free at both sites.

	.set	rSP, 1
	.set	TIMER_HOLDER, 68	# in the handler's frame: pointer H
	.set	TIMER_ARMED, 12		# byte H+12: not 0 = a sync timer is queued
	.set	TIMER_ARG1, 56		# CancelSyncTimer's first argument
	.set	TIMER_ARG2, 60		# its second argument, a byte

# ARRAY kc_timer_stub_new IN - FILE stage4b.c BASE 0x4A14 CPU ppc
# SYM CancelSyncTimer=0xE318
	.text
cancel_wait_timer:
	# no time limit running: nothing to cancel
	lwz	5, TIMER_HOLDER(rSP)
	lbz	6, TIMER_ARMED(5)
	cmpwi	6, 0
	beqlr
	# tail call, so CancelSyncTimer returns straight to the handler
	lwz	3, TIMER_ARG1(rSP)
	lbz	4, TIMER_ARG2(rSP)
	b	CancelSyncTimer

# TerminationHandlerForMsgReceiveQueue
# ARRAY kc_timer_recv_new IN - FILE stage4b.c BASE 0x57644 CPU ppc
# SYM cancel_wait_timer=0x4A14
	.text
	bl	cancel_wait_timer
	li	3, 1			# the replaced instruction; the mask that followed it is not needed for 1

# TerminationHandlerForMsgSendQueue
# ARRAY kc_timer_send_new IN - FILE stage4b.c BASE 0x572E0 CPU ppc
# SYM cancel_wait_timer=0x4A14
	.text
	bl	cancel_wait_timer
	li	3, 1			# the replaced instruction
