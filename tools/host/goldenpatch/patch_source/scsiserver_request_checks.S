# scsiserver_request_checks (F-73): SCSIServer checks a request before it uses it.
#
# File changed:  :Hardware Support:SCSIServer (data fork). The copy on the Gossamer (Beige G3) disk differs in two bytes.
# Patched by:    r4_scsi_checks() in ../stage4b.c, which builds the code word by word.
#
# What was wrong and what this does:
#   1. Each selector's case read the message without looking at its size. The size (+32) must hold the minimum of
#      the selector (table below; 0: no check), at most what the client libraries send; else -50.
#   2. CloseConnection tested "requests outstanding" on the addressed connection and removed the connection whose ID
#      the sender named. The two must be the same; a null pointer to the ID is refused too.
#
# Where: appended; BASE 0x9000 is an example. Sites:
#   code+0x2A4  "lwz r8,64(r1)"  -> b check_size
#   code+0xD48  "lwz r8,88(r1)"  -> b check_close
# In the function: 136(r1) the message control block, r7 the selector, 56(r1) the status, 60(r1) the addressed
# connection (+4 its ID), 88(r1) the pointer to the named ID.

# SYM after_size=0x2A8
# SYM error_exit=0x78C
# SYM after_close=0xD50
# SYM close_exit=0xD5C

# BUILT checks IN r4_scsi_checks FILE stage4b.c BASE 0x9000 CPU ppc SHA256 7a7fdf372af7a9636521ac6802e9e5bb60ad6f576bcec08abd105110a70f8f02
	.text
check_size:
	lwz	4, 136(1)
	lwz	5, 32(4)		# the size of the message
	cmplwi	7, 18
	bgt	size_ok			# no such selector: the function deals with it
	bl	here
here:
	mflr	6
	add	6, 6, 7
	lbz	6, min_size-here(6)
	cmplw	5, 6
	blt	short_message
size_ok:
	lwz	8, 64(1)		# the replaced instruction
	b	after_size
short_message:
	li	3, -50
	stw	3, 56(1)
	b	error_exit
min_size:				# selectors 0..18, one byte of padding
	.byte	0, 8, 0, 20, 16, 64, 16, 16, 12, 0, 12, 28, 18, 20, 12, 12, 24, 0, 64, 0

check_close:
	lwz	8, 88(1)		# the replaced instruction: pointer to the named ID
	cmplwi	8, 0
	beq	wrong_connection
	lwz	3, 0(8)			# the named ID
	lwz	4, 60(1)
	lwz	4, 4(4)			# the addressed connection's ID
	cmplw	3, 4
	bne	wrong_connection
	b	after_close
wrong_connection:
	li	3, -50
	stw	3, 56(1)
	b	close_exit
