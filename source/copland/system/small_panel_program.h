/* ---------------------------------------------------------------------------------------------------
 * small_panel_program.h: the Toolbox side that "Mouse" and "General Controls" share: the primitives of
 * small_panel_rules.h, tracking of a radio button, the preferences file, the required Apple events, the
 * window and its event loop.
 *
 * Included once, after panel_kit.h (with PANEL_KIT_TOOLBOX) and display_bw.h. The includer then defines:
 *   sp_panel_draw()        draws the window's contents (from the drawing rules)
 *   sp_panel_click(h, v)   a click at that point of the window
 *   sp_panel_state()       a number that changes when what is shown must be drawn again
 * and calls sp_run(). With SP_PANEL_REFRESH defined it also defines
 *   sp_panel_refresh()     reads anew what is shown; 1 if it changed
 * which is called before the window opens, when it is activated and when it is updated. With
 * SP_PANEL_TICK defined it also defines
 *   sp_panel_tick()        called about ten times a second, to draw what changes by itself (a clock)
 * With SP_PANEL_KEY defined it also defines
 *   sp_panel_key(c)        a key without Command; held keys repeat, except Return, Enter and Escape
 * With SP_PANEL_MENU defined it also defines
 *   sp_panel_menu(item)    an item of the File menu; 1 if the program is to quit
 * (and PK_FILE_ITEMS, the items). Without it every item of that menu quits.
 * The family of "Energy".
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_SMALL_PANEL_PROGRAM_H
#define COPLAND_SMALL_PANEL_PROGRAM_H

extern void *DMGetFirstScreenDevice(Boolean activeOnly);
extern void FrameOval(const Rect *r);
extern void PaintOval(const Rect *r);

/* Low on the screen there is no room for a tall panel: the window starts just below its title bar. */
enum { kFirstTop = 42, kFirstLeft = 104 };
enum { kPollTicks = 60 };

static uint32_t g_qd[52]; /* QDGlobals (206 bytes, thePort at 202) */
static int g_quit, g_mono, g_one; /* g_mono: fewer than 4 bits, only black and white */
static void *g_gd;
static WindowRef g_window;

#define PANEL_KIT_DRAW
#include "panel_kit.h"

/* ---- the primitives of the drawing rules ---- */
static void sp_set(int level)
{
    grey(level);
}

static void sp_ink(void)
{
    grey(g_mono ? 0 : 0x88);
}

static inline void sp_face_ink(void)
{
    face_ink();
}

static inline void sp_face_box(int top, int left, int bottom, int right)
{
    face_box(top, left, bottom, right);
}

static void sp_box(int top, int left, int bottom, int right)
{
    box(top, left, bottom, right);
}

static void sp_frame(int top, int left, int bottom, int right)
{
    frame(top, left, bottom, right);
}

/* Ovals are painted like frame(): background = fore colour (see box). */
static void sp_oval(int top, int left, int bottom, int right)
{
    Rect r = {(int16_t)top, (int16_t)left, (int16_t)bottom, (int16_t)right};
    RGBBackColor(&g_fore);
    FrameOval(&r);
    RGBBackColor(&g_back);
}

static void sp_dot(int top, int left, int bottom, int right)
{
    Rect r = {(int16_t)top, (int16_t)left, (int16_t)bottom, (int16_t)right};
    RGBBackColor(&g_fore);
    PaintOval(&r);
    RGBBackColor(&g_back);
}

static void sp_text(int h, int v, const char *s, int centre)
{
    text(h, v, s, centre);
}

static void sp_group(int left, int top, int right, int bottom, const char *title)
{
    group(left, top, right, bottom, title);
}

#ifdef SP_OWN_ICON
#include "panel_own_icon.h" /* the custom icon of the panel's own file, else the drawing */
#endif
static void sp_art(const uint8_t *art, int left, int top)
{
#ifdef SP_OWN_ICON
    if (poi_plot(left, top))
        return;
#endif
    draw_art(art, 32, left, top, 0, 0);
}

/* For the panels that show names (small_panel_names.h) */
static void sp_round(int top, int left, int bottom, int right)
{
    Rect r = {(int16_t)top, (int16_t)left, (int16_t)bottom, (int16_t)right};
    RGBBackColor(&g_fore);
    FrameRoundRect(&r, 10, 10);
    RGBBackColor(&g_back);
}

static void sp_small(int flag)
{
    small_font(flag);
}

static int sp_width(const char *s)
{
    uint8_t p[64];
    int n = 0;
    while (s[n] && n < 63) {
        p[n + 1] = (uint8_t)s[n];
        n++;
    }
    p[0] = (uint8_t)n;
    return StringWidth(p);
}

#define SP_DRAW_RULES
#include "small_panel_rules.h"

static void sp_panel_draw(void);
static void sp_panel_click(int h, int v);
static uint32_t sp_panel_state(void);
#ifdef SP_PANEL_KEY
static void sp_panel_key(uint8_t c);
#endif
#ifdef SP_PANEL_REFRESH
static int sp_panel_refresh(void);
#endif
#ifdef SP_PANEL_MENU
static int sp_panel_menu(int item);
#endif
#ifdef SP_PANEL_TICK
static void sp_panel_tick(void);
enum { kSpSleep = 6 };
#else
enum { kSpSleep = 30 };
#endif

/* Follows the mouse on a radio button until it goes up; 1 if it went up on it. */
static int sp_track(const SpControl *c, int on)
{
    Point p;
    int inside = 1;
    face_back();
    sp_radio(c, on, 0, 1);
    while (StillDown()) {
        GetMouse(&p);
        int now = sp_hit(c, 1, p.h, p.v) == 0;
        if (now != inside) {
            inside = now;
            sp_radio(c, on, 0, inside);
        }
    }
    sp_radio(c, on, 0, 0);
    return inside;
}

