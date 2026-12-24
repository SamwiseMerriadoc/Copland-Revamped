/* ---------------------------------------------------------------------------------------------------
 * sm_monitors.h: the parts of "Sounds & Monitors" about the monitors themselves: the "Arrange" page (shown
 * with two or more), "Identify the monitors", the start-up screen, and on the "Monitor" page the video card's
 * name, its gamma tables and a card maker's own options.
 *
 * Part of sounds_monitors.c (its types, globals and drawing). Display Manager, Device Manager and Resource
 * Manager calls; the arrangement's arithmetic is in monitor_arrange.h, the small decisions in sm_extras.h.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_SM_MONITORS_H
#define COPLAND_SM_MONITORS_H

extern GDHandle DMGetNextScreenDevice(GDHandle device, Boolean activeOnly);
extern GDHandle GetMainDevice(void);
extern OSErr DMGetGDeviceByDisplayID(uint32_t display, GDHandle *device, Boolean failToMain);
extern OSErr DMBeginConfigureDisplays(Handle *state);
extern OSErr DMEndConfigureDisplays(Handle state);
extern OSErr DMMoveDisplay(GDHandle device, int16_t x, int16_t y, Handle state);
extern OSErr DMSetMainDisplay(GDHandle device, Handle state);
extern OSErr DMIsMirroringOn(Boolean *on);
extern OSErr DMGetNameByAVID(uint32_t display, uint32_t flags, uint8_t *name);
extern OSErr PBStatusSync(void *block);
extern OSErr PBControlSync(void *block);
extern uint8_t **GetDCtlEntry(int16_t refNum);
extern void GetVideoDefault(uint8_t *slot_and_resource);
extern void SetVideoDefault(const uint8_t *slot_and_resource);
extern OSErr PBGetCatInfoSync(void *block);
extern int16_t FSpOpenResFile(const FSSpec *spec, int8_t permission);
extern void CloseResFile(int16_t refNum);
extern void DetachResource(Handle h);
extern Handle Get1Resource(uint32_t type, int16_t id);
extern void HLock(Handle h);
extern char *NewPtr(int32_t size);
extern void DisposePtr(char *p);
extern void MoveWindow(WindowRef window, int16_t h, int16_t v, Boolean front);
extern void PenMode(int16_t mode);
extern void DeleteMenu(int16_t id);
extern void DisposeMenu(MenuRef menu);
extern void DisposeControl(ControlRef control);
extern void SetMenuItemText(MenuRef menu, int16_t item, const uint8_t *text);

enum { kStartMenu = 203, kGammaMenu = 204, kMaxGamma = 12, kPatCopy = 8, kPatXor = 10, kPlainBox = 2 };
static const Rect kIdentifyBox = {243, 20, 261, 198}, kStartPopup = {243, 200, 263, 422};
static const Rect kGammaPopup = {236, 20, 256, 262}, kOptionsButton = {236, 300, 256, 410};
static const MaRect kArrangeArea = {21, 92, 411, 218}; /* left, top, right, bottom */

/* ---- the monitors ---- */
static MaLayout g_layout; /* monitor k + 1 is entry k: numbered by display id */
static uint32_t g_mon_id[kMaMost];
static int g_monitors = 1, g_sel, g_mirrored;
static const char *g_note; /* why the last change did not happen */
static ControlRef g_identify, g_start, g_gamma, g_options;
static WindowRef g_id_window[kMaMost];
static int g_identifying;
static MenuRef g_start_menu, g_gamma_menu; /* DeleteMenu takes a menu off the list but does not free it */
static uint16_t g_start_key[kMaMost];

static GDHandle mon_device(int i)
{
    GDHandle gd = 0;
    return DMGetGDeviceByDisplayID(g_mon_id[i], &gd, 0) == noErr ? gd : 0;
}

/* The chosen monitor's device; the first screen if that one has gone. */
static GDHandle chosen_device(void)
{
    GDHandle gd = g_monitors > 1 ? mon_device(g_sel) : 0;
    return gd ? gd : DMGetFirstScreenDevice(1);
}

