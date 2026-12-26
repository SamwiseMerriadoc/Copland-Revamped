/* Host test of theming_studio_logic.h: names, hit testing, the list's scrolling, and the order of the file
 * operations with a failure injected at each of them. Asset-free. */
#ifdef _MSC_VER
#pragma warning(disable : 4127) /* constant CHECK()s are meant */
#endif
#include "../../source/copland/system/theming_studio_logic.h"
#include "../../source/copland/system/small_panel_rules.h" /* kSpGroupRight */

#include <stdio.h>
#include <string.h>

static int g_checks, g_failures;

#define CHECK(x) \
    do { \
        g_checks++; \
        if (!(x)) { \
            g_failures++; \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); \
        } \
    } while (0)

/* ---- the fake folder: the base theme, one temporary file, the names taken ---- */
enum {
    kFailNone,
    kFailExists,
    kFailRead,
    kFailTooBig,
    kFailSpace,
    kFailCreate,
    kFailWrite,
    kFailReadBack,
    kFailShort,
    kFailDiffers,
    kFailInfo,
    kFailRename,
    kFailTaken
};
static int g_fail, g_temp, g_typed, g_made, g_removed, g_creates;
static uint8_t g_base[512], g_disk[512];
static long g_base_len, g_disk_len;

static int ts_io_exists(const char *name, int len)
{
    if (g_fail == kFailExists)
        return -1;
    return len == 5 && memcmp(name, "Taken", 5) == 0;
}

static long ts_io_read_base(uint8_t *buf, long max)
{
    if (g_fail == kFailRead || g_base_len > max)
        return -1;
    memcpy(buf, g_base, (size_t)g_base_len);
    return g_fail == kFailTooBig ? max + 1 : g_base_len;
}

static uint32_t ts_io_free_space(void)
{
    return g_fail == kFailSpace ? (uint32_t)g_base_len + kTsSpare - 1 : 0x1000000u;
}

static int ts_io_create_temp(void)
{
    if (g_fail == kFailCreate)
        return -1;
    g_temp = 1;
    g_creates++;
    g_disk_len = 0;
    return 0;
}

static int ts_io_write_temp(const uint8_t *buf, long len)
{
    CHECK(g_temp);
    if (g_fail == kFailWrite)
        return -1;
    memcpy(g_disk, buf, (size_t)len);
    g_disk_len = len;
    return 0;
}

static long ts_io_read_temp(uint8_t *buf, long max)
{
    if (g_fail == kFailReadBack)
        return -1;
    long n = g_disk_len < max ? g_disk_len : max;
    memcpy(buf, g_disk, (size_t)n);
    if (g_fail == kFailDiffers)
        buf[n - 1] ^= 1;
    return g_fail == kFailShort ? n - 1 : n;
}

static int ts_io_set_info(void)
{
    if (g_fail == kFailInfo)
        return -1;
    g_typed = 1;
    return 0;
}

static int ts_io_rename(const char *name, int len)
{
    (void)name;
    (void)len;
    CHECK(g_typed); /* type and creator come before the final name */
    if (g_fail == kFailRename)
        return -1;
    if (g_fail == kFailTaken)
        return 1;
    g_temp = 0;
    g_made++;
    return 0;
}

static void ts_io_remove_temp(void)
{
    CHECK(g_temp);
    g_temp = 0;
    g_removed++;
}

/* The smallest theme: the four resources the loader needs and a table of one gray. */
static void make_base(void)
{
    static const char types[5][5] = {"tdat", "idoi", "plut", "clr#", "clut"};
    static const uint16_t ids[5] = {1, 0, 386, 384, 7000};
    uint8_t *f = g_base, *map;
    memset(f, 0, sizeof g_base);
    uint32_t data = 0;
    uint32_t at[5];
    for (int i = 0; i < 5; i++) {
        uint32_t len = i == 4 ? 16 : 0;
        at[i] = data;
        tr_put16(f + 16 + data + 2, len);
        data += 4 + len;
    }
    uint8_t *clut = f + 16 + at[4] + 4;
    tr_put16(clut + 10, 0x8888);
    tr_put16(clut + 12, 0x8888);
    tr_put16(clut + 14, 0x8888);
    map = f + 16 + data;
    tr_put16(map + 24, 28);
    tr_put16(map + 28, 4);
    for (int i = 0; i < 5; i++) {
        uint8_t *t = map + 30 + 8 * i, *ref = map + 70 + 12 * i;
        memcpy(t, types[i], 4);
        tr_put16(t + 6, (uint32_t)(70 - 28 + 12 * i));
        tr_put16(ref, ids[i]);
        tr_put16(ref + 6, at[i]);
    }
    tr_put16(f + 2, 16);
    tr_put16(f + 6, 16 + data);
    tr_put16(f + 10, data);
    tr_put16(f + 14, 130);
    g_base_len = (long)(16 + data + 130);
}

