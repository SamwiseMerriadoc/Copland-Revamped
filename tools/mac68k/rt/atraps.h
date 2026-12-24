/* atraps.h -- A-trap words for our 68K programs, for assembler and for GCC inline assembly (68K toolchain
 * Phase 3 preparation, B4; 2026-12-23).
 *
 * Clean room: trap words and calling conventions are those of the public Inside Macintosh descriptions;
 * nothing is taken from Apple's headers.
 *
 * In assembler (.S files, preprocessed with the host cc):   .word kTrapSysBeep
 * In C for m68k (GCC): the static inline functions below. They have NOT been compiled by a 68K C compiler
 * yet (none is installed); treat them as unverified until Phase 3 builds them.
 *
 * Toolbox traps use the Pascal convention: space for a function result is pushed first, then the arguments
 * from first to last (a Boolean or byte in the high byte of a 2-byte slot); the trap pops the arguments.
 * D0-D2 and A0-A1 are scratch. OS traps take their parameters in registers (A0 = parameter block).
 */
#ifndef COPLAND_MAC68K_ATRAPS_H
#define COPLAND_MAC68K_ATRAPS_H

/* OS traps */
#define kTrapOpen        0xA000
#define kTrapClose       0xA001
#define kTrapWrite       0xA003
#define kTrapCreate      0xA008
#define kTrapSetEOF      0xA012
#define kTrapFlushVol    0xA013
#define kTrapMaxApplZone 0xA063
/* Toolbox traps */
#define kTrapInitCursor  0xA850
#define kTrapInitGraf    0xA86E
#define kTrapSetPort     0xA873
#define kTrapDrawString  0xA884
#define kTrapTextWidth   0xA886
#define kTrapTextFont    0xA887
#define kTrapTextSize    0xA88A
#define kTrapMoveTo      0xA893
#define kTrapPaintRect   0xA8A2
#define kTrapSetStdProcs 0xA8EA
#define kTrapInitFonts   0xA8FE
#define kTrapInitWindows 0xA912
#define kTrapNewWindow   0xA913
#define kTrapInitMenus   0xA930
#define kTrapButton      0xA974
#define kTrapTickCount   0xA975
#define kTrapInitDialogs 0xA97B
#define kTrapSysBeep     0xA9C8
#define kTrapTEInit      0xA9CC
#define kTrapExitToShell 0xA9F4

#if !defined(__ASSEMBLER__) && defined(__GNUC__) && defined(__m68k__)

#define MAC_STR2(x) #x
#define MAC_STR(x) MAC_STR2(x)
#define MAC_TRAPWORD(t) ".word " MAC_STR(t) "\n\t"
#define MAC_CLOBBERS "d0", "d1", "d2", "a0", "a1", "cc", "memory"

/* A Toolbox procedure without parameters. */
#define MAC_TRAP_VOID(name, trap) \
    static inline void name(void) { __asm__ volatile (MAC_TRAPWORD(trap) : : : MAC_CLOBBERS); }

MAC_TRAP_VOID(MacInitFonts, kTrapInitFonts)
MAC_TRAP_VOID(MacInitWindows, kTrapInitWindows)
MAC_TRAP_VOID(MacInitMenus, kTrapInitMenus)
MAC_TRAP_VOID(MacTEInit, kTrapTEInit)
MAC_TRAP_VOID(MacInitCursor, kTrapInitCursor)
MAC_TRAP_VOID(MacExitToShell, kTrapExitToShell)

/* One pointer (4-byte) parameter. */
#define MAC_TRAP_PTR(name, trap) \
    static inline void name(const void *p) \
    { __asm__ volatile ("move.l %0,-(%%sp)\n\t" MAC_TRAPWORD(trap) : : "r"(p) : MAC_CLOBBERS); }

MAC_TRAP_PTR(MacInitGraf, kTrapInitGraf)          /* &thePort */
MAC_TRAP_PTR(MacInitDialogs, kTrapInitDialogs)    /* resume procedure or 0 */
MAC_TRAP_PTR(MacSetPort, kTrapSetPort)
MAC_TRAP_PTR(MacDrawString, kTrapDrawString)      /* Pascal string */
MAC_TRAP_PTR(MacPaintRect, kTrapPaintRect)
MAC_TRAP_PTR(MacSetStdProcs, kTrapSetStdProcs)