/* The screen the menu bar (and this window) is on: what the panel's own colours go by. */
static GDHandle main_device(void)
{
    return g_monitors > 1 ? GetMainDevice() : g_gd;
}

/* Returns 1 if anything differs from the last reading. */
static int read_displays(void)
{
    uint32_t id[kMaMost];
    MaRect r[kMaMost];
    GDHandle gd, main = GetMainDevice(), first = DMGetFirstScreenDevice(1);
    int n = 0, i, order[kMaMost], at_main = 0, changed;
    Boolean mirrored = 0;

    for (gd = first; gd && n < kMaMost; gd = DMGetNextScreenDevice(gd, 1)) {
        if (DMGetDisplayIDByGDevice(gd, &id[n], 0) != noErr)
            continue;
        r[n].left = (**gd).gdRect.left, r[n].top = (**gd).gdRect.top;
        r[n].right = (**gd).gdRect.right, r[n].bottom = (**gd).gdRect.bottom;
        if (gd == main)
            at_main = n;
        n++;
    }
    if (DMIsMirroringOn(&mirrored) != noErr)
        mirrored = 0;
    changed = (n > 0 ? n : 1) != g_monitors || mirrored != g_mirrored;
    g_mirrored = mirrored;
    g_monitors = n > 0 ? n : 1;
    sx_number(id, n, order);
    for (i = 0; i < n; i++) {
        int k = order[i];
        changed |= g_mon_id[i] != id[k] || g_layout.r[i].left != r[k].left || g_layout.r[i].top != r[k].top ||
                   g_layout.r[i].right != r[k].right || g_layout.r[i].bottom != r[k].bottom ||
                   (g_layout.main == i) != (k == at_main);
        g_mon_id[i] = id[k];
        g_layout.r[i].left = r[k].left, g_layout.r[i].top = r[k].top;
        g_layout.r[i].right = r[k].right, g_layout.r[i].bottom = r[k].bottom;
        if (k == at_main)
            g_layout.main = i;
    }
    g_layout.count = n;
    if (g_sel >= n)
        g_sel = 0;
    return changed;
}

/* ---- the change itself: one Display Manager configuration ---- */
static Handle g_config;

static int sys_begin(void)
{
    g_config = 0;
    return DMBeginConfigureDisplays(&g_config) != noErr;
}

static int sys_set_main(int who)
{
    GDHandle gd = mon_device(who);
    return !gd || DMSetMainDisplay(gd, g_config) != noErr;
}

static int sys_move(int who, int32_t left, int32_t top)
{
    GDHandle gd = mon_device(who);
    return !gd || DMMoveDisplay(gd, (int16_t)left, (int16_t)top, g_config) != noErr;
}

static int sys_end(void)
{
    return DMEndConfigureDisplays(g_config) != noErr;
}

static int sys_save(void)
{
    return DMSaveScreenPrefs(0, 0, 0) != noErr;
}

static void drop_menu(int16_t id, MenuRef *menu)
{
    DeleteMenu(id);
    if (*menu)
        DisposeMenu(*menu);
    *menu = 0;
}

static void identify_off(void)
{
    for (int i = 0; i < kMaMost; i++) {
        if (g_id_window[i])
            DisposeWindow(g_id_window[i]);
        g_id_window[i] = 0;
    }
    g_identifying = 0;
}

static int identify_index(WindowRef w)
{
    for (int i = 0; i < kMaMost; i++)
        if (w && g_id_window[i] == w)
            return i;
    return -1;
}

static void identify_draw(int i)
{
    static const Rect all = {0, 0, 80, 80};
    char number[4];
    SetPort(g_id_window[i]);
    set_back(0xDD);
    EraseRect(&all);
    grey(0);
    FrameRect(&all);
    TextFont(0);
    TextSize(48);
    number[sm_put_dec(number, 0, (uint32_t)i + 1)] = 0;
    text(40, 58, number, 1);
    TextSize(0);
    SetPort(g_window);
}