static int make(const char *name, int fail)
{
    static uint8_t fork[512], back[512];
    g_fail = fail;
    g_typed = 0;
    TsColors colors;
    ts_colors_start(&colors);
    ts_set_color(&colors, kTsBoth, 0, ts_color(0));
    TrScheme scheme = ts_scheme(&colors, 55);
    return ts_make(name, (int)strlen(name), &scheme, fork, back, sizeof fork);
}

static void test_make(void)
{
    make_base();
    uint8_t base[512];
    memcpy(base, g_base, sizeof base);
    CHECK(make("Copper Theme", kFailNone) == kTsDone);
    CHECK(g_made == 1 && !g_temp && !g_removed);
    CHECK(g_disk_len == g_base_len && memcmp(g_disk, g_base, (size_t)g_base_len) != 0);
    CHECK(memcmp(base, g_base, sizeof base) == 0); /* the base is only read */
    CHECK(make("Taken", kFailNone) == kTsExists && g_creates == 1);
    CHECK(make("", kFailNone) == kTsBadName);
    CHECK(make("a:b", kFailNone) == kTsBadName);
    CHECK(make("0123456789012345678901234567890123", kFailNone) == kTsBadName);
    static const struct {
        int fail, reason, created;
    } cases[] = {
        {kFailExists, kTsWriteFailed, 0}, {kFailRead, kTsReadFailed, 0},   {kFailTooBig, kTsReadFailed, 0},
        {kFailSpace, kTsNoSpace, 0},      {kFailCreate, kTsWriteFailed, 0}, {kFailWrite, kTsWriteFailed, 1},
        {kFailReadBack, kTsWriteFailed, 1}, {kFailShort, kTsWriteFailed, 1}, {kFailDiffers, kTsWriteFailed, 1},
        {kFailInfo, kTsWriteFailed, 1},   {kFailRename, kTsWriteFailed, 1}, {kFailTaken, kTsExists, 1},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        int creates = g_creates, removed = g_removed;
        CHECK(make("New", cases[i].fail) == cases[i].reason);
        CHECK(g_creates - creates == cases[i].created && g_removed - removed == cases[i].created);
        CHECK(!g_temp && g_made == 1); /* nothing is left behind */
    }
    { /* a text color for a theme that has no entry for it (its 'clr#' is empty: not readable) */
        static uint8_t fork[512], back[512];
        TrScheme s = {kTrText, 55, {0, 0, 0}, {0, 0, 0}, {0, 0, 0x8000}};
        g_fail = kFailNone;
        int creates = g_creates;
        CHECK(ts_make("New", 3, &s, fork, back, sizeof fork) == kTsNotRecolored && g_creates == creates);
    }
    g_base[3] = 0xFF; /* a damaged base */
    int creates = g_creates;
    CHECK(make("New", kFailNone) == kTsNotRecolored && g_creates == creates);
    for (int i = 0; i < kTsReasons; i++)
        CHECK(strlen(ts_message(i)) > 0 && strlen(ts_message(i)) < 45);
    CHECK(!*ts_message(-1) && !*ts_message(kTsReasons));
}

static void type(TsName *n, const char *s)
{
    while (*s)
        (void)ts_name_key(n, (uint8_t)*s++);
}

