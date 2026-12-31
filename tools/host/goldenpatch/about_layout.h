/* about_layout.h — where the text of the About This Macintosh window goes (B4 batch 21). Pure functions, no I/O:
 * goldenpatch's op finder_about_layout (stage4b.c) and its host test both include this file.
 *
 * The window is the Finder's list view of its process list (TProcessList); the top part is the view template 'fvew'
 * 4000 (no built-in memory line) or 4001 (with one): a header of fixed items above the program list, which scrolls
 * on its own. Item rectangles are (top, left, bottom, right) in the template's own dots, origin at the window's
 * content corner. The old top part is 71 dots high (4001: 83); the new one is 71 + delta.
 *
 * Text is set in the window's font, Geneva 9. WIDTHS below are its advance widths for the characters 0x20..0x7E, read
 * from the font's own NFNT (ID 2637 of the "Geneva" font file of the D11E4 System) and confirmed against a real
 * picture of the window: the window's text "Largest Unused Block:", drawn with these widths and the font's bitmap,
 * differs from the screenshot in 0 dots. (Only these 95 small integers are kept here; no font data.)
 *
 * The layout (all numbers are template dots; x = 191 is the right column, 281 its second half, 362 its edge):
 *   left column, under the machine's name (27..39):  three lines at tops 40, 52, 64, x = 52:
 *       "Reworked & Restored by" / "Copland Revamped Project," / "2026-2027"
 *   right column:  row 12: "System Software" + the version (unchanged);
 *       row 25: "Revamped Version:" at 191 and, at 281, "Beta 4 Appalachia" (the version, a space, the stage name) when
 *               that is narrower than the 95 dots from 281 to 376 by at least AL_PAD, else (the name is too wide,
 *               "The Fix-Up Edition") THREE lines: "Beta 4" at row 25, the name at row 38 (at 281 if it fits there, else
 *               at 191, where it has 185 dots), the batch at row 51;
 *       then Apple's copyright line, then one line "<What> by <Name>" for each entry of the credits table (which has no
 *       entry today, so there is no such line);
 *       the batch ("Batch 21") is at 281 under the version in the one-line case at row 38.
 *   Total Memory, Largest Unused Block, the list and the window's lower edge move down by delta, so that the lower of
 *   the two columns (the last credit line or, without credits, the copyright line on the right; "2026-2027" on the left,
 *   which ends at 76) ends at least 8 dots above the old row at 55 + delta. The list keeps its height.
 * Collisions: the machine's name stays where it was (27..39, x 52..175); the left lines (40..76, x 52..188) end left
 * of the right column (x >= 191) and above the memory row (>= 84); right-column rows never share a top. */
#ifndef COPLAND_ABOUT_LAYOUT_H
#define COPLAND_ABOUT_LAYOUT_H

#include <stddef.h>
#include <string.h>

#include "stage_info.h"

#define AL_RIGHT_LEFT 191   /* the right column */
#define AL_RIGHT_MID 281    /* where the value starts under "Revamped Version:" */
#define AL_RIGHT_EDGE 362   /* where Apple's own right column ends */
#define AL_ITEM_RIGHT 376   /* the right edge of every new right-column item: the 4001 view's own row ends there */
#define AL_PAD 8            /* spare dots the Finder needs: it squeezes a text that is within a few dots of its item's width
                             * (live, 2026-12-26: 80 dots in an 81-dot item were condensed; 112 in 123 and 162 in 171 are not) */
#define AL_LEFT_LEFT 52     /* the left column (the machine's name starts here) */
#define AL_LEFT_RIGHT 188   /* its text ends before the right column */
#define AL_ROW 12
#define AL_MEMORY_ROW 55    /* the old top of "Total Memory" and "Largest Unused Block" */
#define AL_GAP 8            /* between the last text row and the moved memory row */
#define AL_MAX_CREDITS 8
#define AL_REVAMPED_LABEL "Revamped Version:"
static const char *const al_left_lines[3] = {"Reworked & Restored by", "Copland Revamped Project,", "2026-2027"};
static const int al_left_tops[3] = {40, 52, 64};