/* On every screen a small window with that monitor's number. */
static void identify_on(void)
{
    identify_off();
    g_identifying = 1;
    for (int i = 0; i < g_layout.count; i++) {
        const MaRect *m = &g_layout.r[i];
        int left = (m->left + m->right) / 2 - 40, top = (m->top + m->bottom) / 2 - 40;
        Rect r = {(int16_t)top, (int16_t)left, (int16_t)(top + 80), (int16_t)(left + 80)};
        g_id_window[i] = NewCWindow(0, &r, (const uint8_t *)"", 1, kPlainBox, (WindowRef)(intptr_t)-1, 0, 0);
        if (g_id_window[i])
            identify_draw(i);
    }
}

/* D11E4's GetVideoDefault and SetVideoDefault (the library "Start") return without doing anything: a system
 * that keeps the choice fills in both bytes. */
static int video_default_kept(void)
{
    uint8_t probe[2] = {0xA5, 0x5A};
    GetVideoDefault(probe);
    return probe[0] != 0xA5 || probe[1] != 0x5A;
}

static void draw_page_note(int v)
{
    const char *why = g_mirrored ? "Mirroring is on: the monitors cannot be arranged." : g_note;
    if (!why && !video_default_kept())
        why = "Start-up screen: not yet, Copland does not keep the choice.";
    if (!why)
        return;
    small_font(1);
    grey(0);
    text(216, v, why, 1);
    small_font(0);
}

static void change_arrangement(const MaLayout *want)
{
    int old_main = g_layout.main, result;

    if (g_mirrored || !ma_valid(want))
        return;
    result = ma_apply(0, 0, &g_layout, want);
    g_note = result == kMaDone ? 0 : result == kMaUndone ? "The arrangement could not be changed." :
             result == kMaNotSaved ? "The change could not be saved for the next start." :
             result == kMaRefused ? "The displays could not be changed." : "The change failed part way.";
    if (result != kMaDone)
        SysBeep(1);
    (void)read_displays();
    g_gd = chosen_device();
    read_modes();
    if (g_layout.main != old_main)
        MoveWindow(g_window, kFirstLeft, kFirstTop, 0); /* the screen's origin moved with the menu bar */
    if (g_identifying)
        identify_on();
    redraw();
}

/* ---- the Arrange page ---- */
static void mini_fill(int red, int green, int blue, int bw)
{
    if (g_mono)
        grey(bw);
    else
        fore(red, green, blue);
}

static void draw_arrange(void)
{
    MaView view = ma_view(&g_layout, &kArrangeArea);
    group(9, 78, 422, 232, "Arrangement");
    grey(0xBB);
    box(kArrangeArea.top, kArrangeArea.left, kArrangeArea.bottom, kArrangeArea.right);
    grey(g_mono ? 0 : 0x55);
    frame(kArrangeArea.top - 1, kArrangeArea.left - 1, kArrangeArea.bottom + 1, kArrangeArea.right + 1);
    for (int i = 0; i < g_layout.count; i++) {
        MaRect m = ma_mini(&view, &g_layout.r[i]);
        char number[4];
        grey(0);
        box(m.top, m.left, m.bottom, m.right);
        if (i == g_sel) { /* a frame inside: outside it would cover the edge of a neighbour */
            mini_fill(51, 68, 170, 0);
            box(m.top + 1, m.left + 1, m.bottom - 1, m.right - 1);
            mini_fill(119, 136, 187, 255);
            box(m.top + 4, m.left + 4, m.bottom - 4, m.right - 4);
        } else {
            mini_fill(119, 136, 187, 255);
            box(m.top + 1, m.left + 1, m.bottom - 1, m.right - 1);
        }
        if (i == g_layout.main) {
            grey(255);
            box(m.top + 1, m.left + 1, m.top + 1 + kMaBarHeight, m.right - 1);
            grey(0);
            box(m.top + 1 + kMaBarHeight, m.left + 1, m.top + 2 + kMaBarHeight, m.right - 1);
        }
        number[sm_put_dec(number, 0, (uint32_t)i + 1)] = 0;
        if (!g_mono)
            grey(255);
        else
            grey(0);
        text((m.left + m.right) / 2, (m.top + m.bottom) / 2 + 7, number, 1);
    }
    draw_page_note(229);
}

