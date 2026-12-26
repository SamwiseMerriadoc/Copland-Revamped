/* A click on "Monitor Depth": "Sounds & Monitors" is opened once, or brought to the front; without the file or
 * after a failed call nothing happens. The File and Process Manager are stand-ins. */
#ifdef _MSC_VER
#pragma warning(disable : 4127) /* constant CHECK()s are meant */
#endif
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef int16_t OSErr;
enum { noErr = 0, fnfErr = -43, procNotFound = -600, memFullErr = -108 };
typedef struct {
    int16_t vRefNum;
    int32_t parID;
    uint8_t name[64];
} FSSpec;

OSErr FSMakeFSSpec(int16_t vref, int32_t dir, const uint8_t *name, FSSpec *spec);

#include "../../source/copland/system/control_strip_open_panel.h"

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

enum { kMax = 8 };
static struct { uint32_t type, signature; } gProcess[kMax];
static int gProcesses, gHaveFile, gLaunches, gFronts;
static OSErr gLaunchResult;
static uint32_t gFront;

OSErr FSMakeFSSpec(int16_t vref, int32_t dir, const uint8_t *name, FSSpec *spec)
{
    CHECK(vref == -1 && dir == 77 && name[0] == 17 && memcmp(name + 1, "Sounds & Monitors", 17) == 0);
    spec->vRefNum = vref;
    spec->parID = dir;
    memcpy(spec->name, name, (size_t)name[0] + 1);
    return gHaveFile ? noErr : fnfErr;
}

OSErr GetNextProcess(CsProcess *psn)
{
    if ((int)psn->lo >= gProcesses)
        return procNotFound;
    psn->lo++;
    return noErr;
}

OSErr GetProcessInformation(const CsProcess *psn, CsProcessInfo *info)
{
    CHECK(info->length == 60 && !info->name);
    info->type = gProcess[psn->lo - 1].type;
    info->signature = gProcess[psn->lo - 1].signature;
    return noErr;
}

OSErr SetFrontProcess(const CsProcess *psn)
{
    gFronts++;
    gFront = psn->lo;
    return noErr;
}

OSErr LaunchApplication(CsLaunchBlock *b)
{
    gLaunches++;
    CHECK(b->launchBlockID == kCsExtendedBlock && b->launchEPBLength == 32);
    CHECK(b->launchControlFlags == (kCsLaunchContinue | kCsLaunchNoFileFlags) && !b->launchAppParameters);
    CHECK(b->launchAppSpec && b->launchAppSpec->parID == 77);
    if (gLaunchResult != noErr)
        return gLaunchResult;
    gProcess[gProcesses].type = kCsProgramType;
    gProcess[gProcesses].signature = kCsPanelCreator;
    b->launchProcessSN.hi = 0;
    b->launchProcessSN.lo = (uint32_t)++gProcesses;
    return noErr;
}

static void start(int have_file)
{
    gProcesses = 2;
    gProcess[0].type = 0x464E4452u; /* 'FNDR' */
    gProcess[0].signature = 0x4D414353u;
    gProcess[1].type = 0x61707065u; /* 'appe': the panel's start-up program has the same creator */
    gProcess[1].signature = kCsPanelCreator;
    gHaveFile = have_file;
    gLaunches = gFronts = 0;
    gFront = 0;
    gLaunchResult = noErr;
}

int main(void)
{
    start(1); /* found: launched and brought to the front */
    cs_open_monitors(-1, 77);
    CHECK(gLaunches == 1 && gFronts == 1 && gFront == 3);
    cs_open_monitors(-1, 77); /* the second click of a double click: only to the front */
    CHECK(gLaunches == 1 && gFronts == 2 && gFront == 3 && gProcesses == 3);

    start(0); /* missing */
    cs_open_monitors(-1, 77);
    CHECK(gLaunches == 0 && gFronts == 0);
    start(1); /* no folder "Control Panels" */
    cs_open_monitors(-1, 0);
    CHECK(gLaunches == 0 && gFronts == 0);
    start(1); /* the launch fails */
    gLaunchResult = memFullErr;
    cs_open_monitors(-1, 77);
    CHECK(gLaunches == 1 && gFronts == 0 && gProcesses == 2);

    CHECK(sizeof(CsProcessInfo) >= 60);
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
