# simpleserial_held_checks (F-73, held: host tests only): three more checks in SimpleSerialServer.
#
# File changed:  :Server Libraries:SimpleSerialServer (data fork), after simpleserial_request_checks.
# Patched by:    r4_serial_held() in ../stage4b.c, which builds the code word by word.
#
# What was wrong and what this does:
#   1. SendBytes read the sender's buffer for the first time with interrupts off, a lock held and an event taken. A
#      null address with a length of 1 to 2048 is answered -50, and the first and last byte are read before the
#      lock, so that a bad address faults there.
#   2. When taking one of Open's five locks failed, the loop that gives back the held locks stopped before lock 0,
#      and after a failure at lock 0 gave back a lock that does not exist.
#   3. Open set the "is open" flag whatever the open had answered. It now sets it only after a status of 0.
#
# Where: appended; BASE 0x2000 is an example. Sites:
#   code+0x818  "lwz r3,-92(r2)"  -> b check_buffer
#   code+0x5EC  "lbz r11,68(r1)"  -> b unlock
#   code+0x5E0  "li r10,1"        -> b check_status
# In the function: 64(r1) the contents (+0 address, +8 length), 72(r1) the status, 68(r1) the lock counter,
# 56(r1) the result of EndLockedSection, r2+1752 the locks (8 bytes each).

# SYM after_buffer=0x81C
# SYM exit=0x8E8
# SYM EndLockedSection=0x1E5C
# SYM unlock_done=0x63C
# SYM after_status=0x5E4

# BUILT held IN r4_serial_held FILE stage4b.c BASE 0x2000 CPU ppc SHA256 75a6c76f2bc49db78f902ca12038a05dd7caa0bef93fa28b4a60e9176d699711
	.text
check_buffer:
	lwz	7, 64(1)
	lhz	6, 8(7)			# the length
	cmplwi	6, 0
	beq	buffer_ok		# answered 0 as before
	cmplwi	6, 2048
	bgt	buffer_ok		# answered -27309 as before
	lwz	8, 0(7)			# the address
	cmplwi	8, 0
	beq	null_buffer
	lbz	9, 0(8)			# touch the first byte ...
	add	8, 8, 6
	lbz	9, -1(8)		# ... and the last
buffer_ok:
	lwz	3, -92(2)		# the replaced instruction
	b	after_buffer
null_buffer:
	li	3, -50
	stw	3, 72(1)
	b	exit

unlock:
	# after a failure at lock j the counter is j+1: give back locks j-1 down to 0, then the function's own -23
	lbz	11, 68(1)		# the replaced instruction
	addi	11, 11, -2
unlock_loop:
	cmpwi	11, 0
	blt	unlocked
	stb	11, 68(1)
	slwi	3, 11, 3
	addi	4, 2, 1752
	add	3, 4, 3
	bl	EndLockedSection
	lwz	2, 20(1)
	stw	3, 56(1)
	lbz	11, 68(1)
	addi	11, 11, -1
	b	unlock_loop
unlocked:
	b	unlock_done

check_status:
	lwz	10, 72(1)		# what the open answered
	cmpwi	10, 0
	bne	exit			# failed: leave the flag
	li	10, 1			# the replaced instruction
	b	after_status
