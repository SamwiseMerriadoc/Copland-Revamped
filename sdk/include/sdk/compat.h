/*
 * compat.h -- lets Apple's Copland headers compile with GCC for the PowerPC (developer kit).
 *
 * Include it before the first Apple header (the build command does). Apple's files are not edited by
 * hand: the header tool (tools/host/sdkheaders) turns their "#pragma options align=..." lines, which GCC
 * does not know, into includes of sdk/align_mac68k.h, sdk/align_power.h and sdk/align_reset.h.
 */
#ifndef SDK_COMPAT_H
#define SDK_COMPAT_H

/* ConditionalMacros.h recognizes PowerPC code by this name of Apple's compiler. */
#ifndef __powerc
#define __powerc 1
#endif
/* GCC has no "pascal" keyword; on the PowerPC the two calling conventions are the same. */
#define pascal

#endif /* SDK_COMPAT_H */
