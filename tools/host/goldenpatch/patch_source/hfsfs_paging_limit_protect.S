# hfsfs_paging_limit_protect: a settable limit on the paging file, and folders protected from delete and move.
#
# File changed:  :System Libraries:HFSFileSystem (PEF, D11E4), after hfsfs_busy_unmount_mark.
# Patched by:    hfspl_patch() in ../stage4b.c; the code is built word by word in hfspl_stubs().
#
# Both are off until their marker file exists (type and creator 'krnl').
#   Paging limit (L19): "Paging Limit" (type 'plim') in the VM Files folder holds the megabytes in its fdLocation,
#   0 = none, at least 128, at most 4095. A scratch file is not extended past the limit; the caller gets
#   dskFulErr. The units in use are counted on ForkExtend, ForkTruncate and the deletion of a scratch file.
#   Protected folders (X4): a folder holding "(Protected)" (type 'prot') cannot be deleted, moved, exchanged or
#   renamed, and neither can what is directly in it; permErr. The marker file itself stays free.
#
# Where: appended to the code section; BASE 0x30000 and the data offset 0x1000 are example values. Sites:
#   0x1A3F4 ForkExtend, first word          "mflr r0"        -> b fork_extend
#   0x1B4D4 ForkTruncate, first word        "mflr r0"        -> b fork_truncate
#   0x01908 MappedFileCloseScratch          bl FileDeallocate -> bl scratch_delete
#   0x0150C MappedFileOpenScratch           "lwz r3,136(r1)" -> bl scratch_open
#   0x04DBC ObjectDelete                    "lwz r6,76(r1)"  -> bl object_delete
#   0x05280 ObjectMove                      "lwz r4,80(r1)"  -> bl object_move
#   0x062FC ObjectExchange                  "lwz r6,72(r1)"  -> bl object_exchange
#   0x07A48 ObjectSetProperties             "lwz r6,120(r1)" -> bl set_properties
# 4 data words: +0 the limit and +4 the use (512-byte units), +8 the dirID of VM Files, +12 its volume.
# A fork: +0x3C its file CB, +0x54/+0x58 its physical size (64 bits). A file CB: +0x28 its catalog iterator, which
# has the parent's dirID at +0x16.

	.set	rSP, 1
	.set	rTOC, 2
	.set	tocData, 0x1000			# example: the data words, relative to r2
	.set	LIMIT, 0
	.set	USED, 4
	.set	VM_DIR, 8
	.set	VM_VOLUME, 12
	.set	FORK_FILE_CB, 0x3C
	.set	FORK_SIZE_HI, 0x54
	.set	FORK_SIZE, 0x58
	.set	CB_ITERATOR, 0x28
	.set	ITER_PARENT, 0x16
	.set	VOL_VCB, 40
	.set	dskFulErr_low, -34		# with "addis 0xF501": 0xF500FFDE
	.set	permErr_low, -54		# 0xF500FFCA

# SYM ForkExtend_next=0x1A3F8
# SYM ForkTruncate_next=0x1B4D8
# SYM FileDeallocate=0x1A360
# SYM CatalogSearch=0x114C8
# SYM MakeIterator=0x11A10
# SYM ObjectDelete_cleanup=0x4FEC
# SYM ObjectMove_cleanup=0x54D0
# SYM ObjectExchange_cleanup=0x65B8
# SYM SetProperties_cleanup=0x7AF4

	.macro	ENTER size
	mflr	0
	stw	0, 8(rSP)
	stwu	rSP, -\size(rSP)
	.endm

	.macro	LEAVE size
	addi	rSP, rSP, \size
	lwz	0, 8(rSP)
	mtlr	0
	.endm

	# a fork that is not a scratch file: run the function as D11E4 does (r0 = return address, as its mflr)
	.macro	AS_BEFORE size, next
	LEAVE	\size
	b	\next
	.endm

	# after the original ran: count what really changed, also on an error
	.macro	COUNT_CHANGE size
	stw	3, 0x4C(rSP)
	lwz	4, 0x3C(rSP)
	bl	units
	lwz	0, 0x48(rSP)
	subf	12, 0, 12
	bl	adjust
	lwz	3, 0x4C(rSP)
	LEAVE	\size
	blr
	.endm

	# end a catalog operation with permErr through its own clean-up
	.macro	REFUSE size, status, cleanup
	li	3, permErr_low
	addis	3, 3, -2815
	addi	rSP, rSP, \size
	stw	3, \status(rSP)
	b	\cleanup
	.endm

	.macro	IMM32 reg, hi, lo
	lis	\reg, \hi
	ori	\reg, \reg, \lo
	.endm

