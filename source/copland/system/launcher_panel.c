/* ---------------------------------------------------------------------------------------------------
 * Launcher -- a window of large buttons, one for each item of the folder "Launcher Items" in the system
 * folder; a click opens the item. An application is launched; anything else, an alias included, the Finder
 * is asked to open ('aevt' 'odoc'). The family of "Energy" (panel_kit.h).
 *
 * An ordinary program kept in "Control Panels": one movable window with a close box and its own event
 * loop (small_panel_program.h). The buttons and the scroll bar are drawn here; no controls of the Control
 * Manager, no resources, no preferences. The folder is made if it is not there, and read again when the
 * window is activated or updated. A failure only beeps.
 *
 * Keys: Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "launcher_panel_logic.h"
#include "small_panel_files.h"

extern void SysBeep(int16_t duration);
extern void *NewPtrClear(int32_t byteCount);
extern OSErr DirCreate(int16_t vRefNum, int32_t parentDirID, const uint8_t *directoryName, int32_t *createdDirID);
extern OSErr NewAlias(const FSSpec *fromFile, const FSSpec *target, Handle *alias);
extern int32_t GetHandleSize(Handle h);
extern void HLock(Handle h);
extern void HUnlock(Handle h);
extern void DisposeHandle(Handle h);

/* LaunchParamBlockRec (Processes.h), 68K layout */
typedef struct PACK68K {
    uint32_t reserved1;
    uint16_t reserved2, launchBlockID;
    uint32_t launchEPBLength;
    uint16_t launchFileFlags, launchControlFlags;
    FSSpec *launchAppSpec;
    uint32_t launchProcessSN[2];
    uint32_t launchPreferredSize, launchMinimumSize, launchAvailableSize;
    void *launchAppParameters;
} LaunchParamBlockRec;
extern OSErr LaunchApplication(LaunchParamBlockRec *launchParams);

_Static_assert(sizeof(LaunchParamBlockRec) == 44, "LaunchParamBlockRec");
_Static_assert(offsetof(LaunchParamBlockRec, launchAppSpec) == 16, "launchAppSpec");

enum { kExtendedBlock = 0x4C43 /* 'LC' */, kLaunchContinue = 0x4000, kLaunchNoFileFlags = 0x0800 };
enum { kNoReply = 0x01, kAutoReturnID = -1 };
enum { kRepeatDelay = 15, kRepeatTicks = 3 };

#define SP_PANEL_REFRESH
#include "small_panel_program.h"
#include "launcher_panel_logic.h"

extern OSErr AECreateDesc(uint32_t type, const void *data, int32_t size, AEDesc *desc);
extern OSErr AEDisposeDesc(AEDesc *desc);
extern OSErr AECreateList(const void *factoring, int32_t factoredSize, Boolean isRecord, AEDesc *list);
extern OSErr AEPutDesc(AEDesc *list, int32_t index, const AEDesc *desc);
extern OSErr AEPutParamDesc(AEDesc *event, uint32_t keyword, const AEDesc *desc);
extern OSErr AECreateAppleEvent(uint32_t eventClass, uint32_t eventID, const AEDesc *target, int16_t returnID,
                                int32_t transactionID, AEDesc *event);
extern OSErr AESend(const AEDesc *event, AEDesc *reply, int32_t mode, int16_t priority, int32_t timeOut,
                    void *idleProc, void *filterProc);

static const uint8_t kTitle[] = "\x08" "Launcher";
static const uint8_t kFolderName[] = "\x0E" "Launcher Items";

static LpList *g_list;   /* allocated at the first read; NULL: no memory, the window stays empty */
static int g_top;        /* the first row shown */
static int16_t g_volume; /* the system volume */
static int32_t g_folder; /* "Launcher Items"; 0: not there */
static uint32_t g_sum;

/* ---- the folder ---- */
static void find_folder(void)
{
    static int made; /* it is made once only, at the first start */
    int16_t v = 0;
    int32_t system = 0;
    g_folder = 0;
    if (FindFolder(kOnSystemDisk, FOURCC('m', 'a', 'c', 's'), 0, &v, &system) != noErr)
        return;
    g_volume = v;
    g_folder = folder_in(v, system, kFolderName);
    if (!g_folder && !made && DirCreate(v, system, kFolderName, &g_folder) != noErr)
        g_folder = 0;
    made = 1;
}

static int sp_panel_refresh(void)
{
    CInfoPB pb;
    uint8_t name[64];
    if (!g_list)
        g_list = NewPtrClear((int32_t)sizeof *g_list);
    if (!g_list)
        return 0;
    find_folder();
    lp_clear(g_list);
    for (int index = 1; g_folder && index <= 0x7FFF && folder_item(g_volume, g_folder, index, &pb, name); index++) {
        int dir = (pb.ioFlAttrib & kDirAttribute) != 0, flags = finder_flags(&pb);
        if (flags & kFinderInvisible)
            continue;
        (void)lp_add(g_list, name + 1, name[0], dir ? 0 : pb.fdType, dir, (flags & kFinderAlias) != 0);
    }
    lp_sort(g_list);
    g_top = lp_clamp_top(g_top, g_list->count);
    uint32_t sum = lp_sum(g_list);
    int changed = sum != g_sum;
    g_sum = sum;
    return changed;
}

