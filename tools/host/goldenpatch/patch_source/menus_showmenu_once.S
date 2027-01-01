# menus_showmenu_once (FBB-17): DrawMenuBar does not show the menu-bar window again once it is shown.
#
# File changed:  :System Libraries:MenusBundle, member Menus, _eShowMenu.
# Patched by:    menus_showmenu_fork() in ../stage4b.c, which holds these words as menus_showmenu_after[].
#
# What was wrong: D11E4's DrawMenuBar calls ShowWindow for the menu bar every time. A program that patches
# ShowWindow to call DrawMenuBar (SimpleText's Color Menu add-on) then recurses until the stack ends.
#
# What this code does: when the menu is the root menu (the menu bar) and the Menu Manager's "menu bar shown"
# byte is already set, it skips ShowWindow; otherwise it sets the byte BEFORE calling ShowWindow, so a nested
# DrawMenuBar finds it set and stops. 17 words rewritten in place at code+0xE7C0; the last two (the call to
# ShowWindow and the TOC reload) are unchanged and are not written here.
#
# r3 holds the menu's number and r2+21332 is the Menu Manager's globals (byte +5 = menu bar shown). The rest
# of the layout below (root menu at +32, a 64-byte entry per number with the window at +24) is read from the
# instructions; its names are not recorded.

	.set	rWindow, 3
	.set	rNumber, 4
	.set	rGlobals, 5
	.set	rTmp, 6
	.set	rMenu, 7

	.set	GLOBALS_TOC, 21332
	.set	SHOWN_BYTE, 5
	.set	ROOT_MENU, 32
	.set	ENTRY_WINDOW, 24
	.set	SAVED_MENU, 104

# ARRAY menus_showmenu_after IN - FILE stage4b.c BASE 0xE7C0 CPU ppc PART 0 60
# SYM after_show=0xE804
	.text
	# number 0: there is nothing to show
	clrlwi.	rNumber, rWindow, 16
	beq	after_show
	addi	rGlobals, 2, GLOBALS_TOC
	# only the menu bar is guarded
	lwz	rTmp, ROOT_MENU(rGlobals)
	lwz	rMenu, SAVED_MENU(1)
	cmplw	rMenu, rTmp
	bne	show_it
	lbz	rTmp, SHOWN_BYTE(rGlobals)
	cmpwi	rTmp, 0
	bne	after_show		# already shown: do not call ShowWindow again
	# mark it shown before the call, so a nested DrawMenuBar stops here
	li	rTmp, 1
	stb	rTmp, SHOWN_BYTE(rGlobals)
show_it:
	# the window to show; Apple's call to ShowWindow follows
	slwi	rTmp, rNumber, 6
	add	rTmp, rGlobals, rTmp
	lwz	3, ENTRY_WINDOW(rTmp)
