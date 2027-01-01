# opentransport_stream_close_byte (F-78): a lost network leaves stream closes that never reach the kernel.
#
# File changed:  :System Libraries:OpenTransportLib, the fragment OTNativeClientLib (fork offset 70928), the
#                stream constructor.
# Patched by:    stream_close_byte_fork() in ../stage4b.c, which holds the word in otclose_words[].
#
# What was wrong: a TSTREAM is 26 bytes of OTAllocSharedClientMem, which does not clear them. The constructor stores
# 1 in byte +25 and never writes byte +24. OTStreamClose tests bit 4 of byte +24: with what the block held before, it
# signals the stream's event group and returns, and the close never reaches the kernel.
#
# What this code does: the constructor's byte store becomes a halfword store of the same value, so byte +24 = 0 and
# byte +25 = 1.
#
# Registers (the constructor's own): r7 = this (the stream), r8 = 1. No stack use.
# The words around it are context that the patcher checks; they are not changed.

	.set	rStream, 7
	.set	rOne, 8
	.set	STREAM_FLAGS, 24		# bytes +24 (flags, tested by OTStreamClose) and +25

# TABLE otclose_words IN - FILE stage4b.c BASE 0x2764 CPU ppc
	.text
# GAP 2
	sth	rOne, STREAM_FLAGS(rStream)	# was a byte store at +25 only
# GAP 1
