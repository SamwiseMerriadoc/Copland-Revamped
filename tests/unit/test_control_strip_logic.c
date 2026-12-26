/* What the menu bar clock and the Control Strip decide apart from the Toolbox: the preferences files, the
 * clock's text, the positions, hit testing and the module files. Asset-free. */
#include <stdio.h>
#include <string.h>

#include "../../source/copland/system/control_strip_clock.h"

static int g_fails;
#define CHECK(c)                                                     \
    do {                                                             \
        if (!(c)) {                                                  \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c);       \
            g_fails++;                                               \
        }                                                            \
    } while (0)

static int text_is(const uint8_t *p, const char *want)
{
    return p[0] == strlen(want) && memcmp(p + 1, want, p[0]) == 0;
}

static void prefs(void)
{
    CsPrefs p, q;
    char buf[kCsPrefsBytes];
    int n;
    cs_prefs_parse("", 0, &p);
    CHECK(!p.visible && !p.collapsed && p.font == 3 && p.size == 9 && !p.hotkeyon && !p.load68k);
    {
        static const char t[] = "visible=1\rsize=12\nfont=20003\nload68k=2\nbogus=1\n";
        cs_prefs_parse(t, (int)strlen(t), &p);
        CHECK(p.visible == 1 && p.size == 12 && p.font == 20003 && p.load68k == 0);
    }
    {
        static const char t[] = "visible=1"; /* no line end: cut */
        cs_prefs_parse(t, (int)strlen(t), &p);
        CHECK(!p.visible);
    }
    cs_prefs_default(&p);
    p.visible = 1;
    p.hotmod = 6912;
    p.hotcode = 127;
    p.font = 32767;
    n = cs_prefs_format(&p, buf);
    CHECK(n > 0 && n <= kCsPrefsBytes);
    cs_prefs_parse(buf, n, &q);
    CHECK(memcmp(&p, &q, sizeof p) == 0);
}

static void clock_text(void)
{
    CsClockPrefs p;
    uint8_t t[24];
    cs_clock_parse("", 0, &p);
    CHECK(p.clock == 1 && !p.seconds && !p.weekday && !p.h24 && !p.flash);
    cs_clock_text(0, &p, 1, t); /* 1904-01-01 00:00 */
    CHECK(text_is(t, "12:00 AM"));
    cs_clock_text(12u * 3600u, &p, 1, t);
    CHECK(text_is(t, "12:00 PM"));
    cs_clock_text(15u * 3600u + 7u * 60u + 5u, &p, 1, t);
    CHECK(text_is(t, "3:07 PM"));
    p.h24 = 1;
    p.seconds = 1;
    p.weekday = 1;
    cs_clock_text(3u * 3600u + 7u * 60u + 5u, &p, 1, t);
    CHECK(text_is(t, "Fri 03:07:05"));
    cs_clock_text(86400u * 3u, &p, 0, t); /* Monday 4 January 1904; the colons blink */
    CHECK(text_is(t, "Mon 00 00 00"));
    p.h24 = 0;
    cs_clock_text(0xFFFFFFFFu, &p, 1, t);
    CHECK(t[0] <= 20);
    {
        static const char set[] = "clock=0\nflash=1\nh24=1\nseconds=1\nweekday=1\n";
        cs_clock_parse(set, (int)strlen(set), &p);
        CHECK(!p.clock && p.flash && p.h24 && p.seconds && p.weekday);
    }
}

static void positions(void)
{
    CsRect screen = {0, 0, 480, 640}, r;
    int w[3] = {36, 0, 30};
    CHECK(cs_clock_rect(&screen, 20, 60, 562, &r));
    CHECK(r.right == 562 && r.left == r.right - 68 && r.top == 1 && r.bottom == 18);
    CHECK(!cs_clock_rect(&screen, 0, 60, 562, &r)); /* the bar is hidden */
    CHECK(!cs_clock_rect(&screen, 20, 500, 562, &r));
    cs_strip_rect(&screen, w, 3, 0, &r);
    CHECK(r.left == 1 && r.bottom == 479 && r.top == 479 - 22 && r.right - r.left == 16 + 37 + 31);
    cs_strip_rect(&screen, w, 3, 1, &r);
    CHECK(r.right - r.left == kCsTabWide);
    cs_module_rect(w, 2, &r);
    CHECK(r.left == 37 && r.right == 67);
    CHECK(cs_strip_hit(w, 3, 84, 0) == 0);
    CHECK(cs_strip_hit(w, 3, 84, 36) == -1); /* the separating line */
    CHECK(cs_strip_hit(w, 3, 84, 37) == 2);
    CHECK(cs_strip_hit(w, 3, 84, 68) == 3);
    CHECK(cs_strip_hit(w, 3, 84, 83) == 3);
    CHECK(cs_strip_hit(w, 3, 84, 84) == -1);
    CHECK(cs_strip_hit(w, 0, 16, 3) == 0); /* collapsed: the tab alone */
    CHECK(cs_module_width(-1) == 0 && cs_module_width(1000) == kCsMaxModuleWide);
}

