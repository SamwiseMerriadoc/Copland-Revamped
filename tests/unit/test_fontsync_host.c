/*
 * Host test of the "FontSync" panel's reading of fonts (fontsync_logic.h) on a suitcase built here (no font
 * of anyone's), and of the "QuickTime Settings" panel's logic.
 */
#define _CRT_SECURE_NO_WARNINGS
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../../source/copland/system/fontsync_logic.h"
#include "../../source/copland/system/quicktime_panel_logic.h"

static int failures;
#define CHECK(x, what) \
    do { \
        if (!(x)) { \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, what); \
            failures++; \
        } \
    } while (0)

static uint8_t fork_bytes[4096];
static uint32_t fork_len, reads_past;

static int fs_get(void *ctx, uint32_t at, uint8_t *out, uint32_t n)
{
    (void)ctx;
    if (at + n > fork_len) {
        reads_past++;
        return 0;
    }
    memcpy(out, fork_bytes + at, n);
    return 1;
}

static uint32_t put_be(uint8_t *p, uint32_t v, int n)
{
    for (int i = 0; i < n; i++)
        p[i] = (uint8_t)(v >> (8 * (n - 1 - i)));
    return (uint32_t)n;
}

/* An sfnt with maxp, cmap, kern and name (family "Test", style "Plain", maker "Us" as Windows UTF-16). */
static uint32_t make_sfnt(uint8_t *s)
{
    static const char *const strings[2] = {"Test", "Plain"};
    uint32_t at = 12 + 4 * 16, name_at, n = 0, text;
    const uint32_t tags[4] = {0x6D617870u, 0x636D6170u, 0x6B65726Eu, 0x6E616D65u};
    uint32_t off[4], len[4];
    put_be(s, 0x00010000u, 4);
    put_be(s + 4, 4, 2);
    off[0] = at;
    put_be(s + at + 4, 321, 2);
    len[0] = 6;
    at += 8;
    off[1] = at;
    memcpy(s + at, "cmapdata", 8);
    len[1] = 8;
    at += 8;
    off[2] = at;
    memcpy(s + at, "kern", 4);
    len[2] = 4;
    at += 4;
    name_at = at;
    off[3] = at;
    put_be(s + at + 2, 3, 2);
    put_be(s + at + 4, 6 + 3 * 12, 2);
    text = at + 6 + 3 * 12;
    for (int i = 0; i < 2; i++) {
        uint8_t *r = s + at + 6 + 12 * i;
        put_be(r, 1, 2);
        put_be(r + 6, (uint32_t)i + 1u, 2);
        put_be(r + 8, (uint32_t)strlen(strings[i]), 2);
        put_be(r + 10, n, 2);
        memcpy(s + text + n, strings[i], strlen(strings[i]));
        n += (uint32_t)strlen(strings[i]);
    }
    {
        uint8_t *r = s + at + 6 + 24;
        put_be(r, 3, 2);
        put_be(r + 6, 8, 2);
        put_be(r + 8, 4, 2);
        put_be(r + 10, n, 2);
        memcpy(s + text + n, "\0U\0s", 4);
        n += 4;
    }
    at = text + n;
    len[3] = at - name_at;
    for (int i = 0; i < 4; i++) {
        uint8_t *e = s + 12 + 16 * i;
        put_be(e, tags[i], 4);
        put_be(e + 8, off[i], 4);
        put_be(e + 12, len[i], 4);
    }
    return at;
}

/* A resource fork with one FOND (ID 100, "Test": an outline of ID 7 and a 12-point bitmap) and its sfnt. */
static void make_suitcase(void)
{
    static uint8_t fond[128], sfnt[512], map[256];
    uint32_t fl, sl, data = 256, map_at, at;
    memset(fork_bytes, 0, sizeof fork_bytes);
    memset(fond, 0, sizeof fond);
    memset(sfnt, 0, sizeof sfnt);
    memset(map, 0, sizeof map);
    put_be(fond + 52, 1, 2); /* two entries */
    put_be(fond + 54, 0, 2);
    put_be(fond + 58, 7, 2);
    put_be(fond + 60, 12, 2);
    put_be(fond + 64, 1548, 2);
    fl = 66;
    sl = make_sfnt(sfnt);
    at = data;
    at += put_be(fork_bytes + at, fl, 4);
    memcpy(fork_bytes + at, fond, fl);
    at += fl;
    put_be(fork_bytes + at, sl, 4);
    memcpy(fork_bytes + at + 4, sfnt, sl);
    at += 4 + sl;
    map_at = at;
    /* map: 16 header copy, 8 reserved, type list at 28 */
    put_be(map + 24, 28, 2);
    put_be(map + 28, 1, 2); /* two types */
    put_be(map + 30, 0x464F4E44u, 4);
    put_be(map + 36, 2 + 16, 2);
    put_be(map + 38, 0x73666E74u, 4);
    put_be(map + 44, 2 + 16 + 12, 2);
    put_be(map + 46, 100, 2); /* FOND ref */
    put_be(map + 48, 0, 2);   /* name at 0 */
    put_be(map + 50, 0, 4);
    put_be(map + 58, 7, 2); /* sfnt ref */
    put_be(map + 60, 0xFFFF, 2);
    put_be(map + 62, fl + 4, 4);
    put_be(map + 26, 70, 2);
    map[70] = 4;
    memcpy(map + 71, "Test", 4);
    memcpy(fork_bytes + map_at, map, 80);
    put_be(fork_bytes, data, 4);
    put_be(fork_bytes + 4, map_at, 4);
    put_be(fork_bytes + 8, map_at - data, 4);
    put_be(fork_bytes + 12, 80, 4);
    fork_len = map_at + 80;
}

