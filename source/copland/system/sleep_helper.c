/* "Sleep Helper": D11E4's Finder shows "Sleep" switched off and does nothing for it. The patched Finder starts this
 * program. It puts the Mac into light sleep (screen dark, disks rest; activity wakes it) and ends. It has no window
 * and runs in the background only. PMEnterIdleState is from the library "Power" and answers at once; its result is
 * not used, as there is nothing to show it in.
 *
 * tests/unit/test_sleep_helper_host.c builds this file with a made-up Power library. */
#include "power_management.h"

extern PMStatus PMEnterIdleState(uint32_t kind);

void SleepHelperMain(void)
{
    (void)PMEnterIdleState(kPMIdleStateKindSleep);
}
