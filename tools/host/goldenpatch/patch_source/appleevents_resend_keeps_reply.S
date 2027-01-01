# appleevents_resend_keeps_reply (F-81): sending an Apple event again keeps the attributes a waiting send needs.
#
# File changed:  :System Libraries:AppleEventsBundle:AppleEventsPreemptive, AESendEventCore.
# Patched by:    aeresend_patch() in ../stage4b.c, which builds the 8 words itself (no C array).
#
# What was wrong: AESendEvent marks an event it has sent (bit 3 of its common data). Sending the same event again, it
# deletes the attributes 'repq' and 'timo' - after the caller has just set them for a send that waits for its reply.
# The receiver then sees no reply wanted, runs its handler and answers nothing, and the sender waits for ever. The
# Window Manager keeps one "nudge" event for each program with windows and sends it at every change of the screen, so
# the second change of depth or resolution hangs when another program's window is in front.
#
# What this code does: a send that waits for a reply keeps the two attributes on a marked event too. A send that does
# not wait deletes them as before.
#
# Where: 32 bytes appended at code+0xA254 (the old end of the code section). The branch at code+0x7F88 (the test "the
# event is not marked yet") leads here; the patcher writes it.
#
# Registers: cr0 on entry = that test (equal: not marked); r5 is free; 127(r1) = the send waits for a reply.
# No frame of its own: 127(r1) is in AESendEventCore's frame.

	.set	rSP, 1
	.set	WAITS_FOR_REPLY, 127

# BUILT resend IN aeresend_patch FILE stage4b.c BASE 0xA254 CPU ppc SHA256 b155bf95446b0bfa4accb6acb6441509af813d2904ded784c00b6fbc8ee821c3
# SYM delete_attributes=0x7F8C
# SYM mark_event=0x7FB8
# SYM deliver=0x7FD0
	.text
	# the replaced test, made from here: an event that was never sent goes on to be marked
	beq	mark_event
	# marked: a send that does not wait deletes 'repq' and 'timo', as D11E4 does
	lbz	5, WAITS_FOR_REPLY(rSP)
	cmpwi	5, 0
	beq	delete_attributes
	# a waiting send keeps them and is delivered
	b	deliver
	# padding to 32 bytes, so the sections behind stay 16-byte aligned
	nop
	nop
	nop
