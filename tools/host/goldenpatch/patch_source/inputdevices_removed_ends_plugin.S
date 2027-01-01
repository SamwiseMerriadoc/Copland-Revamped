# inputdevices_removed_ends_plugin (B4 2.10): taking an input device away ends its plug-in.
#
# File changed:  :Hardware Support:InputDevicesServer (PEF, D11E4).
# Patched by:    indev_patch() in ../stage4b.c; the words are code[] in indev_code().
#
# What was wrong: the server's read lock was held around a whole request, also while a plug-in's GetEvents waits for
# input, so "added" and "removed" (write lock) waited for input from some other device. The removal compared the
# wrong field and never found a record, and it kept the write lock for ever when it found none.
#
# What this code does (deviations from D11E4):
#   - a plug-in is called without the lock; the device record grows from 360 to 368 bytes: +360 the plug-in's
#     connection, +364 a word with the number of calls in the plug-in and, in its top bit, "removed";
#   - a new record goes on the list under the write lock;
#   - the removal finds the record by the device's node (record+0x130) and releases the lock also if there is none;
#   - after the record is off the list: the plug-in's Terminate, then "removed" is set. Whoever then finds no call
#     in the plug-in (the removal, or else the last call to come back) unloads the plug-in, deletes the server's
#     registry entry for the device and frees the record, once. A removable device's Terminate must therefore end a
#     waiting GetEvents.
#
# Where: the file may not grow beyond its allocation, so 93 words are appended to the code section and 46 are
# written over the end of D11E4's removal (code+0x12AC..0x1363), which nothing else reaches. The blocks:
#   set_up, find, no_record   array words 0..46     appended (BASE counts from the first appended word)
#   record_off_list           words 47..67          code+0x12AC
#   call_plugin               words 68..113         appended, at +0xBC
#   teardown                  words 114..138        code+0x1300
# Sites (one instruction each):
#   code+0x0634  "li r4,360"                       -> li r4,368
#   code+0x086C  "lwz r3,172(r1)"                  -> b set_up
#   code+0x0FB4  bl ptrgl (DoGetEvents)            -> bl call_plugin
#   code+0x0FB8  "lwz r2,20(r1)"                   -> nop (call_plugin comes back with the server's TOC)
#   code+0x1250  bl FindDeviceByRegEntryRef        -> bl find
#   code+0x129C  "b <out>" (no record found)       -> b no_record
#   code+0x12AC  "lwz r4,-128(r2)"                 -> the first word of record_off_list
#
# TOC: r2-36 the server's read/write lock, r2-68 the pointer to the list head (my reading), r2-128 the first
# argument of MemDisposeFixed comes from here (meaning not recorded), and a new import RegistryEntryDelete.
# A record's first word links to the next record.

	.set	rSP, 1
	.set	rTOC, 2
	.set	tocLock, -36
	.set	tocList, -68
	.set	tocPool, -128
	.set	tocRegistryEntryDelete, 0	# filled in: r2 offset of the new import

	.set	RECORD_ENTRY, 4			# the server's registry entry for the device
	.set	RECORD_NODE, 304		# the device's node (0x130)
	.set	RECORD_TERMINATE, 344		# the plug-in's Terminate (my reading)
	.set	RECORD_CONNECTION, 360
	.set	RECORD_CALLS, 364		# calls in the plug-in; top bit: removed
	.set	RECORD_SIZE, 368
	.set	REMOVED, 0x8000			# as the upper halfword
	.set	SAVE_LR, 8
	.set	SAVE_TOC, 20

# ARRAY code IN indev_code FILE stage4b.c BASE 0x0 CPU ppc PART 0 188
	.text
# ---- from code+0x086C, on the set-up task's frame: 80 the connections array, 168 the index, 172 the record
set_up:
	# keep the plug-in's connection in the record (D11E4 has it only in a temporary array)
	lwz	3, 172(rSP)
	lwz	5, 80(rSP)
	lwz	6, 168(rSP)
	slwi	6, 6, 2
	lwzx	6, 5, 6
	stw	6, RECORD_CONNECTION(3)
	# add the record under the write lock
	lwz	3, tocLock(rTOC)
	.long	0x00000000		# filled in: bl BeginWriteLockedSection (code+0x1F88)
	lwz	rTOC, SAVE_TOC(rSP)
	lwz	3, 172(rSP)
	.long	0x00000000		# filled in: bl AddDeviceToDeviceList (code+0x0000)
	lwz	3, tocLock(rTOC)
	.long	0x00000000		# filled in: bl EndWriteLockedSection (code+0x1FA0)
	lwz	rTOC, SAVE_TOC(rSP)
	.long	0x00000000		# filled in: b code+0x0874

# ---- find: r3 = the node, r4 = where to put the record. Returns 0, or -50 if there is none.
find:
	mflr	0
	stw	0, SAVE_LR(rSP)
	stwu	rSP, -80(rSP)
	stw	3, 60(rSP)
	stw	4, 64(rSP)
	lwz	3, tocList(rTOC)
	lwz	3, 0(3)
find_loop:
	cmpwi	3, 0
	beq	find_none
	stw	3, 56(rSP)
	addi	3, 3, RECORD_NODE
	lwz	4, 60(rSP)
	.long	0x00000000		# filled in: bl RegEntryRefIsEqual (code+0x1EB0)
	lwz	rTOC, SAVE_TOC(rSP)
	cmpwi	3, 0
	lwz	3, 56(rSP)
	bne	find_found
	lwz	3, 0(3)			# next record
	b	find_loop
find_found:
	lwz	4, 64(rSP)
	stw	3, 0(4)
	li	3, 0
	b	find_out
