/* ---------------------------------------------------------------------------------------------------
 * placeholder_panels_desc.h: the description of a placeholder control panel, its parser and the rules
 * that draw it. A control panel whose system services are not built yet ships as a nonfunctional
 * placeholder: the whole window, every control greyed and inert, and the disclaimer below (owner
 * decision, 2026-12-23). One program, placeholder_panels.c, serves all of them; each installed copy
 * carries its own description as resource 'CpPD' 128. The host test writes those from
 * placeholder_panels_table.h.
 *
 * Plain C99, no Toolbox types: the PowerPC program and the host test read the same bytes with the same
 * parser. With PP_DRAW_RULES defined, the drawing rules are compiled as well, from primitives that the
 * includer defines before (see "drawing rules"), so that the window and the preview cannot drift apart.
 *
 * 'CpPD', big-endian:
 *   header, 18 bytes: magic 'CPD1', creator (4), width i16 (100..640), height i16
 *     (kPpHeaderBottom + kPpBandHeight..480), item_count u16 (at most 48), art_length u16 (0: no header
 *     strip), pool_length u16;
 *   art_length bytes of art: 32 x 32, one byte per run, (length - 1) << 4 | palette index 0..11, runs
 *     do not cross rows;
 *   item_count x 12 bytes: kind u8, n u8, left, top, right, bottom i16, text u16 (offset into the pool,
 *     0xFFFF: none);
 *   pool_length bytes of NUL-terminated strings, the panel's name (1..31 bytes) first; the last byte is 0.
 * The length is exactly the sum of these parts.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_PLACEHOLDER_PANELS_DESC_H
#define COPLAND_PLACEHOLDER_PANELS_DESC_H

#include <stddef.h>
#include <stdint.h>

/* The approved text, word for word. It is drawn as two lines, broken between the sentences. */
#define PP_DISCLAIMER_LINE1 "This control panel is a nonfunctional placeholder prototype."
#define PP_DISCLAIMER_LINE2 "The system services it needs are not built yet."
#define PP_DISCLAIMER PP_DISCLAIMER_LINE1 " " PP_DISCLAIMER_LINE2

enum {
    kPpHeaderBottom = 45, /* the header strip with art and name ends here */
    kPpBandHeight = 40,   /* the disclaimer's band at the bottom of the window */
    kPpRowHeight = 16     /* list box rows */
};

enum {
    kPpHeaderBytes = 18,
    kPpItemBytes = 12,
    kPpNoText = 0xFFFF,
    kPpMinWidth = 100,
    kPpMaxWidth = 640,
    kPpMaxHeight = 480,
    kPpMaxItems = 48,
    kPpMaxName = 31,
    kPpMaxString = 63,
    kPpMaxTabs = 8,
    kPpMaxRows = 32,
    kPpArtPixels = 32 * 32,
    kPpColours = 12
};

/* Item kinds */
enum {
    kPpGroup,    /* rect, title */
    kPpLabel,    /* point (left, top = baseline), text */
    kPpField,    /* rect, empty */
    kPpButton,   /* rect, title */
    kPpCheckBox, /* rect, title, n = 1: checked */
    kPpRadio,    /* rect, title, n = 1: on */
    kPpPopUp,    /* rect, text = current choice */
    kPpSlider,   /* rect */
    kPpList,     /* rect, n rows of text (may be 0) */
    kPpTabs,     /* rect, n tab names of equal width, the first one selected */
    kPpKinds
};

/* A parsed item. Lists and tabs keep their n strings one after the other in `text`, each ended by a NUL.
 * The strings point into the description's bytes. */
typedef struct {
    uint8_t kind, n;
    int16_t left, top, right, bottom;
    const char *text; /* NULL where there is none */
} PpItem;

typedef struct {
    uint32_t creator;
    const char *name;   /* also the window title */
    const uint8_t *art; /* 32 x 32, run-length, or NULL: no header strip */
    const PpItem *items;
    int16_t width, height, item_count;
} PpPanel;

/* ---- the parser ---- */
static uint32_t pp_u16(const uint8_t *p)
{
    return ((uint32_t)p[0] << 8) | p[1];
}

static int pp_s16(const uint8_t *p)
{
    int v = (int)pp_u16(p);
    return v >= 0x8000 ? v - 0x10000 : v;
}

/* 1 if the n strings from offset `at` each end inside the pool and are at most `most` bytes. */
static int pp_strings(const uint8_t *pool, uint32_t len, uint32_t at, int n, uint32_t most)
{
    for (int k = 0; k < n; k++) {
        uint32_t start = at;
        while (at < len && pool[at])
            at++;
        if (at >= len || at - start > most)
            return 0;
        at++;
    }
    return 1;
}

/* 1 if the runs make exactly 32 rows of 32 pixels in exactly len bytes. */
static int pp_art_ok(const uint8_t *art, uint32_t len)
{
    uint32_t i = 0;
    int x = 0, rows = 0;
    for (; i < len && rows < 32; i++) {
        x += (art[i] >> 4) + 1;
        if ((art[i] & 15) >= kPpColours || x > 32)
            return 0;
        if (x == 32)
            x = 0, rows++;
    }
    return rows == 32 && i == len;
}

