/*
 * Host test of what "Energy" and "Control Panels Startup" decide (source/copland/system/energy_settings.h):
 * slider stops and seconds, the limits between the three times, the preferences text, the words beside a
 * slider, and the check that tells our Power library from D11E4's before anything in it is called. With the
 * path of the canonical Power.pef as argument, that check is also tried on the real file.
 */
#ifdef _MSC_VER
/* fopen */
#pragma warning(disable : 4996)
#endif
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define PK_FN static inline
#include "../../source/copland/system/energy_settings.h"

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static void test_stops(void)
{
    static const uint32_t want[kEnStops] = {300, 600, 900, 1200, 1800, 2700, 3600, 7200, 10800, 0};
    for (int i = 0; i < kEnStops; i++) {
        CHECK(en_seconds(i) == want[i]);
        CHECK(en_stop(want[i]) == i);
    }
    CHECK(en_seconds(-1) == 0 && en_seconds(kEnStops) == 0);
    CHECK(en_stop(60) == 0 && en_stop(420) == 0 && en_stop(460) == 1);
    CHECK(en_stop(450) == 0); /* of two as near, the shorter one */
    CHECK(en_stop(100000) == 8);
    CHECK(en_stop_at(-40, 9) == 0 && en_stop_at(0, 9) == 0 && en_stop_at(14, 9) == 0 && en_stop_at(15, 9) == 1);
    CHECK(en_stop_at(270, 9) == 9 && en_stop_at(999, 9) == 9 && en_stop_at(999, 3) == 3);
}

static void test_limits(void)
{
    EnTimes t = {{0, 0, 0}};
    CHECK(en_limit(600, 0) == 600 && en_limit(600, 300) == 300 && en_limit(300, 600) == 300 && en_limit(0, 300) == 0);
    CHECK(en_most_stop(0) == 8 && en_most_stop(300) == 0 && en_most_stop(1800) == 4 && en_most_stop(2000) == 4);
    CHECK(en_most_stop(10800) == 8 && en_most_stop(60) == 0);
    en_change(&t, kEnDisplay, 3600); /* sleep "Never": the others are free */
    en_change(&t, kEnDisk, 7200);
    CHECK(t.seconds[kEnDisplay] == 3600 && t.seconds[kEnDisk] == 7200 && t.seconds[kEnSleep] == 0);
    en_change(&t, kEnSleep, 1800); /* a shorter sleep time takes them down */
    CHECK(t.seconds[kEnSleep] == 1800 && t.seconds[kEnDisplay] == 1800 && t.seconds[kEnDisk] == 1800);
    en_change(&t, kEnDisplay, 3600); /* and they cannot pass it */
    CHECK(t.seconds[kEnDisplay] == 1800);
    en_change(&t, kEnDisplay, 0);
    en_change(&t, kEnSleep, 0);
    CHECK(t.seconds[kEnDisplay] == 0 && t.seconds[kEnDisk] == 1800 && t.seconds[kEnSleep] == 0);
    CHECK(en_separate_start(kEnDisplay, 0) == 900 && en_separate_start(kEnDisk, 0) == 1800); /* a box ticked */
    CHECK(en_separate_start(kEnDisplay, 3600) == 900 && en_separate_start(kEnDisk, 3600) == 1800);
    CHECK(en_separate_start(kEnDisplay, 600) == 600 && en_separate_start(kEnDisk, 1200) == 1200);
}

static void test_prefs(void)
{
    static const char file[] = "sleep=10800\rdisplay=300\rdisk=0\r";
    EnTimes t = {{1, 2, 3}};
    char out[64];
    CHECK(en_prefs_parse(file, (int)strlen(file), &t) == 7);
    CHECK(t.seconds[kEnSleep] == 10800 && t.seconds[kEnDisplay] == 300 && t.seconds[kEnDisk] == 0);
    CHECK(en_prefs_format(out, &t) == (int)strlen(file) && memcmp(out, file, strlen(file)) == 0);
    t.seconds[kEnSleep] = 7;
    CHECK(en_prefs_parse("display=600\n", 12, &t) == 2 && t.seconds[kEnDisplay] == 600 && t.seconds[kEnSleep] == 7);
    CHECK(en_prefs_parse("", 0, &t) == 0);
    CHECK(en_prefs_parse("sleep=\rxsleep=5\rsleep=999999999999\r", 36, &t) == 0 && t.seconds[kEnSleep] == 7);
    CHECK(en_prefs_parse("sleep=604800", 12, &t) == 1 && t.seconds[kEnSleep] == 604800);
    CHECK(en_prefs_parse("sleep=604801", 12, &t) == 0);
    t.seconds[0] = t.seconds[1] = t.seconds[2] = kEnMostSeconds;
    CHECK(en_prefs_format(out, &t) < 64);
}

static int start_is(const char *file, uint32_t sleep, uint32_t display, uint32_t disk)
{
    EnTimes t = {{1, 2, 3}};
    en_start_times(file, (int)strlen(file), &t);
    return t.seconds[kEnSleep] == sleep && t.seconds[kEnDisplay] == display && t.seconds[kEnDisk] == disk;
}

