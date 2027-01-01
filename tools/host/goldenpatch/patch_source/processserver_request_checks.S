# processserver_request_checks (F-73): ProcessServer looks at a request's size before it uses the request.
#
# File changed:  :Server Libraries:ProcessServer.
# Patched by:    psrv_code() and psrv_patch() in ../stage4b.c. The code is built word by word, so there is no C array;
#                the block is compared with a hash of what psrv_code() builds.
#
# What was wrong and what the code does (from the comment in stage4b.c):
#   receiveDispatch (code+0x0C90, 25 selectors): the body size the kernel reports is the sender's own. It is now
#     compared once with the smallest body of the selector (PSRV_MIN) before the selector's case is entered; a shorter
#     request takes the existing exit of an unknown selector (-50, answered). The receive buffer is 0x20 bytes and the
#     kernel cuts a longer message sent by value, keeping the size: such a message takes the same exit.
#   The second dispatcher (code+0x5E60, the AppleEvent task): the same test, with 0x104 bytes for a launch failure,
#     4 for a died program, 8 for a wake-up; else its existing -50 exit.
#   Selector 19 copies at most the 39 entries of the critical-section table (0x138 bytes) into the request.
#   Selector 21: a process that is not stopped (state 5) is refused with -50.
#   SendReply (code+0x152C): a refused sender that gave a reply size and a null buffer is replied with size 0;
#     without this ReplyToMessage rejects the reply and the sender waits for ever.
# Selectors 20 and 11 are repaired by single branch words at the sites themselves, not here.
#
# Where: 74 words appended to the code section. The patcher writes a branch to the matching entry below at each of the
# sites code+0x0CD4, 0x5EA8, 0x5EE0, 0x5F30, 0x5AB8, 0x6BB4, 0x1554; each entry runs the replaced word and returns.
#
# Registers at receive_check: r3 = message control block, r4 = selector - 1, r6 = the case's address, r7, r8, r9
# scratch, LR used for the table. The other entries use the registers of the function they were entered from, and
# its frame (r1). No frame of their own.
#
# Value known only when the patcher runs: the base (the old end of the code section). The EXAMPLE value 0x8000 is used.

	.set	rSP, 1
	.set	rTOC, 2
	.set	MCB_OPTIONS, 20			# send options of the message control block; bit 30 = by value
	.set	MCB_SIZE, 32			# the body size
	.set	BUFFER_SIZE, 0x20		# the receive buffer
	.set	ERR_PARAM, -50

	# second dispatcher: refuse a body shorter than \least, or cut by the kernel; then the replaced load
	.macro	DISPATCH2 least, back
	lwz	3, 104(rSP)			# the control block
	lwz	3, MCB_SIZE(3)
	cmplwi	3, \least
	blt	reject2
	cmplwi	3, BUFFER_SIZE
	ble	1f
	lwz	3, 104(rSP)
	lwz	3, MCB_OPTIONS(3)
	rlwinm.	3, 3, 0, 30, 30			# by value: the contents were cut off
	bne	reject2
1:	lwz	3, -68(rTOC)			# the replaced instruction
	b	\back
	.endm

# BUILT stub IN psrv_code FILE stage4b.c BASE 0x8000 CPU ppc SHA256 aea6e2190b8120ccdf3a37d3af7ad33cda354200215cfe1156a52924e8b4796c
# SYM reject=0x13E0
# SYM reject2=0x5F74
# SYM back_type1=0x5EAC
# SYM back_type2=0x5EE4
# SYM back_type3=0x5F34
# SYM back_copy=0x5ABC
# SYM function_end=0x6BEC
# SYM back_entry=0x6BB8
# SYM back_reply=0x1558
	.text
# ---- receiveDispatch, site 0x0CD4 (replaces "mtlr r6", the jump to the selector's case)
receive_check:
	lwz	7, MCB_SIZE(3)
	cmplwi	7, BUFFER_SIZE			# does the body fit the receive buffer?
	ble	size_known
	lwz	8, MCB_OPTIONS(3)
	rlwinm.	8, 8, 0, 30, 30			# by value: the kernel cut it off
	bne	reject
size_known:
	bl	have_table			# LR = address of the table below
	# smallest body of selectors 1..25 (13 and 19 take their length from the size itself), padded to a word
	.byte	0x64, 4, 0, 8, 8, 0, 8, 0, 8, 8, 0x10, 0, 0, 4, 4, 4, 4, 4, 0, 8, 0x0C, 8, 4, 4, 4
	.byte	0, 0, 0
have_table:
	mflr	8
	lbzx	9, 8, 4				# the minimum for this selector
	cmplw	7, 9
	mtlr	6				# the replaced instruction (does not touch cr0)
	blt	reject
	blr					# into the selector's case

# ---- second dispatcher: launch failure (site 0x5EA8), died program (0x5EE0), wake-up (0x5F30)
dispatch2_type1:
	DISPATCH2 0x104, back_type1
dispatch2_type2:
	DISPATCH2 4, back_type2
dispatch2_type3:
	DISPATCH2 8, back_type3

# ---- selector 19, site 0x5AB8: limit the copy's length to the table's size
limit_copy:
	lwz	5, 88(rSP)			# the replaced instruction: the length
	cmplwi	5, 0x138			# 39 entries of 8 bytes
	ble	1f
	li	5, 0x138
1:	b	back_copy

# ---- selector 21, site 0x6BB4 (entry found): only a stopped process goes on
need_stopped:
	lwz	4, 56(rSP)			# the entry
	lwz	4, 36(4)			# its state
	cmpwi	4, 5				# stopped
	beq	1f
	li	3, ERR_PARAM
	b	function_end
1:	lwz	4, 92(rSP)			# the replaced instruction
	b	back_entry

# ---- SendReply, site 0x1554: a null buffer is replied with size 0
reply_size:
	lwz	6, 8(7)				# the replaced instruction: the reply's size; r5 is the buffer
	cmplwi	5, 0
	bne	1f
	li	6, 0
1:	b	back_reply
