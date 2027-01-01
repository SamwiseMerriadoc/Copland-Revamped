# scsiserver_held_checks (F-73, held: host tests only): three more checks in SCSIServer.
#
# File changed:  :Hardware Support:SCSIServer (data fork), after scsiserver_request_checks.
# Patched by:    r4_scsi_held() in ../stage4b.c, which builds the code word by word.
#
# What was wrong and what this does:
#   1. Selector 1 copied PB+6 bytes into a private block of N+496 bytes (N: the bus's PB size, at +444) and compared
#      the length only for function 1. Any other function with a length above N+496 now gets the same -7872.
#   2. A target ID of 32 or more was shifted out of the allowed mask, or not tested. It gets the server's -7865.
#   3. When no connection or request record could be had, the request was answered 0. It is answered -108, the
#      request's PB is given back, and no record is cleared through a null address.
#
# Where: appended; BASE 0x9000 is an example. Sites:
#   code+0x3B14  "lwz r3,72(r1)"   -> b check_length
#   code+0x0E5C  "lwz r5,42(r4)"   -> b check_target
#   code+0x0FD0  "lwz r3,56(r1)"   -> b no_request_record
#   code+0x0A90  "lwz r3,56(r1)"   -> li r3,-108 (no code here: OpenConnection)
#   code+0x1A60  "bl BlockZero"    -> bl zero_if_there

# SYM after_length=0x3B18
# SYM too_long=0x3B58
# SYM after_target=0xE60
# SYM bad_target=0xEA8
# SYM give_pb_back=0x25D4
# SYM no_record_exit=0x11F8
# SYM BlockZero=0x8A38

# BUILT held IN r4_scsi_held FILE stage4b.c BASE 0x9000 CPU ppc SHA256 5800f82e1d6ba9c3b77238c4077a77f585f919401111bd02025f4d6270e23cb2
	.text
check_length:
	lwz	7, 64(1)		# the function
	cmplwi	7, 1
	beq	length_ok		# function 1 is tested by D11E4 already
	lwz	6, 72(1)		# the bus
	lhz	7, 444(6)
	addi	7, 7, 496		# size of the private block
	lwz	8, 68(1)		# PB+6
	cmplw	8, 7
	ble	length_ok
	b	too_long		# the function's "li r3,-7872"
length_ok:
	lwz	3, 72(1)		# the replaced instruction
	b	after_length

check_target:
	lhz	8, 20(4)		# the target ID
	cmplwi	8, 32
	bge	target_too_big
	lwz	5, 42(4)		# the replaced instruction
	b	after_target
target_too_big:
	b	bad_target		# the function's "li r3,-7865", past its DebugStr

no_request_record:
	lwz	3, 60(1)		# the PB
	lwz	4, 108(1)		# the bus
	bl	give_pb_back
	li	3, -108
	b	no_record_exit

zero_if_there:				# r3 = the record, or 0
	cmplwi	3, 0
	beq	nothing
	b	BlockZero		# returns to the caller
nothing:
	blr