/* The outline of r, moved by the mouse until it goes up; returns how far. */
static void drag_outline(const MaRect *r, int *dx, int *dy)
{
    Point start, p;
    Rect box_ = {(int16_t)r->top, (int16_t)r->left, (int16_t)r->bottom, (int16_t)r->right}, shown = box_;
    GetMouse(&start);
    grey(0);
    PenMode(kPatXor);
    FrameRect(&shown);
    *dx = *dy = 0;
    while (StillDown()) {
        GetMouse(&p);
        if (p.h - start.h == *dx && p.v - start.v == *dy)
            continue;
        FrameRect(&shown);
        *dx = p.h - start.h, *dy = p.v - start.v;
        shown.left = (int16_t)(box_.left + *dx), shown.right = (int16_t)(box_.right + *dx);
        shown.top = (int16_t)(box_.top + *dy), shown.bottom = (int16_t)(box_.bottom + *dy);
        FrameRect(&shown);
    }
    FrameRect(&shown);
    PenMode(kPatCopy);
}

static void read_modes(void);

static void select_monitor(int i)
{
    g_sel = i;
    g_gd = chosen_device();
    read_modes();
}

/* A press in the picture: choose a monitor, drag it, or drag the menu bar to another one. */
static void arrange_click(int h, int v)
{
    static MaLayout want;
    MaView view = ma_view(&g_layout, &kArrangeArea);
    int bar = 0, dx, dy, who = ma_hit(&g_layout, &view, h, v, &bar), other = 0, on_bar = 0;
    MaRect m;

    if (who < 0)
        return;
    select_monitor(who);
    redraw();
    BeginUpdate(g_window);
    draw_window();
    EndUpdate(g_window);
    m = ma_mini(&view, &g_layout.r[who]);
    if (bar)
        m.bottom = m.top + 1 + kMaBarHeight;
    if (g_mirrored)
        return;
    drag_outline(&m, &dx, &dy);
    if (dx * dx + dy * dy < 9)
        return;
    ma_copy(&want, &g_layout);
    if (bar) {
        other = ma_hit(&g_layout, &view, h + dx, v + dy, &on_bar);
        if (other < 0 || other == who)
            return;
        ma_set_main(&want, other);
    } else {
        ma_drag(&want, &view, who, dx, dy);
    }
    change_arrangement(&want);
}

/* An arrow key puts the chosen monitor on that side of the one with the menu bar. */
static void arrange_key(int key)
{
    static MaLayout want;
    const MaRect *main = &g_layout.r[g_layout.main], *r = &g_layout.r[g_sel];
    int32_t w = r->right - r->left, h = r->bottom - r->top, left = main->left, top = main->top;

    if (g_sel == g_layout.main || g_layout.count < 2)
        return;
    if (key == 28)
        left = main->left - w;
    else if (key == 29)
        left = main->right;
    else if (key == 30)
        top = main->top - h;
    else if (key == 31)
        top = main->bottom;
    else
        return;
    ma_copy(&want, &g_layout);
    ma_move(&want.r[g_sel], left - r->left, top - r->top);
    ma_settle(&want, g_sel);
    change_arrangement(&want);
}

/* ---- the start-up screen ---- */
static uint16_t start_key(int i)
{
    GDHandle gd = mon_device(i);
    uint8_t **dce = gd ? GetDCtlEntry((**gd).gdRefNum) : 0;
    return dce && *dce ? (uint16_t)(((*dce)[40] << 8) | (*dce)[41]) : 0;
}

static int startup_known(void)
{
    for (int i = 0; i < g_layout.count; i++)
        g_start_key[i] = start_key(i);
    return video_default_kept() && sx_startup_possible(g_start_key, g_layout.count);
}

static void show_startup(void)
{
    uint8_t stored[2] = {0, 0};
    int at;
    if (!g_start)
        return;
    if (!startup_known()) {
        HiliteControl(g_start, 255);
        return;
    }
    GetVideoDefault(stored);
    at = sx_startup_index(g_start_key, g_layout.count, (uint16_t)((stored[0] << 8) | stored[1]));
    HiliteControl(g_start, 0);
    SetControlValue(g_start, (int16_t)(at < 0 ? 1 : at + 1));
}

