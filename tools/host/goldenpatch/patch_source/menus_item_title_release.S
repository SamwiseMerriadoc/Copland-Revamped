# menus_item_title_release: menu item title images are released, so memory no longer grows.
#
# File changed:  :System Libraries:MenusBundle, the Menus member (offsets are in its code section).
# Patched by:    apply_menus_item_title_release() in ../stage4b.c, table itemtitle_words[] (72 words).
#
# What was wrong: the first field of a 0x28-byte item record (array at aux+0x14, records 0..count) is an
# HIImagingObjects image the item owns. _eDeleteMenuItem moved the later records over a deleted one and
# _eDisposeMenu freed the array, both without releasing it.
# What the code does: InitializeImageRef(env, record, type, -) clears the slot after a successful release and with
# type 0 stops there and returns 0; the two routines call it with type 0 before they move or free records. Its
# release-error assert is gone. The index test of _eDeleteMenuItem is unsigned now. The Environment is a zeroed
# local; no frame changes, no growth. DEVIATION from D11E4.
#
# Apple's words are not written here: "# GAP n" = n words left as they are, "# MOVED n [FROM 0x..]" = n of Apple's
# instructions that the table puts at this place (FROM = their old offset; none = a branch with a new distance).

	.set	rSP, 1
	.set	rTOC, 2

# TABLE itemtitle_words IN - FILE stage4b.c BASE 0x7984 CPU ppc
	.text
	# a negative index takes the out-of-range return instead of reading in front of the array
	cmplw	5,4

# TABLE itemtitle_words IN - FILE stage4b.c BASE 0x7AFC CPU ppc
# SYM InitializeImageRef=0x7E64
# SYM env_dispose=0x171C4
	.text
	# _eDeleteMenuItem: a zeroed Environment at r1+80
	li	4,0
	stw	4,80(rSP)
	stw	4,84(rSP)
	stw	4,88(rSP)
	stw	4,92(rSP)
	# record = array + 40 * index (index at 174(r1), the menu's data at 56(r1))
	lha	5,174(rSP)
	mulli	5,5,40
	lwz	6,56(rSP)
	lwz	4,20(6)
	add	4,4,5
	addi	3,rSP,80
	# release its title image (type 0), then dispose of the Environment (code+0x171C4, name not recorded)
	li	5,0
	bl	InitializeImageRef
	addi	3,rSP,80
	bl	env_dispose
	lwz	rTOC,20(rSP)
	nop

# TABLE itemtitle_words IN - FILE stage4b.c BASE 0x7E8C CPU ppc
# SYM code_7F08=0x7F08
	.text
	# InitializeImageRef: the release branch, new distance
	beq	code_7F08

# TABLE itemtitle_words IN - FILE stage4b.c BASE 0x7EF4 CPU ppc
# SYM code_8020=0x8020
# SYM code_8024=0x8024
	.text
	# a failed release keeps the slot and takes the error exit
	cmpwi	3,0
	bne	code_8020
	# released: clear the slot
	lwz	5,108(rSP)
	li	0,0
	stw	0,0(5)
	# type 0: nothing new to create, return 0
	lwz	0,112(rSP)
	cmpwi	0,0
	bne	make_image
	li	3,0
	b	code_8024
	# spare words where the assert was
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
make_image:

# TABLE itemtitle_words IN - FILE stage4b.c BASE 0x13520 CPU ppc
# SYM InitializeImageRef=0x7E64
# SYM env_dispose=0x171C4
	.text
	# _eDisposeMenu: no array, nothing to release
	beq	no_records
	# index = count (halfword at +40)
	lhz	5,40(3)
	stw	5,88(rSP)
release_next:
	# for the records from count down to 0
	lwz	5,56(rSP)
	lwz	4,20(5)
	lwz	5,88(rSP)
	mulli	5,5,40
	add	4,4,5
	addi	3,rSP,60
	li	5,0
	bl	InitializeImageRef
	lwz	3,88(rSP)
	addic.	3,3,-1
	stw	3,88(rSP)
	bge	release_next
	# dispose of the Environment
	addi	3,rSP,60
	bl	env_dispose
	lwz	rTOC,20(rSP)
no_records:
	# then Apple's disposal of the collection
# MOVED 1 FROM 0x13558
	lwz	3,16(3)
# MOVED 1
	lwz	rTOC,20(rSP)
	# the removed asserts
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
	nop
