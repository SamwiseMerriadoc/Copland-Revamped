# devicemanager_request_checks (F-73): DeviceManagerServer looks at a request before it uses it.
#
# File changed:  :Hardware Support:DeviceManagerServer (PEF, D11E4).
# Patched by:    apply_devicemanager_request_checks() in ../stage4b.c, which holds these words as dmchk_cave[]
#                and the replaced words as dmchk_sites[].
#
# What was wrong: no minimum sizes; a plug-in index outside 0..63 and entries without a driver were used; driver
# information by index took 64; a reply that did not fit the sender's room was not sent again, so the sender
# waited for ever; request 522 never wrote its status.
#
# What this code does: refused requests are answered with -50 (size or pointer), -21 (badUnitErr: index not 0..63,
# or an entry without a driver where one must exist) or -22 (unitEmptyErr: a driver request to an empty entry).
# Message types without a reply, and the Blue Box requests 257..259, are as they were.
#
# The code is appended at code+0x8224. Each part is reached from the site named at its label. One site needs no
# code here: code+0x4E50 becomes "blt cr1", so driver information by index takes 0..63, not 64.
#
# Read from the instructions (not recorded in stage4b.c): r3 / r11 hold the message control block (+24 type,
# +28 contents, +32 size); a driver table of 68-byte entries starts at r2+7260 and the driver pointer is at +4 of
# an entry; 56(r7) is what the replaced load at code+0x4E74 takes from the entry. Which of the sites 0x52A4, 0x5428
# and 0x5670 is replace, remove or rename is not recorded.

	.set	rTOC, 2
	.set	SAVED_TOC, 20

	.set	CB_TYPE, 24
	.set	CB_CONTENTS, 28
	.set	CB_SIZE, 32
	.set	MIN_DRIVER_REQUEST, 24		# the client library sends 580
	.set	TYPE_256, 256
	.set	MIN_TYPE_256, 9			# the library sends 12
	.set	MIN_ADMIN, 32			# DeviceNotification sends 32
	.set	MIN_REQUEST_522, 4
	.set	MIN_LIBRARY_REQUEST, 572
	.set	LAST_INDEX, 63
	.set	ENTRY_SIZE, 68
	.set	tocDriverTable, 7260
	.set	ENTRY_DRIVER, 4
	.set	paramErr, -50
	.set	badUnitErr, -21
	.set	unitEmptyErr, -22

# SYM main_handler=0x64C
# SYM index_ok_back=0x868
# SYM bad_unit_reply=0xC20
# SYM admin_ok_back=0x1ED4
# SYM admin_refused=0x1FE0
# SYM type_handler=0x38D8
# SYM library_ok_back=0x4094
# SYM library_refused=0x46B8
# SYM info_no_driver=0x4E54
# SYM info_ok_back=0x4E78
# SYM entry_a_error=0x5284
# SYM entry_a_back=0x52A8
# SYM entry_b_error=0x5408
# SYM entry_b_back=0x542C
# SYM entry_c_error=0x5650
# SYM entry_c_back=0x5674
# SYM ReplyToMessage=0x7CE8

# ARRAY dmchk_cave IN - FILE stage4b.c BASE 0x8224 CPU ppc
	.text
# ---- from code+0x0CD4 (bl): a driver request on the main object, r3 = control block
# Checked: contents present, at least 24 bytes. Refused: the "handler" returns -50, which is answered.
check_driver_request:
	lwz	12, CB_CONTENTS(3)
	cmplwi	12, 0
	beq	refuse
	lwz	12, CB_SIZE(3)
	cmplwi	12, MIN_DRIVER_REQUEST
	blt	refuse
	b	main_handler			# tail call: its return goes to the site

# ---- from code+0x0CE4 (bl): checked only for message type 256 (contents, at least 9 bytes). Refused: -50.
check_type_256:
	lwz	12, CB_TYPE(3)
	cmpwi	12, TYPE_256
	bne	1f
	lwz	12, CB_CONTENTS(3)
	cmplwi	12, 0
	beq	refuse
	lwz	12, CB_SIZE(3)
	cmplwi	12, MIN_TYPE_256
	blt	refuse
1:	b	type_handler
refuse:
	li	3, paramErr
	blr

