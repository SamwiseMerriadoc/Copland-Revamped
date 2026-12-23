/* ---------------------------------------------------------------------------------------------------
 * Sounds & Monitors -- version 2 of a control panel for the screen and for sound, laid out after the
 * "Monitors & Sound" control panel of later systems: a window with three pages, "Monitor", "Sound" and
 * "Alerts".
 *
 * An ordinary program kept in "Control Panels": one movable window with a close box and an own event loop,
 * public Toolbox, Sound Manager and Display Manager calls only. Every change acts at once, and what is
 * shown afterwards is read back from the system. All pictures are drawn here or are our own (the arrays
 * below); no resources are needed.
 *
 * What the sound pages show is what the system reports. All output settings go through one small set of
 * functions (snd_*): the Sound Manager's calls, and for what D11E4's Sound Manager cannot do (a volume that
 * reaches the hardware, mute) the sound family's library "SoundFPI", looked up at run time so that the
 * program also runs where that library has no such calls.
 *
 * Preferences: "Sounds & Monitors Preferences" (Preferences folder, plain text): "page=0|1|2", "show=0|1"
 * (resolutions "Recommended" or "All"), and, so that they can be set again later, "main=0..100",
 * "balance=0..100" (50 = middle), "mute=0|1" and "alert=1..100" (what the alerts' "Mute" puts back).
 *
 * The pure logic comes first and is tested on the host (tests/unit/test_sounds_monitors_host.c builds this
 * file with SM_HOST_TEST).
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#include "display_bw.h"

/* ====================================================================== pure logic */
enum { kFullLevel = 256, kPercentMax = 100, kBalanceMiddle = 50, kBalanceSnap = 4 };
enum { kMaxAlerts = 8, kMaxModes = 16, kDepthCount = 6, kMaxModeDepths = 8 };
enum { kPageMonitor = 0, kPageSound = 1, kPageAlerts = 2, kPages = 3 };
enum { kShowRecommended = 0, kShowAll = 1 };
enum { kKeepTicks = 15 * 60 };
enum { kRepeatDelayTicks = 24, kRepeatTicks = 8 };
enum { kRowHeight = 12 };

static const uint8_t kDepthBits[kDepthCount] = {1, 2, 4, 8, 16, 32};
static const char *const kDepthNames[kDepthCount] = {"Black & White", "4", "16", "256", "Thousands",
                                                     "Millions"};

typedef struct {
    uint32_t id;      /* the display manager's mode id */
    uint32_t width, height, hertz;
    int recommended;  /* timing valid and safe */
    int ndepth;
    uint32_t depth_mode[kMaxModeDepths];
    uint8_t depth_bits[kMaxModeDepths];
} SMMode;

typedef struct {
    int count;
    SMMode mode[kMaxModes];
} SMModeList;

static int sm_clamp_percent(int v)
{
    return v < 0 ? 0 : v > kPercentMax ? kPercentMax : v;
}

/* Volumes: a slider runs 0..100, a channel's level 0..256, and the Sound Manager takes both channels in
 * one long with the right one in the high word. The balance slider runs 0..100 with 50 in the middle: at
 * volume v and balance b the quieter side is v * (100 - 2*|b - 50|) / 100. */
int sm_percent_from_level(uint32_t level)
{
    return sm_clamp_percent((int)((level * kPercentMax + kFullLevel / 2) / kFullLevel));
}

uint32_t sm_level_from_percent(int percent)
{
    return (uint32_t)sm_clamp_percent(percent) * kFullLevel / kPercentMax;
}

uint32_t sm_volume_pack(int percent, int balance)
{
    uint32_t level = sm_level_from_percent(percent), left = level, right = level;
    int b = (sm_clamp_percent(balance) - kBalanceMiddle) * 2; /* -100 (left only) .. 100 (right only) */
    if (b > 0)
        left = level * (uint32_t)(kPercentMax - b) / kPercentMax;
    else
        right = level * (uint32_t)(kPercentMax + b) / kPercentMax;
    return (right << 16) | left;
}

/* The slider positions for a volume read from the system. In silence the balance is unknown: kept. */
void sm_volume_unpack(uint32_t volume, int *percent, int *balance)
{
    uint32_t right = volume >> 16, left = volume & 0xFFFFu, loud = left > right ? left : right;
    *percent = sm_percent_from_level(loud);
    if (!loud)
        return;
    int quiet = (int)(((left > right ? right : left) * kPercentMax + loud / 2) / loud); /* 0..100 */
    int off = (kPercentMax - quiet + 1) / 2;
    *balance = left > right ? kBalanceMiddle - off : kBalanceMiddle + off;
}

/* The mouse `offset` pixels right of a slider's left end -> its value; snap: hold the middle. */
int sm_slider_value(int offset, int snap)
{
    int v = sm_clamp_percent(offset);
    if (snap && v >= kBalanceMiddle - kBalanceSnap && v <= kBalanceMiddle + kBalanceSnap)
        v = kBalanceMiddle;
    return v;
}

/* A depth has grays only at 256 and below (D11E4's HasDepth also says yes above, where the screen stays
 * in colour). */
int sm_grays_allowed(int bits)
{
    return bits <= 8;
}

/* Control part code of a scroll bar (arrows 20/21, page areas 22/23) -> step change. */
int sm_scroll_delta(int part)
{
    if (part == 20 || part == 22)
        return -1;
    if (part == 21 || part == 23)
        return 1;
    return 0;
}

/* A held scroll arrow or page area: a step at once, the next after 24 ticks, then one every 8 ticks.
 * *repeating is 0 at the start of a click. Returns 1 when a step is due (safe across a wrap). */
int sm_repeat_due(int *repeating, uint32_t *last, uint32_t now)
{
    uint32_t wait = *repeating == 0 ? 0u : *repeating == 1 ? kRepeatDelayTicks : kRepeatTicks;
    if ((uint32_t)(now - *last) < wait)
        return 0;
    *repeating = *repeating ? 2 : 1;
    *last = now;
    return 1;
}

/* A mode's timing flags: 0 = not offered (not known to be valid, bit 0), 1 = offered under "All",
 * 3 = also "Recommended" (safe, bit 1). */
int sm_mode_class(int has_timing, uint32_t timing_flags)
{
    if (!has_timing || !(timing_flags & 1u))
        return 0;
    return (timing_flags & 2u) ? 3 : 1;
}

/* Refresh rate as 16.16 fixed -> whole hertz, rounded. */
uint32_t sm_hertz(uint32_t fixed)
{
    return (fixed >> 16) + ((fixed & 0xFFFFu) >= 0x8000u ? 1u : 0u);
}

/* Add a mode unless the list is full or already has the same size and rate. Returns the new entry or 0. */
SMMode *sm_add_mode(SMModeList *list, uint32_t id, uint32_t width, uint32_t height, uint32_t hertz)
{
    SMMode *m;
    for (int i = 0; i < list->count; i++) {
        m = &list->mode[i];
        if (m->width == width && m->height == height && m->hertz == hertz)
            return 0;
    }
    if (list->count >= kMaxModes || width == 0 || height == 0)
        return 0;
    m = &list->mode[list->count++];
    m->id = id;
    m->width = width;
    m->height = height;
    m->hertz = hertz;
    m->ndepth = 0;
    return m;
}

int sm_mode_index(const SMModeList *list, uint32_t id)
{
    for (int i = 0; i < list->count; i++)
        if (list->mode[i].id == id)
            return i;
    return -1;
}

/* The depth to ask for in a new mode: the current one, else the highest below it, else the lowest. */
int sm_pick_depth(const SMMode *m, int bits)
{
    int best = -1, low = -1;
    for (int i = 0; i < m->ndepth; i++) {
        int b = m->depth_bits[i];
        if (b <= bits && (best < 0 || b > m->depth_bits[best]))
            best = i;
        if (low < 0 || b < m->depth_bits[low])
            low = i;
    }
    return best >= 0 ? best : low;
}

/* The 15-second rule of "Keep this resolution?" (safe across a wrap of the tick count). */
int sm_keep_expired(uint32_t start, uint32_t now)
{
    return (uint32_t)(now - start) >= kKeepTicks;
}

static int sm_put(char *out, int at, const char *s)
{
    while (*s)
        out[at++] = *s++;
    return at;
}

