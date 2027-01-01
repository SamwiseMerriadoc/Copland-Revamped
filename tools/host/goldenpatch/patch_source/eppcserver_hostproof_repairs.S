# eppcserver_hostproof_repairs (F-73): three EPPCServer repairs that only a host test shows. NOT in the operation table.
#
# File changed:  :Mac OS Folder:Server Libraries:EPPCServer, on the output of eppcserver_request_checks.
# Patched by:    eppcsrv_hostproof_code() and srvp_patch() in ../stage4b.c. Built word by word; no C array.
#
# E3: five places in the two record compares take a Pascal string's length byte as the loop's end. Every field is a
#     Str32, so equal lengths above 32 are now "not equal".
# E4: the death notification (code+0xA10) reads its record and, with an empty list, address 0, before it knows the
#     record is still in the list. A record that is not there now ends it with -1.
# E5: selector 1 left three failures unanswered (the sender waits for ever), two of them with the record and the port
#     kept. Each now frees what it made and replies with the status at code+0x98C.
#
# Where: appended to the code section; the patcher writes a branch at each of the sites code+0xF8C, 0x1084, 0x121C,
# 0x12E8, 0x13C8, 0xA24, 0x810, 0x8E8, 0x940 to the matching entry below.
# Registers and frame: those of the function entered from.
# Value known only when the patcher runs: the base. The EXAMPLE value 0x8000 is used.

	.set	rSP, 1
	.set	rTOC, 2
	.set	MAX_STR32, 32

	# E3. The site branched when the two lengths were equal. Here: the same condition field \cr with the opposite
	# sense goes on at the next word; lengths above 32 are "not equal" too. \reg holds one length.
	.macro	STR32_EQUAL cr, reg, notequal, equal
	bne	\cr, \notequal
	cmplwi	\reg, MAX_STR32
	bgt	\notequal
	b	\equal
	.endm

# BUILT stub IN eppcsrv_hostproof_code FILE stage4b.c BASE 0x8000 CPU ppc SHA256 5c8fb67b3b421935e43ba1ac784a779444d3e52944b1317034f8288593fa3ed9
# SYM differ1=0xF90
# SYM equal1=0xF9C
# SYM differ2=0x1088
# SYM equal2=0x1094
# SYM differ3=0x1220
# SYM equal3=0x122C
# SYM differ4=0x12EC
# SYM equal4=0x12F8
# SYM differ5=0x13CC
# SYM equal5=0x13D8
# SYM back_death=0xA28
# SYM death_end=0xCB8
# SYM reply_status=0x98C
# SYM delete_port=0x226C
# SYM pool_deallocate=0x2284
	.text
# ---- E3, sites 0xF8C, 0x1084, 0x121C, 0x12E8, 0x13C8
	STR32_EQUAL 1, 8, differ1, equal1
	STR32_EQUAL 0, 7, differ2, equal2
	STR32_EQUAL 6, 10, differ3, equal3
	STR32_EQUAL 7, 5, differ4, equal4
	STR32_EQUAL 0, 7, differ5, equal5

# ---- E4, site 0xA24 (replaces "lwz r3,104(r1)"): is the record still in the list?
find_record:
	lwz	3, 104(rSP)			# the replaced instruction: the record
	cmplwi	3, 0
	beq	not_there
	lwz	4, -24(rTOC)			# where the list's head is
	lwz	4, 0(4)
walk:
	cmplwi	4, 0
	beq	not_there
	cmpw	4, 3
	beq	found
	lwz	4, 0(4)				# the next
	b	walk
found:
	b	back_death			# r3 is the record
not_there:
	li	3, -1
	b	death_end

# ---- E5, site 0x810: no record could be made
no_record:
	li	3, -609
	stw	3, 60(rSP)
	b	reply_status

# ---- E5, site 0x8E8: CreatePort failed: free the record
no_port:
	lwz	3, 56(rSP)			# the record
	bl	pool_deallocate
	lwz	rTOC, 20(rSP)
	b	reply_status

# ---- E5, site 0x940: CreateObject failed: delete the port, free the record
no_object:
	lwz	4, 56(rSP)
	lwz	3, 16(4)			# the port
	bl	delete_port
	lwz	rTOC, 20(rSP)
	lwz	3, 56(rSP)
	bl	pool_deallocate
	lwz	rTOC, 20(rSP)
	b	reply_status
