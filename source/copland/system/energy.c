/* ---------------------------------------------------------------------------------------------------
 * Energy -- a control panel for the times after which the Mac rests, laid out after the simple page of
 * the "Energy Saver" control panel of later systems: the sleep time, and if wanted a separate (shorter)
 * time for the display and for the hard disk. The family of "Sounds & Monitors" (panel_kit.h).
 *
 * An ordinary program kept in "Control Panels": one movable window with a close box and its own event
 * loop. The times are PowerServer's, set and read through the Power library, which is looked up at run
 * time (energy_settings.h); without ours the window only says so. Every change acts at once, and what is
 * shown is read back. No resources are needed; the picture is our own.
 *
 * Preferences: "Energy Preferences" (Preferences folder, plain text): "sleep=", "display=", "disk=" in
 * seconds, 0 = never. It is written after a change, for "Control Panels Startup"; the panel itself shows
 * what the system has.
 *
 * Keys: the arrows move the marked slider, Tab goes to the next one, Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "energy_settings.h"
#define ENERGY_POWER
#include "energy_settings.h"

extern void *DMGetFirstScreenDevice(Boolean activeOnly);

enum { kWidth = 432, kHeight = 268, kFirstTop = 60, kFirstLeft = 104 };
enum { kSliderLeft = 30, kWordsLeft = 316, kCheckProc = 1, kPollTicks = 120 };
enum { kKeyTab = 9, kKeyLeft = 28, kKeyRight = 29, kKeyUp = 30, kKeyDown = 31 };
static const Rect kAll = {0, 0, kHeight, kWidth};
static const Rect kCheck[2] = {{132, 18, 150, 300}, {188, 18, 206, 300}}; /* display, hard disk */
static const int16_t kSliderY[kEnTimes] = {92, 166, 222};
static const uint8_t kTitle[] = "\x06" "Energy";
static const uint8_t kPrefsName[] = EN_PREFS_NAME;

/* 4-bit indexes into kPalette, 0 = transparent */
static const uint8_t kArtBulb[512] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x16, 0x66, 0x66, 0x61, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x01, 0x16, 0x66, 0x66, 0x66, 0x66, 0x61, 0x10, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x16, 0x22, 0x22, 0x66, 0x66, 0x66, 0x66, 0x61, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x12, 0x22, 0x22, 0x26, 0x66, 0x66, 0x66, 0x61, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x01, 0x62, 0x22, 0x22, 0x26, 0x66, 0x66, 0x66, 0x66, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x01, 0x62, 0x22, 0x22, 0x26, 0x66, 0x66, 0x66, 0x66, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x16, 0x62, 0x22, 0x22, 0x26, 0x66, 0x66, 0x66, 0x66, 0x71, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x16, 0x66, 0x22, 0x22, 0x66, 0x66, 0x66, 0x66, 0x66, 0x71, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x16, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x71, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x16, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x71, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x16, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x67, 0x71, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x16, 0x66, 0x66, 0x61, 0x61, 0x61, 0x66, 0x66, 0x67, 0x71, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x01, 0x66, 0x66, 0x66, 0x16, 0x16, 0x16, 0x66, 0x77, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x01, 0x66, 0x66, 0x66, 0x16, 0x61, 0x66, 0x66, 0x77, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x16, 0x66, 0x66, 0x16, 0x61, 0x66, 0x67, 0x71, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x16, 0x66, 0x66, 0x16, 0x61, 0x67, 0x77, 0x71, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x01, 0x16, 0x66, 0x16, 0x61, 0x77, 0x71, 0x10, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x77, 0x17, 0x71, 0x77, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x17, 0x77, 0x77, 0x71, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x44, 0x44, 0x44, 0x44, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x55, 0x55, 0x55, 0x55, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x44, 0x44, 0x44, 0x44, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x55, 0x55, 0x55, 0x55, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x44, 0x44, 0x44, 0x44, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x55, 0x55, 0x55, 0x55, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x14, 0x44, 0x44, 0x41, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x55, 0x55, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x11, 0x11, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static uint32_t g_qd[52]; /* QDGlobals (206 bytes, thePort at 202) */
static int g_quit, g_mono, g_one; /* g_mono: fewer than 4 bits, only black and white */
static void *g_gd;
static WindowRef g_window;
static ControlRef g_check[2];
static EnPower g_power;
static int g_have;              /* 1: the system offers the settings */
static EnTimes g_times;
static int g_active, g_keys;    /* the slider the arrows move; its frame shows once a key was used */

#define PANEL_KIT_DRAW
#include "panel_kit.h"
#include "required_events.h"

/* ---- preferences: written only, for the start-up program ---- */
static OSErr prefs_spec(FSSpec *spec, Boolean create)
{
    PK_PREFS_SPEC(kPrefsName, spec, create);
}

