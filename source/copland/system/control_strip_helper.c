/* ---------------------------------------------------------------------------------------------------
 * "Control Strip Extension": the one resident program of the menu bar clock and the Control Strip, so that
 * a 32 MB machine pays for one program only. A faceless 'appe' in "Extensions" (SIZE flags 0x1480: it has
 * no menu bar, is never asked to quit at shut down and never comes to the front).
 *
 * It waits for the Finder before it does anything else (a background program that acts during the start
 * disturbs the Finder on the G3 and the Power Mac 7100, F-55; see debugger_switch.c), then wakes once a
 * second (WaitNextEvent with a sleep of 60 ticks; events wake it sooner):
 *   - the clock: a window in a layer of the menu bar's priority ('menu'), drawn only when its text, the
 *     screen or the front program changes. On unless "Date & Time Preferences" says clock=0. Hidden while
 *     the menu bar's height is 0.
 *   - the strip: a window in a layer of priority 'util' at the bottom left, hidden unless "Control Strip
 *     Preferences" says visible=1. Its modules are loaded only while it is shown.
 * A change of the screen (size, depth, gray or colour, bar height) disposes both windows; they are made
 * again. Not yet proven on a machine: that such a layer of a background program stays in front while other
 * programs run, and that clicks reach it.
 * --------------------------------------------------------------------------------------------------- */
#include "control_strip_clock.h"
#include "control_strip_mac.h"
#include "control_strip_module.h"

typedef uint32_t OSType;
typedef void **GdHandle;
typedef struct {
    uint32_t hi, lo;
} ProcessSerialNumber;
typedef struct {
    uint32_t length;
    uint8_t *name;
    uint32_t rest[13];
} ProcessInfoRec;

/* Windows, CodeFragments, Processes */
extern int32_t NewLayerRef(int32_t behind, OSType tag, int32_t scope, int32_t refCon, int32_t flag, void **layer);
extern void DisposeLayerRef(void *layer);
extern int32_t NewWindowRefIn(const Rect *bounds, int32_t procID, int32_t handler, int32_t refCon,
                              int32_t spare1, int32_t behind, void *layer, WindowRef *window);
extern void ShowWindow(WindowRef window);
extern void HideWindow(WindowRef window);
extern void BringLayerToFront(void *layer);
extern void GetCPixel(int16_t h, int16_t v, RGBColor *colour);
extern void *GetWindowPort(WindowRef window);
extern void MoveWindow(WindowRef window, int16_t h, int16_t v, Boolean front);
extern void SizeWindow(WindowRef window, int16_t w, int16_t h, Boolean update);
extern OSErr GetNextProcess(ProcessSerialNumber *psn);
extern OSErr GetProcessInformation(const ProcessSerialNumber *psn, ProcessInfoRec *info);
extern OSErr GetFrontProcess(ProcessSerialNumber *psn);
extern GdHandle GetMainDevice(void);
extern int16_t GetMBarHeight(void);
extern void GetDateTime(uint32_t *secs);
extern void LineTo(int16_t h, int16_t v);
extern OSErr GetDiskFragment(const FSSpec *fileSpec, uint32_t offset, uint32_t length, const uint8_t *fragName,
                             uint32_t loadFlags, uint32_t *connID, void **mainAddr, uint8_t *errName);
extern OSErr CloseConnection(uint32_t *connID);
extern int16_t FSpOpenResFile(const FSSpec *spec, int8_t permission);
extern int16_t CurResFile(void);
extern void UseResFile(int16_t refNum);
extern void CloseResFile(int16_t refNum);
extern Handle Get1Resource(uint32_t type, int16_t id);
extern void DetachResource(Handle h);
extern void HLock(Handle h);
extern void DisposeHandle(Handle h);

