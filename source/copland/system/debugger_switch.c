/* ---------------------------------------------------------------------------------------------------
 * DebuggerSwitch -- a faceless end-user program that switches the low-level debugger nub off.
 *
 * Copland D11E4 hands an unhandled exception in a program to the low-level nub, which waits for a
 * debugger host on the serial port. With no host the whole machine freezes. One Kernel call, made
 * from an ordinary program once the system is up, clears the nub's enable flag; from then on a
 * crashing program ends with the standard "unexpectedly quit" alert (error -2,418) and the machine
 * keeps running (Study C addendum, task 3.2: VERIFIED on pm7500, pmg3dt and pm7100, 2026-12-16..18).
 *
 * KernelDebugUtil (a 'tvect' export of Kernel) with selector 0 and a 24-byte block whose first word is
 * 'LNUB' calls ConfigureLowLevelNub(flags) before any privilege check; flags bit 0 clear = nub off.
 *
 * Owner decision 2026-12-18: end-user images only, as a companion to `enduserpatch
 * --no-debugger-traps`, installed hidden in "Mac OS Folder:Extensions" as a background-only 'appe'
 * (SIZE flags 0x1480, like D11E4's own NotificationServer). SystemProcess:LaunchBackgroundApps starts
 * every 'appe' there at boot. Goldens, CST images and play mode keep the nub. The program makes the
 * one call and returns, which ends it.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

typedef int16_t OSErr;

typedef struct {
    uint32_t magic;       /* 'LNUB' */
    uint32_t flags;       /* bit 0: nub enabled; 0 = off */
    uint32_t reserved[4]; /* must be 0 */
} LNUBBlock;

extern OSErr KernelDebugUtil(int32_t selector, LNUBBlock *block);

void DebuggerSwitchMain(void)
{
    LNUBBlock block;
    block.magic = 0x4C4E5542u; /* 'LNUB' */
    block.flags = 0u;
    block.reserved[0] = 0u;
    block.reserved[1] = 0u;
    block.reserved[2] = 0u;
    block.reserved[3] = 0u;
    (void)KernelDebugUtil(0, &block);
}