/* The helper's click: the point is on the strip or it is not (no FindWindow in a background-only program). */
static void strip_click(void)
{
    CsRect r = {457, 1, 479, 85};
    CHECK(cs_in_rect(&r, 468, 50) && cs_in_rect(&r, 457, 1) && cs_in_rect(&r, 478, 84));
    CHECK(!cs_in_rect(&r, 456, 50) && !cs_in_rect(&r, 479, 50) && !cs_in_rect(&r, 468, 0) &&
          !cs_in_rect(&r, 468, 85));
}

static void modules(void)
{
    static const uint8_t pef[8] = {'J', 'o', 'y', '!', 'p', 'e', 'f', 'f'};
    CHECK(cs_name_before((const uint8_t *)"\x05" "alpha", (const uint8_t *)"\x04" "Beta"));
    CHECK(!cs_name_before((const uint8_t *)"\x04" "Beta", (const uint8_t *)"\x04" "beta"));
    CHECK(cs_name_before((const uint8_t *)"\x02" "ab", (const uint8_t *)"\x03" "abc"));
    CHECK(cs_module_kind(pef, 8, 0) == 1);
    CHECK(cs_module_kind(pef, 0, 0) == 0); /* a 68K module: only when asked for */
    CHECK(cs_module_kind(pef, 0, 1) == 2);
    CHECK(cs_module_kind((const uint8_t *)"abcdefgh", 8, 1) == 0);
}

static void lists(void)
{
    static const uint8_t list[] = {0, 2, 2, 'h', 'i', 3, 'y', 'o', 'u'};
    uint8_t out[256];
    cs_list_string(list, sizeof list, 1, out);
    CHECK(text_is(out, "hi"));
    cs_list_string(list, sizeof list, 2, out);
    CHECK(text_is(out, "you"));
    cs_list_string(list, sizeof list, 3, out);
    CHECK(out[0] == 0);
    cs_list_string(list, 7, 2, out); /* cut short */
    CHECK(out[0] == 0);
    CHECK(cs_bar_width(0) == 0 && cs_bar_width(7) == 20);
}

static void popup(void)
{
    CsRect screen = {0, 0, 480, 640}, r;
    CsTrack t = {0, 0, 0, 0, 0};
    CHECK(cs_popup_item_high(&screen, 8) == 16);
    CHECK(cs_popup_item_high(&screen, 33) == 14);
    cs_popup_rect(&screen, 457, 32, 40, 8, 16, &r); /* above the module */
    CHECK(r.bottom == 457 && r.top == 457 - 130 && r.left == 32 && r.right == 72);
    cs_popup_rect(&screen, 457, 630, 40, 33, 14, &r); /* too high and too far right */
    CHECK(r.top == 1 && r.bottom == 1 + 33 * 14 + 2 && r.bottom <= 479 && r.right == 639);
    CHECK(cs_popup_item(40, 8, 16, 1, 0) == 1 && cs_popup_item(40, 8, 16, 128, 39) == 8);
    CHECK(cs_popup_item(40, 8, 16, 0, 5) == 0 && cs_popup_item(40, 8, 16, 129, 5) == 0);
    CHECK(cs_popup_item(40, 8, 16, 20, 40) == 0 && cs_popup_item(40, 8, 16, 20, -1) == 0);

    CHECK(cs_track_step(&t, 1, 0) == -1); /* held, dragged, released over an item */
    CHECK(cs_track_step(&t, 1, 3) == -1);
    CHECK(cs_track_step(&t, 0, 3) == 3);
    t.phase = t.seen_down = 0;
    CHECK(cs_track_step(&t, 0, 3) == -1); /* over before it was seen: stays open, chooses nothing */
    CHECK(cs_track_step(&t, 0, 3) == -1);
    CHECK(cs_track_step(&t, 1, 2) == -1);
    CHECK(cs_track_step(&t, 0, 2) == 2);
    t.phase = t.seen_down = 0;
    CHECK(cs_track_step(&t, 1, 0) == -1); /* released on the module: open, then a click outside */
    CHECK(cs_track_step(&t, 0, 0) == -1);
    CHECK(cs_track_step(&t, 1, 0) == -1);
    CHECK(cs_track_step(&t, 0, 0) == 0);
}