static void choose_startup(int i)
{
    uint8_t key[2];
    if (i < 0 || i >= g_layout.count || !startup_known())
        return;
    key[0] = (uint8_t)(g_start_key[i] >> 8), key[1] = (uint8_t)g_start_key[i];
    SetVideoDefault(key);
    show_startup();
}

/* ---- the video card ---- */
typedef struct PACK68K {
    void *qLink;
    int16_t qType, ioTrap;
    void *ioCmdAddr, *ioCompletion;
    int16_t ioResult;
    void *ioNamePtr;
    int16_t ioVRefNum, ioCRefNum, csCode;
    void *csPtr;
    int16_t csRest[9];
} SmCntrl;
typedef struct PACK68K {
    uint32_t previous, id, size;
    char *name;
} SmGammaInfo;
typedef struct PACK68K {
    uint32_t id;
    void *table;
} SmGammaGet;
typedef struct PACK68K {
    int32_t vref_pad[4]; /* qLink, qType and ioTrap, ioCmdAddr, ioCompletion */
    int16_t ioResult;
    uint8_t *ioNamePtr;
    int16_t ioVRefNum, ioFRefNum;
    int8_t ioFVersNum, ioMisc;
    int16_t ioFDirIndex;
    uint8_t ioFlAttrib, ioFlVersNum;
    uint32_t fdType, fdCreator;
    uint8_t fdRest[8];
    int32_t ioDirID;
    uint8_t rest[56];
} SmFileInfo;

_Static_assert(sizeof(SmCntrl) == 50, "CntrlParam");
_Static_assert(__builtin_offsetof(SmCntrl, csCode) == 26, "CntrlParam.csCode");
_Static_assert(__builtin_offsetof(SmFileInfo, fdType) == 32, "HFileInfo type");
_Static_assert(__builtin_offsetof(SmFileInfo, ioDirID) == 48, "HFileInfo dir");
_Static_assert(sizeof(SmFileInfo) == 108, "CInfoPBRec");

/* One call to the monitor's driver with a pointer in csParam. */
static OSErr driver_call(GDHandle gd, int status, int16_t code, void *pointer)
{
    SmCntrl pb;
    for (volatile int i = 0; i < (int)sizeof pb; i++)
        ((uint8_t *)&pb)[i] = 0;
    pb.ioCRefNum = (**gd).gdRefNum;
    pb.csCode = code;
    pb.csPtr = pointer;
    return status ? PBStatusSync(&pb) : PBControlSync(&pb);
}

static uint8_t g_card[256];    /* the card's name; empty: the driver gives none */
static uint8_t g_card_file[64]; /* the card maker's file, if one names this card */
static int g_card_options;     /* that file has options of its own */
static int g_card_read;        /* 0: ask the driver and the folders again */
enum { kMakerResource = -4096 };
static uint8_t g_card_file_name[64];
static int16_t g_card_vref, g_card_base; /* where the file is, and the number its resources have */
static int32_t g_card_dir;
static const char *g_card_error; /* why its options did not run, the last time */
static int g_card_error_number;
static int g_ngamma, g_gamma_now;
static uint8_t g_gamma_name[kMaxGamma][32];
static uint32_t g_gamma_id[kMaxGamma];
static uint32_t g_gamma_prev[kMaxGamma]; /* what the driver is asked with to name the table again */
static Handle g_gamma_table[kMaxGamma]; /* from the maker's file; 0: the driver's, by id */

static void add_gamma(const uint8_t *name, int len, uint32_t id, Handle table)
{
    if (g_ngamma >= kMaxGamma)
        return;
    uint8_t *out = g_gamma_name[g_ngamma];
    len = len > 31 ? 31 : len;
    out[0] = (uint8_t)len;
    for (volatile int k = 0; k < len; k++)
        out[k + 1] = name[k];
    g_gamma_id[g_ngamma] = id;
    g_gamma_table[g_ngamma++] = table;
}

