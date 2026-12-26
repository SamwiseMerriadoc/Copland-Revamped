/*
 * Host test of what "Launcher" decides and draws (source/copland/system/launcher_panel_logic.h): which items
 * are launched, their order, the letter and cut name of a button, the grid's hit testing, the scroll bar's
 * arithmetic and the window.
 *
 * Not run by ctest:
 *   test_launcher_panel_host --mvg FONT_TTF OUT.mvg  an ImageMagick drawing of the window with six made-up
 *                                                    items, at 1:1
 */
#define _CRT_SECURE_NO_WARNINGS
#include "small_panel_preview.h"
#include "../../source/copland/system/launcher_panel_logic.h"

#define TYPE(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

static LpList gList;

static int add(const char *name, uint32_t type, int folder, int alias)
{
    return lp_add(&gList, (const uint8_t *)name, (int)strlen(name), type, folder, alias);
}

static int place_is(int i, const char *name)
{
    const LpItem *it = lp_item(&gList, i);
    return it->name[0] == strlen(name) && memcmp(it->name + 1, name, it->name[0]) == 0;
}

static void test_items(void)
{
    lp_clear(&gList);
    add("tool", TYPE('A', 'P', 'P', 'L'), 0, 0);
    add("Letter", TYPE('T', 'E', 'X', 'T'), 0, 0);
    add("Folder", TYPE('A', 'P', 'P', 'L'), 1, 0);
    add("alias", TYPE('A', 'P', 'P', 'L'), 0, 1);
    CHECK(gList.items[0].program == 1 && !gList.items[1].program && !gList.items[2].program &&
          !gList.items[3].program);
    lp_clear(&gList);
    add("beta", 0, 0, 0);
    add("Alpha 2", 0, 0, 0);
    add("\x8E" "clair", 0, 0, 0); /* MacRoman: after z, as its byte is */
    add("zulu", 0, 0, 0);
    add("Alpha", 0, 0, 0);
    add("delta", 0, 0, 0);
    add("Charlie", 0, 0, 0);
    lp_sort(&gList);
    CHECK(place_is(0, "Alpha") && place_is(1, "Alpha 2") && place_is(2, "beta") && place_is(3, "Charlie"));
    CHECK(place_is(4, "delta") && place_is(5, "zulu") && place_is(6, "\x8E" "clair"));
    uint32_t sum = lp_sum(&gList);
    CHECK(lp_sum(&gList) == sum);
    add("echo", 0, 0, 0);
    lp_sort(&gList);
    CHECK(lp_sum(&gList) != sum);
    lp_clear(&gList);
    add("A name of more than thirty-one characters", 0, 0, 0);
    CHECK(lp_item(&gList, 0)->name[0] == kSpNameBytes);
    lp_clear(&gList);
    for (int i = 0; i < kLpMaxItems; i++)
        CHECK(add("x", 0, 0, 0) == 1);
    CHECK(add("zzz", 0, 0, 0) == 0 && gList.count == kLpMaxItems); /* after all of them by name */
    CHECK(add("x", 0, 0, 0) == 0);
    CHECK(add("aaa", TYPE('A', 'P', 'P', 'L'), 0, 0) == 1 && gList.count == kLpMaxItems); /* the first by name stay */
    lp_sort(&gList);
    CHECK(place_is(0, "aaa") && lp_item(&gList, 0)->program == 1 && place_is(1, "x") &&
          place_is(kLpMaxItems - 1, "x"));
}

static int fits(const char *name, int width, const char *want)
{
    uint8_t p[kSpNameBytes + 1];
    char out[kSpNameBytes + 1];
    sp_name_copy(p, (const uint8_t *)name, (int)strlen(name));
    sp_fit(out, p, width);
    return strcmp(out, want) == 0;
}

static void test_names(void)
{
    char letter[2];
    sp_small(0); /* 7 pixels a character here */
    CHECK(fits("Short", 70, "Short") && fits("Exactly ten", 77, "Exactly ten"));
    CHECK(fits("Exactly ten", 76, "Exactly t" "\xC9") && fits("abcdef", 21, "ab" "\xC9"));
    CHECK(fits("abcdef", 0, "a" "\xC9") && fits("", 70, "") && fits("a", 0, "a"));
    lp_letter(letter, (const uint8_t *)"\x03" "abc");
    CHECK(strcmp(letter, "A") == 0);
    lp_letter(letter, (const uint8_t *)"\x02" "9z");
    CHECK(strcmp(letter, "9") == 0);
    lp_letter(letter, (const uint8_t *)"");
    CHECK(strcmp(letter, " ") == 0);
}

