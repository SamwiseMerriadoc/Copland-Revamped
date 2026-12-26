/*
 * Host test of source/copland/system/menu_clock.h against a made-up disk (fake_files.h), with and without
 * the program that draws the clock.
 */
#include "fake_files.h"
#include "../../source/copland/system/menu_clock.h"

static int holds(const char *text)
{
    Item *file = item_in(gPrefs, "Date & Time Preferences");
    return file && file->len == (int32_t)strlen(text) && !memcmp(file->data, text, strlen(text));
}

static void test_the_box(void)
{
    fake_disk();
    CHECK(mc_state() == -1); /* no program: greyed, and nothing is written */
    CHECK(items_in(gPrefs) == 0);
    add_item(gExtensions, "Control Strip Extension", 0);
    CHECK(mc_state() == 1); /* on unless the file says otherwise */
    mc_set(0);
    CHECK(mc_state() == 0 && holds("clock=0\n") && gOpen == 0 && gFlushes > 0);
    mc_set(1);
    CHECK(mc_state() == 1 && holds("clock=1\n"));
}

static void test_other_lines_stay(void)
{
    static const char old[] = "seconds=1\nclock=0\n\nh24=1\rclockwise=3\nclock=0\n";
    char out[kCsPrefsBytes], big[kCsPrefsBytes];
    int n = mc_prefs_text(old, (int)strlen(old), 1, out);
    const char *want = "seconds=1\nh24=1\nclockwise=3\nclock=1\n";
    CsClockPrefs prefs;
    CHECK(n == (int)strlen(want) && !memcmp(out, want, (size_t)n));
    cs_clock_parse(out, n, &prefs);
    CHECK(prefs.clock == 1 && prefs.seconds == 1 && prefs.h24 == 1);
    memset(big, 'x', sizeof big); /* a line too long to keep is dropped, the setting is not */
    n = mc_prefs_text(big, (int)sizeof big, 0, out);
    CHECK(n == 8 && !memcmp(out, "clock=0\n", 8));
    CHECK(MC_HELPER_NAME[0] == (char)strlen(MC_HELPER_NAME + 1));
}

int main(void)
{
    test_the_box();
    test_other_lines_stay();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