static void write_prefs(void)
{
    FSSpec spec;
    int16_t ref;
    char buf[64];
    int32_t n = en_prefs_format(buf, &g_times);
    OSErr err = prefs_spec(&spec, 1);
    PK_PREFS_WRITE(err, spec, ref, buf, n);
}

/* ---- drawing ---- */
static int enabled(int k)
{
    return k == kEnSleep || g_times.seconds[k] != 0;
}

/* The last stop of slider k. */
static int most_stop(int k)
{
    return k == kEnSleep ? kEnNever : en_most_stop(g_times.seconds[kEnSleep]);
}

/* Where the thumb of slider k stands; a separate slider that is off follows the sleep time. */
static int shown_stop(int k)
{
    return en_stop(g_times.seconds[enabled(k) ? k : kEnSleep]);
}

/* Slider k with its thumb at `stop`, and the time in words beside it. */
static void draw_slider(int k, int stop, uint32_t seconds)
{
    int x = kSliderLeft, y = kSliderY[k], on = enabled(k);
    int length = (k == kEnSleep ? kEnNever : kEnNever - 1) * kEnStopPixels;
    Rect area = {(int16_t)(y - 12), 16, (int16_t)(y + 13), 418};
    face_back();
    EraseRect(&area);
    if (g_keys && g_active == k) {
        grey(0x55);
        frame(y - 12, x - 12, y + 12, x + length + 13);
    }
    grey(on ? 0x55 : 0x99); /* a mark for every stop */
    for (int i = 0; i <= length; i += kEnStopPixels)
        box(y - 9, x + i, y - 4, x + i + 1);
    grey(on ? 0x66 : 0x99);
    box(y - 2, x - 1, y - 1, x + length + 1);
    box(y - 1, x - 2, y + 1, x - 1);
    grey(0x99);
    box(y - 1, x - 1, y + 2, x + length + 1);
    grey(0xFF);
    box(y + 2, x - 1, y + 3, x + length + 2);
    box(y - 1, x + length + 1, y + 2, x + length + 2);
    int cx = x + stop * kEnStopPixels;
    if (on) {
        PK_THUMB(cx, y, 0, 0xBB, 0x55);
        char words[32];
        en_words(words, seconds);
        face_ink();
        text(kWordsLeft, y + 4, words, 0);
    } else {
        PK_THUMB(cx, y, 0x88, 0xEE, 0xEE);
    }
}

static void draw_sliders(void)
{
    for (int k = 0; k < kEnTimes; k++)
        draw_slider(k, shown_stop(k), g_times.seconds[enabled(k) ? k : kEnSleep]);
}

static void draw_window(void)
{
    static const char *const mark[kEnStops] = {"5", "10", "15", "20", "30", "45", "1h", "2h", "3h", "Never"};
    SetPort(g_window);
    g_one = g_gd && dbw_bits(g_gd) == 1;
    g_mono = g_gd && (dbw_bits(g_gd) < 4 || dbw_is_on(g_gd));
    face_back();
    EraseRect(&kAll);
    small_font(0);
    draw_art(kArtBulb, 32, 12, 6, 0, 0);
    face_ink();
    text(52, 27, "Energy", 0);
    grey(g_mono ? 0 : 0x88);
    box(43, 0, 44, kWidth);
    grey(0xFF);
    box(44, 0, 45, kWidth);
    if (!g_have) {
        face_ink();
        text(kWidth / 2, 130, "This Mac's power management does not offer these settings.", 1);
        return;
    }
    group(9, 58, 422, 122, "Sleep");
    face_ink();
    text(20, 73, "Put the Mac to sleep whenever it is not used for:", 0);
    small_font(1);
    face_ink();
    for (int i = 0; i < kEnStops; i++)
        text(kSliderLeft + i * kEnStopPixels, 112, mark[i], 1);
    text(20, 254, "Any key wakes the Mac. Open documents stay as they are.", 0);
    small_font(0);
    draw_sliders();
    face_back(); /* the controls erase with the face and keep their own colours */
    DrawControls(g_window);
}

static void redraw(void)
{
    SetPort(g_window);
    InvalRect(&kAll);
}

/* ---- the state ---- */
static void set_checks(void)
{
    SetPort(g_window);
    face_back();
    for (int i = 0; i < 2; i++)
        SetControlValue(g_check[i], (int16_t)(g_times.seconds[i + 1] != 0));
    if (!enabled(g_active))
        g_active = kEnSleep;
}

/* Reads the times; 1 if they changed. */
static int read_times(void)
{
    EnTimes now;
    en_read(&g_power, &now);
    int changed = 0;
    for (int k = 0; k < kEnTimes; k++) {
        changed |= now.seconds[k] != g_times.seconds[k];
        g_times.seconds[k] = now.seconds[k];
    }
    return changed;
}

