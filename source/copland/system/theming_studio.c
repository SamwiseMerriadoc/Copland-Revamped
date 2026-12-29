/* ---------------------------------------------------------------------------------------------------
 * Theming Studio -- makes a theme of chosen colors (windows, highlights, text) from a theme that is there. It reads the resource fork of a
 * file in the folder "Themes" of the system folder, recolors it in memory (theme_recolor.h) and writes it
 * as a new file there. It never changes or replaces a file, and it neither chooses nor switches themes
 * ("Appearance" does that). The family of "Energy" (panel_kit.h).
 *
 * An ordinary program: one movable window with a close box and its own event loop
 * (small_panel_program.h). Everything in the window is drawn here, no controls of the Control Manager and
 * no resources: a theme's control art drawn over the grey window would be mixed with the grey.
 *
 * The new file is written under a temporary name and a type "Appearance" does not list, read back and
 * compared, given type 'thme' and the base's creator, and only then renamed (theming_studio_logic.h).
 *
 * The theme to start with is checked before it is used, and the new one before it gets its name
 * (theme_check.h).
 *
 * File menu: "Open Shared Theme..." fills the window from a shared file (theme_recipe.h), "Save for
 * Sharing..." writes one; neither makes a theme. A base that is not there or is damaged changes nothing; one
 * that is another theme of that name (a later release's) is used, and a line says so. A file is replaced only if Standard File asked and it is a
 * shared theme.
 *
 * Keys: Return makes the theme, the up and down arrows choose the theme to start with, the other keys go
 * to the name, Command-O opens, Command-S saves, Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
/* "Open Shared Theme...;Save for Sharing...;(-;Close Window/W;Quit/Q", MacRoman ellipses */
#define PK_FILE_ITEMS \
    ((const uint8_t *)"\x41" "Open Shared Theme\xC9/O;Save for Sharing\xC9/S;(-;Close Window/W;Quit/Q")
#include "panel_kit.h"
#include "theming_studio_logic.h"
#include "small_panel_files.h"
#include "small_panel_names.h"

extern void *NewPtr(int32_t byteCount);
extern void DisposePtr(void *p);
extern OSErr FSpOpenRF(const FSSpec *spec, int8_t permission, int16_t *refNum);
extern OSErr FSpDelete(const FSSpec *spec);
extern OSErr FSpRename(const FSSpec *spec, const uint8_t *newName);
extern OSErr GetEOF(int16_t refNum, int32_t *logEOF);
extern OSErr GetVInfo(int16_t drvNum, uint8_t *volName, int16_t *vRefNum, int32_t *freeBytes);
typedef struct PACK68K {
    uint32_t type, creator;
    uint16_t flags;
    int16_t v, h, folder;
} FInfo;
extern OSErr FSpGetFInfo(const FSSpec *spec, FInfo *info);
extern OSErr FSpSetFInfo(const FSSpec *spec, const FInfo *info);
/* Color Picker (ColorPicker.h); the Point goes in one register. */
extern Boolean GetColor(uint32_t where, const uint8_t *prompt, const RGBColor *in, RGBColor *out);

_Static_assert(sizeof(FInfo) == 16, "FInfo");

/* Standard File (StandardFile.h), 68K alignment */
typedef struct PACK68K {
    uint8_t good, replacing;
    uint32_t type;
    FSSpec file;
    int16_t script, flags;
    uint8_t isFolder, isVolume;
    int32_t reserved1;
    int16_t reserved2;
} StandardFileReply;
extern void StandardGetFile(void *fileFilter, int16_t numTypes, const uint32_t *typeList, StandardFileReply *reply);
extern void StandardPutFile(const uint8_t *prompt, const uint8_t *defaultName, StandardFileReply *reply);
extern OSErr FSpOpenDF(const FSSpec *spec, int8_t permission, int16_t *refNum);
_Static_assert(sizeof(FSSpec) == 70, "FSSpec");
_Static_assert(sizeof(StandardFileReply) == 88, "StandardFileReply");

enum { kFileOpenShared = 1, kFileSaveShared = 2 }; /* items of the File menu; the others quit */

enum { kMaxThemes = 32, kKeyEnter = 3, kKeyReturn = 13, kKeyUp = 30, kKeyDown = 31 };

#define SP_PANEL_REFRESH
#define SP_PANEL_KEY
#define SP_PANEL_MENU
#include "small_panel_program.h"
#include "small_panel_names.h" /* again: now with sp_fit */

static const uint8_t kTitle[] = "\x0E" "Theming Studio";
static const uint8_t kFolderName[] = "\x06" "Themes";
static const uint8_t kDefaultName[] = "\x0D" "Default Theme";
static const uint8_t kTempName[] = "\x15" "Theming Studio Temp 1";