enum {
    kWaitMostSeconds = 180,
    kSettleSeconds = 5,
    kSleepTicks = 20, /* with kWorkTicks: the clock is looked at three times a second */
    kWorkTicks = 20, /* the periodic work never runs more often than this */
    kPlainDBox = 2,
    kMouseDown = 1,
    kUpdateEvt = 6,
    kNativeISA = 1,
    k68kISA = 0,
    kLoadCFrag = 1
};

typedef struct {
    int kind; /* 1 native, 2 68K */
    uint32_t connection;
    int16_t resources; /* 68K: the module's file, or -1 */
    Handle code;       /* 68K: its 'sdev' 0 */
    UniversalProcPtr entry;
    long params, features;
    int width;
    uint8_t name[64];
} Module;

typedef struct {
    void *layer;
    WindowRef window;
} Pane;

static uint32_t g_qd[52];
static Pane g_clock, g_strip;
static Module g_module[kCsMaxModules];
static int g_modules, g_loaded;
static CsPrefs g_prefs;
static CsClockPrefs g_clock_prefs;
static uint8_t g_text[24];
static CsRect g_strip_rect;
static CsBarClock g_bar;
static int g_clock_wide; /* of the widest time */
static int g_one; /* a 1-bit screen: black and white only */

/* GCC copies the small records with a call to memcpy; the program imports no C library. */
void *memcpy(void *to, const void *from, __SIZE_TYPE__ n);
void *memcpy(void *to, const void *from, __SIZE_TYPE__ n)
{
    volatile uint8_t *d = (volatile uint8_t *)to;
    const uint8_t *s = (const uint8_t *)from;
    while (n--)
        *d++ = *s++;
    return to;
}

/* ---- the screen ---- */
typedef struct {
    CsRect bounds;
    int bits, colour, mbar;
} Screen;

static Screen g_screen;

/* GDevice: gdFlags at 20, gdPMap at 22, gdRect at 34. PixMap: pixelSize at 32. */
static int read_screen(Screen *s)
{
    GdHandle gd = GetMainDevice();
    const uint8_t *device;
    const uint8_t *const *pm;
    if (!gd || !*gd)
        return 0;
    device = (const uint8_t *)*gd;
    pm = *(const uint8_t *const *const *)(const void *)(device + 22);
    s->bits = *(const int16_t *)(const void *)(*pm + 32);
    s->colour = *(const int16_t *)(const void *)(device + 20) & 1;
    s->bounds.top = *(const int16_t *)(const void *)(device + 34);
    s->bounds.left = *(const int16_t *)(const void *)(device + 36);
    s->bounds.bottom = *(const int16_t *)(const void *)(device + 38);
    s->bounds.right = *(const int16_t *)(const void *)(device + 40);
    s->mbar = GetMBarHeight();
    return 1;
}

static int same_screen(const Screen *a, const Screen *b)
{
    return a->bits == b->bits && a->colour == b->colour && a->mbar == b->mbar && a->bounds.top == b->bounds.top &&
           a->bounds.left == b->bounds.left && a->bounds.bottom == b->bounds.bottom &&
           a->bounds.right == b->bounds.right;
}

/* ---- panes ---- */
static void close_pane(Pane *p)
{
    if (p->window)
        DisposeWindow(p->window);
    if (p->layer)
        DisposeLayerRef(p->layer);
    p->window = 0;
    p->layer = 0;
}

static Rect to_rect(const CsRect *r)
{
    Rect out = {r->top, r->left, r->bottom, r->right};
    return out;
}

static int open_pane(Pane *p, OSType tag, const CsRect *r)
{
    Rect bounds = to_rect(r);
    if (NewLayerRef(-1, tag, 0, 0, 1, &p->layer) != 0 || !p->layer) {
        p->layer = 0;
        return 0;
    }
    if (NewWindowRefIn(&bounds, kPlainDBox, 0, 0, 0, -1, p->layer, &p->window) != 0 || !p->window) {
        p->window = 0;
        close_pane(p);
        return 0;
    }
    return 1;
}

