# synchronization_waiter_leave (F-82): the read/write lock no longer keeps counting waiters that are gone.
#
# File changed:  :System Libraries:Synchronization (PEF, D11E4), EnterWriteLockedSection and
#                EnterReadLockedSection.
# Patched by:    sync_patch() in ../stage4b.c, which holds these words as sync_words[].
#
# What was wrong: a waiter counts itself in, waits on the lock's event group and counts itself out only when the
# wait returns normally. A wait that returns an error, or a task ended inside the wait, left the count raised.
# A stale write-waiter count keeps every later reader asleep. Also, SetEvents with the library's option wakes only
# one waiter per call, so a second sleeping reader could sleep for ever.
#
# What this code does:
#   - a reader that takes the lock wakes one more waiting reader (chain wake, RC);
#   - a wait that returns an error other than time-out or a deleted group takes its count out again;
#   - every wait is bounded to 1000 ms, and a time-out goes on as after a wake;
#   - a reader that has gone through three such passes with writers counted but nobody writing or reading takes the
#     write-waiter count as stale, clears it and takes the lock (R3);
#   - with lock option 2, a writer waiting behind readers no longer sets the priority of writer ID 0 (D1).
# TryBeginReadLockedSection is not healed.
#
# The code is appended at code+0x2520. Each routine is reached from one site, which the patcher writes (a branch,
# for R3 a "bne cr6"); sites are listed at each label.
#
# Lock: +4 event group, +8 writer ID, +12 write nesting (halfword), +14 write waiters, +16 readers, +18 read
# waiters. Event bits: 0x4000 writers, 0x2000 readers.
# Write frame (80 bytes): lock 104(r1), wait's error 64(r1), flag bytes 60/61(r1), events to set 76(r1).
# Read frame (64 bytes): lock 88(r1), wait's error 56(r1), chain-wake flag byte 60(r1), pass counter byte 61(r1).
# The names of the four interrupt routines (DIS_SW, DIS_CO, EN_SW, EN_CO) are this file's labels; their real names
# are not recorded here.

	.set	rSP, 1
	.set	rTOC, 2
	.set	SAVE_TOC, 20

	.set	W_LOCK, 104
	.set	W_ERR, 64
	.set	W_FLAG_CO, 60
	.set	W_FLAG_SW, 61
	.set	W_EVENTS, 76
	.set	R_LOCK, 88
	.set	R_ERR, 56
	.set	R_CHAIN, 60
	.set	R_PASSES, 61

	.set	LK_GROUP, 4
	.set	LK_WRITER, 8
	.set	LK_NESTING, 12
	.set	LK_WWAIT, 14
	.set	LK_READERS, 16
	.set	LK_RWAIT, 18

	.set	EV_READERS, 0x2000
	.set	errTimeout, -2415
	.set	errGroupDeleted, -2401	# both mean a deleted group: returned at once,
	.set	errGroupGone, -2419		# the lock may already be freed
	.set	WAIT_MS, 1000
	.set	STALE_PASSES, 3

# SYM ENTER_CS=0x420
# SYM EXIT_CS=0x588
# SYM D_CALL=0x970
# SYM D_SKIP=0x9B0
# SYM W_WAIT_RET=0x9E8
# SYM W_TIMEOUT=0xA14
# SYM W_TAIL=0xA6C
# SYM W_RET=0xAB0
# SYM R_INIT_RET=0xE78
# SYM R_GATE_TAKE=0xEBC
# SYM R_GATE_WAIT=0xED0
# SYM R_WAIT_RET=0xF2C
# SYM R_TAIL=0xF58
# SYM R_DEC_RET=0xF8C
# SYM R_RET=0xF98
# SYM R_CHAIN_RET=0xF98
# SYM DIS_SW=0x2358
# SYM EN_SW=0x2388
# SYM DIS_CO=0x23A0
# SYM EN_CO=0x23B8
# SYM SETEV=0x23D0

# ARRAY sync_words IN - FILE stage4b.c BASE 0x2520 CPU ppc
	.text

# ---- WL: from code+0xA0C, the write wait returned
# A time-out goes on like a wake (the success tail counts out and tries the gate again). A deleted group returns
# at once, as before. Any other error (-2417, task being terminated) counts this waiter out and returns it.
write_wait_returned:
	lwz	3, W_ERR(rSP)
	cmpwi	3, errTimeout
	bne	w_not_timeout
	b	W_TIMEOUT
w_not_timeout:
	cmpwi	3, errGroupDeleted
	beq	w_gone
	cmpwi	3, errGroupGone
	bne	w_leave
w_gone:
	b	W_RET

	# disable the interrupts again, as the success tail does, for the critical section
w_leave:
	lbz	4, W_FLAG_SW(rSP)
	cmpwi	4, 0
	beq	1f
	bl	DIS_SW
	lwz	rTOC, SAVE_TOC(rSP)
1:	lbz	4, W_FLAG_CO(rSP)
	cmpwi	4, 0
	beq	2f
	bl	DIS_CO
	lwz	rTOC, SAVE_TOC(rSP)
2:	li	7, 0				# no events to set so far
	stw	7, W_EVENTS(rSP)
	lwz	3, W_LOCK(rSP)
	li	4, 1
	bl	ENTER_CS
	cmpwi	3, 0
	bne	w_reenable			# the section was not entered: leave the count alone

	# count out, never below zero
	lwz	5, W_LOCK(rSP)
	lhz	6, LK_WWAIT(5)
	cmpwi	6, 0
	beq	3f
	addi	6, 6, -1
	sth	6, LK_WWAIT(5)
	# if this was the last writer waiting and nobody writes, waiting readers must be woken