static int sm_put_dec(char *out, int at, uint32_t v)
{
    char digits[10];
    int n = 0;
    do {
        digits[n++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v);
    while (n)
        out[at++] = digits[--n];
    return at;
}

/* "640 x 480, 67 Hz"; without the rate when it is unknown. out: at least 48 bytes. Returns the length. */
int sm_mode_label(char *out, uint32_t width, uint32_t height, uint32_t hertz)
{
    int at = sm_put_dec(out, 0, width);
    at = sm_put(out, at, " x ");
    at = sm_put_dec(out, at, height);
    if (hertz) {
        at = sm_put(out, at, ", ");
        at = sm_put_dec(out, at, hertz);
        at = sm_put(out, at, " Hz");
    }
    out[at] = 0;
    return at;
}

/* The furthest a list of `count` rows can scroll in a box of `rows`. */
int sm_list_max(int count, int rows)
{
    return count > rows ? count - rows : 0;
}

/* The first row to show: `first` kept in range and moved so that `selected` (-1: none) is visible. */
int sm_list_first(int selected, int first, int count, int rows)
{
    if (selected >= 0 && selected < first)
        first = selected;
    if (selected >= first + rows)
        first = selected - rows + 1;
    if (first > sm_list_max(count, rows))
        first = sm_list_max(count, rows);
    return first < 0 ? 0 : first;
}

/* The row clicked at height v of a box whose first row starts at `top`, or -1. */
int sm_list_row_at(int v, int top, int first, int count, int rows)
{
    int row;
    if (v < top || v >= top + rows * kRowHeight)
        return -1;
    row = first + (v - top) / kRowHeight;
    return row < count ? row : -1;
}

/* What an arrow key chooses next (delta -1 or 1); with nothing chosen, the first row. */
int sm_list_step(int selected, int delta, int count)
{
    int next = selected < 0 ? 0 : selected + delta;
    if (count <= 0)
        return -1;
    return next < 0 ? 0 : next >= count ? count - 1 : next;
}

/* The strip above the line: page buttons 36 x 36 at y 9, x 78, 126 and 174, and the help button.
 * Returns the page, kPages for help, -1 for nothing. */
int sm_strip_hit(int h, int v)
{
    if (h >= 400 && h < 418 && v >= 9 && v < 27)
        return kPages;
    if (v < 9 || v >= 45)
        return -1;
    for (int i = 0; i < kPages; i++)
        if (h >= 78 + 48 * i && h < 114 + 48 * i)
            return i;
    return -1;
}

/* Brightness of column x (0..width-1) of the colour strip's ramps, 0..0xFFFF. */
uint32_t sm_ramp(int x, int width)
{
    return width > 1 ? (uint32_t)x * 0xFFFFu / (uint32_t)(width - 1) : 0u;
}

typedef struct {
    int page, show;
    int main, balance, mute, alert; /* -1 = never chosen */
    int depth;                      /* the colour depth before Grays or Black & White */
    int bw;                         /* 1: Black & White by colour table, for the start-up program */
} SMPrefs;

/* The number of a line "key=N" that starts at buf[at], or -1. */
static int sm_line_number(const char *buf, int n, int at, const char *key)
{
    int value = -1;
    while (*key) {
        if (at >= n || buf[at] != *key)
            return -1;
        at++, key++;
    }
    while (at < n && buf[at] >= '0' && buf[at] <= '9' && value < 1000)
        value = (value < 0 ? 0 : value * 10) + (buf[at++] - '0');
    return value;
}

void sm_prefs_parse(const char *buf, int n, SMPrefs *p)
{
    static const char *const key[8] = {"page=", "show=", "main=", "balance=", "mute=", "alert=", "depth=", "bw="};
    static const uint8_t most[8] = {kPages - 1, kShowAll, kPercentMax, kPercentMax, 1, kPercentMax, 32, 1};
    int *const field[8] = {&p->page, &p->show, &p->main, &p->balance, &p->mute, &p->alert, &p->depth, &p->bw};
    p->page = kPageMonitor;
    p->show = kShowRecommended;
    p->main = p->balance = p->mute = p->alert = p->depth = p->bw = -1;
    for (int i = 0; i < n; i++) {
        if (i && buf[i - 1] != '\r' && buf[i - 1] != '\n')
            continue;
        for (int k = 0; k < 8; k++) {
            int value = sm_line_number(buf, n, i, key[k]);
            if (value >= 0 && value <= most[k])
                *field[k] = value;
        }
    }
}

/* out: at least 100 bytes. Returns the length. */
int sm_prefs_format(char *out, const SMPrefs *p)
{
    static const char *const key[8] = {"page=", "show=", "main=", "balance=", "mute=", "alert=", "depth=", "bw="};
    const int value[8] = {p->page, p->show, p->main, p->balance, p->mute, p->alert, p->depth, p->bw};
    int at = 0;
    for (int k = 0; k < 8; k++) {
        if (value[k] < 0)
            continue;
        at = sm_put(out, at, key[k]);
        at = sm_put_dec(out, at, (uint32_t)value[k]);
        out[at++] = '\r';
    }
    return at;
}

#ifndef SM_HOST_TEST
/* ====================================================================== Toolbox */
typedef int16_t OSErr;
typedef uint8_t Boolean;
typedef char **Handle;
typedef uint8_t *DialogRef;
typedef Handle MenuRef;
typedef uint8_t *WindowRef;
typedef Handle ControlRef;
typedef void *UniversalProcPtr;
#define PACK68K __attribute__((packed, aligned(2)))
typedef struct PACK68K {
    int16_t top, left, bottom, right;
} Rect;
typedef struct PACK68K {
    uint16_t red, green, blue;
} RGBColor;
typedef struct PACK68K {
    int16_t v, h;
} Point;
typedef struct PACK68K {
    uint16_t what;
    uint32_t message, when, where;
    uint16_t modifiers;
} EventRecord;
typedef struct PACK68K {
    int16_t vRefNum;
    int32_t parID;
    uint8_t name[64];
} FSSpec;
typedef struct PACK68K {
    uint16_t cmd;
    int16_t param1;
    uint32_t param2;
} SndCommand;

/* Display Manager records (layouts as measured by the panel probe). */
typedef struct PACK68K {
    uint8_t *baseAddr;
    int16_t rowBytes;
    Rect bounds;
    int16_t pmVersion, packType;
    int32_t packSize, hRes, vRes;
    int16_t pixelType, pixelSize;
} PixMapStart;
typedef struct PACK68K {
    int16_t gdRefNum, gdID, gdType;
    void *gdITable;
    int16_t gdResPref;
    void *gdSearchProc, *gdCompProc;
    int16_t gdFlags;
    PixMapStart **gdPMap;
    int32_t gdRefCon;
    void *gdNextGD;
    Rect gdRect;
    int32_t gdMode;
} GDevice;
typedef GDevice **GDHandle;
typedef struct PACK68K {
    uint16_t csMode; /* the depth mode */
    uint32_t csData; /* the display mode id */
    uint16_t csPage;
    void *csBaseAddr;
    uint32_t csReserved;
} VDSwitchInfoRec;
typedef struct PACK68K {
    uint32_t csPreviousDisplayModeID, csDisplayModeID, csHorizontalPixels, csVerticalLines;
    int32_t csRefreshRate;
    uint16_t csMaxDepthMode;
    uint32_t csResolutionFlags, csReserved;
} VDResolutionInfoRec;
typedef struct PACK68K {
    uint32_t csTimingMode, csTimingReserved, csTimingFormat, csTimingData, csTimingFlags;
} VDTimingInfoRec;
typedef struct PACK68K {
    int32_t vpBaseOffset;
    int16_t vpRowBytes;
    Rect vpBounds;
    int16_t vpVersion, vpPackType;
    int32_t vpPackSize, vpHRes, vpVRes;
    int16_t vpPixelType, vpPixelSize, vpCmpCount, vpCmpSize;
    int32_t vpPlaneBytes;
} VPBlock;
typedef struct PACK68K {
    VDSwitchInfoRec *sw;
    VPBlock *vp;
    uint32_t flags, r1, r2;
} DMDepthInfoRec;
typedef struct PACK68K {
    uint32_t count;
    DMDepthInfoRec *info;
    uint32_t flags, r1, r2;
} DMDepthInfoBlockRec;
typedef struct PACK68K {
    uint32_t flags;
    VDSwitchInfoRec *sw;
    VDResolutionInfoRec *res;
    VDTimingInfoRec *timing;
    DMDepthInfoBlockRec *depths;
    void *reserved;
    const uint8_t *name;
} DMModeEntry;

_Static_assert(sizeof(EventRecord) == 16, "EventRecord");
_Static_assert(sizeof(FSSpec) == 70, "FSSpec");
_Static_assert(sizeof(SndCommand) == 8, "SndCommand");
_Static_assert(__builtin_offsetof(PixMapStart, pixelSize) == 32, "PixMap.pixelSize");
_Static_assert(__builtin_offsetof(GDevice, gdPMap) == 22, "GDevice.gdPMap");
_Static_assert(__builtin_offsetof(GDevice, gdRect) == 34, "GDevice.gdRect");
_Static_assert(sizeof(VDSwitchInfoRec) == 16, "VDSwitchInfoRec");
_Static_assert(__builtin_offsetof(VPBlock, vpPixelSize) == 32, "VPBlock.vpPixelSize");
_Static_assert(sizeof(DMModeEntry) == 28, "DMModeEntry");

enum { noErr = 0, fnfErr = -43, dupFNErr = -48 };
enum { fsRdPerm = 1, fsRdWrPerm = 3 };
enum { kOnSystemDisk = -32768 };

/* ---- D11E4 imports: InterfaceLib ---- */
extern void InitGraf(void *thePortField);
extern void InitFonts(void);
extern void InitWindows(void);
extern void InitMenus(void);
extern void TEInit(void);
extern void InitDialogs(void *resumeProc);
extern void InitCursor(void);
extern void FlushEvents(uint16_t whichMask, uint16_t stopMask);
extern uint32_t TickCount(void);
/* events and windows */
extern Boolean WaitNextEvent(uint16_t mask, EventRecord *event, uint32_t sleep, void *mouseRgn);
extern Boolean StillDown(void);
extern void GetMouse(Point *where);
extern WindowRef NewCWindow(void *storage, const Rect *bounds, const uint8_t *title, Boolean visible,
                            int16_t procID, WindowRef behind, Boolean goAway, int32_t refCon);
extern void DisposeWindow(WindowRef window);
extern int16_t FindWindow(uint32_t point, WindowRef *window);
extern WindowRef FrontWindow(void);
extern void SelectWindow(WindowRef window);
extern void DragWindow(WindowRef window, uint32_t point, const Rect *limit);
extern Boolean TrackGoAway(WindowRef window, uint32_t point);
extern void BeginUpdate(WindowRef window);
extern void EndUpdate(WindowRef window);
/* menus */
extern MenuRef NewMenu(int16_t id, const uint8_t *title);
extern void AppendMenu(MenuRef menu, const uint8_t *data);
extern void InsertMenu(MenuRef menu, int16_t before);
extern void DrawMenuBar(void);
extern void DisableItem(MenuRef menu, int16_t item);
extern int32_t MenuSelect(uint32_t point);
extern int32_t MenuKey(int16_t ch);
extern void HiliteMenu(int16_t id);
/* drawing */
extern void SetPort(void *port);
extern void InvalRect(const Rect *r);
extern void GlobalToLocal(uint32_t *point);
extern void RGBForeColor(const RGBColor *color);
extern void RGBBackColor(const RGBColor *color);
extern void PaintRect(const Rect *r);
extern void EraseRect(const Rect *r);
extern void FrameRect(const Rect *r);
extern void FrameRoundRect(const Rect *r, int16_t ovalWidth, int16_t ovalHeight);
extern void MoveTo(int16_t h, int16_t v);
extern void LineTo(int16_t h, int16_t v);
extern void TextFont(int16_t font);
extern void TextSize(int16_t size);
extern void DrawString(const uint8_t *s);
extern int16_t StringWidth(const uint8_t *s);
/* controls */
extern ControlRef NewControl(WindowRef window, const Rect *bounds, const uint8_t *title, Boolean visible,
                             int16_t value, int16_t min, int16_t max, int16_t procID,
                             int32_t refCon); /* 9th argument on the stack: "import_stack_words" */
extern void DrawControls(WindowRef window);
extern int16_t FindControl(uint32_t point, WindowRef window, ControlRef *control);
extern int16_t TrackControl(ControlRef control, uint32_t point, UniversalProcPtr action);
extern int16_t GetControlValue(ControlRef c);
extern void SetControlValue(ControlRef c, int16_t value);
extern void SetControlMaximum(ControlRef c, int16_t max);
extern void HideControl(ControlRef c);
extern void ShowControl(ControlRef c);
extern void HiliteControl(ControlRef c, int16_t state);
/* dialogs: only "Keep this resolution?" */
extern Handle NewHandle(int32_t size);
extern DialogRef NewDialog(void *storage, const Rect *bounds, const uint8_t *title, Boolean visible,
                           int16_t procID, WindowRef behind, Boolean goAway, int32_t refCon,
                           Handle items); /* 9th argument on the stack */
extern void ModalDialog(UniversalProcPtr filter, int16_t *itemHit);
extern OSErr SetDialogDefaultItem(DialogRef d, int16_t item);
extern void DisposeDialog(DialogRef d);
/* callbacks, files, resources */
extern UniversalProcPtr NewRoutineDescriptor(void *proc, uint32_t procInfo, int8_t isa);
extern void DisposeRoutineDescriptor(UniversalProcPtr upp);
extern OSErr FindFolder(int16_t vRefNum, uint32_t folderType, Boolean createFolder, int16_t *foundVRefNum,
                        int32_t *foundDirID);
extern OSErr FSMakeFSSpec(int16_t vRefNum, int32_t dirID, const uint8_t *fileName, FSSpec *spec);
extern OSErr FSpCreate(const FSSpec *spec, uint32_t creator, uint32_t fileType, int16_t scriptTag);
extern OSErr FSpOpenDF(const FSSpec *spec, int8_t permission, int16_t *refNum);
extern OSErr FSRead(int16_t refNum, int32_t *count, void *buffer);
extern OSErr FSWrite(int16_t refNum, int32_t *count, const void *buffer);
extern OSErr SetEOF(int16_t refNum, int32_t logEOF);
extern OSErr FSClose(int16_t refNum);
extern OSErr FlushVol(const uint8_t *volName, int16_t vRefNum);
extern int16_t CurResFile(void);
extern void UseResFile(int16_t refNum);
extern void SetResLoad(Boolean load);
extern int16_t Count1Resources(uint32_t type);
extern Handle Get1IndResource(uint32_t type, int16_t index);
extern void GetResInfo(Handle h, int16_t *id, uint32_t *type, uint8_t *name);
extern void DisposeHandle(Handle h);
/* the Code Fragment Manager and Mixed Mode, for the sound family's library */
extern OSErr GetSharedLibrary(const uint8_t *libName, uint32_t arch, uint32_t loadFlags, uint32_t *connID,
                              void **mainAddr, uint8_t *errName);
extern OSErr FindSymbol(uint32_t connID, const uint8_t *symName, void **symAddr, uint8_t *symClass);
extern int32_t CallUniversalProc(UniversalProcPtr upp, uint32_t procInfo, ...);
/* displays */
extern GDHandle DMGetFirstScreenDevice(Boolean activeOnly);
extern OSErr DMGetDisplayIDByGDevice(GDHandle device, uint32_t *displayID, Boolean failToMain);
extern OSErr DMSetDisplayMode(GDHandle device, uint32_t mode, uint32_t *depthMode, uint32_t reserved,
                              Handle displayState);
extern int16_t HasDepth(GDHandle device, int16_t depth, int16_t whichFlags, int16_t flags);
extern OSErr SetDepth(GDHandle device, int16_t depth, int16_t whichFlags, int16_t flags);
extern OSErr DMSaveScreenPrefs(uint32_t reserved1, uint32_t saveFlags, uint32_t reserved2);

/* ---- DisplayLib ---- */
extern OSErr DMGetDisplayMode(GDHandle device, VDSwitchInfoRec *sw);
extern OSErr DMNewDisplayModeList(uint32_t displayID, uint32_t flags, uint32_t reserved, uint32_t *count,
                                  void **list);
extern OSErr DMGetIndexedDisplayModeFromList(void *list, uint32_t index, uint32_t reserved,
                                             UniversalProcPtr iterator, void *userData);
extern OSErr DMDisposeList(void *list);

/* ---- Sound ---- */
extern OSErr GetDefaultOutputVolume(uint32_t *level);
extern OSErr SetDefaultOutputVolume(uint32_t level);
extern OSErr GetSysBeepVolume(uint32_t *level);
extern OSErr SetSysBeepVolume(uint32_t level);
/* D11E4: both take a pointer to the id. */
extern OSErr GetAlertBeepResID(int16_t *id);
extern OSErr SetAlertBeepResID(const int16_t *id);
extern void SysBeep(int16_t duration);
/* D11E4: a value to set is passed in the pointer argument itself. Never ask for 'volu': no return. */
extern OSErr GetSoundOutputInfo(void *device, uint32_t selector, void *info);
extern OSErr SetSoundOutputInfo(void *device, uint32_t selector, const void *info);
extern OSErr SndNewChannel(void **channel, int16_t synth, int32_t init, void *userRoutine);
extern OSErr SndDoCommand(void *channel, const SndCommand *command, Boolean noWait);
extern OSErr SndDisposeChannel(void *channel, Boolean quietNow);

#define FOURCC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

static const uint8_t kTitle[] = "\x11" "Sounds & Monitors";
static const uint8_t kPrefsName[] = DBW_PREFS_NAME;
static const uint8_t kNoTitle[] = "";

/* Layout, content coordinates. The test driver (build/panel) clicks by the same numbers. */
enum { kWidth = 432, kHeight = 268, kFirstTop = 60, kFirstLeft = 104 };
enum { kKeepWidth = 300, kKeepHeight = 100, kMaxItems = 8 };
static const Rect kAll = {0, 0, kHeight, kWidth};
static const Rect kDepthList = {85, 90, 154, 204}, kModeList = {115, 227, 187, 415};
static const Rect kDepthBar = {85, 188, 154, 204}, kModeBar = {115, 399, 187, 415};
static const Rect kGraysRadio = {84, 18, 102, 86}, kColorsRadio = {105, 18, 123, 86};
static const Rect kShowPopup = {87, 231, 107, 415};
static const Rect kStrip = {162, 38, 185, 180};
static const Rect kAlertList = {92, 231, 243, 411}, kAlertBar = {92, 395, 243, 411};
static const Rect kMuteBox = {121, 53, 139, 140}, kRatePopup = {180, 50, 200, 190};
/* the sliders: left end and middle line */
enum { kMainSlider = 0, kBalanceSlider = 1, kAlertSlider = 2, kSliders = 3 };
static const int16_t kSliderLeft[kSliders] = {55, 266, 55};
enum { kSliderY = 108, kRates = 2, kRateMenu = 201, kCheckProc = 1, kLists = 3 };
static const uint32_t kRate[kRates] = {0xAC440000u /* 44100 */, 0x56220000u /* 22050 */};
enum { kKeyUp = 30, kKeyDown = 31 };
enum { kAppleMenu = 128, kFileMenu = 129, kEditMenu = 130, kShowMenu = 200 };
enum { kRadioProc = 2, kScrollProc = 16, kPopupProc = 1008 };
enum { kStaticText = 8, kButton = 4, kDisabled = 0x80 };
enum { kDepthListIndex = 0, kModeListIndex = 1, kAlertListIndex = 2 };

/* ---- our own art: 4-bit indexes into kPalette, 0 = transparent ---- */
static const uint8_t kPalette[12][3] = {{0, 0, 0},       {0, 0, 0},       {255, 255, 255}, {221, 221, 221},
                                        {170, 170, 170}, {102, 102, 102}, {255, 238, 34},  {221, 153, 0},
                                        {204, 0, 0},     {51, 68, 187},   {153, 170, 238}, {34, 153, 68}};
static const uint8_t kArtMonitor[800] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x21, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x19, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x91, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x19, 0xAA, 0xAA, 0xAA, 0xAA, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x91, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x19, 0xAA, 0xAA, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x91, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x19, 0xA9, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x91, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x19, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x91, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x19, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x91, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x19, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x91, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x19, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x91, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x19, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x91, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x19, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x91, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x19, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x91, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x19, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x91, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x19, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x91, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x19, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x91, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x3B, 0x33, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x12, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x41, 0x00, 0x00,
    0x00, 0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x44, 0x44, 0x44, 0x44, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x44, 0x44, 0x44, 0x44, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x12, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x21, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x13, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x31, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x13, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x31, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
static const uint8_t kArtSun[512] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x11,
    0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x10, 0x00, 0x00, 0x11,
    0x00, 0x00, 0x00, 0x01, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x11, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x11,
    0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x10, 0x00, 0x00, 0x00, 0x00, 0x01, 0x11, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x11, 0x11, 0x10, 0x11, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x01, 0x66, 0x66, 0x61, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x16, 0x62,
    0x26, 0x66, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x62, 0x26, 0x66, 0x66, 0x61, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x16, 0x62, 0x66, 0x66, 0x66, 0x66, 0x10, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x01, 0x11, 0x11, 0x10, 0x16, 0x26, 0x66, 0x66, 0x66, 0x66, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x11, 0x11,
    0x10, 0x16, 0x26, 0x66, 0x66, 0x66, 0x67, 0x10, 0x11, 0x11, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x16, 0x66, 0x66,
    0x66, 0x66, 0x67, 0x10, 0x11, 0x11, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x16, 0x66, 0x66, 0x66, 0x66, 0x67, 0x10,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x66, 0x66, 0x66, 0x66, 0x71, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x16, 0x66, 0x66, 0x67, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x11, 0x01, 0x66, 0x77, 0x71, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x10, 0x00, 0x11,
    0x11, 0x10, 0x01, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11,
    0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x10, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x01, 0x11, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x11, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
static const uint8_t kArtSpeaker[512] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
    0x31, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x14, 0x31, 0x00, 0x00, 0x00,
    0x09, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x13, 0x34, 0x31, 0x00, 0x00, 0x00, 0x09, 0x90, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x33, 0x34, 0x31, 0x00, 0x00, 0x00, 0x09, 0x99, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x13, 0x33, 0x34, 0x31, 0x00, 0x09, 0x00, 0x00, 0x99, 0x00, 0x00, 0x00, 0x00, 0x11, 0x11, 0x11, 0x33, 0x33, 0x34,
    0x31, 0x00, 0x99, 0x90, 0x00, 0x99, 0x00, 0x00, 0x00, 0x00, 0x14, 0x44, 0x41, 0x33, 0x33, 0x34, 0x31, 0x00, 0x09, 0x90,
    0x00, 0x09, 0x90, 0x00, 0x00, 0x00, 0x14, 0x44, 0x41, 0x33, 0x33, 0x34, 0x31, 0x00, 0x00, 0x99, 0x00, 0x09, 0x90, 0x00,
    0x00, 0x00, 0x14, 0x44, 0x41, 0x33, 0x33, 0x34, 0x31, 0x00, 0x00, 0x99, 0x00, 0x09, 0x90, 0x00, 0x00, 0x00, 0x14, 0x44,
    0x41, 0x33, 0x33, 0x34, 0x31, 0x00, 0x00, 0x99, 0x00, 0x09, 0x90, 0x00, 0x00, 0x00, 0x14, 0x44, 0x41, 0x33, 0x33, 0x34,
    0x31, 0x00, 0x00, 0x99, 0x00, 0x09, 0x90, 0x00, 0x00, 0x00, 0x14, 0x44, 0x41, 0x33, 0x33, 0x34, 0x31, 0x00, 0x00, 0x99,
    0x00, 0x09, 0x90, 0x00, 0x00, 0x00, 0x14, 0x44, 0x41, 0x33, 0x33, 0x34, 0x31, 0x00, 0x09, 0x90, 0x00, 0x09, 0x90, 0x00,
    0x00, 0x00, 0x11, 0x11, 0x11, 0x33, 0x33, 0x34, 0x31, 0x00, 0x99, 0x90, 0x00, 0x99, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x13, 0x33, 0x34, 0x31, 0x00, 0x09, 0x00, 0x00, 0x99, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x33, 0x34,
    0x31, 0x00, 0x00, 0x00, 0x09, 0x99, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x34, 0x31, 0x00, 0x00, 0x00,
    0x09, 0x90, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x14, 0x31, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x31, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
static const uint8_t kArtAlert[512] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x61, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x61, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x12, 0x67, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x26,
    0x66, 0x70, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x26, 0x66, 0x71, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x66, 0x66, 0x67, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x12, 0x66, 0x66, 0x67, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x26, 0x66, 0x66, 0x66, 0x70, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x26, 0x11,
    0x11, 0x66, 0x71, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x12, 0x66, 0x11, 0x11, 0x66, 0x67, 0x10,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x12, 0x66, 0x11, 0x11, 0x66, 0x67, 0x10, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x01, 0x26, 0x66, 0x11, 0x11, 0x66, 0x66, 0x71, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x02, 0x66, 0x66, 0x11, 0x11, 0x66, 0x66, 0x67, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x12, 0x66, 0x66, 0x11,
    0x11, 0x66, 0x66, 0x67, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x26, 0x66, 0x66, 0x11, 0x11, 0x66, 0x66, 0x66,
    0x70, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x26, 0x66, 0x66, 0x11, 0x11, 0x66, 0x66, 0x66, 0x71, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x12, 0x66, 0x66, 0x66, 0x11, 0x11, 0x66, 0x66, 0x66, 0x67, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x12,
    0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x67, 0x10, 0x00, 0x00, 0x00, 0x00, 0x01, 0x26, 0x66, 0x66, 0x66, 0x66,
    0x66, 0x66, 0x66, 0x66, 0x66, 0x71, 0x00, 0x00, 0x00, 0x00, 0x01, 0x26, 0x66, 0x66, 0x66, 0x11, 0x11, 0x66, 0x66, 0x66,
    0x66, 0x71, 0x00, 0x00, 0x00, 0x00, 0x12, 0x66, 0x66, 0x66, 0x66, 0x11, 0x11, 0x66, 0x66, 0x66, 0x66, 0x67, 0x10, 0x00,
    0x00, 0x00, 0x12, 0x66, 0x66, 0x66, 0x66, 0x11, 0x11, 0x66, 0x66, 0x66, 0x66, 0x67, 0x10, 0x00, 0x00, 0x01, 0x26, 0x66,
    0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x71, 0x00, 0x00, 0x01, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77,
    0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x71, 0x00, 0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11,
    0x11, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
static const uint8_t kArtQuiet[128] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x31, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x33, 0x31, 0x00, 0x00, 0x00,
    0x01, 0x11, 0x13, 0x33, 0x31, 0x00, 0x00, 0x00, 0x01, 0x44, 0x13, 0x33, 0x31, 0x09, 0x00, 0x00, 0x01, 0x44, 0x13, 0x33,
    0x31, 0x00, 0x90, 0x00, 0x01, 0x44, 0x13, 0x33, 0x31, 0x00, 0x90, 0x00, 0x01, 0x44, 0x13, 0x33, 0x31, 0x09, 0x00, 0x00,
    0x01, 0x11, 0x13, 0x33, 0x31, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x33, 0x31, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11,
    0x31, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
static const uint8_t kArtLoud[288] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x09, 0x90, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x90, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x09, 0x00,
    0x00, 0x90, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x31, 0x00, 0x00, 0x90, 0x00, 0x09, 0x00, 0x00, 0x00, 0x00, 0x01, 0x33,
    0x31, 0x00, 0x00, 0x09, 0x00, 0x09, 0x00, 0x00, 0x01, 0x11, 0x13, 0x33, 0x31, 0x00, 0x00, 0x09, 0x00, 0x00, 0x90, 0x00,
    0x01, 0x44, 0x13, 0x33, 0x31, 0x09, 0x00, 0x00, 0x90, 0x00, 0x90, 0x00, 0x01, 0x44, 0x13, 0x33, 0x31, 0x00, 0x90, 0x00,
    0x90, 0x00, 0x90, 0x00, 0x01, 0x44, 0x13, 0x33, 0x31, 0x00, 0x90, 0x00, 0x90, 0x00, 0x90, 0x00, 0x01, 0x44, 0x13, 0x33,
    0x31, 0x09, 0x00, 0x00, 0x90, 0x00, 0x90, 0x00, 0x01, 0x11, 0x13, 0x33, 0x31, 0x00, 0x00, 0x09, 0x00, 0x00, 0x90, 0x00,
    0x00, 0x00, 0x01, 0x33, 0x31, 0x00, 0x00, 0x09, 0x00, 0x09, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x31, 0x00, 0x00, 0x90,
    0x00, 0x09, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x09, 0x00, 0x00, 0x90, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x90, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x09, 0x90, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};

