/* ---------------------------------------------------------------------------------------------------
 * Placeholder control panels: one program for every control panel whose system services are not built
 * yet. Every installed copy is this same code; what it shows is its own resource 'CpPD' 128
 * (placeholder_panels_desc.h): the whole window, every control greyed and inert, with the disclaimer at
 * the bottom. The program holds no panel data. Without a description it can use, it shows only the
 * disclaimer. The family of "Energy" (panel_kit.h).
 *
 * A copy may also carry an icon family ('ICN#', and 'icl4' / 'icl8' with it; tools/host/mkicon makes
 * them from a picture): the file's custom icon, ID -16455 (the one the Finder shows; B4 batch 21), or else ID 128.
 * It is then drawn in the header strip in place of the description's art, so real
 * artwork needs no change to the program.
 *
 * An ordinary program kept in "Control Panels": one movable window with a close box and its own event
 * loop. No controls of the Control Manager, no preferences. Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"

extern void *DMGetFirstScreenDevice(Boolean activeOnly);
extern void FrameOval(const Rect *r);
extern Handle Get1Resource(uint32_t type, int16_t id);
extern int32_t GetHandleSize(Handle h);
extern void HLock(Handle h);
/* Icon Utilities */
extern OSErr NewIconSuite(Handle *suite);
extern OSErr AddIconToSuite(Handle iconData, Handle suite, uint32_t type);
extern OSErr PlotIconSuite(const Rect *r, int16_t align, int16_t transform, Handle suite);
extern OSErr DisposeIconSuite(Handle suite, Boolean disposeData);

enum { kFirstTop = 60, kFirstLeft = 104 };

static uint32_t g_qd[52]; /* QDGlobals (206 bytes, thePort at 202) */
static int g_quit, g_mono, g_one; /* g_mono: fewer than 4 bits, only black and white */
static void *g_gd;
static WindowRef g_window;
static Handle g_icons; /* the copy's own icon suite, or none */

#define PANEL_KIT_DRAW
#include "panel_kit.h"
#include "required_events.h"

/* ---- the primitives of the drawing rules ---- */
static void pp_set(int level)
{
    grey(level);
}

static void pp_ink(void)
{
    grey(g_mono ? 0 : 0x88);
}

static void pp_face_ink(void)
{
    face_ink();
}

static void pp_face_box(int top, int left, int bottom, int right)
{
    face_box(top, left, bottom, right);
}

static void pp_box(int top, int left, int bottom, int right)
{
    box(top, left, bottom, right);
}

static void pp_frame(int top, int left, int bottom, int right)
{
    frame(top, left, bottom, right);
}

/* Round frames and ovals are painted like frame(): background = fore colour (see box). */
static void pp_round(int top, int left, int bottom, int right)
{
    Rect r = {(int16_t)top, (int16_t)left, (int16_t)bottom, (int16_t)right};
    RGBBackColor(&g_fore);
    FrameRoundRect(&r, 10, 10);
    RGBBackColor(&g_back);
}

static void pp_oval(int top, int left, int bottom, int right)
{
    Rect r = {(int16_t)top, (int16_t)left, (int16_t)bottom, (int16_t)right};
    RGBBackColor(&g_fore);
    FrameOval(&r);
    RGBBackColor(&g_back);
}

static void pp_text(int h, int v, const char *s, int centre)
{
    text(h, v, s, centre);
}

/* group() holds a title of 31 bytes at most; a description may give one of 63. */
static void pp_group(int left, int top, int right, int bottom, const char *title)
{
    char fits[32];
    int n = 0;
    while (title[n] && n < 31) {
        fits[n] = title[n];
        n++;
    }
    fits[n] = 0;
    group(left, top, right, bottom, fits);
}

/* The copy's icon family if it has one, else the description's art. */
static void pp_art(const uint8_t *art, int left, int top)
{
    if (g_icons) {
        static const RGBColor black = {0, 0, 0}, white = {0xFFFF, 0xFFFF, 0xFFFF};
        Rect r = {(int16_t)top, (int16_t)left, (int16_t)(top + 32), (int16_t)(left + 32)};
        RGBForeColor(&black); /* other colours would colourise the icon */
        RGBBackColor(&white);
        OSErr err = PlotIconSuite(&r, 0 /* kAlignNone */, 0 /* kTransformNone */, g_icons);
        RGBForeColor(&g_fore);
        RGBBackColor(&g_back);
        if (err == noErr)
            return;
    }
    draw_art(art, 32, left, top, 0, 0);
}

#define PP_DRAW_RULES
#include "placeholder_panels_desc.h"

/* Without a usable description: only the disclaimer. */
static const PpPanel kNoPanel = {0, "Control Panel", NULL, NULL, 432, kPpBandHeight + 8, 0};
static const PpPanel *g_panel;
static PpPanel g_described;
static PpItem g_items[kPpMaxItems];

