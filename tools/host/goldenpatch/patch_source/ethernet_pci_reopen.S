# ethernet_pci_reopen (F-80): the Ethernet driver can be opened a second time.
#
# File changed:  :Hardware Support:EthernetPCIBuiltIn, code section. Power Macintosh 7500 and 7100 disks only (the
#                network group); the 7100 does not load this driver.
# Patched by:    ethernet_pci_reopen_fork() in ../stage4b.c, which holds these words as ethpci_words[].
#
# What was wrong: InitStreamModule returned only whether the private block pointer (TOC+0x80) is set.
# TerminateStreamModule, run when OpenTransportLib closes the port, frees the block and clears the pointer, and the
# one routine that sets it again (ValidateHardware, code+0) runs only at the port scan. A second open was therefore
# refused, and OpenTransportLib crashed in the cleanup after the refusal.
#
# What this code does: InitStreamModule calls ValidateHardware first when the pointer is clear. The result is
# "pointer set", as before. DEVIATION from D11E4.
#
# Registers: r2 is the TOC. The routine now makes its own stack frame to keep the link register. r3 returns 1 when
# the pointer is set and 0 when it is not; r4 and r5 are used.

	.set	rSP, 1
	.set	rTOC, 2
	.set	PRIVATE_PTR, 0x80	# from the TOC: the driver's private block
	.set	FRAME, 64
	.set	SAVED_LR, 8

# TABLE ethpci_words IN - FILE stage4b.c BASE 0x108 CPU ppc
# SYM ValidateHardware=0x0
	.text
	mflr	0
	stw	0, SAVED_LR(rSP)
	stwu	rSP, -FRAME(rSP)
	lwz	5, PRIVATE_PTR(rTOC)
	cmplwi	5, 0
	bne	have_block
	# no block: set the hardware up again, then read the pointer again
	bl	ValidateHardware
	lwz	5, PRIVATE_PTR(rTOC)
have_block:
	# r3 = 1 if r5 is not 0, without a branch
	addic	4, 5, -1
	subfe	3, 4, 5
	addi	rSP, rSP, FRAME
	lwz	0, SAVED_LR(rSP)
	mtlr	0
	blr