/* A made-up screen with a menu bar: what a program's DrawMenuBar leaves, and what the clock draws. */
static uint32_t g_screen[20][640];
static CsRect g_window;
static int g_window_shown, g_draws, g_time;
/* g_screen is what is seen; g_under the front program's menu bar; g_above: the clock's layer is in front
 * of that bar's layer. */
static uint32_t g_under[20][640];
static int g_above;

static int clock_on_top(int v, int h)
{
    return g_window_shown && g_above && h >= g_window.left && h < g_window.right && v >= g_window.top &&
           v < g_window.bottom;
}

static uint32_t fake_pixel(void *ctx, int v, int h)
{
    (void)ctx;
    return g_screen[v][h];
}

static void fake_fill(const CsRect *r, uint32_t c)
{
    for (int v = r->top; v < r->bottom; v++)
        for (int h = r->left; h < r->right; h++)
            g_screen[v][h] = c;
}

/* What a title is made of: letters, so most of its columns are the bar's colour in some row. */
static int ink_at(int v, int h)
{
    return (h + v) % 3 == 0;
}

/* titles: left, right pairs, ended by 0. The front program paints its whole bar; what is under the
 * clock's window is seen only where the window is not in front. */
static void menu_bar(const int *titles)
{
    for (int v = 0; v < 20; v++)
        for (int h = 0; h < 640; h++)
            g_under[v][h] = 0xDDDDDD;
    for (; titles[0]; titles += 2) {
        for (int v = 5; v < 15; v++)
            for (int h = titles[0]; h < titles[1]; h++)
                if (ink_at(v, h))
                    g_under[v][h] = 0x000001;
    }
    for (int v = 0; v < 20; v++)
        for (int h = 0; h < 640; h++)
            if (!clock_on_top(v, h))
                g_screen[v][h] = g_under[v][h];
}

/* A program started after the helper: its menu layer is made in front of the clock's. */
static void new_program(const int *titles)
{
    g_above = 0;
    menu_bar(titles);
}

static int title_whole(int left, int right)
{
    for (int v = 5; v < 15; v++)
        for (int h = left; h < right; h++)
            if (g_screen[v][h] != (ink_at(v, h) ? 0x000001u : 0xDDDDDDu))
                return 0;
    return 1;
}

static void fake_show(void *ctx, const CsRect *r)
{
    (void)ctx;
    g_window = *r;
    g_window_shown = 1;
    g_above = 1;
    fake_fill(r, 0xFFFFFF); /* a window that comes to the front is painted */
}

static void fake_hide(void *ctx)
{
    (void)ctx;
    g_window_shown = 0;
    for (int v = g_window.top; v < g_window.bottom; v++) /* the bar under it is drawn again */
        for (int h = g_window.left; h < g_window.right; h++)
            g_screen[v][h] = g_under[v][h];
}

static void fake_draw(void *ctx, const CsRect *r, uint32_t bg)
{
    (void)ctx;
    g_draws++;
    if (!g_window_shown || !g_above)
        return; /* drawn into a covered window: nothing reaches the screen */
    fake_fill(r, bg);
    for (int h = r->left + 4; h < r->right - 4; h += 3) { /* the text: it depends on the time */
        CsRect stroke = {(int16_t)(5 + (h + g_time) % 3), (int16_t)h, 14, (int16_t)(h + 2)};
        fake_fill(&stroke, 0);
    }
}

static void fake_erase(void *ctx, const CsRect *r, uint32_t bg)
{
    (void)ctx;
    if (g_window_shown && g_above)
        fake_fill(r, bg);
}

