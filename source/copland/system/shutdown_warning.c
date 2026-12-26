/* ---------------------------------------------------------------------------------------------------
 * "Shut Down Warning": one window that says the last session did not end with Shut Down or Restart, and an
 * OK button. "Control Panels Startup" starts it, once after such a start, when the setting is on
 * (shutdown_state.h). The family of "Energy" (panel_kit.h, small_panel_program.h).
 *
 * Keys: Command-W and Command-Q close, as the close box and OK do.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "small_panel_program.h"

typedef struct {
    uint32_t hi, lo;
} ProcessSerialNumber;
extern OSErr GetCurrentProcess(ProcessSerialNumber *psn);
extern OSErr SetFrontProcess(const ProcessSerialNumber *psn);

enum { kWarnHeight = 112, kOkTop = 76, kOkLeft = 326, kOkBottom = 96, kOkRight = 396 };

static const uint8_t kTitle[] = "\x11" "Shut Down Warning";

static void draw_ok(int pressed)
{
    sp_set(pressed ? 0x44 : 0xFF);
    sp_box(kOkTop, kOkLeft, kOkBottom, kOkRight);
    sp_set(0);
    sp_round(kOkTop, kOkLeft, kOkBottom, kOkRight);
    sp_set(pressed ? 0xFF : 0);
    sp_text((kOkLeft + kOkRight) / 2, kOkTop + 14, "OK", 1);
}

static int on_ok(int h, int v)
{
    return h >= kOkLeft && h < kOkRight && v >= kOkTop && v < kOkBottom;
}

static uint32_t sp_panel_state(void)
{
    return 0;
}

static void sp_panel_draw(void)
{
    sp_face_ink();
    sp_text(24, 32, "Your computer was not shut down properly.", 0);
    sp_text(24, 52, "To turn it off, use Shut Down in the Finder.", 0);
    draw_ok(0);
}

static void sp_panel_click(int h, int v)
{
    Point p;
    int inside = 1;
    if (!on_ok(h, v))
        return;
    draw_ok(1);
    while (StillDown()) {
        GetMouse(&p);
        int now = on_ok(p.h, p.v);
        if (now != inside) {
            inside = now;
            draw_ok(inside);
        }
    }
    draw_ok(0);
    if (inside)
        g_quit = 1;
}

void ShutdownWarningMain(void)
{
    ProcessSerialNumber psn;
    if (GetCurrentProcess(&psn) == noErr) /* started by a background program: come to the front */
        (void)SetFrontProcess(&psn);
    sp_run(kTitle, kWarnHeight);
}
