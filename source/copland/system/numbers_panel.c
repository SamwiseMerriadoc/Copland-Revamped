/* ---------------------------------------------------------------------------------------------------
 * Numbers -- a control panel for the number format: the region, the decimal and thousands separators,
 * the currency symbol and its place, with a sample. It reads and writes 'itl0' and 'itl4' in the
 * system's file of them (numbers_intl.h), so the format is that of every program opened afterwards;
 * "Numbers Preferences" keeps the choice as a record, and the chosen region is read back from it. The
 * family of "Energy" (panel_kit.h).
 *
 * An ordinary program kept in "Control Panels": one movable window with a close box and its own event
 * loop (small_panel_program.h). The controls are drawn here; the list of regions is a pop-up menu. A
 * click selects a field, a key sets it: a separator takes the character, the symbol takes up to three,
 * Delete removes. A change is made at once. What cannot be taken beeps.
 *
 * Keys: Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "numbers_logic.h"

extern void SysBeep(int16_t duration);
extern Handle GetIntlResource(int16_t theID);
extern void HNoPurge(Handle h);
extern int32_t GetHandleSize(Handle h);
extern int32_t GetResourceSizeOnDisk(Handle h);
extern int16_t HomeResFile(Handle h);
extern int16_t CurResFile(void);
extern void UseResFile(int16_t refNum);
extern Handle Get1Resource(uint32_t type, int16_t id);
extern void ReleaseResource(Handle h);
extern void ChangedResource(Handle h);
extern void WriteResource(Handle h);
extern void UpdateResFile(int16_t refNum);
extern void CloseResFile(int16_t refNum);
extern int16_t ResError(void);
extern int32_t FSSpecGetFSObjectRef(const FSSpec *spec, void **object);
extern int32_t RMOpenResFile(void *object, uint32_t permission, uint8_t resLoad, int16_t *refNum);
extern OSErr FSRead(int16_t refNum, int32_t *count, void *buffer);
extern void LocalToGlobal(uint32_t *point);
extern void DeleteMenu(int16_t id);
extern void DisposeMenu(MenuRef menu);
extern void SetMenuItemText(MenuRef menu, int16_t item, const uint8_t *text);
extern int32_t PopUpMenuSelect(MenuRef menu, int16_t top, int16_t left, int16_t popUpItem);

#include "numbers_intl.h"

enum { kRegionMenu = 200 };

#define SP_PANEL_REFRESH
#define SP_PANEL_KEY
#include "small_panel_program.h"
#include "numbers_logic.h"

static const uint8_t kTitle[] = "\x07" "Numbers";

static NfFormat g_format;
static int g_live;                  /* the file's formats can be read and written */
static int g_read;                  /* the file has been read, once, when the panel started */
static int g_note = kNfNoteNewPrograms;
static int g_field = kNfDecimal;    /* the field that takes keys */
static int g_fresh = 1;             /* the symbol was just selected */

/* The region chosen the last time, from the record; -1: none. */
static int read_chosen(void)
{
    static FSSpec spec;
    static char buf[kSpPrefsBytes];
    int16_t ref;
    int32_t n = kSpPrefsBytes;
    if (sp_prefs_spec((const uint8_t *)NF_PREFS_NAME, &spec, 0) != noErr ||
        FSpOpenDF(&spec, fsRdPerm, &ref) != noErr)
        return -1;
    OSErr err = FSRead(ref, &n, buf);
    (void)FSClose(ref);
    if (err != noErr && err != -39 /* eofErr */)
        return -1;
    return sp_prefs_value(buf, (int)n, "region");
}

/* Only at the start: this program's own GetIntlResource would go on giving what it loaded then. */
static int sp_panel_refresh(void)
{
    NfFormat now;
    if (g_read)
        return 0;
    g_read = 1;
    nf_chosen = read_chosen();
    int result = nf_file_read(&now);
    g_live = result == kNfOk;
    if (g_live)
        nf_copy(&g_format, &now);
    else
        g_note = result == kNfNoFile ? kNfNoteNoFile : kNfNoteNotExpected;
    return 1;
}

static uint32_t sp_panel_state(void)
{
    return 0;
}