/* ---- preferences: written only, plain text ---- */
static OSErr sp_prefs_spec(const uint8_t *name, FSSpec *spec, Boolean create)
{
    PK_PREFS_SPEC(name, spec, create);
}

static void sp_write_prefs(const uint8_t *name, const char *buf, int32_t n)
{
    FSSpec spec;
    int16_t ref;
    OSErr err = sp_prefs_spec(name, &spec, 1);
    PK_PREFS_WRITE(err, spec, ref, buf, n);
}

/* ---- the required Apple events ---- */
#include "required_events.h"

/* ---- the window ---- */
static void draw_window(int height)
{
    Rect all = {0, 0, (int16_t)height, kSpWidth};
    SetPort(g_window);
    g_one = g_gd && dbw_bits(g_gd) == 1;
    g_mono = g_gd && (dbw_bits(g_gd) < 4 || dbw_is_on(g_gd));
    face_back();
    EraseRect(&all);
    small_font(0);
    sp_panel_draw();
}

static void redraw(int height)
{
    Rect all = {0, 0, (int16_t)height, kSpWidth};
    SetPort(g_window);
    InvalRect(&all);
}

static void click(uint32_t global)
{
    uint32_t where = global;
    SetPort(g_window);
    small_font(0);
    face_back();
    GlobalToLocal(&where);
    sp_panel_click((int16_t)where, (int16_t)(where >> 16));
}

static void handle(EventRecord *ev, int height)
{
    if (ev->what == 1) { /* mouseDown */
        WindowRef w = 0;
        int16_t part = FindWindow(ev->where, &w);
        if (part == 1) { /* inMenuBar */
#ifdef SP_PANEL_MENU
            uint32_t pick = MenuSelect(ev->where);
            if ((pick >> 16) == kFileMenu && sp_panel_menu((int)(pick & 0xFFFFu)))
#else
            if ((MenuSelect(ev->where) >> 16) == kFileMenu)
#endif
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
#ifdef SP_PANEL_MENU
            uint32_t pick = MenuKey((uint8_t)ev->message);
            if ((pick >> 16) == kFileMenu && sp_panel_menu((int)(pick & 0xFFFFu)))
#else
            if ((MenuKey((uint8_t)ev->message) >> 16) == kFileMenu)
#endif
                g_quit = 1;
            HiliteMenu(0);
#ifdef SP_PANEL_KEY
        } else {
            sp_panel_key((uint8_t)ev->message);
#endif
        }
#ifdef SP_PANEL_KEY
    } else if (ev->what == 5) { /* autoKey */
        if (!(ev->modifiers & 0x0100u) && sp_key_repeats((uint8_t)ev->message))
            sp_panel_key((uint8_t)ev->message);
#endif
    } else if (ev->what == kHighLevelEvent) {
        (void)AEProcessAppleEvent(ev);
#ifdef SP_PANEL_REFRESH
    } else if (ev->what == 8 && (WindowRef)(uintptr_t)ev->message == g_window) { /* activateEvt */
        if ((ev->modifiers & 1u) && sp_panel_refresh())
            redraw(height);
#endif
    } else if (ev->what == 6 && (WindowRef)(uintptr_t)ev->message == g_window) { /* updateEvt */
#ifdef SP_PANEL_REFRESH
        if (sp_panel_refresh()) /* before BeginUpdate: then all of the window is drawn */
            redraw(height);
#endif
        BeginUpdate(g_window);
        draw_window(height);
        EndUpdate(g_window);
    }
}

static void sp_run(const uint8_t *title, int height)
{
    InitGraf((uint8_t *)g_qd + 202);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    FlushEvents(0xFFFF, 0);
#ifdef SP_OWN_ICON
    poi_load(); /* first: while the program's own file is the current resource file */
#endif
    install_handler(FOURCC('o', 'a', 'p', 'p'), open_proc);
    install_handler(FOURCC('q', 'u', 'i', 't'), quit_proc);
    make_menus();
    g_gd = DMGetFirstScreenDevice(1);

#ifdef SP_PANEL_REFRESH
    (void)sp_panel_refresh();
#endif
    Rect bounds = {kFirstTop, kFirstLeft, (int16_t)(kFirstTop + height), kFirstLeft + kSpWidth};
    g_window = NewCWindow(0, &bounds, title, 1, 4 /* noGrowDocProc */, (WindowRef)(intptr_t)-1, 1, 0);
    if (!g_window)
        return;
    redraw(height);
    uint32_t screen = 0, state = sp_panel_state(), looked = TickCount();
    while (!g_quit) {
        EventRecord ev;
        if (WaitNextEvent(0xFFFF, &ev, kSpSleep, 0))
            handle(&ev, height);
#ifdef SP_PANEL_TICK
        sp_panel_tick();
#endif
        uint32_t now = g_gd ? (uint32_t)(dbw_bits(g_gd) * 2 + dbw_is_on(g_gd)) : 0;
        if (screen && now != screen) /* another program changed the depth */
            redraw(height);
        screen = now;
        if ((uint32_t)(TickCount() - looked) >= kPollTicks) { /* or a setting */
            looked = TickCount();
            uint32_t is = sp_panel_state();
            if (is != state) {
                state = is;
                redraw(height);
            }
        }
    }
    DisposeWindow(g_window);
}

#endif /* COPLAND_SMALL_PANEL_PROGRAM_H */