static const unsigned char al_widths[95] = {
    3, 3, 5, 7, 6, 9, 8, 3, 4, 4, 7, 6, 4, 5, 3, 6, 6, 6, 6,
    6, 6, 6, 6, 6, 6, 6, 4, 4, 5, 6, 5, 6, 8, 7, 6, 6, 6, 5,
    5, 6, 6, 3, 6, 6, 5, 8, 6, 6, 6, 6, 6, 6, 6, 6, 6, 8, 6,
    6, 5, 4, 6, 4, 4, 6, 3, 5, 5, 5, 5, 5, 4, 5, 5, 3, 4, 5,
    3, 8, 5, 5, 5, 5, 5, 5, 4, 5, 6, 8, 6, 6, 5, 4, 2, 4, 6,
};

/* The width of s in dots, or -1 when it has a character outside 0x20..0x7E. */
static int al_width(const char *s)
{
    int w = 0;

    for (; *s; s++) {
        if ((unsigned char)*s < 0x20 || (unsigned char)*s > 0x7E)
            return -1;
        w += al_widths[(unsigned char)*s - 0x20];
    }
    return w;
}

typedef struct {
    int three;      /* 0: "Beta 4 <name>" on one line; 1: version, name, batch on three */
    int rev_top;    /* "Revamped Version:" and the version */
    int name_top;   /* three-line case: the stage name's row */
    int name_left;  /* ... and its left edge, 281 or 191 */
    int batch_top;  /* the batch row (its left edge is always 281) */
    int copy_top;   /* Apple's copyright line */
    int cred_top;   /* the first credit line (where it would be, when there is none) */
    int delta;      /* growth of the top part and of the window */
} al_plan;

/* The plan for stage `name` and n credit lines (0 to AL_MAX_CREDITS); NULL, or why not (a message for ch_die). */
static const char *al_make_plan(const char *name, size_t n, al_plan *p)
{
    int w_value, w_name, w_ver, right_end, left_end;
    char one[200];

    memset(p, 0, sizeof *p);
    if (n > AL_MAX_CREDITS)
        return "the number of credit lines is not between 0 and 8";
    if (!name || !*name || strlen(name) > 80)
        return "the stage name is empty or too long";
    w_name = al_width(name);
    w_ver = al_width(CH_STAGE_VERSION);
    if (w_name < 0 || w_ver < 0)
        return "the stage name is not plain ASCII";
    if (w_name + AL_PAD > AL_ITEM_RIGHT - AL_RIGHT_LEFT)
        return "the stage name is wider than the right column of the About window";
    /* not strcpy/strcat: MSVC refuses them (C4996) in a program without _CRT_SECURE_NO_WARNINGS */
    memcpy(one, CH_STAGE_VERSION " ", sizeof CH_STAGE_VERSION);
    memcpy(one + sizeof CH_STAGE_VERSION, name, strlen(name) + 1);
    w_value = al_width(one);
    p->rev_top = 25;
    if (w_value + AL_PAD <= AL_ITEM_RIGHT - AL_RIGHT_MID) {
        p->three = 0;
        p->batch_top = 38;
        p->copy_top = 53;
        p->cred_top = 65;
    } else {
        p->three = 1;
        p->name_top = 38;
        p->name_left = w_name + AL_PAD <= AL_ITEM_RIGHT - AL_RIGHT_MID ? AL_RIGHT_MID : AL_RIGHT_LEFT;
        p->batch_top = 51;
        p->copy_top = 65;
        p->cred_top = 77;
    }
    /* the memory row goes under the lower end of BOTH columns: with no credit line the left one is the lower */
    right_end = p->cred_top + AL_ROW * (int)n;
    left_end = al_left_tops[2] + AL_ROW;
    p->delta = (right_end > left_end ? right_end : left_end) + AL_GAP - AL_MEMORY_ROW;
    return NULL;
}

#endif /* COPLAND_ABOUT_LAYOUT_H */
