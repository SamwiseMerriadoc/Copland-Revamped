/*
 * Host test of what "Extensions Manager" decides (source/copland/system/extensions_manager_logic.h): the
 * kind and size of an item, the items that stay switched on, the merged and sorted list of the two
 * folders and its limit, the scroll bar's arithmetic, the order in which a restart is tried, and that the
 * window can be drawn.
 *
 * Not run by ctest:
 *   test_extensions_manager_host --mvg FONT_TTF OUT.mvg  an ImageMagick drawing of the window with a
 *                                                        sample list, at 1:1
 */
#define _CRT_SECURE_NO_WARNINGS
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* ---- the primitives of the drawing rules, as MVG ---- */
static FILE *gOut; /* NULL: nothing is written */
static int gLevel, gSmall;
static size_t gDrawn;
static int gGreyPieces, gBlackPieces; /* boxes painted inside the first row's check box */
static char gFaceWords[256]; /* the texts in the face's text colour, one a line */
static int gFaceInk, gGreyBoxes; /* boxes painted a fixed grey DDDDDD */

static void em_set(int level)
{
    gLevel = level;
    gFaceInk = 0;
}

static void em_face_ink(void)
{
    gLevel = 0; /* as in the default theme */
    gFaceInk = 1;
}

static int em_mono(void)
{
    return 0;
}

static void em_box(int top, int left, int bottom, int right)
{
    gDrawn++;
    gGreyBoxes += gLevel == 0xDD;
    /* 68, 16: kEmListTop, kEmCheckLeft (checked in test_check_drawing) */
    if (top > 68 + 1 && bottom <= 68 + 16 && left >= 16 && right <= 16 + 12) {
        gGreyPieces += gLevel == 0x88;
        gBlackPieces += gLevel == 0;
    }
    if (!gOut)
        return;
    fprintf(gOut, "stroke none fill #%02X%02X%02X rectangle %.2f,%.2f %.2f,%.2f\n", (unsigned)gLevel,
            (unsigned)gLevel, (unsigned)gLevel, left - 0.45, top - 0.45, right - 0.55, bottom - 0.55);
}

static void em_frame(int top, int left, int bottom, int right)
{
    em_box(top, left, top + 1, right);
    em_box(bottom - 1, left, bottom, right);
    em_box(top, left, bottom, left + 1);
    em_box(top, right - 1, bottom, right);
}

static void em_round(int top, int left, int bottom, int right)
{
    gDrawn++;
    if (gOut)
        fprintf(gOut, "fill none stroke #%02X%02X%02X stroke-width 1 roundrectangle %d,%d %d,%d 5,5\n",
                (unsigned)gLevel, (unsigned)gLevel, (unsigned)gLevel, left, top, right - 1, bottom - 1);
}

static void em_small(int flag)
{
    gSmall = flag;
}

/* The preview has one font: the small one is it at 10 points, smoothed to stay readable. A string too wide
 * for `width` is cut at 5 pixels a character; the program measures it instead. */
static void em_text(int h, int v, const char *s, int align, int width)
{
    size_t n = strlen(s), most = width ? (size_t)width / 5 : n;
    gDrawn++;
    if (gFaceInk) {
        size_t at = strlen(gFaceWords);
        snprintf(gFaceWords + at, sizeof gFaceWords - at, "%s\n", s);
    }
    if (!gOut)
        return;
    fprintf(gOut, "stroke none fill #%02X%02X%02X font-size %d text-antialias %d text-anchor %s text %d,%d '",
            (unsigned)gLevel, (unsigned)gLevel, (unsigned)gLevel, gSmall ? 10 : 12, gSmall,
            align == 2 ? "end" : align == 1 ? "middle" : "start", h, v);
    for (size_t i = 0; i < n && i < most; i++) {
        unsigned char c = (unsigned char)s[i];
        if (n > most && i + 1 == most) {
            fputs("\xE2\x80\xA6", gOut); /* ellipsis */
            break;
        }
        if (c == '\'' || c == '\\')
            fputc('\\', gOut);
        fputc(c < 0x80 ? c : '?', gOut); /* the sample names are ASCII */
    }
    fprintf(gOut, "'\n");
}