static void bar_clock(void)
{
    static const CsClockOps o = {fake_pixel, fake_show, fake_hide, fake_draw, fake_erase, 0};
    static const CsRect screen = {0, 0, 480, 640};
    /* as in the captured pictures: the Finder with the keyboard menu, Help and the application menu */
    static const int finder[] = {16, 30, 42, 66, 77, 101, 112, 140, 155, 225, 550, 564, 570, 597, 612, 624, 0};
    static const int panel[] = {16, 30, 42, 66, 77, 101, 570, 584, 598, 625, 0}; /* another program in front */
    static const int full[] = {16, 30, 40, 200, 210, 330, 340, 470, 480, 544, 550, 564, 570, 597, 612, 624, 0};
    CsBarClock c;
    int draws;
    memset(&c, 0, sizeof c);
    c.pending = -1;
#define LOOK() cs_bar_clock_step(&c, &o, &screen, 20, 70, 0)
    menu_bar(finder);
    LOOK();
    CHECK(!c.shown); /* one look is not enough: the bar may be half drawn */
    LOOK();
    CHECK(c.shown && g_window_shown && c.rect.right == 550 - kCsBarGap && c.rect.left == c.rect.right - 78);
    CHECK(title_whole(550, 564) && title_whole(570, 597) && title_whole(612, 624)); /* the flag stays */
    draws = g_draws;
    LOOK();
    LOOK();
    CHECK(g_draws == draws); /* nothing changed: nothing drawn */
    for (int h = c.rect.left; h < c.rect.left + 16; h++) /* the pointer over part of the clock */
        g_screen[9][h] = 0xFF0000;
    LOOK();
    LOOK();
    CHECK(c.shown && g_draws == draws);
    menu_bar(finder); /* the same program draws its bar again: the clock is in front of it */
    LOOK();
    LOOK();
    CHECK(c.shown && g_draws == draws);
    /* A program started after the helper comes to the front, its flag further right. Its bar is over
     * the clock: the clock is placed again and brought in front of that bar. */
    cs_bar_clock_front_changed(&c, &o);
    CHECK(!c.shown && !g_window_shown && title_whole(550, 564));
    new_program(panel);
    for (int i = 0; i < kCsBarSettle + 2; i++)
        LOOK();
    CHECK(c.shown && g_above && c.rect.right == 570 - kCsBarGap && g_window.right == c.rect.right);
    CHECK(cs_witness_intact(&o, &c.witness) && title_whole(570, 584) && title_whole(598, 625));
    /* Its bar comes up only after the clock was placed, or it is made anew: covered without a notice,
     * and the free place is the one the clock already has. */
    new_program(panel);
    CHECK(!cs_witness_intact(&o, &c.witness));
    LOOK();
    LOOK();
    CHECK(c.shown && g_above && cs_witness_intact(&o, &c.witness));
    /* Back to the Finder, whose layer is older: the clock is in front of its bar and, where it stands,
     * would cover its flag. It is taken out first. */
    cs_bar_clock_front_changed(&c, &o);
    menu_bar(finder);
    CHECK(title_whole(550, 564));
    draws = g_draws;
    for (int i = 0; i < kCsBarSettle + 1; i++)
        LOOK();
    CHECK(!c.shown && g_draws == draws);
    LOOK();
    CHECK(c.shown && c.rect.right == 550 - kCsBarGap && title_whole(550, 564) && title_whole(612, 624));
    cs_bar_clock_front_changed(&c, &o);
    menu_bar(full); /* no room left: hidden, nothing painted on the bar */
    draws = g_draws;
    for (int i = 0; i < kCsBarSettle + 3; i++)
        LOOK();
    CHECK(!c.shown && !g_window_shown && g_draws == draws && title_whole(480, 544) && title_whole(550, 564));
    menu_bar(finder); /* room again */
    LOOK();
    LOOK();
    CHECK(c.shown && c.rect.right == 550 - kCsBarGap);
    g_time++; /* the minute changes */
    draws = g_draws;
    cs_bar_clock_step(&c, &o, &screen, 20, 70, 1);
    CHECK(g_draws == draws + 1 && cs_witness_intact(&o, &c.witness));
    cs_bar_clock_remove(&c, &o); /* turned off: its text does not stay in the bar */
    CHECK(!c.shown && !g_window_shown && g_screen[9][c.rect.left + 4] == 0xDDDDDD);
#undef LOOK
}

/* A click the loop never saw down (the 7100 with the Finder in front). */
static void missed_click(void)
{
    CsTrack t = {0, 0, 0, 0, 100};
    CHECK(cs_track_poll(&t, 0, 100, 0) == -1); /* the menu is open after a short click */
    CHECK(cs_track_poll(&t, 0, 100, 0) == -1);
    CHECK(cs_track_poll(&t, 0, 130, 0) == 0); /* down and up beside it between two looks */
    {
        CsTrack held = {0, 0, 1, 0, 100}; /* opened with the button held: its release is not a click */
        CHECK(cs_track_poll(&held, 0, 110, 0) == -1 && cs_track_poll(&held, 0, 110, 0) == -1);
    }
    {
        CsTrack item = {0, 0, 0, 0, 100}; /* over an item only the mouse-down event counts */
        CHECK(cs_track_poll(&item, 0, 100, 3) == -1 && cs_track_poll(&item, 0, 130, 3) == -1);
    }
    {
        CsTrack runs = {0, 0, 0, 0, 100}; /* a value that keeps moving is not a button event's time */
        for (uint32_t k = 101; k < 140; k++)
            CHECK(cs_track_poll(&runs, 0, k, 0) == -1);
    }
}

int main(void)
{
    prefs();
    clock_text();
    positions();
    modules();
    lists();
    popup();
    strip_click();
    bar_clock();
    missed_click();
    printf(g_fails ? "%d failures\n" : "all checks passed\n", g_fails);
    return g_fails != 0;
}