/* A driver's table in memory of its own, or 0. */
static char *fetch_gamma(uint32_t id, uint32_t size)
{
    SmGammaGet get;
    char *p = size >= 12 && size <= 0x10000u ? NewPtr((int32_t)size) : 0;
    if (!p)
        return 0;
    get.id = id;
    get.table = p;
    if (driver_call(g_gd, 1, 21 /* cscRetrieveGammaTable */, &get) != noErr) {
        DisposePtr(p);
        return 0;
    }
    return p;
}

static void driver_gammas(void)
{
    void *current = 0; /* a record whose first field is the table in use */
    uint32_t id = 0xFFFFFFFEu; /* kGammaTableIDFindFirst */
    if (driver_call(g_gd, 1, 8 /* cscGetGamma */, &current) != noErr)
        current = 0;
    for (int i = 0; i < kMaxGamma; i++) {
        SmGammaInfo info;
        char name[64];
        for (volatile int k = 0; k < 64; k++)
            name[k] = 0;
        info.previous = id;
        info.id = 0xFFFFFFFDu;
        info.size = 0;
        info.name = name;
        if (driver_call(g_gd, 1, 20 /* cscGetGammaInfoList */, &info) != noErr || info.id >= 0xFFFFFFFDu ||
            info.id == id || !info.size)
            break;
        uint32_t previous = id; /* also right when the table before this one was left out */
        id = info.id;
        int len = 0;
        while (len < 31 && name[len])
            len++;
        char *table = fetch_gamma(id, info.size);
        if (!table)
            continue;
        if (current && sx_gamma_same((const uint8_t *)current, (const uint8_t *)table, (int32_t)info.size))
            g_gamma_now = g_ngamma + 1;
        DisposePtr(table);
        add_gamma((const uint8_t *)name, len, id, 0);
        g_gamma_id[g_ngamma - 1] = id;
        g_gamma_prev[g_ngamma - 1] = previous;
    }
}

/* Read what a maker's file holds for this card: its gamma tables, and whether it has options. */
static int try_card_file(int16_t vref, int32_t dir, const uint8_t *name)
{
    FSSpec spec;
    int16_t old = CurResFile(), ref;
    int found = 0;
    if (FSMakeFSSpec(vref, dir, name, &spec) != noErr)
        return 0;
    SetResLoad(0);
    ref = FSpOpenResFile(&spec, fsRdPerm);
    SetResLoad(1);
    if (ref == -1)
        return 0;
    int16_t cards = Count1Resources(FOURCC('c', 'a', 'r', 'd'));
    for (int16_t i = 1; i <= cards && !found; i++) {
        Handle h = Get1IndResource(FOURCC('c', 'a', 'r', 'd'), i);
        int16_t base = 0;
        uint32_t type = 0;
        uint8_t res_name[256];
        if (!h || !sx_pstr_same((const uint8_t *)*h, g_card))
            continue;
        found = 1;
        /* a maker's file numbers everything else -4096, whatever its 'card' resource is numbered (D11E4's
         * FindAndOpenCardFile) */
        base = kMakerResource;
        SetResLoad(0);
        g_card_options = Get1Resource(FOURCC('m', 'n', 't', 'r'), base) != 0 &&
                         Get1Resource(FOURCC('D', 'I', 'T', 'L'), base) != 0;
        SetResLoad(1);
        g_card_vref = vref, g_card_dir = dir, g_card_base = base;
        for (volatile int k = 0; k <= name[0] && k < 63; k++)
            g_card_file_name[k] = name[k];
        int16_t tables = Count1Resources(FOURCC('g', 'a', 'm', 'a'));
        for (int16_t k = 1; k <= tables && g_ngamma < kMaxGamma; k++) {
            Handle table = Get1IndResource(FOURCC('g', 'a', 'm', 'a'), k);
            if (!table)
                continue;
            res_name[0] = 0;
            GetResInfo(table, &base, &type, res_name);
            DetachResource(table);
            HLock(table);
            if (!sx_gamma_usable((const uint8_t *)*table, GetHandleSize(table))) {
                DisposeHandle(table); /* damaged: the driver would read past its end */
                continue;
            }
            if (res_name[0])
                add_gamma(res_name + 1, res_name[0], 0, table);
            else
                add_gamma((const uint8_t *)"Card maker's gamma", 18, 0, table);
        }
        for (volatile int k = 0; k <= name[0] && k < 63; k++)
            g_card_file[k] = name[k];
    }
    CloseResFile(ref);
    UseResFile(old);
    return found;
}

