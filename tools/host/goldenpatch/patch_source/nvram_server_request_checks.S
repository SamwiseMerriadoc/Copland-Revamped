# nvram_server_request_checks (F-73): NVRAMServer looks at a request before it uses it.
#
# File changed:  :Hardware Support:NVRAMServer (PEF, D11E4), accept function at code+0x10CC (and one branch in the
#                server task at code+0x1718). Applied on the output of nvram_server_read_reply.
# Patched by:    apply_nvram_server_request_checks() in ../stage4b.c, which holds these words as nvrchk_cave[]
#                and the replaced words as nvrchk_sites[].
#
# What was wrong: selectors 2 to 11 read 20 bytes of a request whatever its size; offset plus count of the copy
# read could wrap; the "out of memory" (-41) exits kept what had been allocated.
#
# What this code does: refused requests are answered with paramErr (-50). The code is appended at code+0x2440; each
# part is reached by a branch written at the site named at its label. Two more sites are single words with no code
# here: code+0x11C8 and code+0x12C4 now load the count that was checked (88(r1)), code+0x11E4 the checked offset
# (84(r1)). The one at code+0x1718 sends the task's refused selector 3 on to its two PoolDeallocate calls.
#
# Read from the instructions (not recorded in stage4b.c): r7 at the first site is the selector less one; r6 is the
# message control block there and the size of the copy (256) at the second site.
#
# Stack words of the accept function's frame:
#   60(r1)   the request's contents       68, 72, 76, 80(r1)   blocks it has allocated
#   84(r1)   checked offset               88(r1)              checked count
#   120(r1)  the message control block

	.set	rTOC, 2
	.set	SAVED_TOC, 20
	.set	REQ_CONTENTS, 60
	.set	BLOCK_A, 68
	.set	BLOCK_B, 72
	.set	BLOCK_C, 76
	.set	BLOCK_D, 80
	.set	CHECKED_OFFSET, 84
	.set	CHECKED_COUNT, 88
	.set	MSG_CB, 120

	.set	CB_SELECTOR, 24
	.set	CB_CONTENTS, 28
	.set	CB_SIZE, 32
	.set	CB_REPLY_BUFFER, 36
	.set	REQ_OFFSET, 8
	.set	REQ_COUNT, 16

	.set	LAST_INDEX, 10			# selector 11
	.set	MIN_REQUEST, 20
	.set	COPY_SIZE, 256
	.set	OF_PARTITION_SIZE, 2048
	.set	ERR_NO_MEMORY, -41

# SYM size_ok_back=0x1108
# SYM refused=0x153C
# SYM copy_refused=0x11A4
# SYM copy_accepted=0x11B0
# SYM alloc_a_back=0x1274
# SYM alloc_b_back=0x13E4
# SYM store_a_back=0x12E8
# SYM store_b_back=0x14BC
# SYM nomem_exit_a=0x1588
# SYM nomem_exit_b=0x1584
# SYM PoolDeallocate=0x23E4

# ARRAY nvrchk_cave IN - FILE stage4b.c BASE 0x2440 CPU ppc
	.text
# ---- from code+0x1104: is the request large enough for its selector?
# Selectors 2 to 11 need 20 bytes and a contents pointer. Refused: -50.
check_size:
	cmplwi	7, LAST_INDEX
	bgt	refuse_request
	cmplwi	7, 0
	beq	size_ok				# selector 1 reads nothing here
	lwz	12, CB_SIZE(6)
	cmplwi	12, MIN_REQUEST
	blt	refuse_request
	lwz	12, CB_CONTENTS(6)
	cmplwi	12, 0
	beq	refuse_request
size_ok:
	cmplwi	7, LAST_INDEX			# the replaced instruction
	b	size_ok_back
refuse_request:
	b	refused

