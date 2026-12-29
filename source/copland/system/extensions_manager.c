/* ---------------------------------------------------------------------------------------------------
 * Extensions Manager -- a control panel that switches the items of the Extensions folder on and off.
 * Switched off, an item is moved to "Extensions (Disabled)" in the system folder; switched on again, it
 * is moved back. At start-up the system runs the 'appe' items it finds in Extensions. Items the system
 * cannot do without ('appe', or creator 'dams') can be switched on but not off. The family of "Energy" (panel_kit.h).
 *
 * An ordinary program kept in "Control Panels": one movable window with a close box and its own event
 * loop. The list, its check boxes, scroll bar and button are drawn here (extensions_manager_logic.h); no
 * controls of the Control Manager, no resources, no preferences. A failure only beeps: what is shown is
 * read back from the disk.
 *
 * "Restart" asks the Finder to restart with an Apple event; only if that cannot be sent is "Restart Helper"
 * started. The panel quits when it is asked to ('aevt' 'quit').
 *
 * Keys: Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stddef.h>
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "extensions_manager_logic.h"

extern void *DMGetFirstScreenDevice(Boolean activeOnly);
extern void SysBeep(int16_t duration);
extern void *NewPtrClear(int32_t byteCount);
extern OSErr DirCreate(int16_t vRefNum, int32_t parentDirID, const uint8_t *directoryName, int32_t *createdDirID);
extern OSErr CatMove(int16_t vRefNum, int32_t dirID, const uint8_t *oldName, int32_t newDirID,
                     const uint8_t *newName);

/* CInfoPBRec (Files.h): the file view (HFileInfo), 108 bytes. For a folder, ioDirID is its own ID and the
 * attribute bit 0x10 is set. */
typedef struct PACK68K {
    void *qLink;
    int16_t qType, ioTrap;
    void *ioCmdAddr, *ioCompletion;
    int16_t ioResult;
    uint8_t *ioNamePtr;
    int16_t ioVRefNum, ioFRefNum;
    int8_t ioFVersNum, filler1;
    int16_t ioFDirIndex;
    int8_t ioFlAttrib, ioACUser;
    uint32_t fdType, fdCreator;
    uint8_t fdRest[8];
    int32_t ioDirID;
    uint16_t ioFlStBlk;
    int32_t ioFlLgLen, ioFlPyLen;
    uint16_t ioFlRStBlk;
    int32_t ioFlRLgLen, ioFlRPyLen;
    uint32_t ioFlCrDat, ioFlMdDat, ioFlBkDat;
    uint8_t ioFlXFndrInfo[16];
    int32_t ioFlParID, ioFlClpSiz;
} CInfoPB;
extern OSErr PBGetCatInfoSync(CInfoPB *pb);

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

/* Apple events */
typedef struct {
    uint32_t descriptorType;
    void *dataHandle;
} AEDesc;
extern OSErr AECreateDesc(uint32_t type, const void *data, int32_t size, AEDesc *desc);
extern OSErr AEDisposeDesc(AEDesc *desc);
extern OSErr AECreateAppleEvent(uint32_t eventClass, uint32_t eventID, const AEDesc *target, int16_t returnID,
                                int32_t transactionID, AEDesc *event);
extern OSErr AESend(const AEDesc *event, AEDesc *reply, int32_t mode, int16_t priority, int32_t timeOut,
                    void *idleProc, void *filterProc);
typedef OSErr (*HandlerProc)(const AEDesc *event, AEDesc *reply, int32_t refcon);
extern OSErr AEInstallEventHandler(uint32_t eventClass, uint32_t eventID, void *handler, int32_t refcon,
                                   uint8_t isSysHandler);
extern OSErr AEProcessAppleEvent(const EventRecord *event);

_Static_assert(sizeof(CInfoPB) == 108, "CInfoPBRec");
_Static_assert(offsetof(CInfoPB, ioDirID) == 48, "ioDirID");
_Static_assert(offsetof(CInfoPB, ioFlRLgLen) == 64, "ioFlRLgLen");
_Static_assert(sizeof(LaunchParamBlockRec) == 44, "LaunchParamBlockRec");
_Static_assert(offsetof(LaunchParamBlockRec, launchAppSpec) == 16, "launchAppSpec");

enum { kFirstTop = 60, kFirstLeft = 104 };
enum { kExtendedBlock = 0x4C43 /* 'LC' */, kLaunchContinue = 0x4000, kLaunchNoFileFlags = 0x0800 };
enum { kDirAttribute = 0x10 };
enum { kHighLevelEvent = 23, kPowerPCISA = 1, kNoReply = 0x01, kAutoReturnID = -1 };
enum { kRepeatDelay = 15, kRepeatTicks = 3 };