find_none:
	li	3, -50
find_out:
	addi	rSP, rSP, 80
	lwz	0, SAVE_LR(rSP)
	mtlr	0
	blr

# ---- from code+0x129C: no record found. D11E4 kept the write lock here.
no_record:
	lwz	3, tocLock(rTOC)
	.long	0x00000000		# filled in: bl EndWriteLockedSection
	lwz	rTOC, SAVE_TOC(rSP)
	.long	0x00000000		# filled in: b code+0x1368, the removal's epilogue

# ARRAY code IN indev_code FILE stage4b.c BASE 0x12AC CPU ppc PART 188 84
	.text
# ---- the record is off the list; on the removal's frame: 60 the record, 56 the status
record_off_list:
	lwz	3, tocLock(rTOC)
	.long	0x00000000		# filled in: bl EndWriteLockedSection
	lwz	rTOC, SAVE_TOC(rSP)
	stw	3, 56(rSP)
	# let the plug-in end a waiting GetEvents
	lwz	4, 60(rSP)
	lwz	5, RECORD_TERMINATE(4)
	cmpwi	5, 0
	beq	mark_removed
	mr	12, 5
	.long	0x00000000		# filled in: bl ptrgl (code+0x1FE8): Terminate
	lwz	rTOC, SAVE_TOC(rSP)
mark_removed:
	lwz	3, 60(rSP)
	addi	11, 3, RECORD_CALLS
set_bit:
	lwarx	12, 0, 11
	oris	0, 12, REMOVED
	stwcx.	0, 0, 11
	bne-	set_bit
	cmpwi	12, 0			# calls still in the plug-in: the last one tears down
	bne	removal_done
	.long	0x480000C1		# filled in: bl teardown (r3 = the record)
removal_done:
	.long	0x00000000		# filled in: b code+0x1368

# ARRAY code IN indev_code FILE stage4b.c BASE 0xBC CPU ppc PART 272 184
	.text
# ---- in place of DoGetEvents' call of the plug-in: r3..r7 its arguments, r12 the routine's descriptor;
#      DoGetEvents keeps the record at 56(r1). Our frame is 128 bytes.
call_plugin:
	mflr	0
	stw	0, SAVE_LR(rSP)
	stwu	rSP, -128(rSP)
	stw	3, 64(rSP)
	stw	4, 68(rSP)
	stw	5, 72(rSP)
	stw	6, 76(rSP)
	stw	7, 80(rSP)
	stw	12, 84(rSP)
	lwz	3, 128+56(rSP)
	stw	3, 88(rSP)		# the record
	# count this call in while the read lock is still held
	addi	11, 3, RECORD_CALLS
count_in:
	lwarx	12, 0, 11
	addi	12, 12, 1
	stwcx.	12, 0, 11
	bne-	count_in
	lwz	3, tocLock(rTOC)
	.long	0x00000000		# filled in: bl EndReadLockedSection (code+0x1E50)
	lwz	rTOC, SAVE_TOC(rSP)
	lwz	3, 64(rSP)
	lwz	4, 68(rSP)
	lwz	5, 72(rSP)
	lwz	6, 76(rSP)
	lwz	7, 80(rSP)
	lwz	12, 84(rSP)
	.long	0x00000000		# filled in: bl ptrgl: GetEvents, with no lock held
	lwz	rTOC, SAVE_TOC(rSP)
	stw	3, 92(rSP)		# its result
	lwz	3, tocLock(rTOC)
	.long	0x00000000		# filled in: bl BeginReadLockedSection (code+0x1DD8)
	lwz	rTOC, SAVE_TOC(rSP)
	lwz	3, 88(rSP)
	addi	11, 3, RECORD_CALLS
count_out:
	lwarx	12, 0, 11
	addi	12, 12, -1
	stwcx.	12, 0, 11
	bne-	count_out
	addis	12, 12, -0x8000		# zero only if "removed" and no call is left
	cmpwi	12, 0
	bne	call_done
	.long	0x48000019		# filled in: bl teardown (r3 = the record)
call_done:
	lwz	3, 92(rSP)
	addi	rSP, rSP, 128
	lwz	0, SAVE_LR(rSP)
	mtlr	0
	blr

# ARRAY code IN indev_code FILE stage4b.c BASE 0x1300 CPU ppc PART 456 100
	.text
# ---- teardown: r3 = the record. Runs once per removed device.
teardown:
	mflr	0
	stw	0, SAVE_LR(rSP)
	stwu	rSP, -80(rSP)
	stw	3, 60(rSP)
	lwz	4, RECORD_CONNECTION(3)
	cmpwi	4, 0
	beq	delete_entry
	addi	3, 3, RECORD_CONNECTION
	.long	0x00000000		# filled in: bl DFMUnloadPlugin (code+0x1F58)
	lwz	rTOC, SAVE_TOC(rSP)
delete_entry:
	# the entry's name comes from the record's address, so it goes before the record is freed
	lwz	3, 60(rSP)
	addi	3, 3, RECORD_ENTRY
	lwz	12, tocRegistryEntryDelete(rTOC)	# filled in
	.long	0x00000000		# filled in: bl ptrgl: RegistryEntryDelete
	lwz	rTOC, SAVE_TOC(rSP)
	lwz	3, tocPool(rTOC)
	lwz	3, 0(3)
	addi	5, rSP, 60		# address of the record pointer
	li	4, RECORD_SIZE
	.long	0x00000000		# filled in: bl MemDisposeFixed (code+0x1FB8)
	lwz	rTOC, SAVE_TOC(rSP)
	addi	rSP, rSP, 80
	lwz	0, SAVE_LR(rSP)
	mtlr	0
	blr
