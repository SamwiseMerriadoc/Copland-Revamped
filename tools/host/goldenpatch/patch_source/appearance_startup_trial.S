# appearance_startup_trial (TM-2 B1): a theme that stops the start is given up after one start.
#
# File changed:  :System Libraries:AppearanceBundle (after appearancebundle_frame_rings), GetStartupTheme, at the
#                place of its DebugStr for an alias that does not resolve (that message is gone, the error is
#                returned as before).
# Patched by:    apply_appearance_startup_trial() in ../stage4b.c, table trial_words[].
#
# What the code does: the first long word of the 'sthm' alias (userType) counts a start on trial:
#   0  the theme is used and 1 is written
#   1  (the last start was not confirmed) the default theme is taken and 2 is written
#   2  the default theme is taken and nothing is written
# Any other value was written by something else and counts as 0. "Control Panels Startup" sets 1 back to 0 at the
# desktop. The count before is the caller's result: it takes the default theme on any but 0. DEVIATION from D11E4.
#
# Registers: r3 the alias handle, r4 the alias (read after the resolve, which may move it), r5 the count.
# 60(r1) the result, 64(r1) the handle. CloseResFile at code+0x1ED4 writes the file.
#
# Apple's words are not written here: "# GAP n" = n words left as they are, "# MOVED n [FROM 0x..]" = n of Apple's
# instructions that the table puts at this place (FROM = their old offset; none = a branch with a new distance).

	.set	rSP, 1
	.set	rTOC, 2

# TABLE trial_words IN - FILE stage4b.c BASE 0x1E9C CPU ppc
# SYM ChangedResource=0x103C8
	.text
	# the resolve failed: just close
	bne	close
	# the count is also the result
	lwz	3,64(rSP)
	lwz	4,0(3)
	lwz	5,0(4)
	stw	5,60(rSP)
	# already given up: write nothing
	cmplwi	5,2
# MOVED 1
	# 0 or 1 go on; anything else is taken as 0
	blt	count
	li	5,0
count:
	# write the count plus one into the alias and mark the resource changed
	stw	5,60(rSP)
	addi	5,5,1
	stw	5,0(4)
	bl	ChangedResource
	lwz	rTOC,20(rSP)
close:
