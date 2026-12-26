/*
 * What the host tests of "Mouse" and "General Controls" share: the primitives of small_panel_rules.h, which
 * write an ImageMagick drawing and keep note of what was drawn, the checks both panels make, and the
 * preview's file. Included once by each test, before the panel's drawing rules.
 */
#ifndef COPLAND_SMALL_PANEL_PREVIEW_H
#define COPLAND_SMALL_PANEL_PREVIEW_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _MSC_VER
/* constant CHECK()s are meant; the panels' headers fill small arrays from variables */
#pragma warning(disable : 4127 4204)
#endif

enum { kCharWidth = 7 }; /* the allowed width of a character in the system font */

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static FILE *gOut; /* NULL: nothing is written */
static int gLevel, gSmall;
/* What was drawn since reset_drawn(): every text, one a line; the number of pieces outside the window; the
 * filled selection dots of radio buttons. */
static char gWords[2048];
static int gHeight = 480, gOutside, gDots, gDotLeft, gDotTop, gBoxes;
/* The window's face follows the theme: the words drawn in its text colour, one a line, the number of pieces
 * of it shown again, and the number of boxes painted a fixed grey DDDDDD (drawn objects only). */
static char gFaceWords[2048];
static int gFaceInk, gFaceBoxes, gGreyBoxes;

static void reset_drawn(int height)
{
    gHeight = height;
    gWords[0] = 0;
    gOutside = gDots = gBoxes = 0;
    gFaceWords[0] = 0;
    gFaceInk = gFaceBoxes = gGreyBoxes = 0;
}

static void inside(int top, int left, int bottom, int right)
{
    if (top < 0 || left < 0 || bottom > gHeight || right > 432 || top > bottom || left > right)
        gOutside++;
}

static void sp_set(int level)
{
    gLevel = level;
    gFaceInk = 0;
}

static void sp_ink(void)
{
    gLevel = 0x88;
    gFaceInk = 0;
}

static inline void sp_face_ink(void)
{
    gLevel = 0; /* as in the default theme */
    gFaceInk = 1;
}

static void sp_box(int top, int left, int bottom, int right)
{
    inside(top, left, bottom, right);
    gBoxes++;
    gGreyBoxes += gLevel == 0xDD;
    if (gOut)
        fprintf(gOut, "stroke none fill #%02X%02X%02X rectangle %.2f,%.2f %.2f,%.2f\n", (unsigned)gLevel,
                (unsigned)gLevel, (unsigned)gLevel, left - 0.45, top - 0.45, right - 0.55, bottom - 0.55);
}

static inline void sp_face_box(int top, int left, int bottom, int right)
{
    inside(top, left, bottom, right);
    gFaceBoxes++;
    if (gOut) /* the default theme's face */
        fprintf(gOut, "stroke none fill #DDDDDD rectangle %.2f,%.2f %.2f,%.2f\n", left - 0.45, top - 0.45,
                right - 0.55, bottom - 0.55);
}

static void sp_frame(int top, int left, int bottom, int right)
{
    sp_box(top, left, top + 1, right);
    sp_box(bottom - 1, left, bottom, right);
    sp_box(top, left, bottom, left + 1);
    sp_box(top, right - 1, bottom, right);
}

static void sp_ellipse(int top, int left, int bottom, int right, int filled)
{
    inside(top, left, bottom, right);
    if (!gOut)
        return;
    if (filled)
        fprintf(gOut, "stroke none fill #%02X%02X%02X", (unsigned)gLevel, (unsigned)gLevel, (unsigned)gLevel);
    else
        fprintf(gOut, "fill none stroke #%02X%02X%02X stroke-width 1", (unsigned)gLevel, (unsigned)gLevel,
                (unsigned)gLevel);
    fprintf(gOut, " ellipse %.1f,%.1f %.1f,%.1f 0,360\n", (left + right - 1) / 2.0, (top + bottom - 1) / 2.0,
            (right - left - 1) / 2.0, (bottom - top - 1) / 2.0);
}

