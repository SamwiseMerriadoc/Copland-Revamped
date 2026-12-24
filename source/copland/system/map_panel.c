/* ---------------------------------------------------------------------------------------------------
 * Map -- a control panel that shows the machine's location on a map of the world and sets it by a click.
 * The city list is a greyed placeholder. The family of "Energy" (panel_kit.h).
 *
 * An ordinary program kept in "Control Panels": one movable window with a close box and its own event
 * loop (small_panel_program.h). The map and the button are drawn here; no controls of the Control Manager
 * and no resources of its own. The coastlines are compiled in (map_coast_data.h, Natural Earth).
 *
 * The location is read and written with ReadLocation and WriteLocation. A click in the map only moves the
 * marker; "Set" writes it, with the time zone of its longitude and the daylight-saving byte as it was,
 * and reads it back: if the system then holds something else, it beeps.
 *
 * Keys: Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "map_panel_logic.h"

extern void SysBeep(int16_t duration);
extern void ReadLocation(MapLocation *location);
extern void WriteLocation(const MapLocation *location);

_Static_assert(sizeof(MapLocation) == 12, "MachineLocation");

#define SP_PANEL_REFRESH
#include "small_panel_program.h"

static void map_paint(int ink)
{
    if (g_mono) { /* black lines on white */
        grey(ink == kMapSeaInk || ink == kMapEdgeInk ? 0xFF : 0);
    } else if (ink == kMapEdgeInk) {
        fore(255, 255, 255);
    } else if (ink == kMapSeaInk) {
        fore(204, 221, 238);
    } else if (ink == kMapLineInk) {
        fore(34, 51, 85);
    } else {
        fore(204, 0, 0);
    }
}

static void map_fill(int top, int left, int bottom, int right)
{
    box(top, left, bottom, right);
}

static void map_line(int h0, int v0, int h1, int v1)
{
    MoveTo((int16_t)h0, (int16_t)v0);
    LineTo((int16_t)h1, (int16_t)v1);
}

#include "map_panel_logic.h"

static const uint8_t kTitle[] = "\x03" "Map";

static MapState g_map;

static int sp_panel_refresh(void)
{
    MapLocation l = {0, 0, 0};
    ReadLocation(&l);
    return map_loaded(&g_map, &l);
}

static uint32_t sp_panel_state(void)
{
    return 0; /* read on activate and update */
}

static void sp_panel_draw(void)
{
    map_draw_window(&g_map);
}

static void set_location(void)
{
    MapLocation wrote = map_to_write(&g_map), read = {0, 0, 0};
    WriteLocation(&wrote);
    ReadLocation(&read);
    int kept = map_written(&g_map, &wrote, &read);
    redraw(kMapHeight);
    if (!kept)
        SysBeep(1);
}

/* Follows the mouse on "Set" until it goes up; 1 if it went up on it. */
static int track_set(void)
{
    Point p;
    int inside = 1;
    map_draw_set(1, 1);
    while (StillDown()) {
        GetMouse(&p);
        int now = map_on_set(p.h, p.v);
        if (now != inside) {
            inside = now;
            map_draw_set(1, inside);
        }
    }
    map_draw_set(1, 0);
    return inside;
}

static void sp_panel_click(int h, int v)
{
    if (map_choose(&g_map, h, v)) {
        map_draw_map(&g_map);
        set_back(0xDD);
        map_draw_fields(&g_map);
    } else if (map_on_set(h, v) && map_can_set(&g_map) && track_set()) {
        set_location();
    }
}

void MapPanelMain(void)
{
    sp_run(kTitle, kMapHeight);
}
