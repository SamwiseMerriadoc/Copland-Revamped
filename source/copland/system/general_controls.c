/* ---------------------------------------------------------------------------------------------------
 * General Controls -- a control panel for the insertion point's blink time, the warning after an improper
 * shut down (shutdown_state.h) and the folder that open and save dialogs start in (documents_folder.h).
 * Menu Blinking and "Last folder used in the application" are greyed placeholders (no system support yet; a
 * menu blink count set by one program does not reach the others). The two Folder Protection boxes work
 * where the file system has the rule (folder_protection.h), and are greyed and named where it has not.
 * The family of "Energy" (panel_kit.h).
 *
 * An ordinary program kept in "Control Panels": one movable window with a close box and its own event
 * loop (small_panel_program.h). The radio buttons and check boxes are drawn here; no controls of the
 * Control Manager and no resources. A click sets CaretTime at once; what is shown is read back.
 *
 * Preferences: "General Controls Preferences" (Preferences folder, plain text): "caret=" 60, 32 or 16
 * ticks, written when the value is changed here. The warning and the Documents folder have their own files
 * (the two headers); after a change the state is read back, so a failed call leaves the true one shown.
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

#define SP_PANEL_REFRESH
#include "small_panel_program.h"
#include "general_controls_logic.h"
#include "documents_folder.h"
#include "shutdown_state.h"
#include "folder_protection.h"

static const uint8_t kTitle[] = "\x10" "General Controls";
static const uint8_t kPrefsName[] = GC_PREFS_NAME;

static int g_warn, g_docs; /* as last read */
static int g_rule = -1;    /* whether the file system protects folders; asked once */
static int g_protect[2] = {kPsUnavailable, kPsUnavailable};

static int sp_panel_refresh(void)
{
    int warn = shutdown_warning_is_on(), docs = documents_folder_is_on();
    int changed = warn != g_warn || docs != g_docs;
    if (g_rule < 0)
        g_rule = fp_rule_is_there();
    for (int i = 0; i < kFpFolders; i++) {
        int state = fp_state(i, g_rule);
        changed |= state != g_protect[i];
        g_protect[i] = state;
    }
    g_warn = warn;
    g_docs = docs;
    return changed;
}

static uint32_t sp_panel_state(void)
{
    return LMGetCaretTime();
}

static void sp_panel_draw(void)
{
    gc_draw_window((int32_t)LMGetCaretTime(), g_warn, g_docs, g_rule > 0, g_protect);
}

/* Follows the mouse on the check box until it goes up; 1 if it went up on it. */
static int track_warn(void)
{
    Point p;
    int inside = 1;
    gc_draw_warn(g_warn, 1);
    while (StillDown()) {
        GetMouse(&p);
        int now = gc_hit_warn(p.h, p.v) == 0;
        if (now != inside) {
            inside = now;
            gc_draw_warn(g_warn, inside);
        }
    }
    gc_draw_warn(g_warn, 0);
    return inside;
}

/* The same for a Folder Protection box. */
static int track_protect(int which)
{
    Point p;
    int inside = 1;
    gc_draw_protect(which, g_protect[which], 1);
    while (StillDown()) {
        GetMouse(&p);
        int now = gc_hit_protect(g_protect, p.h, p.v) == which;
        if (now != inside) {
            inside = now;
            gc_draw_protect(which, g_protect[which], inside);
        }
    }
    gc_draw_protect(which, g_protect[which], 0);
    return inside;
}

static void sp_panel_click(int h, int v)
{
    int box = gc_hit_protect(g_protect, h, v);
    if (box >= 0) {
        if (track_protect(box)) {
            fp_set(box, !g_protect[box]);
            (void)sp_panel_refresh();
            SetPort(g_window);
            gc_draw_protect(box, g_protect[box], 0);
        }
        return;
    }
    int i = gc_hit_docs(h, v);
    if (gc_hit_warn(h, v) == 0) {
        if (track_warn()) {
            (void)shutdown_warning_set(!g_warn);
            (void)sp_panel_refresh();
            SetPort(g_window);
            gc_draw_warn(g_warn, 0);
        }
        return;
    }
    if (i >= 0) {
        if (sp_track(&kGcDocRadios[i], i == (g_docs ? kGcDocsFolder : kGcDocsOwn))) {
            (void)documents_folder_set(i == kGcDocsFolder);
            (void)sp_panel_refresh();
            SetPort(g_window);
            gc_draw_docs(g_docs);
        }
        return;
    }
    i = sp_hit(kGcCaretRadios, kGcCarets, h, v);
    if (i < 0 || !sp_track(&kGcCaretRadios[i], (int32_t)LMGetCaretTime() == kGcCaretTicks[i]))
        return;
    if ((int32_t)LMGetCaretTime() != kGcCaretTicks[i]) {
        char buf[32];
        LMSetCaretTime((uint32_t)kGcCaretTicks[i]);
        sp_write_prefs(kPrefsName, buf, gc_prefs_format(buf, kGcCaretTicks[i]));
    }
    SetPort(g_window);
    face_back();
    gc_draw_radios((int32_t)LMGetCaretTime());
}

void GeneralControlsMain(void)
{
    sp_run(kTitle, kGcHeight);
}