/* ---- opening an item ---- */
static OSErr launch(FSSpec *spec)
{
    static LaunchParamBlockRec block;
    block.launchBlockID = kExtendedBlock;
    block.launchEPBLength = sizeof block - 12; /* extendedBlockLen */
    block.launchControlFlags = kLaunchContinue | kLaunchNoFileFlags;
    block.launchAppSpec = spec;
    return LaunchApplication(&block);
}

/* The Finder's "open documents" with a list of one alias. */
static OSErr send_open(const FSSpec *spec)
{
    static const uint32_t finder = FOURCC('M', 'A', 'C', 'S');
    AEDesc target = {0, 0}, event = {0, 0}, reply = {0, 0}, list = {0, 0}, item = {0, 0};
    Handle alias = 0;
    OSErr err = NewAlias(0, spec, &alias);
    if (err == noErr && !alias)
        err = fnfErr;
    if (err == noErr) {
        HLock(alias);
        err = AECreateDesc(FOURCC('a', 'l', 'i', 's'), *alias, GetHandleSize(alias), &item);
        HUnlock(alias);
    }
    if (alias)
        DisposeHandle(alias);
    if (err == noErr)
        err = AECreateList(0, 0, 0, &list);
    if (err == noErr)
        err = AEPutDesc(&list, 0, &item);
    if (err == noErr)
        err = AECreateDesc(FOURCC('s', 'i', 'g', 'n'), &finder, 4, &target);
    if (err == noErr)
        err = AECreateAppleEvent(FOURCC('a', 'e', 'v', 't'), FOURCC('o', 'd', 'o', 'c'), &target, kAutoReturnID, 0,
                                 &event);
    if (err == noErr)
        err = AEPutParamDesc(&event, FOURCC('-', '-', '-', '-'), &list);
    if (err == noErr)
        err = AESend(&event, &reply, kNoReply, 0, -1 /* kAEDefaultTimeout */, 0, 0);
    (void)AEDisposeDesc(&event);
    (void)AEDisposeDesc(&target);
    (void)AEDisposeDesc(&list);
    (void)AEDisposeDesc(&item);
    return err;
}

static void open_item(int i)
{
    static FSSpec spec;
    const LpItem *it = lp_item(g_list, i);
    OSErr err = FSMakeFSSpec(g_volume, g_folder, it->name, &spec);
    if (err == noErr)
        err = it->program ? launch(&spec) : send_open(&spec);
    if (err != noErr)
        SysBeep(1);
}

/* ---- the window ---- */
static uint32_t sp_panel_state(void)
{
    return 0; /* the folder is read on activate and update */
}

static void sp_panel_draw(void)
{
    lp_draw_window(g_list, g_top);
}

static void draw_list(void)
{
    SetPort(g_window);
    set_back(0xDD);
    lp_draw_list(g_list, g_top);
}

static void show_top(int top)
{
    if (top != g_top) {
        g_top = top;
        draw_list();
    }
}

/* An arrow or a page area: one step, then again while the mouse stays down on it. */
static void track_step(int part)
{
    Point p;
    show_top(lp_scrolled(part, g_top, g_list->count));
    uint32_t next = TickCount() + kRepeatDelay;
    while (StillDown()) {
        GetMouse(&p);
        if ((int32_t)(TickCount() - next) >= 0 && p.h >= kLpBarLeft && p.h < kLpListRight &&
            lp_bar_part(p.v, g_top, g_list->count) == part) {
            show_top(lp_scrolled(part, g_top, g_list->count));
            next = TickCount() + kRepeatTicks;
        }
    }
}

static void track_thumb(int v)
{
    Point p;
    int grab = v - (kLpTrackTop + lp_thumb_offset(g_top, g_list->count));
    while (StillDown()) {
        GetMouse(&p);
        show_top(lp_top_at(p.v - grab - kLpTrackTop, g_list->count));
    }
}

/* Follows the mouse on a button until it goes up; 1 if it went up on it. */
static int track_cell(int i)
{
    Point p;
    int inside = 1, at = i - g_top * kLpColumns;
    lp_draw_cell(g_list, i, at, 1);
    while (StillDown()) {
        GetMouse(&p);
        int now = lp_cell_at(p.h, p.v, g_top, g_list->count) == i;
        if (now != inside) {
            inside = now;
            lp_draw_cell(g_list, i, at, inside);
        }
    }
    lp_draw_cell(g_list, i, at, 0);
    return inside;
}

static void sp_panel_click(int h, int v)
{
    if (!g_list)
        return;
    if (h >= kLpBarLeft && h < kLpListRight && lp_max_top(g_list->count)) {
        int part = lp_bar_part(v, g_top, g_list->count);
        if (part == kLpPartThumb)
            track_thumb(v);
        else if (part != kLpPartNone)
            track_step(part);
        return;
    }
    int i = lp_cell_at(h, v, g_top, g_list->count);
    if (i >= 0 && track_cell(i))
        open_item(i);
}

void LauncherPanelMain(void)
{
    sp_run(kTitle, kLpHeight);
}