static void sp_oval(int top, int left, int bottom, int right)
{
    sp_ellipse(top, left, bottom, right, 0);
}

static void sp_dot(int top, int left, int bottom, int right)
{
    if (right - left == 6) {
        gDots++;
        gDotLeft = left - 3;
        gDotTop = top - 3;
    }
    sp_ellipse(top, left, bottom, right, 1);
}

static void put_words(int h, int v, const char *s, const char *anchor)
{
    if (!gOut)
        return;
    fprintf(gOut, "stroke none fill #%02X%02X%02X font-size %d text-antialias %d text-anchor %s text %d,%d '",
            (unsigned)gLevel, (unsigned)gLevel, (unsigned)gLevel, gSmall ? 10 : 12, gSmall, anchor, h, v);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s; /* the strings are MacRoman, ImageMagick reads UTF-8 */
        if (c == 0xA1) {
            fputs("\xC2\xB0", gOut); /* degree */
            continue;
        }
        if (c == 0xAA) {
            fputs("\xE2\x84\xA2", gOut); /* trade mark */
            continue;
        }
        if (c == 0xC9) {
            fputs("\xE2\x80\xA6", gOut); /* ellipsis */
            continue;
        }
        if (c == 0xD1) {
            fputs("\xE2\x80\x94", gOut); /* em dash */
            continue;
        }
        if (c == '\'' || c == '\\')
            fputc('\\', gOut);
        fputc(c < 0x80 ? c : '?', gOut);
    }
    fprintf(gOut, "'\n");
}

static void keep_words(const char *s)
{
    size_t at = strlen(gWords);
    snprintf(gWords + at, sizeof gWords - at, "%s\n", s);
}

static void sp_text(int h, int v, const char *s, int centre)
{
    int wide = (int)strlen(s) * kCharWidth;
    keep_words(s);
    if (gFaceInk) {
        size_t at = strlen(gFaceWords);
        snprintf(gFaceWords + at, sizeof gFaceWords - at, "%s\n", s);
    }
    /* a centred line is checked at its allowed width, any other from where it begins */
    if (centre)
        inside(v - 12, h - wide / 2, v + 3, h + wide / 2);
    else
        inside(v - 12, h, v + 3, h + 1);
    put_words(h, v, s, centre ? "middle" : "start");
}

/* panel_kit.h's group(): the etched box, its title breaking the top line. */
static void sp_group(int left, int top, int right, int bottom, const char *title)
{
    char gap[80];
    keep_words(title);
    top -= 3;
    sp_set(0xFF);
    sp_frame(top + 1, left + 1, bottom + 1, right + 1);
    sp_set(0x88);
    sp_frame(top, left, bottom, right);
    sp_set(0);
    if (!gOut)
        return;
    snprintf(gap, sizeof gap, " %.31s ", title); /* as the program cuts it */
    fprintf(gOut, "push graphic-context\ntext-undercolor #DDDDDD\n");
    put_words(left + 7, top + 5, gap, "start");
    fprintf(gOut, "pop graphic-context\n");
}

/* panel_kit.h's draw_art() with its kPalette, pixel by pixel */
static void sp_art(const uint8_t *art, int left, int top)
{
    static const uint8_t palette[12][3] = {{0, 0, 0},       {0, 0, 0},       {255, 255, 255}, {221, 221, 221},
                                           {170, 170, 170}, {102, 102, 102}, {255, 238, 34},  {221, 153, 0},
                                           {204, 0, 0},     {51, 68, 187},   {153, 170, 238}, {34, 153, 68}};
    inside(top, left, top + 32, left + 32);
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++) {
            int index = (art[y * 16 + x / 2] >> ((x & 1) ? 0 : 4)) & 15;
            if (index > 0 && index < 12 && gOut)
                fprintf(gOut, "stroke none fill #%02X%02X%02X rectangle %.2f,%.2f %.2f,%.2f\n", palette[index][0],
                        palette[index][1], palette[index][2], left + x - 0.45, top + y - 0.45, left + x + 0.45,
                        top + y + 0.45);
        }
}