static void paint(int top, int left, int bottom, int right, int level)
{
    RGBColor c;
    Rect r = {(int16_t)top, (int16_t)left, (int16_t)bottom, (int16_t)right};
    if (g_one)
        level = level >= 0x80 ? 0xFF : 0;
    c.red = c.green = c.blue = (uint16_t)(level * 257);
    RGBForeColor(&c);
    PaintRect(&r);
}

static void ink(int level)
{
    RGBColor c;
    c.red = c.green = c.blue = (uint16_t)(level * 257);
    RGBForeColor(&c);
}

/* ---- the clock ---- */
static void clock_font(void)
{
    TextFont(0);
    TextSize(12);
}

/* The screen's pixel through the clock window's port: QuickDraw does not cut reading to the window. */
static uint32_t bar_pixel(void *ctx, int v, int h)
{
    RGBColor c;
    (void)ctx;
    GetCPixel((int16_t)(h - g_bar.rect.left), (int16_t)(v - g_bar.rect.top), &c);
    return (uint32_t)(c.red >> 8) << 16 | (uint32_t)(c.green >> 8) << 8 | (uint32_t)(c.blue >> 8);
}

static void fill_clock(const CsRect *r, uint32_t bg)
{
    RGBColor c;
    Rect local = {0, 0, (int16_t)(r->bottom - r->top), (int16_t)(r->right - r->left)};
    c.red = (uint16_t)((bg >> 16 & 0xFF) * 257);
    c.green = (uint16_t)((bg >> 8 & 0xFF) * 257);
    c.blue = (uint16_t)((bg & 0xFF) * 257);
    SetPort(GetWindowPort(g_clock.window));
    RGBForeColor(&c);
    PaintRect(&local);
}

static void show_clock(void *ctx, const CsRect *r)
{
    (void)ctx;
    SizeWindow(g_clock.window, (int16_t)(r->right - r->left), (int16_t)(r->bottom - r->top), 0);
    MoveWindow(g_clock.window, r->left, r->top, 0);
    ShowWindow(g_clock.window);
    BringLayerToFront(g_clock.layer); /* over the front program's menu bar, itself a 'menu' layer */
    SetPort(GetWindowPort(g_clock.window)); /* the bar is read through this port */
}

static void hide_clock(void *ctx)
{
    (void)ctx;
    HideWindow(g_clock.window);
    SetPort(GetWindowPort(g_clock.window));
}

static void draw_clock(void *ctx, const CsRect *r, uint32_t bg)
{
    (void)ctx;
    fill_clock(r, bg);
    ink(0);
    clock_font();
    MoveTo((int16_t)((r->right - r->left - StringWidth(g_text)) / 2), 13);
    DrawString(g_text);
}

static void erase_clock(void *ctx, const CsRect *r, uint32_t bg)
{
    (void)ctx;
    fill_clock(r, bg);
}

static const CsClockOps g_clock_ops = {bar_pixel, show_clock, hide_clock, draw_clock, erase_clock, 0};

/* The widest text of the settings: the window keeps its place while the time goes on. */
static int widest_text(void)
{
    CsClockPrefs p = g_clock_prefs;
    uint8_t text[24];
    cs_clock_text(3u * 86400u + 22u * 3600u + 58u * 60u + 58u, &p, 1, text); /* a Monday, 10:58:58 PM */
    return StringWidth(text) + 8; /* other digits and days are a little wider */
}

/* Makes or removes the clock's window for the settings; tick_clock places and draws it. */
static void place_clock(void)
{
    CsRect r = {1, 0, 18, 8};
    if (!g_clock_prefs.clock) {
        if (g_clock.window) {
            SetPort(GetWindowPort(g_clock.window));
            cs_bar_clock_remove(&g_bar, &g_clock_ops);
        }
        close_pane(&g_clock);
        return;
    }
    if (!g_clock.window) {
        g_bar.shown = 0;
        g_bar.pending = -1;
        g_bar.rect = r;
        if (!open_pane(&g_clock, FOURCC('m', 'e', 'n', 'u'), &r))
            return;
    }
    SetPort(GetWindowPort(g_clock.window));
    cs_bar_clock_remove(&g_bar, &g_clock_ops); /* the width may have changed */
    clock_font();
    g_clock_wide = widest_text();
    g_text[0] = 0;
}

