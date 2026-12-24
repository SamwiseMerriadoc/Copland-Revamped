/* test_sm_extras_host.c: the decisions of the later parts of "Sounds & Monitors" (sm_extras.h). Asset-free. */
#include <stdio.h>
#include <string.h>

#include "../../source/copland/system/sm_extras.h"

static int checks, failures;

#define CHECK(c, what)                                                                                          \
    do {                                                                                                        \
        checks++;                                                                                               \
        if (!(c)) {                                                                                             \
            failures++;                                                                                         \
            printf("FAIL %s (line %d)\n", what, __LINE__);                                                      \
        }                                                                                                       \
    } while (0)

int main(void)
{
    static const uint32_t ids[4] = { 30, 10, 40, 20 };
    static const uint16_t keys[3] = { 0x0180, 0x0D80, 0x0E80 }, bad[2] = { 0x0180, 0x0180 }, none[2] = { 0x0080, 0x0180 };
    static const uint8_t list[] = "\000\002" "\003Mic" "\002CD";
    uint8_t a[12 + 3 * 4], b[12 + 3 * 4];
    int order[4], i;

    CHECK(sx_tabs(1) == 3 && sx_tabs(2) == 4, "button count");
    CHECK(sx_tab_page(1, 1) == 1 && sx_tab_page(2, 1) == 2, "one monitor: unchanged");
    CHECK(sx_tab_page(0, 2) == 0 && sx_tab_page(1, 2) == 3 && sx_tab_page(2, 2) == 1 && sx_tab_page(3, 2) == 2,
          "Arrange is second");
    CHECK(sx_tab_hit(78, 9, 1) == 0 && sx_tab_hit(222, 20, 1) == -1 && sx_tab_hit(222, 20, 2) == 3, "button hit");
    CHECK(sx_tab_hit(115, 20, 2) == -1 && sx_tab_hit(80, 45, 2) == -1, "between and below");

    sx_number(ids, 4, order);
    CHECK(order[0] == 1 && order[1] == 3 && order[2] == 0 && order[3] == 2, "numbered by id");

    CHECK(sx_startup_possible(keys, 3), "three slots");
    CHECK(!sx_startup_possible(bad, 2) && !sx_startup_possible(none, 2) && !sx_startup_possible(keys, 1),
          "same slot, no slot, one monitor");
    CHECK(sx_startup_index(keys, 3, 0x0D80) == 1 && sx_startup_index(keys, 3, 0x0F80) == -1, "stored screen");

    for (i = 0; i < (int)sizeof a; i++)
        a[i] = 0;
    a[7] = 3, a[9] = 4, a[11] = 8;
    for (i = 0; i < (int)sizeof a; i++)
        b[i] = a[i];
    CHECK(sx_gamma_size(a) == 24, "table size");
    CHECK(sx_gamma_same(a, b, 24), "same table");
    b[23] = 1;
    CHECK(!sx_gamma_same(a, b, 24) && !sx_gamma_same(a, a, 23), "different, short");
    a[7] = 2;
    CHECK(sx_gamma_size(a) == 0, "bad header");
    a[7] = 3;
    CHECK(sx_gamma_usable(a, 24) && sx_gamma_usable(a, 30), "whole table");
    CHECK(!sx_gamma_usable(a, 23) && !sx_gamma_usable(a, 11) && !sx_gamma_usable(a, 0), "cut off table");
    a[9] = 200; /* more entries than the resource holds */
    CHECK(!sx_gamma_usable(a, 24), "header larger than the table");
    a[9] = 4, a[7] = 2;
    CHECK(!sx_gamma_usable(a, 24), "bad header is not used");

    CHECK(sx_pstr_same(list + 2, list + 2) && !sx_pstr_same(list + 2, list + 6), "Pascal strings");
    CHECK(sx_meter(0) == 0 && sx_meter(1) == 1 && sx_meter(128) == 8 && sx_meter(255) == 15 && sx_meter(999) == 15,
          "meter");
    {
        SxPeak p = {0, 0};
        CHECK(sx_peak(&p, 5, 100) == 5, "a rise shows at once");
        CHECK(sx_peak(&p, 0, 110) == 5, "a short drop is not shown");
        CHECK(sx_peak(&p, -1, 500) == 5, "no reading changes nothing");
        CHECK(sx_peak(&p, 0, 130) == 0, "after half a second the lower level shows");
        CHECK(sx_peak(&p, 7, 0xFFFFFFF0u) == 7 && sx_peak(&p, 2, 5) == 7 && sx_peak(&p, 2, 20) == 2,
              "the tick count may wrap");
    }
    CHECK(sx_list_item(list, 9, 1) == 2 && sx_list_item(list, 9, 2) == 6 && sx_list_item(list, 9, 3) == -1, "list");
    CHECK(sx_list_item(list, 8, 2) == -1 && sx_list_item(list, 1, 1) == -1, "cut off list");

    {
        /* ours: one item; the maker's: a text of odd length and a box */
        static const uint8_t own[] = {0, 0, 0, 0, 0, 0, 0, 10, 0, 20, 0, 30, 0, 90, 4, 2, 'O', 'K'};
        static const uint8_t ext[] = {0, 1, 0, 0, 0, 0, 0, 2, 0, 5, 0, 18, 1, 0x2C, 8, 3, 'a', 'b', 'c', 0,
                                      0, 0, 0, 0, 0, 20, 0, 5, 0, 38, 0, 90, 5, 0};
        uint8_t out[128], damaged[sizeof ext];
        SxDitl used;
        int32_t n = sx_ditl_append(own, sizeof own, ext, sizeof ext, 68, out, sizeof out, &used);
        CHECK(n == (int32_t)(sizeof own + sizeof ext - 2), "size");
        CHECK(out[0] == 0 && out[1] == 2, "three items");
        CHECK(out[sizeof own + 5] == 70 && out[sizeof own + 9] == 86 && out[sizeof own + 7] == 5, "moved down");
        CHECK(used.added == 2 && used.right == 300 && used.bottom == 106, "reach");
        CHECK(sx_ditl_append(own, sizeof own, ext, sizeof ext, 68, out, 30, &used) == -1, "too small");
        CHECK(sx_ditl_append(own, sizeof own, ext, 19, 68, out, sizeof out, &used) == -1, "cut short");
        CHECK(sx_ditl_append(own, sizeof own, ext, 1, 68, out, sizeof out, &used) == -1, "no count");
        memcpy(damaged, ext, sizeof ext);
        damaged[15] = 200;
        CHECK(sx_ditl_append(own, sizeof own, damaged, sizeof damaged, 68, out, sizeof out, &used) == -1, "length runs out");
        damaged[15] = 3, damaged[0] = 0xFF, damaged[1] = 0xFF;
        CHECK(sx_ditl_append(own, sizeof own, damaged, sizeof damaged, 68, out, sizeof out, &used) == -1, "no items");
        CHECK(sx_card_failed(1) && sx_card_failed(255) && !sx_card_failed(0) && !sx_card_failed(256) &&
                  !sx_card_failed(-1),
              "failure values");
    }
    printf("Sounds & Monitors extras: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