static uint8_t g_names[kMaxThemes][kSpNameBytes + 1];
static uint16_t g_order[kMaxThemes];
static int g_count, g_top, g_current = -1;
static uint8_t g_base[kSpNameBytes + 1]; /* the theme to start with */
static int16_t g_volume;                 /* the system volume */
static int32_t g_folder;                 /* "Themes"; 0: not there */
static int g_applies = kTsBoth, g_strength = 55; /* the strength in percent */
static TsColors g_colors;
static int g_screen256;  /* the check box */
static int g_no_text;    /* a text color is set and the theme to start with cannot take one */
static TsName g_name;
static int g_message = -1;                  /* a kTs reason; -1: nothing to say */
static char g_saved[kTsNameMax + 1];        /* the name the message ends with */
static FSSpec g_temp;                       /* the file being written */
static uint32_t g_creator;                  /* the base's */

/* ---- the themes ---- */
static const uint8_t *theme_name(int i)
{
    return g_names[g_order[i]];
}

static int find_theme(const uint8_t *name)
{
    for (int i = 0; i < g_count; i++)
        if (sp_name_compare(theme_name(i), name) == 0)
            return i;
    return -1;
}

static void read_themes(void)
{
    CInfoPB pb;
    uint8_t name[64];
    int16_t v = 0;
    int32_t system = 0;
    g_folder = 0;
    g_count = 0;
    if (FindFolder(kOnSystemDisk, FOURCC('m', 'a', 'c', 's'), 0, &v, &system) == noErr) {
        g_volume = v;
        g_folder = folder_in(v, system, kFolderName);
    }
    for (int index = 1; g_folder && g_count < kMaxThemes && index <= 0x7FFF &&
                        folder_item(g_volume, g_folder, index, &pb, name);
         index++) {
        if ((pb.ioFlAttrib & kDirAttribute) || pb.fdType != FOURCC('t', 'h', 'm', 'e'))
            continue;
        sp_name_copy(g_names[g_count], name + 1, name[0]);
        g_order[g_count] = (uint16_t)g_count;
        g_count++;
    }
    sp_name_sort(g_order, g_count, g_names[0], kSpNameBytes + 1);
    g_current = find_theme(g_base);
    if (g_current < 0)
        g_current = find_theme(kDefaultName);
    if (g_current < 0 && g_count)
        g_current = 0;
    if (g_current >= 0)
        sp_name_copy(g_base, theme_name(g_current) + 1, theme_name(g_current)[0]);
    g_top = ts_scroll(g_top, g_current, g_count);
}

/* ---- the files (theming_studio_logic.h) ---- */
static void pascal_name(uint8_t *out, const char *name, int len)
{
    sp_name_copy(out, (const uint8_t *)name, len);
}

static int ts_io_exists(const char *name, int len)
{
    FSSpec spec;
    uint8_t p[kSpNameBytes + 1];
    pascal_name(p, name, len);
    OSErr err = FSMakeFSSpec(g_volume, g_folder, p, &spec);
    return err == noErr ? 1 : err == fnfErr ? 0 : -1;
}

static long ts_io_read_base(uint8_t *buf, long max)
{
    FSSpec spec;
    FInfo info;
    int16_t ref;
    int32_t size = 0, got;
    long n = -1;
    if (FSMakeFSSpec(g_volume, g_folder, g_base, &spec) != noErr || FSpGetFInfo(&spec, &info) != noErr)
        return -1;
    g_creator = info.creator;
    if (FSpOpenRF(&spec, fsRdPerm, &ref) != noErr)
        return -1;
    if (GetEOF(ref, &size) == noErr && size > 0 && size <= max) {
        got = size;
        if (FSRead(ref, &got, buf) == noErr && got == size)
            n = size;
    }
    (void)FSClose(ref);
    return n;
}

static uint32_t ts_io_free_space(void)
{
    uint8_t name[64];
    int16_t v = 0;
    int32_t bytes = 0;
    if (GetVInfo(g_volume, name, &v, &bytes) != noErr)
        return 0;
    return (uint32_t)bytes;
}

static int ts_io_create_temp(void)
{
    uint8_t name[kSpNameBytes + 1];
    sp_name_copy(name, kTempName + 1, kTempName[0]);
    for (int digit = '1'; digit <= '9'; digit++) {
        name[name[0]] = (uint8_t)digit;
        OSErr err = FSMakeFSSpec(g_volume, g_folder, name, &g_temp);
        if (err == noErr)
            continue; /* left from an earlier time: not ours to replace */
        if (err != fnfErr)
            return -1;
        err = FSpCreate(&g_temp, FOURCC('T', 'h', 'S', 't'), FOURCC('T', 'h', 'T', 'p'), 0);
        return err == noErr ? 0 : -1;
    }
    return -1;
}