static void sp_panel_draw(void)
{
    nf_draw_window(g_live ? &g_format : 0, g_field, g_note);
}

static void draw_values(void)
{
    SetPort(g_window);
    small_font(0);
    set_back(0xDD);
    nf_draw_values(g_live ? &g_format : 0, g_field);
    nf_draw_note(g_note);
}

/* Writes the format into the system's file and keeps a record of it; says so when that fails. */
static void set_format(const NfFormat *f)
{
    char buf[kSpPrefsBytes];
    int result = nf_file_write(f);
    if (result == kNfOk) {
        nf_copy(&g_format, f);
        g_note = kNfNoteNewPrograms;
        int n = nf_prefs(buf, f);
        if (nf_chosen >= 0)
            n = sp_prefs_line(buf, n, "region", nf_chosen);
        sp_write_prefs((const uint8_t *)NF_PREFS_NAME, buf, n);
    } else {
        SysBeep(1);
        NfFormat now; /* show what the file says now */
        g_note = result == kNfInPart ? kNfNoteInPart : result == kNfNotExpected ? kNfNoteNotExpected : kNfNoteKept;
        if (result == kNfNotExpected)
            g_live = 0;
        else if (nf_file_read(&now) == kNfOk)
            nf_copy(&g_format, &now);
    }
    draw_values();
}

static void choose_region(void)
{
    MenuRef menu = NewMenu(kRegionMenu, (const uint8_t *)"\x01 ");
    if (!menu) {
        SysBeep(1);
        return;
    }
    for (int i = 0; i < kNfPresets; i++) {
        uint8_t name[32];
        int n = 0;
        while (kNfPresetNames[i][n] && n < 31) {
            name[n + 1] = (uint8_t)kNfPresetNames[i][n];
            n++;
        }
        name[0] = (uint8_t)n;
        AppendMenu(menu, (const uint8_t *)"\x01x"); /* a name may hold menu meta-characters */
        SetMenuItemText(menu, (int16_t)(i + 1), name);
    }
    InsertMenu(menu, -1);
    uint32_t corner = ((uint32_t)kNfPopTop << 16) | kNfPopLeft;
    LocalToGlobal(&corner);
    int now = nf_choice(&g_format, nf_chosen);
    int32_t picked = PopUpMenuSelect(menu, (int16_t)(corner >> 16), (int16_t)corner,
                                     (int16_t)(now >= 0 ? now + 1 : 1));
    DeleteMenu(kRegionMenu);
    DisposeMenu(menu);
    SetPort(g_window);
    int item = (int16_t)picked;
    if ((picked >> 16) == kRegionMenu && item >= 1 && item <= kNfPresets) {
        int before = nf_chosen;
        nf_chosen = item - 1;
        set_format(&kNfPresetFormats[item - 1]);
        if (!g_live || !nf_same(&g_format, &kNfPresetFormats[item - 1]))
            nf_chosen = before;
    }
    draw_values();
}

/* Follows the mouse on a radio button until it goes up. */
static void radio(const SpControl *c, int after)
{
    NfFormat f;
    if (!sp_track(c, g_format.after == after))
        return;
    nf_copy(&f, &g_format);
    f.after = (uint8_t)after;
    set_format(&f);
}

static void sp_panel_click(int h, int v)
{
    int hit = nf_hit(h, v);
    if (hit < 0 || !g_live)
        return;
    if (hit < kNfFields) {
        g_field = hit;
        g_fresh = 1;
        draw_values();
    } else if (hit == kNfRegion) {
        choose_region();
    } else {
        radio(hit == kNfBefore ? &kNfBeforeRadio : &kNfAfterRadio, hit == kNfAfter);
    }
}

static void sp_panel_key(uint8_t c)
{
    NfFormat f;
    if (!g_live)
        return;
    nf_copy(&f, &g_format);
    int result = nf_key(&f, g_field, c, &g_fresh);
    if (result < 0)
        SysBeep(1);
    else if (result > 0)
        set_format(&f);
}

void NumbersPanelMain(void)
{
    sp_run(kTitle, kNfHeight);
}
