# files_async_record_release: the request record of an asynchronous File Manager call is freed.
#
# File changed:  :System Libraries:Files.
# Patched by:    apply_files_async_record_release() in ../stage4b.c, table asyncrec_words[] (171 words).
#
# What was wrong: every _ePB...Async routine allocates a 24-byte record and nothing freed it.
# Record: +0 queue link, +4 type, +8 implementation, +12 parameter block, +16 completion glue, +20 result,
# +22 flags (bit 0 synchronous: the record is on the caller's stack; bit 1 asynchronous: allocated).
# What the code does: see the four routines below. Most of it is Apple's own instructions in a new order, so read
# the "# MOVED" lines as "Apple's step, at this new place". The free runs on the program's handler task or
# cooperative interrupt task. No frame changes, no growth. DEVIATION from D11E4.
#
# Apple's words are not written here: "# GAP n" = n words left as they are, "# MOVED n [FROM 0x..]" = n of Apple's
# instructions that the table puts at this place (FROM = their old offset; none = a branch with a new distance).

	.set	rSP, 1
	.set	rTOC, 2

# TABLE asyncrec_words IN - FILE stage4b.c BASE 0x19B48 CPU ppc
	.text
	# IORequestIssue, queue not empty: copy the flags to r1+62 BEFORE QHdrEnqueue, because the handler can
	# now free the record before the caller goes on
# MOVED 1 FROM 0x19BA4
	sth	4,62(rSP)
# MOVED 1 FROM 0x19B48
# MOVED 1
	lwz	rTOC,20(rSP)
	cmpwi	3,0
# GAP 8
	# the EndLockedSection assert of this branch is gone
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	# test the copy, not the record
	lhz	4,62(rSP)
	nop

# TABLE asyncrec_words IN - FILE stage4b.c BASE 0x19C98 CPU ppc
# SYM free_record=0x1ACEC
	.text
	# IORequestAsyncTaskHandler: its asserts, written more compactly (test, skip, message, call, TOC reload)
	cmpwi	3,0
	beq	assert1_ok
# MOVED 1 FROM 0x19B90
# MOVED 1 FROM 0x19CAC
# MOVED 1
	lwz	rTOC,20(rSP)
assert1_ok:
# MOVED 3 FROM 0x19CB8
# MOVED 1
	lwz	rTOC,20(rSP)
	cmpwi	3,0
	beq	after_request
# MOVED 1 FROM 0x19B90
# MOVED 1 FROM 0x19CE0
# MOVED 1
	lwz	rTOC,20(rSP)
after_request:
# MOVED 1 FROM 0x19CEC
# MOVED 1
	lwz	rTOC,20(rSP)
	cmpwi	3,0
	beq	next_request
# MOVED 1 FROM 0x19B90
# MOVED 1 FROM 0x19D0C
# MOVED 1
	lwz	rTOC,20(rSP)
next_request:
	# take the next record from the queue
# MOVED 4 FROM 0x19D18
# MOVED 1
# GAP 1
	cmpwi	3,0
	beq	dequeued
# MOVED 1 FROM 0x19B90
# MOVED 1 FROM 0x19D44
# MOVED 1
# GAP 1
dequeued:
# MOVED 2 FROM 0x19D50
# MOVED 2
# MOVED 1 FROM 0x19CEC
# MOVED 1
	lwz	rTOC,20(rSP)
	cmpwi	3,0
	beq	assert4_ok
# MOVED 1 FROM 0x19B90
# MOVED 1 FROM 0x19D88
# MOVED 1
	lwz	rTOC,20(rSP)
assert4_ok:
# MOVED 1 FROM 0x19D50
# MOVED 1 FROM 0x19B48
	# bit 0: a synchronous request?
# MOVED 1
# GAP 1
# MOVED 1 FROM 0x19D50
# MOVED 1 FROM 0x19BA4
	clrlwi.	5,4,31
	beq	asynchronous
	# yes: signal the waiter as before
# MOVED 3 FROM 0x19DD4
# MOVED 1
	lwz	rTOC,20(rSP)
	cmpwi	3,0
	beq	signaled
# MOVED 1 FROM 0x19B90
# MOVED 1 FROM 0x19DFC
# MOVED 1
	lwz	rTOC,20(rSP)
signaled:
	b	next_request
asynchronous:
	# otherwise release the queue lock, and only with bit 1 set post or free the record
# MOVED 1 FROM 0x19CEC
# MOVED 1
	lwz	rTOC,20(rSP)
# MOVED 1 FROM 0x19D50
# MOVED 1 FROM 0x19BA4
# MOVED 1 FROM 0x19ED8
	beq	after_request
	lwz	5,16(3)
	# a completion routine glue at +16: post the record; none: free it
	cmpwi	5,0
	beq	free_it
# MOVED 1
	lwz	rTOC,20(rSP)
	lwz	4,64(rSP)
# MOVED 1 FROM 0x19F18
	li	6,0
# MOVED 1
	lwz	rTOC,20(rSP)
	cmpwi	3,0
	beq	posted
# MOVED 1 FROM 0x19B90
# MOVED 1 FROM 0x19F3C
# MOVED 1
	lwz	rTOC,20(rSP)
posted:
	b	after_request
free_it:
	bl	free_record
	b	after_request

# TABLE asyncrec_words IN - FILE stage4b.c BASE 0x19ED8 CPU ppc
	.text
	# IORequestProcess: no cooperative interrupt is posted here any more. Asynchronous with a completion
	# routine: set +16 and +4 and return
	lwz	6,12(3)
# MOVED 1 FROM 0x19ED8
	beq	no_completion
# MOVED 1 FROM 0x19EE8
	cmpwi	7,0
	beq	no_completion
# MOVED 1 FROM 0x19EF4
	stw	8,16(3)
# MOVED 1 FROM 0x19F04
	sth	11,4(3)
# MOVED 1
no_completion:
	# otherwise +16 = 0 first, then the result into the parameter block
	li	0,0
	stw	0,16(3)
# MOVED 1 FROM 0x19F50
# MOVED 1 FROM 0x19F5C
# MOVED 1
	# the removed posting code
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop

# TABLE asyncrec_words IN - FILE stage4b.c BASE 0x1A06C CPU ppc
# SYM free_record=0x1ACEC
	.text
	# IORequestPerContextCompletionRoutine: store the result, call the completion routine
# MOVED 1 FROM 0x19F50
	lwz	6,12(3)
# MOVED 1 FROM 0x19F5C
	addi	31,rSP,56
# MOVED 2 FROM 0x1A0B8
# MOVED 1
	lwz	rTOC,20(rSP)
# MOVED 1 FROM 0x1A074
	lwz	5,12(5)
# MOVED 1 FROM 0x1A09C
# MOVED 2 FROM 0x1A0A8
# MOVED 1
	lwz	rTOC,20(rSP)
# MOVED 2 FROM 0x1A0B8
# MOVED 1
# GAP 1
	# then free the record; neither it nor the parameter block is read afterwards
# MOVED 1 FROM 0x1A06C
	bl	free_record
# MOVED 5 FROM 0x1A0C8
	nop
	nop
