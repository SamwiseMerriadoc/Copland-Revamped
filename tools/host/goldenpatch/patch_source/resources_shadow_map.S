# resources_shadow_map (Disinfectant A-09): every "shadow" resource map is a valid empty map.
#
# File changed:  :System Libraries:Resources (D11E4 original or its resources_term_close form), function NewFile.
# Patched by:    apply_resources_shadow_map() in ../stage4b.c, which holds these words as resources_shadow_new[].
#
# What was wrong: NewFile builds the classic in-memory ("shadow") map of every open file with
# typeListOffset = 0, nameListOffset = 0 and an uninitialized 16-byte header copy. A program that walks the
# map itself from TopMapHndl (Disinfectant) takes the header as a type count and scans heap memory.
#
# What this code does: stores typeListOffset 28, nameListOffset 30 and type count - 1 = -1, and zeroes the
# header copy. 14 words in place of 14 words; the file does not grow.
#
# The first three words of the window (code+0xA9C0..0xA9CB) are Apple's loads of the map pointer and are
# unchanged, so they are not written here; after them r10 points at the map and r11 is 0.

	.set	rMap, 10
	.set	rZero, 11
	.set	rValue, 12

	.set	MAP_HEADER_COPY, 0		# 16 bytes
	.set	MAP_TYPE_LIST_OFFSET, 24
	.set	MAP_NAME_LIST_OFFSET, 26
	.set	MAP_TYPE_COUNT, 28		# number of types - 1
	.set	TYPE_LIST_AT, 28
	.set	NAME_LIST_AT, 30

# ARRAY resources_shadow_new IN - FILE stage4b.c BASE 0xA9CC CPU ppc PART 12 44
	.text
	# the type list starts right after the map header, at the count word
	li	rValue, TYPE_LIST_AT
	sth	rValue, MAP_TYPE_LIST_OFFSET(rMap)
	# the name list starts after that one word: there are no types and no names
	li	rValue, NAME_LIST_AT
	sth	rValue, MAP_NAME_LIST_OFFSET(rMap)
	# count - 1 = -1 means no types
	li	rValue, -1
	sth	rValue, MAP_TYPE_COUNT(rMap)
	# a program that reads the header copy must not see old heap contents
	stw	rZero, MAP_HEADER_COPY+0(rMap)
	stw	rZero, MAP_HEADER_COPY+4(rMap)
	stw	rZero, MAP_HEADER_COPY+8(rMap)
	stw	rZero, MAP_HEADER_COPY+12(rMap)
	# fill: the new code is one word shorter than the window
	nop
