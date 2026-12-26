/* ---------------------------------------------------------------------------------------------------
 * Startup Disk -- a control panel that says which attached disk the Mac starts from. It takes the place of
 * the placeholder of the same name. The family of "Energy" (panel_kit.h, small_panel_program.h).
 *
 * The work is the Start library's (start_manager.h): the disks come from StartListDisks, the current choice
 * from GetDefaultStartup, and a click on a row calls SetDefaultStartup. What is shown is read back, so a
 * failed call leaves the list on the true state, without a message. Where the library cannot choose
 * (the Beige G3, the Power Mac 7100, Open Firmware variables that Copland has not set up) the list is greyed.
 * The settings are the machine's own (NVRAM); there is no preferences file.
 *
 * "Restart" asks the Finder to restart, as "Extensions Manager" does; only if that cannot be sent is
 * "Restart Helper" started.
 *
 * Keys: Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "startup_disk_panel_logic.h"

/* Restart */
typedef struct {
    uint32_t reserved1;
    uint16_t reserved2, launchBlockID;
    uint32_t launchEPBLength;
    uint16_t launchFileFlags, launchControlFlags;
    FSSpec *launchAppSpec;
    uint32_t launchProcessSN[2];
    uint32_t launchPreferredSize, launchMinimumSize, launchAvailableSize;
    void *launchAppParameters;
} LaunchParamBlockRec;
_Static_assert(sizeof(LaunchParamBlockRec) == 44, "LaunchParamBlockRec");
extern OSErr LaunchApplication(LaunchParamBlockRec *launchParams);
extern void SysBeep(int16_t duration);

#define SP_PANEL_REFRESH
#include "small_panel_program.h"
#include "startup_disk_panel_logic.h"

extern OSErr AECreateDesc(uint32_t type, const void *data, int32_t size, AEDesc *desc);
extern OSErr AEDisposeDesc(AEDesc *desc);
extern OSErr AECreateAppleEvent(uint32_t eventClass, uint32_t eventID, const AEDesc *target, int16_t returnID,
                                int32_t transactionID, AEDesc *event);
extern OSErr AESend(const AEDesc *event, AEDesc *reply, int32_t mode, int16_t priority, int32_t timeOut,
                    void *idleProc, void *filterProc);

enum { kExtendedBlock = 0x4C43 /* 'LC' */, kLaunchContinue = 0x4000, kLaunchNoFileFlags = 0x0800 };
enum { kNoReply = 0x01, kAutoReturnID = -1, kRootDirID = 2 };

static const uint8_t kTitle[] = "\x0C" "Startup Disk";
static SdView g_view;
static StartDisk g_disks[kSdMaxDisks];

/* The name of the start disk, as a C string; empty when it cannot be asked. */
static void start_volume_name(char *out, int room)
{
    FSSpec spec;
    int16_t vref;
    int32_t dir;
    int n = 0;
    if (FindFolder(kOnSystemDisk, FOURCC('m', 'a', 'c', 's'), 0, &vref, &dir) == noErr &&
        FSMakeFSSpec(vref, kRootDirID, (const uint8_t *)"\x00", &spec) == noErr)
        for (; n < spec.name[0] && n < room - 1; n++)
            out[n] = (char)spec.name[n + 1];
    out[n] = 0;
}