# BUILT stubs IN hfspl_stubs FILE stage4b.c BASE 0x30000 CPU ppc SHA256 c3a32bc3cd8cb0d9b404e34ca309d5439eab4a8682e6952effdc9b2bbd918d3c
	.text
# ForkExtend(volume, fork, flags, new size). Frame: 0x38..0x44 r3..r6, 0x48 units before, 0x4C result.
fork_extend:
	ENTER	0x60
	stw	3, 0x38(rSP)
	stw	4, 0x3C(rSP)
	stw	5, 0x40(rSP)
	stw	6, 0x44(rSP)
	bl	is_scratch_fork
	cmpwi	12, 0
	bne	extend_scratch
	AS_BEFORE 0x60, ForkExtend_next
extend_scratch:
	addi	11, rTOC, tocData
	lwz	10, LIMIT(11)
	cmpwi	10, 0
	beq	extend_count		# no limit
	lwz	9, FORK_SIZE(4)
	cmplw	6, 9
	ble	extend_count		# nothing to add
	subf	8, 9, 6			# bytes wanted
	lwz	7, VOL_VCB(3)
	lwz	7, 72(7)		# the allocation block size, where ForkExtend reads it
	addi	8, 8, -1
	divwu	8, 8, 7
	addi	8, 8, 1			# whole blocks, rounded up
	srwi	7, 7, 9
	mullw	8, 8, 7			# in 512-byte units
	lwz	0, USED(11)
	add	8, 8, 0
	cmplw	8, 10
	ble	extend_count
	li	3, dskFulErr_low
	addis	3, 3, -2815
	LEAVE	0x60
	blr
extend_count:
	bl	units
	stw	12, 0x48(rSP)
	lwz	3, 0x38(rSP)
	lwz	4, 0x3C(rSP)
	lwz	5, 0x40(rSP)
	lwz	6, 0x44(rSP)
	bl	extend_original
	COUNT_CHANGE 0x60
extend_original:
	mflr	0			# the replaced instruction
	b	ForkExtend_next

# ForkTruncate(volume, fork, flags, new size)
fork_truncate:
	ENTER	0x60
	bl	is_scratch_fork
	cmpwi	12, 0
	bne	truncate_scratch
	AS_BEFORE 0x60, ForkTruncate_next
truncate_scratch:
	stw	4, 0x3C(rSP)
	bl	units			# keeps r3..r6
	stw	12, 0x48(rSP)
	bl	truncate_original
	COUNT_CHANGE 0x60
truncate_original:
	mflr	0			# the replaced instruction
	b	ForkTruncate_next

# MappedFileCloseScratch's FileDeallocate(volume, &fileCB): take the file's size off the count.
# Frame: 0x38 r3, 0x3C r4, 0x40 units, 0x44 result, 0x50 the catalog record.
scratch_delete:
	ENTER	0xC0
	stw	3, 0x38(rSP)
	stw	4, 0x3C(rSP)
	li	0, 0
	stw	0, 0x40(rSP)
	lwz	10, 0(4)		# the file CB
	bl	is_scratch_cb
	cmpwi	12, 0
	beq	delete_it
	lwz	4, 0(4)
	lwz	4, CB_ITERATOR(4)
	lwz	11, VOL_VCB(3)
	lwz	3, 0(11)
	addi	5, rSP, 0x50
	bl	CatalogSearch
	cmpwi	3, 0
	bne	delete_it
	lbz	0, 0x50(rSP)
	cmpwi	0, 2			# a file record
	bne	delete_it
	lhz	11, 0x50+30(rSP)	# filPyLen, in two halves
	lhz	12, 0x50+32(rSP)
	slwi	11, 11, 7		# (high << 16) >> 9
	srwi	12, 12, 9
	add	0, 11, 12
	stw	0, 0x40(rSP)