static const Rect kAll = {0, 0, kEmHeight, kEmWidth};
static const uint8_t kTitle[] = "\x12" "Extensions Manager";
static const uint8_t kExtensionsName[] = "\x0A" "Extensions";
static const uint8_t kDisabledName[] = "\x15" "Extensions (Disabled)";
static const uint8_t kHelperName[] = "\x0E" "Restart Helper";

static uint32_t g_qd[52]; /* QDGlobals (206 bytes, thePort at 202) */
static int g_quit, g_mono, g_one; /* g_mono: fewer than 4 bits, only black and white */
static void *g_gd;
static WindowRef g_window;
static EmList *g_list;                  /* allocated at launch; NULL: no memory, the list stays empty */
static int g_top;                       /* the first row shown */
static int16_t g_volume;                /* the system volume */
static int32_t g_system, g_on, g_off;   /* folder IDs; 0: not there */

#define PANEL_KIT_DRAW
#include "panel_kit.h"

/* ---- the primitives of the drawing rules ---- */
static void em_set(int level)
{
    grey(level);
}

static int em_mono(void)
{
    return g_mono;
}

static void em_face_ink(void)
{
    face_ink();
}

static void em_box(int top, int left, int bottom, int right)
{
    box(top, left, bottom, right);
}

static void em_frame(int top, int left, int bottom, int right)
{
    frame(top, left, bottom, right);
}

/* Painted like frame(): background = fore colour (see box). */
static void em_round(int top, int left, int bottom, int right)
{
    Rect r = {(int16_t)top, (int16_t)left, (int16_t)bottom, (int16_t)right};
    RGBBackColor(&g_fore);
    FrameRoundRect(&r, 10, 10);
    RGBBackColor(&g_back);
}

static void em_small(int flag)
{
    small_font(flag);
}

static void em_text(int h, int v, const char *s, int align, int width)
{
    uint8_t p[64];
    int n = 0;
    while (s[n] && n < 63) {
        p[n + 1] = (uint8_t)s[n];
        n++;
    }
    p[0] = (uint8_t)n;
    if (width && StringWidth(p) > width)
        while (p[0] > 1) {
            p[p[0]] = 0xC9; /* the last byte becomes the ellipsis */
            if (StringWidth(p) <= width)
                break;
            p[0]--;
        }
    int16_t wide = align ? StringWidth(p) : 0;
    MoveTo((int16_t)(align == 2 ? h - wide : h - wide / 2), (int16_t)v);
    DrawString(p);
}

#include "panel_own_icon.h" /* the custom icon of the panel's own file, else the drawing */

static void em_art(const uint8_t *art, int left, int top)
{
    if (poi_plot(left, top))
        return;
    draw_art(art, 32, left, top, 0, 0);
}

#define EM_DRAW_RULES
#include "extensions_manager_logic.h"

/* ---- the folders ---- */
static void clear_pb(CInfoPB *pb)
{
    uint8_t *p = (uint8_t *)pb;
    for (size_t i = 0; i < sizeof *pb; i++)
        p[i] = 0;
}

/* The ID of the folder `name` in the system folder, or 0. */
static int32_t folder_in_system(const uint8_t *name)
{
    CInfoPB pb;
    uint8_t copy[32];
    for (int i = 0; i <= name[0]; i++)
        copy[i] = name[i];
    clear_pb(&pb);
    pb.ioNamePtr = copy;
    pb.ioVRefNum = g_volume;
    pb.ioDirID = g_system;
    if (!g_system || PBGetCatInfoSync(&pb) != noErr || !(pb.ioFlAttrib & kDirAttribute))
        return 0;
    return pb.ioDirID;
}

static void find_folders(void)
{
    int16_t v = 0;
    int32_t dir = 0;
    if (FindFolder(kOnSystemDisk, FOURCC('m', 'a', 'c', 's'), 0, &v, &dir) == noErr) {
        g_volume = v;
        g_system = dir;
    }
    if (FindFolder(kOnSystemDisk, FOURCC('e', 'x', 't', 'n'), 0, &v, &dir) == noErr) {
        g_volume = v;
        g_on = dir;
    } else {
        g_on = folder_in_system(kExtensionsName);
    }
}