static int ts_io_write_temp(const uint8_t *buf, long len)
{
    int16_t ref;
    int32_t n = (int32_t)len;
    if (FSpOpenRF(&g_temp, fsRdWrPerm, &ref) != noErr)
        return -1;
    int ok = FSWrite(ref, &n, buf) == noErr && n == (int32_t)len && SetEOF(ref, n) == noErr;
    ok = FSClose(ref) == noErr && ok;
    ok = FlushVol(0, g_volume) == noErr && ok;
    return ok ? 0 : -1;
}

static long ts_io_read_temp(uint8_t *buf, long max)
{
    int16_t ref;
    int32_t size = 0, got;
    long n = -1;
    if (FSpOpenRF(&g_temp, fsRdPerm, &ref) != noErr)
        return -1;
    if (GetEOF(ref, &size) == noErr && size > 0 && size <= max) {
        got = size;
        if (FSRead(ref, &got, buf) == noErr && got == size)
            n = size;
    }
    (void)FSClose(ref);
    return n;
}

static int ts_io_set_info(void)
{
    FInfo info;
    if (FSpGetFInfo(&g_temp, &info) != noErr)
        return -1;
    info.type = FOURCC('t', 'h', 'm', 'e');
    info.creator = g_creator;
    return FSpSetFInfo(&g_temp, &info) == noErr ? 0 : -1;
}

static int ts_io_rename(const char *name, int len)
{
    uint8_t p[kSpNameBytes + 1];
    pascal_name(p, name, len);
    OSErr err = FSpRename(&g_temp, p);
    if (err != noErr)
        return err == dupFNErr ? 1 : -1;
    (void)FlushVol(0, g_volume);
    return 0;
}

static void ts_io_remove_temp(void)
{
    (void)FSpDelete(&g_temp);
    (void)FlushVol(0, g_volume);
}

/* Sets g_no_text; called when the theme to start with or the text color changes. */
static void check_text(void)
{
    g_no_text = 0;
    if (g_colors.color[2] == kTsOriginal || !g_folder || g_current < 0)
        return;
    uint8_t *buf = NewPtr(kTsForkMax);
    if (!buf)
        return;
    long n = ts_io_read_base(buf, kTsForkMax);
    g_no_text = n > 0 && tr_text_room(buf, (uint32_t)n) != kTrOk;
    DisposePtr(buf);
}

/* ---- the window ---- */
static TrScheme scheme_now(void)
{
    return ts_scheme(&g_colors, g_strength);
}

/* The screen has 256 colors or fewer: the preview shows what it shows, and the box cannot be changed. */
static int screen_is_small(void)
{
    return g_gd && dbw_bits(g_gd) <= 8;
}

static void show_color(TrColor c)
{
    if (g_mono)
        grey((int)(tr_luma(c.r, c.g, c.b) >> 8));
    else
        fore(c.r >> 8, c.g >> 8, c.b >> 8);
}

/* A color as the preview draws it: in 256 colors if asked. */
static void preview_color(TrColor c)
{
    show_color(g_screen256 || screen_is_small() ? tr_screen256(c) : c);
}

/* A color of the default theme as the new theme will have it. */
static void sample(uint32_t rgb)
{
    TrScheme s = scheme_now();
    preview_color(tr_scheme_color(&s, ts_color(rgb)));
}

static void draw_list(int pressed)
{
    grey(0xFF);
    box(kTsListTop, kTsListLeft, kTsListBottom, kTsListRight);
    grey(0);
    frame(kTsListTop, kTsListLeft, kTsListBottom, kTsListRight);
    for (int i = g_top; i < g_count && i < g_top + kTsRows; i++) {
        int top = kTsListTop + 1 + (i - g_top) * kTsRowHigh;
        char words[kSpNameBytes + 1];
        if (i == g_current) {
            grey(0xCC);
            box(top, kTsListLeft + 1, top + kTsRowHigh, kTsListRight - 1);
            grey(0);
            frame(top, kTsListLeft + 1, top + kTsRowHigh, kTsListRight - 1);
        }
        sp_fit(words, theme_name(i), kTsListRight - kTsListLeft - 16);
        grey(0);
        sp_text(kTsListLeft + 8, top + 12, words, 0);
    }
    if (g_count > kTsRows)
        sp_arrows(kTsArrowLeft, kTsArrowMid, 0, pressed);
}

/* A push button; a default one has the heavy ring. */
static void draw_button(int left, int top, int right, int bottom, const char *title, int pressed, int ring)
{
    grey(pressed ? 0x55 : 0xEE);
    box(top + 2, left + 2, bottom - 2, right - 2);
    grey(0);
    sp_round(top, left, bottom, right);
    if (ring) {
        sp_round(top - 3, left - 3, bottom + 3, right + 3);
        sp_round(top - 4, left - 4, bottom + 4, right + 4);
    }
    grey(pressed ? 0xFF : 0);
    sp_text((left + right) / 2, (top + bottom) / 2 + 4, title, 1);
}

