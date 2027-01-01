# framebufferserver_request_checks_host_only (F-73): repairs proven only by the host tests.
# NOT in the default operation list; takes the output of framebufferserver_request_checks.
#
# File changed:  :Hardware Support:FrameBufferServer (PEF, D11E4).
# Patched by:    srvq_patch() in ../stage4b.c: fbs_host_sites[] with the routines fbs_entries_w[], fbs_touch3_w[],
#                fbs_touch1_w[] and their branch lists fbs_*_fix[].
#
# What was wrong: SetEntries did not check the size; two list walks wrote to the caller's output while holding the
# list lock, so a bad pointer faulted with the lock taken.
#
# What this code does: SetEntries under 8 bytes, without a pointer, or cut to the 328-byte receive buffer is
# answered with -50. Each list walk first counts the entries, then reads and writes back the first and last byte of
# the output it will fill, before the function takes the lock; a bad pointer now faults without the lock.
#
# The routines are appended to the code section; the offset is read from the file at run time and is not recorded,
# so each block says BASE 0x0. Every branch out of a routine is 0 in the array and filled in by the patcher.
# The list layout below (head address from -20(r2), the walk ends at that address + 4) is read from the
# instructions. The lock routines are used as they are (code+0x44D8 lock, code+0x4538 unlock).

	.set	rTOC, 2
	.set	tocList, -20
	.set	paramErr, -50
	.set	RECEIVE_BUFFER, 328

# ARRAY fbs_entries_w IN - FILE stage4b.c BASE 0x0 CPU ppc
	.text
# ---- from code+0x810 (SetEntries): at least 8 bytes and a pointer; if sent by value, at most 328
# 104(r1) = control block (+20 options, +32 size), 56(r1) = contents pointer. A bit of the word at +24 lets a
# long request through; its name is not recorded. Refused: -50 at 60(r1), reply at code+0x974.
check_entries:
	lwz	3, 104(1)
	lwz	6, 32(3)
	cmplwi	6, 8
	blt	refuse
	lwz	7, 56(1)
	cmplwi	7, 0
	beq	refuse
	cmplwi	6, RECEIVE_BUFFER
	ble	accept
	lwz	8, 24(3)
	rlwinm.	8, 8, 0, 4, 4
	bne	accept
	lwz	8, 20(3)			# send options
	rlwinm.	8, 8, 0, 30, 30			# by value: the kernel cut it
	bne	refuse
accept:
	lwz	3, 108(1)			# the replaced instruction
	.long	0x48000000	# filled in by the patcher: b code+0x814
refuse:
	li	4, paramErr
	stw	4, 60(1)
	.long	0x48000000	# filled in by the patcher: b code+0x974

# ARRAY fbs_touch3_w IN - FILE stage4b.c BASE 0x0 CPU ppc
	.text
# ---- from code+0x50DC (HandleGetTypeGetDeviceData), where D11E4 called the lock: 40-byte records
# Counts the entries whose word at +116 has all bits of the mask at 64(r1). 68(r1) = the caller's room,
# 72(r1) = output, 80(r1) = free word used for the count. The function does not get an error here: a bad output
# pointer simply faults before the lock.
touch_device_records:
	.long	0x48000001	# filled in by the patcher: bl code+0x44D8 (lock, for the count)
	lwz	3, tocList(rTOC)
	lwz	4, 0(3)
	addi	3, 3, 4				# end mark
	li	5, 0
	lwz	6, 64(1)
next_entry:
	cmplw	4, 3
	beq	counted
	lwz	7, 116(4)
	and	7, 7, 6
	cmplw	7, 6
	bne	skip
	addi	5, 5, 1
skip:
	lwz	4, 0(4)
	b	next_entry
counted:
	stw	5, 80(1)
	.long	0x48000001	# filled in by the patcher: bl code+0x4538 (unlock)
	lwz	5, 80(1)
	lwz	6, 68(1)
	cmplw	5, 6
	ble	1f
	mr	5, 6				# no more than the caller has room for
1:	cmplwi	5, 0
	beq	2f
	lwz	7, 72(1)
	lbz	8, 0(7)				# first byte: read, write back
	stb	8, 0(7)
	mulli	5, 5, 40
	add	7, 7, 5
	lbz	8, -1(7)			# last byte
	stb	8, -1(7)
2:	.long	0x48000001	# filled in by the patcher: bl code+0x44D8 (the replaced call: lock)
	.long	0x48000000	# filled in by the patcher: b to the word after the site

# ARRAY fbs_touch1_w IN - FILE stage4b.c BASE 0x0 CPU ppc
	.text
# ---- from code+0x5270 (HandleGetFrameBuffers), where D11E4 called the lock: 4-byte entries
# 64(r1) = the caller's room, 68(r1) = output, 72(r1) = free word used for the count.
touch_frame_buffers:
	.long	0x48000001	# filled in by the patcher: bl code+0x44D8 (lock, for the count)
	lwz	3, tocList(rTOC)
	lwz	4, 0(3)
	addi	3, 3, 4				# end mark
	li	5, 0
next_entry:
	cmplw	4, 3
	beq	counted
	addi	5, 5, 1
	lwz	4, 0(4)
	b	next_entry
counted:
	stw	5, 72(1)
	.long	0x48000001	# filled in by the patcher: bl code+0x4538 (unlock)
	lwz	5, 72(1)
	lwz	6, 64(1)
	cmplw	5, 6
	ble	1f
	mr	5, 6
1:	cmplwi	5, 0
	beq	2f
	lwz	7, 68(1)
	lbz	8, 0(7)				# first byte: read, write back
	stb	8, 0(7)
	slwi	5, 5, 2
	add	7, 7, 5
	lbz	8, -1(7)			# last byte
	stb	8, -1(7)
2:	.long	0x48000001	# filled in by the patcher: bl code+0x44D8 (the replaced call: lock)
	.long	0x48000000	# filled in by the patcher: b to the word after the site