/* panel_kit.h's draw_art() with its kPalette, pixel by pixel */
static void em_art(const uint8_t *art, int left, int top)
{
    static const uint8_t palette[12][3] = {{0, 0, 0},       {0, 0, 0},       {255, 255, 255}, {221, 221, 221},
                                           {170, 170, 170}, {102, 102, 102}, {255, 238, 34},  {221, 153, 0},
                                           {204, 0, 0},     {51, 68, 187},   {153, 170, 238}, {34, 153, 68}};
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++) {
            int index = (art[y * 16 + x / 2] >> ((x & 1) ? 0 : 4)) & 15;
            if (index > 0 && index < 12 && gOut)
                fprintf(gOut, "stroke none fill #%02X%02X%02X rectangle %.2f,%.2f %.2f,%.2f\n", palette[index][0],
                        palette[index][1], palette[index][2], left + x - 0.45, top + y - 0.45, left + x + 0.45,
                        top + y + 0.45);
        }
}

#define EM_DRAW_RULES
#include "../../source/copland/system/extensions_manager_logic.h"

/* ---- the primitives of the restart rules, as stubs that record the tries ---- */
static char gTries[64];
static int gSendResult[2], gLaunchResult, gSends;

static int em_send_restart(uint32_t eventClass)
{
    size_t at = strlen(gTries);
    snprintf(gTries + at, sizeof gTries - at, "%c%c%c%c ", (int)(eventClass >> 24), (int)(eventClass >> 16) & 255,
             (int)(eventClass >> 8) & 255, (int)eventClass & 255);
    return gSendResult[gSends++ & 1];
}

static int em_launch_helper(void)
{
    size_t at = strlen(gTries);
    snprintf(gTries + at, sizeof gTries - at, "launch ");
    return gLaunchResult;
}

#define EM_RESTART_RULES
#include "../../source/copland/system/extensions_manager_logic.h"

static int gChecks, gFailures;
#ifdef _MSC_VER
/* constant CHECK()s are meant */
#pragma warning(disable : 4127)
#endif

#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static EmList gList;

static int add(const char *name, uint32_t type, uint32_t creator, uint32_t data, uint32_t rsrc, int enabled,
               int folder)
{
    return em_add(&gList, (const uint8_t *)name, (int)strlen(name), type, creator, data, rsrc, enabled, folder);
}

static int row_is(int row, const char *name, int enabled)
{
    const EmItem *it = em_row(&gList, row);
    return it->name[0] == strlen(name) && memcmp(it->name + 1, name, it->name[0]) == 0 && it->enabled == enabled;
}

static void test_kinds(void)
{
    static const struct {
        uint32_t type;
        const char *kind;
    } want[] = {
        {EM_CODE('a', 'p', 'p', 'e'), "Background program"}, {EM_CODE('A', 'P', 'P', 'L'), "Program"},
        {EM_CODE('p', 'd', 'v', 'r'), "Printer driver"},     {EM_CODE('p', 'e', 'x', 't'), "Printing extension"},
        {EM_CODE('d', 'i', 'c', 't'), "Dictionary"},         {EM_CODE('s', 'h', 'l', 'b'), "Library"},
        {EM_CODE('?', '?', '?', '?'), "Document"},           {EM_CODE('a', 'p', 'p', 'l'), "Document"},
        {0, "Document"},
    };
    for (size_t i = 0; i < sizeof want / sizeof want[0]; i++)
        CHECK(strcmp(em_kind(want[i].type, 0), want[i].kind) == 0);
    CHECK(strcmp(em_kind(0, 1), "Folder") == 0 && strcmp(em_kind(EM_CODE('a', 'p', 'p', 'e'), 1), "Folder") == 0);
}

static void test_required(void)
{
    EmItem it;
    memset(&it, 0, sizeof it);
    it.type = EM_CODE('a', 'p', 'p', 'e');
    it.creator = EM_CODE('?', '?', '?', '?');
    CHECK(em_required(&it));
    it.type = EM_CODE('A', 'P', 'P', 'L');
    CHECK(!em_required(&it));
    it.creator = EM_CODE('d', 'a', 'm', 's');
    CHECK(em_required(&it));
    it.folder = 1;
    CHECK(!em_required(&it));
    it.folder = 0;
    it.type = EM_CODE('p', 'd', 'v', 'r');
    it.creator = EM_CODE('I', 'W', 'I', 'I');
    CHECK(!em_required(&it));
    /* locked (grey, cannot be switched off) only when required and on */
    it.enabled = 1;
    CHECK(!em_locked(&it));
    it.type = EM_CODE('a', 'p', 'p', 'e');
    CHECK(em_locked(&it));
    it.enabled = 0;
    CHECK(em_required(&it) && !em_locked(&it)); /* off: may be switched on */
}