static void draw_swatch(int left, int top, TrColor c, int chosen)
{
    show_color(c);
    box(top, left, top + kTsSwatchHigh, left + kTsSwatchWide);
    grey(0);
    frame(top, left, top + kTsSwatchHigh, left + kTsSwatchWide);
    if (chosen) {
        frame(top - 3, left - 3, top + kTsSwatchHigh + 3, left + kTsSwatchWide + 3);
        frame(top - 2, left - 2, top + kTsSwatchHigh + 2, left + kTsSwatchWide + 2);
    }
}

static void draw_colors(void)
{
    int shown = ts_shown_color(&g_colors, g_applies), first, last;
    sp_group(kSpGroupLeft, 68, kSpGroupRight, 176, "Color");
    for (int i = 0; i < kTsApplies; i++) {
        SpControl c = {kTsAppliesLeft[i], kTsAppliesMid, kTsAppliesWide[i], kTsAppliesName[i]};
        sp_radio(&c, i == g_applies, 0, 0);
    }
    for (int i = 0; i < kTsSwatches; i++) {
        int left = kTsSwatchLeft + i * kTsSwatchStep;
        draw_swatch(left, kTsSwatchTop, ts_color(kTsColorValue[i]), i == shown);
        small_font(1);
        sp_face_ink();
        sp_text(left + kTsSwatchWide / 2, kTsSwatchTop + kTsSwatchHigh + 15, kTsColorName[i], 1);
        small_font(0);
    }
    draw_button(kTsOtherLeft, kTsOtherTop, kTsOtherRight, kTsOtherBottom, "Other\xC9", 0, 0);
    draw_button(kTsOriginalLeft, kTsOtherTop, kTsOriginalRight, kTsOtherBottom, "Original", 0, 0);
    if (shown == kTsOther) {
        ts_parts(g_applies, &first, &last);
        draw_swatch(kTsOriginalRight + 16, kTsOtherTop - 1, g_colors.other[first], 1);
    }
}

static void draw_screen_box(void)
{
    int top = kTsScreenMid - kSpMark / 2, left = kTsScreenLeft, small = screen_is_small();
    grey(small ? 0xEE : 0xFF);
    box(top, left, top + kSpMark, left + kSpMark);
    if (small)
        sp_ink();
    else
        grey(0);
    frame(top, left, top + kSpMark, left + kSpMark);
    if (g_screen256 || small)
        for (int i = 2; i < kSpMark - 2; i++) {
            box(top + i, left + i, top + i + 1, left + i + 2);
            box(top + i, left + kSpMark - 2 - i, top + i + 1, left + kSpMark - i);
        }
    sp_face_ink();
    sp_text(left + 18, kTsScreenMid + 4, "256 Colors", 0);
}

/* A small window and a menu in the colors of the new theme, from the default theme's grays and lavender. */
static void draw_preview(void)
{
    enum { kTop = 218, kLeft = 36, kBottom = 318, kRight = 276, kMenuLeft = 300, kMenuRight = 396 };
    TrScheme s = scheme_now();
    if (g_no_text) /* the theme made would be refused: its text stays black */
        s.parts &= ~kTrText;
    TrColor words = tr_scheme_text(&s);
    sp_group(kSpGroupLeft, 208, kSpGroupRight, 332, "Preview");
    /* the window and its title bar */
    sample(0xDDDDDD);
    box(kTop, kLeft, kBottom, kRight);
    for (int y = kTop + 5; y < kTop + 17; y += 2) {
        sample(0xFFFFFF);
        box(y, kLeft + 24, y + 1, kRight - 8);
        sample(0x888888);
        box(y + 1, kLeft + 24, y + 2, kRight - 8);
    }
    sample(0xDDDDDD);
    box(kTop + 3, (kLeft + kRight) / 2 - 30, kTop + 19, (kLeft + kRight) / 2 + 30);
    preview_color(words);
    sp_text((kLeft + kRight) / 2, kTop + 15, "Sample", 1);
    sample(0x888888);
    box(kTop + 5, kLeft + 7, kTop + 17, kLeft + 19);
    sample(0xEEEEEE);
    box(kTop + 7, kLeft + 9, kTop + 15, kLeft + 17);
    grey(0);
    frame(kTop, kLeft, kBottom, kRight);
    /* content and scroll bar */
    grey(0xFF);
    box(kTop + 21, kLeft + 5, kBottom - 5, kRight - 21);
    grey(0);
    frame(kTop + 20, kLeft + 4, kBottom - 4, kRight - 4);
    sample(0xCCCCCC);
    box(kTop + 21, kRight - 20, kBottom - 5, kRight - 5);
    sample(0x333399);
    box(kTop + 40, kRight - 20, kTop + 64, kRight - 5);
    sample(0x9999FF);
    box(kTop + 41, kRight - 19, kTop + 63, kRight - 6);
    sample(0xCCCCFF);
    box(kTop + 41, kRight - 19, kTop + 43, kRight - 6);
    /* a button */
    grey(0);
    sp_round(kTop + 66, kLeft + 110, kTop + 86, kLeft + 180);
    sample(0xDDDDDD);
    box(kTop + 68, kLeft + 112, kTop + 84, kLeft + 178);
    sample(0xFFFFFF);
    box(kTop + 68, kLeft + 112, kTop + 70, kLeft + 178);
    sample(0x888888);
    box(kTop + 82, kLeft + 112, kTop + 84, kLeft + 178);
    preview_color(words);
    sp_text(kLeft + 145, kTop + 80, "OK", 1);
    /* a menu */
    sample(0xDDDDDD);
    box(kTop + 6, kMenuLeft, kTop + 76, kMenuRight);
    sample(0x333399);
    box(kTop + 26, kMenuLeft + 1, kTop + 43, kMenuRight - 1);
    preview_color(words);
    sp_text(kMenuLeft + 14, kTop + 20, "New", 0);
    sp_text(kMenuLeft + 14, kTop + 56, "Close", 0);
    grey(0xFF);
    sp_text(kMenuLeft + 14, kTop + 39, "Open", 0);
    sample(0x888888);
    box(kTop + 62, kMenuLeft + 1, kTop + 63, kMenuRight - 1);
    grey(0);
    frame(kTop + 6, kMenuLeft, kTop + 76, kMenuRight);
    draw_screen_box();
}

