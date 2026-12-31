/* SPDX-License-Identifier: GPL-2.0-or-later */
/* About This Macintosh layout (B4 batch 21): the pure layout rules of tools/host/goldenpatch/about_layout.h and the
 * stage constants of stage_info.h. Asset-free (Rule 17). The expected numbers are typed out here, taken from a real
 * picture of the window (Geneva 9: "Beta 4 Appalachia" is 80 dots wide, "Revamped Version:" 86) and from the
 * approved mock-up of the window (rows 25, 38, 53, 65 of the template). */
#include <stdio.h>
#include <string.h>

#include "../../tools/host/goldenpatch/stage_info.h"
#include "../../tools/host/goldenpatch/about_layout.h"

static int g_bad;

static void expect_int(const char *what, int got, int want)
{
    if (got != want) {
        fprintf(stderr, "FAIL %s: got %d, want %d\n", what, got, want);
        g_bad = 1;
    }
}

static void plan_case(const char *name, size_t n, int three, int copy, int cred, int delta)
{
    al_plan p;
    const char *why = al_make_plan(name, n, &p);

    if (why != NULL) {
        fprintf(stderr, "FAIL plan %s: refused: %s\n", name, why);
        g_bad = 1;
        return;
    }
    expect_int(name, p.three, three);
    expect_int("copyright row", p.copy_top, copy);
    expect_int("first credit row", p.cred_top, cred);
    expect_int("growth", p.delta, delta);
}

int main(void)
{
    al_plan p;

    expect_int("width Beta 4 Appalachia", al_width("Beta 4 Appalachia"), 80);
    expect_int("width Revamped Version:", al_width("Revamped Version:"), 86);
    expect_int("width Reworked & Restored by", al_width("Reworked & Restored by"), 112);
    expect_int("width Copland Revamped Project,", al_width("Copland Revamped Project,"), 123);
    expect_int("width 2026-2027", al_width("2026-2027"), 53);
    expect_int("width Icons by A Contributor", al_width("Icons by A Contributor"), 102);
    expect_int("width Batch 21", al_width("Batch 21"), 40);
    expect_int("width The Fix-Up Edition", al_width("The Fix-Up Edition"), 82);
    expect_int("width non-ASCII", al_width("caf\xE9"), -1);

    /* the constants the window shows must be what the build is */
    expect_int("version text", strcmp(CH_STAGE_VERSION, "Beta 4"), 0);
    expect_int("stage text", strcmp(CH_STAGE_NAME, "Appalachia"), 0);
    expect_int("batch text", strncmp(CH_STAGE_BATCH, "Batch ", 6), 0);

    /* no credit line (the table today): the left column's last line ends at 76 and sets the memory row */
    plan_case(CH_STAGE_NAME, 0, 0, 53, 65, 29);
    plan_case("The Fix-Up Edition", 0, 1, 65, 77, 30);
    /* one line: the approved mock-up (copyright at 53, credits from 65; 30 dots taller with one credit) */
    plan_case(CH_STAGE_NAME, 1, 0, 53, 65, 30);
    plan_case(CH_STAGE_NAME, 2, 0, 53, 65, 42);
    plan_case(CH_STAGE_NAME, 8, 0, 53, 65, 114);
    /* a name that does not fit beside the version: three lines, 12 dots more */
    plan_case("The Fix-Up Edition", 1, 1, 65, 77, 42);
    plan_case("Wilmington", 1, 0, 53, 65, 30); /* 29 + 3 + 49 = 81 dots; fits with the 8 spare dots */
    plan_case("Charlotte Charlotte", 1, 1, 65, 77, 42); /* 85 dots: beside the version only 95 - 8 = 87 are left after "Beta 4 " */
    plan_case("Williams", 1, 0, 53, 65, 30); /* 29 + 3 + 38 = 70 dots */

    /* the three-line name sits at x = 281 when it has 8 spare dots there, else at 191 */
    al_make_plan("The Fix-Up Edition", 1, &p);
    expect_int("three-line name at 281", p.name_left, 281);
    al_make_plan("The Fix-Up Edition Again And More", 1, &p);
    expect_int("wide three-line name at 191", p.name_left, 191);
    expect_int("item right edge", AL_ITEM_RIGHT, 376);
    /* refused, never cut off */
    if (al_make_plan("A Stage Name That Is Far Too Wide For The Right Column Of The Window", 1, &p) == NULL) {
        fprintf(stderr, "FAIL: a name wider than the column was accepted\n");
        g_bad = 1;
    }
    if (al_make_plan(CH_STAGE_NAME, AL_MAX_CREDITS + 1, &p) == NULL) {
        fprintf(stderr, "FAIL: too many credit lines were accepted\n");
        g_bad = 1;
    }
    if (al_make_plan("", 1, &p) == NULL || al_make_plan("Caf\xE9", 1, &p) == NULL) {
        fprintf(stderr, "FAIL: an empty or non-ASCII name was accepted\n");
        g_bad = 1;
    }
    /* the left lines fit their column and end before the right one */
    {
        int k;

        for (k = 0; k < 3; k++)
            if (al_width(al_left_lines[k]) > AL_LEFT_RIGHT - AL_LEFT_LEFT) {
                fprintf(stderr, "FAIL: left line %d too wide\n", k);
                g_bad = 1;
            }
        /* the last left line (top 64, 12 high) ends above the moved memory row of the smallest window */
        al_make_plan(CH_STAGE_NAME, 1, &p);
        expect_int("left lines clear the memory row", al_left_tops[2] + AL_ROW + AL_GAP <= AL_MEMORY_ROW + p.delta, 1);
        /* without credits both columns still end at least AL_GAP above the moved memory row */
        for (k = 0; k < 2; k++) {
            al_make_plan(k ? "The Fix-Up Edition" : CH_STAGE_NAME, 0, &p);
            expect_int("no credits: left column clears the memory row",
                       al_left_tops[2] + AL_ROW + AL_GAP <= AL_MEMORY_ROW + p.delta, 1);
            expect_int("no credits: copyright line clears the memory row",
                       p.copy_top + AL_ROW + AL_GAP <= AL_MEMORY_ROW + p.delta, 1);
        }
        expect_int("label clears the value", AL_RIGHT_LEFT + al_width(AL_REVAMPED_LABEL) < AL_RIGHT_MID, 1);
    }
    if (g_bad)
        return 1;
    printf("about layout: OK\n");
    return 0;
}
