/*
 * shp2coast.c: a coastline shapefile (ESRI, shape type 3 PolyLine, WGS84 longitude and latitude) as the C
 * header the Map control panel draws from.
 *
 * usage: shp2coast IN.shp OUT.h VERSION ZIP_SHA256
 *
 * Coordinates are rounded to 0.1 degree (int16_t longitude * 10 in -1800..1800, latitude * 10 in
 * -900..900), consecutive equal points are dropped, and a part left with fewer than two points is dropped.
 * The output depends on the input file and the arguments only (no paths, no dates). Standard C, no library.
 * Anything malformed is refused, and no output is written then. The header is written as OUT.h.tmp and
 * takes the place of OUT.h only when all of it is written.
 */
#define _CRT_SECURE_NO_WARNINGS
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { kMaxPoints = 65535, kMaxParts = 65535, kHeaderBytes = 100, kRecordHead = 8, kLineHead = 44 };
enum { kMaxFile = 16 * 1024 * 1024 };

static int16_t g_points[kMaxPoints * 2];
static uint16_t g_starts[kMaxParts + 1];
static uint32_t g_npoints, g_nparts, g_dropped;

static uint32_t be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint32_t le32(const uint8_t *p)
{
    return ((uint32_t)p[3] << 24) | ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | (uint32_t)p[0];
}

static double le_double(const uint8_t *p)
{
    uint64_t bits = ((uint64_t)le32(p + 4) << 32) | le32(p);
    double v;
    memcpy(&v, &bits, sizeof v);
    return v;
}

/* Tenths of a degree, halves away from zero; 0 if v is not within -limit..limit degrees (or not a number). */
static int tenths(double v, int limit, int16_t *out)
{
    if (!(v >= -limit - 0.001 && v <= limit + 0.001))
        return 0;
    *out = (int16_t)(v * 10.0 + (v < 0 ? -0.5 : 0.5));
    return 1;
}

static int fail(const char *why)
{
    fprintf(stderr, "shp2coast: %s\n", why);
    return 0;
}

/* One part: the points first..end-1 of the record's point array. */
static int add_part(const uint8_t *points, uint32_t first, uint32_t end)
{
    uint32_t from = g_npoints;
    for (uint32_t i = first; i < end; i++) {
        int16_t x, y;
        if (!tenths(le_double(points + 16 * (size_t)i), 180, &x) ||
            !tenths(le_double(points + 16 * (size_t)i + 8), 90, &y))
            return fail("a coordinate out of range");
        if (g_npoints > from && g_points[2 * g_npoints - 2] == x && g_points[2 * g_npoints - 1] == y)
            continue;
        if (g_npoints >= kMaxPoints)
            return fail("too many points");
        g_points[2 * g_npoints] = x;
        g_points[2 * g_npoints + 1] = y;
        g_npoints++;
    }
    if (g_npoints - from < 2) {
        g_npoints = from;
        g_dropped++;
        return 1;
    }
    if (g_nparts >= kMaxParts)
        return fail("too many parts");
    g_starts[g_nparts++] = (uint16_t)from;
    return 1;
}

static int record(const uint8_t *p, size_t n)
{
    if (n < 4)
        return fail("a short record");
    if (le32(p) == 0) /* a null shape */
        return 1;
    if (le32(p) != 3 || n < kLineHead)
        return fail("a record that is not a PolyLine");
    uint32_t parts = le32(p + 36), points = le32(p + 40);
    if (parts > kMaxParts || points > kMaxFile / 16 || kLineHead + 4 * (size_t)parts + 16 * (size_t)points > n)
        return fail("a record shorter than its counts");
    const uint8_t *table = p + kLineHead, *xy = table + 4 * (size_t)parts;
    for (uint32_t i = 0; i < parts; i++) {
        uint32_t first = le32(table + 4 * (size_t)i), end = i + 1 < parts ? le32(table + 4 * (size_t)i + 4) : points;
        if (first > end || end > points)
            return fail("a bad part table");
        if (!add_part(xy, first, end))
            return 0;
    }
    return 1;
}