# ---- from code+0x1ED0: a message on the admin port: contents and at least 32 bytes, else the server's refusal
check_admin:
	lwz	11, 132(1)			# contents pointer
	cmplwi	11, 0
	beq	2f
	lwz	11, 136(1)			# size
	cmplwi	11, MIN_ADMIN
	blt	2f
	addi	4, 1, 104			# the replaced instruction
	b	admin_ok_back
2:	b	admin_refused

# ---- from code+0x4090: driver-library requests. r8 = request number less 512 (a reading)
# Request 522 needs 4 bytes, the others 572 (their library calls return unimpErr). Refused: -50.
check_library_request:
	bgt	4f				# the replaced instruction
	lwz	11, 11144(1)
	lwz	12, CB_CONTENTS(11)
	cmplwi	12, 0
	beq	4f
	lwz	12, CB_SIZE(11)
	cmplwi	8, 522 - 512
	beq	3f
	cmplwi	12, MIN_LIBRARY_REQUEST
	blt	4f
	b	library_ok_back
3:	cmplwi	12, MIN_REQUEST_522
	blt	4f
	b	clear_status_522
4:	b	library_refused

# ---- from code+0x0864: a driver request's plug-in index (80(r1))
# Index not 0..63: badUnitErr. Entry without a driver: unitEmptyErr. The status goes to 56(r1).
check_index:
	lwz	4, 80(1)			# the replaced instruction
	cmplwi	4, LAST_INDEX
	bgt	5f
	mulli	5, 4, ENTRY_SIZE
	addi	6, rTOC, tocDriverTable
	add	5, 6, 5
	lwz	5, ENTRY_DRIVER(5)
	cmplwi	5, 0
	beq	6f
	b	index_ok_back
5:	li	3, badUnitErr
	b	7f
6:	li	3, unitEmptyErr
7:	stw	3, 56(1)
	b	bad_unit_reply

# ---- from code+0x52A4, 0x5428 and 0x5670: replace, remove and rename act only on an entry with a driver
# r5 = the entry. Without a driver each goes to its function's own -21 path. The stw is the replaced instruction.
entry_has_driver_a:
	lwz	6, ENTRY_DRIVER(5)
	cmplwi	6, 0
	beq	8f
	stw	5, 68(1)
	b	entry_a_back
8:	b	entry_a_error

entry_has_driver_b:
	lwz	6, ENTRY_DRIVER(5)
	cmplwi	6, 0
	beq	9f
	stw	5, 60(1)
	b	entry_b_back
9:	b	entry_b_error

entry_has_driver_c:
	lwz	6, ENTRY_DRIVER(5)
	cmplwi	6, 0
	beq	10f
	stw	5, 60(1)
	b	entry_c_back
10:	b	entry_c_error

# ---- from code+0x4E74: driver information, r7 = the entry; without a driver: -21
info_has_driver:
	lwz	9, ENTRY_DRIVER(7)
	cmplwi	9, 0
	beq	11f
	lwz	9, 56(7)			# the replaced instruction
	b	info_ok_back
11:	b	info_no_driver

# ---- from code+0x1404, 0x150C and 0x4008 (bl, where D11E4 called ReplyToMessage): reply, and never leave the sender
# ReplyToMessage(r3 = message ID, r4 = status, r5 = buffer, r6 = size). A reply that does not fit the sender's
# room is refused by the kernel without answering; it is sent again without data and with -50. The first word saves
# the TOC register, which the code behind each site reloads.
reply_or_refuse:
	stw	rTOC, SAVED_TOC(1)
	mflr	0
	stw	0, 8(1)
	stwu	1, -80(1)
	stw	3, 56(1)
	stw	4, 60(1)
	stw	6, 64(1)
	bl	ReplyToMessage
	lwz	rTOC, SAVED_TOC(1)
	cmpwi	3, 0
	beq	12f
	lwz	6, 64(1)
	cmpwi	6, 0				# without data there is nothing to drop
	beq	12f
	lwz	3, 56(1)
	li	4, paramErr
	li	5, 0
	li	6, 0
	bl	ReplyToMessage
	lwz	rTOC, SAVED_TOC(1)
12:	addi	1, 1, 80
	lwz	0, 8(1)
	mtlr	0
	blr

# ---- from check_library_request, request 522: its handler never writes the status it replies with, so it got what
# the last request left. Store 0 there (r7 is 0 since code+0x4074).
clear_status_522:
	stw	7, 376(1)
	b	library_ok_back
