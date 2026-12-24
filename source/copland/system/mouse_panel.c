/* ---------------------------------------------------------------------------------------------------
 * Mouse -- a control panel for the double-click time; mouse tracking is a greyed placeholder (the
 * CursorDevices library of D11E4 has placeholders only). The family of "Energy" (panel_kit.h).
 *
 * An ordinary program kept in "Control Panels": one movable window with a close box and its own event
 * loop (small_panel_program.h). The radio buttons are drawn here; no controls of the Control Manager and
 * no resources. A click sets DoubleTime at once; what is shown is read back.
 *
 * Preferences: "Mouse Preferences" (Preferences folder, plain text): "doubletime=" 60, 32 or 16 ticks,
 * written when the value is changed here.
 *
 * Keys: Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "mouse_panel_logic.h"

extern uint32_t LMGetDoubleTime(void);
extern void LMSetDoubleTime(uint32_t value);

#include "small_panel_program.h"
#include "mouse_panel_logic.h"

static const uint8_t kTitle[] = "\x05" "Mouse";
static const uint8_t kPrefsName[] = MP_PREFS_NAME;

static uint32_t sp_panel_state(void)
{
    return LMGetDoubleTime();
}

static void sp_panel_draw(void)
{
    mp_draw_window((int32_t)LMGetDoubleTime());
}

static void sp_panel_click(int h, int v)
{
    int i = sp_hit(kMpRadios, kMpSpeeds, h, v);
    if (i < 0 || !sp_track(&kMpRadios[i], (int32_t)LMGetDoubleTime() == kMpTicks[i]))
        return;
    if ((int32_t)LMGetDoubleTime() != kMpTicks[i]) {
        char buf[32];
        LMSetDoubleTime((uint32_t)kMpTicks[i]);
        sp_write_prefs(kPrefsName, buf, mp_prefs_format(buf, kMpTicks[i]));
    }
    SetPort(g_window);
    set_back(0xDD);
    mp_draw_radios((int32_t)LMGetDoubleTime());
}

void MousePanelMain(void)
{
    sp_run(kTitle, kMpHeight);
}
