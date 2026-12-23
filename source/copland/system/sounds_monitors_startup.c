/* ---------------------------------------------------------------------------------------------------
 * "Sounds & Monitors Startup": a background program in "Mac OS Folder:Extensions" (type 'appe'). D11E4
 * keeps depth and grays or colours over a restart, but not a colour table, so Black & White on a display
 * without a 1-bit mode is set again here. Only when the panel's preferences say "bw=1" AND the display is
 * at 256 grays; otherwise nothing is changed. Then it ends.
 * It always waits for the desktop before anything else, also with nothing to do:
 *  - a display change while the system was still starting left the Power Mac 7500 on a gray screen with
 *    no desktop (SetDepth, emulator run 20261222_203209_c75_2_pm7500);
 *  - a background program that ends at once during the start crashes the Finder on the G3 and the Power
 *    Mac 7100: see F-55.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#include "display_bw.h"

typedef int16_t OSErr;

typedef struct __attribute__((packed, aligned(2))) {
    int16_t vRefNum;
    int32_t parID;
    uint8_t name[64];
} FSSpec;

typedef struct __attribute__((packed, aligned(2))) {
    uint16_t what;
    uint32_t message, when, where;
    uint16_t modifiers;
} EventRecord;

typedef struct {
    uint32_t hi, lo;
} ProcessSerialNumber;

/* ProcessInfoRec, 60 bytes: length 0, name 4, ..., signature 20 (as in debugger_switch.c). */
typedef struct {
    uint32_t length;
    uint8_t *name;
    uint32_t rest[13];
} ProcessInfoRec;

enum { kWaitMostSeconds = 180, kSettleSeconds = 5 };

extern uint8_t WaitNextEvent(uint16_t mask, EventRecord *event, uint32_t sleep, void *mouseRgn);
extern OSErr GetNextProcess(ProcessSerialNumber *psn);
extern OSErr GetProcessInformation(const ProcessSerialNumber *psn, ProcessInfoRec *info);
extern OSErr FindFolder(int16_t vRefNum, uint32_t folderType, uint8_t createFolder, int16_t *foundVRefNum,
                        int32_t *foundDirID);
extern OSErr FSMakeFSSpec(int16_t vRefNum, int32_t dirID, const uint8_t *fileName, FSSpec *spec);
extern OSErr FSpOpenDF(const FSSpec *spec, int8_t permission, int16_t *refNum);
extern OSErr FSRead(int16_t refNum, int32_t *count, void *buffer);
extern OSErr FSClose(int16_t refNum);
extern void *DMGetFirstScreenDevice(uint8_t activeOnly);

static int chosen(void)
{
    FSSpec spec;
    int16_t vref, ref;
    int32_t dir, n;
    char buf[128];
    if (FindFolder(-32768, 0x70726566u /* 'pref' */, 0, &vref, &dir) != 0 ||
        FSMakeFSSpec(vref, dir, (const uint8_t *)DBW_PREFS_NAME, &spec) != 0 || FSpOpenDF(&spec, 1, &ref) != 0)
        return 0;
    n = (int32_t)sizeof buf;
    (void)FSRead(ref, &n, buf); /* a short file reports end of file and the bytes read */
    (void)FSClose(ref);
    for (int32_t i = 0; i + 4 <= n; i++)
        if ((i == 0 || buf[i - 1] == '\r' || buf[i - 1] == '\n') && buf[i] == 'b' && buf[i + 1] == 'w' &&
            buf[i + 2] == '=')
            return buf[i + 3] == '1';
    return 0;
}

static void sleep_seconds(int seconds)
{
    EventRecord ev;
    for (int i = 0; i < seconds; i++)
        (void)WaitNextEvent(0, &ev, 60, 0); /* null events only */
}

static int finder_runs(void)
{
    ProcessSerialNumber psn = {0, 0};
    while (GetNextProcess(&psn) == 0) {
        ProcessInfoRec info;
        info.length = 60;
        info.name = 0;
        for (int i = 0; i < 13; i++)
            info.rest[i] = 0;
        if (GetProcessInformation(&psn, &info) == 0 && info.rest[3] == 0x4D414353u /* 'MACS' */)
            return 1;
    }
    return 0;
}

void SoundsMonitorsStartupMain(void)
{
    for (int i = 0; !finder_runs(); i++) {
        if (i >= kWaitMostSeconds)
            return;
        sleep_seconds(1);
    }
    sleep_seconds(kSettleSeconds); /* the desktop is drawn just after the Finder appears */
    if (!chosen())
        return;
    void *gd = DMGetFirstScreenDevice(1);
    if (gd && dbw_bits(gd) == 8 && !dbw_colour(gd) && !dbw_is_on(gd))
        dbw_set_two(gd);
}