/* ---- state ---- */
static uint32_t g_qd[52]; /* QDGlobals (206 bytes, thePort at 202) */
static SMPrefs g_prefs;
static int g_quit, g_mono; /* g_mono: fewer than 4 bits, only black and white */
static int g_one;           /* a real 1-bit screen: our art is drawn in black and white */

static GDHandle g_gd;
static SMModeList g_modes;
static int g_depths[kDepthCount], g_ndepths; /* indexes into kDepthBits: the rows of the depth list */
static int g_shown[kMaxModes], g_nshown;     /* indexes into g_modes: the rows of the resolution list */

static WindowRef g_window;
static ControlRef g_grays, g_colors, g_show;
static ControlRef g_bar[kLists]; /* the lists' scroll bars */
static int g_first[kLists];      /* their first rows */
static int g_list;               /* the list used last on the page, for the arrow keys */

static int g_nalerts;
static int16_t g_alert_id[kMaxAlerts];
static uint8_t g_alert_name[kMaxAlerts][32]; /* Pascal strings */

static ControlRef g_mute, g_alert_mute, g_rate_popup;
static UniversalProcPtr g_family_set, g_family_get; /* 0 where SoundFPI has no such calls */
static int g_shown_state;                   /* display_state() when the Monitor page was filled */
static int g_value[kSliders];  /* the slider positions: main volume, balance, alert volume */
static int g_muted;
static uint32_t g_rates;       /* bit i: the output offers kRate[i] */
static UniversalProcPtr g_keep_upp, g_scroll_upp, g_mode_upp;
static uint32_t g_scroll_tick, g_keep_start;
static int g_repeating, g_scrolling; /* g_scrolling: the list whose scroll bar is held */