/* The check box of the only row as drawn: how many dark-grey and black pieces. */
static void count_check(uint32_t type, int enabled, int *grey, int *black)
{
    em_clear(&gList);
    add("x", type, 0, 0, 0, enabled, 0);
    em_sort(&gList);
    gGreyPieces = gBlackPieces = 0;
    em_draw_list(&gList, 0);
    *grey = gGreyPieces;
    *black = gBlackPieces;
}

static void test_check_drawing(void)
{
    const uint32_t appe = EM_CODE('a', 'p', 'p', 'e'), dict = EM_CODE('d', 'i', 'c', 't');
    int grey, black;
    CHECK(kEmListTop == 68 && kEmCheckLeft == 16 && kEmCheckSize == 12); /* as em_box() assumes */
    /* a box is four sides; a cross is two pieces in each of eight lines */
    count_check(dict, 1, &grey, &black);
    CHECK(grey == 0 && black == 4 + 16);
    count_check(dict, 0, &grey, &black);
    CHECK(grey == 0 && black == 4);
    count_check(appe, 1, &grey, &black); /* required and on: grey, checked */
    CHECK(grey == 4 + 16 && black == 0);
    count_check(appe, 0, &grey, &black); /* required and off: an ordinary empty box */
    CHECK(grey == 0 && black == 4);
}

static int size_is(uint32_t data, uint32_t rsrc, int folder, const char *want)
{
    EmItem it;
    char out[16];
    memset(&it, 0, sizeof it);
    it.data_len = data;
    it.rsrc_len = rsrc;
    it.folder = (uint8_t)folder;
    em_format_size(out, &it);
    return strcmp(out, want) == 0;
}

static void test_sizes(void)
{
    CHECK(size_is(0, 0, 0, "0K"));
    CHECK(size_is(1, 0, 0, "1K") && size_is(0, 1, 0, "1K"));
    CHECK(size_is(1024, 0, 0, "1K") && size_is(1025, 0, 0, "2K"));
    CHECK(size_is(512, 512, 0, "1K") && size_is(512, 513, 0, "2K")); /* rounded up once, on the sum */
    CHECK(size_is(8672, 444, 0, "9K"));
    CHECK(size_is(5234839, 648, 0, "5113K"));
    CHECK(size_is(0x7FFFFFFFu, 0x7FFFFFFFu, 0, "4194304K"));
    CHECK(size_is(100, 100, 1, "-"));
}

static void test_sorting_and_merging(void)
{
    em_clear(&gList);
    /* as the two folders are read: Extensions, then Extensions (Disabled) */
    add("beta", 0, 0, 0, 0, 1, 0);
    add("Delta", 0, 0, 0, 0, 1, 0);
    add("Same Name", 0, 0, 0, 0, 1, 0);
    add("Alpha 2", 0, 0, 0, 0, 0, 0);
    add("same name", 0, 0, 0, 0, 0, 0);
    add("Alpha", 0, 0, 0, 0, 0, 0);
    add("charlie", 0, 0, 0, 0, 0, 0);
    em_sort(&gList);
    CHECK(gList.count == 7);
    CHECK(row_is(0, "Alpha", 0));
    CHECK(row_is(1, "Alpha 2", 0)); /* the shorter of two that begin alike first */
    CHECK(row_is(2, "beta", 1));
    CHECK(row_is(3, "charlie", 0));
    CHECK(row_is(4, "Delta", 1));
    CHECK(row_is(5, "Same Name", 1)); /* both shown, the switched-on one first */
    CHECK(row_is(6, "same name", 0));
    /* the same with the disabled one read first */
    em_clear(&gList);
    add("Twin", 0, 0, 0, 0, 0, 0);
    add("Twin", 0, 0, 0, 0, 1, 0);
    em_sort(&gList);
    CHECK(row_is(0, "Twin", 1) && row_is(1, "Twin", 0));
    em_clear(&gList);
    add("A name of more than thirty-one characters", 0, 0, 0, 0, 1, 0);
    CHECK(em_row(&gList, 0)->name[0] == kEmNameBytes);
}

