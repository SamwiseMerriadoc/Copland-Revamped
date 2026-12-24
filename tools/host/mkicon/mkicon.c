/*
 * mkicon.c — one 32 x 32 picture as the resources of a classic Mac OS icon family: 'ICN#' (1 bit and
 * mask), 'icl4' (16 colours) and 'icl8' (256 colours).
 *
 * usage: mkicon --pam FILE.pam OUTDIR
 *
 * Writes OUTDIR/ICN#.dat (256 bytes), OUTDIR/icl4.dat (512) and OUTDIR/icl8.dat (1024): raw resource
 * data, for mkcfmapp --resource ICN# 128 ... and so on.
 *
 * Input: Netpbm PAM (P7), WIDTH 32, HEIGHT 32, MAXVAL 255, DEPTH 4 with TUPLTYPE RGB_ALPHA or DEPTH 3
 * with TUPLTYPE RGB, then exactly 32 x 32 x DEPTH bytes; anything else is refused. A pixel with alpha
 * below 128 is transparent. Colours go to the nearest entry (Euclidean in RGB, ties to the lowest
 * index) of the standard Mac 16 and 256 colour tables; transparent pixels are 0.
 */
#include "coplandhost/buf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { kSide = 32, kPixels = kSide * kSide, kMaskBytes = 128 };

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

/* A header number: digits only, at most five. */
static long header_number(const char *key, const char *v)
{
    size_t n = strlen(v);
    if (n < 1 || n > 5 || strspn(v, "0123456789") != n)
        ch_die("PAM header: %s is not a number: %s", key, v);
    return strtol(v, NULL, 10);
}

/* The pixels as RGBA. */
static void read_pam(const uint8_t *p, size_t len, uint8_t rgba[kPixels * 4])
{
    static const char *const keys[] = {"WIDTH", "HEIGHT", "DEPTH", "MAXVAL", "TUPLTYPE"};
    char values[5][16];
    int seen[5] = {0, 0, 0, 0, 0};
    size_t at = 3;
    if (len < 3 || memcmp(p, "P7\n", 3) != 0)
        ch_die("not a PAM file (P7)");
    for (;;) {
        char line[64];
        size_t n = 0;
        while (at < len && p[at] != '\n' && n + 1 < sizeof line)
            line[n++] = (char)p[at++];
        if (at >= len || p[at] != '\n')
            ch_die("PAM header: no ENDHDR, or a line too long");
        at++;
        line[n] = '\0';
        if (strlen(line) != n)
            ch_die("PAM header: a NUL byte");
        if (strcmp(line, "ENDHDR") == 0)
            break;
        char *v = strchr(line, ' ');
        if (v)
            *v++ = '\0';
        int k = 0;
        while (k < 5 && strcmp(line, keys[k]) != 0)
            k++;
        if (k == 5 || !v || seen[k] || strlen(v) >= sizeof values[0])
            ch_die("PAM header: unexpected line: %s", line);
        memcpy(values[k], v, strlen(v) + 1);
        seen[k] = 1;
    }
    for (int k = 0; k < 5; k++)
        if (!seen[k])
            ch_die("PAM header: %s is missing", keys[k]);
    if (header_number("WIDTH", values[0]) != kSide || header_number("HEIGHT", values[1]) != kSide)
        ch_die("the picture must be 32 x 32");
    if (header_number("MAXVAL", values[3]) != 255)
        ch_die("MAXVAL must be 255 (magick art.png -depth 8 art.pam)");
    long depth = header_number("DEPTH", values[2]);
    if (!((depth == 4 && strcmp(values[4], "RGB_ALPHA") == 0) || (depth == 3 && strcmp(values[4], "RGB") == 0)))
        ch_die("need DEPTH 4 RGB_ALPHA or DEPTH 3 RGB (magick art.png -type TrueColorAlpha -depth 8 art.pam)");
    if (len - at != (size_t)kPixels * (size_t)depth)
        ch_die("the pixel data must be %d bytes, not %u", kPixels * (int)depth, (unsigned)(len - at));
    for (int i = 0; i < kPixels; i++, at += (size_t)depth) {
        rgba[4 * i] = p[at];
        rgba[4 * i + 1] = p[at + 1];
        rgba[4 * i + 2] = p[at + 2];
        rgba[4 * i + 3] = depth == 4 ? p[at + 3] : 255;
    }
}

static void write_out(const char *dir, const char *name, const uint8_t *data, size_t n)
{
    char path[1024];
    int len = snprintf(path, sizeof path, "%s/%s", dir, name);
    if (len < 0 || (size_t)len >= sizeof path)
        ch_die("path too long: %s", dir);
    if (ch_write_file(path, data, n) != 0)
        ch_die("cannot write %s", path);
}

int main(int argc, char **argv)
{
    static uint8_t rgba[kPixels * 4], icn[2 * kMaskBytes], icl4[kPixels / 2], icl8[kPixels], table[256][3];
    ch_set_progname("mkicon");
    if (argc != 4 || strcmp(argv[1], "--pam") != 0) {
        fprintf(stderr, "usage: mkicon --pam FILE.pam OUTDIR\n");
        return 2;
    }
    ch_buf in;
    if (ch_read_file(argv[2], &in) != 0)
        ch_die("cannot read %s", argv[2]);
    read_pam(in.p, in.len, rgba);
    ch_buf_free(&in);

    colours256(table);
    for (int i = 0; i < kPixels; i++) {
        const uint8_t *c = rgba + 4 * i;
        if (c[3] < 128)
            continue;
        uint8_t bit = (uint8_t)(0x80 >> (i & 7));
        icn[kMaskBytes + i / 8] |= bit;
        if (30 * c[0] + 59 * c[1] + 11 * c[2] < 12800)
            icn[i / 8] |= bit;
        int four = nearest(kColours16, 16, c);
        icl4[i / 2] |= (uint8_t)((i & 1) ? four : four << 4);
        icl8[i] = (uint8_t)nearest((const uint8_t (*)[3])table, 256, c);
    }

    if (ch_mkdirs(argv[3]) != 0)
        ch_die("cannot create %s", argv[3]);
    write_out(argv[3], "ICN#.dat", icn, sizeof icn);
    write_out(argv[3], "icl4.dat", icl4, sizeof icl4);
    write_out(argv[3], "icl8.dat", icl8, sizeof icl8);
    printf("[ICON OK] %s: ICN# 256 B, icl4 512 B, icl8 1,024 B\n", argv[3]);
    return 0;
}
