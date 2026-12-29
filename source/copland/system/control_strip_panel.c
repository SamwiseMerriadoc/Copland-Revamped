/* ---------------------------------------------------------------------------------------------------
 * Control Strip -- the control panel of the strip: shows or hides it and chooses the font and size of its
 * modules. The hot key is a greyed placeholder: there is no key filter for the whole system. Everything it
 * sets goes through the "ControlStrip" library, so it is what any other program would get.
 *
 * The family of "Energy" (panel_kit.h), with the loop of small_panel_program.h.
 *
 * Keys: Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "control_strip_panel_logic.h"

#define SP_PANEL_REFRESH
#define SP_OWN_ICON
#include "small_panel_program.h"
#include "control_strip_panel_logic.h"

/* ControlStrip */
extern Boolean SBIsControlStripVisible(void);
extern void SBShowHideControlStrip(Boolean showIt);
extern OSErr SBGetControlStripFontID(int16_t *fontID);
extern OSErr SBSetControlStripFontID(int16_t fontID);
extern OSErr SBGetControlStripFontSize(int16_t *fontSize);
extern OSErr SBSetControlStripFontSize(int16_t fontSize);
/* Menus and Fonts */
extern void AppendResMenu(MenuRef menu, uint32_t type);
extern int16_t CountMItems(MenuRef menu);
extern void GetMenuItemText(MenuRef menu, int16_t item, uint8_t *text);
extern void SetMenuItemText(MenuRef menu, int16_t item, const uint8_t *text);
extern void CheckItem(MenuRef menu, int16_t item, Boolean checked);
extern int32_t PopUpMenuSelect(MenuRef menu, int16_t top, int16_t left, int16_t item);
extern void DeleteMenu(int16_t id);
extern void DisposeMenu(MenuRef menu);
extern void LocalToGlobal(uint32_t *point);
extern void GetFontName(int16_t familyID, uint8_t *name);
extern void GetFNum(const uint8_t *name, int16_t *familyID);

enum { kFontMenuID = 210, kSizeMenuID = 211 };

static const uint8_t kTitle[] = "\x0D" "Control Strip";
static int g_visible, g_size = 9;
static int16_t g_font = 3;
static char g_font_name[32];
static uint8_t g_art[512];

/* Our own picture: a strip of five colored cells. */
static void make_art(void)
{
    static const uint8_t colour[5] = {9, 8, 11, 6, 2};
    for (int y = 11; y < 22; y++)
        for (int x = 1; x < 31; x++) {
            int cell = (x - 1) / 6, edge = y == 11 || y == 21 || x == 30 || (x - 1) % 6 == 0;
            uint8_t v = edge ? 1 : colour[cell > 4 ? 4 : cell];
            g_art[y * 16 + x / 2] |= (uint8_t)(x & 1 ? v : v << 4);
        }
}

static void font_name(int16_t id, char *out)
{
    uint8_t name[256];
    int n;
    name[0] = 0;
    GetFontName(id, name);
    n = name[0] > 24 ? 24 : name[0];
    for (int i = 0; i < n; i++)
        out[i] = (char)name[i + 1];
    out[n] = 0;
}

static int sp_panel_refresh(void)
{
    int visible = SBIsControlStripVisible() != 0, size;
    int16_t font = 3, points = 9;
    int changed;
    (void)SBGetControlStripFontID(&font);
    (void)SBGetControlStripFontSize(&points);
    size = points;
    changed = visible != g_visible || size != g_size || font != g_font || !g_font_name[0];
    g_visible = visible;
    g_size = size;
    g_font = font;
    if (changed)
        font_name(font, g_font_name);
    return changed;
}

static uint32_t sp_panel_state(void)
{
    (void)sp_panel_refresh();
    return (uint32_t)g_visible | (uint32_t)g_size << 1 | (uint32_t)(uint16_t)g_font << 16;
}

static void sp_panel_draw(void)
{
    char size[4];
    int n = sm_put_dec(size, 0, (uint32_t)g_size);
    size[n] = 0;
    cps_draw_window(g_art, g_visible, g_font_name, size);
}

/* The chosen item of a pop-up at the given point of the window, or 0. */
static int16_t popup(MenuRef menu, int16_t id, int top, int16_t current)
{
    uint32_t at = (uint32_t)top << 16 | kCpsFontLeft;
    int32_t choice;
    if (current)
        CheckItem(menu, current, 1);
    LocalToGlobal(&at);
    InsertMenu(menu, -1);
    choice = PopUpMenuSelect(menu, (int16_t)(at >> 16), (int16_t)at, current ? current : 1);
    DeleteMenu(id);
    return (int16_t)choice;
}

static void choose_font(void)
{
    static const uint8_t empty[] = "\x01" "f";
    MenuRef menu = NewMenu(kFontMenuID, empty);
    uint8_t name[256];
    int16_t item, n, current = 0;
    if (!menu)
        return;
    AppendResMenu(menu, FOURCC('F', 'O', 'N', 'D'));
    n = CountMItems(menu);
    for (int16_t i = 1; i <= n; i++) {
        int16_t id = 0;
        GetMenuItemText(menu, i, name);
        GetFNum(name, &id);
        if (id == g_font)
            current = i;
    }
    item = popup(menu, kFontMenuID, kCpsFontTop, current);
    if (item > 0) {
        int16_t id = 0;
        GetMenuItemText(menu, item, name);
        GetFNum(name, &id);
        (void)SBSetControlStripFontID(id);
    }
    DisposeMenu(menu);
}

static void choose_size(void)
{
    static const uint8_t empty[] = "\x01" "s";
    MenuRef menu = NewMenu(kSizeMenuID, empty);
    int16_t item, current = 0;
    if (!menu)
        return;
    for (int i = 0; i < kCpsSizes; i++) {
        char digits[4];
        uint8_t text[4];
        int n = sm_put_dec(digits, 0, (uint32_t)kCpsSizeValues[i]);
        text[0] = (uint8_t)n;
        for (int k = 0; k < n; k++)
            text[k + 1] = (uint8_t)digits[k];
        AppendMenu(menu, (const uint8_t *)"\x01" " ");
        SetMenuItemText(menu, (int16_t)(i + 1), text);
        if (kCpsSizeValues[i] == g_size)
            current = (int16_t)(i + 1);
    }
    item = popup(menu, kSizeMenuID, kCpsSizeTop, current);
    if (item > 0 && item <= kCpsSizes)
        (void)SBSetControlStripFontSize(kCpsSizeValues[item - 1]);
    DisposeMenu(menu);
}

static void sp_panel_click(int h, int v)
{
    switch (cps_hit(h, v)) {
    case kCpsShow:
        if (sp_track(&kCpsShowRadio, g_visible))
            SBShowHideControlStrip(1);
        break;
    case kCpsHide:
        if (sp_track(&kCpsHideRadio, !g_visible))
            SBShowHideControlStrip(0);
        break;
    case kCpsFont:
        choose_font();
        break;
    case kCpsSize:
        choose_size();
        break;
    default:
        return;
    }
    if (sp_panel_refresh())
        redraw(kCpsHeight);
    else
        draw_window(kCpsHeight); /* a tracked button is drawn again */
}

void ControlStripPanelMain(void)
{
    make_art();
    sp_run(kTitle, kCpsHeight);
}
