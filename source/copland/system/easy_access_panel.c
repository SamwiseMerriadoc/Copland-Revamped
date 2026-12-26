/* ---------------------------------------------------------------------------------------------------
 * Easy Access -- a control panel for Mouse Keys, Slow Keys and Sticky Keys, which the project's
 * InputDevices library carries out. The two sounds are greyed placeholders. The family of "Energy"
 * (panel_kit.h).
 *
 * An ordinary program kept in "Control Panels": one movable window with a close box and its own event
 * loop (small_panel_program.h). A click sets the value at once; what is shown is read back.
 *
 * Preferences: "Easy Access Preferences" (Preferences folder, plain text, input_prefs.h), written when a
 * value is changed here.
 *
 * Keys: Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "easy_access_panel_logic.h"

extern int32_t InputDevGetSettings(InputSettings *out);     /* our InputDevices library */
extern int32_t InputDevSetSettings(const InputSettings *in);

#include "small_panel_program.h"
#include "easy_access_panel_logic.h"

static const uint8_t kTitle[] = "\x0B" "Easy Access";
static const uint8_t kPrefsName[] = IP_EASY_PREFS_NAME;
static InputSettings g_set;

static void read_settings(void)
{
    if (InputDevGetSettings(&g_set) != 0)
        is_defaults(&g_set);
}

static uint32_t sp_panel_state(void)
{
    read_settings();
    return g_set.generation;
}

static void sp_panel_draw(void)
{
    ea_draw_window(&g_set);
}

/* Sets what is in g_set, keeps it in the preferences and shows what is set now. */
static void store(void)
{
    char buf[kIpEasyPrefsBytes];
    if (InputDevSetSettings(&g_set) == 0)
        sp_write_prefs(kPrefsName, buf, ip_format_easy(buf, &g_set));
    read_settings();
    SetPort(g_window);
    face_back();
    ea_draw_values(&g_set);
}

static void sp_panel_click(int h, int v)
{
    int i = ea_hit(h, v);
    if (i < 0)
        return;
    read_settings();
    if (i < kEaRadios) {
        if (sp_track(&kEaButtons[i], ea_radio_on(&g_set, i)) && ea_click(&g_set, i))
            store();
    } else if (i == kEaShortcut) {
        while (StillDown()) {
        }
        Point p;
        GetMouse(&p);
        if (ea_hit(p.h, p.v) == kEaShortcut && ea_click(&g_set, i))
            store();
    } else {
        int slider = i - kEaMkDelaySlider, stop = ea_stop_at(h);
        ea_slider(kEaSliderMid[slider], stop);
        while (StillDown()) {
            Point p;
            GetMouse(&p);
            if (ea_stop_at(p.h) != stop) {
                stop = ea_stop_at(p.h);
                ea_slider(kEaSliderMid[slider], stop);
            }
        }
        *ea_value(&g_set, slider) = ea_stops(slider)[stop];
        store();
    }
}

void EasyAccessPanelMain(void)
{
    read_settings();
    sp_run(kTitle, kEaHeight);
}