/* ---- preferences ---- */
static OSErr prefs_spec(FSSpec *spec, Boolean create)
{
    int16_t vref;
    int32_t dir;
    OSErr err = FindFolder(kOnSystemDisk, FOURCC('p', 'r', 'e', 'f'), create, &vref, &dir);
    if (err != noErr)
        return err;
    return FSMakeFSSpec(vref, dir, kPrefsName, spec);
}

static void read_prefs(void)
{
    FSSpec spec;
    int16_t ref;
    char buf[128];
    int32_t n = 0;
    if (prefs_spec(&spec, 0) == noErr && FSpOpenDF(&spec, fsRdPerm, &ref) == noErr) {
        n = (int32_t)sizeof buf;
        (void)FSRead(ref, &n, buf); /* a short file reports end of file and the bytes read */
        (void)FSClose(ref);
    }
    sm_prefs_parse(buf, (int)n, &g_prefs);
}

static void write_prefs(void)
{
    FSSpec spec;
    int16_t ref;
    char buf[128];
    int32_t n = sm_prefs_format(buf, &g_prefs);
    OSErr err = prefs_spec(&spec, 1);
    if (err != noErr && err != fnfErr)
        return;
    err = FSpCreate(&spec, FOURCC('t', 't', 'x', 't'), FOURCC('T', 'E', 'X', 'T'), 0);
    if ((err != noErr && err != dupFNErr) || FSpOpenDF(&spec, fsRdWrPerm, &ref) != noErr)
        return;
    (void)SetEOF(ref, 0);
    (void)FSWrite(ref, &n, buf);
    (void)FSClose(ref);
    (void)FlushVol(0, spec.vRefNum);
}

/* ---- the sound output: every level, mute and rate goes through these functions ----------------------
 * D11E4's Sound Manager keeps the main volume in the open output component only and has no mute at all. A
 * system with the sound family's own calls (SoundFamilyGetOutputInfo / SoundFamilySetOutputInfo, library
 * "SoundFPI") keeps both for every program and hands them to the hardware. */
#define SELECTOR_VOLUME FOURCC('h', 'v', 'o', 'l')
#define SELECTOR_MUTE FOURCC('h', 'm', 'u', 't')
#define SELECTOR_RATE FOURCC('s', 'r', 'a', 't')
enum { kFamilyProcInfo = 0x3F1 }; /* C convention: long f(long, long) */

static UniversalProcPtr snd_symbol(uint32_t library, const uint8_t *name)
{
    void *address = 0;
    uint8_t class_ = 0;
    if (FindSymbol(library, name, &address, &class_) != noErr || !address)
        return 0;
    return NewRoutineDescriptor(address, kFamilyProcInfo, 1 /* PowerPC */);
}

static void snd_open(void)
{
    uint32_t library = 0;
    void *main_address = 0;
    uint8_t error_name[256];
    if (GetSharedLibrary((const uint8_t *)"\x08" "SoundFPI", FOURCC('p', 'w', 'p', 'c'), 1 /* load */, &library,
                         &main_address, error_name) != noErr)
        return;
    g_family_set = snd_symbol(library, (const uint8_t *)"\x18" "SoundFamilySetOutputInfo");
    g_family_get = snd_symbol(library, (const uint8_t *)"\x18" "SoundFamilyGetOutputInfo");
}

static int snd_family(void)
{
    return g_family_set && g_family_get;
}

/* Both channels, the right one in the high word. */
static uint32_t snd_level(void)
{
    uint32_t v = 0;
    if (snd_family() && CallUniversalProc(g_family_get, kFamilyProcInfo, SELECTOR_VOLUME, &v) == 0)
        return v;
    return GetDefaultOutputVolume(&v) == noErr ? v : 0;
}

static void snd_set_level(uint32_t volume)
{
    (void)SetDefaultOutputVolume(volume); /* the Sound Manager's own idea of it */
    if (snd_family())
        (void)CallUniversalProc(g_family_set, kFamilyProcInfo, SELECTOR_VOLUME, volume);
}

/* silent: the level just read is zero. Without the family's calls that is what "muted" is. */
static int snd_muted(int silent)
{
    uint32_t v = 0;
    if (snd_family() && CallUniversalProc(g_family_get, kFamilyProcInfo, SELECTOR_MUTE, &v) == 0)
        return v != 0;
    return silent;
}

/* restore: the level to go back to where mute is volume zero. */
static void snd_set_mute(int on, uint32_t restore)
{
    if (snd_family())
        (void)CallUniversalProc(g_family_set, kFamilyProcInfo, SELECTOR_MUTE, (uint32_t)on);
    else
        snd_set_level(on ? 0u : restore);
}

static uint32_t snd_rate(void)
{
    uint32_t rate = 0;
    return GetSoundOutputInfo(0, SELECTOR_RATE, &rate) == noErr ? rate : 0;
}

static void snd_set_rate(uint32_t rate)
{
    (void)SetSoundOutputInfo(0, SELECTOR_RATE, (const void *)(uintptr_t)rate);
}

/* 1 if a rate that is set reads back. Tried with the other rate, then put back. */
static int snd_rate_settable(void)
{
    uint32_t now = snd_rate(), other = now == kRate[0] ? kRate[1] : kRate[0];
    if (!now)
        return 0;
    snd_set_rate(other);
    int takes = snd_rate() == other;
    snd_set_rate(now);
    return takes;
}

