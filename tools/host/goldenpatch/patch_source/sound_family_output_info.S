# sound_family_output_info: sound settings reach the sound plug-in.
#
# File changed:  :Hardware Support:SoundFamily, SoundFamilyServer, code+0x1888..0x18A4.
# Patched by:    apply_sound_family_output_info() in ../stage4b.c, table soundfamily_words[].
#
# What was wrong: a message with word 0 = 0 opens the output; any other was a debugger stop and -50.
# What the code does: any other message calls the plug-in's SoundPlugInSetInfo (record+0x18) in the server's task
# with word 1 (the selector) and the address of word 2 (the value), and replies with its result. r5 still holds
# the address of the received message's control block, which the project's driver reads as a third argument
# (sound_input_driver.h). DEVIATION from D11E4.
#
# Registers: r8 the message contents, r6 the plug-in's record (the message's refCon, at r1+76).
#
# Apple's words are not written here: "# GAP n" = n words left as they are, "# MOVED n [FROM 0x..]" = n of Apple's
# instructions that the table puts at this place (FROM = their old offset; none = a branch with a new distance).

	.set	rSP, 1
	.set	rTOC, 2

# TABLE soundfamily_words IN - FILE stage4b.c BASE 0x1888 CPU ppc
# SYM pointer_glue=0x1E64
	.text
	# the arguments of SoundPlugInSetInfo
	lwz	6,76(rSP)
	lwz	3,4(8)
	addi	4,8,8
	lwz	12,24(6)
	# call through the fragment's own pointer glue, the one InstallPlugIn calls SoundPlugInInit with
	bl	pointer_glue
# GAP 1
	# the result is the reply status
	stw	3,156(rSP)