/* The files of an Extensions, Control Panels or System Folder that may describe a card. */
static void find_card_file(void)
{
    static const uint32_t folder[3] = {FOURCC('e', 'x', 't', 'n'), FOURCC('c', 't', 'r', 'l'),
                                       FOURCC('m', 'a', 'c', 's')};
    for (int f = 0; f < 3; f++) {
        int16_t vref;
        int32_t dir;
        if (FindFolder(kOnSystemDisk, folder[f], 0, &vref, &dir) != noErr)
            continue;
        for (int16_t i = 1; i < 500; i++) {
            SmFileInfo pb;
            uint8_t name[64];
            for (volatile int k = 0; k < (int)sizeof pb; k++)
                ((uint8_t *)&pb)[k] = 0;
            name[0] = 0;
            pb.ioNamePtr = name;
            pb.ioVRefNum = vref;
            pb.ioDirID = dir;
            pb.ioFDirIndex = i;
            if (PBGetCatInfoSync(&pb) != noErr)
                break;
            if ((pb.ioFlAttrib & 0x10) || (pb.fdType != FOURCC('I', 'N', 'I', 'T') &&
                                           pb.fdType != FOURCC('c', 'd', 'e', 'v')))
                continue;
            if (try_card_file(vref, dir, name))
                return;
        }
    }
}

static void forget_gammas(void)
{
    for (int i = 0; i < g_ngamma; i++)
        if (g_gamma_table[i])
            DisposeHandle(g_gamma_table[i]);
    g_ngamma = g_gamma_now = 0;
}

/* The chosen monitor's card: name, gamma tables, options; and the controls that show them. */
static void read_card(void)
{
    static uint32_t read_for;
    uint32_t display = 0;
    if (g_gd && DMGetDisplayIDByGDevice(g_gd, &display, 0) == noErr && g_card_read && display == read_for)
        return; /* read already: the driver and the folders are asked once for each monitor */
    read_for = display;
    g_card_read = 1;
    forget_gammas();
    g_card[0] = 0;
    g_card_file[0] = 0;
    g_card_options = 0;
    g_card_error = 0;
    if (g_options)
        HiliteControl(g_options, 255);
    if (!g_gd)
        return;
    if (!display || DMGetNameByAVID(display, 0, g_card) != noErr)
        g_card[0] = 0;
    driver_gammas();
    if (g_card[0])
        find_card_file();
    if (g_options)
        HiliteControl(g_options, g_card_options ? 0 : 255);
    if (g_gamma) {
        DisposeControl(g_gamma);
        drop_menu(kGammaMenu, &g_gamma_menu);
        g_gamma = 0;
    }
    if (g_ngamma < 2) /* nothing to choose: draw_card names the table */
        return;
    MenuRef menu = NewMenu(kGammaMenu, (const uint8_t *)"\x05" "Gamma");
    for (int i = 0; i < g_ngamma; i++) {
        AppendMenu(menu, (const uint8_t *)"\x01" "x");
        SetMenuItemText(menu, (int16_t)(i + 1), g_gamma_name[i]);
    }
    InsertMenu(menu, -1);
    g_gamma_menu = menu;
    g_gamma = NewControl(g_window, &kGammaPopup, (const uint8_t *)"\x06" "Gamma:", 0, 0, kGammaMenu, 54, kPopupProc,
                         0);
    if (g_gamma && g_gamma_now)
        SetControlValue(g_gamma, (int16_t)g_gamma_now);
    if (g_gamma && g_prefs.page == kPageMonitor)
        ShowControl(g_gamma); /* made after the page's other controls were shown */
}