/* Which of the two usual rates the output offers, as bits. */
static uint32_t snd_rates(void)
{
    uint8_t info[8] = {0}; /* a count and, unaligned, a handle to that many rates */
    uint32_t found = 0;
    if (GetSoundOutputInfo(0, FOURCC('s', 'r', 'a', 'v'), info) != noErr)
        return 0;
    int count = (info[0] << 8) | info[1];
    Handle h = (Handle)(uintptr_t)(((uint32_t)info[2] << 24) | ((uint32_t)info[3] << 16) |
                                   ((uint32_t)info[4] << 8) | info[5]);
    if (!h)
        return 0;
    for (int i = 0; i < count && i < 16; i++)
        for (int k = 0; k < kRates; k++)
            if (((const uint32_t *)*h)[i] == kRate[k])
                found |= 1u << k;
    DisposeHandle(h);
    return found;
}

/* ---- the panel's own tone: 0.1 s of a 1000 Hz square wave ---- */
enum { kToneLength = 2205 };
typedef struct PACK68K {
    uint32_t samplePtr, length, sampleRate, loopStart, loopEnd;
    uint8_t encode, baseFrequency;
    uint8_t sample[kToneLength + 1];
} SoundHeader;

static SoundHeader g_tone;
static void *g_channel;
static uint32_t g_tone_tick;

static void end_tone(void)
{
    if (g_channel)
        (void)SndDisposeChannel(g_channel, 1);
    g_channel = 0;
}

static void play_tone(void)
{
    SndCommand c;
    end_tone();
    if (!g_tone.length) {
        uint32_t phase = 0;
        for (int i = 0; i < kToneLength; i++) {
            g_tone.sample[i] = ((phase / 22050u) & 1u) ? 0x40 : 0xC0;
            phase += 2000u;
        }
        g_tone.sampleRate = 0x56220000u; /* 22050 Hz */
        g_tone.baseFrequency = 60;
        g_tone.length = kToneLength;
    }
    if (SndNewChannel(&g_channel, 5 /* sampledSynth */, 0, 0) != noErr) {
        g_channel = 0;
        return;
    }
    c.cmd = 81; /* bufferCmd */
    c.param1 = 0;
    c.param2 = (uint32_t)(uintptr_t)&g_tone;
    (void)SndDoCommand(g_channel, &c, 0);
    g_tone_tick = TickCount(); /* the channel is disposed of later, so that the tone is not cut off */
}

/* ---- alert sounds: the 'snd ' resources of the System file ---- */
static void read_alerts(void)
{
    int16_t old = CurResFile();
    UseResFile(0);
    int16_t n = Count1Resources(FOURCC('s', 'n', 'd', ' '));
    for (int16_t i = 1; i <= n && g_nalerts < kMaxAlerts; i++) {
        uint8_t name[256];
        int16_t id = 0;
        uint32_t type = 0;
        SetResLoad(0);
        Handle h = Get1IndResource(FOURCC('s', 'n', 'd', ' '), i);
        SetResLoad(1);
        if (!h)
            continue;
        name[0] = 0;
        GetResInfo(h, &id, &type, name);
        uint8_t *out = g_alert_name[g_nalerts];
        if (name[0]) {
            int len = name[0] > 31 ? 31 : name[0];
            out[0] = (uint8_t)len;
            for (volatile int k = 1; k <= len; k++)
                out[k] = name[k];
        } else {
            char text[24];
            int len = sm_put(text, 0, "Sound ");
            len = sm_put_dec(text, len, (uint32_t)(uint16_t)id);
            out[0] = (uint8_t)len;
            for (volatile int k = 0; k < len; k++)
                out[k + 1] = (uint8_t)text[k];
        }
        g_alert_id[g_nalerts++] = id;
    }
    UseResFile(old);
}

/* ---- displays ---- */
static int depth_now(void)
{
    return (**(**g_gd).gdPMap).pixelSize;
}

static int colour_now(void)
{
    return (**g_gd).gdFlags & 1; /* gdDevType: colour, not grays */
}

/* Black & White, as the display shows it: a real 1-bit mode, or the two-colour table. */
static int bw_now(void)
{
    return depth_now() == 1 || dbw_is_on(g_gd);
}

/* The Display Manager calls this once for a mode of the list. */
void sm_mode_iterator(void *userData, uint32_t index, const DMModeEntry *e);
void sm_mode_iterator(void *userData, uint32_t index, const DMModeEntry *e)
{
    (void)userData;
    (void)index;
    if (!e || !e->sw || !e->res)
        return;
    int cls = sm_mode_class(e->timing != 0, e->timing ? e->timing->csTimingFlags : 0);
    if (!cls)
        return;
    SMMode *m = sm_add_mode(&g_modes, e->sw->csData, e->res->csHorizontalPixels, e->res->csVerticalLines,
                            sm_hertz((uint32_t)e->res->csRefreshRate));
    if (!m)
        return;
    m->recommended = cls == 3;
    if (!e->depths || !e->depths->info)
        return;
    for (uint32_t i = 0; i < e->depths->count && m->ndepth < kMaxModeDepths; i++) {
        const DMDepthInfoRec *d = &e->depths->info[i];
        if (!d->sw || !d->vp)
            continue;
        m->depth_mode[m->ndepth] = d->sw->csMode;
        m->depth_bits[m->ndepth] = (uint8_t)d->vp->vpPixelSize;
        m->ndepth++;
    }
}

static void read_modes(void)
{
    uint32_t display = 0, count = 0;
    void *list = 0;
    g_modes.count = 0;
    if (!g_gd || !g_mode_upp || DMGetDisplayIDByGDevice(g_gd, &display, 0) != noErr)
        return;
    if (DMNewDisplayModeList(display, 0, 0, &count, &list) != noErr || !list)
        return;
    for (uint32_t i = 0; i < count && i < 64; i++)
        (void)DMGetIndexedDisplayModeFromList(list, i, 0, g_mode_upp, 0);
    (void)DMDisposeList(list);
}

/* ---- the lists ---- */
static const Rect *list_box(int k)
{
    return k == kDepthListIndex ? &kDepthList : k == kModeListIndex ? &kModeList : &kAlertList;
}

static int list_page(int k)
{
    return k == kAlertListIndex ? kPageAlerts : kPageMonitor;
}

static int list_rows(int k)
{
    return (list_box(k)->bottom - list_box(k)->top - 2) / kRowHeight;
}

static int list_count(int k)
{
    return k == kDepthListIndex ? g_ndepths : k == kModeListIndex ? g_nshown : g_nalerts;
}

static int list_selected(int k)
{
    if (k == kDepthListIndex) {
        if (bw_now())
            return 0; /* the first row is Black & White */
        for (int i = 1; i < g_ndepths; i++)
            if (kDepthBits[g_depths[i]] == depth_now())
                return i;
    } else if (k == kModeListIndex) {
        VDSwitchInfoRec sw;
        if (DMGetDisplayMode(g_gd, &sw) == noErr)
            for (int i = 0; i < g_nshown; i++)
                if (g_modes.mode[g_shown[i]].id == sw.csData)
                    return i;
    } else {
        int16_t id = 0;
        if (GetAlertBeepResID(&id) == noErr)
            for (int i = 0; i < g_nalerts; i++)
                if (g_alert_id[i] == id)
                    return i;
    }
    return -1;
}

static void list_update_bar(int k)
{
    g_first[k] = sm_list_first(list_selected(k), g_first[k], list_count(k), list_rows(k));
    SetControlMaximum(g_bar[k], (int16_t)sm_list_max(list_count(k), list_rows(k)));
    SetControlValue(g_bar[k], (int16_t)g_first[k]);
}

/* ---- drawing ---- */
static RGBColor g_fore;                                   /* the colour box() and frame() paint with */
static RGBColor g_back = {0xFFFF, 0xFFFF, 0xFFFF};        /* the background: erasing, text, controls */

static void set_fore(const RGBColor *c)
{
    g_fore = *c;
    RGBForeColor(c);
}

static void fore(int r, int g, int b) /* 0..255 */
{
    RGBColor c = {(uint16_t)(r * 257), (uint16_t)(g * 257), (uint16_t)(b * 257)};
    set_fore(&c);
}

/* A grey; with fewer than 4 bits a light one is white and a dark one black. */
static void grey(int level)
{
    if (g_mono)
        level = level >= 0x80 ? 255 : 0;
    fore(level, level, level);
}

static void set_back(int level)
{
    if (g_mono)
        level = 255;
    g_back.red = g_back.green = g_back.blue = (uint16_t)(level * 257);
    RGBBackColor(&g_back);
}

/* Solid painting is done with the background set to the same colour. With 4 grays or 4 colours QuickDraw
 * otherwise turns a light colour on a white background into black: two different colours that give the
 * same pixel value. The pattern is solid, so the background colour paints nothing itself. */
static void box(int top, int left, int bottom, int right)
{
    Rect r = {(int16_t)top, (int16_t)left, (int16_t)bottom, (int16_t)right};
    RGBBackColor(&g_fore);
    PaintRect(&r);
    RGBBackColor(&g_back);
}

static void frame(int top, int left, int bottom, int right)
{
    Rect r = {(int16_t)top, (int16_t)left, (int16_t)bottom, (int16_t)right};
    RGBBackColor(&g_fore);
    FrameRect(&r);
    RGBBackColor(&g_back);
}

static void draw_art(const uint8_t *art, int size, int left, int top, int dim, int mirror)
{
    for (int y = 0; y < size; y++) {
        const uint8_t *row = art + y * (size / 2);
        for (int x = 0; x < size;) {
            int index = (row[x / 2] >> ((x & 1) ? 0 : 4)) & 15, end = x + 1;
            while (end < size && ((row[end / 2] >> ((end & 1) ? 0 : 4)) & 15) == index)
                end++;
            if (index) {
                const uint8_t *c = kPalette[index];
                if (g_one) { /* by brightness: QuickDraw alone makes every colour but white black */
                    int v = (c[0] * 30 + c[1] * 59 + c[2] * 11) / 100 >= 128 ? 255 : 0;
                    fore(v, v, v);
                } else {
                    fore(c[0] >> dim, c[1] >> dim, c[2] >> dim);
                }
                box(top + y, left + (mirror ? size - end : x), top + y + 1, left + (mirror ? size - x : end));
            }
            x = end;
        }
    }
}

/* A C string at (h, v), in the current font; centred on h if centre. */
static void text(int h, int v, const char *s, int centre)
{
    uint8_t p[64];
    int n = 0;
    while (s[n] && n < 63) {
        p[n + 1] = (uint8_t)s[n];
        n++;
    }
    p[0] = (uint8_t)n;
    MoveTo((int16_t)(centre ? h - StringWidth(p) / 2 : h), (int16_t)v);
    DrawString(p);
}

static void small_font(int small)
{
    TextFont(small ? 3 /* Geneva */ : 0 /* the system font */);
    TextSize(small ? 9 : 0);
}

/* The two-tone edge of a raised (light above and left) or pressed thing. */
static void bevel(int top, int left, int bottom, int right, int light, int dark)
{
    grey(light);
    box(top, left, top + 1, right);
    box(top, left, bottom, left + 1);
    grey(dark);
    box(bottom - 1, left, bottom, right);
    box(top, right - 1, bottom, right);
}

