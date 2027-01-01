# kernelcore_stack_pop_atomic: take a stack off the kernel's free lists with interrupts off.
#
# File changed:  :System Libraries:KernelCore (D11E4 after kernelcore_msg_timer_cancel), code section.
# Patched by:    kernelcore_pop_fork() in ../stage4b.c, which holds these bytes as kc_pop_new[]. Same size: the
#                routine GetStackFromFreeList (code+0x16560, 120 bytes) is replaced in its own place.
#
# What was wrong: the routine read the list head and then the head's own link word with interrupts on. When the
# reclamation daemon ran between the two reads it could take that stack and give its pages back; the second read
# then hit an unmapped page in the kernel: a fatal system error. A second form: a stack made again at the same
# address between the read and the swap leaves the head unchanged and the link stale, so the swap succeeds and puts
# a deleted stack back on the list.
#
# What this code does: interrupts off (MSR EE), take the head and count it down with lwarx/stwcx., give the
# caller's MSR back. A stack on the list is resident, so the link read should not need paging with interrupts off
# (strongly supported by the kernel's code and two instrumented runs, not proven). DEVIATION from D11E4.
#
# Registers: r3 = list on entry, the stack taken on return (0 = the list is empty); r4-r8 are used. No stack frame,
# no call.

	.set	LIST_HEAD, 0		# offsets in the list: the first stack
	.set	LIST_COUNT, 4		# and the number of stacks
	.set	STACK_LINK, 0		# in a stack on the list: the next one

# ARRAY kc_pop_new IN - FILE stage4b.c BASE 0x16560 CPU ppc
	.text
	# interrupts off; r5 keeps the caller's MSR
	mfmsr	5
	rlwinm	6, 5, 0, 17, 15
	mtmsr	6
	isync
take_head:
	# the head becomes the head's link
	lwarx	4, 0, 3
	cmplwi	4, LIST_HEAD
	beq	restore
	lwz	7, STACK_LINK(4)
	stwcx.	7, 0, 3
	bne	take_head
	# one stack fewer
	addi	8, 3, LIST_COUNT
count_down:
	lwarx	6, 0, 8
	addi	6, 6, -1
	stwcx.	6, 0, 8
	bne	count_down
restore:
	mtmsr	5
	mr	3, 4
	blr
	# the rest of the old routine's 120 bytes, not reached
	.rept	12
	nop
	.endr