delete_it:
	lwz	3, 0x38(rSP)
	lwz	4, 0x3C(rSP)
	bl	FileDeallocate
	stw	3, 0x44(rSP)
	cmpwi	3, 0
	bne	delete_done
	lwz	0, 0x40(rSP)
	neg	12, 0
	bl	adjust
delete_done:
	lwz	3, 0x44(rSP)
	LEAVE	0xC0
	blr

# MappedFileOpenScratch, after VM Files is found (caller: dirID at 136(r1), volume at 56(r1)): read the limit.
# Frame: 0x38 name, 0x50 iterator, 0x90 record.
scratch_open:
	ENTER	0x100
	lwz	3, 0x100+56(rSP)
	lwz	4, 0x100+136(rSP)
	addi	11, rTOC, tocData
	lwz	0, VM_VOLUME(11)
	cmpwi	0, 0
	bne	have_volume
	stw	3, VM_VOLUME(11)	# the volume of the first scratch file
	stw	4, VM_DIR(11)
	b	read_limit
have_volume:
	cmplw	0, 3
	bne	open_done		# another volume is not counted
	lwz	0, VM_DIR(11)
	cmplw	0, 4
	beq	read_limit
	stw	4, VM_DIR(11)		# a new VM Files folder: start counting again
	li	0, 0
	stw	0, USED(11)
read_limit:
	stw	4, 0x38(rSP)		# the marker's name: parent, "\pPaging Limit"
	IMM32	0, 0x0C50, 0x6167
	stw	0, 0x3C(rSP)
	IMM32	0, 0x696E, 0x6720
	stw	0, 0x40(rSP)
	IMM32	0, 0x4C69, 0x6D69
	stw	0, 0x44(rSP)
	lis	0, 0x7400
	nop
	stw	0, 0x48(rSP)
	addi	3, rSP, 0x38
	li	4, 0
	addi	5, rSP, 0x50
	bl	MakeIterator
	lwz	3, 0x100+56(rSP)
	lwz	11, VOL_VCB(3)
	lwz	3, 0(11)
	addi	4, rSP, 0x50
	addi	5, rSP, 0x90
	bl	CatalogSearch
	li	10, 0			# no limit
	cmpwi	3, 0
	bne	store_limit
	lbz	0, 0x90(rSP)
	cmpwi	0, 2
	bne	store_limit
	lwz	0, 0x94(rSP)
	IMM32	9, 0x706C, 0x696D	# 'plim'
	cmplw	0, 9
	bne	store_limit
	lwz	0, 0x98(rSP)
	IMM32	9, 0x6B72, 0x6E6C	# 'krnl'
	cmplw	0, 9
	bne	store_limit
	lhz	10, 0x90+14(rSP)	# fdLocation (v, h) = the megabytes
	lhz	0, 0x90+16(rSP)
	slwi	10, 10, 16
	or	10, 10, 0
	cmplwi	10, 4095
	ble	capped
	li	10, 4095
capped:
	cmpwi	10, 0
	beq	floored			# 0 = none
	cmplwi	10, 128
	bge	floored
	li	10, 128
floored:
	slwi	10, 10, 11		# megabytes -> units
store_limit:
	addi	11, rTOC, tocData
	stw	10, LIMIT(11)
open_done:
	lwz	3, 0x100+136(rSP)	# the replaced instruction
	LEAVE	0x100
	blr

# ObjectDelete: volume at 64(r1), object at 76, status at 80
object_delete:
	ENTER	0x40
	lwz	3, 0x40+64(rSP)
	lwz	4, 0x40+76(rSP)
	bl	is_protected
	cmpwi	3, 0
	beq	delete_allowed
	REFUSE	0x40, 80, ObjectDelete_cleanup
