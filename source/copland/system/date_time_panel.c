/* ---------------------------------------------------------------------------------------------------
 * Date & Time -- a control panel that shows and sets the clock. Time zones, the menu bar clock, the
 * network time server and the formats are greyed placeholders. The family of "Energy" (panel_kit.h).
 *
 * An ordinary program kept in "Control Panels": one movable window with a close box and its own event
 * loop (small_panel_program.h). The fields and arrows are drawn here; no controls of the Control Manager,
 * no resources and no preferences: the clock is the setting. A click on a number selects it; an arrow of
 * its group changes it by one and sets the clock at once, again and again while held. A failure beeps.
 *
 * Keys: Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "date_time_panel_logic.h"

extern void GetDateTime(uint32_t *seconds);
extern OSErr SetDateTime(uint32_t seconds);
extern void SysBeep(int16_t duration);

#define SP_PANEL_TICK
#include "small_panel_program.h"
#include "date_time_panel_logic.h"

static const uint8_t kTitle[] = "\x0B" "Date & Time";

static uint32_t g_shown; /* the seconds the fields were last drawn with */
static int g_date = kDtMonth, g_time = kDtHour; /* the selected field of each group */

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
    dt_draw_window(&t, g_date, g_time);
}

static void draw_fields(void)
{
    DtTime t;
    SetPort(g_window);
    small_font(0);
    set_back(0xDD);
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

/* An arrow, until the mouse goes up: a step at once, then steps while the mouse stays on it. */
static void hold_arrow(int hit)
{
    int delta = hit == kDtDateUp || hit == kDtTimeUp ? 1 : -1;
    int field = hit == kDtDateUp || hit == kDtDateDown ? g_date : g_time;
    int mid = field < kDtHour ? kDtDateMid : kDtTimeMid;
    int inside = 1;
    sp_arrows(kDtArrowLeft, mid, 0, delta);
    step(field, delta);
    uint32_t next = TickCount() + kDtRepeatDelay;
    while (StillDown()) {
        Point p;
        GetMouse(&p);
        int now = dt_hit(p.h, p.v) == hit;
        if (now != inside) {
            inside = now;
            sp_arrows(kDtArrowLeft, mid, 0, inside ? delta : 0);
        }
        if (inside && (int32_t)(TickCount() - next) >= 0) {
            step(field, delta);
            next = TickCount() + kDtRepeatEvery;
        }
    }
    sp_arrows(kDtArrowLeft, mid, 0, 0);
}

static void sp_panel_click(int h, int v)
{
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