/* Page button i (0..2), pressed in and dark when it is the page shown or held by the mouse. */
static void draw_tab(int i, int pressed)
{
    static const uint8_t *const art[kPages] = {kArtSun, kArtSpeaker, kArtAlert};
    static const char *const name[kPages] = {"Monitor", "Sound", "Alerts"};
    int left = 78 + 48 * i;
    Rect r = {9, (int16_t)left, 45, (int16_t)(left + 36)};
    set_back(0xDD);
    EraseRect(&r);
    if (g_mono) {
        grey(255);
        box(9, left, 45, left + 36);
    } else {
        grey(pressed ? 0x77 : 0xEE);
        box(10, left + 1, 44, left + 35);
        bevel(10, left + 1, 44, left + 35, pressed ? 0x44 : 0xFF, pressed ? 0xAA : 0x99);
    }
    draw_art(art[i], 32, left + 2, 11, pressed && !g_mono, 0);
    grey(0);
    FrameRoundRect(&r, 8, 8);
    if (pressed && g_mono)
        frame(10, left + 1, 44, left + 35);
    small_font(1);
    grey(0);
    text(left + 18, 56, name[i], 1);
    small_font(0);
}

static void draw_strip(void)
{
    draw_art(kArtMonitor, 40, 12, 6, 0, 0);
    for (int i = 0; i < kPages; i++)
        draw_tab(i, i == g_prefs.page);
    Rect help = {9, 400, 27, 418};
    grey(0xEE);
    box(10, 401, 26, 417);
    bevel(10, 401, 26, 417, 0xFF, 0x99);
    grey(0);
    FrameRoundRect(&help, 6, 6);
    text(409, 23, "?", 1);
    grey(g_mono ? 0 : 0x88);
    box(65, 0, 66, kWidth);
    grey(0xFF);
    box(66, 0, 67, kWidth);
}

/* An etched box with its title breaking the top line. */
static void group(int left, int top, int right, int bottom, const char *title)
{
    uint8_t p[32];
    int n = 0;
    top -= 3; /* as measured against the line under the strip */
    if (!g_mono) { /* in black and white one black line */
        grey(0xFF);
        frame(top + 1, left + 1, bottom + 1, right + 1);
    }
    grey(g_mono ? 0 : 0x88);
    frame(top, left, bottom, right);
    while (title[n]) {
        p[n + 1] = (uint8_t)title[n];
        n++;
    }
    p[0] = (uint8_t)n;
    Rect gap = {(int16_t)top, (int16_t)(left + 8), (int16_t)(top + 2), (int16_t)(left + 14 + StringWidth(p))};
    set_back(0xDD);
    EraseRect(&gap);
    grey(0);
    MoveTo((int16_t)(left + 11), (int16_t)(top + 5));
    DrawString(p);
}

static void draw_list(int k)
{
    const Rect *r = list_box(k);
    int rows = list_rows(k), count = list_count(k), selected = list_selected(k);
    grey(0xFF);
    box(r->top, r->left, r->bottom, r->right - 16);
    small_font(1);
    for (int i = 0; i < rows && g_first[k] + i < count; i++) {
        int at = g_first[k] + i, top = r->top + 1 + i * kRowHeight;
        if (at == selected) {
            grey(g_mono ? 0 : 0xCC);
            box(top, r->left + 1, top + kRowHeight, r->right - 16);
        }
        grey(g_mono && at == selected ? 255 : 0);
        char label[48];
        if (k == kAlertListIndex) {
            MoveTo((int16_t)(r->left + 5), (int16_t)(top + 10));
            DrawString(g_alert_name[at]);
            continue;
        }
        const char *s = label;
        if (k == kDepthListIndex) {
            s = kDepthNames[g_depths[at]];
        } else {
            const SMMode *m = &g_modes.mode[g_shown[at]];
            (void)sm_mode_label(label, m->width, m->height, m->hertz);
        }
        text(r->left + 5, top + 10, s, 0);
    }
    small_font(0);
    grey(0);
    FrameRect(r);
}

static void draw_colour_strip(void)
{
    int width = kStrip.right - kStrip.left - 2, colour = colour_now();
    grey(0);
    FrameRect(&kStrip);
    if (g_one) { /* the ramp as two halves */
        box(kStrip.top + 1, kStrip.left + 1, kStrip.bottom - 1, kStrip.left + 1 + width / 2);
        grey(255);
        box(kStrip.top + 1, kStrip.left + 1 + width / 2, kStrip.bottom - 1, kStrip.right - 1);
        return;
    }
    for (int x = 0; x < width; x++) {
        uint16_t v = (uint16_t)sm_ramp(x, width);
        for (int band = 0; band < 4; band++) {
            RGBColor c = {v, v, v};
            if (colour && band < 3) {
                c.red = band == 0 ? v : 0;
                c.green = band == 1 ? v : 0;
                c.blue = band == 2 ? v : 0;
            }
            set_fore(&c);
            int top = kStrip.top + 1 + band * 5;
            box(top, kStrip.left + 1 + x, band == 3 ? kStrip.bottom - 1 : top + 5, kStrip.left + 2 + x);
        }
    }
}

/* Slider k: a track 4 high and a thumb 13 x 14 pointed at the bottom. old >= 0: the thumb was at `old`. */
static void draw_slider(int k, int old)
{
    int x = kSliderLeft[k], v = g_value[k], y = kSliderY;
    Rect gone = {(int16_t)(y - 8), (int16_t)(x + (old < 0 ? 0 : old) - 7), (int16_t)(y + 8),
                 (int16_t)(x + (old < 0 ? kPercentMax : old) + 8)};
    set_back(0xDD);
    EraseRect(&gone);
    if (k == kBalanceSlider) { /* the middle's tick */
        grey(0x55);
        box(y - 8, x + 50, y - 4, x + 51);
    }
    grey(0x66);
    box(y - 2, x - 1, y - 1, x + kPercentMax + 1);
    box(y - 1, x - 2, y + 1, x - 1);
    grey(0x99);
    box(y - 1, x - 1, y + 2, x + kPercentMax + 1);
    grey(0xFF);
    box(y + 2, x - 1, y + 3, x + kPercentMax + 2);
    box(y - 1, x + kPercentMax + 1, y + 2, x + kPercentMax + 2);
    /* the thumb: a square top and six narrowing rows */
    int cx = x + v;
    grey(0);
    box(y - 7, cx - 6, y + 2, cx + 7);
    for (int i = 0; i < 5; i++)
        box(y + 2 + i, cx - 5 + i, y + 3 + i, cx + 6 - i);
    grey(0xBB);
    box(y - 6, cx - 5, y + 2, cx + 6);
    for (int i = 0; i < 4; i++)
        box(y + 2 + i, cx - 4 + i, y + 3 + i, cx + 5 - i);
    grey(0xFF);
    box(y - 6, cx - 5, y - 5, cx + 5);
    box(y - 6, cx - 5, y + 2, cx - 4);
    grey(0x55);
    for (int i = -2; i <= 2; i += 2)
        box(y - 4, cx + i, y + 1, cx + i + 1);
}

/* The two speakers at the ends of a volume slider. */
static void draw_volume(int k)
{
    draw_art(kArtQuiet, 16, kSliderLeft[k] - 30, kSliderY - 8, 0, 0);
    draw_art(kArtLoud, 24, kSliderLeft[k] + 110, kSliderY - 12, 0, 0);
    draw_slider(k, -1);
}

static void draw_page(void)
{
    if (g_prefs.page == kPageMonitor && g_gd) {
        group(9, 78, 211, 192, "Color Depth");
        group(220, 78, 422, 192, "Resolution");
        draw_list(kDepthListIndex);
        draw_list(kModeListIndex);
        draw_colour_strip();
    } else if (g_prefs.page == kPageSound) {
        group(9, 78, 211, 150, "Main Volume");
        group(220, 78, 422, 150, "Balance");
        draw_volume(kMainSlider);
        small_font(1);
        grey(0);
        text(232, kSliderY + 4, "L", 0);
        text(398, kSliderY + 4, "R", 0);
        small_font(0);
        draw_art(kArtQuiet, 16, 241, kSliderY - 8, 0, 1);
        draw_art(kArtQuiet, 16, 377, kSliderY - 8, 0, 0);
        draw_slider(kBalanceSlider, -1);
        if (g_rate_popup)
            group(9, 165, 211, 215, "Sound Output Quality");
    } else if (g_prefs.page == kPageAlerts) {
        group(9, 78, 211, 150, "Alert Volume");
        group(220, 78, 422, 257, "Alert Sound");
        draw_volume(kAlertSlider);
        draw_list(kAlertListIndex);
    }
}

static void draw_window(void)
{
    SetPort(g_window);
    g_mono = g_gd && (depth_now() < 4 || bw_now());
    g_one = g_gd && depth_now() == 1;
    set_back(0xDD);
    EraseRect(&kAll);
    small_font(0);
    draw_strip();
    draw_page();
    grey(0);
    set_back(0xDD); /* the controls fill with the background colour */
    DrawControls(g_window);
}

static void redraw(void)
{
    SetPort(g_window);
    InvalRect(&kAll);
}

/* ---- the Monitor page's state, read from the system ---- */
/* Depth, grays or colours, Black & White: what the page was last drawn from. Another program, or our
 * start-up program, can change the display while the panel is open. */
static int display_state(void)
{
    return g_gd ? depth_now() * 4 + colour_now() * 2 + bw_now() : 0;
}

static void show_monitor(void)
{
    if (!g_gd)
        return;
    int colour = colour_now(), any_colours = 0;
    g_shown_state = display_state();
    g_depths[0] = 0; /* Black & White, on every display */
    g_ndepths = 1;
    for (int i = 0; i < kDepthCount; i++) {
        int grays = HasDepth(g_gd, kDepthBits[i], 1, 0) != 0, colours = HasDepth(g_gd, kDepthBits[i], 1, 1) != 0;
        grays = grays && sm_grays_allowed(kDepthBits[i]);
        any_colours |= colours;
        /* in grays the higher depths stay in the list: choosing one goes to colours */
        if (i && (colour ? colours : grays || (colours && !sm_grays_allowed(kDepthBits[i]))))
            g_depths[g_ndepths++] = i;
    }
    g_nshown = 0;
    for (int i = 0; i < g_modes.count; i++)
        if (g_prefs.show == kShowAll || g_modes.mode[i].recommended)
            g_shown[g_nshown++] = i;
    SetPort(g_window);
    set_back(0xDD);
    SetControlValue(g_grays, (int16_t)!colour);
    SetControlValue(g_colors, (int16_t)colour);
    HiliteControl(g_grays, 0); /* above 256, Grays goes to 256 grays */
    HiliteControl(g_colors, any_colours ? 0 : 255);
    if (g_show)
        SetControlValue(g_show, (int16_t)(g_prefs.show + 1));
    list_update_bar(kDepthListIndex);
    list_update_bar(kModeListIndex);
    redraw();
}