static void test_name(void)
{
    TsName n;
    memset(&n, 0, sizeof n);
    ts_name_default(&n, 0);
    CHECK(strcmp(n.text, "Copper Theme") == 0 && !n.typed);
    ts_name_default(&n, 7);
    CHECK(strcmp(n.text, "Turquoise Theme") == 0);
    ts_name_select_all(&n);
    type(&n, "Mine");
    CHECK(strcmp(n.text, "Mine") == 0 && n.typed && n.len == 4 && n.caret == 4);
    ts_name_default(&n, 2);
    CHECK(strcmp(n.text, "Mine") == 0); /* the user's name stays */
    CHECK(!ts_name_key(&n, ':') && !ts_name_key(&n, 9) && !ts_name_key(&n, 13));
    CHECK(ts_name_key(&n, kTsKeyLeft) && ts_name_key(&n, kTsKeyLeft));
    type(&n, "x");
    CHECK(strcmp(n.text, "Mixne") == 0);
    CHECK(ts_name_key(&n, kTsKeyBackspace) && strcmp(n.text, "Mine") == 0);
    CHECK(ts_name_key(&n, kTsKeyDelete) && strcmp(n.text, "Mie") == 0);
    ts_name_select_all(&n);
    CHECK(ts_name_key(&n, kTsKeyBackspace) && n.len == 0 && !n.text[0]);
    CHECK(!ts_name_key(&n, kTsKeyBackspace) && !ts_name_key(&n, kTsKeyLeft));
    type(&n, "0123456789012345678901234567890123456789");
    CHECK(n.len == kTsNameMax && (int)strlen(n.text) == kTsNameMax);
    CHECK(ts_name_key(&n, kTsKeyLeft) && !ts_name_key(&n, 'a'));
    for (int c = 0; c < kTsSwatches + 1; c++) {
        memset(&n, 0, sizeof n);
        ts_name_default(&n, c);
        CHECK(ts_name_valid(n.text, n.len));
    }
    CHECK(ts_name_valid("\x8A", 1) && !ts_name_valid("a\r", 2));
}

static void test_colors(void)
{
    TsColors c;
    ts_colors_start(&c);
    TrScheme s = ts_scheme(&c, 55);
    CHECK(s.parts == 0 && s.strength == 55 && ts_name_color(&c) == kTsOriginal);
    for (int a = 0; a < kTsApplies; a++)
        CHECK(ts_shown_color(&c, a) == kTsOriginal);
    ts_set_color(&c, kTsText, 5, ts_color(0));
    CHECK(ts_scheme(&c, 30).parts == kTrText && ts_name_color(&c) == 5);
    ts_set_color(&c, kTsHighlights, 1, ts_color(0));
    CHECK(ts_scheme(&c, 30).parts == (kTrText | kTrHighlights) && ts_name_color(&c) == 1);
    CHECK(ts_shown_color(&c, kTsBoth) == kTsOriginal && ts_shown_color(&c, kTsHighlights) == 1);
    ts_set_color(&c, kTsWindows, 2, ts_color(0));
    CHECK(ts_name_color(&c) == 2 && ts_shown_color(&c, kTsBoth) == kTsOriginal);
    ts_set_color(&c, kTsBoth, 7, ts_color(0));
    CHECK(ts_shown_color(&c, kTsBoth) == 7 && c.color[2] == 5);
    s = ts_scheme(&c, 80);
    CHECK(s.windows.g == 0xAAAA && s.highlights.g == 0xAAAA && s.text.b == 0xCCCC && s.parts == 7);
    ts_set_color(&c, kTsBoth, kTsOther, ts_color(0x123456));
    CHECK(ts_shown_color(&c, kTsBoth) == kTsOther && ts_name_color(&c) == kTsOther);
    ts_set_color(&c, kTsWindows, kTsOther, ts_color(0x654321));
    CHECK(ts_shown_color(&c, kTsBoth) == kTsOriginal && ts_shown_color(&c, kTsWindows) == kTsOther);
    CHECK(ts_scheme(&c, 55).windows.r == 0x6565);
    ts_set_color(&c, kTsBoth, kTsOriginal, ts_color(0));
    CHECK(ts_scheme(&c, 55).parts == kTrText);
    TsName n;
    memset(&n, 0, sizeof n);
    ts_name_default(&n, kTsOriginal);
    CHECK(strcmp(n.text, "New Theme") == 0);
    ts_name_default(&n, kTsOther);
    CHECK(strcmp(n.text, "Custom Theme") == 0);
}