static void draw_name(void)
{
    uint8_t p[kTsNameMax + 1];
    grey(0xFF);
    box(kTsNameTop, kTsNameLeft, kTsNameBottom, kTsNameRight);
    grey(0);
    frame(kTsNameTop, kTsNameLeft, kTsNameBottom, kTsNameRight);
    sp_name_copy(p, (const uint8_t *)g_name.text, g_name.len);
    int width = StringWidth(p);
    if (width > kTsNameRight - kTsNameLeft - 10)
        width = kTsNameRight - kTsNameLeft - 10;
    if (g_name.all) {
        grey(0xCC);
        box(kTsNameTop + 2, kTsNameLeft + 4, kTsNameBottom - 2, kTsNameLeft + 6 + width);
    }
    grey(0);
    MoveTo(kTsNameLeft + 5, kTsNameTop + 14);
    DrawString(p);
    if (!g_name.all) {
        p[0] = (uint8_t)g_name.caret;
        int at = kTsNameLeft + 5 + StringWidth(p);
        if (at > kTsNameRight - 2)
            at = kTsNameRight - 2;
        box(kTsNameTop + 3, at, kTsNameBottom - 3, at + 1);
    }
}

/* The text left of "Make Theme"; a base's name goes on a second line. */
static void draw_message(void)
{
    char words[96];
    int n = 0;
    if (g_message < 0)
        return;
    n = sm_put(words, n, ts_message(g_message));
    if (g_message == kTsDone)
        n = sm_put(words, n, g_saved);
    words[n] = 0;
    int two = g_message == kTsBaseAbsent || g_message == kTsBaseDiffers;
    if (two || sp_width(words) > kTsMakeLeft - 24)
        small_font(1);
    sp_face_ink();
    sp_text(kSpGroupLeft + 7, two ? kTsMakeTop + 9 : kTsMakeTop + 14, words, 0);
    if (two)
        sp_text(kSpGroupLeft + 7, kTsMakeTop + 23, g_saved, 0);
    small_font(0);
}

static void sp_panel_draw(void)
{
    sp_face_ink();
    sp_text(16, kTsListTop + 14, "Start with:", 0);
    draw_list(0);
    draw_colors();
    sp_face_ink();
    sp_text(16, kTsStrengthMid + 4, "Strength:", 0);
    for (int i = 0; i < kTsStrengths; i++) {
        SpControl c = {kTsStrengthLeft[i], kTsStrengthMid, 76, kTsStrengthName[i]};
        sp_radio(&c, kTsStrength[i] == g_strength, 0, 0);
    }
    draw_preview();
    sp_face_ink();
    sp_text(16, kTsNameTop + 15, "Name:", 0);
    draw_name();
    draw_message();
    draw_button(kTsMakeLeft, kTsMakeTop, kTsMakeRight, kTsMakeBottom, "Make Theme", 0, 1);
}

static uint32_t sp_panel_state(void)
{
    return 0; /* read on activate and update */
}