static void tick_clock(void)
{
    uint32_t now;
    uint8_t text[24];
    int colon = 1, changed = 0;
    if (!g_clock.window)
        return;
    GetDateTime(&now);
    if (g_clock_prefs.flash)
        colon = !(now & 1u);
    cs_clock_text(now, &g_clock_prefs, colon, text);
    for (int i = 0; i <= text[0]; i++)
        if (g_text[i] != text[i]) {
            g_text[i] = text[i];
            changed = 1;
        }
    SetPort(GetWindowPort(g_clock.window));
    cs_bar_clock_step(&g_bar, &g_clock_ops, &g_screen.bounds, g_screen.mbar, g_clock_wide, changed);
}

/* ---- the modules ---- */
static long call_module(Module *m, long message, const CsRect *where)
{
    Rect r = {0, 0, 0, 0};
    void *port = 0;
    long result;
    int16_t old = 0;
    if (where)
        r = to_rect(where);
    if (g_strip.window) {
        port = GetWindowPort(g_strip.window);
        SetPort(port);
        TextFont((int16_t)g_prefs.font);
        TextSize((int16_t)g_prefs.size);
    }
    if (m->kind == 2) {
        old = CurResFile();
        UseResFile(m->resources);
    }
    result = CallUniversalProc(m->entry, CS_MODULE_PROCINFO, message, m->params, &r, port);
    if (m->kind == 2)
        UseResFile(old);
    return result;
}

static void release_module(Module *m)
{
    if (m->entry)
        DisposeRoutineDescriptor(m->entry);
    if (m->code)
        DisposeHandle(m->code);
    if (m->resources != -1)
        CloseResFile(m->resources);
    if (m->connection)
        (void)CloseConnection(&m->connection);
}

static void drop_module(int i)
{
    release_module(&g_module[i]);
    for (; i + 1 < g_modules; i++)
        g_module[i] = g_module[i + 1];
    g_modules--;
}

/* Loads the file and asks it for init, features and width; 0 if it is left out. */
static int load_module(const FSSpec *spec, Module *m)
{
    uint8_t head[8], error[256];
    int16_t ref;
    int32_t n = 8;
    void *entry = 0, *main_address = 0;
    uint8_t class_ = 0;

    m->kind = 0;
    m->connection = 0;
    m->resources = -1;
    m->code = 0;
    m->entry = 0;
    m->params = 0;
    if (FSpOpenDF(spec, fsRdPerm, &ref) != noErr)
        return 0;
    (void)FSRead(ref, &n, head);
    (void)FSClose(ref);
    m->kind = cs_module_kind(head, (int)n, g_prefs.load68k);
    if (m->kind == 1) {
        if (GetDiskFragment(spec, 0, 0, spec->name, kLoadCFrag, &m->connection, &main_address, error) != noErr)
            return 0;
        if (FindSymbol(m->connection, (const uint8_t *)CS_MODULE_EXPORT, &entry, &class_) == noErr && entry)
            m->entry = NewRoutineDescriptor(entry, CS_MODULE_PROCINFO, kNativeISA);
    } else if (m->kind == 2) {
        int16_t old = CurResFile();
        m->resources = FSpOpenResFile(spec, fsRdPerm);
        if (m->resources != -1) {
            m->code = Get1Resource(FOURCC('s', 'd', 'e', 'v'), 0);
            if (m->code) {
                DetachResource(m->code);
                HLock(m->code);
                m->entry = NewRoutineDescriptor(*m->code, CS_MODULE_PROCINFO, k68kISA);
            }
        }
        UseResFile(old);
    }
    if (!m->entry) {
        release_module(m);
        return 0;
    }
    m->params = call_module(m, sdevInitModule, 0);
    if (m->params < 0) {
        release_module(m); /* it is not called again */
        return 0;
    }
    m->features = call_module(m, sdevFeatures, 0);
    m->width = cs_module_width(call_module(m, sdevGetDisplayWidth, 0));
    return 1;
}

