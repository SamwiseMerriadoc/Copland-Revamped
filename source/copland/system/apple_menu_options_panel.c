/* ---------------------------------------------------------------------------------------------------
 * Apple Menu Options -- submenus in the Apple menu on or off, and recent items: noted or not, and how many
 * documents and programs are kept. "Servers" is a greyed placeholder (there is no file sharing client).
 * The family of "Energy" (panel_kit.h).
 *
 * An ordinary program kept in "Control Panels": one movable window with a close box and its own event
 * loop (the helpers of small_panel_program.h; the loop is its own because a count is typed). The library
 * "AppleMenuOptions" keeps the settings: the panel only reads and sets them. A radio button or the check box
 * takes effect at once; a typed count when the field is left (Return, Enter, Tab, a click elsewhere,
 * another program, the close box), because a smaller count removes entries.
 *
 * Keys: digits and delete in a field; Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "apple_menu_options_panel_logic.h"

extern OSErr AMOGetOptions(AMOOptions *out);
extern OSErr AMOSetOptions(const AMOOptions *in);

#define SP_PANEL_REFRESH
#define SP_OWN_ICON
#include "small_panel_program.h"
#include "apple_menu_options_panel_logic.h"

static const uint8_t kTitle[] = "\x12" "Apple Menu Options";

static AMOOptions g_options;
static AmEdit g_edit = {-1, 0, 0, 0};

static int sp_panel_refresh(void)
{
    uint32_t was = am_state(&g_options);
    (void)AMOGetOptions(&g_options);
    return am_state(&g_options) != was;
}

static uint32_t sp_panel_state(void)
{
    (void)AMOGetOptions(&g_options);
    return am_state(&g_options);
}

static void sp_panel_draw(void)
{
    am_draw_window(&g_options, &g_edit);
}

static void show(void)
{
    SetPort(g_window);
    face_back();
    am_draw_radios(&g_options);
    am_draw_check(g_options.remember);
    am_draw_fields(&g_options, &g_edit);
}

/* The typed count is taken. */
static void commit(void)
{
    int value = am_edit_result(&g_edit), field = g_edit.field;
    g_edit.field = -1;
    if (field < 0)
        return;
    if (value >= 0) {
        uint16_t *count = field == kAmFieldDocs ? &g_options.n_documents : &g_options.n_applications;
        if (*count != value) {
            *count = (uint16_t)value;
            (void)AMOSetOptions(&g_options);
        }
    }
    show();
}

static void sp_panel_click(int h, int v)
{
    int field = am_field_at(h, v), radio;
    if (field >= 0 && field == g_edit.field)
        return;
    commit();
    radio = sp_hit(kAmRadios, 2, h, v);
    if (field >= 0) {
        am_edit_start(&g_edit, field, field == kAmFieldDocs ? g_options.n_documents : g_options.n_applications);
        show();
    } else if (radio >= 0) {
        if (!sp_track(&kAmRadios[radio], (g_options.submenus == 0) == (radio == 1)))
            return;
        g_options.submenus = (uint8_t)(radio == 0);
        (void)AMOSetOptions(&g_options);
        show();
    } else if (sp_hit(&kAmCheck, 1, h, v) == 0) {
        Point p;
        while (StillDown())
            ;
        GetMouse(&p);
        if (sp_hit(&kAmCheck, 1, p.h, p.v) != 0)
            return;
        g_options.remember = (uint8_t)!g_options.remember;
        (void)AMOSetOptions(&g_options);
        show();
    }
}

static void key(int ch)
{
    if (ch == 13 || ch == 3 || ch == 9) {
        commit();
    } else if (am_edit_key(&g_edit, ch)) {
        show();
    }
}

void AppleMenuOptionsMain(void)
{
    int height = kAmHeight;
    InitGraf((uint8_t *)g_qd + 202);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    FlushEvents(0xFFFF, 0);
    poi_load(); /* this program has its own start-up, not sp_run: the custom icon is loaded here, first */
    install_handler(FOURCC('o', 'a', 'p', 'p'), open_proc);
    install_handler(FOURCC('q', 'u', 'i', 't'), quit_proc);
    make_menus();
    g_gd = DMGetFirstScreenDevice(1);
    (void)sp_panel_refresh();
    Rect bounds = {kFirstTop, kFirstLeft, (int16_t)(kFirstTop + height), kFirstLeft + kSpWidth};
    g_window = NewCWindow(0, &bounds, kTitle, 1, 4 /* noGrowDocProc */, (WindowRef)(intptr_t)-1, 1, 0);
    if (!g_window)
        return;
    redraw(height);
    uint32_t screen = 0, state = sp_panel_state(), looked = TickCount();
    while (!g_quit) {
        EventRecord ev;
        if (WaitNextEvent(0xFFFF, &ev, kSpSleep, 0)) {
            if (ev.what == 3 /* keyDown */ && !(ev.modifiers & 0x0100u)) {
                key((int)(ev.message & 0xFFu));
            } else {
                if (ev.what == 8 /* activateEvt */ && !(ev.modifiers & 1u))
                    commit();
                handle(&ev, height);
            }
        }
        uint32_t now = g_gd ? (uint32_t)(dbw_bits(g_gd) * 2 + dbw_is_on(g_gd)) : 0;
        if (screen && now != screen) /* another program changed the depth */
            redraw(height);
        screen = now;
        if ((uint32_t)(TickCount() - looked) >= kPollTicks) {
            looked = TickCount();
            uint32_t is = sp_panel_state();
            if (is != state) {
                state = is;
                redraw(height);
            }
        }
    }
    commit();
    DisposeWindow(g_window);
}
