/*
 * launch_probe.c — do the programs on a Copland disk start? (ADR-0009 Phase 5; the native program launches of
 * run_b2s_gui_menu_app_audit.py, in-guest instead of by pointer and keyboard. Its sixth, the PDDMaker GX desktop
 * printer, is not a program that can be launched and is opened by the cmprun recipe X-PDD instead.)
 *
 * Runs inside the CST in-guest runtime (cst_runtime.c supplies CST_Main, telemetry and the results file);
 * this file replaces cst_suite.c. Each LPR test starts one program with LaunchApplication and passes when
 * the Process Manager still lists it 10 s later. Task exceptions and debug asserts raised meanwhile are
 * reported and judged by the host, as for any CST run. The programs stay open: the Power Macintosh runs
 * all five in one boot, in this order.
 */
#include "../b3_stress_suite/guest/cst.h"

/* [TB] Processes.h; 68K alignment, which for these fields equals the natural one. */
typedef struct {
    uint32_t reserved1;
    uint16_t reserved2;
    uint16_t launchBlockID;
    uint32_t launchEPBLength;
    uint16_t launchFileFlags;
    uint16_t launchControlFlags;
    FSSpec *launchAppSpec;
    ProcessSerialNumber launchProcessSN;
    uint32_t launchPreferredSize;
    uint32_t launchMinimumSize;
    uint32_t launchAvailableSize;
    void *launchAppParameters;
} LaunchParamBlockRec;
_Static_assert(sizeof(LaunchParamBlockRec) == 44, "LaunchParamBlockRec must be 44 bytes");
extern OSErr LaunchApplication(const LaunchParamBlockRec *launchParams);

enum {
    kExtendedBlock = 0x4C43, /* 'LC' */
    kExtendedBlockLen = 32,  /* everything after launchEPBLength */
    kLaunchContinue = 0x4000,
    kLaunchNoFileFlags = 0x0800,
    kRootDirID = 2
};

/* Partial paths from the root of the boot volume, so that its name does not matter. */
static const char *program_path(int index)
{
    switch (index) {
    case 0: return ":Mac OS 8 Applications:GXSlidemaster";
    case 1: return ":Mac OS Folder:Control Panels:Sounds & Monitors"; /* was Apple's Monitors panel, retired */
    case 2: return ":Mac OS 8 Applications:StartupOpenTptATBC";
    case 3: return ":Mac OS Folder:Apple Menu Items:Chooser";
    default: return ":Mac OS Folder:Apple Menu Items:AppleTalk Setup";
    }
}

static void yield_ticks(uint32_t ticks)
{
    EventRecord ev;
    (void)WaitNextEvent(0, &ev, ticks, 0);
}

static int still_listed(const ProcessSerialNumber *psn)
{
    union { ProcessInfoRec r; uint8_t pad[256]; } info;
    for (unsigned i = 0; i < sizeof info.pad; i++) info.pad[i] = 0;
    info.r.processInfoLength = sizeof info.r;
    return GetProcessInformation(psn, &info.r) == noErr;
}

static cst_result launch_one(int index)
{
    const char *path = program_path(index);
    uint8_t pname[64];
    unsigned n = 0;
    ProcessSerialNumber self;
    union { ProcessInfoRec r; uint8_t pad[256]; } me;
    FSSpec app, target;
    LaunchParamBlockRec pb;

    while (path[n] && n < sizeof pname - 1) {
        pname[n + 1] = (uint8_t)path[n];
        n++;
    }
    pname[0] = (uint8_t)n;

    /* the runner's own file names the boot volume */
    CST_CHECK(GetCurrentProcess(&self) == noErr, "  GetCurrentProcess failed");
    for (unsigned i = 0; i < sizeof me.pad; i++) me.pad[i] = 0;
    me.r.processInfoLength = sizeof me.r;
    me.r.processAppSpec = &app;
    CST_CHECK(GetProcessInformation(&self, &me.r) == noErr, "  GetProcessInformation(self) failed");

    OSErr err = FSMakeFSSpec(app.vRefNum, kRootDirID, pname, &target);
    CST_CHECK(err == noErr, "  %s: FSMakeFSSpec -> %d", path, err);

    pb.reserved1 = 0;
    pb.reserved2 = 0;
    pb.launchBlockID = kExtendedBlock;
    pb.launchEPBLength = kExtendedBlockLen;
    pb.launchFileFlags = 0;
    pb.launchControlFlags = kLaunchContinue | kLaunchNoFileFlags;
    pb.launchAppSpec = &target;
    pb.launchProcessSN.highLongOfPSN = 0;
    pb.launchProcessSN.lowLongOfPSN = kNoProcess;
    pb.launchPreferredSize = 0;
    pb.launchMinimumSize = 0;
    pb.launchAvailableSize = 0;
    pb.launchAppParameters = 0;
    err = LaunchApplication(&pb);
    CST_CHECK(err == noErr, "  %s: LaunchApplication -> %d", path, err);

    for (uint32_t t0 = TickCount(); TickCount() - t0 < 600u;) yield_ticks(10);
    CST_CHECK(still_listed(&pb.launchProcessSN), "  %s: started but gone after 10 s", path);
    cst_log("  %s: running after 10 s", path);
    return CST_PASS;
}

/* Six characters: the runtime reads the test number from the fifth and sixth (as in "CST-03"). */
const cst_test g_cst_tests[] = {
    { "LPR-01", "launch GXSlidemaster" },
    { "LPR-02", "launch Sounds & Monitors" },
    { "LPR-03", "launch StartupOpenTptATBC" },
    { "LPR-04", "launch Chooser" },
    { "LPR-05", "launch AppleTalk Setup" },
};
const int g_cst_test_count = (int)(sizeof g_cst_tests / sizeof g_cst_tests[0]);

cst_result cst_run_test(int index)
{
    return index >= 0 && index < g_cst_test_count ? launch_one(index) : CST_SKIP;
}
