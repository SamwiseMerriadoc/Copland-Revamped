/* "Sleep Helper" on the host, with a made-up Power library: one call, kind Sleep, whatever the answer. */
#include <stdio.h>

#include "../../source/copland/system/sleep_helper.c"

static int calls;
static uint32_t asked_kind;
static PMStatus answer;

PMStatus PMEnterIdleState(uint32_t kind)
{
    calls++;
    asked_kind = kind;
    return answer;
}

int main(void)
{
    static const PMStatus answers[] = { kPMNoErr, kPMUnimpErr, kPMParamErr };
    int failures = 0;

    for (size_t i = 0; i < sizeof answers / sizeof answers[0]; i++) {
        calls = 0;
        asked_kind = 0;
        answer = answers[i];
        SleepHelperMain();
        if (calls != 1 || asked_kind != 3) { /* kPMIdleStateKindSleep */
            printf("FAIL: answer %d: %d calls, kind %u\n", (int)answers[i], calls, (unsigned)asked_kind);
            failures++;
        }
    }
    printf(failures ? "%d failures\n" : "all passed (%d failures)\n", failures);
    return failures != 0;
}