static int sp_panel_refresh(void)
{
    static uint32_t before;
    read_themes();
    uint32_t sum = (uint32_t)(g_current + 2) * 131u + (uint32_t)g_count;
    for (int i = 0; i < g_count; i++)
        for (int k = 0; k <= theme_name(i)[0]; k++)
            sum = sum * 31u + theme_name(i)[k];
    int changed = sum != before;
    before = sum;
    if (changed)
        check_text();
    return changed;
}

/* A setting changed: the last result no longer describes what is shown. */
static void changed(void)
{
    g_message = -1;
    redraw(kTsHeight);
}

static void choose_theme(int i)
{
    if (i < 0 || i >= g_count)
        return;
    g_current = i;
    sp_name_copy(g_base, theme_name(i) + 1, theme_name(i)[0]);
    g_top = ts_scroll(g_top, g_current, g_count);
    check_text();
    changed();
}

static void choose_color(int color, TrColor other)
{
    ts_set_color(&g_colors, g_applies, color, other);
    ts_name_default(&g_name, ts_name_color(&g_colors));
    if (g_applies == kTsText)
        check_text();
    changed();
}

static void make_theme(void)
{
    char name[kTsNameMax + 1];
    int len = g_name.len;
    for (int i = 0; i <= len; i++)
        name[i] = g_name.text[i];
    uint8_t *buffers = NewPtr(2 * kTsForkMax);
    TrScheme scheme = scheme_now();
    if (!g_folder || g_current < 0)
        g_message = kTsNoBase;
    else if (!buffers)
        g_message = kTsNoMemory;
    else
        g_message = ts_make(name, len, &scheme, buffers, buffers + kTsForkMax, kTsForkMax);
    if (buffers)
        DisposePtr(buffers);
    if (g_message == kTsDone)
        for (int i = 0; i <= len; i++)
            g_saved[i] = name[i];
    read_themes();
    SetPort(g_window);
    redraw(kTsHeight);
}

static void pick_other(void)
{
    int first, last;
    ts_parts(g_applies, &first, &last);
    TrColor now = ts_part_color(&g_colors, first); /* black where the theme's own color is kept */
    if (g_colors.color[first] == kTsOriginal)
        now = ts_color(0x808080u);
    RGBColor in = {now.r, now.g, now.b}, out = {now.r, now.g, now.b};
    if (GetColor(0, (const uint8_t *)"\x05" "Color", &in, &out)) {
        TrColor picked = {out.red, out.green, out.blue};
        SetPort(g_window);
        choose_color(kTsOther, picked);
    } else {
        SetPort(g_window);
        redraw(kTsHeight);
    }
}

/* ---- shared themes (theme_recipe.h) ---- */
/* The sum of the theme g_base names into *sum, and whether it is sound: kTsDone or the reason. */
static int base_sum(uint32_t *sum)
{
    uint8_t *buf = NewPtr(kTsForkMax);
    if (!buf)
        return kTsNoMemory;
    long n = ts_io_read_base(buf, kTsForkMax);
    int reason = n <= 0                                  ? kTsReadFailed
                 : tc_check(buf, (uint32_t)n, 0) != kTcOk ? kTsDamaged
                                                          : kTsDone;
    if (reason == kTsDone)
        *sum = tp_crc32(buf, (uint32_t)n);
    DisposePtr(buf);
    return reason;
}

/* Takes the choices of the shared theme in `spec`. -1, or kTsBaseDiffers as a notice: taken. Any other
 * reason: nothing was changed. */
static int take_shared(const FSSpec *spec)
{
    static char text[kTpMax];
    static TpRecipe recipe;
    int16_t ref;
    int32_t size = 0, got;
    int reason = kTsReadFailed;
    if (FSpOpenDF(spec, fsRdPerm, &ref) != noErr)
        return kTsReadFailed;
    if (GetEOF(ref, &size) == noErr) {
        got = size;
        if (size <= 0 || size > kTpMax)
            reason = kTsNotShared;
        else if (FSRead(ref, &got, (uint8_t *)text) == noErr && got == size)
            reason = tp_parse(text, size, &recipe) ? kTsDone : kTsNotShared;
    }
    (void)FSClose(ref);
    if (reason != kTsDone)
        return reason;

    uint8_t base[kSpNameBytes + 1], before[kSpNameBytes + 1];
    sp_name_copy(base, (const uint8_t *)recipe.base, recipe.base_len);
    for (int i = 0; i <= recipe.base_len; i++)
        g_saved[i] = recipe.base[i];
    read_themes();
    int i = find_theme(base);
    if (i < 0)
        return kTsBaseAbsent;
    uint32_t sum = 0;
    sp_name_copy(before, g_base + 1, g_base[0]);
    sp_name_copy(g_base, theme_name(i) + 1, theme_name(i)[0]);
    reason = base_sum(&sum);
    if (reason != kTsDone) {
        sp_name_copy(g_base, before + 1, before[0]);
        return reason;
    }
    g_current = i;
    g_top = ts_scroll(g_top, g_current, g_count);
    ts_recipe_take(&recipe, &g_colors, &g_name, &g_strength);
    check_text();
    return ts_base_notice(sum, recipe.basesum);
}