/* 0: the table was not set, and the pop-up has to go back to what it showed. */
static int choose_gamma(int i)
{
    char *mine = 0;
    void *record;
    int set = 0;
    if (i < 0 || i >= g_ngamma || !g_gd)
        return 0;
    if (g_gamma_table[i]) {
        record = *g_gamma_table[i];
    } else {
        SmGammaInfo info;
        char name[64];
        info.previous = g_gamma_prev[i];
        info.id = info.size = 0;
        info.name = name;
        if (driver_call(g_gd, 1, 20, &info) != noErr || info.id != g_gamma_id[i]) {
            SysBeep(1);
            return 0;
        }
        mine = fetch_gamma(info.id, info.size);
        record = mine;
    }
    if (record && driver_call(g_gd, 0, 4 /* cscSetGamma */, &record) == noErr) {
        g_gamma_now = i + 1;
        set = 1;
        if (!(**g_gd).gdType) { /* a colour table device: the colours go through the new table when set again */
            const DBWTable *t = dbw_table(g_gd);
            if (t) {
                int n = dbw_count(t);
                for (int k = 0; k < n; k++) {
                    volatile const DBWSpec *from = &t->table[k];
                    dbw_entries[k].value = (int16_t)k;
                    dbw_entries[k].red = from->red, dbw_entries[k].green = from->green, dbw_entries[k].blue = from->blue;
                }
                dbw_set_entries(g_gd, dbw_entries, n);
            }
        }
        if (DMSaveScreenPrefs(0, 0, 0) != noErr)
            SysBeep(1);
    } else {
        SysBeep(1);
    }
    if (mine)
        DisposePtr(mine);
    return set;
}

/* Greyed words for what is not there. */
static void greyed(int h, int v, const char *s)
{
    grey(g_mono ? 0 : 0x77);
    text(h, v, s, 0);
    grey(0);
}

static void draw_card(void)
{
    group(9, 208, 422, 262, "Video Card");
    small_font(1);
    if (g_card[0]) {
        grey(0);
        MoveTo(20, 224);
        DrawString(g_card);
    } else {
        greyed(20, 224, "The driver gives no name.");
    }
    if (!g_card_options) {
        greyed(268, 224, "No options of its own.");
    } else if (g_card_error) {
        char line[48];
        int n = 0;
        while (g_card_error[n] && n < 36)
            line[n] = g_card_error[n], n++;
        if (g_card_error_number) {
            line[n++] = ' ';
            n = sm_put_dec(line, n, (uint32_t)g_card_error_number);
        }
        line[n] = 0;
        grey(0);
        text(268, 224, line, 0);
    }
    if (!g_ngamma) {
        greyed(20, 249, "Gamma: the driver offers no tables.");
    } else if (g_ngamma == 1) {
        grey(0);
        text(20, 249, "Gamma:", 0);
        MoveTo(70, 249);
        DrawString(g_gamma_name[0]); /* the pen stays behind the name */
        grey(g_mono ? 0 : 0x77);
        DrawString((const uint8_t *)"\x10" "  (the only one)");
        grey(0);
    }
    small_font(0);
}

/* ---- the page's controls ---- */
static void make_monitor_controls(void)
{
    g_options = NewControl(g_window, &kOptionsButton, (const uint8_t *)"\x08" "Options\xC9", 0, 0, 0, 1, 0, 0);
    if (g_options)
        HiliteControl(g_options, g_card_options ? 0 : 255); /* greyed: the card's file has none, as the line says */
    if (g_monitors < 2)
        return;
    g_identify = NewControl(g_window, &kIdentifyBox, (const uint8_t *)"\x15" "Identify the monitors", 0, 0, 0, 1,
                            kCheckProc, 0);
    MenuRef menu = NewMenu(kStartMenu, (const uint8_t *)"\x08" "Start-up");
    for (int i = 0; i < g_monitors; i++) {
        uint8_t item[16];
        int len = sm_put((char *)item, 1, "Monitor ");
        len = sm_put_dec((char *)item, len, (uint32_t)i + 1);
        item[0] = (uint8_t)(len - 1);
        AppendMenu(menu, (const uint8_t *)"\x01" "x");
        SetMenuItemText(menu, (int16_t)(i + 1), item);
    }
    InsertMenu(menu, -1);
    g_start_menu = menu;
    g_start = NewControl(g_window, &kStartPopup, (const uint8_t *)"\x10" "Start-up screen:", 0, 0, kStartMenu, 108,
                         kPopupProc, 0);
}

#endif