static void fontsync(void)
{
    static FsFork f;
    static FsRef ref;
    static uint8_t profile[2048];
    uint8_t a[kFsMaxRef], b[kFsMaxRef];
    RfRecord r;
    int len, n, m;

    make_suitcase();
    CHECK(fs_open(&f, 0, fork_len), "opens");
    CHECK(fs_families(&f) == 1, "one family");
    CHECK(fs_family(&f, 0, &ref), "read");
    CHECK(ref.kind == (kFsHasTrueType | kFsHasBitmap), "both kinds");
    CHECK(ref.family[0] == 4 && memcmp(ref.family + 1, "Test", 4) == 0, "family");
    CHECK(ref.style[0] == 5 && memcmp(ref.style + 1, "Plain", 5) == 0, "style");
    CHECK(ref.foundry[0] == 2 && memcmp(ref.foundry + 1, "Us", 2) == 0, "maker from the Windows name");
    CHECK(ref.glyphs == 321 && ref.glyph_hash != 0 && ref.kerning && ref.kern_hash != 0, "tables");
    CHECK(!fs_family(&f, 1, &ref), "no second family");

    (void)fs_family(&f, 0, &ref);
    n = fs_flatten(&ref, 31, a);
    m = fs_flatten(&ref, kFsNames, b);
    CHECK(n <= kFsMaxRef && n == 14 + 3 + 4 + 5 + 2, "flattened");
    CHECK(m == 14 + 3 + 4 + 5 && b[2] == 0 && b[4] == 0 && b[5] == 0, "unchecked parts left out");

    len = fs_profile_start(profile, sizeof profile, 31);
    CHECK(len && fs_profile_add(profile, &len, sizeof profile, &ref, 31), "added");
    CHECK(rf_check(profile, len, "FSPf") == kRfOk && rf_count(profile) == 2, "profile");
    CHECK(rf_get(profile, len, 1, &r, 0) && r.key_len == 4 && r.data_len == n && memcmp(r.data, a, (size_t)n) == 0,
          "record");

    /* damaged forks are refused or give nothing, and nothing is read past the end */
    for (uint32_t cut = 0; cut < fork_len; cut += 7) {
        uint32_t whole = fork_len;
        fork_len = cut;
        if (fs_open(&f, 0, cut))
            for (int i = 0; i < fs_families(&f); i++)
                (void)fs_family(&f, i, &ref);
        fork_len = whole;
    }
    CHECK(reads_past == 0, "no read past the end");
    for (uint32_t i = 0; i < fork_len; i++) {
        uint8_t keep = fork_bytes[i];
        fork_bytes[i] = 0xFF;
        if (fs_open(&f, 0, fork_len)) {
            int count = fs_families(&f);
            for (int k = 0; k < count && k < 4; k++)
                (void)fs_family(&f, k, &ref);
        }
        fork_bytes[i] = keep;
    }
    CHECK(reads_past == 0, "no read past the end of a damaged fork");
    CHECK(!fs_open(&f, 0, kFsMaxFile + 1u), "too big");
    CHECK(fs_hit_box(30, kFyCheckTop) == 0 && fs_hit_box(30, kFyCheckTop + 80) == 4 && fs_hit_box(300, 72) == -1,
          "boxes");
    CHECK(fs_on_button(300, 180) && !fs_on_button(200, 180), "button");
}

static void quicktime(void)
{
    static QtColumn c;
    char text[16];
    uint8_t name[40];
    qt_version_text(0x08000000u, text);
    CHECK(strcmp(text, "8.0") == 0, "8.0");
    qt_version_text(0x02518000u, text);
    CHECK(strcmp(text, "2.5.1") == 0, "2.5.1");
    qt_version_text(0x10000000u, text);
    CHECK(strcmp(text, "10.0") == 0, "10.0");
    for (int i = 0; i < 14; i++) {
        name[0] = 2;
        name[1] = 'n';
        name[2] = (uint8_t)('a' + i);
        qt_add(&c, name);
    }
    qt_add(&c, name);
    CHECK(c.count == 15 && c.shown == kQtRows, "ten names of fifteen");
    memset(&c, 0, sizeof c);
    memset(name, 'x', sizeof name);
    name[0] = 39;
    qt_add(&c, name);
    qt_add(&c, name);
    qt_add(&c, 0);
    CHECK(c.count == 3 && c.shown == 1 && c.name[0][0] == kQtNameBytes, "long, twice, none");
    CHECK(qt_column_type(1) == 0x65617420u && qt_column_title(2)[0] == 'M', "columns");
}

int main(void)
{
    fontsync();
    quicktime();
    printf(failures ? "%d failures\n" : "FontSync and QuickTime Settings: all checks passed\n", failures);
    return failures != 0;
}
