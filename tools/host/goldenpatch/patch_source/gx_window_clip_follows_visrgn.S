# gx_window_clip_follows_visrgn (F-72): QuickDraw GX notices that another program's window now covers yours.
#
# File changed:  :System Libraries:GXCoreGraphics (PEF, D11E4), function GXDrawShape.
# Patched by:    gxclip_patch() in ../stage4b.c, which holds these words as gxclip_code[].
#
# What was wrong: GX keeps the clip of a window's view port until GXUpdateGrafPort reports a change. Windows calls
# it in the process that causes the change, but GXCoreGraphics' data is per process: the notice finds neither a
# client nor the window record there and is dropped, so the drawing program paints over the front window.
#
# What this code does: GXDrawShape, before it compares the change seeds, calls this appended routine (bl at
# code+0xBC460). For each view port of the drawn transform, and each of its parents, that belongs to a window with
# a record in the current client's list, it makes a signature of the window's visRgn, contRgn, portRect and bounds
# origin. A signature that differs from the one kept in the record's unused fifth word (+16) invalidates the view
# port as GXUpdateGrafPort(0, window) does. It only reads the window and its regions and allocates nothing.
# Only windows being drawn into are read: a disposed window is never reported to GXCoreGraphics, so other records
# may point at freed memory.
#
# The code is appended at code+0xFA348 (the old end of the code section).
# Record layouts below are read from the instructions; the structure and field names of GX are not recorded.
# Registers: r26 window, r27 parent steps left, r28 view port, r29 view ports left, r30 current client,
# r31 next entry of the transform's view port list, r10 signature. Frame: 96 bytes, r26..r31 at 72..92(r1).
# The caller's frame holds the drawn transform at 68(r1). CTR, LR, cr0 and the volatile registers are used.

	.set	rTOC, 2
	.set	rWindow, 26
	.set	rSteps, 27
	.set	rPort, 28
	.set	rLeft, 29
	.set	rClient, 30
	.set	rList, 31
	.set	rSig, 10

	.set	CALLER_TRANSFORM, 68
	.set	SAVE_LR, 8
	.set	FRAME, 96
	.set	SAVE_R26, 72

	.set	tocCurrentClient, -3692		# pointer to the current GX client
	.set	tocReplaced, -9260		# what the replaced instruction loads

	.set	XFORM_PORT_COUNT, 78
	.set	XFORM_PORT_LIST, 80
	.set	CLIENT_PORTS, 8
	.set	CLIENT_WINDOWS, 28
	.set	PORT_FLAGS, 4
	.set	PORT_REF, 20			# compared with the entries of the transform's list
	.set	PORT_NEXT, 32
	.set	PORT_WINDOW, 168
	.set	REC_NEXT, 0
	.set	REC_PORT_REF, 4
	.set	REC_WINDOW, 8
	.set	REC_SIGNATURE, 16
	.set	WIN_PIXMAP, 2			# color port: PixMapHandle
	.set	WIN_ROWBYTES, 6			# old port: portBits.rowBytes (high bit set: color port)
	.set	WIN_BOUNDS, 8			# old port: portBits.bounds.topLeft
	.set	PIXMAP_BOUNDS, 6
	.set	WIN_RECT, 16			# portRect, two words
	.set	WIN_VISRGN, 24
	.set	WIN_CONTRGN, 118
	.set	MAX_DEPTH, 16			# a bound on the walk up the parents
	.set	RGN_MIN, 10			# smallest legal rgnSize

# ARRAY gxclip_code IN - FILE stage4b.c BASE 0xFA348 CPU ppc
	.text
# ---- entry from code+0xBC460 (in GXDrawShape)
clip_check:
	mflr	0
	stw	0, SAVE_LR(1)
	lwz	3, CALLER_TRANSFORM(1)		# read before the frame moves r1
	stwu	1, -FRAME(1)
	stw	rWindow, SAVE_R26(1)
	stw	rSteps, SAVE_R26+4(1)
	stw	rPort, SAVE_R26+8(1)
	stw	rLeft, SAVE_R26+12(1)
	stw	rClient, SAVE_R26+16(1)
	stw	rList, SAVE_R26+20(1)

	# nothing to do without a transform or a client
	cmplwi	3, 0
	beq	done
	lwz	4, tocCurrentClient(rTOC)
	lwz	rClient, 0(4)
	cmplwi	rClient, 0
	beq	done
	lha	rLeft, XFORM_PORT_COUNT(3)
	addi	rList, 3, XFORM_PORT_LIST

next_port:
	cmpwi	rLeft, 0
	ble	done
	addi	rLeft, rLeft, -1
	lwz	5, 0(rList)
	addi	rList, rList, 4

	# find the client's view port with that reference
	lwz	rPort, CLIENT_PORTS(rClient)