/* ---- the sound pages' state, read from the system ---- */
static void show_sound(void)
{
    uint32_t beep = 0;
    sm_volume_unpack(snd_level(), &g_value[kMainSlider], &g_value[kBalanceSlider]);
    if (GetSysBeepVolume(&beep) == noErr) {
        int unused = kBalanceMiddle;
        sm_volume_unpack(beep, &g_value[kAlertSlider], &unused);
    }
    g_muted = snd_muted(g_value[kMainSlider] == 0); /* one reading: box and slider agree */
    SetPort(g_window);
    set_back(0xDD);
    if (g_mute)
        SetControlValue(g_mute, (int16_t)g_muted);
    if (g_alert_mute)
        SetControlValue(g_alert_mute, (int16_t)(g_value[kAlertSlider] == 0));
    if (g_rate_popup) {
        uint32_t rate = snd_rate();
        /* item 1 is 44.100 kHz, item 2 is 22.050 kHz */
        for (int i = 0; i < kRates; i++)
            if (rate == kRate[i])
                SetControlValue(g_rate_popup, (int16_t)(i + 1));
    }
    list_update_bar(kAlertListIndex);
    redraw();
}

static void show_page(void)
{
    const struct {
        ControlRef control;
        int page;
    } all[] = {{g_grays, kPageMonitor}, {g_colors, kPageMonitor}, {g_show, kPageMonitor},
               {g_bar[kDepthListIndex], kPageMonitor}, {g_bar[kModeListIndex], kPageMonitor},
               {g_mute, kPageSound}, {g_rate_popup, kPageSound},
               {g_alert_mute, kPageAlerts}, {g_bar[kAlertListIndex], kPageAlerts}};
    SetPort(g_window);
    set_back(0xDD);
    for (int i = 0; i < (int)(sizeof all / sizeof all[0]); i++) {
        if (!all[i].control)
            continue;
        if (g_prefs.page == all[i].page)
            ShowControl(all[i].control);
        else
            HideControl(all[i].control);
    }
    g_list = g_prefs.page == kPageAlerts ? kAlertListIndex : kDepthListIndex;
    if (g_prefs.page == kPageMonitor)
        show_monitor();
    else
        show_sound();
}

/* ---- dialogs, built in memory (no resources needed) ---- */
static void wr16(uint8_t *p, int v)
{
    p[0] = (uint8_t)((uint32_t)v >> 8);
    p[1] = (uint8_t)v;
}

typedef struct {
    uint8_t buf[256];
    uint32_t at;
    int count;
} Ditl;

/* Append one item (placeholder 4, rect 8, type 1, Pascal data padded to even); returns its number. */
static int16_t add_item(Ditl *d, int type, int top, int left, int bottom, int right,
                        const char *text, int len)
{
    uint8_t *p = d->buf + d->at;
    if (len < 0)
        for (len = 0; text[len]; len++)
            ;
    if (d->count + 1 >= kMaxItems || d->at + 16u + (uint32_t)len > sizeof d->buf)
        return 0;
    for (volatile int k = 0; k < 4; k++)
        p[k] = 0;
    wr16(p + 4, top), wr16(p + 6, left), wr16(p + 8, bottom), wr16(p + 10, right);
    p[12] = (uint8_t)type;
    p[13] = (uint8_t)len;
    for (volatile int k = 0; k < len; k++) /* volatile: keep GCC from calling memcpy */
        p[14 + k] = (uint8_t)text[k];
    d->at += 14u + (uint32_t)len + ((uint32_t)len & 1u);
    d->count++;
    return (int16_t)d->count;
}

static int16_t add_label(Ditl *d, int top, int left, int right, const char *text, int len)
{
    return add_item(d, kStaticText | kDisabled, top, left, top + 16, right, text, len);
}

static DialogRef open_dialog(Ditl *ditl, int top, int left, int width, int height, int16_t procID)
{
    Handle items = NewHandle((int32_t)ditl->at);
    if (!items)
        return 0;
    for (volatile uint32_t k = 0; k < ditl->at; k++)
        (*items)[k] = (char)ditl->buf[k];
    wr16((uint8_t *)*items, ditl->count - 1);
    Rect bounds = {(int16_t)top, (int16_t)left, (int16_t)(top + height), (int16_t)(left + width)};
    return NewDialog(0, &bounds, kTitle, 1, procID, (WindowRef)(intptr_t)-1, 0, 0, items);
}

/* ---- callbacks (CFM entry points: exported, and called through routine descriptors) ---- */
void sm_scroll_action(ControlRef control, int16_t part);
void sm_scroll_action(ControlRef control, int16_t part)
{
    int delta = sm_scroll_delta(part), k = g_scrolling;
    if (!delta || !sm_repeat_due(&g_repeating, &g_scroll_tick, TickCount()))
        return;
    if (part == 22 || part == 23) /* page areas */
        delta *= list_rows(k);
    int first = GetControlValue(control) + delta, max = sm_list_max(list_count(k), list_rows(k));
    first = first < 0 ? 0 : first > max ? max : first;
    if (first != g_first[k]) {
        g_first[k] = first;
        SetControlValue(control, (int16_t)first);
        draw_list(k);
    }
}

Boolean sm_keep_filter(DialogRef d, EventRecord *ev, int16_t *item);
Boolean sm_keep_filter(DialogRef d, EventRecord *ev, int16_t *item)
{
    (void)d;
    if (sm_keep_expired(g_keep_start, TickCount())) {
        *item = 2; /* Go Back */
        return 1;
    }
    if (ev->what == 3) {
        uint8_t c = (uint8_t)ev->message;
        if (c == 13 || c == 3 || c == 27) {
            *item = 2;
            return 1;
        }
    }
    return 0;
}

/* Addresses in data: elf2pef makes a TVector for each, which a routine descriptor needs. */
typedef void (*Callback)(void);
static Callback volatile g_callbacks[3] = {(Callback)sm_keep_filter, (Callback)sm_scroll_action,
                                           (Callback)sm_mode_iterator};

/* ---- changes ---- */
/* After a change of the display: keep it for the next start-up. The system's own record brings back depth,
 * grays or colours, resolution and a real 1-bit mode; the two-colour table is set again by our start-up
 * program. The panel has no error window yet: a record that is not written sounds the alert. */
static void display_changed(void)
{
    g_prefs.bw = dbw_is_on(g_gd);
    if (DMSaveScreenPrefs(0, 0, 0) != noErr)
        SysBeep(1);
    write_prefs();
}

static void remember_colour_depth(void)
{
    if (colour_now() && depth_now() > 1)
        g_prefs.depth = depth_now();
}

/* bits in grays (colour 0) or colours; also the way out of Black & White. */
static void set_depth(int bits, int colour)
{
    remember_colour_depth();
    if ((bits != depth_now() || colour != colour_now()) && SetDepth(g_gd, (int16_t)bits, 1, (int16_t)colour) != noErr)
        return;
    if (dbw_is_on(g_gd))
        dbw_set_standard(g_gd, colour); /* the depth did not change, so the table did not either */
    display_changed();
}

/* The display's own 1-bit mode where it has one, else 256 grays with two colours. */
static void set_black_and_white(void)
{
    remember_colour_depth();
    if (HasDepth(g_gd, 1, 1, 0)) {
        if (depth_now() != 1 && SetDepth(g_gd, 1, 1, 0) != noErr)
            return;
    } else {
        if ((depth_now() != 8 || colour_now()) && SetDepth(g_gd, 8, 1, 0) != noErr)
            return;
        dbw_set_two(g_gd);
    }
    display_changed();
}

/* The colour depth for "Colors": the one in use before, else the highest. */
static int colour_depth(void)
{
    if (g_prefs.depth > 1 && HasDepth(g_gd, (int16_t)g_prefs.depth, 1, 1))
        return g_prefs.depth;
    for (int i = kDepthCount - 1; i > 0; i--)
        if (HasDepth(g_gd, kDepthBits[i], 1, 1))
            return kDepthBits[i];
    return 0;
}

/* "Keep this resolution?": 1 = keep. Without an answer in 15 seconds the answer is Go Back. */
static int ask_keep(void)
{
    static Ditl ditl;
    ditl.at = 2;
    ditl.count = 0;
    (void)add_item(&ditl, kButton, 66, 204, 86, 284, "Keep", -1);
    (void)add_item(&ditl, kButton, 66, 112, 86, 192, "Go Back", -1);
    (void)add_label(&ditl, 12, 20, 284, "Keep this resolution?", -1);
    (void)add_label(&ditl, 34, 20, 284, "It goes back in 15 seconds.", -1);
    DialogRef d = open_dialog(&ditl, 140, 170, kKeepWidth, kKeepHeight, 1 /* dBoxProc */);
    if (!d || !g_keep_upp) {
        if (d)
            DisposeDialog(d);
        return 0;
    }
    (void)SetDialogDefaultItem(d, 2);
    int16_t hit = 0;
    g_keep_start = TickCount();
    do {
        ModalDialog(g_keep_upp, &hit);
    } while (hit != 1 && hit != 2);
    DisposeDialog(d);
    return hit == 1;
}

static void change_mode(int index)
{
    VDSwitchInfoRec old;
    if (index < 0 || index >= g_modes.count || DMGetDisplayMode(g_gd, &old) != noErr ||
        old.csData == g_modes.mode[index].id)
        return;
    const SMMode *m = &g_modes.mode[index];
    int k = sm_pick_depth(m, depth_now());
    if (k < 0)
        return;
    uint32_t depth_mode = m->depth_mode[k], old_depth_mode = old.csMode;
    int was_two = dbw_is_on(g_gd);
    if (DMSetDisplayMode(g_gd, m->id, &depth_mode, 0, 0) != noErr)
        return;
    if (!ask_keep())
        (void)DMSetDisplayMode(g_gd, old.csData, &old_depth_mode, 0, 0);
    if (was_two && depth_now() == 8 && !dbw_is_on(g_gd))
        dbw_set_two(g_gd); /* a new mode starts with the standard table */
    display_changed();
    read_modes();
}

/* Row `row` of list k was chosen. */
static void choose(int k, int row)
{
    if (row < 0 || row >= list_count(k))
        return;
    g_list = k;
    g_first[k] = sm_list_first(row, g_first[k], list_count(k), list_rows(k));
    if (k == kAlertListIndex) {
        (void)SetAlertBeepResID(&g_alert_id[row]);
        show_sound();
        SysBeep(1);
        return;
    }
    if (k == kModeListIndex) {
        change_mode(g_shown[row]);
    } else {
        int bits = kDepthBits[g_depths[row]];
        if (g_depths[row] == 0)
            set_black_and_white();
        else
            set_depth(bits, sm_grays_allowed(bits) ? colour_now() : 1);
    }
    show_monitor();
}

/* The radio buttons "Grays" (0) and "Colors" (1). */
static void set_colour(int colour)
{
    int bits = colour ? colour_depth() : sm_grays_allowed(depth_now()) ? depth_now() : 8;
    if (colour != colour_now() && bits)
        set_depth(bits, colour);
    show_monitor();
}

/* ---- sound changes ---- */
/* A slider was let go at g_value[k]. */
static void apply_slider(int k)
{
    if (k == kAlertSlider) {
        (void)SetSysBeepVolume(sm_volume_pack(g_value[k], kBalanceMiddle));
        if (g_value[k])
            g_prefs.alert = g_value[k];
        write_prefs();
        show_sound();
        SysBeep(1);
        return;
    }
    g_prefs.main = g_value[kMainSlider];
    g_prefs.balance = g_value[kBalanceSlider];
    g_prefs.mute = 0;
    uint32_t volume = sm_volume_pack(g_prefs.main, g_prefs.balance);
    if (snd_family() && snd_muted(0))
        snd_set_mute(0, volume); /* moving a slider ends "Mute" */
    snd_set_level(volume);
    write_prefs();
    show_sound();
    play_tone();
}

