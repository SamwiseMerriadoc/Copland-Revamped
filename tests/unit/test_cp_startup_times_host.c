/*
 * Host test of what "Control Panels Startup" sets from "Mouse Preferences" and "General Controls
 * Preferences". It parses with the panels' own functions (mouse_panel_logic.h, general_controls_logic.h)
 * from a text its load() has cut at 128 bytes; -1 means that nothing is set.
 */
#define _CRT_SECURE_NO_WARNINGS
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../../source/copland/system/mouse_panel_logic.h"
#include "../../source/copland/system/general_controls_logic.h"

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

typedef struct {
    int ticks, caret;
} Set;

/* As the start-up program does it, with the same text for either file. */
static Set started(const char *file, size_t len)
{
    char buf[128];
    int n = len < sizeof buf ? (int)len : (int)sizeof buf;
    Set s;
    memcpy(buf, file, (size_t)n);
    s.ticks = (int)mp_prefs_parse(buf, n);
    s.caret = (int)gc_prefs_parse(buf, n);
    return s;
}

static int sets(const char *file, int ticks, int caret)
{
    Set s = started(file, strlen(file));
    return s.ticks == ticks && s.caret == caret;
}

static void test_written_by_the_panels(void)
{
    static const int32_t times[3] = {60, 32, 16};
    char out[32];
    for (int i = 0; i < 3; i++) {
        int n = mp_prefs_format(out, times[i]);
        Set s = started(out, (size_t)n);
        CHECK(n > 0 && out[n - 1] == '\n' && s.ticks == times[i] && s.caret == -1);
    }
    for (int i = 0; i < 3; i++) {
        int n = gc_prefs_format(out, times[i]);
        Set s = started(out, (size_t)n);
        CHECK(n > 0 && out[n - 1] == '\n' && s.ticks == -1 && s.caret == times[i]);
    }
}

static void test_line_ends(void)
{
    CHECK(sets("doubletime=16\r", 16, -1));
    CHECK(sets("doubletime=16\r\n", 16, -1));
    CHECK(sets("doubletime=16", 16, -1));
    CHECK(sets("caret=32\r", -1, 32));
    CHECK(sets("caret=32\r\n", -1, 32));
    CHECK(sets("menuflash=2\ncaret=16", -1, 16)); /* an older file */
}

static void test_out_of_range(void)
{
    char file[64];
    for (int v = 0; v <= 700; v++) {
        int time = v == 60 || v == 32 || v == 16;
        snprintf(file, sizeof file, "doubletime=%d\ncaret=%d\n", v, v);
        CHECK(sets(file, time ? v : -1, time ? v : -1));
    }
    CHECK(sets("doubletime=-16\ncaret=-32\n", -1, -1));
    CHECK(sets("doubletime=99999\ncaret=4294967312\n", -1, -1));
}

static void test_missing_and_garbage(void)
{
    CHECK(sets("", -1, -1));
    CHECK(sets("\r\n\r\n", -1, -1));
    CHECK(sets("sound=1\nbw=1\n", -1, -1));
    CHECK(sets("caret=16\n", -1, 16));
    CHECK(sets("menuflash=3\n", -1, -1));
    CHECK(sets("doubletime\ncaret\n", -1, -1));
    CHECK(sets("doubletime=\ncaret=\n", -1, -1));
    CHECK(sets("doubletime=1 6\ncaret=16ticks\n", -1, -1));
    CHECK(sets("\x01\xFF\x80=== garbage", -1, -1));
    CHECK(sets("junk\ndoubletime=60\n\xFF\ncaret=60\n=\n", 60, 60));
}

static void test_long_files(void)
{
    char file[300];
    Set s;
    /* good lines first, then more than load() reads */
    memset(file, 'x', sizeof file);
    memcpy(file, "doubletime=32\ncaret=16\n", 23);
    s = started(file, sizeof file);
    CHECK(s.ticks == 32 && s.caret == 16);
    /* wholly past the 128th byte */
    memset(file, '\n', sizeof file);
    memcpy(file + 128, "doubletime=32\ncaret=16\n", 23);
    s = started(file, sizeof file);
    CHECK(s.ticks == -1 && s.caret == -1);
    /* cut by load() inside the number: "caret=160" must not count as 16 */
    memset(file, '\n', sizeof file);
    memcpy(file + 120, "caret=160\n", 10);
    s = started(file, sizeof file);
    CHECK(s.caret == -1);
    /* a line that ends with the 128th byte counts */
    memset(file, '\n', sizeof file);
    memcpy(file + 114, "doubletime=16\n", 14);
    s = started(file, sizeof file);
    CHECK(s.ticks == 16);
}

int main(void)
{
    test_written_by_the_panels();
    test_line_ends();
    test_out_of_range();
    test_missing_and_garbage();
    test_long_files();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
