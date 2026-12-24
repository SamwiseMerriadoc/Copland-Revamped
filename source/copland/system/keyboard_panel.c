/* ---------------------------------------------------------------------------------------------------
 * Keyboard -- a control panel that shows the keyboard layout, "U.S.", the only one the system has. The
 * choice of a layout, the key repeat rate and the delay until repeat are greyed placeholders. The family
 * of "Energy" (panel_kit.h).
 *
 * An ordinary program kept in "Control Panels": one movable window with a close box and its own event
 * loop (small_panel_program.h). Nothing is set and there are no preferences.
 *
 * Keys: Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "keyboard_panel_logic.h"

#include "small_panel_program.h"
#include "keyboard_panel_logic.h"

static const uint8_t kTitle[] = "\x08" "Keyboard";

static uint32_t sp_panel_state(void)
{
    return 0;
}

static void sp_panel_draw(void)
{
    kb_draw_window();
}

static void sp_panel_click(int h, int v)
{
    (void)kb_hit(h, v); /* nothing answers */
}

void KeyboardPanelMain(void)
{
    sp_run(kTitle, kKbHeight);
}
