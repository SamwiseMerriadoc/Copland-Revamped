/*
 * Structure layout of the 68K Macintosh: nothing is aligned to more than 2 bytes. One include for each
 * "#pragma options align=mac68k" of Apple's headers, so no include guard; align_reset.h ends it.
 * Difference not covered: Apple's compilers also round such a structure up to an even size when all its
 * fields are single bytes; this pragma does not.
 */
#pragma pack(push, 2)
