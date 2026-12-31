/* ---------------------------------------------------------------------------------------------------
 * Date & Time -- a control panel that shows and sets the clock and turns the menu bar clock on and off
 * (menu_clock.h; greyed where the program that draws it is not there), and the time zone and daylight
 * saving (time_zone.h: the machine location record, which "Map" writes too). The network time server
 * and the formats are greyed placeholders. The family of "Energy" (panel_kit.h).
 *
 * An ordinary program kept in "Control Panels": one movable window with a close box and its own event
 * loop (small_panel_program.h). The fields and arrows are drawn here; no controls of the Control Manager
 * and no resources. The clock is the setting of the time. A click on a number selects it; an arrow of
 * its group changes it by one and sets the clock at once, again and again while held. The zone's arrows
 * move it by half an hour and do not move the clock. A failure beeps.
 *
 * Keys: Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#define TIME_ZONE_SYSTEM
#include "date_time_panel_logic.h"

extern void GetDateTime(uint32_t *seconds);
extern OSErr SetDateTime(uint32_t seconds);
extern void SysBeep(int16_t duration);

#define SP_PANEL_TICK
#define SP_PANEL_REFRESH
#define SP_OWN_ICON
#include "small_panel_program.h"
#include "date_time_panel_logic.h"
#include "menu_clock.h"

static const uint8_t kTitle[] = "\x0B" "Date & Time";

static uint32_t g_shown; /* the seconds the fields were last drawn with */
static int g_clock = -1; /* the menu bar clock's box, as last read */
static int g_date = kDtMonth, g_time = kDtHour; /* the selected field of each group */
static uint32_t g_zone; /* the machine location's third word, as last read */

static uint32_t sp_panel_state(void)
{
    return 0; /* the fields are drawn by sp_panel_tick, not the whole window */
}

static void read_clock(DtTime *t)
{
    GetDateTime(&g_shown);
    dt_from_seconds(g_shown, t);
}

static void sp_panel_draw(void)
{
    DtTime t;
    read_clock(&t);
    dt_draw_window(&t, g_date, g_time, g_clock, g_zone);
}

static void draw_fields(void)
{
    DtTime t;
    SetPort(g_window);
    small_font(0);
    face_back();
    read_clock(&t);
    dt_draw_fields(&t, g_date, g_time);
}

static void sp_panel_tick(void)
{
    uint32_t now;
    GetDateTime(&now);
    if (now != g_shown)
        draw_fields();
}

static void step(int field, int delta)
{
    uint32_t now, next;
    GetDateTime(&now);
    if (!dt_step_seconds(now, field, delta, &next) || SetDateTime(next) != noErr)
        SysBeep(1);
    draw_fields();
}

/* The zone's words and box drawn anew from the value read back. */
static void draw_zone(void)
{
    g_zone = tz_read().delta;
    SetPort(g_window);
    small_font(0);
    face_back();
    dt_draw_offset(g_zone);
    dt_draw_check(&kDtDaylight, tz_daylight(g_zone), 0);
}

static void step_zone(int delta)
{
    if (!tz_set_offset(tz_step(tz_offset(tz_read().delta), delta)))
        SysBeep(1);
    draw_zone();
}

/* An arrow, until the mouse goes up: a step at once, then steps while the mouse stays on it. */
static void hold_arrow(int hit)
{
    int delta = (hit - kDtDateUp) % 2 ? -1 : 1;
    int zone = hit >= kDtZoneUp;
    int field = hit >= kDtTimeUp ? g_time : g_date;
    int left = zone ? kDtZoneArrowLeft : kDtArrowLeft;
    int mid = zone ? kDtZoneMid : field < kDtHour ? kDtDateMid : kDtTimeMid;
    int inside = 1;
    uint32_t next = 0;
    sp_arrows(left, mid, 0, delta);
    do {
        Point p;
        GetMouse(&p);
        int now = !next || dt_hit(p.h, p.v) == hit;
        if (now != inside) {
            inside = now;
            sp_arrows(left, mid, 0, inside ? delta : 0);
        }
        if (inside && (!next || (int32_t)(TickCount() - next) >= 0)) {
            if (zone)
                step_zone(delta);
            else
                step(field, delta);
            next = TickCount() + (next ? kDtRepeatEvery : kDtRepeatDelay);
        }
    } while (StillDown());
    sp_arrows(left, mid, 0, 0);
}

static int sp_panel_refresh(void)
{
    int clock = mc_state();
    uint32_t zone = tz_read().delta;
    int changed = clock != g_clock || zone != g_zone;
    g_clock = clock;
    g_zone = zone;
    return changed;
}

/* Follows the mouse on a check box until it goes up; 1 if it went up on it. */
static int track_check(const SpControl *c, int on)
{
    Point p;
    int inside = 1;
    dt_draw_check(c, on, 1);
    while (StillDown()) {
        GetMouse(&p);
        int now = sp_hit(c, 1, p.h, p.v) == 0;
        if (now != inside) {
            inside = now;
            dt_draw_check(c, on, inside);
        }
    }
    dt_draw_check(c, on, 0);
    return inside;
}

static void sp_panel_click(int h, int v)
{
    if (dt_hit_clock(h, v, g_clock) == 0) {
        if (track_check(&kDtShowClock, g_clock)) {
            mc_set(!g_clock);
            (void)sp_panel_refresh();
            SetPort(g_window);
            dt_draw_clock(g_clock, 0);
        }
        return;
    }
    if (sp_hit(&kDtDaylight, 1, h, v) == 0) {
        if (track_check(&kDtDaylight, tz_daylight(g_zone))) {
            if (!tz_set_daylight(!tz_daylight(g_zone)))
                SysBeep(1);
            draw_zone();
        }
        return;
    }
    int hit = dt_hit(h, v);
    if (hit < 0)
        return;
    if (hit >= kDtFields) {
        hold_arrow(hit);
        return;
    }
    if (hit < kDtHour)
        g_date = hit;
    else
        g_time = hit;
    draw_fields();
}

void DateTimePanelMain(void)
{
    sp_run(kTitle, kDtHeight);
}
