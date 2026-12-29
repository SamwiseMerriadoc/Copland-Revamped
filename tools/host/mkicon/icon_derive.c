/* icon_derive.c — see icon_derive.h. The code was mkicon.c's (B4 batch 21 moved it so goldenpatch can use it). */
#include "icon_derive.h"

#include <string.h>

static const uint8_t kColours16[16][3] = {
    {0xFF, 0xFF, 0xFF}, {0xFC, 0xF3, 0x05}, {0xFF, 0x64, 0x02}, {0xDD, 0x08, 0x06},
    {0xF2, 0x08, 0x84}, {0x46, 0x00, 0xA5}, {0x00, 0x00, 0xD4}, {0x02, 0xAB, 0xEA},
    {0x1F, 0xB7, 0x14}, {0x00, 0x64, 0x11}, {0x56, 0x2C, 0x05}, {0x90, 0x71, 0x3A},
    {0xC0, 0xC0, 0xC0}, {0x80, 0x80, 0x80}, {0x40, 0x40, 0x40}, {0x00, 0x00, 0x00}};

/* The standard 256: the 6 x 6 x 6 cube without black, ramps of red, green, blue and grey, black. */
static void colours256(uint8_t t[256][3])
{
    static const uint8_t ramp[10] = {0xEE, 0xDD, 0xBB, 0xAA, 0x88, 0x77, 0x55, 0x44, 0x22, 0x11};
    memset(t, 0, 256 * 3);
    for (int i = 0; i < 215; i++) {
        t[i][0] = (uint8_t)((5 - i / 36) * 0x33);
        t[i][1] = (uint8_t)((5 - (i / 6) % 6) * 0x33);
        t[i][2] = (uint8_t)((5 - i % 6) * 0x33);
    }
    for (int i = 0; i < 10; i++) {
        t[215 + i][0] = ramp[i];
        t[225 + i][1] = ramp[i];
        t[235 + i][2] = ramp[i];
        t[245 + i][0] = t[245 + i][1] = t[245 + i][2] = ramp[i];
    }
}

static int nearest(const uint8_t (*table)[3], int count, const uint8_t *rgb)
{
    int best = 0;
    long least = -1;
    for (int i = 0; i < count; i++) {
        long r = (long)rgb[0] - table[i][0], g = (long)rgb[1] - table[i][1], b = (long)rgb[2] - table[i][2];
        long d = r * r + g * g + b * b;
        if (least < 0 || d < least) {
            least = d;
            best = i;
        }
    }
    return best;
}



/* One bitmap's worth: the three 'big' resources for a side x side picture of RGBA pixels. */
static void make_bitmaps(const uint8_t *rgba, int side, uint8_t *icn, uint8_t *icl4, uint8_t *icl8,
                         const uint8_t (*table)[3])
{
    int pixels = side * side, i;
    int mask_at = pixels / 8;
    for (i = 0; i < pixels; i++) {
        const uint8_t *c = rgba + 4 * i;
        uint8_t bit = (uint8_t)(0x80 >> (i & 7));
        if (c[3] < 128)
            continue;
        icn[mask_at + i / 8] |= bit;
        if (30 * c[0] + 59 * c[1] + 11 * c[2] < 12800)
            icn[i / 8] |= bit;
        {
            int four = nearest(kColours16, 16, c);
            icl4[i / 2] |= (uint8_t)((i & 1) ? four : four << 4);
        }
        icl8[i] = (uint8_t)nearest(table, 256, c);
    }
}

/* The 16 x 16 picture of a 32 x 32 one (the rules are in the header comment). */
static void derive_small(const uint8_t *rgba, uint8_t small[16 * 16 * 4])
{
    int x, y, k;
    for (y = 0; y < 16; y++)
        for (x = 0; x < 16; x++) {
            long sum[3] = {0, 0, 0};
            int opaque = 0;
            uint8_t *d = small + 4 * (y * 16 + x);
            for (k = 0; k < 4; k++) {
                const uint8_t *c = rgba + 4 * ((2 * y + k / 2) * kSide + 2 * x + k % 2);
                if (c[3] < 128)
                    continue;
                sum[0] += c[0];
                sum[1] += c[1];
                sum[2] += c[2];
                opaque++;
            }
            if (opaque < 2) {
                d[0] = d[1] = d[2] = d[3] = 0;
                continue;
            }
            for (k = 0; k < 3; k++)
                d[k] = (uint8_t)((2 * sum[k] + opaque) / (2 * opaque));
            d[3] = 255;
        }
}

void icon_make_set(const uint8_t *rgba, icon_set *s)
{
    static uint8_t table[256][3];
    uint8_t small[16 * 16 * 4];
    memset(s, 0, sizeof *s);
    colours256(table);
    make_bitmaps(rgba, kSide, s->icn, s->icl4, s->icl8, (const uint8_t (*)[3])table);
    derive_small(rgba, small);
    make_bitmaps(small, 16, s->ics, s->ics4, s->ics8, (const uint8_t (*)[3])table);
}