static void test_limit(void)
{
    char name[24];
    em_clear(&gList);
    for (int i = 0; i < kEmMaxItems; i++) {
        snprintf(name, sizeof name, "item %03d", kEmMaxItems - 1 - i);
        CHECK(add(name, 0, 0, 0, 0, i < 200, 0) == 1);
    }
    CHECK(gList.count == 256);
    CHECK(add("one more", 0, 0, 0, 0, 1, 0) == 0 && gList.count == 256);
    em_sort(&gList);
    CHECK(row_is(0, "item 000", 0) && row_is(255, "item 255", 1));
    for (int i = 1; i < gList.count; i++)
        CHECK(em_compare(em_row(&gList, i - 1), em_row(&gList, i)) < 0);
}

static void test_scrolling(void)
{
    CHECK(em_max_top(0) == 0 && em_max_top(14) == 0 && em_max_top(15) == 1 && em_max_top(256) == 242);
    CHECK(em_clamp_top(-3, 20) == 0 && em_clamp_top(99, 20) == 6 && em_clamp_top(5, 0) == 0);
    CHECK(em_thumb_offset(0, 0, kEmTravel) == 0 && em_thumb_offset(3, 14, kEmTravel) == 0);
    CHECK(em_thumb_offset(0, 15, kEmTravel) == 0 && em_thumb_offset(1, 15, kEmTravel) == kEmTravel);
    CHECK(em_thumb_offset(121, 256, kEmTravel) == (kEmTravel + 1) / 2);
    CHECK(em_thumb_offset(242, 256, kEmTravel) == kEmTravel);
    CHECK(em_top_at(-5, 256, kEmTravel) == 0 && em_top_at(9999, 256, kEmTravel) == 242);
    CHECK(em_top_at(0, 0, kEmTravel) == 0 && em_top_at(kEmTravel, 14, kEmTravel) == 0);
    CHECK(em_top_at(kEmTravel, 15, kEmTravel) == 1);
    for (int top = 0; top <= em_max_top(100); top++) /* a thumb not moved does not scroll */
        CHECK(em_top_at(em_thumb_offset(top, 100, kEmTravel), 100, kEmTravel) == top);
    /* the parts; no bar for 14 items, one for 15 */
    CHECK(em_bar_part(kEmListTop, 0, 0) == kEmPartNone && em_bar_part(kEmListTop, 0, 14) == kEmPartNone);
    CHECK(em_bar_part(kEmListTop, 0, 15) == kEmPartUp && em_bar_part(kEmListBottom - 1, 0, 15) == kEmPartDown);
    CHECK(em_bar_part(kEmListTop - 1, 0, 15) == kEmPartNone && em_bar_part(kEmListBottom, 0, 15) == kEmPartNone);
    CHECK(em_bar_part(kEmTrackTop, 0, 15) == kEmPartThumb);
    CHECK(em_bar_part(kEmTrackTop + kEmThumb, 0, 15) == kEmPartPageDown);
    CHECK(em_bar_part(kEmTrackTop, 1, 15) == kEmPartPageUp);
    CHECK(em_bar_part(kEmTrackBottom - 1, 1, 15) == kEmPartThumb);
    CHECK(em_scrolled(kEmPartUp, 0, 100) == 0 && em_scrolled(kEmPartDown, 0, 100) == 1);
    CHECK(em_scrolled(kEmPartPageDown, 0, 100) == 13 && em_scrolled(kEmPartPageUp, 40, 100) == 27);
    CHECK(em_scrolled(kEmPartPageDown, 80, 100) == 86 && em_scrolled(kEmPartDown, 1, 15) == 1);
    CHECK(em_scrolled(kEmPartThumb, 4, 100) == 4);
    /* the check boxes */
    CHECK(em_check_at(kEmCheckLeft, kEmListTop + 1, 0, 3) == 0);
    CHECK(em_check_at(kEmCheckLeft, kEmListTop + 1 + 2 * kEmRowHeight, 5, 30) == 7);
    CHECK(em_check_at(kEmCheckLeft, kEmListTop + 1 + 3 * kEmRowHeight, 0, 3) == -1);
    CHECK(em_check_at(kEmNameLeft, kEmListTop + 1, 0, 3) == -1 && em_check_at(kEmCheckLeft, kEmListTop, 0, 3) == -1);
    CHECK(em_check_at(kEmCheckLeft, kEmListBottom - 1, 0, 30) == -1);
}

static int restart_is(int fndr, int upper, int launch, int result, const char *tries)
{
    gSendResult[0] = fndr;
    gSendResult[1] = upper;
    gLaunchResult = launch;
    gSends = 0;
    gTries[0] = 0;
    return em_restart() == result && strcmp(gTries, tries) == 0;
}