3:	cmpwi	6, 0
	bne	w_close
	lhz	8, LK_NESTING(5)
	cmpwi	8, 0
	bne	w_close
	lhz	8, LK_RWAIT(5)
	cmpwi	8, 0
	beq	w_close
	li	7, EV_READERS
	stw	7, W_EVENTS(rSP)
w_close:
	lwz	3, W_LOCK(rSP)
	bl	EXIT_CS

w_reenable:
	lbz	4, W_FLAG_CO(rSP)
	cmpwi	4, 0
	beq	4f
	bl	EN_CO
	lwz	rTOC, SAVE_TOC(rSP)
4:	lbz	4, W_FLAG_SW(rSP)
	cmpwi	4, 0
	beq	5f
	bl	EN_SW
	lwz	rTOC, SAVE_TOC(rSP)
	# wake a reader after the critical section has been left
5:	lwz	7, W_EVENTS(rSP)
	cmpwi	7, 0
	beq	w_return
	lwz	5, W_LOCK(rSP)
	lwz	3, LK_GROUP(5)
	mr	4, 7
	bl	SETEV
	lwz	rTOC, SAVE_TOC(rSP)
w_return:
	lwz	3, W_ERR(rSP)
	b	W_RET

# ---- RL: from code+0xF50, the read wait returned with an error
read_wait_returned:
	lwz	3, R_ERR(rSP)
	cmpwi	3, errTimeout
	bne	r_not_timeout
	# a time-out counts as all three passes
	li	5, STALE_PASSES
	stb	5, R_PASSES(rSP)
	b	R_TAIL
r_not_timeout:
	cmpwi	3, errGroupDeleted
	beq	r_gone
	cmpwi	3, errGroupGone
	bne	r_leave
r_gone:
	b	R_RET
	# any other error: count this reader out and return the error
r_leave:
	lwz	3, R_LOCK(rSP)
	li	4, 1
	bl	ENTER_CS
	cmpwi	3, 0
	bne	r_return
	lwz	5, R_LOCK(rSP)
	lhz	6, LK_RWAIT(5)
	cmpwi	6, 0
	beq	6f
	addi	6, 6, -1
	sth	6, LK_RWAIT(5)
6:	lwz	3, R_LOCK(rSP)
	bl	EXIT_CS
r_return:
	lwz	3, R_ERR(rSP)
	b	R_RET

# ---- WB: from code+0x9E0, bound every write wait
# The branch stands on the first of the two instructions that load "wait for ever"; the second is jumped over.
write_wait_bound:
	li	4, WAIT_MS
	b	W_WAIT_RET

# ---- W2: from code+0xA64, write waiter counted out after a wake (r6 = count, r5 = lock)
# The replaced instruction was the decrement; do it only while the count is above zero.
write_count_out:
	cmpwi	6, 0
	beq	W_TAIL
	addi	6, 6, -1
	sth	6, LK_WWAIT(5)
	b	W_TAIL

# ---- R0: from code+0xE74, read prologue: the pass counter starts at zero
read_prologue:
	stb	4, 95(rSP)			# the replaced instruction
	li	5, 0
	stb	5, R_PASSES(rSP)
	b	R_INIT_RET

# ---- R1: from code+0xF24, bound every read wait (the second loading instruction is jumped over, as in WB)
read_wait_bound:
	li	4, WAIT_MS
	b	R_WAIT_RET

# ---- R3: from code+0xEB8 (bne cr6), the gate: writers are counted and nobody writes
# Take the count as stale only after three passes and only when nobody reads. A live writer that is counted out
# wrongly wakes by its own time-out and counts itself in again, so a wrong reset costs only time.
read_gate_stale:
	lbz	5, R_PASSES(rSP)
	cmpwi	5, STALE_PASSES
	blt	R_GATE_WAIT
	lwz	5, R_LOCK(rSP)
	lhz	6, LK_READERS(5)
	cmpwi	6, 0
	bne	R_GATE_WAIT
	li	6, 0
	sth	6, LK_WWAIT(5)
	b	R_GATE_TAKE

# ---- R4: from code+0xF84, read waiter counted out (r6 = count, r5 = lock): count the pass, never go below zero
read_count_out:
	lbz	7, R_PASSES(rSP)
	cmpwi	7, STALE_PASSES
	bge	7f
	addi	7, 7, 1
	stb	7, R_PASSES(rSP)
7:	cmpwi	6, 0
	beq	R_DEC_RET
	addi	6, 6, -1
	sth	6, LK_RWAIT(5)
	b	R_DEC_RET

# ---- RC: from code+0xECC, a reader has taken the lock: wake one more waiting reader
# Replaces the branch to the exit path, so the critical section is left here. The flag is read before leaving
# it; SetEvents runs after.
read_chain_wake:
	lwz	5, R_LOCK(rSP)
	lhz	6, LK_RWAIT(5)
	li	7, 0
	cmpwi	6, 0
	beq	8f
	li	7, 1
8:	stb	7, R_CHAIN(rSP)
	lwz	3, R_LOCK(rSP)
	bl	EXIT_CS
	stw	3, R_ERR(rSP)			# keep the exit's result across SetEvents
	lbz	7, R_CHAIN(rSP)
	cmpwi	7, 0
	beq	9f
	lwz	5, R_LOCK(rSP)
	lwz	3, LK_GROUP(5)
	li	4, EV_READERS
	bl	SETEV
	lwz	rTOC, SAVE_TOC(rSP)
9:	lwz	3, R_ERR(rSP)
	b	R_CHAIN_RET

# ---- D1: from code+0x96C, option 2 writer behind readers: with writer ID 0 there is nobody to boost
skip_boost_without_writer:
	lwz	3, LK_WRITER(4)			# the replaced instruction
	cmpwi	3, 0
	beq	D_SKIP
	b	D_CALL

	nop					# padding at the end of the array