static void open_shared(void)
{
    static StandardFileReply reply;
    StandardGetFile(0, -1 /* every type: a transfer may lose it */, 0, &reply);
    if (reply.good)
        g_message = take_shared(&reply.file);
    SetPort(g_window);
    redraw(kTsHeight);
}

/* "Save for Sharing": the file operations of ts_share. */
static const StandardFileReply *g_share;  /* the file the user named */
static FSSpec g_share_new, g_share_old;   /* beside it: what is being written, what is replaced */

/* *spec: the first "Theming Studio New 1" (or "Old") beside the target that is not taken; 0 or -1. */
static int share_beside(FSSpec *spec, const char *word)
{
    uint8_t name[kSpNameBytes + 1];
    sp_name_copy(name, (const uint8_t *)word + 1, (uint8_t)word[0]);
    for (int digit = '1'; digit <= '9'; digit++) {
        name[name[0]] = (uint8_t)digit;
        OSErr err = FSMakeFSSpec(g_share->file.vRefNum, g_share->file.parID, name, spec);
        if (err == noErr)
            continue; /* left from an earlier time: not ours to replace */
        return err == fnfErr ? 0 : -1;
    }
    return -1;
}

static int ts_io_share_is_ours(void)
{
    FInfo info;
    return FSpGetFInfo(&g_share->file, &info) == noErr && info.type == FOURCC('T', 'h', 'S', 'h');
}

static int ts_io_share_create(void)
{
    if (share_beside(&g_share_new, "\x14" "Theming Studio New 1") != 0)
        return -1;
    OSErr err = FSpCreate(&g_share_new, FOURCC('T', 'h', 'S', 't'), FOURCC('T', 'h', 'S', 'h'), g_share->script);
    return err == noErr ? 0 : -1;
}

static int ts_io_share_write(const uint8_t *text, long n)
{
    int16_t ref;
    int32_t got = (int32_t)n;
    if (FSpOpenDF(&g_share_new, fsRdWrPerm, &ref) != noErr)
        return -1;
    int ok = FSWrite(ref, &got, text) == noErr && got == (int32_t)n && SetEOF(ref, got) == noErr;
    ok = FSClose(ref) == noErr && ok;
    ok = FlushVol(0, g_share_new.vRefNum) == noErr && ok;
    return ok ? 0 : -1;
}

static long ts_io_share_read(uint8_t *buf, long max)
{
    int16_t ref;
    int32_t got = (int32_t)max;
    if (FSpOpenDF(&g_share_new, fsRdPerm, &ref) != noErr)
        return -1;
    int ok = FSRead(ref, &got, buf) == noErr;
    ok = FSClose(ref) == noErr && ok;
    return ok ? got : -1;
}

static int ts_io_share_set_aside(void)
{
    if (share_beside(&g_share_old, "\x14" "Theming Studio Old 1") != 0)
        return -1;
    return FSpRename(&g_share->file, g_share_old.name) == noErr ? 0 : -1;
}

static int ts_io_share_put_back(void)
{
    int err = FSpRename(&g_share_old, g_share->file.name) == noErr ? 0 : -1;
    (void)FlushVol(0, g_share_old.vRefNum);
    return err;
}

static int ts_io_share_take(void)
{
    if (FSpRename(&g_share_new, g_share->file.name) != noErr)
        return -1;
    (void)FlushVol(0, g_share_new.vRefNum);
    return 0;
}

static void ts_io_share_remove_new(void)
{
    (void)FSpDelete(&g_share_new);
    (void)FlushVol(0, g_share_new.vRefNum);
}

static void ts_io_share_remove_old(void)
{
    (void)FSpDelete(&g_share_old);
    (void)FlushVol(0, g_share_old.vRefNum);
}

static void save_shared(void)
{
    static StandardFileReply reply;
    static TpRecipe recipe;
    static char text[kTpMax];
    uint8_t suggested[kSpNameBytes + 1];
    uint32_t sum = 0;
    int n = -1;
    int reason = !g_folder || g_current < 0 ? kTsNoBase : base_sum(&sum);
    if (reason == kTsDone && ts_recipe_of(&recipe, g_name.text, g_name.len, g_base, sum, &g_colors, g_strength))
        n = tp_write(&recipe, text);
    if (reason == kTsDone && n < 0)
        reason = kTsBadName;
    if (reason == kTsDone) {
        reason = -1; /* cancelled: nothing to say */
        sp_name_copy(suggested, (const uint8_t *)g_name.text, g_name.len);
        StandardPutFile((const uint8_t *)"\x14" "Save for Sharing as:", suggested, &reply);
        if (reply.good) {
            static uint8_t back[kTpMax];
            g_share = &reply;
            reason = ts_share((const uint8_t *)text, n, reply.replacing, back);
            int len = reply.file.name[0] > kTsNameMax ? kTsNameMax : reply.file.name[0];
            for (int i = 0; i < len; i++)
                g_saved[i] = (char)reply.file.name[i + 1];
            g_saved[len] = 0;
        }
    }
    g_message = reason;
    read_themes();
    SetPort(g_window);
    redraw(kTsHeight);
}