/* The description in data[0..len): fills *panel and items[0..max_items) and returns 1, or returns 0 and
 * the description is not to be used. Nothing is copied: data must stay as long as the panel is used. */
static int pp_parse(const uint8_t *data, uint32_t len, PpPanel *panel, PpItem *items, int max_items)
{
    if (len < kPpHeaderBytes || data[0] != 'C' || data[1] != 'P' || data[2] != 'D' || data[3] != '1')
        return 0;
    int width = pp_s16(data + 8), height = pp_s16(data + 10);
    int count = (int)pp_u16(data + 12);
    uint32_t art_len = pp_u16(data + 14), pool_len = pp_u16(data + 16);
    if (count > kPpMaxItems || count > max_items || width < kPpMinWidth || width > kPpMaxWidth ||
        height < kPpHeaderBottom + kPpBandHeight || height > kPpMaxHeight)
        return 0;
    if (len != kPpHeaderBytes + art_len + (uint32_t)count * kPpItemBytes + pool_len)
        return 0;
    const uint8_t *art = data + kPpHeaderBytes;
    const uint8_t *item = art + art_len;
    const uint8_t *pool = item + (uint32_t)count * kPpItemBytes;
    if (art_len && !pp_art_ok(art, art_len))
        return 0;
    if (!pool_len || pool[pool_len - 1] || !pool[0] || !pp_strings(pool, pool_len, 0, 1, kPpMaxName))
        return 0;
    int low = art_len ? kPpHeaderBottom : 0, band = height - kPpBandHeight;
    for (int i = 0; i < count; i++, item += kPpItemBytes) {
        int kind = item[0], n = item[1];
        int l = pp_s16(item + 2), t = pp_s16(item + 4), r = pp_s16(item + 6), b = pp_s16(item + 8);
        uint32_t at = pp_u16(item + 10);
        int strings = 1;
        if (kind >= kPpKinds)
            return 0;
        if (kind == kPpLabel) {
            if (l < 0 || l >= width || t < low || t >= band)
                return 0;
        } else if (l < 0 || r > width || t < low || b > band || l >= r || t >= b) {
            return 0;
        }
        if (kind == kPpTabs && (n < 1 || n > kPpMaxTabs))
            return 0;
        if (kind == kPpList && n > kPpMaxRows)
            return 0;
        if (kind == kPpTabs || kind == kPpList)
            strings = n;
        if (at == kPpNoText) {
            if (kind != kPpField && kind != kPpSlider && !(kind == kPpList && n == 0))
                return 0;
        } else if (at >= pool_len || !pp_strings(pool, pool_len, at, strings, kPpMaxString)) {
            return 0;
        }
        items[i].kind = (uint8_t)kind;
        items[i].n = (uint8_t)n;
        items[i].left = (int16_t)l;
        items[i].top = (int16_t)t;
        items[i].right = (int16_t)r;
        items[i].bottom = (int16_t)b;
        items[i].text = at == kPpNoText ? NULL : (const char *)(pool + at);
    }
    panel->creator = (pp_u16(data + 4) << 16) | pp_u16(data + 6);
    panel->name = (const char *)pool;
    panel->art = art_len ? art : NULL;
    panel->items = items;
    panel->width = (int16_t)width;
    panel->height = (int16_t)height;
    panel->item_count = (int16_t)count;
    return 1;
}

/* ---------------------------------------------------------------------------------------------------
 * drawing rules
 * The includer defines, before including this with PP_DRAW_RULES:
 *   pp_set(level)   colour = grey level 0..255 (black or white only on a black-and-white screen)
 *   pp_ink()        colour = that of an inactive control: grey, black on a black-and-white screen
 *   pp_box(top, left, bottom, right), pp_frame(the same), pp_round(the same), pp_oval(the same)
 *   pp_text(h, v, string, centre), pp_group(left, top, right, bottom, title)
 *   pp_art(512 bytes of 4-bit palette indexes, left, top)
 * The system font is set, and the window erased with its face (the theme's pattern, else grey 0xDD).
 * pp_face_ink() is the colour of words written straight on that face, pp_face_box(top, left, bottom, right)
 * shows the face again there. Rectangles are QuickDraw's (right and bottom excluded).
 * --------------------------------------------------------------------------------------------------- */
#ifdef PP_DRAW_RULES

/* Art: one byte per run, (length - 1) << 4 | palette index; runs do not cross rows. */
static void pp_unpack_art(const uint8_t *art, uint8_t *out)
{
    for (int i = 0; i < 32 * 32;) {
        int index = *art & 15, n = (*art >> 4) + 1;
        art++;
        for (; n > 0 && i < 32 * 32; n--, i++)
            out[i / 2] = (uint8_t)((i & 1) ? out[i / 2] | index : index << 4);
    }
}

