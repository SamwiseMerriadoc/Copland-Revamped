/* ---------------------------------------------------------------------------------------------------
 * Keyboard -- a control panel that shows the keyboard layout, "U.S.", the only one the system has, and
 * sets the key repeat rate and the delay until repeat (key_repeat.h; greyed and named where the
 * InputDevices library cannot set them). The choice of a layout is a greyed placeholder. The family of
 * "Energy" (panel_kit.h).
 *
 * An ordinary program kept in "Control Panels": one movable window with a close box and its own event
 * loop (small_panel_program.h). "Keyboard Preferences" keeps the two choices for the next start.
 *
 * Keys: Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "keyboard_panel_logic.h"

#define SP_PANEL_REFRESH
#define SP_OWN_ICON
#include "small_panel_program.h"
#include "keyboard_panel_logic.h"
#include "key_repeat.h"

static const uint8_t kTitle[] = "\x08" "Keyboard";

extern void LMSetKeyThresh(int16_t ticks);
extern void LMSetKeyRepThresh(int16_t ticks);

static const uint8_t kPrefsName[] = IP_KEYBOARD_PREFS_NAME;
static const void *g_get_call, *g_set_call; /* the library's transition vectors */
static InputSettings g_keys;
static int g_live;

/* Call a CFM transition vector with one argument (the caller's TOC is kept at 20(r1)). */
static int32_t call_library(const void *tvector, uint32_t arg)
{
    register uint32_t r3 __asm__("r3") = arg;
    register const void *r12 __asm__("r12") = tvector;
    __asm__ volatile("stwu 1,-64(1)\n\t"
                     "stw 2,20(1)\n\t"
                     "lwz 0,0(12)\n\t"
                     "lwz 2,4(12)\n\t"
                     "mtctr 0\n\t"
                     "bctrl\n\t"
                     "lwz 2,20(1)\n\t"
                     "addi 1,1,64"
                     : "+r"(r3), "+r"(r12)
                     :
                     : "r0", "r4", "r5", "r6", "r7", "r8", "r9", "r10", "r11", "ctr", "lr",
                       "cr0", "cr1", "cr5", "cr6", "cr7", "xer", "memory");
    return (int32_t)r3;
}

static int kr_library_there(void)
{
    return g_set_call != 0; /* set last by find_library */
}

static int32_t kr_library_get(InputSettings *out)
{
    return call_library(g_get_call, (uint32_t)(uintptr_t)out);
}

static int32_t kr_library_set(const InputSettings *in)
{
    return call_library(g_set_call, (uint32_t)(uintptr_t)in);
}

static void find_library(void)
{
    static const uint8_t lib[] = "\x0C" "InputDevices";
    static const uint8_t get[] = "\x13" "InputDevGetSettings";
    static const uint8_t set[] = "\x13" "InputDevSetSettings";
    uint32_t conn = 0;
    void *main_addr = 0, *found = 0;
    uint8_t kind = 0, message[256];
    if (GetSharedLibrary(lib, FOURCC('p', 'w', 'p', 'c'), 1 /* load or use */, &conn, &main_addr, message) != noErr)
        return;
    if (FindSymbol(conn, get, &found, &kind) != noErr)
        return;
    g_get_call = found;
    if (FindSymbol(conn, set, &found, &kind) != noErr)
        return;
    g_set_call = found;
}

static int sp_panel_refresh(void)
{
    InputSettings now;
    static int looked;
    if (!looked) {
        looked = 1;
        find_library();
    }
    int live = kr_read(&now);
    int changed = live != g_live || (live && (kr_stop(&now, kKrRate) != kr_stop(&g_keys, kKrRate) ||
                                              kr_stop(&now, kKrDelay) != kr_stop(&g_keys, kKrDelay)));
    g_live = live;
    if (live)
        kr_copy(&g_keys, &now);
    return changed;
}

static uint32_t sp_panel_state(void)
{
    return 0;
}

static void sp_panel_draw(void)
{
    kb_draw_window(g_live ? kr_stop(&g_keys, kKrRate) : -1, g_live ? kr_stop(&g_keys, kKrDelay) : -1);
}

/* Keeps the choice, and gives the low-memory copy of the two numbers to those who read it there. */
static void keep(void)
{
    char buf[64];
    sp_write_prefs(kPrefsName, buf, kr_prefs(buf, &g_keys));
    if (g_keys.repeatDelay != 0 && g_keys.repeatRate != 0) {
        LMSetKeyThresh((int16_t)g_keys.repeatDelay);
        LMSetKeyRepThresh((int16_t)g_keys.repeatRate);
    }
}

/* The thumb follows the mouse; the setting is made when the button goes up. */
static void sp_panel_click(int h, int v)
{
    int slider = kb_hit(h, v, g_live);
    if (slider < 0)
        return;
    int mid = slider == kKrRate ? kKbRepeatMid : kKbDelayMid, stop = kb_stop_at(h);
    kb_thumb_draw(mid, stop);
    while (StillDown()) {
        Point p;
        GetMouse(&p);
        if (kb_stop_at(p.h) != stop) {
            stop = kb_stop_at(p.h);
            kb_thumb_draw(mid, stop);
        }
    }
    if (kr_set(&g_keys, slider, stop))
        keep();
    (void)sp_panel_refresh();
    SetPort(g_window);
    kb_thumb_draw(mid, kr_stop(&g_keys, slider));
}

void KeyboardPanelMain(void)
{
    sp_run(kTitle, kKbHeight);
}
