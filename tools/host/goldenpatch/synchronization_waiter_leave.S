# synchronization_waiter_leave: appended code of the Synchronization library (code section offset 0x2520).
# Not part of the build: the words below are what stage4b.c holds as sync_stub_words[] (see gen_sync_words.sh).
# Registers/frames: EnterWriteLockedSection frame 80 (lock 104(r1), error of the wait 64(r1), flags 60/61(r1), events 76(r1)); EnterReadLockedSection frame 64 (lock 88(r1), error 56(r1), 60(r1) chain-wake flag byte, 61(r1) pass counter byte).
# External addresses (linker --defsym in gen_sync_words.sh): W_TIMEOUT=0xA14, D_SKIP=0x9B0, D_CALL=0x970, R_CHAIN_RET=0xF98, W_WAIT_RET=0x9E8, ENTER_CS=0x420, EXIT_CS=0x588, SETEV=0x23D0, DIS_SW=0x2358, DIS_CO=0x23A0, EN_SW=0x2388, EN_CO=0x23B8, W_TAIL=0xA6C, W_RET=0xAB0, R_INIT_RET=0xE78, R_GATE_TAKE=0xEBC, R_GATE_WAIT=0xED0, R_WAIT_RET=0xF2C, R_TAIL=0xF58, R_DEC_RET=0xF8C, R_RET=0xF98
	.text
	.globl _start
_start:
# ---- WL: EnterWriteLockedSection, the wait returned (site 0xA0C). -2415 (time-out) goes on as after a wake: the success tail
#      (count out, gate again); every other error leaves the count and returns the error
WL:	lwz 3,64(1)
	cmpwi 3,-2415
	bne WL_NT
	b W_TIMEOUT
WL_NT:	cmpwi 3,-2401
	beq WL_GONE
	cmpwi 3,-2419
	bne WL_ERR
WL_GONE:
	b W_RET
WL_ERR:	lbz 4,61(1)
	cmpwi 4,0
	beq 1f
	bl DIS_SW
	lwz 2,20(1)
1:	lbz 4,60(1)
	cmpwi 4,0
	beq 2f
	bl DIS_CO
	lwz 2,20(1)
2:	li 7,0
	stw 7,76(1)
	lwz 3,104(1)
	li 4,1
	bl ENTER_CS
	cmpwi 3,0
	bne WL_EN
	lwz 5,104(1)
	lhz 6,14(5)
	cmpwi 6,0
	beq 3f
	addi 6,6,-1
	sth 6,14(5)
3:	cmpwi 6,0
	bne WL_CLOSE
	lhz 8,12(5)
	cmpwi 8,0
	bne WL_CLOSE
	lhz 8,18(5)
	cmpwi 8,0
	beq WL_CLOSE
	li 7,0x2000
	stw 7,76(1)
WL_CLOSE:
	lwz 3,104(1)
	bl EXIT_CS
WL_EN:	lbz 4,60(1)
	cmpwi 4,0
	beq 4f
	bl EN_CO
	lwz 2,20(1)
4:	lbz 4,61(1)
	cmpwi 4,0
	beq 5f
	bl EN_SW
	lwz 2,20(1)
5:	lwz 7,76(1)
	cmpwi 7,0
	beq WL_RET
	lwz 5,104(1)
	lwz 3,4(5)
	mr 4,7
	bl SETEV
	lwz 2,20(1)
WL_RET:	lwz 3,64(1)
	b W_RET
# ---- RL: EnterReadLockedSection, error of the wait (site 0xF50)
RL:	lwz 3,56(1)
	cmpwi 3,-2415
	bne RL_NT
	li 5,3
	stb 5,61(1)
	b R_TAIL
RL_NT:	cmpwi 3,-2401
	beq RL_GONE
	cmpwi 3,-2419
	bne RL_LEAVE
RL_GONE:
	b R_RET
RL_LEAVE:
	lwz 3,88(1)
	li 4,1
	bl ENTER_CS
	cmpwi 3,0
	bne RL_RET
	lwz 5,88(1)
	lhz 6,18(5)
	cmpwi 6,0
	beq 6f
	addi 6,6,-1
	sth 6,18(5)
6:	lwz 3,88(1)
	bl EXIT_CS
RL_RET:	lwz 3,56(1)
	b R_RET
# ---- WB: EnterWriteLockedSection, every write wait is bounded to 1000 ms (site 0x9E0, replaces the two words that load 0x7FFFFFFF)
WB:	li 4,1000
	b W_WAIT_RET
# ---- W2: EnterWriteLockedSection success tail, decrement with a zero check (site 0xA64)
W2:	cmpwi 6,0
	beq W_TAIL
	addi 6,6,-1
	sth 6,14(5)
	b W_TAIL
# ---- R0: EnterReadLockedSection prologue (site 0xE74): the pass counter starts at 0
R0:	stb 4,95(1)
	li 5,0
	stb 5,61(1)
	b R_INIT_RET
# ---- R1: EnterReadLockedSection, every wait is bounded to 1000 ms (site 0xF24, replaces the two words that load 0x7FFFFFFF)
R1:	li 4,1000
	b R_WAIT_RET
# ---- R3: EnterReadLockedSection gate, a writer is counted and nobody writes (site 0xEB8, bne cr6): the count is taken as
#      stale only after three passes through the wait (a time-out counts as three) and when nobody reads
R3:	lbz 5,61(1)
	cmpwi 5,3
	blt R_GATE_WAIT
	lwz 5,88(1)
	lhz 6,16(5)
	cmpwi 6,0
	bne R_GATE_WAIT
	li 6,0
	sth 6,14(5)
	b R_GATE_TAKE
# ---- R4: EnterReadLockedSection success tail (site 0xF84): count the pass, take the count out (never below 0)
R4:	lbz 7,61(1)
	cmpwi 7,3
	bge 7f
	addi 7,7,1
	stb 7,61(1)
7:	cmpwi 6,0
	beq R_DEC_RET
	addi 6,6,-1
	sth 6,18(5)
	b R_DEC_RET
# ---- RC: EnterReadLockedSection took the lock (site 0xECC, the branch to the exit): when readers wait, one more is woken
#      (chain wake; EndWrite and ChangeWriteLockToReadLock wake only one reader), after the critical section is left
RC:	lwz 5,88(1)
	lhz 6,18(5)
	li 7,0
	cmpwi 6,0
	beq 8f
	li 7,1
8:	stb 7,60(1)
	lwz 3,88(1)
	bl EXIT_CS
	stw 3,56(1)
	lbz 7,60(1)
	cmpwi 7,0
	beq 9f
	lwz 5,88(1)
	lwz 3,4(5)
	li 4,0x2000
	bl SETEV
	lwz 2,20(1)
9:	lwz 3,56(1)
	b R_CHAIN_RET
# ---- D1: EnterWriteLockedSection with option 2, readers hold (nobody to boost: writer id 0): wait without SetTaskPriority (site 0x96C)
D1:	lwz 3,8(4)
	cmpwi 3,0
	beq D_SKIP
	b D_CALL