delete_allowed:
	LEAVE	0x40
	lwz	6, 76(rSP)		# the replaced instruction
	blr

# ObjectMove: volume 68, object 72, status 84
object_move:
	ENTER	0x40
	lwz	3, 0x40+68(rSP)
	lwz	4, 0x40+72(rSP)
	bl	is_protected
	cmpwi	3, 0
	beq	move_allowed
	REFUSE	0x40, 84, ObjectMove_cleanup
move_allowed:
	LEAVE	0x40
	lwz	4, 80(rSP)		# the replaced instruction
	blr

# ObjectExchange: volume 64, objects 72 and 76, status 80
object_exchange:
	ENTER	0x40
	lwz	3, 0x40+64(rSP)
	lwz	4, 0x40+72(rSP)
	bl	is_protected
	cmpwi	3, 0
	bne	exchange_refused
	lwz	3, 0x40+64(rSP)
	lwz	4, 0x40+76(rSP)
	bl	is_protected
	cmpwi	3, 0
	beq	exchange_allowed
exchange_refused:
	REFUSE	0x40, 80, ObjectExchange_cleanup
exchange_allowed:
	LEAVE	0x40
	lwz	6, 72(rSP)		# the replaced instruction
	blr

# ObjectSetProperties: volume 64, object 68, status 80, the request at 120. Only a list that holds the
# 'fmgr'/'onam' (rename) property is checked; the entries are found as the handler finds them.
set_properties:
	ENTER	0x40
	lwz	5, 0x40+120(rSP)
	lwz	6, 32(5)		# number of properties
	cmpwi	6, 0
	beq	properties_allowed
	cmplwi	6, 0x7FFF
	ble	.+8
	li	6, 0x7FFF
	lhz	7, 6(5)
	add	7, 5, 7
	lwz	8, 36(5)
	add	7, 7, 8
	addi	7, 7, 28		# the first entry
	mtctr	6
property_loop:
	lwz	8, 0(7)
	IMM32	9, 0x666D, 0x6772	# 'fmgr'
	cmplw	8, 9
	bne	next_property
	lwz	8, 4(7)
	IMM32	9, 0x6F6E, 0x616D	# 'onam'
	cmplw	8, 9
	beq	renaming
next_property:
	addi	7, 7, 28
	bdnz	property_loop
	b	properties_allowed
renaming:
	lwz	3, 0x40+64(rSP)
	lwz	4, 0x40+68(rSP)
	bl	is_protected
	cmpwi	3, 0
	beq	properties_allowed
	REFUSE	0x40, 80, SetProperties_cleanup
properties_allowed:
	LEAVE	0x40
	lwz	6, 120(rSP)		# the replaced instruction
	blr

# r3 = 1 if the object (r4: its CB) on the volume (r3) is protected.
# Frame: 0x38 catalog, 0x3C record type, 0x40 its own dirID, 0x44 the marker search's return address,
# 0x48 iterator pointer, 0x50 name, 0x60 iterator, 0xA0 record.
is_protected:
	ENTER	0x110
	cmpwi	4, 0
	beq	not_protected
	lwz	4, CB_ITERATOR(4)
	cmpwi	4, 0
	beq	not_protected
	stw	4, 0x48(rSP)
	lwz	11, VOL_VCB(3)
	lwz	3, 0(11)
	stw	3, 0x38(rSP)
	addi	5, rSP, 0xA0
	bl	CatalogSearch
	cmpwi	3, 0
	bne	not_protected
	lbz	0, 0xA0(rSP)
	stw	0, 0x3C(rSP)
	lhz	9, 0xA0+6(rSP)		# a folder record's dirDirID
	lhz	0, 0xA0+8(rSP)
	slwi	9, 9, 16
	or	9, 9, 0
	stw	9, 0x40(rSP)
	lwz	0, 0x3C(rSP)
	cmpwi	0, 2
	bne	not_the_marker
	lwz	0, 0xA4(rSP)		# a file of type 'prot', creator 'krnl', is the marker: free
	IMM32	9, 0x7072, 0x6F74
	cmplw	0, 9
	bne	not_the_marker
	lwz	0, 0xA8(rSP)
	IMM32	9, 0x6B72, 0x6E6C
	cmplw	0, 9
	beq	not_protected
