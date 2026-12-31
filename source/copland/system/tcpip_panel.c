/* ---------------------------------------------------------------------------------------------------
 * TCP/IP -- the control panel that switches the network on and off and sets its numbers. It takes the place
 * of the placeholder of the same name. The family of "Energy" (panel_kit.h, small_panel_program.h), with its
 * own event loop because it takes typing and asks the network about once a second.
 *
 * What it shows and when it writes is tcpip_panel_logic.h; the rules of TCP/IP are tcpip_settings.h's; the
 * calls to the network and to "TCP/IP Holder" are tcpip_backend.h's. One handle to the network module is kept
 * while the window is open. On a Mac without the module the panel opens with its controls greyed and says so.
 *
 * Closing the window leaves TCP/IP as it is. The only file written is "TCP/IP Preferences"; there is no log
 * and no history.
 *
 * Keys: Tab and Return move between the fields; Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"

/* tcpip_backend.h's wait passes its own event buffer, which panel_kit.h's WaitNextEvent does not take: in
 * that header the call gets another name. */
static inline uint8_t tp_wait_event(uint16_t mask, void *event, uint32_t sleep, void *mouseRgn)
{
    return WaitNextEvent(mask, event, sleep, mouseRgn);
}
#define WaitNextEvent tp_wait_event
#define TB_GUEST_GLUE
#include "tcpip_backend.h"
#undef WaitNextEvent

#include "tcpip_panel_logic.h"

extern void SysBeep(int16_t duration);
extern void GetDateTime(uint32_t *secs);
extern void LocalToGlobal(uint32_t *point);
extern void DeleteMenu(int16_t id);
extern void DisposeMenu(MenuRef menu);
extern void SetMenuItemText(MenuRef menu, int16_t item, const uint8_t *text);
extern int32_t PopUpMenuSelect(MenuRef menu, int16_t top, int16_t left, int16_t popUpItem);

static void tp_draw_bytes(int h, int v, const uint8_t *s, int n);

#define SP_OWN_ICON /* the header picture is the custom icon of the panel's own file (ID -16455), else the drawing */
#include "small_panel_program.h"
#include "tcpip_panel_logic.h"

/* The network is asked once a second; while its answer is outstanding, it is looked for sooner. */
enum { kPopMenu = 200, kShiftKey = 0x0200, kCommandKey = 0x0100, kPollEvery = 60, kLookEvery = 10 };

static const uint8_t kTitle[] = "\x06" "TCP/IP";

static TpPanel g_panel;
static TbGuest g_guest;
static TbOs g_os; /* static: zeroed as a whole, as TbOs asks */
static TcBackend g_net;
static int g_switching_off; /* the switch-off is waiting: clicks and keys on the controls are not taken */

static int ip_measure(const uint8_t *s, int n)
{
    uint8_t p[256];
    if (n > 255)
        n = 255;
    p[0] = (uint8_t)n;
    for (int i = 0; i < n; i++)
        p[i + 1] = s[i];
    return StringWidth(p);
}

static void tp_draw_bytes(int h, int v, const uint8_t *s, int n)
{
    uint8_t p[256];
    if (n <= 0)
        return;
    if (n > 255)
        n = 255;
    p[0] = (uint8_t)n;
    for (int i = 0; i < n; i++)
        p[i + 1] = s[i];
    MoveTo((int16_t)h, (int16_t)v);
    DrawString(p);
}

static uint32_t seconds(void)
{
    uint32_t s = 0;
    GetDateTime(&s);
    return s;
}

/* "TCP/IP Preferences", only when what it holds would change. */
static void save(void)
{
    static char text[TC_FORMAT_MAX];
    int n = tp_to_save(&g_panel, text);
    if (n && !sf_write(TC_PREFS_NAME, text, n))
        SysBeep(1);
}

static void sp_panel_draw(void)
{
    tp_draw_window(&g_panel);
}

/* sp_run of small_panel_program.h is not used; these satisfy its declarations. */
static uint32_t sp_panel_state(void)
{
    return 0;
}

static void sp_panel_click(int h, int v)
{
    (void)h;
    (void)v;
}

static void draw_fields(void)
{
    SetPort(g_window);
    face_back();
    for (int i = 0; i < kTpFields; i++)
        tp_draw_field(&g_panel, i);
    tp_draw_status(&g_panel);
}

