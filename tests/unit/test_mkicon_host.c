/*
 * test_mkicon_host.c — CTest for tools/host/mkicon. Asset-free (Rule 17): PAM pictures are made here, in a
 * build-tree directory, and the three outputs are compared byte for byte.
 *
 * usage: test_mkicon_host <mkicon binary> <scratch dir>
 */
#include "coplandhost/buf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static const char *g_case = "";
#define CHECK(cond)                                                                                  \
    do {                                                                                             \
        if (!(cond)) {                                                                               \
            fprintf(stderr, "FAIL %s:%d (%s): %s\n", __FILE__, __LINE__, g_case, #cond);             \
            failures++;                                                                              \
        }                                                                                            \
    } while (0)

static const char *g_tool, *g_dir;
static char g_pam[1024], g_out[1024], g_icn[1100], g_icl4[1100], g_icl8[1100], g_log[1100];
static uint8_t g_px[32 * 32 * 4];

static int run_tool(void)
{
    char cmd[8192];
#ifdef _WIN32
    /* cmd.exe /c drops the first and last quote of a line that starts with one, so wrap it in one more pair */
    snprintf(cmd, sizeof cmd, "\"\"%s\" --pam \"%s\" \"%s\" > \"%s\" 2>&1\"", g_tool, g_pam, g_out, g_log);
#else
    snprintf(cmd, sizeof cmd, "\"%s\" --pam \"%s\" \"%s\" > \"%s\" 2>&1", g_tool, g_pam, g_out, g_log);
#endif
    return system(cmd);
}

/* Writes a PAM of `header` and n pixel bytes, and runs the tool on it. */
static int convert(const char *header, const uint8_t *pixels, size_t n)
{
    static uint8_t file[512 + 32 * 32 * 4 + 1];
    size_t h = strlen(header);
    memcpy(file, header, h);
    memcpy(file + h, pixels, n);
    remove(g_icn);
    remove(g_icl4);
    remove(g_icl8);
    if (ch_write_file(g_pam, file, h + n) != 0)
        return -1;
    return run_tool();
}

#define HEADER(w, h, d, m, t) "P7\nWIDTH " w "\nHEIGHT " h "\nDEPTH " d "\nMAXVAL " m "\nTUPLTYPE " t "\nENDHDR\n"
static const char kRgba[] = HEADER("32", "32", "4", "255", "RGB_ALPHA");
static const char kRgb[] = HEADER("32", "32", "3", "255", "RGB");

/* 1 if the file holds exactly these n bytes. */
static int holds(const char *path, const uint8_t *want, size_t n)
{
    ch_buf b;
    if (ch_read_file(path, &b) != 0)
        return 0;
    int same = b.len == n && memcmp(b.p, want, n) == 0;
    ch_buf_free(&b);
    return same;
}

static void set(int x, int y, unsigned rgb, int alpha)
{
    uint8_t *p = g_px + 4 * (32 * y + x);
    p[0] = (uint8_t)(rgb >> 16);
    p[1] = (uint8_t)(rgb >> 8);
    p[2] = (uint8_t)rgb;
    p[3] = (uint8_t)alpha;
}

static void test_pixels(void)
{
    static uint8_t icn[256], icl4[512], icl8[1024];
    g_case = "pixels";
    memset(g_px, 0, sizeof g_px); /* all transparent, though black underneath */
    set(0, 0, 0xFF0000, 255);     /* pure red */
    set(1, 0, 0xFFFFFF, 255);
    set(2, 0, 0x000000, 255);
    set(31, 0, 0x000000, 255);
    set(8, 0, 0x000000, 128);  /* just opaque */
    set(9, 0, 0x000000, 127);  /* just transparent */
    set(0, 31, 0x808080, 255); /* luminance 128: not in the 1-bit picture */
    set(1, 31, 0x7F7F7F, 255); /* 127: in it */
    CHECK(convert(kRgba, g_px, sizeof g_px) == 0);
    /* 1 bit: leftmost pixel = highest bit; picture, then mask */
    icn[0] = 0xA0;     /* red (luminance 76), black at x = 2 */
    icn[1] = 0x80;     /* x = 8 */
    icn[3] = 0x01;     /* x = 31 */
    icn[124] = 0x40;   /* (1, 31) */
    icn[128] = 0xE0;
    icn[129] = 0x80;
    icn[131] = 0x01;
    icn[128 + 124] = 0xC0;
    CHECK(holds(g_icn, icn, sizeof icn));
    icl4[0] = 0x30;    /* red 3, white 0 */
    icl4[1] = 0xF0;    /* black 15, transparent */
    icl4[4] = 0xF0;    /* x = 8, 9 */
    icl4[15] = 0x0F;   /* x = 31 */
    icl4[496] = 0xDD;  /* both greys are nearest to 808080 */
    CHECK(holds(g_icl4, icl4, sizeof icl4));
    icl8[0] = 35;
    icl8[2] = 255;
    icl8[8] = 255;
    icl8[31] = 255;
    /* greys near 0x80: the grey ramp's 0x88 is index 249, its 0x77 index 250 */
    icl8[992] = 249;
    icl8[993] = 250;
    CHECK(holds(g_icl8, icl8, sizeof icl8));
}

/* Each colour of the tables goes to its own index. */
static void test_tables(void)
{
    static const unsigned sixteen[16] = {0xFFFFFF, 0xFCF305, 0xFF6402, 0xDD0806, 0xF20884, 0x4600A5,
                                         0x0000D4, 0x02ABEA, 0x1FB714, 0x006411, 0x562C05, 0x90713A,
                                         0xC0C0C0, 0x808080, 0x404040, 0x000000};
    static const struct {
        unsigned rgb;
        int index;
    } anchors[] = {{0xFFFFFF, 0},   {0xFFFF00, 5},   {0xFF0000, 35},  {0x333333, 172}, {0x0000FF, 210},
                   {0x000033, 214}, {0xEE0000, 215}, {0x110000, 224}, {0x00EE00, 225}, {0x001100, 234},
                   {0x0000EE, 235}, {0x000011, 244}, {0xEEEEEE, 245}, {0x111111, 254}, {0x000000, 255}};
    ch_buf b;
    g_case = "16 colours";
    memset(g_px, 0, sizeof g_px);
    for (int i = 0; i < 16; i++)
        set(i, 0, sixteen[i], 255);
    CHECK(convert(kRgba, g_px, sizeof g_px) == 0);
    CHECK(ch_read_file(g_icl4, &b) == 0 && b.len == 512);
    if (b.len == 512) {
        for (int i = 0; i < 16; i++)
            CHECK(((b.p[i / 2] >> ((i & 1) ? 0 : 4)) & 15) == i);
        ch_buf_free(&b);
    }
    g_case = "256 colours";
    memset(g_px, 0, sizeof g_px);
    for (int i = 0; i < (int)(sizeof anchors / sizeof anchors[0]); i++)
        set(i, 0, anchors[i].rgb, 255);
    CHECK(convert(kRgba, g_px, sizeof g_px) == 0);
    CHECK(ch_read_file(g_icl8, &b) == 0 && b.len == 1024);
    if (b.len == 1024) {
        for (int i = 0; i < (int)(sizeof anchors / sizeof anchors[0]); i++)
            CHECK(b.p[i] == anchors[i].index);
        ch_buf_free(&b);
    }
}

static void test_depth3(void)
{
    static uint8_t rgb[32 * 32 * 3], icn[256], icl4[512], icl8[1024];
    g_case = "DEPTH 3";
    memset(rgb, 0xFF, sizeof rgb);
    rgb[0] = rgb[1] = rgb[2] = 0;
    CHECK(convert(kRgb, rgb, sizeof rgb) == 0);
    memset(icn + 128, 0xFF, 128); /* all opaque */
    icn[0] = 0x80;
    icl4[0] = 0xF0;
    icl8[0] = 255;
    CHECK(holds(g_icn, icn, sizeof icn) && holds(g_icl4, icl4, sizeof icl4) && holds(g_icl8, icl8, sizeof icl8));
}

static void refused(const char *what, const char *header, size_t n)
{
    g_case = what;
    CHECK(convert(header, g_px, n) != 0);
    CHECK(!ch_path_exists(g_icn) && !ch_path_exists(g_icl4) && !ch_path_exists(g_icl8));
}

static void test_refusals(void)
{
    static uint8_t longer[32 * 32 * 4 + 1];
    memset(g_px, 0, sizeof g_px);
    refused("width", HEADER("16", "32", "4", "255", "RGB_ALPHA"), sizeof g_px);
    refused("height", HEADER("32", "33", "4", "255", "RGB_ALPHA"), sizeof g_px);
    refused("maxval", HEADER("32", "32", "4", "65535", "RGB_ALPHA"), sizeof g_px);
    refused("tuple type", HEADER("32", "32", "4", "255", "CMYK"), sizeof g_px);
    refused("type and depth", HEADER("32", "32", "3", "255", "RGB_ALPHA"), 32 * 32 * 3);
    refused("not a number", HEADER("32x", "32", "4", "255", "RGB_ALPHA"), sizeof g_px);
    refused("missing line", "P7\nWIDTH 32\nHEIGHT 32\nDEPTH 4\nMAXVAL 255\nENDHDR\n", sizeof g_px);
    refused("line twice", "P7\nWIDTH 32\nWIDTH 32\nHEIGHT 32\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n",
            sizeof g_px);
    refused("no ENDHDR", "P7\nWIDTH 32\nHEIGHT 32\n", 0);
    refused("P6", "P6\n32 32\n255\n", 32 * 32 * 3);
    refused("truncated", kRgba, sizeof g_px - 1);
    g_case = "extra data";
    CHECK(convert(kRgba, longer, sizeof longer) != 0);
    CHECK(!ch_path_exists(g_icn));
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: test_mkicon_host <mkicon binary> <scratch dir>\n");
        return 2;
    }
    g_tool = argv[1];
    g_dir = argv[2];
    if (ch_mkdirs(g_dir) != 0) {
        fprintf(stderr, "cannot create %s\n", g_dir);
        return 2;
    }
    snprintf(g_pam, sizeof g_pam, "%s/in.pam", g_dir);
    snprintf(g_out, sizeof g_out, "%s/out", g_dir);
    snprintf(g_icn, sizeof g_icn, "%s/ICN#.dat", g_out);
    snprintf(g_icl4, sizeof g_icl4, "%s/icl4.dat", g_out);
    snprintf(g_icl8, sizeof g_icl8, "%s/icl8.dat", g_out);
    snprintf(g_log, sizeof g_log, "%s/mkicon_test.log", g_dir);
    test_pixels();
    test_tables();
    test_depth3();
    test_refusals();
    remove(g_pam);
    remove(g_icn);
    remove(g_icl4);
    remove(g_icl8);
    remove(g_log);
    if (failures) {
        fprintf(stderr, "test_mkicon_host: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_mkicon_host: all checks passed\n");
    return 0;
}