static int parse(const uint8_t *file, size_t n)
{
    if (n < kHeaderBytes || be32(file) != 9994 || le32(file + 28) != 1000)
        return fail("not a shapefile");
    if (le32(file + 32) != 3)
        return fail("not a PolyLine file");
    if ((size_t)be32(file + 24) * 2 != n)
        return fail("the header's length is not the file's");
    for (size_t at = kHeaderBytes; at < n;) {
        if (n - at < kRecordHead)
            return fail("a cut record header");
        size_t len = (size_t)be32(file + at + 4) * 2;
        at += kRecordHead;
        if (len > n - at)
            return fail("a cut record");
        if (!record(file + at, len))
            return 0;
        at += len;
    }
    g_starts[g_nparts] = (uint16_t)g_npoints;
    return g_nparts ? 1 : fail("no lines");
}

static const char *base_name(const char *path)
{
    const char *name = path;
    for (; *path; path++)
        if (*path == '/' || *path == '\\')
            name = path + 1;
    return name;
}

static int write_header(const char *path, const char *in, const char *version, const char *sha)
{
    char tmp[1024];
    if (strlen(path) + sizeof ".tmp" > sizeof tmp)
        return fail("the output's name is too long");
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f)
        return fail("cannot write the header");
    fprintf(f, "/*\n * map_coast_data.h: the world's coastlines for the Map control panel. Generated; do not edit.\n"
               " *\n * Source: %s, version %s, public domain, Natural Earth (naturalearthdata.com).\n"
               " * SHA-256 of the source zip: %s\n"
               " * Converter: tools/host/shp2coast/shp2coast.c\n"
               " * Command: shp2coast %s map_coast_data.h %s\n"
               " *          %s\n"
               " *\n * kMapCoast holds longitude, latitude pairs in tenths of a degree. Part i is the points\n"
               " * kMapCoastStart[i] up to, not including, kMapCoastStart[i + 1].\n */\n",
            in, version, sha, in, version, sha);
    fprintf(f, "#ifndef COPLAND_MAP_COAST_DATA_H\n#define COPLAND_MAP_COAST_DATA_H\n\n#include <stdint.h>\n\n");
    fprintf(f, "enum { kMapCoastPoints = %u, kMapCoastParts = %u };\n\n", (unsigned)g_npoints, (unsigned)g_nparts);
    fprintf(f, "static const int16_t kMapCoast[kMapCoastPoints * 2] = {\n");
    for (uint32_t i = 0; i < g_npoints; i++)
        fprintf(f, "%s%d, %d,%s", i % 6 ? " " : "    ", g_points[2 * i], g_points[2 * i + 1],
                i % 6 == 5 || i + 1 == g_npoints ? "\n" : "");
    fprintf(f, "};\n\nstatic const uint16_t kMapCoastStart[kMapCoastParts + 1] = {\n");
    for (uint32_t i = 0; i <= g_nparts; i++)
        fprintf(f, "%s%u,%s", i % 12 ? " " : "    ", (unsigned)g_starts[i], i % 12 == 11 || i == g_nparts ? "\n" : "");
    fprintf(f, "};\n\n#endif /* COPLAND_MAP_COAST_DATA_H */\n");
    int bad = ferror(f);
    if (fclose(f) != 0 || bad) {
        remove(tmp);
        return fail("cannot write the header");
    }
    if (rename(tmp, path) != 0) {
        (void)remove(path); /* Windows does not rename onto a file */
        if (rename(tmp, path) != 0) {
            remove(tmp);
            return fail("cannot write the header");
        }
    }
    return 1;
}

int main(int argc, char **argv)
{
    if (argc != 5) {
        fprintf(stderr, "usage: shp2coast IN.shp OUT.h VERSION ZIP_SHA256\n");
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f)
        return fail("cannot open the input") + 1;
    uint8_t *file = malloc(kMaxFile + 1);
    size_t n = file ? fread(file, 1, kMaxFile + 1, f) : 0;
    int bad = !file || ferror(f) || n > kMaxFile;
    fclose(f);
    int ok = bad ? fail("cannot read the input") : parse(file, n);
    free(file);
    if (!ok || !write_header(argv[2], base_name(argv[1]), argv[3], argv[4]))
        return 1;
    printf("shp2coast: %u points, %u parts, %u dropped\n", (unsigned)g_npoints, (unsigned)g_nparts,
           (unsigned)g_dropped);
    return 0;
}