static void test_start_times(void)
{
    CHECK(start_is("", 0, 900, 1800));                                     /* no file, or an empty one */
    CHECK(start_is("\x01garbage\rsleep=\rdisplay=x\rdisk=99999999\r", 0, 900, 1800)); /* damaged */
    CHECK(start_is("sleep=3600\rdisplay=300\rdisk=600\r", 3600, 300, 600));
    CHECK(start_is("disk=600\r", 0, 900, 600));                            /* one line only */
    CHECK(start_is("display=1200\r", 0, 1200, 1800));
    CHECK(start_is("display=0\r", 0, 0, 1800));                            /* "Never" stays */
    CHECK(start_is("display=0\rdisk=0\r", 0, 0, 0));
    CHECK(start_is("sleep=600\r", 600, 600, 600));                         /* both limited */
    CHECK(start_is("sleep=600\rdisplay=0\r", 600, 0, 600));
    CHECK(start_is("sleep=0\rdisplay=7200\rdisk=10800\r", 0, 7200, 10800)); /* nothing limited */
}

static void test_words(void)
{
    static const struct { uint32_t seconds; const char *words; } want[] = {
        {0, "Never"}, {60, "1 minute"}, {300, "5 minutes"}, {2700, "45 minutes"}, {3600, "1 hour"},
        {7200, "2 hours"}, {10800, "3 hours"}, {5400, "1 h 30 min"}, {61, "2 minutes"}};
    char out[32];
    for (int i = 0; i < (int)(sizeof want / sizeof want[0]); i++) {
        en_words(out, want[i].seconds);
        CHECK(strcmp(out, want[i].words) == 0);
    }
}

/* The first words of PMFeatures' code: ours (entry code, then the routine) and D11E4's debugger stub. */
static void test_library_check(void)
{
    static const uint32_t ours[] = {0x7C0802A6u, 0x90010008u, 0x9421FFC0u, 0x48000015u /* bl +20 */,
                                    0x38210040u, 0x80010008u, 0x7C0803A6u, 0x4E800020u,
                                    0x38600200u, 0x4E800020u};
    static const uint32_t back[] = {0x38600200u, 0x4E800020u, 0x7C0802A6u, 0x90010008u, 0x9421FFC0u,
                                    0x4BFFFFEDu /* bl -20 */, 0x38210040u};
    static const uint32_t apple[] = {0x7C0802A6u, 0x90010008u, 0x9421FFC0u, 0x8062FFF8u, 0x306304F8u,
                                     0x48000D31u, 0x80410014u};
    uint32_t other[10];
    CHECK(en_power_is_ours(ours));
    CHECK(en_power_is_ours(back + 2));
    CHECK(en_power_is_ours(ours + 8)); /* without entry code */
    CHECK(!en_power_is_ours(apple));
    memcpy(other, ours, sizeof other);
    other[8] = 0x38600000u; /* a PMFeatures that returns something else */
    CHECK(!en_power_is_ours(other));
}

/* ---- the canonical library: find PMFeatures' code through the PEF's export table ---- */
static unsigned char gFile[65536];
static uint32_t gCode[16384];

static uint32_t be32(uint32_t at)
{
    return (uint32_t)gFile[at] << 24 | (uint32_t)gFile[at + 1] << 16 | (uint32_t)gFile[at + 2] << 8 |
           (uint32_t)gFile[at + 3];
}

static void test_library_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    size_t n = f ? fread(gFile, 1, sizeof gFile, f) : 0;
    if (f)
        fclose(f);
    CHECK(n > 40 + 3 * 28 && n < sizeof gFile);
    if (n <= 40 + 3 * 28)
        return;
    uint32_t offset[3] = {0, 0, 0}, length[3] = {0, 0, 0}, sections = be32(32) >> 16;
    for (uint32_t i = 0; i < sections && i < 8; i++) {
        uint32_t at = 40 + 28 * i, kind = gFile[at + 24];
        int slot = kind == 0 ? 0 : kind == 1 ? 1 : kind == 4 ? 2 : -1; /* code, unpacked data, loader */
        if (slot >= 0) {
            length[slot] = be32(at + 16);
            offset[slot] = be32(at + 20);
        }
    }
    CHECK(length[0] && length[1] && length[2]);
    if (!length[0] || !length[1] || !length[2])
        return;
    for (uint32_t i = 0; i < length[0] / 4 && i < 16384; i++)
        gCode[i] = be32(offset[0] + 4 * i);
    uint32_t loader = offset[2], strings = loader + be32(loader + 40), slots = 1u << be32(loader + 48);
    uint32_t count = be32(loader + 52), keys = loader + be32(loader + 44) + 4 * slots, symbols = keys + 4 * count;
    int found = 0;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t len = be32(keys + 4 * i) >> 16, name = strings + (be32(symbols + 10 * i) & 0xFFFFFFu);
        if (len == 10 && memcmp(gFile + name, "PMFeatures", 10) == 0) {
            uint32_t vector = be32(symbols + 10 * i + 4), code = be32(offset[1] + vector);
            found = 1;
            CHECK(code / 4 + 8 < 16384 && en_power_is_ours(gCode + code / 4));
        }
    }
    CHECK(found);
}

int main(int argc, char **argv)
{
    test_stops();
    test_limits();
    test_prefs();
    test_start_times();
    test_words();
    test_library_check();
    if (argc > 1)
        test_library_file(argv[1]);
    printf("energy host test: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures ? 1 : 0;
}