not_the_marker:
	lwz	4, 0x48(rSP)
	lhz	3, ITER_PARENT(4)	# is it in a protected folder?
	lhz	0, ITER_PARENT+2(4)
	slwi	3, 3, 16
	or	3, 3, 0
	bl	has_marker
	cmpwi	3, 0
	bne	protected
	lwz	0, 0x3C(rSP)
	cmpwi	0, 1
	bne	not_protected		# not a folder
	lwz	3, 0x40(rSP)		# is it a protected folder itself?
	bl	has_marker
	cmpwi	3, 0
	bne	protected
not_protected:
	li	3, 0
	b	protected_end
protected:
	li	3, 1
protected_end:
	LEAVE	0x110
	blr

# r3 = 1 if the folder (r3: its dirID) holds the marker; runs in is_protected's frame
has_marker:
	mflr	0
	stw	0, 0x44(rSP)
	stw	3, 0x50(rSP)
	IMM32	0, 0x0B28, 0x5072	# "\p(Protected)"
	stw	0, 0x54(rSP)
	IMM32	0, 0x6F74, 0x6563
	stw	0, 0x58(rSP)
	IMM32	0, 0x7465, 0x6429
	stw	0, 0x5C(rSP)
	addi	3, rSP, 0x50
	li	4, 0
	addi	5, rSP, 0x60
	bl	MakeIterator
	lwz	3, 0x38(rSP)
	addi	4, rSP, 0x60
	addi	5, rSP, 0xA0
	bl	CatalogSearch
	cmpwi	3, 0
	bne	no_marker
	lbz	0, 0xA0(rSP)
	cmpwi	0, 2
	bne	no_marker
	lwz	0, 0xA4(rSP)
	IMM32	9, 0x7072, 0x6F74	# 'prot'
	cmplw	0, 9
	bne	no_marker
	lwz	0, 0xA8(rSP)
	IMM32	9, 0x6B72, 0x6E6C	# 'krnl'
	cmplw	0, 9
	bne	no_marker
	li	3, 1
	b	has_marker_end
no_marker:
	li	3, 0
has_marker_end:
	lwz	0, 0x44(rSP)
	mtlr	0
	blr

# the fork's physical size in 512-byte units: r4 = fork, out r12
units:
	lwz	11, FORK_SIZE_HI(4)
	lwz	12, FORK_SIZE(4)
	slwi	11, 11, 23
	srwi	12, 12, 9
	or	12, 12, 11
	blr

# r12 = 1 if the fork (r4), or the file CB (r10, second entry), belongs to a file in VM Files of volume r3
is_scratch_fork:
	lwz	10, FORK_FILE_CB(4)
is_scratch_cb:
	addi	11, rTOC, tocData
	lwz	12, VM_DIR(11)
	cmpwi	12, 0
	beq	not_scratch		# no scratch file opened yet
	lwz	0, VM_VOLUME(11)
	cmplw	0, 3
	bne	not_scratch
	cmpwi	10, 0
	beq	not_scratch
	lwz	10, CB_ITERATOR(10)
	cmpwi	10, 0
	beq	not_scratch
	lhz	9, ITER_PARENT(10)	# its parent folder
	lhz	0, ITER_PARENT+2(10)
	slwi	9, 9, 16
	or	9, 9, 0
	cmplw	9, 12
	bne	not_scratch
	li	12, 1
	blr
not_scratch:
	li	12, 0
	blr

# used += r12 (signed), never below 0
adjust:
	addi	11, rTOC, tocData
	lwz	0, USED(11)
	add	0, 0, 12
	cmpwi	0, 0
	bge	adjust_store
	li	0, 0
adjust_store:
	stw	0, USED(11)
	blr
