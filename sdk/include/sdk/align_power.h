/*
 * The PowerPC's natural layout, for "#pragma options align=power" (no include guard). Not the same for
 * "double" and 64-bit whole numbers that are not the first field: Apple's compilers align them to 4 bytes
 * there, GCC to 8. Check a structure that holds one before relying on it.
 */
#pragma pack(push)
#pragma pack()
