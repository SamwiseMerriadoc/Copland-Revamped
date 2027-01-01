# framebufferserver_request_checks (F-73): FrameBufferServer refuses short and empty requests.
#
# File changed:  :Hardware Support:FrameBufferServer (PEF, D11E4).
# Patched by:    srvq_patch() in ../stage4b.c: fbs_sites[] with the routines fbs_size_w[], fbs_class0_w[],
#                fbs_port_w[] and their branch lists fbs_*_fix[].
#
# What was wrong: a class 1 request without contents answered an unset word as its status; an op outside 1..22 was
# answered twice, and the second reply ended the plug-in task; messages shorter than the client library sends, and
# a class 0 block under 50 bytes, reached the handlers.
#
# What this code does: such requests are answered with -50, once. Besides the three routines below, the patcher
# writes single words: code+0x4C0, +0x4C4 and +0x4C8 put -50 in the status at 60(r1) and branch to the reply at
# code+0x974 (no contents); code+0x7F0 branches to code+0x974 so that the caller replies only once.
#
# The routines are appended at the old end of the code section. That offset is read from the file at run time and
# is not recorded in stage4b.c, so each block says BASE 0x0; the words are position independent apart from the
# branches back, which are 0 in the array (.long 0x48000000) and filled in by the patcher.
#
# Read from the instructions: 104(r1) / 120(r1) / 88(r1) hold the message control block (+20 options, +24 type,
# +28 contents, +32 size), except where a comment says otherwise.

	.set	CB_TYPE, 24
	.set	CB_CONTENTS, 28
	.set	CB_SIZE, 32
	.set	paramErr, -50
	.set	OP_COUNT, 22

# ARRAY fbs_size_w IN - FILE stage4b.c BASE 0x0 CPU ppc
	.text
# ---- from code+0x454 (DecodeFPIMsg): the smallest message of each class 1 op
# r5 = message class (0x10000 is class 1, a reading), 56(r1) = contents pointer, 104(r1) = control block.
# Refused: -50 in the status at 60(r1), then the caller's single reply at code+0x974.
check_op_size:
	lwz	5, 112(1)
	lis	6, 1
	cmpw	5, 6
	bne	go_on
	lwz	7, 56(1)
	cmplwi	7, 0
	beq	go_on				# no contents: handled at code+0x4C0
	lwz	3, 104(1)
	lwz	6, CB_SIZE(3)
	cmplwi	6, 4
	blt	refuse				# not even an op word
	lwz	8, 0(7)
	addi	8, 8, -1
	cmplwi	8, OP_COUNT - 1
	bgt	go_on				# unknown op: D11E4's path, answered once
	bl	1f				# LR = the table that follows
	# smallest size of ops 1 to 22, then two bytes of padding
	.byte	8, 4, 8, 8, 16, 8, 16, 8, 4, 12, 8, 16, 4, 8, 8, 16, 16, 4, 4, 8, 36, 8, 0, 0
1:	mflr	9
	add	9, 9, 8
	lbz	10, 0(9)
	cmplw	6, 10
	blt	refuse
go_on:
	lwz	5, 112(1)			# the replaced instruction
	.long	0x48000000	# filled in by the patcher: b code+0x458
refuse:
	li	4, paramErr
	stw	4, 60(1)
	.long	0x48000000	# filled in by the patcher: b code+0x974

# ARRAY fbs_class0_w IN - FILE stage4b.c BASE 0x0 CPU ppc
	.text
# ---- from code+0x230 (PlugInAcceptProc, class 0, after the park): 50 bytes (FrameBufferBlue's block) and a pointer
# Refused: -50 at 76(r1), then on to SetEvents at code+0x288, so the parked plug-in is still woken.
check_class0:
	lwz	5, 120(1)			# the replaced instruction
	lwz	6, CB_CONTENTS(5)
	cmplwi	6, 0
	beq	refuse
	lwz	6, CB_SIZE(5)
	cmplwi	6, 50
	blt	refuse
	.long	0x48000000	# filled in by the patcher: b code+0x234
refuse:
	li	3, paramErr
	stw	3, 76(1)
	.long	0x48000000	# filled in by the patcher: b code+0x288

# ARRAY fbs_port_w IN - FILE stage4b.c BASE 0x0 CPU ppc
	.text
# ---- from code+0x4F3C (ServerAcceptProc): server port requests under the library's size
# Type 0x10001 needs 12 bytes, 0x10002 4, 0x10003 16, each with a contents pointer; other types are not checked.
# Refused: -50 at 60(r1), then code+0x4FEC.
check_port_request:
	lwz	3, 88(1)			# the replaced instruction
	lwz	4, CB_TYPE(3)
	lis	7, 1
	subf	7, 7, 4				# type less 0x10000
	cmplwi	7, 1
	li	8, 12
	beq	check_size
	cmplwi	7, 2
	li	8, 4
	beq	check_size
	cmplwi	7, 3
	li	8, 16
	bne	accept
check_size:
	lwz	5, CB_SIZE(3)
	lwz	6, CB_CONTENTS(3)
	cmplwi	6, 0
	beq	refuse
	cmplw	5, 8
	blt	refuse
accept:
	.long	0x48000000	# filled in by the patcher: b code+0x4F40
refuse:
	li	3, paramErr
	stw	3, 60(1)
	.long	0x48000000	# filled in by the patcher: b code+0x4FEC