/* Every item of one folder, as far as the list has room. */
static void read_folder(int32_t folder, int enabled)
{
    CInfoPB pb;
    uint8_t name[64];
    if (!folder)
        return;
    for (int index = 1; index <= 0x7FFF; index++) {
        clear_pb(&pb);
        name[0] = 0;
        pb.ioNamePtr = name;
        pb.ioVRefNum = g_volume;
        pb.ioFDirIndex = (int16_t)index;
        pb.ioDirID = folder; /* the call overwrites it */
        if (PBGetCatInfoSync(&pb) != noErr)
            return;
        int dir = (pb.ioFlAttrib & kDirAttribute) != 0;
        if (!em_add(g_list, name + 1, name[0], dir ? 0 : pb.fdType, dir ? 0 : pb.fdCreator,
                    dir ? 0 : (uint32_t)pb.ioFlLgLen, dir ? 0 : (uint32_t)pb.ioFlRLgLen, enabled, dir))
            return;
    }
}

static void read_list(void)
{
    if (!g_list)
        return;
    g_off = folder_in_system(kDisabledName);
    em_clear(g_list);
    read_folder(g_on, 1);
    read_folder(g_off, 0);
    em_sort(g_list);
    g_top = em_clamp_top(g_top, g_list->count);
}

/* Switch the item on row `row`: move it to the other folder. */
static void toggle(int row)
{
    const EmItem *it = em_row(g_list, row);
    if (em_locked(it)) {
        SysBeep(1);
        return;
    }
    OSErr err = noErr;
    if (it->enabled && !g_off)
        err = !g_system ? fnfErr : DirCreate(g_volume, g_system, kDisabledName, &g_off);
    int32_t from = it->enabled ? g_on : g_off, to = it->enabled ? g_off : g_on;
    if (err == noErr && (!from || !to))
        err = fnfErr;
    if (err == noErr)
        err = CatMove(g_volume, from, it->name, to, 0);
    if (err == noErr)
        (void)FlushVol(0, g_volume);
    else
        SysBeep(1);
    read_list(); /* what the disk holds now */
}

/* ---- restart ---- */
/* The Finder's own restart event, sent with no reply asked for. */
static int em_send_restart(uint32_t eventClass)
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

static int em_launch_helper(void)
{
    static FSSpec helper;
    static LaunchParamBlockRec launch;
    OSErr err = FSMakeFSSpec(g_volume, g_system, kHelperName, &helper);
    if (err != noErr)
        return err;
    launch.launchBlockID = kExtendedBlock;
    launch.launchEPBLength = sizeof launch - 12; /* extendedBlockLen */
    launch.launchControlFlags = kLaunchContinue | kLaunchNoFileFlags;
    launch.launchAppSpec = &helper;
    return LaunchApplication(&launch);
}

#define EM_RESTART_RULES
#include "extensions_manager_logic.h"

/* The one place that restarts the Mac. Nothing here is unsaved, so the panel only asks and goes on. */
static int request_restart(void)
{
    return em_restart();
}

/* ---- the required Apple events ---- */
static OSErr handle_quit(const AEDesc *event, AEDesc *reply, int32_t refcon)
{
    (void)event;
    (void)reply;
    (void)refcon;
    g_quit = 1;
    return noErr;
}

static OSErr handle_open(const AEDesc *event, AEDesc *reply, int32_t refcon)
{
    (void)event;
    (void)reply;
    (void)refcon;
    return noErr;
}

/* elf2pef gives a function's address through a data word only (a TVector). */
static const HandlerProc volatile quit_proc = handle_quit;
static const HandlerProc volatile open_proc = handle_open;

static void install_handler(uint32_t eventID, HandlerProc proc)
{
    void *handler = NewRoutineDescriptor((void *)(uintptr_t)proc, 0x0FE0u /* uppAEEventHandlerProcInfo */, kPowerPCISA);
    if (handler)
        (void)AEInstallEventHandler(FOURCC('a', 'e', 'v', 't'), eventID, handler, 0, 0);
}

/* ---- the window ---- */
static void draw_window(void)
{
    SetPort(g_window);
    g_one = g_gd && dbw_bits(g_gd) == 1;
    g_mono = g_gd && (dbw_bits(g_gd) < 4 || dbw_is_on(g_gd));
    face_back();
    EraseRect(&kAll);
    em_draw_window(g_list, g_top);
}

static void draw_list(void)
{
    SetPort(g_window);
    face_back();
    em_draw_list(g_list, g_top);
}

static void redraw(void)
{
    SetPort(g_window);
    InvalRect(&kAll);
}

/* ---- the mouse and the keys ---- */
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
    show_top(em_scrolled(part, g_top, g_list->count));
    uint32_t next = TickCount() + kRepeatDelay;
    while (StillDown()) {
        GetMouse(&p);
        if ((int32_t)(TickCount() - next) >= 0 && p.h >= kEmBarLeft && p.h < kEmListRight &&
            em_bar_part(p.v, g_top, g_list->count) == part) {
            show_top(em_scrolled(part, g_top, g_list->count));
            next = TickCount() + kRepeatTicks;
        }
    }
}

