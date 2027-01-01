# soundfamily_request_checks (F-73): SoundFamily checks a request before it uses its fields.
#
# File changed:  :Hardware Support:SoundFamily, as sound_family_output_info leaves it.
# Patched by:    sfchk_code() and sfchk_patch() in ../stage4b.c. The code is built word by word, so there is no C
#                array; the block is compared with a hash of what sfchk_code() builds.
#
# What was wrong and what the code does (from the comment in stage4b.c):
#   SoundFamilyServer (messages of type 0x100, code+0x1814): the contents must be at least the seven words SoundFPI
#     sends, and the object must have a plug-in record (refCon not 0; D11E4 called through address 24 for the object
#     without one). Else -50, answered.
#   AssemblerServer (code+0x9A8): the same seven words for every request; else -50.
#   Code 2, remove a generator (code+0x9F8): the object must be a generator (refCon not 0). Else -50.
#   HandleRemoveGeneratorMsg (code+0x684): D11E4 unlinks a node without giving the next node its new predecessor, so a
#     later removal wrote into freed memory.
#   HandleWriteOutputMsg (code+0x48C and 0x4D0): D11E4 read the sender's length once for the mapping and again for
#     SoundPlugInPlayData, so it could change in between. It is read once, kept at 112(r1), and used for both. Above
#     one output buffer (0x1000 bytes) the mapping is removed as usual and the answer is -50.
#
# Where: 44 words appended to the code section. The patcher writes a branch to the matching entry at each of the sites
# code+0x1814, 0x09A8, 0x09F8, 0x0684, 0x04D0, 0x048C; each entry runs the replaced word and returns behind it.
#
# Registers and frame: those of the function entered from; only registers shown are used. No frame of their own.
#
# Value known only when the patcher runs: the base (the old end of the code section). The EXAMPLE value 0x8000 is used.

	.set	rSP, 1
	.set	ERR_PARAM, -50
	.set	REQUEST_BYTES, 28		# seven words
	.set	OUTPUT_BUFFER, 0x1000
	.set	KEPT_LENGTH, 112

# BUILT stub IN sfchk_code FILE stage4b.c BASE 0x8000 CPU ppc SHA256 a76179793ca6e531907d11a19f7a942aaf98a6d1f6cdb4420ca66b286db36a0e
# SYM back_family=0x1818
# SYM reply_family=0x18B8
# SYM back_assembler=0x9AC
# SYM reply_assembler=0x0A68
# SYM back_remove=0x9FC
# SYM back_unlink=0x688
# SYM back_write_call=0x4D4
# SYM write_cleanup=0x5E0
# SYM back_write_map=0x490
	.text
# ---- family port, site 0x1814
family_request:
	lwz	6, 92(rSP)			# the size
	cmplwi	6, REQUEST_BYTES
	blt	refuse_family
	lwz	6, 76(rSP)			# the refCon: the plug-in record
	cmplwi	6, 0
	beq	refuse_family
	addi	5, rSP, 60			# the replaced instruction
	b	back_family
refuse_family:
	li	3, ERR_PARAM
	stw	3, 156(rSP)			# the status
	li	3, 0
	stw	3, 164(rSP)			# no reply contents
	stw	3, 168(rSP)
	b	reply_family

# ---- assembler port, site 0x09A8
assembler_request:
	lwz	8, 116(rSP)			# the size
	cmplwi	8, REQUEST_BYTES
	blt	refuse_assembler
	lwz	8, 192(rSP)			# the replaced instruction
	b	back_assembler
refuse_assembler:
	li	4, ERR_PARAM
	stw	4, 208(rSP)			# the status
	b	reply_assembler

# ---- remove a generator, site 0x09F8
remove_generator:
	lwz	3, 100(rSP)			# the refCon
	cmplwi	3, 0
	beq	refuse_assembler		# not a generator
	addi	3, rSP, 84			# the replaced instruction
	b	back_remove

# ---- after the unlink, site 0x0684: give the next node its new predecessor
fix_predecessor:
	lwz	5, 56(rSP)			# the replaced instruction: the removed node
	lwz	6, 0(5)				# its next
	cmplwi	6, 0
	beq	1f
	lwz	7, 4(5)				# its predecessor
	stw	7, 4(6)
1:	b	back_unlink

# ---- write, site 0x04D0: the length for the call is the one that was mapped, and at most one buffer
write_length:
	lwz	4, KEPT_LENGTH(rSP)
	cmplwi	4, OUTPUT_BUFFER
	bgt	1f
	b	back_write_call
1:	li	3, ERR_PARAM
	stw	3, 76(rSP)			# the status
	b	write_cleanup			# DeleteArea, return

# ---- write, site 0x048C: read the sender's length once
keep_length:
	lwz	6, 4(8)				# the replaced instruction: the sender's length
	stw	6, KEPT_LENGTH(rSP)		# a free word; 56 and 60(r1) are arguments of the mapping
	b	back_write_map