/* A pop-up of two choices and, greyed, the ones this system does not have; the choice 0 or 1, or -1. */
static int popup(int top, const char *first, const char *second, const char *third, const char *fourth, int now)
{
    const char *item[4] = {first, second, third, fourth};
    MenuRef menu = NewMenu(kPopMenu, (const uint8_t *)"\x01 ");
    if (!menu) {
        SysBeep(1);
        return -1;
    }
    for (int i = 0; i < 4 && item[i]; i++) { /* the text is set apart: "(" is a menu meta-character */
        uint8_t p[32];
        int n = 0;
        while (item[i][n] && n < 31) {
            p[n + 1] = (uint8_t)item[i][n];
            n++;
        }
        p[0] = (uint8_t)n;
        AppendMenu(menu, (const uint8_t *)"\x01x");
        SetMenuItemText(menu, (int16_t)(i + 1), p);
        if (i >= 2)
            DisableItem(menu, (int16_t)(i + 1));
    }
    InsertMenu(menu, -1);
    uint32_t corner = ((uint32_t)top << 16) | kTpPopLeft;
    LocalToGlobal(&corner);
    int32_t picked = PopUpMenuSelect(menu, (int16_t)(corner >> 16), (int16_t)corner, (int16_t)(now + 1));
    DeleteMenu(kPopMenu);
    DisposeMenu(menu);
    SetPort(g_window);
    int n = (int16_t)picked;
    return (picked >> 16) == kPopMenu && (n == 1 || n == 2) ? n - 1 : -1;
}

static void click_popup(int which)
{
    int to;
    if (which == 0) {
        if (!tp_via_enabled(&g_panel))
            return;
        to = popup(kTpViaTop, "Off", "Ethernet", "PPP", "AppleTalk (MacIP)", g_panel.connect);
        if (to < 0 || to == g_panel.connect)
            return;
        g_switching_off = !to; /* "Off" switches a running connection off, which waits */
        tp_choose_via(&g_panel, &g_net, to ? TC_CONNECT_ETHERNET : TC_CONNECT_OFF, seconds());
        g_switching_off = 0;
    } else {
        if (!tp_configure_enabled(&g_panel))
            return;
        int manual = g_panel.configure == TC_CONFIGURE_MANUAL;
        to = popup(kTpConfigureTop, "Using DHCP Server", "Manually", 0, 0, manual);
        if (to < 0 || to == manual)
            return;
        tp_choose_configure(&g_panel, &g_net, to ? TC_CONFIGURE_MANUAL : TC_CONFIGURE_DHCP, seconds());
    }
    save();
    redraw(kTpHeight);
}

static void click_button(void)
{
    Point p;
    int inside = 1;
    if (!tp_button_enabled(&g_panel))
        return;
    tp_draw_button(&g_panel, 1);
    while (StillDown()) {
        GetMouse(&p);
        int now = tp_hit_button(p.h, p.v);
        if (now != inside) {
            inside = now;
            tp_draw_button(&g_panel, inside);
        }
    }
    tp_draw_button(&g_panel, 0);
    if (!inside)
        return;
    if (tp_button_disconnects(&g_panel)) {
        g_switching_off = 1;
        tp_disconnect(&g_panel, &g_net, seconds());
        g_switching_off = 0;
    } else if (tp_prepare_connect(&g_panel) == TC_OK) {
        save(); /* "TCP/IP Holder" reads its settings from the file */
        tp_connect(&g_panel, &g_net, seconds());
    }
    redraw(kTpHeight);
}

static void content_click(int h, int v)
{
    int pop = tp_hit_popup(h, v), f = tp_hit_field(h, v);
    if (pop >= 0) {
        click_popup(pop);
    } else if (tp_hit_button(h, v)) {
        click_button();
    } else if (f >= 0) {
        small_font(1);
        tp_click_field(&g_panel, f, h, v);
        small_font(0);
        draw_fields();
    }
}

