# simpleserial_request_checks (F-73): SimpleSerialServer checks a request before it uses it.
#
# File changed:  :Server Libraries:SimpleSerialServer (data fork).
# Patched by:    r4_serial_checks() in ../stage4b.c, which builds the code word by word.
#
# What was wrong and what this does:
#   1. Each selector's case reads the message without looking at its size. The size (+32 of the message control
#      block) must now hold 8, 10, 16, 16 or 10 bytes for selectors 0..4; else the function's own -50.
#   2. Open with a channel byte above 1 stored the second port's register addresses and emptied the ring before it
#      answered -50. It now answers -50 before that, releases the locks as before and leaves the "is open" flag.
#
# Where: appended to the code section; BASE 0x2000 is an example for that offset. Sites:
#   code+0x4CC  "slwi r11,r9,2"   -> b check_size
#   code+0x554  "clrlwi r3,r3,24" -> b check_channel
#   code+0x5DC  "lwz r9,-200(r2)" -> b check_flag
# In the function: 104(r1) the message control block, 64(r1) the contents, 72(r1) the status, r9 the selector
# (0..4) at the jump table.

# SYM after_size=0x4D0
# SYM refuse_end=0x8DC
# SYM after_channel=0x558
# SYM locked_exit=0x560
# SYM flag_done=0x8E8
# SYM after_flag=0x5E0

# BUILT checks IN r4_serial_checks FILE stage4b.c BASE 0x2000 CPU ppc SHA256 70312d9e014bda61970ecf7057cddbd26ed9f6b691a64cc46582df3548b42f67
	.text
check_size:
	lwz	4, 104(1)
	lwz	5, 32(4)		# the size of the message
	bl	here			# position-independent address of the table
here:
	mflr	6
	add	6, 6, 9
	lbz	6, min_size-here(6)
	cmplw	5, 6
	blt	short_message
	slwi	11, 9, 2		# the replaced instruction
	b	after_size
short_message:
	b	refuse_end		# the function's own -50
min_size:
	.byte	8, 10, 16, 16, 10, 0, 0, 0

check_channel:
	clrlwi	3, 3, 24		# the replaced instruction
	cmplwi	3, 1
	bgt	bad_channel
	b	after_channel
bad_channel:
	li	3, -50
	b	locked_exit		# store the status, then release the locks

check_flag:
	# Open set the "is open" flag whatever it answered: not for a refused channel
	lwz	9, 64(1)		# the contents
	lhz	9, 6(9)			# the channel, as the function reads it at code+0x550
	clrlwi	9, 9, 24
	cmplwi	9, 1
	bgt	flag_done		# leave the flag
	lwz	9, -200(2)		# the replaced instruction
	b	after_flag