static int sp_panel_menu(int item)
{
    if (item != kFileOpenShared && item != kFileSaveShared)
        return 1;
    SetPort(g_window);
    small_font(0);
    if (item == kFileOpenShared)
        open_shared();
    else
        save_shared();
    return 0;
}

/* Follows the mouse on a push button until it goes up; 1 if it went up on it. */
static int track_button(int left, int top, int right, int bottom, const char *title, int ring)
{
    Point p;
    int inside = 1;
    draw_button(left, top, right, bottom, title, 1, ring);
    while (StillDown()) {
        GetMouse(&p);
        int now = ts_inside(p.h, p.v, left, top, right, bottom);
        if (now != inside) {
            inside = now;
            draw_button(left, top, right, bottom, title, inside, ring);
        }
    }
    draw_button(left, top, right, bottom, title, 0, ring);
    return inside;
}

static void sp_panel_click(int h, int v)
{
    int i;
    if ((i = ts_row_at(h, v, g_top, g_count)) >= 0) {
        choose_theme(i);
    } else if (g_count > kTsRows &&
               ts_inside(h, v, kTsArrowLeft, kTsArrowMid - kSpArrowHigh, kTsArrowLeft + kSpArrowWide,
                         kTsArrowMid + kSpArrowHigh)) {
        choose_theme(g_current + (v < kTsArrowMid ? -1 : 1));
    } else if ((i = ts_applies_at(h, v)) >= 0) {
        SpControl c = {kTsAppliesLeft[i], kTsAppliesMid, kTsAppliesWide[i], kTsAppliesName[i]};
        if (sp_track(&c, i == g_applies)) {
            g_applies = i;
            redraw(kTsHeight);
        }
    } else if ((i = ts_swatch_at(h, v)) >= 0) {
        choose_color(i, ts_color(0));
    } else if (ts_inside(h, v, kTsOriginalLeft, kTsOtherTop, kTsOriginalRight, kTsOtherBottom)) {
        if (track_button(kTsOriginalLeft, kTsOtherTop, kTsOriginalRight, kTsOtherBottom, "Original", 0))
            choose_color(kTsOriginal, ts_color(0));
    } else if (ts_inside(h, v, kTsScreenLeft, kTsScreenMid - 8, kTsScreenLeft + kTsScreenWide, kTsScreenMid + 8)) {
        if (!screen_is_small()) {
            g_screen256 = !g_screen256;
            redraw(kTsHeight);
        }
    } else if (ts_inside(h, v, kTsOtherLeft, kTsOtherTop, kTsOtherRight, kTsOtherBottom)) {
        if (track_button(kTsOtherLeft, kTsOtherTop, kTsOtherRight, kTsOtherBottom, "Other\xC9", 0))
            pick_other();
    } else if ((i = ts_strength_at(h, v)) >= 0) {
        SpControl c = {kTsStrengthLeft[i], kTsStrengthMid, 76, kTsStrengthName[i]};
        if (sp_track(&c, kTsStrength[i] == g_strength)) {
            g_strength = kTsStrength[i];
            changed();
        }
    } else if (ts_inside(h, v, kTsNameLeft, kTsNameTop, kTsNameRight, kTsNameBottom)) {
        ts_name_select_all(&g_name);
        draw_name();
    } else if (ts_inside(h, v, kTsMakeLeft, kTsMakeTop, kTsMakeRight, kTsMakeBottom)) {
        if (track_button(kTsMakeLeft, kTsMakeTop, kTsMakeRight, kTsMakeBottom, "Make Theme", 1))
            make_theme();
    }
}

static void sp_panel_key(uint8_t c)
{
    SetPort(g_window);
    small_font(0);
    face_back();
    if (c == kKeyReturn || c == kKeyEnter) {
        make_theme();
    } else if (c == kKeyUp || c == kKeyDown) {
        choose_theme(g_current + (c == kKeyUp ? -1 : 1));
    } else if (ts_name_key(&g_name, c)) {
        if (g_message >= 0)
            changed();
        else
            draw_name();
    }
}

void ThemingStudioMain(void)
{
    ts_colors_start(&g_colors);
    ts_name_default(&g_name, kTsOriginal);
    sp_run(kTitle, kTsHeight);
}