/* A tab with cut corners; the selected one is higher and opens into the line below it. */
static void pp_draw_tab(int left, int top, int right, int bottom, const char *name, int selected)
{
    int high = selected ? top : top + 2;
    if (selected) { /* one face with the page below it */
        pp_face_box(high + 3, left + 1, bottom, right - 1);
        pp_face_box(high + 1, left + 3, high + 3, right - 3);
    } else {
        pp_set(0xCC);
        pp_box(high + 3, left + 1, bottom - 1, right - 1);
        pp_box(high + 1, left + 3, high + 3, right - 3);
    }
    pp_ink();
    pp_box(high, left + 3, high + 1, right - 3);
    pp_box(high + 1, left + 1, high + 3, left + 3);
    pp_box(high + 1, right - 3, high + 3, right - 1);
    pp_box(high + 3, left, bottom, left + 1);
    pp_box(high + 3, right - 1, bottom, right);
    pp_text((left + right) / 2, high + (selected ? 15 : 14), name, 1);
}

static void pp_draw_item(const PpPanel *p, const PpItem *it)
{
    int l = it->left, t = it->top, r = it->right, b = it->bottom;
    int mid = (t + b) / 2;
    const char *s = it->text;
    switch (it->kind) {
    case kPpGroup:
        pp_group(l, t, r, b, s);
        break;
    case kPpLabel:
        pp_ink();
        pp_text(l, t, s, 0);
        break;
    case kPpField:
    case kPpList:
        pp_set(0xEE);
        pp_box(t, l, b, r);
        pp_ink();
        pp_frame(t, l, b, r);
        if (it->kind == kPpList) {
            pp_box(t, r - 16, b, r - 15); /* where the scroll bar will be */
            for (int i = 0; i < it->n && t + (i + 1) * kPpRowHeight <= b; i++) {
                pp_text(l + 6, t + i * kPpRowHeight + 13, s, 0);
                while (*s++) {
                }
            }
        }
        break;
    case kPpButton:
        pp_ink();
        pp_round(t, l, b, r);
        pp_text((l + r) / 2, mid + 4, s, 1);
        break;
    case kPpCheckBox:
        pp_set(0xEE);
        pp_box(mid - 6, l, mid + 6, l + 12);
        pp_ink();
        pp_frame(mid - 6, l, mid + 6, l + 12);
        if (it->n)
            for (int i = 2; i < 10; i++) {
                pp_box(mid - 6 + i, l + i, mid - 5 + i, l + i + 1);
                pp_box(mid - 6 + i, l + 11 - i, mid - 5 + i, l + 12 - i);
            }
        pp_text(l + 18, mid + 4, s, 0);
        break;
    case kPpRadio:
        pp_ink();
        pp_oval(mid - 6, l, mid + 6, l + 12);
        if (it->n)
            pp_box(mid - 2, l + 4, mid + 2, l + 8);
        pp_text(l + 18, mid + 4, s, 0);
        break;
    case kPpPopUp:
        pp_ink();
        pp_round(t, l, b, r);
        pp_text(l + 8, mid + 4, s, 0);
        pp_box(t + 3, r - 20, b - 3, r - 19);
        for (int i = 0; i < 4; i++)
            pp_box(mid - 2 + i, r - 13 + i, mid - 1 + i, r - 6 - i);
        break;
    case kPpSlider: /* the track, and a pointed thumb at its left end */
        pp_ink();
        pp_frame(mid - 2, l, mid + 2, r);
        pp_box(mid - 8, l + 2, mid + 3, l + 13);
        for (int i = 0; i < 5; i++)
            pp_box(mid + 3 + i, l + 3 + i, mid + 4 + i, l + 12 - i);
        pp_set(0xEE);
        pp_box(mid - 7, l + 3, mid + 3, l + 12);
        for (int i = 0; i < 4; i++)
            pp_box(mid + 3 + i, l + 4 + i, mid + 4 + i, l + 11 - i);
        break;
    case kPpTabs: {
        int w = (r - l) / it->n;
        pp_ink();
        pp_box(b - 1, 9, b, p->width - 9);
        for (int i = 0; i < it->n; i++) {
            pp_draw_tab(l + i * w, t, l + (i + 1) * w - 2, b, s, i == 0);
            while (*s++) {
            }
        }
        break;
    }
    default:
        break;
    }
}

static void pp_draw_panel(const PpPanel *p)
{
    int band = p->height - kPpBandHeight;
    if (p->art) {
        uint8_t art[32 * 16];
        pp_unpack_art(p->art, art);
        pp_art(art, 12, 6);
        pp_face_ink();
        pp_text(52, 27, p->name, 0);
        pp_ink();
        pp_box(43, 0, 44, p->width);
        pp_set(0xFF);
        pp_box(44, 0, 45, p->width);
    }
    for (int i = 0; i < p->item_count; i++)
        pp_draw_item(p, &p->items[i]);
    pp_ink();
    pp_box(band, 0, band + 1, p->width);
    pp_set(0xFF);
    pp_box(band + 1, 0, band + 2, p->width);
    pp_face_ink();
    pp_text(p->width / 2, band + 18, PP_DISCLAIMER_LINE1, 1);
    pp_text(p->width / 2, band + 33, PP_DISCLAIMER_LINE2, 1);
}
#endif /* PP_DRAW_RULES */
#endif
