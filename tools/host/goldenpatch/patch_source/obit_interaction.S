# obit_interaction (F-24f): the "application has unexpectedly quit" alert is shown.
#
# File changed:  :Server Libraries:ProcessServer (D11E4), sendAppDiedMessage.
# Patched by:    apply_obit_interaction() in ../stage4b.c; obit_region_code() builds these words.
#
# What was wrong: the 'obit' Apple event did not say that the Finder may interact with the user, so the alert
# did not appear.
#
# What this code does: 63 words at code+0x631C are rewritten in place. It creates the event, adds the error
# number ('errn') and process serial number ('psn '), adds the interaction level 'alwi' through
# AEPutAttributePtr (a new import) and sends the event.
#
# The first word of the region (code+0x631C, keeping the status of AECreateDesc) is kept from D11E4 and is not
# written here. Much of the rest is the same work the original function did, and 39 of the words the patcher
# writes there are instructions of the D11E4 ProcessServer (some at another offset, some with another branch
# distance). They are not written here: "# MOVED" stands for such words at a new place, "# GAP" for a word at
# its old place. stage4b.c writes them as numbers and does not record which are Apple's; that was found by
# comparing with the D11E4 file.
#
# The import's TOC offset is filled in at run time; 0x100 is the example value used here.
# Frame (Apple's): 64 status, 68 the Apple event, 76 our interaction level.

	.set	rTOC, 2
	.set	STATUS, 64
	.set	EVENT, 68
	.set	LEVEL, 76
	.set	tocAEPutAttributePtr, 0x100

	# load a four-character code
	.macro	OSTYPE reg, hi, lo
	li	\reg, \lo
	addis	\reg, \reg, \hi
	.endm

# BUILT obit_region IN obit_region_code FILE stage4b.c BASE 0x6320 CPU ppc SHA256 d8b4f9b16bacf7af080d771108da8011362c1bbf6889a8b25b81a8ba9e19cfbf
# SYM leave=0x6450
	.text
	cmpwi	3, 0
	bne	leave			# no target descriptor: give up
	# Apple's: two of the arguments for creating the event.
	# MOVED 2 FROM 0x6354
	# Apple's: the other arguments for creating the event (class 'aevt', ID 'obit'), the call of
	# AECreateAppleEvent, the TOC pointer restored, and the result kept.
	# MOVED 9 FROM 0x6360
	cmpwi	3, 0
	# Apple's: the branch taken when creating failed, then the whole call that adds the error number
	# ('errn', type 'long', 4 bytes) to the event.
	# MOVED 10 FROM 0x638C
	# Apple's: the whole call that adds the process serial number ('psn ', 8 bytes).
	# MOVED 9 FROM 0x63C4
	# the new part: attribute 'inte' (type 'enum') = 'alwi', so the Finder may put up its alert
	lis	0, 0x616C
	ori	0, 0, 0x7769
	stw	0, LEVEL(1)
	addi	3, 1, EVENT
	OSTYPE	4, 0x696E, 0x7465
	OSTYPE	5, 0x656E, 0x756D
	addi	6, 1, LEVEL
	li	7, 4
	# call AEPutAttributePtr through its transition vector
	lwz	12, tocAEPutAttributePtr(rTOC)
	lwz	0, 0(12)
	stw	rTOC, 20(1)
	mtctr	0
	lwz	rTOC, 4(12)
	bctrl
	lwz	rTOC, 20(1)
	# Apple's: the result of the call is kept (an instruction of the original at its old place).
	# GAP 1
	cmpwi	3, 0
	# Apple's: the branch taken when adding failed, and the first arguments for sending the event.
	# MOVED 3 FROM 0x63F4
	li	6, 0
	# Apple's: the send mode (no reply, 0x1000) and timeout (60 ticks), the call of AESend, the TOC pointer
	# restored, and the result kept.
	# MOVED 5 FROM 0x6404
	nop				# fill to the size of the replaced region