/* The disks and the choice, read anew; 1 if something changed. */
static int sp_panel_refresh(void)
{
    SdView now;
    StartDevice record;
    int n = StartListDisks(g_disks, kSdMaxDisks);
    sd_take_disks(&now, g_disks, n);
    now.can = StartCanChoose() == kStartNoErr;
    start_volume_name(now.volume, (int)sizeof now.volume);
    if (now.can) {
        GetDefaultStartup(&record);
        if (StartStatus() == kStartNoErr)
            sd_apply_record(&now, &record);
    }
    if (sd_same_view(&now, &g_view))
        return 0;
    /* field by field: a structure copy may become a call to memcpy */
    g_view.count = now.count;
    g_view.can = now.can;
    g_view.selected = now.selected;
    for (int i = 0; i < kSdRows; i++) {
        g_view.target[i] = now.target[i];
        g_view.bus[i] = now.bus[i];
        g_view.choosable[i] = now.choosable[i];
        g_view.booted[i] = now.booted[i];
        g_view.path[i] = now.path[i];
        g_view.known[i] = now.known[i];
        for (int k = 0; k < kSdName; k++)
            g_view.name[i][k] = i < now.count ? now.name[i][k] : 0;
    }
    for (int i = 0; i < (int)sizeof g_view.volume; i++)
        g_view.volume[i] = now.volume[i];
    return 1;
}

static uint32_t sp_panel_state(void)
{
    return 0;
}

static void sp_panel_draw(void)
{
    sd_draw_window(&g_view);
}

static void choose(int row)
{
    StartDevice record;
    sd_make_record(g_view.target[row], &record);
    SetDefaultStartup(&record);
    (void)sp_panel_refresh(); /* the true state, whatever the call said */
    SetPort(g_window);
    sd_draw_list(&g_view);
}

static OSErr send_restart(uint32_t eventClass)
{
    static const uint32_t finder = FOURCC('M', 'A', 'C', 'S');
    AEDesc target = {0, 0}, event = {0, 0}, reply = {0, 0};
    OSErr err = AECreateDesc(FOURCC('s', 'i', 'g', 'n'), &finder, 4, &target);
    if (err != noErr)
        return err;
    err = AECreateAppleEvent(eventClass, FOURCC('r', 'e', 's', 't'), &target, kAutoReturnID, 0, &event);
    (void)AEDisposeDesc(&target);
    if (err != noErr)
        return err;
    err = AESend(&event, &reply, kNoReply, 0, -1 /* kAEDefaultTimeout */, 0, 0);
    (void)AEDisposeDesc(&event);
    return err;
}

static OSErr start_restart_helper(void)
{
    static FSSpec helper;
    static LaunchParamBlockRec launch;
    int16_t vref;
    int32_t dir;
    OSErr err = FindFolder(kOnSystemDisk, FOURCC('m', 'a', 'c', 's'), 0, &vref, &dir);
    if (err == noErr)
        err = FSMakeFSSpec(vref, dir, (const uint8_t *)"\x0E" "Restart Helper", &helper);
    if (err != noErr)
        return err;
    launch.launchBlockID = kExtendedBlock;
    launch.launchEPBLength = sizeof launch - 12; /* extendedBlockLen */
    launch.launchControlFlags = kLaunchContinue | kLaunchNoFileFlags;
    launch.launchAppSpec = &helper;
    return LaunchApplication(&launch);
}

static void click_restart(void)
{
    Point p;
    int inside = 1;
    sd_draw_restart(1);
    while (StillDown()) {
        GetMouse(&p);
        int now = sd_hit_restart(p.h, p.v);
        if (now != inside) {
            inside = now;
            sd_draw_restart(inside);
        }
    }
    sd_draw_restart(0);
    if (inside && send_restart(FOURCC('f', 'n', 'd', 'r')) != noErr &&
        send_restart(FOURCC('F', 'N', 'D', 'R')) != noErr && start_restart_helper() != noErr)
        SysBeep(1);
}

static void sp_panel_click(int h, int v)
{
    Point p;
    int row = sd_hit_row(&g_view, h, v);
    if (sd_hit_restart(h, v)) {
        click_restart();
        return;
    }
    if (row < 0)
        return;
    while (StillDown())
        GetMouse(&p);
    GetMouse(&p);
    if (sd_hit_row(&g_view, p.h, p.v) == row && row != g_view.selected)
        choose(row);
}

void StartupDiskMain(void)
{
    g_view.selected = -1;
    sp_run(kTitle, StartCanChoose() == kStartNoErr ? kSdHeightPlain : kSdHeight);
}
