/* ---------------------------------------------------------------------------------------------------
 * General Controls -- a control panel for the insertion point's blink time. Menu Blinking, Shut Down
 * Warning, Folder Protection and Documents are greyed placeholders (no system support yet; a menu blink
 * count set by one program does not reach the others).
 * The family of "Energy" (panel_kit.h).
 *
 * An ordinary program kept in "Control Panels": one movable window with a close box and its own event
 * loop (small_panel_program.h). The radio buttons and check boxes are drawn here; no controls of the
 * Control Manager and no resources. A click sets CaretTime at once; what is shown is read back.
 *
 * Preferences: "General Controls Preferences" (Preferences folder, plain text): "caret=" 60, 32 or 16
 * ticks, written when the value is changed here.
 *
 * Keys: Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "general_controls_logic.h"

extern uint32_t LMGetCaretTime(void);
extern void LMSetCaretTime(uint32_t value);

#include "small_panel_program.h"
#include "general_controls_logic.h"

static const uint8_t kTitle[] = "\x10" "General Controls";
static const uint8_t kPrefsName[] = GC_PREFS_NAME;

static uint32_t sp_panel_state(void)
{
    return LMGetCaretTime();
}

static void sp_panel_draw(void)
{
    gc_draw_window((int32_t)LMGetCaretTime());
}

static void sp_panel_click(int h, int v)
{
    int i = sp_hit(kGcCaretRadios, kGcCarets, h, v);
    if (i < 0 || !sp_track(&kGcCaretRadios[i], (int32_t)LMGetCaretTime() == kGcCaretTicks[i]))
        return;
    if ((int32_t)LMGetCaretTime() != kGcCaretTicks[i]) {
        char buf[32];
        LMSetCaretTime((uint32_t)kGcCaretTicks[i]);
        sp_write_prefs(kPrefsName, buf, gc_prefs_format(buf, kGcCaretTicks[i]));
    }
    SetPort(g_window);
    set_back(0xDD);
    gc_draw_radios((int32_t)LMGetCaretTime());
}

void GeneralControlsMain(void)
{
    sp_run(kTitle, kGcHeight);
}