static void unload_modules(void)
{
    while (g_modules) {
        (void)call_module(&g_module[g_modules - 1], sdevCloseModule, 0);
        drop_module(g_modules - 1);
    }
    g_loaded = 0;
}

/* The files of type 'sdev' of "Control Strip Modules", in name order. */
static void load_modules(void)
{
    static uint8_t names[kCsMaxModules][64];
    int16_t vref;
    int32_t folder = cs_modules_folder(&vref);
    CInfoPB pb;
    uint8_t name[64];
    int found = 0;
    g_loaded = 1;
    if (!folder)
        return;
    for (int i = 1; i < 200 && folder_item(vref, folder, i, &pb, name); i++) {
        int at = 0;
        if ((pb.ioFlAttrib & kDirAttribute) || pb.fdType != FOURCC('s', 'd', 'e', 'v') || found >= kCsMaxModules)
            continue;
        while (at < found && !cs_name_before(name, names[at]))
            at++;
        for (int k = found; k > at; k--)
            for (int c = 0; c <= names[k - 1][0]; c++)
                names[k][c] = names[k - 1][c];
        for (int c = 0; c <= name[0]; c++)
            names[at][c] = name[c];
        found++;
    }
    for (int i = 0; i < found; i++) {
        FSSpec spec;
        if (FSMakeFSSpec(vref, folder, names[i], &spec) == noErr && load_module(&spec, &g_module[g_modules]))
            g_modules++;
    }
}

/* ---- the strip ---- */
static void widths(int *w)
{
    for (int i = 0; i < g_modules; i++)
        w[i] = g_module[i].width;
}

static void draw_strip(void)
{
    int w[kCsMaxModules];
    int wide, high, tab;
    if (!g_strip.window)
        return;
    widths(w);
    SetPort(GetWindowPort(g_strip.window));
    wide = g_strip_rect.right - g_strip_rect.left;
    high = kCsStripHigh;
    paint(0, 0, high, wide, 0xDD);
    if (!g_prefs.collapsed)
        for (int i = 0; i < g_modules; i++) {
            CsRect r;
            if (!w[i])
                continue;
            cs_module_rect(w, i, &r);
            (void)call_module(&g_module[i], sdevDrawStatus, &r);
            SetPort(GetWindowPort(g_strip.window));
            paint(0, r.right, high, r.right + 1, 0x55);
        }
    tab = wide - kCsTabWide;
    paint(0, tab, high, wide, 0xAA);
    for (int i = 0; i < 4; i++) { /* a triangle: points left while open, right while collapsed */
        int column = g_prefs.collapsed ? tab + 9 - i : tab + 5 + i;
        paint(high / 2 - i - 1, column, high / 2 + i + 1, column + 1, 0);
    }
}

static void place_strip(void)
{
    int w[kCsMaxModules];
    CsRect r;
    widths(w);
    cs_strip_rect(&g_screen.bounds, w, g_modules, g_prefs.collapsed, &r);
    g_strip_rect = r;
    if (!g_strip.window) {
        if (!open_pane(&g_strip, FOURCC('u', 't', 'i', 'l'), &r))
            return;
        ShowWindow(g_strip.window);
    }
    SizeWindow(g_strip.window, (int16_t)(r.right - r.left), (int16_t)(r.bottom - r.top), 0);
    MoveWindow(g_strip.window, r.left, r.top, 0);
    draw_strip();
}

