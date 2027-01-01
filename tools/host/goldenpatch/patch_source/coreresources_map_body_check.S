# coreresources_map_body_check (F-35, F-36): walk a whole resource map and refuse any offset that leaves the
# buffer.
#
# File changed:  :System Libraries:CoreResources (D11E4 plus the earlier CoreResources operations).
# Patched by:    coreres_map_body_fork() in ../stage4b.c, which holds this routine as coreres_map_body_words[].
#                Its two small callers (coreres_map_validate_stub, coreres_map_lang_stub) are built word by
#                word there and are not part of this file.
#
# What was wrong: D11E4 checks only the four header numbers of a resource map, then follows the type list,
# reference lists, name offsets and data offsets with no limit. A damaged file, or the same structure inside a
# 'lang' resource, sends the resource server outside its buffer.
#
# What this code does: a leaf routine map_body_ok(base, size, mode) appended to the code section.
#   in:   r3 base, r4 size, r5 mode: 0 = a resource fork, 1 = the map inside a 'lang' resource
#   out:  r3 0 = every offset is inside, 1 = refuse
#   uses: r0, r3-r12, cr0, cr1, ctr; no stack, no calls
# All arithmetic is unsigned 32-bit and arranged so that no sum can wrap: "fits" is tested as length against
# size - offset. In mode 0 counts and name offsets are signed, as the resource fork reader takes them; in
# mode 1 they are unsigned and each data length must fit too.
#
# BASE below (0x25010) is worked out from the sizes of the earlier CoreResources operations; the routine
# branches only inside itself, so the bytes do not depend on it.

	.set	rBase, 3
	.set	rSize, 4
	.set	rTypes, 5		# types left; on entry: mode
	.set	rDataStart, 6
	.set	rMap, 7			# map offset, later type list offset
	.set	rNames, 8		# name list offset
	.set	rType, 9		# offset of the type entry (first: of the map)
	.set	rRef, 10		# offset of the reference entry
	.set	rWork, 11
	.set	rPtr, 12

	.set	HDR_DATA_OFFSET, 0
	.set	HDR_MAP_OFFSET, 4
	.set	MAP_MIN_SIZE, 30
	.set	MAP_TYPE_LIST, 24
	.set	MAP_NAME_LIST, 26
	.set	MAP_TYPE_COUNT, 28
	.set	TYPE_COUNT, 4		# in an 8-byte type entry
	.set	TYPE_REFS, 6
	.set	REF_NAME, 2		# in a 12-byte reference entry
	.set	REF_DATA, 4		# low 24 bits

# ARRAY coreres_map_body_words IN - FILE stage4b.c BASE 0x25010 CPU ppc
	.text
map_body_ok:
	# remember the mode in cr1: eq = resource fork
	cmpwi	1, rTypes, 0

	# the header, and a whole map, must be inside
	cmplwi	rSize, 16
	blt	bad
	lwz	rDataStart, HDR_DATA_OFFSET(rBase)
	lwz	rMap, HDR_MAP_OFFSET(rBase)
	cmplw	rMap, rSize
	bgt	bad
	subf	0, rMap, rSize
	cmplwi	0, MAP_MIN_SIZE
	blt	bad

	# name list and type list, as offsets from base
	add	rType, rBase, rMap
	lhz	rNames, MAP_NAME_LIST(rType)
	add	rNames, rNames, rMap
	lhz	rRef, MAP_TYPE_LIST(rType)
	add	rMap, rRef, rMap

	# number of types: the two readers take it from different places
	bne	1, lang_count
	lha	rTypes, MAP_TYPE_COUNT(rType)
	addic.	rTypes, rTypes, 1
	ble	good			# an empty map has nothing to walk
	b	have_count
lang_count:
	addi	0, rMap, 2
	cmplw	0, rSize
	bgt	bad
	lhzx	rTypes, rBase, rMap
	addi	rTypes, rTypes, 1

have_count:
	# all 8-byte type entries must be inside
	addi	rType, rMap, 2
	cmplw	rType, rSize
	bgt	bad
	subf	0, rType, rSize
	slwi	rWork, rTypes, 3
	cmplw	rWork, 0
	bgt	bad

type_loop:
	# references of this type: count - 1 is stored
	add	rPtr, rBase, rType
	bne	1, refs_unsigned
	lha	rWork, TYPE_COUNT(rPtr)
	b	have_refs
refs_unsigned:
	lhz	rWork, TYPE_COUNT(rPtr)
have_refs:
	addic.	rWork, rWork, 1
	ble	next_type

	# the whole reference list must be inside
	lhz	rRef, TYPE_REFS(rPtr)
	add	rRef, rRef, rMap
	cmplw	rRef, rSize
	bgt	bad
	mtctr	rWork
	mulli	rWork, rWork, 12
	subf	0, rRef, rSize
	cmplw	rWork, 0
	bgt	bad

ref_loop:
	# the name, if there is one: its length byte and its characters
	add	rPtr, rBase, rRef
	lhz	rWork, REF_NAME(rPtr)
	cmplwi	rWork, 0xFFFF
	beq	check_data
	bne	1, have_name_offset
	extsh	rWork, rWork
have_name_offset:
	add	rWork, rWork, rNames
	cmplw	rWork, rSize
	bge	bad
	lbzx	0, rBase, rWork
	subf	rWork, rWork, rSize
	cmplw	0, rWork
	bge	bad

check_data:
	# the data: room for at least its length word
	lwz	rWork, REF_DATA(rPtr)
	clrlwi	rWork, rWork, 8
	cmplw	rDataStart, rSize
	bgt	bad
	add	rWork, rWork, rDataStart
	cmplw	rWork, rSize
	bgt	bad
	subf	0, rWork, rSize
	cmplwi	0, 4
	blt	bad
	beq	1, next_ref		# resource fork: the length itself is not checked
	lwzx	rPtr, rBase, rWork
	addic	0, 0, -4
	cmplw	rPtr, 0
	bgt	bad

next_ref:
	addi	rRef, rRef, 12
	bdnz	ref_loop
next_type:
	addi	rType, rType, 8
	addic.	rTypes, rTypes, -1
	bgt	type_loop

good:
	li	3, 0
	blr
bad:
	li	3, 1
	blr
