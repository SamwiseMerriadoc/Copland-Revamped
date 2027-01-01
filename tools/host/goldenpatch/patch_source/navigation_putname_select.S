# navigation_putname_select: the default name in a Save dialog is selected, so typing replaces it.
#
# File changed:  :System Libraries:Navigation (D11E4 or after navigation_default_location),
#                PutFileDialog::InitDialog.
# Patched by:    apply_navigation_putname_select() in ../stage4b.c, which builds this code with la_w.
#
# What was wrong: the default name was put into the name field but not selected, so typing went in front of
# "untitled".
#
# What this code does: the call that sets the text (code+0x24078) goes to this appended stub. It makes the
# original call through the same pointer glue, then SelectItemText(item, 0, 32767).
#
# BASE is an example value (the end of the code section). r3 = the dialog, r4 = the item number (read from the
# instructions); r12 = the transition vector the glue calls.

# BUILT putname_stub IN apply_navigation_putname_select FILE stage4b.c BASE 0x70000 CPU ppc SHA256 51229a42b40a6ce2d607e46cff228dca5e6fab28e376a9a24425f60ea180bd5f
# SYM pointer_glue=0x60C9C
# SYM SelectItemText=0x3BF6C
	.text
	stw	2, 20(1)
	mflr	0
	stw	0, 8(1)
	stwu	1, -64(1)
	stw	3, 56(1)		# keep the dialog and item number
	sth	4, 60(1)
	bl	pointer_glue		# the original call
	lwz	2, 20(1)
	lwz	3, 56(1)
	lha	4, 60(1)
	li	5, 0			# select from the start
	li	6, 32767		# to the end
	bl	SelectItemText
	addi	1, 1, 64
	lwz	0, 8(1)
	mtlr	0
	blr