static inline void sp_round(int top, int left, int bottom, int right)
{
    inside(top, left, bottom, right);
    if (gOut)
        fprintf(gOut, "fill none stroke #%02X%02X%02X stroke-width 1 roundrectangle %d,%d %d,%d 5,5\n",
                (unsigned)gLevel, (unsigned)gLevel, (unsigned)gLevel, left, top, right - 1, bottom - 1);
}

static inline void sp_small(int flag)
{
    gSmall = flag;
}

/* The allowed width of a string: the program measures it instead. */
static inline int sp_width(const char *s)
{
    return (int)strlen(s) * (gSmall ? 6 : kCharWidth);
}

#define SP_DRAW_RULES
#include "../../source/copland/system/small_panel_rules.h"

/* The disclaimer's lines, joined with single spaces, are the sentence byte for byte; each fits the window. */
static inline void check_disclaimer(const char *const *lines, int n, const char *sentence)
{
    char joined[512];
    size_t at = 0;
    for (int i = 0; i < n; i++) {
        size_t len = strlen(lines[i]);
        CHECK(len > 0 && len <= 63 && (int)len * kCharWidth <= kSpWidth - 16);
        CHECK(lines[i][0] != ' ' && lines[i][len - 1] != ' ');
        int room = at + len + 2 <= sizeof joined;
        CHECK(room);
        if (!room)
            return;
        if (i)
            joined[at++] = ' ';
        memcpy(joined + at, lines[i], len);
        at += len;
    }
    joined[at] = 0;
    CHECK(at == strlen(sentence) && memcmp(joined, sentence, at + 1) == 0);
}

/* Every live control answers at its mark, its title and its corners, and nowhere just outside them. */
static inline void check_hits(const SpControl *c, int n)
{
    for (int i = 0; i < n; i++) {
        int l = c[i].left, r = l + c[i].width - 1, t = c[i].mid - kSpHitHalf, b = c[i].mid + kSpHitHalf - 1;
        CHECK(sp_hit(c, n, l + 6, c[i].mid) == i && sp_hit(c, n, l + 20, c[i].mid) == i);
        CHECK(sp_hit(c, n, l, t) == i && sp_hit(c, n, r, b) == i);
        CHECK(sp_hit(c, n, l - 1, c[i].mid) != i && sp_hit(c, n, r + 1, c[i].mid) != i);
        CHECK(sp_hit(c, n, l, t - 1) != i && sp_hit(c, n, l, b + 1) != i);
        CHECK(l + 18 + (int)strlen(c[i].title) * kCharWidth <= l + c[i].width); /* the title answers */
        CHECK(r < kSpGroupRight && l > kSpGroupLeft);
    }
}

/* The number of points of the rectangle at which any of the controls answers. */
static inline int answers(const SpControl *c, int n, int top, int left, int bottom, int right)
{
    int count = 0;
    for (int v = top; v < bottom; v++)
        for (int h = left; h < right; h++)
            count += sp_hit(c, n, h, v) >= 0;
    return count;
}

/* Starts the preview of a window of that height; 0 if the file cannot be written. */
static int preview_open(const char *font, const char *path, int height)
{
    gOut = fopen(path, "w");
    if (!gOut) {
        printf("cannot write %s\n", path);
        return 0;
    }
    reset_drawn(height);
    fprintf(gOut, "viewbox 0 0 %d %d\nfont '%s'\nfont-size 12\ntext-antialias 0\n", kSpWidth, height, font);
    sp_set(0xDD);
    sp_box(0, 0, height, kSpWidth);
    return 1;
}

#endif /* COPLAND_SMALL_PANEL_PREVIEW_H */