static void test_restart(void)
{
    CHECK(restart_is(0, 0, 0, 0, "fndr "));
    CHECK(restart_is(-600, 0, 0, 0, "fndr FNDR "));
    CHECK(restart_is(-600, -1708, 0, 0, "fndr FNDR launch "));
    CHECK(restart_is(-1, -1, -43, -43, "fndr FNDR launch "));
}

/* What the Extensions folder of the Power Mac 7500 disk holds (sizes of its two forks; those of QuickDraw
 * GX OT Support are made up), with two drivers switched off and a folder that is made up. */
static void sample(void)
{
    const uint32_t appe = EM_CODE('a', 'p', 'p', 'e'), pdvr = EM_CODE('p', 'd', 'v', 'r'),
                   dict = EM_CODE('d', 'i', 'c', 't'), none = EM_CODE('?', '?', '?', '?');
    em_clear(&gList);
    add("character.dic", dict, EM_CODE('a', 'p', 'p', 'b'), 326266, 652, 1, 0);
    add("Control Panels Startup", appe, EM_CODE('S', 'M', 'o', 'n'), 8672, 444, 1, 0);
    add("DesktopServer", EM_CODE('A', 'P', 'P', 'L'), EM_CODE('d', 'a', 'm', 's'), 37492, 1059, 1, 0);
    add("grammar.data", none, none, 42044, 649, 1, 0);
    add("grammarNum.data", none, none, 1912, 794, 1, 0);
    add("ImageWriter GX", pdvr, EM_CODE('I', 'W', 'I', 'I'), 41632, 27462, 1, 0);
    add("kanji.dic", dict, EM_CODE('a', 'p', 'p', 'b'), 5234839, 648, 1, 0);
    add("LaserWriter GX", pdvr, EM_CODE('L', 'W', 'R', 'W'), 27904, 68682, 1, 0);
    add("NotificationServer", appe, none, 29920, 4096, 1, 0);
    add("PDDMaker GX", pdvr, EM_CODE('P', 'D', 'D', 'M'), 30672, 20480, 1, 0);
    add("PrinterShare GX", EM_CODE('A', 'P', 'P', 'L'), EM_CODE('P', 't', 'S', 'r'), 120016, 3620, 1, 0);
    add("QuickDraw GX OT Support", EM_CODE('p', 'e', 'x', 't'), none, 12000, 2000, 1, 0);
    add("CustomWriter GX", pdvr, EM_CODE('c', 'u', 'W', 'R'), 14928, 18157, 0, 0);
    add("ImageWriterLQ GX", pdvr, EM_CODE('i', 'w', 'l', 'q'), 50816, 35492, 0, 0);
    add("Spare items", 0, 0, 0, 0, 0, 1);
    em_sort(&gList);
}

static void test_drawing(void)
{
    gOut = NULL;
    sample();
    gDrawn = 0;
    em_draw_window(&gList, 0);
    CHECK(gDrawn > 100);
    em_draw_list(&gList, em_max_top(gList.count));
    em_clear(&gList);
    em_draw_window(&gList, 0);
    gDrawn = 0; /* no memory for the list: the window is still drawn */
    gFaceWords[0] = 0;
    gGreyBoxes = 0;
    em_draw_window(NULL, 0);
    CHECK(gDrawn > 10);
    /* on the face: the name and the column heads; the button's own face is the one fixed grey */
    CHECK(strcmp(gFaceWords, "Extensions Manager\nOn\nName\nSize\nKind\n") == 0 && gGreyBoxes == 1);
}

static int preview(const char *font, const char *path)
{
    gOut = fopen(path, "w");
    if (!gOut) {
        printf("cannot write %s\n", path);
        return 1;
    }
    sample();
    fprintf(gOut, "viewbox 0 0 %d %d\nfont '%s'\nfont-size 12\ntext-antialias 0\n", kEmWidth, kEmHeight, font);
    em_set(0xDD);
    em_box(0, 0, kEmHeight, kEmWidth);
    em_draw_window(&gList, 0);
    return fclose(gOut) == 0 ? 0 : 1;
}

int main(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "--mvg") == 0)
        return preview(argv[2], argv[3]);
    test_kinds();
    test_required();
    test_sizes();
    test_sorting_and_merging();
    test_limit();
    test_scrolling();
    test_restart();
    test_drawing();
    test_check_drawing();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