static void toggle_mute(void)
{
    uint32_t restore = sm_volume_pack(g_prefs.main > 0 ? g_prefs.main : kPercentMax,
                                      g_prefs.balance >= 0 ? g_prefs.balance : kBalanceMiddle);
    if (!g_muted && g_value[kMainSlider]) { /* remember what is playing now */
        g_prefs.main = g_value[kMainSlider];
        g_prefs.balance = g_value[kBalanceSlider];
        restore = sm_volume_pack(g_prefs.main, g_prefs.balance);
    }
    g_prefs.mute = !g_muted;
    snd_set_mute(!g_muted, restore);
    write_prefs();
    show_sound();
}

/* The alerts have no mute of their own in the system: it is alert volume zero. */
static void toggle_alert_mute(void)
{
    int now = g_value[kAlertSlider], back = g_prefs.alert > 0 ? g_prefs.alert : kPercentMax;
    if (now)
        g_prefs.alert = now;
    (void)SetSysBeepVolume(sm_volume_pack(now ? 0 : back, kBalanceMiddle));
    write_prefs();
    show_sound();
}

static void change_rate(int i)
{
    if (i < 0 || i >= kRates)
        return;
    snd_set_rate(kRate[i]);
    show_sound(); /* shows the rate the system reports */
}

/* ---- the mouse and the keys ---- */
/* Follow a slider until the mouse goes up, then apply what it says. */
static void track_slider(int k)
{
    Point p;
    int start = g_value[k];
    do {
        GetMouse(&p);
        int v = sm_slider_value(p.h - kSliderLeft[k], k == kBalanceSlider), old = g_value[k];
        if (v != old) {
            g_value[k] = v;
            draw_slider(k, old);
        }
    } while (StillDown());
    if (g_value[k] != start)
        apply_slider(k);
}

/* Follow a page button until the mouse goes up; 1 = it went up inside. */
static int track_tab(int i)
{
    int inside = 1, shown = i == g_prefs.page;
    draw_tab(i, 1);
    while (StillDown()) {
        Point p;
        GetMouse(&p);
        int now = sm_strip_hit(p.h, p.v) == i;
        if (now != inside) {
            inside = now;
            draw_tab(i, inside || shown);
        }
    }
    draw_tab(i, inside || shown);
    return inside;
}

static void click(uint32_t global)
{
    uint32_t where = global;
    SetPort(g_window);
    set_back(0xDD);
    GlobalToLocal(&where);
    int v = (int16_t)(where >> 16), h = (int16_t)where;

    int hit = sm_strip_hit(h, v);
    if (hit >= 0) {
        if (hit < kPages && track_tab(hit) && hit != g_prefs.page) {
            g_prefs.page = hit;
            write_prefs();
            show_page();
        }
        return; /* the help window comes later */
    }
    ControlRef c = 0;
    int16_t part = FindControl(where, g_window, &c);
    if (part && c) {
        for (int k = 0; k < kLists; k++) {
            if (c != g_bar[k])
                continue;
            g_scrolling = g_list = k;
            g_repeating = 0;
            (void)TrackControl(c, where, part == 129 /* inThumb */ ? 0 : g_scroll_upp);
            if (part == 129) {
                g_first[k] = GetControlValue(c);
                draw_list(k);
            }
            return;
        }
        if (c == g_show) {
            if (TrackControl(c, where, (UniversalProcPtr)(intptr_t)-1) && GetControlValue(c) - 1 != g_prefs.show) {
                g_prefs.show = GetControlValue(c) == 2 ? kShowAll : kShowRecommended;
                write_prefs();
                show_monitor();
            }
        } else if (c == g_rate_popup) {
            if (TrackControl(c, where, (UniversalProcPtr)(intptr_t)-1))
                change_rate(GetControlValue(c) - 1);
        } else if (TrackControl(c, where, 0)) {
            if (c == g_mute)
                toggle_mute();
            else if (c == g_alert_mute)
                toggle_alert_mute();
            else
                set_colour(c == g_colors);
        }
        return;
    }
    for (int k = 0; k < kSliders; k++) {
        int page = k == kAlertSlider ? kPageAlerts : kPageSound, x = kSliderLeft[k];
        if (g_prefs.page == page && h >= x - 7 && h <= x + kPercentMax + 7 && v >= kSliderY - 8 &&
            v <= kSliderY + 8) {
            track_slider(k);
            return;
        }
    }
    for (int k = 0; k < kLists; k++) {
        const Rect *r = list_box(k);
        if (g_prefs.page == list_page(k) && h >= r->left && h < r->right - 16 && v >= r->top && v < r->bottom) {
            g_list = k;
            choose(k, sm_list_row_at(v, r->top + 1, g_first[k], list_count(k), list_rows(k)));
        }
    }
}

/* A menu choice: File > Close Window or Quit end the program. */
static void menu(int32_t choice)
{
    if ((choice >> 16) == kFileMenu)
        g_quit = 1;
    HiliteMenu(0);
}

static void handle(EventRecord *ev)
{
    if (ev->what == 1) { /* mouseDown */
        WindowRef w = 0;
        int16_t part = FindWindow(ev->where, &w);
        if (part == 1) { /* inMenuBar */
            menu(MenuSelect(ev->where));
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
    } else if (ev->what == 3 || ev->what == 5) { /* keyDown, autoKey */
        uint8_t c = (uint8_t)ev->message;
        if (ev->modifiers & 0x0100u)
            menu(MenuKey(c));
        else if ((c == kKeyUp || c == kKeyDown) && g_prefs.page == list_page(g_list) && g_gd)
            choose(g_list, sm_list_step(list_selected(g_list), c == kKeyUp ? -1 : 1, list_count(g_list)));
    } else if (ev->what == 6 && (WindowRef)(uintptr_t)ev->message == g_window) { /* updateEvt */
        BeginUpdate(g_window);
        draw_window();
        EndUpdate(g_window);
    }
}

static void make_menus(void)
{
    MenuRef m = NewMenu(kAppleMenu, (const uint8_t *)"\x01\x14");
    InsertMenu(m, 0);
    m = NewMenu(kFileMenu, (const uint8_t *)"\x04" "File");
    AppendMenu(m, (const uint8_t *)"\x15" "Close Window/W;Quit/Q");
    InsertMenu(m, 0);
    m = NewMenu(kEditMenu, (const uint8_t *)"\x04" "Edit");
    AppendMenu(m, (const uint8_t *)"\x1E" "Undo/Z;(-;Cut/X;Copy/C;Paste/V");
    for (int16_t i = 1; i <= 5; i++)
        DisableItem(m, i);
    InsertMenu(m, 0);
    DrawMenuBar();
}

static void make_controls(void)
{
    g_grays = NewControl(g_window, &kGraysRadio, (const uint8_t *)"\x05" "Grays", 0, 0, 0, 1, kRadioProc, 0);
    g_colors = NewControl(g_window, &kColorsRadio, (const uint8_t *)"\x06" "Colors", 0, 0, 0, 1, kRadioProc, 0);
    for (int k = 0; k < kLists; k++)
        g_bar[k] = NewControl(g_window, k == kDepthListIndex ? &kDepthBar : k == kModeListIndex ? &kModeBar : &kAlertBar,
                              kNoTitle, 0, 0, 0, 0, kScrollProc, 0);
    g_mute = NewControl(g_window, &kMuteBox, (const uint8_t *)"\x04" "Mute", 0, 0, 0, 1, kCheckProc, 0);
    g_alert_mute = NewControl(g_window, &kMuteBox, (const uint8_t *)"\x04" "Mute", 0, 0, 0, 1, kCheckProc, 0);
    g_rates = snd_rates();
    if (g_rates == (1u << kRates) - 1u && snd_rate_settable()) { /* both, and a set rate takes */
        MenuRef rates = NewMenu(kRateMenu, (const uint8_t *)"\x04" "Rate");
        AppendMenu(rates, (const uint8_t *)"\x15" "44.100 kHz;22.050 kHz");
        InsertMenu(rates, -1);
        g_rate_popup = NewControl(g_window, &kRatePopup, kNoTitle, 0, 0, kRateMenu, 0, kPopupProc, 0);
    }
    MenuRef m = NewMenu(kShowMenu, (const uint8_t *)"\x04" "Show");
    AppendMenu(m, (const uint8_t *)"\x0F" "Recommended;All");
    InsertMenu(m, -1); /* a pop-up menu */
    /* pop-up control: min = the menu, max = the title's width */
    g_show = NewControl(g_window, &kShowPopup, (const uint8_t *)"\x05" "Show:", 0, 0, kShowMenu, 40, kPopupProc,
                        0);
}

/* ---- the program ---- */
void SoundsMonitorsMain(void)
{
    InitGraf((uint8_t *)g_qd + 202);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    FlushEvents(0xFFFF, 0);

    /* Mixed Mode procInfo: Pascal stack based; parameter and result size codes (3 = 4 bytes). */
    g_keep_upp = NewRoutineDescriptor((void *)g_callbacks[0], 0x0FD0, 1 /* PowerPC */);
    g_scroll_upp = NewRoutineDescriptor((void *)g_callbacks[1], 0x02C0, 1);
    g_mode_upp = NewRoutineDescriptor((void *)g_callbacks[2], 0x0FC0, 1);

    read_prefs();
    snd_open();
    read_alerts();
    make_menus();
    g_gd = DMGetFirstScreenDevice(1);
    read_modes();

    static const Rect bounds = {kFirstTop, kFirstLeft, kFirstTop + kHeight, kFirstLeft + kWidth};
    g_window = NewCWindow(0, &bounds, kTitle, 1, 4 /* noGrowDocProc */, (WindowRef)(intptr_t)-1, 1, 0);
    if (g_window && g_scroll_upp) {
        SetPort(g_window);
        set_back(0xDD);
        make_controls();
        if (g_grays && g_colors && g_bar[0] && g_bar[1] && g_bar[2]) {
            show_page();
            while (!g_quit) {
                EventRecord ev;
                if (WaitNextEvent(0xFFFF, &ev, 30, 0))
                    handle(&ev);
                if (g_channel && (uint32_t)(TickCount() - g_tone_tick) > 30u)
                    end_tone();
                if (g_prefs.page == kPageMonitor && display_state() != g_shown_state)
                    show_monitor();
            }
        }
        DisposeWindow(g_window);
    }

    end_tone();
    write_prefs();
    if (g_family_set)
        DisposeRoutineDescriptor(g_family_set);
    if (g_family_get)
        DisposeRoutineDescriptor(g_family_get);
    if (g_keep_upp)
        DisposeRoutineDescriptor(g_keep_upp);
    if (g_scroll_upp)
        DisposeRoutineDescriptor(g_scroll_upp);
    if (g_mode_upp)
        DisposeRoutineDescriptor(g_mode_upp);
}
#endif /* SM_HOST_TEST */
