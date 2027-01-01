# windows_float_wdef_class (F-45): floating windows are not treated as modal dialogs.
#
# File changed:  :System Libraries:Windows:Windows (D11E4 after windows_context_layer_type), NewWindowCommon.
# Patched by:    apply_windows_float_wdef_class() in ../stage4b.c, table floatclass_words[] (18 words, same length).
#
# What was wrong: a window was made modal (class 0) by its variant number alone (variant 1 created in front, or
# variant 3 at the back), so the floating window type procID 1985 (WDEF 124, variant 1) grayed every menu.
# What the code does: WDEF 124 keeps class 2 (an ordinary window); every other window takes the old rule, written
# more compactly. DEVIATION from D11E4.
#
# Registers (worked out from the instructions): r5 procID, then its variant; r6 the WDEF ID, then the word that
# says where the window is created (-1 in front, 0 at the back). The class is a halfword at 116(r1).
#
# Apple's words are not written here: "# GAP n" = n words left as they are, "# MOVED n [FROM 0x..]" = n of Apple's
# instructions that the table puts at this place (FROM = their old offset; none = a branch with a new distance).

	.set	rSP, 1
	.set	rTOC, 2

# TABLE floatclass_words IN - FILE stage4b.c BASE 0x1C008 CPU ppc
	.text
	# WDEF 124 is done at once: the class stays as it was set
	srawi	6,5,4
	cmpwi	1,6,124
	beq	1,class_done
	# the old rule's operands, moved down: variant, position, first test
# MOVED 1 FROM 0x1C008
# MOVED 1 FROM 0x1C014
# MOVED 1 FROM 0x1C00C
	bne	1,variant_not_1
	# variant 1: modal only if created in front
	cmpwi	6,6,-1
	bne	6,class_done
	b	make_modal
variant_not_1:
	# variant 3: modal only if created at the back
	cmpwi	7,5,3
# MOVED 1
	cmplwi	6,0
# MOVED 1
make_modal:
	# Apple's two words that store class 0
# MOVED 2 FROM 0x1C024
	# spare words
	nop
	nop
class_done:
