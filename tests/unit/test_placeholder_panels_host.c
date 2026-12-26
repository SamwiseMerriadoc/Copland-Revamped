/*
 * Host test of the placeholder control panels: the source table (placeholder_panels_table.h: creator codes,
 * names, string lengths, where the items lie, the art), the 'CpPD' format (every entry written out and read
 * back with the parser the program uses; cut and damaged data) and the disclaimer's exact wording.
 *
 * Not run by ctest:
 *   test_placeholder_panels_host --emit DIR                        writes DIR/<creator>.cppd, the data of
 *                                                                  each panel's 'CpPD' resource
 *   test_placeholder_panels_host --mvg FILE.cppd FONT_TTF OUT.mvg  an ImageMagick drawing of the window
 *                                                                  that description gives, at 1:1
 */
#define _CRT_SECURE_NO_WARNINGS
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- the primitives of the drawing rules, as MVG ---- */
static FILE *gOut; /* NULL: nothing is written, but what would be drawn is still read */
static size_t gRead;
static int gLevel;
static int gFaceInk, gFaceBoxes, gGreyBoxes, gFaceLines; /* the window's face; boxes painted grey DDDDDD */

static void pp_set(int level)
{
    gLevel = level;
    gFaceInk = 0;
}

static void pp_face_ink(void)
{
    gLevel = 0; /* as in the default theme */
    gFaceInk = 1;
}

static void pp_ink(void)
{
    gLevel = 0x88;
    gFaceInk = 0;
}

static void pp_face_box(int top, int left, int bottom, int right)
{
    gFaceBoxes++;
    if (gOut) /* the default theme's face */
        fprintf(gOut, "stroke none fill #DDDDDD rectangle %.2f,%.2f %.2f,%.2f\n", left - 0.45, top - 0.45,
                right - 0.55, bottom - 0.55);
}

static void pp_box(int top, int left, int bottom, int right)
{
    gGreyBoxes += gLevel == 0xDD;
    if (!gOut)
        return;
    fprintf(gOut, "stroke none fill #%02X%02X%02X rectangle %.2f,%.2f %.2f,%.2f\n", (unsigned)gLevel,
            (unsigned)gLevel, (unsigned)gLevel, left - 0.45, top - 0.45, right - 0.55, bottom - 0.55);
}

static void pp_frame(int top, int left, int bottom, int right)
{
    pp_box(top, left, top + 1, right);
    pp_box(bottom - 1, left, bottom, right);
    pp_box(top, left, bottom, left + 1);
    pp_box(top, right - 1, bottom, right);
}

static void pp_round(int top, int left, int bottom, int right)
{
    if (!gOut)
        return;
    fprintf(gOut, "fill none stroke #%02X%02X%02X stroke-width 1 roundrectangle %d,%d %d,%d 5,5\n",
            (unsigned)gLevel, (unsigned)gLevel, (unsigned)gLevel, left, top, right - 1, bottom - 1);
}

static void pp_oval(int top, int left, int bottom, int right)
{
    if (!gOut)
        return;
    fprintf(gOut, "fill none stroke #%02X%02X%02X stroke-width 1 ellipse %.1f,%.1f %.1f,%.1f 0,360\n",
            (unsigned)gLevel, (unsigned)gLevel, (unsigned)gLevel, (left + right - 1) / 2.0,
            (top + bottom - 1) / 2.0, (right - left - 1) / 2.0, (bottom - top - 1) / 2.0);
}

static void put_text(int h, int v, const char *s, const char *anchor)
{
    if (!gOut) {
        gRead += strlen(s);
        return;
    }
    fprintf(gOut, "stroke none fill #%02X%02X%02X text-anchor %s text %d,%d '", (unsigned)gLevel,
            (unsigned)gLevel, (unsigned)gLevel, anchor, h, v);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s; /* the strings are MacRoman, ImageMagick reads UTF-8 */
        if (c == 0xAA)
            fputs("\xE2\x84\xA2", gOut); /* trade mark */
        else if (c == 0xC9)
            fputs("\xE2\x80\xA6", gOut); /* ellipsis */
        else {
            if (c == '\'' || c == '\\')
                fputc('\\', gOut);
            fputc(c, gOut);
        }
    }
    fprintf(gOut, "'\n");
}

static void pp_text(int h, int v, const char *s, int centre)
{
    gFaceLines += gFaceInk;
    put_text(h, v, s, centre ? "middle" : "start");
}

/* panel_kit.h's group(): the etched box, its title breaking the top line. */
static void pp_group(int left, int top, int right, int bottom, const char *title)
{
    gFaceInk = 0;
    if (!gOut) {
        gRead += strlen(title);
        return;
    }
    top -= 3;
    pp_set(0xFF);
    pp_frame(top + 1, left + 1, bottom + 1, right + 1);
    pp_set(0x88);
    pp_frame(top, left, bottom, right);
    pp_set(0);
    fprintf(gOut, "push graphic-context\ntext-undercolor #DDDDDD\n");
    char gap[80];
    snprintf(gap, sizeof gap, " %.31s ", title); /* as the program cuts it */
    put_text(left + 7, top + 5, gap, "start");
    fprintf(gOut, "pop graphic-context\n");
}

/* panel_kit.h's draw_art() with its kPalette, pixel by pixel */
static void pp_art(const uint8_t *art, int left, int top)
{
    static const uint8_t palette[12][3] = {{0, 0, 0},       {0, 0, 0},       {255, 255, 255}, {221, 221, 221},
                                           {170, 170, 170}, {102, 102, 102}, {255, 238, 34},  {221, 153, 0},
                                           {204, 0, 0},     {51, 68, 187},   {153, 170, 238}, {34, 153, 68}};
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++) {
            int index = (art[y * 16 + x / 2] >> ((x & 1) ? 0 : 4)) & 15;
            if (index > 0 && index < 12)
                if (gOut)
                    fprintf(gOut, "stroke none fill #%02X%02X%02X rectangle %.2f,%.2f %.2f,%.2f\n",
                        palette[index][0], palette[index][1], palette[index][2], left + x - 0.45, top + y - 0.45,
                        left + x + 0.45, top + y + 0.45);
        }
}

#define PP_DRAW_RULES
#include "../../source/copland/system/placeholder_panels_table.h"

/* ---- the checks ---- */
static int gChecks, gFailures;
#define CHECK(x, panel, what) \
    do { \
        gChecks++; \
        if (!(x)) { \
            gFailures++; \
            printf("FAIL line %d, panel %s, %s: %s\n", __LINE__, panel, what, #x); \
        } \
    } while (0)

static const char kApproved[] = "This control panel is a nonfunctional placeholder prototype. "
                                "The system services it needs are not built yet.";

enum { kCharWidth = 7 }; /* allowed width of a character in the system font */
enum { kTallest = 480 };

/* the creators of the control panels that are built: no placeholder may take one */
static const uint32_t kTaken[] = {PP_CODE('S', 'M', 'o', 'n'), PP_CODE('C', 'p', 'E', 'n'),
                                  PP_CODE('C', 'p', 'D', 'P')};

typedef struct {
    int left, top, right, bottom;
} Box;

/* What an item covers; a label from its point and its length. */
static Box covered(const PpItem *it)
{
    Box b;
    b.left = it->left;
    b.top = it->top;
    b.right = it->right;
    b.bottom = it->bottom;
    if (it->kind == kPpLabel) {
        b.top = it->top - 12;
        b.bottom = it->top + 4;
        b.right = it->left + kCharWidth * (it->text ? (int)strlen(it->text) : 0);
    }
    return b;
}

static int overlap(Box a, Box b)
{
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

static int inside(Box in, Box out)
{
    return in.left >= out.left && in.top >= out.top && in.right <= out.right && in.bottom <= out.bottom;
}

static void test_strings(const PpItem *a, const char *name, const char *what)
{
    const char *s = a->text;
    int count = a->kind == kPpList || a->kind == kPpTabs ? a->n : 1;
    if (a->kind == kPpField || a->kind == kPpSlider) {
        CHECK(!s, name, what);
        return;
    }
    if (a->kind == kPpList && count == 0)
        return;
    CHECK(s != NULL, name, what);
    for (int k = 0; s && k < count; k++) {
        size_t len = strlen(s);
        CHECK(len > 0 && len <= 63, name, what);
        s += len + 1;
    }
}

static void test_art(const uint8_t *art, const char *name)
{
    int x = 0, rows = 0;
    CHECK(art != NULL, name, "art");
    while (art && rows < 32) {
        x += (*art >> 4) + 1;
        CHECK((*art & 15) < 12, name, "art colour");
        CHECK(x <= 32, name, "art run crosses a row");
        art++;
        if (x >= 32)
            x = 0, rows++;
    }
}

static void test_panel(const PpPanel *p)
{
    const char *name = p->name ? p->name : "(no name)";
    for (int i = 0; i < 4; i++) {
        unsigned c = (p->creator >> (24 - 8 * i)) & 0xFFu;
        CHECK(c >= 0x20 && c < 0x7F, name, "creator byte");
    }
    CHECK(p->name && p->name[0] && strlen(p->name) <= 31, name, "name");
    test_art(p->art, name);
    for (int i = 0; i < PP_COUNT(kTaken); i++)
        CHECK(p->creator != kTaken[i], name, "creator of a built panel");
    CHECK(p->height <= kTallest, name, "window height");
    CHECK(p->width > 0 && p->height > kPpHeaderBottom + kPpBandHeight, name, "window size");
    Box usable;
    usable.left = 0;
    usable.top = kPpHeaderBottom;
    usable.right = p->width;
    usable.bottom = p->height - kPpBandHeight;
    for (int i = 0; i < p->item_count; i++) {
        const PpItem *a = &p->items[i];
        char what[96];
        snprintf(what, sizeof what, "item %d (%s)", i, a->text ? a->text : "no text");
        CHECK(a->kind <= kPpTabs, name, what);
        CHECK(a->kind != kPpTabs || (a->n > 0 && a->n <= kPpMaxTabs), name, what);
        CHECK(a->kind != kPpGroup || (a->text && strlen(a->text) <= 31), name, what); /* panel_kit's group() */
        test_strings(a, name, what);
        if (a->text) { /* a control's title stays inside it */
            int words = kCharWidth * (int)strlen(a->text), room = a->right - a->left;
            if (a->kind == kPpButton)
                CHECK(words + 8 <= room, name, what);
            else if (a->kind == kPpCheckBox || a->kind == kPpRadio)
                CHECK(words + 18 <= room, name, what);
            else if (a->kind == kPpPopUp)
                CHECK(words + 28 <= room, name, what);
        }
        Box b = covered(a);
        CHECK(b.right > b.left && b.bottom > b.top, name, what);
        CHECK(inside(b, usable), name, what);
        for (int k = 0; k < p->item_count; k++) {
            const PpItem *o = &p->items[k];
            if (k == i)
                continue;
            Box c = covered(o);
            if (a->kind != kPpGroup && o->kind != kPpGroup)
                CHECK(!overlap(b, c), name, what);
            else if (a->kind != kPpGroup && overlap(b, c))
                CHECK(inside(b, c), name, what); /* in a group box: fully */
            else if (a->kind == kPpGroup && o->kind == kPpGroup)
                CHECK(!overlap(b, c), name, what);
        }
    }
}

static void test_table(void)
{
    int count = kPlaceholderPanelCount;
    CHECK(count == 23, "table", "count");
    for (int i = 0; i < PP_COUNT(kPlaceholderPanels); i++) {
        test_panel(&kPlaceholderPanels[i]);
        for (int k = 0; k < i; k++) {
            CHECK(kPlaceholderPanels[i].creator != kPlaceholderPanels[k].creator, kPlaceholderPanels[i].name,
                  "creator twice");
            CHECK(strcmp(kPlaceholderPanels[i].name, kPlaceholderPanels[k].name) != 0, kPlaceholderPanels[i].name,
                  "name twice");
        }
    }
    CHECK(sizeof PP_DISCLAIMER == sizeof kApproved && memcmp(PP_DISCLAIMER, kApproved, sizeof kApproved) == 0,
          "table", "disclaimer");
    CHECK(strlen(PP_DISCLAIMER_LINE1) <= 63 && strlen(PP_DISCLAIMER_LINE2) <= 63, "table", "disclaimer lines");
}

/* ---- the 'CpPD' format ---- */
enum { kRoom = 8192 };

/* The n strings of an item, compared. */
static int same_text(const PpItem *a, const PpItem *b)
{
    const char *s = a->text, *t = b->text;
    int strings = a->kind == kPpList || a->kind == kPpTabs ? a->n : 1;
    if (!s || !t)
        return s == t;
    for (int k = 0; k < strings; k++) {
        if (strcmp(s, t) != 0)
            return 0;
        s += strlen(s) + 1;
        t += strlen(t) + 1;
    }
    return 1;
}

static void test_round_trip(const PpPanel *p)
{
    uint8_t data[kRoom];
    PpPanel back;
    PpItem items[kPpMaxItems];
    uint32_t len = pp_serialize(p, data, sizeof data);
    CHECK(len > 0, p->name, "serialize");
    int parsed = pp_parse(data, len, &back, items, kPpMaxItems);
    CHECK(parsed, p->name, "parse");
    if (!parsed)
        return;
    CHECK(back.creator == p->creator && strcmp(back.name, p->name) == 0, p->name, "creator, name");
    CHECK(back.width == p->width && back.height == p->height && back.item_count == p->item_count, p->name, "sizes");
    uint32_t art = pp_u16(data + 14);
    CHECK(back.art && memcmp(back.art, p->art, art) == 0 && pp_art_ok(p->art, art), p->name, "art");
    for (int i = 0; i < p->item_count && i < back.item_count; i++) {
        const PpItem *a = &p->items[i], *b = &back.items[i];
        CHECK(a->kind == b->kind && a->n == b->n && a->left == b->left && a->top == b->top &&
                  a->right == b->right && a->bottom == b->bottom && same_text(a, b),
              p->name, a->text ? a->text : "item");
    }
}

/* The parser's promises, checked apart from the parser: whatever it accepted must keep them. */
static int keeps_promises(const PpPanel *p, const uint8_t *data, uint32_t len)
{
    const char *end = (const char *)data + len;
    size_t name = strlen(p->name);
    if (name < 1 || name > 31 || p->width < 100 || p->width > 640 || p->height < 85 || p->height > 480 ||
        p->item_count < 0 || p->item_count > 48)
        return 0;
    if (p->art) {
        int pixels = 0;
        for (const uint8_t *a = p->art; pixels < 1024; a++) {
            if ((const char *)a >= end || (*a & 15) > 11)
                return 0;
            pixels += (*a >> 4) + 1;
        }
        if (pixels != 1024)
            return 0;
    }
    for (int i = 0; i < p->item_count; i++) {
        const PpItem *it = &p->items[i];
        int low = p->art ? kPpHeaderBottom : 0, band = p->height - kPpBandHeight;
        if (it->kind >= kPpKinds || it->left < 0 || it->top < low)
            return 0;
        if (it->kind == kPpLabel ? it->left >= p->width || it->top >= band
                                 : it->right > p->width || it->bottom > band || it->left >= it->right ||
                                       it->top >= it->bottom)
            return 0;
        if ((it->kind == kPpTabs && (it->n < 1 || it->n > 8)) || (it->kind == kPpList && it->n > 32))
            return 0;
        if (!it->text) {
            if (it->kind != kPpField && it->kind != kPpSlider && !(it->kind == kPpList && !it->n))
                return 0;
            continue;
        }
        const char *s = it->text;
        for (int k = 0; k < (it->kind == kPpList || it->kind == kPpTabs ? it->n : 1); k++) {
            const char *nul = s < end ? (const char *)memchr(s, 0, (size_t)(end - s)) : NULL;
            if (!nul || nul - s > 63)
                return 0;
            s = nul + 1;
        }
    }
    return 1;
}

/* Parses an exact-size copy, so that a sanitizer sees any read past the end. An accepted panel is checked
 * and drawn into nothing. Returns 1 accepted, 0 rejected, -1 accepted but wrong. */
static int try_bytes(const uint8_t *data, uint32_t len)
{
    PpPanel p;
    PpItem items[kPpMaxItems];
    uint8_t *copy = (uint8_t *)malloc(len ? len : 1);
    int result = 0;
    if (!copy)
        return -1;
    memcpy(copy, data, len);
    if (pp_parse(copy, len, &p, items, kPpMaxItems)) {
        result = keeps_promises(&p, copy, len) ? 1 : -1;
        if (result == 1) {
            gOut = NULL;
            pp_draw_panel(&p);
        }
    }
    free(copy);
    return result;
}

static long gAccepted, gRejected;

static void test_damage(const PpPanel *p)
{
    uint8_t data[kRoom];
    uint32_t len = pp_serialize(p, data, sizeof data);
    int cut = 0, wrong = 0;
    for (uint32_t n = 0; n < len; n++)
        cut += try_bytes(data, n) != 0; /* the exact length is part of the format */
    CHECK(cut == 0, p->name, "truncated data accepted");
    CHECK(len >= 64, p->name, "positions to damage");
    for (uint32_t at = 0; at < len; at++) {
        uint8_t was = data[at];
        uint8_t to[5];
        to[0] = (uint8_t)(was ^ 0xFF);
        to[1] = (uint8_t)(was ^ 0x01);
        to[2] = (uint8_t)(was ^ 0x80);
        to[3] = 0;
        to[4] = 0xFF;
        for (int k = 0; k < 5; k++) {
            data[at] = to[k];
            int r = try_bytes(data, len);
            if (r < 0)
                wrong++;
            else if (r)
                gAccepted++;
            else
                gRejected++;
        }
        data[at] = was;
    }
    CHECK(wrong == 0, p->name, "damaged data accepted and wrong");
}

/* One panel of `count` copies of *it: does the parser take what the serializer writes? */
static int takes(const char *name, int width, int height, const PpItem *it, int count)
{
    static PpItem many[64];
    uint8_t data[kRoom];
    PpPanel p, back;
    PpItem items[kPpMaxItems];
    for (int i = 0; i < count; i++)
        many[i] = *it;
    p.creator = PP_CODE('T', 'e', 's', 't');
    p.name = name;
    p.art = NULL;
    p.items = many;
    p.width = (int16_t)width;
    p.height = (int16_t)height;
    p.item_count = (int16_t)count;
    uint32_t len = pp_serialize(&p, data, sizeof data);
    return len && pp_parse(data, len, &back, items, kPpMaxItems);
}

static void test_rules(void)
{
    static const char long31[] = "1234567890123456789012345678901";
    static const char long63[] = "123456789012345678901234567890123456789012345678901234567890123";
    static const char long64[] = "1234567890123456789012345678901234567890123456789012345678901234";
    PpItem ok = {kPpButton, 0, 10, 10, 90, 28, "Start"}, it;
    CHECK(takes("Name", 432, 100, &ok, 1), "rules", "a good panel");
    CHECK(takes("Name", 100, 85, &ok, 1) && takes(long31, 640, 480, &ok, 48), "rules", "the limits");
    CHECK(!takes("Name", 99, 100, &ok, 1) && !takes("Name", 641, 100, &ok, 1), "rules", "width");
    CHECK(!takes("Name", 432, 84, &ok, 1) && !takes("Name", 432, 481, &ok, 1), "rules", "height");
    CHECK(!takes("Name", 432, 100, &ok, 49), "rules", "item count");
    CHECK(!takes("", 432, 100, &ok, 1) && !takes("12345678901234567890123456789012", 432, 100, &ok, 1), "rules",
          "name");
    it = ok, it.text = long63;
    CHECK(takes("Name", 432, 100, &it, 1), "rules", "63-byte string");
    it.text = long64;
    CHECK(!takes("Name", 432, 100, &it, 1), "rules", "64-byte string");
    it = ok, it.text = NULL;
    CHECK(!takes("Name", 432, 100, &it, 1), "rules", "button without text");
    it = ok, it.kind = kPpKinds;
    CHECK(!takes("Name", 432, 100, &it, 1), "rules", "kind");
    it = ok, it.right = 10;
    CHECK(!takes("Name", 432, 100, &it, 1), "rules", "empty rectangle");
    it = ok, it.bottom = 61;
    CHECK(!takes("Name", 432, 100, &it, 1), "rules", "in the band");
    it = ok, it.left = -1;
    CHECK(!takes("Name", 432, 100, &it, 1), "rules", "left of the window");
    it = ok, it.kind = kPpTabs, it.n = 0;
    CHECK(!takes("Name", 432, 100, &it, 1), "rules", "no tabs");
    it.n = 9, it.text = "a\0b\0c\0d\0e\0f\0g\0h\0i";
    CHECK(!takes("Name", 432, 100, &it, 1), "rules", "nine tabs");
    it.n = 8;
    CHECK(takes("Name", 432, 100, &it, 1), "rules", "eight tabs");
    it = ok, it.kind = kPpList, it.n = 33;
    it.text = "a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a\0a";
    CHECK(!takes("Name", 432, 100, &it, 1), "rules", "33 rows");
    it.n = 0, it.text = NULL;
    CHECK(takes("Name", 432, 100, &it, 1), "rules", "empty list");
}

/* The window's face follows the theme: nothing meant as the face is painted a fixed grey. The selected tab is
 * one face with the page below it (two pieces); the name in the header strip and the two lines of the
 * disclaimer are written in the face's text colour. */
static void test_face(const PpPanel *p)
{
    int tabs = 0;
    for (int i = 0; i < p->item_count; i++)
        tabs += p->items[i].kind == kPpTabs;
    gFaceBoxes = gGreyBoxes = gFaceLines = 0;
    pp_draw_panel(p);
    CHECK(gFaceBoxes == 2 * tabs && gGreyBoxes == 0, p->name, "the face");
    CHECK(gFaceLines == 2 + (p->art != NULL), p->name, "words on the face");
}

/* ---- the files ---- */
static int emit(const char *dir)
{
    for (int i = 0; i < kPlaceholderPanelCount; i++) {
        const PpPanel *p = &kPlaceholderPanels[i];
        uint8_t data[kRoom];
        PpPanel back;
        PpItem items[kPpMaxItems];
        char path[1024];
        uint32_t len = pp_serialize(p, data, sizeof data);
        if (!len || !pp_parse(data, len, &back, items, kPpMaxItems)) {
            printf("%s: not a valid description\n", p->name);
            return 1;
        }
        snprintf(path, sizeof path, "%s/%c%c%c%c.cppd", dir, (int)(p->creator >> 24), (int)(p->creator >> 16) & 255,
                 (int)(p->creator >> 8) & 255, (int)p->creator & 255);
        FILE *f = fopen(path, "wb");
        int bad = !f || fwrite(data, 1, len, f) != len;
        if (f && fclose(f) != 0)
            bad = 1;
        if (bad) {
            printf("cannot write %s\n", path);
            return 1;
        }
        printf("%s %u\n", path, (unsigned)len);
    }
    return 0;
}

static int preview(const char *source, const char *font, const char *path)
{
    static uint8_t data[65536];
    PpPanel p;
    PpItem items[kPpMaxItems];
    FILE *f = fopen(source, "rb");
    if (!f) {
        printf("cannot read %s\n", source);
        return 1;
    }
    uint32_t len = (uint32_t)fread(data, 1, sizeof data, f);
    fclose(f);
    if (!pp_parse(data, len, &p, items, kPpMaxItems)) {
        printf("%s: not a valid description\n", source);
        return 1;
    }
    gOut = fopen(path, "w");
    if (!gOut) {
        printf("cannot write %s\n", path);
        return 1;
    }
    fprintf(gOut, "viewbox 0 0 %d %d\nfont '%s'\nfont-size 12\ntext-antialias 0\n", p.width, p.height, font);
    pp_set(0xDD);
    pp_box(0, 0, p.height, p.width);
    pp_draw_panel(&p);
    return fclose(gOut) == 0 ? 0 : 1;
}

int main(int argc, char **argv)
{
    if (argc == 3 && strcmp(argv[1], "--emit") == 0)
        return emit(argv[2]);
    if (argc == 5 && strcmp(argv[1], "--mvg") == 0)
        return preview(argv[2], argv[3], argv[4]);
    test_table();
    for (int i = 0; i < kPlaceholderPanelCount; i++) {
        test_round_trip(&kPlaceholderPanels[i]);
        test_damage(&kPlaceholderPanels[i]);
        test_face(&kPlaceholderPanels[i]);
    }
    test_rules();
    printf("placeholder panels: %d checks, %d failures; damaged descriptions: %ld accepted as valid, %ld rejected\n",
           gChecks, gFailures, gAccepted, gRejected);
    return gFailures ? 1 : 0;
}