find_port:
	cmplwi	rPort, 0
	beq	next_port
	lwz	6, PORT_REF(rPort)
	cmpw	6, 5
	beq	found_port
	lwz	rPort, PORT_NEXT(rPort)
	b	find_port

found_port:
	li	rSteps, MAX_DEPTH

	# one step of the chain: this view port, later its parents
chain:
	lwz	rWindow, PORT_WINDOW(rPort)
	cmplwi	rWindow, 0
	beq	parent				# no window
	andi.	0, rWindow, 1
	bne	parent				# an odd address is not a window
	lwz	7, CLIENT_WINDOWS(rClient)

	# the window record for this window and this view port
find_record:
	cmplwi	7, 0
	beq	parent
	lwz	8, REC_WINDOW(7)
	cmplw	8, rWindow
	bne	next_record
	lwz	8, REC_PORT_REF(7)
	lwz	9, PORT_REF(rPort)
	cmpw	8, 9
	beq	found_record
next_record:
	lwz	7, REC_NEXT(7)
	b	find_record

	# build the signature of what decides the clip
found_record:
	li	rSig, 0
	lwz	3, WIN_VISRGN(rWindow)
	bl	mix_region
	lwz	3, WIN_CONTRGN(rWindow)
	bl	mix_region
	lwz	4, WIN_RECT(rWindow)
	bl	mix
	lwz	4, WIN_RECT+4(rWindow)
	bl	mix

	# the bounds origin: in the port itself for an old port, in the PixMap for a color port
	lha	4, WIN_ROWBYTES(rWindow)
	cmpwi	4, 0
	lwz	4, WIN_BOUNDS(rWindow)
	bge	have_origin
	lwz	5, WIN_PIXMAP(rWindow)		# color port; r4 stays if a handle is nil
	cmplwi	5, 0
	beq	have_origin
	lwz	5, 0(5)
	cmplwi	5, 0
	beq	have_origin
	lwz	4, PIXMAP_BOUNDS(5)
have_origin:
	bl	mix

	# same as last time: leave the view port alone
	lwz	8, REC_SIGNATURE(7)
	cmpw	8, rSig
	beq	parent
	stw	rSig, REC_SIGNATURE(7)

	# do what GXUpdateGrafPort(0, window) does: InvalidatePort and flag bit 0
	mr	3, rPort
	.long	0x48000001	# filled in by the patcher: bl code+0x939DC (InvalidatePort)
	lbz	4, PORT_FLAGS(rPort)
	ori	4, 4, 1
	stb	4, PORT_FLAGS(rPort)

parent:
	addic.	rSteps, rSteps, -1
	beq	next_port
	mr	3, rPort
	.long	0x48000001	# filled in by the patcher: bl code+0xF40F4 (glue for GXMemory's _UnscrambleMaster)
	lwz	rTOC, 20(1)			# the glue changed the TOC register
	lwz	rPort, -4(3)			# the parent view port
	cmplwi	rPort, 0
	bne	chain
	b	next_port

done:
	lwz	rWindow, SAVE_R26(1)
	lwz	rSteps, SAVE_R26+4(1)
	lwz	rPort, SAVE_R26+8(1)
	lwz	rLeft, SAVE_R26+12(1)
	lwz	rClient, SAVE_R26+16(1)
	lwz	rList, SAVE_R26+20(1)
	addi	1, 1, FRAME
	lwz	0, SAVE_LR(1)
	mtlr	0
	lwz	3, tocReplaced(rTOC)		# the replaced instruction
	blr

# mix_region(r3 = RgnHandle): adds the region's halfwords to the signature in r10. Uses r3, r4, r5, CTR.
# A nil handle mixes in 1, a nil master pointer 2, so that these states differ from any region.
mix_region:
	li	4, 1
	cmplwi	3, 0
	beq	mix
	lwz	3, 0(3)
	li	4, 2
	cmplwi	3, 0
	beq	mix
	lhz	5, 0(3)				# rgnSize in bytes
	cmplwi	5, RGN_MIN
	blt	bad_size
	cmplwi	5, 32767
	ble	size_ok
bad_size:
	li	5, RGN_MIN			# never walk further than the shortest region
size_ok:
	srwi	5, 5, 1
	mtctr	5
next_half:
	lhz	4, 0(3)
	addi	3, 3, 2
	mulli	rSig, rSig, 33
	add	rSig, rSig, 4
	bdnz	next_half
	blr

# mix(r4): signature = signature * 33 + r4
mix:
	mulli	rSig, rSig, 33
	add	rSig, rSig, 4
	blr

	nop					# padding at the end of the array
