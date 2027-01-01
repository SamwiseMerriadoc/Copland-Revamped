# resources_rejoin_chain_priority (F-42): a resource file that returns to the chain is searched again.
#
# File changed:  :System Libraries:Resources, code+0xD900..0xD94F (20 words).
# Patched by:    apply_resources_rejoin_chain_priority() in ../stage4b.c, table rejoin_words[].
#
# What was wrong: when a program changed the top map in low memory itself, RecreateShadow gave the files that left
# the chain priority 6 ("not searched"), but nothing gave a returning file priority 0 again.
# What the code does: the loop over the new chain sets a priority of 6 back to 0 before the relink. A dead store
# of the status and some register reloads make the room. No branch enters the window except at its first word.
# DEVIATION from D11E4.
#
# Registers (worked out from the instructions): r4 the map of this loop pass, r0 its priority; 72(r1) holds the
# same map pointer for the relink call.
#
# Apple's words are not written here: "# GAP n" = n words left as they are, "# MOVED n [FROM 0x..]" = n of Apple's
# instructions that the table puts at this place (FROM = their old offset; none = a branch with a new distance).

	.set	rSP, 1
	.set	rTOC, 2

# TABLE rejoin_words IN - FILE stage4b.c BASE 0xD900 CPU ppc
	.text
	# start at the head of the new chain
	lwz	4,68(rSP)
	stw	4,72(rSP)
# MOVED 1 FROM 0xD944
# MOVED 1
next_map:
	# Apple's words that mark the map, moved up
# MOVED 2 FROM 0xD918
	# the repair: "not searched" becomes "searched"
	lwz	0,36(4)
	cmplwi	0,6
	bne	relink
	li	0,0
	stw	0,36(4)
relink:
	# Apple's relink of this map and its call, moved down
	lwz	8,16(4)
# MOVED 3 FROM 0xD928
# MOVED 1
# GAP 2
	# go on until the chain ends
	bne	next_map
	nop