/* One INTEGER parameter. */
#define MAC_TRAP_WORD(name, trap) \
    static inline void name(short v) \
    { __asm__ volatile ("move.w %0,-(%%sp)\n\t" MAC_TRAPWORD(trap) : : "d"(v) : MAC_CLOBBERS); }

MAC_TRAP_WORD(MacTextFont, kTrapTextFont)
MAC_TRAP_WORD(MacTextSize, kTrapTextSize)
MAC_TRAP_WORD(MacSysBeep, kTrapSysBeep)

static inline void MacMoveTo(short h, short v)
{
    __asm__ volatile ("move.w %0,-(%%sp)\n\tmove.w %1,-(%%sp)\n\t" MAC_TRAPWORD(kTrapMoveTo)
                      : : "d"(h), "d"(v) : MAC_CLOBBERS);
}

static inline short MacTextWidth(const void *text, short firstByte, short byteCount)
{
    short width;
    __asm__ volatile ("clr.w -(%%sp)\n\tmove.l %1,-(%%sp)\n\tmove.w %2,-(%%sp)\n\tmove.w %3,-(%%sp)\n\t"
                      MAC_TRAPWORD(kTrapTextWidth) "move.w (%%sp)+,%0"
                      : "=d"(width) : "r"(text), "d"(firstByte), "d"(byteCount) : MAC_CLOBBERS);
    return width;
}

static inline unsigned long MacTickCount(void)
{
    unsigned long ticks;
    __asm__ volatile ("clr.l -(%%sp)\n\t" MAC_TRAPWORD(kTrapTickCount) "move.l (%%sp)+,%0"
                      : "=d"(ticks) : : MAC_CLOBBERS);
    return ticks;
}

static inline unsigned char MacButton(void)
{
    unsigned char down;
    __asm__ volatile ("clr.w -(%%sp)\n\t" MAC_TRAPWORD(kTrapButton) "move.b (%%sp)+,%0"
                      : "=d"(down) : : MAC_CLOBBERS);
    return down;
}

/* NewWindow(wStorage, boundsRect, title, visible, procID, behind, goAwayFlag, refCon): WindowPtr. */
static inline void *MacNewWindow(void *storage, const void *bounds, const void *title, unsigned char visible,
                                 short procID, void *behind, unsigned char goAway, long refCon)
{
    void *window;
    __asm__ volatile ("clr.l -(%%sp)\n\tmove.l %1,-(%%sp)\n\tmove.l %2,-(%%sp)\n\tmove.l %3,-(%%sp)\n\t"
                      "move.b %4,-(%%sp)\n\tmove.w %5,-(%%sp)\n\tmove.l %6,-(%%sp)\n\tmove.b %7,-(%%sp)\n\t"
                      "move.l %8,-(%%sp)\n\t" MAC_TRAPWORD(kTrapNewWindow) "move.l (%%sp)+,%0"
                      : "=r"(window)
                      : "r"(storage), "r"(bounds), "r"(title), "d"(visible), "d"(procID), "r"(behind),
                        "d"(goAway), "r"(refCon)
                      : MAC_CLOBBERS);
    return window;
}

/* OS traps: the parameter block in A0, the OSErr in D0. */
#define MAC_OSTRAP_PB(name, trap) \
    static inline short name(void *pb) \
    { \
        register void *a0 __asm__("a0") = pb; \
        register long d0 __asm__("d0"); \
        __asm__ volatile (MAC_TRAPWORD(trap) : "=d"(d0), "+a"(a0) : : "d1", "d2", "a1", "cc", "memory"); \
        return (short)d0; \
    }

MAC_OSTRAP_PB(MacPBOpen, kTrapOpen)
MAC_OSTRAP_PB(MacPBClose, kTrapClose)
MAC_OSTRAP_PB(MacPBWrite, kTrapWrite)
MAC_OSTRAP_PB(MacPBCreate, kTrapCreate)
MAC_OSTRAP_PB(MacPBSetEOF, kTrapSetEOF)
MAC_OSTRAP_PB(MacPBFlushVol, kTrapFlushVol)

static inline void MacMaxApplZone(void)
{
    __asm__ volatile (MAC_TRAPWORD(kTrapMaxApplZone) : : : MAC_CLOBBERS);
}

#endif /* C for m68k */
#endif
