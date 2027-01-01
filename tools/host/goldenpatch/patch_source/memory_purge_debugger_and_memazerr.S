# memory_purge_debugger_and_memazerr (FBB-19): SetPtrSize and PtrZone return memAZErr (-113) for a pointer
# that is in neither the system zone nor the temporary zone.
#
# File changed:  :System Libraries:Memory (D11E4 plus the earlier Memory operations).
# Patched by:    memory_purge_fork() in ../stage4b.c, which holds these words as mempurge_setptr_new[] and
#                mempurge_ptrzone_new[]. The operation's third change is one instruction (code+0xFAA8).
#
# What this code does: each 27-word block is rewritten in place. It reloads the pointer and asks
# IsAddressInSysZone, then IsAddressInTempZone; either one sends control on past the block. A pointer in
# neither zone calls the Debugger glue, then the routine reports memAZErr and leaves through its own exit.
# The rest of each block is filled with nop.
#
# The stack offsets (pointer, result, returned zone) are those of Apple's frames, read from the instructions.

	.set	rArg, 3
	.set	rTOC, 2
	.set	SAVED_TOC, 20
	.set	memAZErr, -113

	# is the saved pointer in the system zone or the temporary zone?
	.macro	ZONE_TESTS slot
	lwz	rArg, \slot(1)
	bl	is_address_in_sys_zone
	cmpwi	rArg, 0
	bne	pointer_ok
	lwz	rArg, \slot(1)
	bl	is_address_in_temp_zone
	cmpwi	rArg, 0
	bne	pointer_ok
	.endm

# ARRAY mempurge_setptr_new IN - FILE stage4b.c BASE 0x29A4 CPU ppc
# SYM is_address_in_sys_zone=0x669C
# SYM is_address_in_temp_zone=0x67BC
# SYM debugger_glue=0x164D0
# SYM pointer_ok=0x2A10
# SYM setptrsize_exit=0x2BF0
	.text
	.set	SETPTR_POINTER, 120
	.set	SETPTR_RESULT, 60
	ZONE_TESTS SETPTR_POINTER
	# neither zone: call Debugger (the glue)
	bl	debugger_glue
	lwz	rTOC, SAVED_TOC(1)
	li	rArg, memAZErr
	sth	rArg, SETPTR_RESULT(1)
	b	setptrsize_exit
	.rept	14
	nop
	.endr

# ARRAY mempurge_ptrzone_new IN - FILE stage4b.c BASE 0x2C6C CPU ppc
# SYM is_address_in_sys_zone=0x669C
# SYM is_address_in_temp_zone=0x67BC
# SYM debugger_glue=0x164D0
# SYM pointer_ok=0x2CD8
# SYM ptrzone_exit=0x2D38
	.text
	.set	PTRZONE_POINTER, 108
	.set	PTRZONE_ZONE, 56
	.set	PTRZONE_RESULT, 64
	ZONE_TESTS PTRZONE_POINTER
	bl	debugger_glue
	lwz	rTOC, SAVED_TOC(1)
	# no zone to return, and the error says why
	li	rArg, 0
	stw	rArg, PTRZONE_ZONE(1)
	li	rArg, memAZErr
	sth	rArg, PTRZONE_RESULT(1)
	b	ptrzone_exit
	.rept	12
	nop
	.endr