/* Time `which` was set to `seconds`: to the system, then read back, shown and kept. */
static void change(int which, uint32_t seconds)
{
    en_change(&g_times, which, seconds);
    en_write(&g_power, &g_times, (1 << kEnTimes) - 1);
    (void)read_times();
    write_prefs();
    set_checks();
    SetPort(g_window);
    draw_sliders();
}

/* ---- the mouse and the keys ---- */
/* Follow a slider until the mouse goes up, then apply what it says. */
static void track_slider(int k)
{
    Point p;
    int most = most_stop(k), start = shown_stop(k), stop = start;
    do {
        GetMouse(&p);
        int now = en_stop_at(p.h - kSliderLeft, most);
        if (now != stop) {
            stop = now;
            draw_slider(k, stop, en_limit(en_seconds(stop), k == kEnSleep ? 0 : g_times.seconds[kEnSleep]));
        }
    } while (StillDown());
    if (stop != start)
        change(k, en_seconds(stop));
    else
        draw_sliders();
}

static void click(uint32_t global)
{
    uint32_t where = global;
    SetPort(g_window);
    face_back();
    GlobalToLocal(&where);
    int v = (int16_t)(where >> 16), h = (int16_t)where;
    ControlRef c = 0;
    if (FindControl(where, g_window, &c) && c) {
        if (TrackControl(c, where, 0)) {
            int k = c == g_check[0] ? kEnDisplay : kEnDisk;
            change(k, g_times.seconds[k] ? 0u : en_separate_start(k, g_times.seconds[kEnSleep]));
        }
        return;
    }
    for (int k = 0; k < kEnTimes; k++) {
        if (enabled(k) && v >= kSliderY[k] - 9 && v <= kSliderY[k] + 8 && h >= kSliderLeft - 7 &&
            h <= kSliderLeft + most_stop(k) * kEnStopPixels + 7) {
            g_active = k;
            track_slider(k);
            return;
        }
    }
}

static void key(uint8_t c)
{
    if (c == kKeyTab) {
        if (g_keys)
            do
                g_active = (g_active + 1) % kEnTimes;
            while (!enabled(g_active));
    } else if (c >= kKeyLeft && c <= kKeyDown) {
        int stop = shown_stop(g_active);
        int now = stop + (c == kKeyRight || c == kKeyUp ? 1 : -1);
        g_keys = 1;
        if (now >= 0 && now <= most_stop(g_active)) {
            change(g_active, en_seconds(now));
            return;
        }
    } else {
        return;
    }
    g_keys = 1;
    SetPort(g_window);
    draw_sliders();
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
            else if (g_have)
                click(ev->where);
        }
    } else if (ev->what == 3 || ev->what == 5) { /* keyDown, autoKey */
        uint8_t c = (uint8_t)ev->message;
        if (ev->modifiers & 0x0100u) {
            if ((MenuKey(c) >> 16) == kFileMenu)
                g_quit = 1;
            HiliteMenu(0);
        } else if (g_have) {
            key(c);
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
void EnergyMain(void)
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

    g_have = en_power_open(&g_power);
    if (g_have)
        (void)read_times();
    make_menus();
    g_gd = DMGetFirstScreenDevice(1);

    static const Rect bounds = {kFirstTop, kFirstLeft, kFirstTop + kHeight, kFirstLeft + kWidth};
    g_window = NewCWindow(0, &bounds, kTitle, 1, 4 /* noGrowDocProc */, (WindowRef)(intptr_t)-1, 1, 0);
    if (!g_window)
        return;
    SetPort(g_window);
    face_back();
    if (g_have) {
        g_check[0] = NewControl(g_window, &kCheck[0], (const uint8_t *)"\x1D" "Separate time for the display", 1,
                                0, 0, 1, kCheckProc, 0);
        g_check[1] = NewControl(g_window, &kCheck[1], (const uint8_t *)"\x1F" "Separate time for the hard disk", 1,
                                0, 0, 1, kCheckProc, 0);
        if (!g_check[0] || !g_check[1])
            g_quit = 1;
        else
            set_checks();
    }
    redraw();
    uint32_t looked = TickCount(), screen = 0;
    while (!g_quit) {
        EventRecord ev;
        if (WaitNextEvent(0xFFFF, &ev, 30, 0))
            handle(&ev);
        uint32_t now = g_gd ? (uint32_t)(dbw_bits(g_gd) * 2 + dbw_is_on(g_gd)) : 0;
        if (screen && now != screen) /* another program changed the depth */
            redraw();
        screen = now;
        if (g_have && (uint32_t)(TickCount() - looked) >= kPollTicks) { /* or the times */
            looked = TickCount();
            if (read_times()) {
                set_checks();
                redraw();
            }
        }
    }
    DisposeWindow(g_window);
}