static void track_thumb(int v)
{
    Point p;
    int grab = v - (kEmTrackTop + em_thumb_offset(g_top, g_list->count, kEmTravel));
    while (StillDown()) {
        GetMouse(&p);
        show_top(em_top_at(p.v - grab - kEmTrackTop, g_list->count, kEmTravel));
    }
}

static int in_button(int h, int v)
{
    return h >= kEmButtonLeft && h < kEmButtonRight && v >= kEmButtonTop && v < kEmButtonBottom;
}

static void track_button(void)
{
    Point p;
    int inside = 1;
    small_font(0);
    face_back();
    em_draw_button(1);
    while (StillDown()) {
        GetMouse(&p);
        if (in_button(p.h, p.v) != inside) {
            inside = !inside;
            em_draw_button(inside);
        }
    }
    em_draw_button(0);
    if (inside && request_restart() != noErr)
        SysBeep(1);
}

static void click(uint32_t global)
{
    uint32_t where = global;
    if (!g_list) {
        SysBeep(1);
        return;
    }
    SetPort(g_window);
    GlobalToLocal(&where);
    int v = (int16_t)(where >> 16), h = (int16_t)where;
    if (in_button(h, v)) {
        track_button();
        return;
    }
    if (h >= kEmBarLeft && h < kEmListRight && em_max_top(g_list->count)) {
        int part = em_bar_part(v, g_top, g_list->count);
        if (part == kEmPartThumb)
            track_thumb(v);
        else if (part != kEmPartNone)
            track_step(part);
        return;
    }
    int row = em_check_at(h, v, g_top, g_list->count);
    if (row >= 0) {
        toggle(row);
        draw_list();
    }
}

static void handle(EventRecord *ev)
{
    if (ev->what == 1) { /* mouseDown */
        WindowRef w = 0;
        int16_t part = FindWindow(ev->where, &w);
        if (part == 1) { /* inMenuBar */
            if ((MenuSelect(ev->where) >> 16) == kFileMenu)
                g_quit = 1;
            HiliteMenu(0);
        } else if (w != g_window) {
            return;
        } else if (part == 4) { /* inDrag */
            static const Rect limit = {-32000, -32000, 32000, 32000};
            DragWindow(w, ev->where, &limit);
        } else if (part == 6) { /* inGoAway */
            if (TrackGoAway(w, ev->where))
                g_quit = 1;
        } else if (part == 3) { /* inContent */
            if (FrontWindow() != w)
                SelectWindow(w);
            else
                click(ev->where);
        }
    } else if (ev->what == 3) { /* keyDown */
        if (ev->modifiers & 0x0100u) {
            if ((MenuKey((uint8_t)ev->message) >> 16) == kFileMenu)
                g_quit = 1;
            HiliteMenu(0);
        }
    } else if (ev->what == kHighLevelEvent) {
        (void)AEProcessAppleEvent(ev);
    } else if (ev->what == 6 && (WindowRef)(uintptr_t)ev->message == g_window) { /* updateEvt */
        BeginUpdate(g_window);
        draw_window();
        EndUpdate(g_window);
    }
}

/* ---- the program ---- */
void ExtensionsManagerMain(void)
{
    InitGraf((uint8_t *)g_qd + 202);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    FlushEvents(0xFFFF, 0);
    poi_load(); /* first: while the program's own file is the current resource file */
    install_handler(FOURCC('o', 'a', 'p', 'p'), open_proc);
    install_handler(FOURCC('q', 'u', 'i', 't'), quit_proc);

    g_list = NewPtrClear((int32_t)sizeof *g_list);
    find_folders();
    read_list();
    make_menus();
    g_gd = DMGetFirstScreenDevice(1);

    static const Rect bounds = {kFirstTop, kFirstLeft, kFirstTop + kEmHeight, kFirstLeft + kEmWidth};
    g_window = NewCWindow(0, &bounds, kTitle, 1, 4 /* noGrowDocProc */, (WindowRef)(intptr_t)-1, 1, 0);
    if (!g_window)
        return;
    redraw();
    uint32_t screen = 0;
    while (!g_quit) {
        EventRecord ev;
        if (WaitNextEvent(0xFFFF, &ev, 30, 0))
            handle(&ev);
        uint32_t now = g_gd ? (uint32_t)(dbw_bits(g_gd) * 2 + dbw_is_on(g_gd)) : 0;
        if (screen && now != screen) /* another program changed the depth */
            redraw();
        screen = now;
    }
    DisposeWindow(g_window);
}
