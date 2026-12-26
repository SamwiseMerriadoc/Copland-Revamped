/* ---------------------------------------------------------------------------------------------------
 * "Sound Volume", a module of the Control Strip: a speaker and a level bar; a click brings up the levels
 * 0 to 7. Reads and sets the default output's volume, as "Sounds & Monitors" does. Our own picture.
 * --------------------------------------------------------------------------------------------------- */
#include "control_strip_mac.h"
#include "control_strip_module_common.h"

extern int16_t SBTrackPopupMenu(const Rect *moduleRect, MenuRef theMenu); /* ControlStrip */
extern void DisposeMenu(MenuRef menu);
extern void SetMenuItemText(MenuRef menu, int16_t item, const uint8_t *text);
extern void SetItemMark(MenuRef menu, int16_t item, int16_t mark);

enum { kCsMark = 0x12 /* the check mark of the system font */ };

extern OSErr GetDefaultOutputVolume(uint32_t *level);
extern OSErr SetDefaultOutputVolume(uint32_t level);

enum { kLevels = 7, kModuleWide = 36, kSoundMenuID = 237 };

static int g_shown = -1; /* the level last drawn */

/* 0..7 of the left channel (0x0100 is full), or -1 without an output. */
static int level_now(void)
{
    uint32_t v = 0;
    if (GetDefaultOutputVolume(&v) != noErr)
        return -1;
    v >>= 16;
    return v >= 0x0100u ? kLevels : (int)((v * kLevels + 0x80u) / 0x100u);
}

static void draw(const Rect *r)
{
    int top = r->top + 4, left = r->left + 4;
    int level = level_now();
    cs_paint(r->top + 1, r->left, r->bottom - 1, r->right, 0xDD);
    cs_paint(top + 4, left, top + 10, left + 3, 0); /* the speaker's box */
    for (int i = 0; i < 5; i++)
        cs_paint(top + 4 - i, left + 3 + i, top + 10 + i, left + 4 + i, 0); /* its cone */
    for (int i = 0; i < kLevels; i++)
        cs_paint(top + 12 - 2 * i, left + 11 + 3 * i, top + 14, left + 13 + 3 * i, i < level ? 0 : 0x99);
    g_shown = level;
}

/* Appends one item; its text is set afterwards so that no character of it has a meaning to AppendMenu. */
static void cs_menu_item(MenuRef menu, int item, const uint8_t *text, int marked)
{
    AppendMenu(menu, (const uint8_t *)"\x01" " ");
    SetMenuItemText(menu, (int16_t)item, text);
    if (marked)
        SetItemMark(menu, (int16_t)item, kCsMark);
}

static void click(const Rect *r)
{
    static const uint8_t title[] = "\x01" "v";
    MenuRef menu = NewMenu(kSoundMenuID, title);
    int now = level_now();
    int16_t item;
    if (!menu)
        return;
    for (int i = 0; i <= kLevels; i++) {
        uint8_t text[2] = {1, (uint8_t)('0' + kLevels - i)};
        cs_menu_item(menu, i + 1, text, now == kLevels - i);
    }
    item = SBTrackPopupMenu(r, menu);
    DisposeMenu(menu);
    if (item) {
        uint32_t v = (uint32_t)(kLevels + 1 - item) * 0x100u / kLevels;
        (void)SetDefaultOutputVolume(v << 16 | v);
    }
}

long ControlStripModule(long message, long params, Rect *statusRect, void *statusPort)
{
    (void)params;
    (void)statusPort;
    switch (message) {
    case sdevInitModule:
        return level_now() < 0 ? -1 : 1; /* no sound output: the module is left out */
    case sdevFeatures:
        return 1L << sdevWantMouseClicks;
    case sdevGetDisplayWidth:
        return kModuleWide;
    case sdevPeriodicTickle: /* another program changed the volume: draw again */
        return level_now() != g_shown ? 1L << sdevResizeDisplay : 0;
    case sdevDrawStatus:
        draw(statusRect);
        return 0;
    case sdevMouseClick:
        click(statusRect);
        return 1L << sdevResizeDisplay;
    default:
        return 0;
    }
}