/* This copy's description, from its own resource fork (the current resource file at launch). The
 * resource stays locked: the parsed panel points into it. */
static const PpPanel *load_panel(void)
{
    Handle h = Get1Resource(FOURCC('C', 'p', 'P', 'D'), 128);
    if (!h || !*h)
        return &kNoPanel;
    int32_t size = GetHandleSize(h);
    HLock(h);
    if (size <= 0 || !pp_parse((const uint8_t *)*h, (uint32_t)size, &g_described, g_items, kPpMaxItems))
        return &kNoPanel;
    return &g_described;
}

/* Resource `type` of this copy's own fork (Get1Resource: the System file has icons 128 too), if it is `bytes`
 * long: the custom icon ID -16455 first (what the Finder shows), then ID 128. The handle stays the Resource
 * Manager's. */
static Handle own_icon(uint32_t type, int32_t bytes)
{
    Handle h = Get1Resource(type, -16455);
    if (!h || !*h || GetHandleSize(h) != bytes)
        h = Get1Resource(type, 128);
    return h && *h && GetHandleSize(h) == bytes ? h : 0;
}

/* The icon suite of this copy, or 0: 'ICN#' (picture and mask) is required, the colour ones are not. */
static Handle load_icons(void)
{
    Handle mono = own_icon(FOURCC('I', 'C', 'N', '#'), 256);
    Handle suite = 0;
    if (!mono || NewIconSuite(&suite) != noErr || !suite)
        return 0;
    OSErr err = AddIconToSuite(mono, suite, FOURCC('I', 'C', 'N', '#'));
    Handle four = own_icon(FOURCC('i', 'c', 'l', '4'), 512);
    if (err == noErr && four)
        err = AddIconToSuite(four, suite, FOURCC('i', 'c', 'l', '4'));
    Handle eight = own_icon(FOURCC('i', 'c', 'l', '8'), 1024);
    if (err == noErr && eight)
        err = AddIconToSuite(eight, suite, FOURCC('i', 'c', 'l', '8'));
    if (err != noErr) {
        (void)DisposeIconSuite(suite, 0);
        return 0;
    }
    return suite;
}

/* ---- the window ---- */
static void window_rect(Rect *r, int top, int left)
{
    r->top = (int16_t)top;
    r->left = (int16_t)left;
    r->bottom = (int16_t)(top + g_panel->height);
    r->right = (int16_t)(left + g_panel->width);
}

static void draw_window(void)
{
    Rect all;
    window_rect(&all, 0, 0);
    SetPort(g_window);
    g_one = g_gd && dbw_bits(g_gd) == 1;
    g_mono = g_gd && (dbw_bits(g_gd) < 4 || dbw_is_on(g_gd));
    face_back();
    EraseRect(&all);
    small_font(0);
    pp_draw_panel(g_panel);
}

static void redraw(void)
{
    Rect all;
    window_rect(&all, 0, 0);
    SetPort(g_window);
    InvalRect(&all);
}

/* ---- the mouse and the keys: the content is inert ---- */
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
        }
    } else if (ev->what == 3) { /* keyDown */
        if (ev->modifiers & 0x0100u) {
            if ((MenuKey((uint8_t)ev->message) >> 16) == kFileMenu)
                g_quit = 1;
            HiliteMenu(0);
        }
    } else if (ev->what == 6 && (WindowRef)(uintptr_t)ev->message == g_window) { /* updateEvt */
        BeginUpdate(g_window);
        draw_window();
        EndUpdate(g_window);
    } else if (ev->what == kHighLevelEvent) {
        (void)AEProcessAppleEvent(ev);
    }
}

/* ---- the program ---- */
void PlaceholderPanelMain(void)
{
    InitGraf((uint8_t *)g_qd + 202);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    FlushEvents(0xFFFF, 0);
    install_handler(FOURCC('o', 'a', 'p', 'p'), open_proc);
    install_handler(FOURCC('q', 'u', 'i', 't'), quit_proc);

    g_panel = load_panel();
    if (g_panel->art) /* only a panel with a header strip shows an icon */
        g_icons = load_icons();
    make_menus();
    g_gd = DMGetFirstScreenDevice(1);

    uint8_t title[64];
    int n = 0;
    while (g_panel->name[n] && n < 63) {
        title[n + 1] = (uint8_t)g_panel->name[n];
        n++;
    }
    title[0] = (uint8_t)n;
    Rect bounds;
    window_rect(&bounds, kFirstTop, kFirstLeft);
    g_window = NewCWindow(0, &bounds, title, 1, 4 /* noGrowDocProc */, (WindowRef)(intptr_t)-1, 1, 0);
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
    if (g_icons)
        (void)DisposeIconSuite(g_icons, 0); /* the suite only, not the resources */
}