static void show_or_hide_strip(void)
{
    if (!g_prefs.visible) {
        if (g_strip.window || g_loaded) {
            unload_modules();
            close_pane(&g_strip);
        }
        return;
    }
    place_strip(); /* the window first: the modules get its port */
    if (!g_strip.window)
        return; /* work() tries again */
    if (!g_loaded) {
        load_modules();
        place_strip();
    }
}

/* What a module asked for in its result. */
static void take_result(int i, long result)
{
    if (result & (1L << sdevNeedToSave))
        (void)call_module(&g_module[i], sdevSaveSettings, 0);
    if (result & (1L << sdevCloseNow)) {
        (void)call_module(&g_module[i], sdevCloseModule, 0);
        drop_module(i);
        place_strip();
    } else if (result & (1L << sdevResizeDisplay)) {
        g_module[i].width = cs_module_width(call_module(&g_module[i], sdevGetDisplayWidth, 0));
        place_strip();
    }
}

static void tickle_modules(void)
{
    for (int i = g_modules - 1; i >= 0; i--)
        take_result(i, call_module(&g_module[i], sdevPeriodicTickle, 0));
}

/* No FindWindow and nothing else that looks for a window: this program is background-only, so the Window
 * Manager keeps no window layer for it, and FindWindow reads through that NIL layer (an unmapped memory
 * fault that ends the program). A background-only program only gets the mouse-downs on its own windows,
 * and it knows where the strip is. */
static void click(uint32_t global)
{
    int width[kCsMaxModules];
    int v = (int16_t)(global >> 16), h = (int16_t)global;
    int hit;
    if (!g_strip.window || !cs_in_rect(&g_strip_rect, v, h))
        return;
    widths(width);
    hit = cs_strip_hit(width, g_prefs.collapsed ? 0 : g_modules, g_strip_rect.right - g_strip_rect.left,
                       h - g_strip_rect.left);
    if (hit < 0)
        return;
    if (hit == (g_prefs.collapsed ? 0 : g_modules)) { /* the tab */
        g_prefs.collapsed = !g_prefs.collapsed;
        (void)cs_save_collapsed(g_prefs.collapsed);
        place_strip();
    } else if (g_module[hit].features & (1L << sdevWantMouseClicks)) {
        CsRect r;
        cs_module_rect(width, hit, &r);
        take_result(hit, call_module(&g_module[hit], sdevMouseClick, &r));
    }
}

/* ---- the settings ---- */
typedef struct {
    uint32_t modified;
    int32_t length;
} Stamp;

static Stamp g_stamp[2];

/* 1 if the file may have changed: another date or length, or written within the last two seconds (the
 * date has whole seconds only). */
static int changed_file(int which, const uint8_t *name)
{
    FSSpec spec;
    CInfoPB pb;
    Stamp s = {0, -1};
    uint32_t now;
    uint8_t copy[64];
    int changed;
    if (cs_prefs_spec(name, &spec, 0) == noErr) {
        for (int i = 0; i <= spec.name[0]; i++)
            copy[i] = spec.name[i];
        clear_pb(&pb);
        pb.ioNamePtr = copy;
        pb.ioVRefNum = spec.vRefNum;
        pb.ioDirID = spec.parID;
        if (PBGetCatInfoSync(&pb) == noErr) {
            s.modified = pb.ioFlMdDat;
            s.length = pb.ioFlLgLen;
        }
    }
    GetDateTime(&now);
    changed = s.modified != g_stamp[which].modified || s.length != g_stamp[which].length ||
              (s.length >= 0 && now - s.modified < 2u);
    g_stamp[which] = s;
    return changed;
}

