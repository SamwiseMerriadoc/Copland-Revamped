/*
 * Host test of tools/host/shp2coast: a tiny shapefile (the header and two polyline records) is made here,
 * converted, and the header's arrays are compared. Refusals leave no output. Asset-free.
 *
 * usage: test_shp2coast <shp2coast binary> <scratch dir prefix>
 */
#define _CRT_SECURE_NO_WARNINGS
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static const char *g_tool;
static char g_shp[1024], g_out[1024], g_log[1024];
static uint8_t g_file[2048];
static size_t g_len;

static void put32(uint8_t *p, uint32_t v, int big)
{
    for (int i = 0; i < 4; i++)
        p[i] = (uint8_t)(v >> (big ? 24 - 8 * i : 8 * i));
}

static void add32(uint32_t v, int big)
{
    put32(g_file + g_len, v, big);
    g_len += 4;
}

static void add_double(double d)
{
    uint64_t bits;
    memcpy(&bits, &d, sizeof bits);
    add32((uint32_t)bits, 0);
    add32((uint32_t)(bits >> 32), 0);
}

static void add_record(uint32_t number, const uint32_t *parts, uint32_t nparts, const double (*xy)[2], uint32_t n)
{
    add32(number, 1);
    add32((44 + 4 * nparts + 16 * n) / 2, 1);
    add32(3, 0);
    for (int i = 0; i < 4; i++)
        add_double(0.0); /* the box is not looked at */
    add32(nparts, 0);
    add32(n, 0);
    for (uint32_t i = 0; i < nparts; i++)
        add32(parts[i], 0);
    for (uint32_t i = 0; i < n; i++) {
        add_double(xy[i][0]);
        add_double(xy[i][1]);
    }
}

/* Record 1: one part with a repeat after rounding. Record 2: two parts, the second only one point long. */
static void make_file(void)
{
    static const uint32_t one[] = {0}, two[] = {0, 3};
    static const double a[][2] = {{-180.0, -90.0}, {-0.04, 0.04}, {0.01, -0.01}, {139.76, 35.68}};
    static const double b[][2] = {{10.0, 20.0}, {-10.25, -20.25}, {180.0, 90.0}, {5.0, 5.0}};
    memset(g_file, 0, sizeof g_file);
    put32(g_file, 9994, 1);
    put32(g_file + 28, 1000, 0);
    put32(g_file + 32, 3, 0);
    g_len = 100;
    add_record(1, one, 1, a, 4);
    add_record(2, two, 2, b, 4);
    put32(g_file + 24, (uint32_t)(g_len / 2), 1);
}

static int convert(void)
{
    char cmd[8192];
    FILE *f = fopen(g_shp, "wb");
    if (!f || fwrite(g_file, 1, g_len, f) != g_len || fclose(f) != 0)
        return -1;
    remove(g_out);
#ifdef _WIN32
    snprintf(cmd, sizeof cmd, "\"\"%s\" \"%s\" \"%s\" 9.9 abc > \"%s\" 2>&1\"", g_tool, g_shp, g_out, g_log);
#else
    snprintf(cmd, sizeof cmd, "\"%s\" \"%s\" \"%s\" 9.9 abc > \"%s\" 2>&1", g_tool, g_shp, g_out, g_log);
#endif
    return system(cmd);
}

static size_t slurp(char *out, size_t max)
{
    FILE *f = fopen(g_out, "rb");
    size_t n = f ? fread(out, 1, max - 1, f) : 0;
    if (f)
        fclose(f);
    out[n] = 0;
    return n;
}

static void test_convert(void)
{
    static char text[8192], again[8192];
    make_file();
    CHECK(convert() == 0);
    size_t n = slurp(text, sizeof text);
    CHECK(n > 0);
    CHECK(strstr(text, "enum { kMapCoastPoints = 6, kMapCoastParts = 2 };") != NULL);
    CHECK(strstr(text, "kMapCoast[kMapCoastPoints * 2] = {\n    -1800, -900, 0, 0, 1398, 357, 100, 200, -103, -203, 1800, 900,\n};") != NULL);
    CHECK(strstr(text, "kMapCoastStart[kMapCoastParts + 1] = {\n    0, 3, 6,\n};") != NULL);
    CHECK(strstr(text, "version 9.9, public domain, Natural Earth") != NULL);
    CHECK(strstr(text, "SHA-256 of the source zip: abc\n") != NULL);
    CHECK(strchr(text, '\r') == NULL);
    CHECK(convert() == 0 && slurp(again, sizeof again) == n && memcmp(text, again, n) == 0);
}

static void refused(void)
{
    char text[64];
    CHECK(convert() != 0);
    CHECK(slurp(text, sizeof text) == 0);
}

static void test_refusals(void)
{
    make_file();
    g_len -= 2; /* cut */
    refused();
    make_file();
    put32(g_file, 9995, 1);
    refused();
    make_file();
    put32(g_file + 32, 5, 0); /* polygons */
    refused();
    make_file();
    put32(g_file + 100 + 8 + 40, 1000, 0); /* more points than the record has */
    refused();
    make_file();
    put32(g_file + 100 + 8 + 44, 9, 0); /* a part that starts past the end */
    refused();
    make_file();
    put32(g_file + 100 + 8 + 48 + 4, 0x7FF80000u, 0); /* the first longitude is not a number */
    refused();
}

int main(int argc, char **argv)
{
    if (argc != 3)
        return 2;
    g_tool = argv[1];
    snprintf(g_shp, sizeof g_shp, "%s.shp", argv[2]);
    snprintf(g_out, sizeof g_out, "%s.h", argv[2]);
    snprintf(g_log, sizeof g_log, "%s.log", argv[2]);
    test_convert();
    test_refusals();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