/* The places a click means something, as rectangles: none over another, all in the window. */
static void test_overlaps(void)
{
    int box[40][4], n = 0;
#define ADD(l, t, r, b) (box[n][0] = (l), box[n][1] = (t), box[n][2] = (r), box[n][3] = (b), n++)
    ADD(kTsListLeft, kTsListTop, kTsListRight, kTsListBottom);
    for (int i = 0; i < kTsApplies; i++)
        ADD(kTsAppliesLeft[i], kTsAppliesMid - 8, kTsAppliesLeft[i] + kTsAppliesWide[i], kTsAppliesMid + 8);
    for (int i = 0; i < kTsSwatches; i++)
        ADD(kTsSwatchLeft + i * kTsSwatchStep - 3, kTsSwatchTop - 3,
            kTsSwatchLeft + i * kTsSwatchStep + kTsSwatchWide + 3, kTsSwatchTop + kTsSwatchHigh + 3);
    ADD(kTsOtherLeft, kTsOtherTop, kTsOtherRight, kTsOtherBottom);
    ADD(kTsOriginalLeft, kTsOtherTop, kTsOriginalRight, kTsOtherBottom);
    for (int i = 0; i < kTsStrengths; i++)
        ADD(kTsStrengthLeft[i], kTsStrengthMid - 8, kTsStrengthLeft[i] + 76, kTsStrengthMid + 8);
    ADD(kTsScreenLeft, kTsScreenMid - 8, kTsScreenLeft + kTsScreenWide, kTsScreenMid + 8);
    ADD(kTsNameLeft, kTsNameTop, kTsNameRight, kTsNameBottom);
    ADD(kTsMakeLeft, kTsMakeTop, kTsMakeRight, kTsMakeBottom);
#undef ADD
    for (int i = 0; i < n; i++) {
        CHECK(box[i][0] >= 0 && box[i][1] >= 0 && box[i][2] <= kTsWidth && box[i][3] <= kTsHeight);
        for (int k = i + 1; k < n; k++)
            CHECK(box[i][2] <= box[k][0] || box[k][2] <= box[i][0] || box[i][3] <= box[k][1] ||
                  box[k][3] <= box[i][1]);
    }
    for (int i = 0; i < kTsApplies; i++)
        CHECK(ts_applies_at(kTsAppliesLeft[i] + 6, kTsAppliesMid) == i);
    CHECK(ts_applies_at(0, kTsAppliesMid) == -1);
    /* every radio button stays inside the group and clear of the next one */
    for (int i = 0; i < kTsApplies; i++) {
        CHECK(kTsAppliesLeft[i] + kTsAppliesWide[i] + 6 <= kSpGroupRight);
        if (i + 1 < kTsApplies)
            CHECK(kTsAppliesLeft[i] + kTsAppliesWide[i] + 4 <= kTsAppliesLeft[i + 1]);
    }
    CHECK(kTsHeight <= 420);
}

/* Held down, the keys that press a button act once. */
static void test_repeat(void)
{
    CHECK(!sp_key_repeats(13) && !sp_key_repeats(3) && !sp_key_repeats(27));
    CHECK(sp_key_repeats('a') && sp_key_repeats(8) && sp_key_repeats(30) && sp_key_repeats(31));
}

static void test_layout(void)
{
    for (int i = 0; i < kTsSwatches; i++)
        CHECK(ts_swatch_at(kTsSwatchLeft + i * kTsSwatchStep + 5, kTsSwatchTop + 5) == i);
    CHECK(ts_swatch_at(0, 0) == -1 && kTsSwatchLeft + kTsSwatches * kTsSwatchStep <= kTsWidth);
    for (int i = 0; i < kTsStrengths; i++)
        CHECK(ts_strength_at(kTsStrengthLeft[i] + 6, kTsStrengthMid) == i);
    CHECK(ts_strength_at(0, kTsStrengthMid) == -1);
    CHECK(ts_row_at(kTsListLeft + 5, kTsListTop + 2, 0, 2) == 0);
    CHECK(ts_row_at(kTsListLeft + 5, kTsListTop + 2 + 2 * kTsRowHigh, 0, 2) == -1);
    CHECK(ts_row_at(kTsListLeft + 5, kTsListTop + 2, 2, 5) == 2);
    CHECK(ts_scroll(0, 4, 5) == 2 && ts_scroll(2, 0, 5) == 0 && ts_scroll(7, -1, 5) == 2 && ts_scroll(0, 1, 2) == 0);
    CHECK(kTsMakeBottom < kTsHeight && kTsHeight + 42 <= 480 && kTsWidth <= 640);
}

int main(void)
{
    test_name();
    test_colors();
    test_layout();
    test_repeat();
    test_overlaps();
    test_make();
    printf("theming_studio: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
