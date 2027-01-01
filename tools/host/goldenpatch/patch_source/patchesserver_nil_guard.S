# patchesserver_nil_guard (D4): no store through a NIL "next" pointer when a trap patch is installed.
#
# File changed:  :System Libraries:PatchesServer (D11E4), InternalInstallPatch, the trap-address special case.
# Patched by:    apply_patchesserver_nil_guard() in ../stage4b.c, which holds these words as patchesserver_new[].
#
# What was wrong: the code cleared the back link of the new entry's successor (entry->next->prev = 0) without
# checking that there is one. The new entry is usually last, so the store went to address $0004 in low memory.
#
# What this code does: the same stores as before, then the clear only when entry->next is not NIL. The room
# comes from dropping the routine's repeated reloads of the same stack slots. Same size.
#
# The first three words of the 14-word block (code+0xCE0..0xCEB) are Apple's and unchanged, so they are not
# written here. Four more words are kept from D11E4, only moved up, and are not written either (they reload
# the owner record's pointer, store into it, set up the zero and clear the back link).
# When this code starts, r5 holds the new entry and r6 the record whose second word has just been set to it
# (read from the instructions; what that record is, is not recorded). The field offsets
# (next at 0, prev at 4) are read from the instructions too.

	.set	rNext, 3
	.set	rNil, 4
	.set	rEntry, 5
	.set	rRecord, 6
	.set	rFirst, 8
	.set	rOwner, 9

	.set	ENTRY_NEXT, 0
	.set	ENTRY_PREV, 4

# ARRAY patchesserver_new IN - FILE stage4b.c BASE 0xCEC CPU ppc PART 12 4
	.text
	# the value to store into the owner record, reusing the record already in r6
	lwz	rFirst, 0(rRecord)
# kept from D11E4 (moved, code+0xCF0..0xCF7): load rOwner from the frame and store rFirst at 52(rOwner).

# ARRAY patchesserver_new IN - FILE stage4b.c BASE 0xCF8 CPU ppc PART 24 8
	.text
	stw	rEntry, 56(rOwner)
	# clear the successor's back link only if there is a successor
	lwz	rNext, ENTRY_NEXT(rEntry)
# kept from D11E4 (moved, code+0xD00): the zero in rNil.

# ARRAY patchesserver_new IN - FILE stage4b.c BASE 0xD04 CPU ppc PART 36 8
# SYM no_successor=0xD10
	.text
	cmpwi	rNext, 0
	beq	no_successor
# kept from D11E4 (moved, code+0xD0C): the store of rNil into the successor's back link (ENTRY_PREV).

# ARRAY patchesserver_new IN - FILE stage4b.c BASE 0xD10 CPU ppc PART 48 8
	.text
	# no_successor: fill, same size as the block this replaces
	nop
	nop