# ---- from code+0x1198: selector 2, read of the 256-byte copy. r8 = offset, r10 = count, r6 = 256
# Offset and count are compared one after the other, so no sum can wrap. A read of more than nothing also needs a
# buffer. The reply's room is not compared: the NVRAM library gives 0. Refused: -50.
check_copy_read:
	stw	8, CHECKED_OFFSET(1)
	stw	10, CHECKED_COUNT(1)
	cmplw	8, 6
	bgt	1f
	subf	11, 8, 6			# room behind the offset
	cmplw	10, 11
	bgt	1f
	cmplwi	10, 0
	beq	2f
	lwz	11, MSG_CB(1)
	lwz	11, CB_REPLY_BUFFER(11)
	cmplwi	11, 0
	beq	1f
2:	b	copy_accepted
1:	b	copy_refused

# ---- subroutine for selectors 3 to 11: offset and count inside the area?
# The area is 256 bytes; selectors 8 and 9 work on Open Firmware's partition (the Start library) and may use 2048.
# Returns "greater" in cr0 when the request does not fit; stores the offset and count it checked.
check_range:
	lwz	11, MSG_CB(1)
	lwz	11, CB_SELECTOR(11)
	li	12, COPY_SIZE
	cmplwi	11, 8
	beq	3f
	cmplwi	11, 9
	bne	4f
3:	li	12, OF_PARTITION_SIZE
4:	lwz	11, REQ_CONTENTS(1)
	lwz	11, REQ_OFFSET(11)
	stw	11, CHECKED_OFFSET(1)
	cmplw	11, 12
	bgtlr					# offset outside
	subf	11, 11, 12
	lwz	12, REQ_CONTENTS(1)
	lwz	12, REQ_COUNT(12)
	stw	12, CHECKED_COUNT(1)
	cmplw	12, 11				# count against the room left
	blr

# ---- from code+0x1270: range check before an allocation (first path). Refused: -50.
check_range_a:
	bl	check_range
	ble	5f
	b	refused
5:	lwz	3, CHECKED_COUNT(1)		# what the site loaded: the count
	b	alloc_a_back

# ---- from code+0x13E0: the same check on the second path. Refused: -50.
check_range_b:
	bl	check_range
	ble	6f
	b	refused
6:	lwz	3, CHECKED_COUNT(1)
	b	alloc_b_back

# ---- from code+0x12E4: put the checked offset and count into the copy the server task works from
# (the task must not read the sender's words again). First path, copy at 72(r1).
keep_checked_a:
	lwz	rTOC, SAVED_TOC(1)		# the replaced instruction
	lwz	12, BLOCK_B(1)
	lwz	11, CHECKED_OFFSET(1)
	stw	11, REQ_OFFSET(12)
	lwz	11, CHECKED_COUNT(1)
	stw	11, REQ_COUNT(12)
	b	store_a_back

# ---- from code+0x14B8: the same on the second path, copy at 80(r1)
keep_checked_b:
	lwz	rTOC, SAVED_TOC(1)		# the replaced instruction
	lwz	12, BLOCK_D(1)
	lwz	11, CHECKED_OFFSET(1)
	stw	11, REQ_OFFSET(12)
	lwz	11, CHECKED_COUNT(1)
	stw	11, REQ_COUNT(12)
	b	store_b_back

# ---- from code+0x12B0: out of memory on the first path; free both blocks, return -41
nomem_a:
	lwz	3, BLOCK_A(1)
	cmplwi	3, 0
	beq	7f
	bl	PoolDeallocate
	lwz	rTOC, SAVED_TOC(1)
7:	lwz	3, BLOCK_B(1)
	cmplwi	3, 0
	beq	8f
	bl	PoolDeallocate
	lwz	rTOC, SAVED_TOC(1)
8:	li	3, ERR_NO_MEMORY		# the replaced instruction
	b	nomem_exit_a

# ---- from code+0x1454 and code+0x14A4: out of memory on the second path; free both blocks
# The sites were branches to the -41 exit, which this code still ends in.
nomem_b:
	lwz	3, BLOCK_C(1)
	cmplwi	3, 0
	beq	9f
	bl	PoolDeallocate
	lwz	rTOC, SAVED_TOC(1)
9:	lwz	3, BLOCK_D(1)
	cmplwi	3, 0
	beq	10f
	bl	PoolDeallocate
	lwz	rTOC, SAVED_TOC(1)
10:	b	nomem_exit_b

	.long	0, 0				# padding at the end of the array