static void tp_event(EventRecord *ev)
{
    if (ev->what == 1) { /* mouseDown */
        WindowRef w = 0;
        int16_t part = FindWindow(ev->where, &w);
        if (part == 1) { /* inMenuBar */
            if ((MenuSelect(ev->where) >> 16) == kFileMenu)
                g_quit = 1;
            HiliteMenu(0);
        } else if (w != g_window) {
            return;
        } else if (part == 4) { /* inDrag */
            static const Rect limit = {-32000, -32000, 32000, 32000};
            DragWindow(w, ev->where, &limit);
        } else if (part == 6) { /* inGoAway */
            if (TrackGoAway(w, ev->where))
                g_quit = 1;
        } else if (part == 3 && !g_switching_off) { /* inContent */
            if (FrontWindow() != w) {
                SelectWindow(w);
            } else {
                uint32_t where = ev->where;
                SetPort(g_window);
                small_font(0);
                face_back();
                GlobalToLocal(&where);
                content_click((int16_t)where, (int16_t)(where >> 16));
            }
        }
    } else if (ev->what == 3 || ev->what == 5) { /* keyDown, autoKey */
        if (ev->modifiers & kCommandKey) {
            if (ev->what == 3 && (MenuKey((uint8_t)ev->message) >> 16) == kFileMenu)
                g_quit = 1;
            HiliteMenu(0);
        } else if (!g_switching_off) {
            SetPort(g_window);
            small_font(1); /* the arrow keys and the caret measure in the fields' font */
            int changed = tp_key(&g_panel, (uint8_t)ev->message, (ev->modifiers & kShiftKey) != 0);
            small_font(0);
            if (changed)
                draw_fields();
        }
    } else if (ev->what == kHighLevelEvent) {
        (void)AEProcessAppleEvent(ev);
    } else if (ev->what == 6 && (WindowRef)(uintptr_t)ev->message == g_window) { /* updateEvt */
        BeginUpdate(g_window);
        draw_window(kTpHeight);
        EndUpdate(g_window);
    }
}

/* The events that come while the backend waits for "TCP/IP Holder" to leave: the window redraws and quit is
 * taken. */
static void pump(const void *event)
{
    static EventRecord ev;
    const uint8_t *from = event;
    uint8_t *to = (uint8_t *)&ev;
    for (unsigned i = 0; i < sizeof ev; i++)
        to[i] = from[i];
    tp_event(&ev);
}

/* The backend keeps this pointer as it keeps any callback of the program's own. */
static void (*const volatile g_pump)(const void *) = pump;

void TcpipPanelMain(void)
{
    static char file[TC_FORMAT_MAX];
    InitGraf((uint8_t *)g_qd + 202);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    FlushEvents(0xFFFF, 0);
    poi_load(); /* this start-up does not go through sp_run(): first, while the program's own file is the current resource file */
    install_handler(FOURCC('o', 'a', 'p', 'p'), open_proc);
    install_handler(FOURCC('q', 'u', 'i', 't'), quit_proc);
    make_menus();
    g_gd = DMGetFirstScreenDevice(1);

    g_guest.pump = g_pump;
    tb_guest_os(&g_os, &g_guest);
    (void)tb_guest_open(&g_guest); /* the one handle, kept while the window is open; without it ports() is 0 */
    tp_link(&g_net, &g_os);
    int32_t n = sf_read(TC_PREFS_NAME, file, TC_FORMAT_MAX);
    tp_init(&g_panel, file, n > 0 ? (int)n : -1, g_net.ports(g_net.ctx), seconds());
    (void)tp_poll(&g_panel, &g_net, seconds());

    Rect bounds = {kFirstTop, kFirstLeft, (int16_t)(kFirstTop + kTpHeight), kFirstLeft + kSpWidth};
    g_window = NewCWindow(0, &bounds, kTitle, 1, 4 /* noGrowDocProc */, (WindowRef)(intptr_t)-1, 1, 0);
    if (g_window) {
        redraw(kTpHeight);
        uint32_t looked = TickCount();
        while (!g_quit) {
            EventRecord ev;
            if (WaitNextEvent(0xFFFF, &ev, 20, 0))
                tp_event(&ev);
            uint32_t every = g_guest.status_state.pending ? kLookEvery : kPollEvery;
            if (!g_quit && (uint32_t)(TickCount() - looked) >= every) {
                looked = TickCount();
                if (tp_poll(&g_panel, &g_net, seconds()))
                    redraw(kTpHeight);
            }
        }
        save();
        DisposeWindow(g_window);
    }
    tb_guest_close(&g_guest);
}