static void test_grid(void)
{
    for (int at = 0; at < kLpColumns * kLpVisible; at++) {
        int h = lp_left(at % kLpColumns) + kLpCellWidth / 2, v = lp_top(at / kLpColumns) + kLpCellHeight / 2;
        CHECK(lp_cell_at(h, v, 0, 40) == at);
        CHECK(lp_cell_at(h, v, 2, 40) == at + 8);
        CHECK(lp_cell_at(h, v, 0, at) == -1); /* an empty place */
    }
    int l = lp_left(0), t = lp_top(0);
    CHECK(lp_cell_at(l + 2, t + 2, 0, 9) == 0 && lp_cell_at(l + 1, t + 2, 0, 9) == -1);
    CHECK(lp_cell_at(l + 2, t + 1, 0, 9) == -1 && lp_cell_at(l + kLpCellWidth - 2, t + 2, 0, 9) == -1);
    CHECK(lp_cell_at(l + 2, t + kLpCellHeight - 2, 0, 9) == -1 && lp_cell_at(0, 0, 0, 9) == -1);
    CHECK(lp_left(kLpColumns) <= kLpBarLeft + 1 && lp_top(kLpVisible) <= kLpListBottom);
    CHECK(lp_cell_at(kLpBarLeft + 8, t + 20, 0, 40) == -1); /* the scroll bar */
}

static void test_scrolling(void)
{
    CHECK(lp_rows(0) == 0 && lp_rows(1) == 1 && lp_rows(4) == 1 && lp_rows(5) == 2 && lp_rows(13) == 4);
    CHECK(lp_max_top(0) == 0 && lp_max_top(12) == 0 && lp_max_top(13) == 1 && lp_max_top(128) == 29);
    CHECK(lp_clamp_top(-1, 40) == 0 && lp_clamp_top(99, 40) == 7 && lp_clamp_top(3, 4) == 0);
    CHECK(lp_thumb_offset(0, 13) == 0 && lp_thumb_offset(1, 13) == kLpTravel && lp_thumb_offset(5, 4) == 0);
    CHECK(lp_top_at(-9, 40) == 0 && lp_top_at(999, 40) == 7 && lp_top_at(kLpTravel, 12) == 0);
    for (int top = 0; top <= lp_max_top(100); top++)
        CHECK(lp_top_at(lp_thumb_offset(top, 100), 100) == top);
    CHECK(lp_bar_part(kLpListTop, 0, 12) == kLpPartNone && lp_bar_part(kLpListTop, 0, 13) == kLpPartUp);
    CHECK(lp_bar_part(kLpListBottom - 1, 0, 13) == kLpPartDown && lp_bar_part(kLpListBottom, 0, 13) == kLpPartNone);
    CHECK(lp_bar_part(kLpTrackTop, 0, 13) == kLpPartThumb && lp_bar_part(kLpTrackTop, 1, 13) == kLpPartPageUp);
    CHECK(lp_bar_part(kLpTrackTop + kLpThumb, 0, 13) == kLpPartPageDown);
    CHECK(lp_scrolled(kLpPartDown, 0, 40) == 1 && lp_scrolled(kLpPartUp, 0, 40) == 0);
    CHECK(lp_scrolled(kLpPartPageDown, 0, 40) == 2 && lp_scrolled(kLpPartPageDown, 6, 40) == 7);
    CHECK(lp_scrolled(kLpPartPageUp, 5, 40) == 3 && lp_scrolled(kLpPartThumb, 4, 40) == 4);
}

static void sample(int n)
{
    static const char *const names[6] = {"SimpleText", "Jigsaw Puzzle", "Scrapbook",
                                         "A very long document name", "calculator", "Read Me"};
    lp_clear(&gList);
    for (int i = 0; i < n; i++)
        add(names[i % 6], TYPE('A', 'P', 'P', 'L'), 0, 0);
    lp_sort(&gList);
}

static void test_window(void)
{
    sample(6);
    reset_drawn(kLpHeight);
    lp_draw_window(&gList, 0);
    CHECK(gOutside == 0);
    CHECK(strncmp(gWords, "Launcher\nA\nA very long d" "\xC9" "\nC\ncalculator\n", 39) == 0);
    sample(30);
    reset_drawn(kLpHeight);
    lp_draw_window(&gList, lp_max_top(30));
    CHECK(gOutside == 0);
    reset_drawn(kLpHeight);
    lp_draw_window(NULL, 0); /* no memory: the window is still drawn */
    CHECK(gOutside == 0 && strcmp(gWords, "Launcher\n") == 0);
    CHECK(strcmp(gFaceWords, "Launcher\n") == 0); /* a button's words are on its own face */
    CHECK(kLpHeight < 480);
}

int main(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "--mvg") == 0) {
        sample(6);
        if (!preview_open(argv[2], argv[3], kLpHeight))
            return 1;
        lp_draw_window(&gList, 0);
        return fclose(gOut) == 0 ? 0 : 1;
    }
    test_items();
    test_names();
    test_grid();
    test_scrolling();
    test_window();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