/* Reads what changed; bit 0: the clock's settings differ, bit 1: the strip's. */
static int read_settings(void)
{
    int what = 0;
    if (changed_file(0, (const uint8_t *)CS_CLOCK_PREFS_NAME)) {
        char buf[kCsPrefsBytes];
        CsClockPrefs p;
        cs_clock_parse(buf, cs_read_prefs_file((const uint8_t *)CS_CLOCK_PREFS_NAME, buf), &p);
        if (p.clock != g_clock_prefs.clock || p.seconds != g_clock_prefs.seconds ||
            p.weekday != g_clock_prefs.weekday || p.h24 != g_clock_prefs.h24 || p.flash != g_clock_prefs.flash) {
            g_clock_prefs = p;
            what |= 1;
        }
    }
    if (changed_file(1, (const uint8_t *)CS_PREFS_NAME)) {
        CsPrefs p;
        cs_load_prefs(&p);
        if (p.visible != g_prefs.visible || p.collapsed != g_prefs.collapsed || p.font != g_prefs.font ||
            p.size != g_prefs.size || p.load68k != g_prefs.load68k) {
            if (p.load68k != g_prefs.load68k)
                unload_modules();
            g_prefs = p;
            what |= 2;
        }
    }
    return what;
}

static void work(void)
{
    static ProcessSerialNumber front;
    ProcessSerialNumber now = {0, 0};
    Screen s;
    int what, rebuilt = 0;
    if (!read_screen(&s))
        return;
    if (!same_screen(&s, &g_screen)) {
        g_screen = s;
        g_one = s.bits == 1;
        close_pane(&g_clock);
        close_pane(&g_strip);
        rebuilt = 1;
    }
    what = read_settings();
    if (rebuilt || (what & 1))
        place_clock();
    if (rebuilt || (what & 2) || (g_prefs.visible && !g_strip.window))
        show_or_hide_strip();
    if (GetFrontProcess(&now) == noErr && (now.hi != front.hi || now.lo != front.lo)) {
        front = now;
        if (g_clock.window) { /* its menus may be where the clock stands */
            SetPort(GetWindowPort(g_clock.window));
            cs_bar_clock_front_changed(&g_bar, &g_clock_ops);
        }
        draw_strip(); /* another program's windows may have been drawn over the strip */
    }
    tick_clock();
    if (g_strip.window)
        tickle_modules();
}

/* ---- the start ---- */
static int finder_runs(void)
{
    ProcessSerialNumber psn = {0, 0};
    ProcessInfoRec info;
    while (GetNextProcess(&psn) == noErr) {
        info.length = 60;
        info.name = 0;
        for (int i = 0; i < 13; i++)
            info.rest[i] = 0;
        if (GetProcessInformation(&psn, &info) == noErr && info.rest[3] == FOURCC('M', 'A', 'C', 'S'))
            return 1;
    }
    return 0;
}

static void sleep_second(void)
{
    EventRecord ev;
    (void)WaitNextEvent(0, &ev, 60, 0);
}

void ControlStripHelperMain(void)
{
    uint32_t last;
    for (int i = 0; !finder_runs(); i++) {
        if (i >= kWaitMostSeconds)
            return; /* no Finder: no managers are started (F-55) */
        sleep_second();
    }
    for (int i = 0; i < kSettleSeconds; i++)
        sleep_second();

    InitGraf((uint8_t *)g_qd + 202);
    InitFonts();
    InitWindows();
    InitMenus();

    cs_prefs_default(&g_prefs);
    cs_clock_default(&g_clock_prefs);
    g_screen.bits = 0; /* the first look builds everything */
    last = TickCount() - kWorkTicks;
    for (;;) {
        EventRecord ev;
        if (WaitNextEvent(0xFFFF, &ev, kSleepTicks, 0)) {
            if (ev.what == kMouseDown) {
                click(ev.where);
            } else if (ev.what == kUpdateEvt) {
                WindowRef w = (WindowRef)(uintptr_t)ev.message;
                if (w == g_clock.window || w == g_strip.window) {
                    BeginUpdate(w);
                    if (w == g_strip.window) /* the clock watches its own pixels */
                        draw_strip();
                    EndUpdate(w);
                }
            }
        }
        if ((uint32_t)(TickCount() - last) >= kWorkTicks) {
            last = TickCount();
            work();
        }
    }
}
