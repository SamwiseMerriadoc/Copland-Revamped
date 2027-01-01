# fontobjects_directory_check (F-37): read a font's 'sfnt' table directory only when the resource can hold it.
#
# File changed:  :System Libraries:FontObjectsBundle (D11E4 plus the FBB-7 and F-34 fixes),
#                FTResourceGetDirectory.
# Patched by:    fontobj_directory_fork() in ../stage4b.c, which holds these words as fontdir_new[].
#
# What was wrong: a short read (-607) of the 28-byte header was accepted, so a resource shorter than 12 bytes
# gave a table count from uninitialized stack, and the count was never checked against the resource's size.
# The directory goes into a global cache that every font call validates, so one bad font stopped all later ones.
#
# What this code does: 72 words rewritten in place at code+0x75AC. It asks for the resource's size first and
# leaves with 0 (the routine's own failed-read path, code+0x76CC) on an error, a size under 12, a version word
# of 0, more than 0x1000 tables, or a directory longer than the resource. Otherwise it does what D11E4 did.
# The last word of the window is Apple's and unchanged, so it is not written here.
# Lines marked "kept from D11E4" are instructions that D11E4's routine also has (fontdir_old[] in stage4b.c),
# moved here; so are the first two loads of each LOAD_RESOURCE. They are interleaved with ours too finely to
# be left out without making the routine unreadable.
#
# Frame (Apple's): 56 result, 60 header buffer (28 bytes: version word, then the table count), 92..100 one-entry
# read list {buffer, length, 1}, 104 resource size, 112 directory cache, 152 the caller's argument record p.
# p[0] owns the cache; p[2], p[3] name the resource (read from the instructions).

	.set	SAVED_TOC, 20
	.set	HEADER, 60
	.set	HDR_VERSION, HEADER
	.set	HDR_NUM_TABLES, HEADER + 4
	.set	IOV_BUFFER, 92
	.set	IOV_LENGTH, 96
	.set	IOV_COUNT, 100
	.set	RES_SIZE, 104
	.set	CACHE, 112
	.set	ARGS, 152
	.set	HEADER_READ, 28
	.set	eofShortRead, -607

	# r3, r4 = the resource, from the argument record
	.macro	LOAD_RESOURCE
	lwz	9, ARGS(1)
	lwz	3, 8(9)
	lwz	4, 12(9)
	.endm

# ARRAY fontdir_new IN - FILE stage4b.c BASE 0x75AC CPU ppc PART 0 284
# SYM RMCGetResourceSize=0xE550
# SYM RMCReadResource=0xE778
# SYM TCNewDirectoryCache=0x427C
# SYM TCCacheToDirectory=0x54C4
# SYM TCDisposeDirectoryCache=0x43B8
# SYM TCInitDirectoryCache=0x45D4
# SYM leave=0x76CC
	.text
	# how long is the resource? nothing below may read past that
	LOAD_RESOURCE
	addi	5, 1, RES_SIZE
	bl	RMCGetResourceSize
	lwz	2, SAVED_TOC(1)		# kept from D11E4 (moved)
	cmpwi	3, 0
	bne	leave
	lwz	8, RES_SIZE(1)
	cmplwi	8, 12			# too short for the fixed header
	blt	leave

	# read the 28-byte header into the frame
	addi	5, 1, HEADER		# kept from D11E4 (moved)
	stw	5, IOV_BUFFER(1)		# kept from D11E4 (moved)
	li	7, HEADER_READ
	stw	7, IOV_LENGTH(1)
	li	7, 1		# kept from D11E4 (moved)
	stw	7, IOV_COUNT(1)
	LOAD_RESOURCE
	li	5, 0			# offset 0 (kept from D11E4)
	addi	6, 1, IOV_BUFFER		# kept from D11E4 (moved)
	bl	RMCReadResource
	lwz	2, SAVED_TOC(1)		# kept from D11E4 (moved)
	cmpwi	3, 0
	beq	header_read
	cmpwi	3, eofShortRead		# a short read is still normal for a small font
	bne	leave
header_read:
	lwz	5, HDR_VERSION(1)
	cmpwi	5, 0
	beq	leave

	# the directory is 12 + 16 * count bytes, and must be inside the resource
	lhz	7, HDR_NUM_TABLES(1)
	cmplwi	7, 0x1000
	bgt	leave
	slwi	7, 7, 4		# kept from D11E4 (moved)
	addi	7, 7, 12		# kept from D11E4 (moved)
	lwz	8, RES_SIZE(1)
	cmplw	7, 8
	bgt	leave

	# a cache entry of that length, then read the directory into it
	stw	7, IOV_LENGTH(1)
	lwz	9, ARGS(1)		# kept from D11E4 (moved)
	lwz	3, 0(9)		# kept from D11E4 (moved)
	mr	4, 7
	bl	TCNewDirectoryCache
	stw	3, CACHE(1)		# kept from D11E4 (moved)
	cmplwi	3, 0
	beq	leave
	bl	TCCacheToDirectory
	stw	3, IOV_BUFFER(1)		# kept from D11E4 (moved)
	LOAD_RESOURCE
	li	5, 0		# kept from D11E4 (moved)
	addi	6, 1, IOV_BUFFER		# kept from D11E4 (moved)
	bl	RMCReadResource
	lwz	2, SAVED_TOC(1)		# kept from D11E4 (moved)
	cmpwi	3, 0
	beq	directory_read
	cmpwi	3, eofShortRead
	beq	directory_read
	# the read failed: give the cache entry back
	lwz	9, ARGS(1)		# kept from D11E4 (moved)
	lwz	3, 0(9)		# kept from D11E4 (moved)
	lwz	4, CACHE(1)		# kept from D11E4 (moved)
	bl	TCDisposeDirectoryCache
	b	leave
directory_read:
	lwz	9, ARGS(1)		# kept from D11E4 (moved)
	lwz	3, 0(9)		# kept from D11E4 (moved)
	lwz	4, CACHE(1)		# kept from D11E4 (moved)
	lwz	5, IOV_LENGTH(1)
	addi	5, 5, 24		# kept from D11E4 (moved)
	bl	TCInitDirectoryCache
