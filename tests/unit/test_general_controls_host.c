/*
 * Host test of what "General Controls" decides and draws (source/copland/system/general_controls_logic.h):
 * the caret times and their radio buttons, the preferences text, the disclaimer, hit testing and the
 * window with its greyed groups.
 *
 * Not run by ctest:
 *   test_general_controls_host --mvg FONT_TTF OUT.mvg  an ImageMagick drawing of the window, at 1:1
 */
#define _CRT_SECURE_NO_WARNINGS
#include "small_panel_preview.h"
#include "../../source/copland/system/general_controls_logic.h"

static void test_values(void)
{
    CHECK(sp_index(kGcCaretTicks, kGcCarets, 60) == 0 && sp_index(kGcCaretTicks, kGcCarets, 32) == 1);
    CHECK(sp_index(kGcCaretTicks, kGcCarets, 16) == 2 && sp_index(kGcCaretTicks, kGcCarets, 600) == -1);
    for (int i = 0; i < kGcCarets; i++) {
        reset_drawn(kGcHeight);
        gc_draw_radios(kGcCaretTicks[i]);
        CHECK(gDots == 1 && gDotLeft == kGcCaretRadios[i].left && gDotTop == kGcCaretRadios[i].mid - kSpMark / 2);
    }
    reset_drawn(kGcHeight);
    gc_draw_radios(45);
    CHECK(gDots == 0);
    CHECK(kGcFlashDefault == 3 && strcmp(kGcFlashRadios[kGcFlashDefault].title, "3") == 0);
}

static int parse(const char *s, int n)
{
    return (int)gc_prefs_parse(s, n);
}

static int parses(const char *s)
{
    return parse(s, (int)strlen(s));
}

static void test_prefs(void)
{
    char out[32], big[300];
    CHECK(parses("caret=60\n") == 60 && parses("caret=32\n") == 32 && parses("caret=16\n") == 16);
    CHECK(parses("caret=16") == 16 && parses("caret=32\r\n") == 32); /* no newline; CR LF */
    CHECK(parses("caret=60\nmenuflash=3\n") == 60);                  /* an older file */
    CHECK(parses("menuflash=1\ncaret=16") == 16 && parses("menuflash=1\n") == -1);
    CHECK(parses("sound=1\ncaret=32\nx\n") == 32);
    CHECK(parses("") == -1 && parses("caret=\n") == -1 && parses("caret=600\n") == -1);
    CHECK(parses("caret=0\n") == -1 && parses("caret=-16\n") == -1 && parses("caret=16 \n") == -1);
    CHECK(parses("Caret=16\n") == -1 && parses(" caret=16\n") == -1 && parses("caret16\n") == -1);
    CHECK(parse("caret=16\n", 6) == -1); /* cut before the value */
    memset(big, 'a', sizeof big);
    memcpy(big, "caret=16\n", 9);
    CHECK(parse(big, (int)sizeof big) == 16); /* more than 128 bytes */
    memset(big, '\n', sizeof big);
    memcpy(big + 130, "caret=16\n", 9);
    CHECK(parse(big, (int)sizeof big) == -1); /* past what is looked at */
    memset(big, '\n', sizeof big);
    memcpy(big + 120, "caret=160\n", 10); /* cut after "16" at 128: not a 16 */
    CHECK(parse(big, (int)sizeof big) == -1);
    CHECK(gc_prefs_format(out, 60) == 9 && memcmp(out, "caret=60\n", 9) == 0);
    for (int i = 0; i < kGcCarets; i++)
        CHECK(parse(out, gc_prefs_format(out, kGcCaretTicks[i])) == (int)kGcCaretTicks[i]);
    CHECK(gc_prefs_format(out, 600) == 0 && gc_prefs_format(out, -1) == 0);
    CHECK(strcmp(GC_PREFS_NAME + 1, "General Controls Preferences") == 0 && GC_PREFS_NAME[0] == 28);
}

static void test_text_and_window(void)
{
    static const char *const lines[kGcBandLines] = {GC_DISCLAIMER_LINE1, GC_DISCLAIMER_LINE2, GC_DISCLAIMER_LINE3,
                                                    GC_DISCLAIMER_LINE4};
    check_disclaimer(lines, kGcBandLines,
                     "The greyed parts of this control panel are nonfunctional placeholder prototypes: Menu "
                     "Blinking, Shut Down Warning, Folder Protection, Documents. The system services they need are "
                     "not built yet.");
    reset_drawn(kGcHeight);
    gc_draw_window(60);
    CHECK(gOutside == 0);
    CHECK(gDots == 3); /* caret, and the greyed choices of Menu Blinking and Documents */
    CHECK(strcmp(gWords, "General Controls\nInsertion Point Blinking\nMenu Blinking\nSlow\nMedium\nFast\n"
                         "Off\n1\n2\n3\nShut Down Warning\nFolder Protection\n"
                         "Warn me if computer was shut down improperly\nProtect System Folder\n"
                         "Protect Applications folder\nDocuments\nFolder set by the application\n"
                         "Last folder used in the application\nDocuments folder\n"
                         GC_DISCLAIMER_LINE1 "\n" GC_DISCLAIMER_LINE2 "\n" GC_DISCLAIMER_LINE3 "\n"
                         GC_DISCLAIMER_LINE4 "\n") == 0);
    CHECK(kGcHeight < 480 && kGcDocRadios[2].mid + kSpHitHalf < kGcHeight - sp_band_height(kGcBandLines));
}

static void test_hits(void)
{
    check_hits(kGcCaretRadios, kGcCarets);
    /* the greyed radio buttons and check boxes answer to nothing */
    for (int i = 0; i < kGcFlashes + kGcChecks + kGcDocs; i++) {
        const SpControl *g = i < kGcFlashes               ? &kGcFlashRadios[i]
                             : i < kGcFlashes + kGcChecks ? &kGcCheckBoxes[i - kGcFlashes]
                                                          : &kGcDocRadios[i - kGcFlashes - kGcChecks];
        int t = g->mid - kSpHitHalf, b = g->mid + kSpHitHalf, r = g->left + g->width;
        CHECK(answers(kGcCaretRadios, kGcCarets, t, g->left, b, r) == 0);
    }
    CHECK(answers(kGcCaretRadios, kGcCarets, 100, 0, kGcHeight, kSpWidth) == 0);
}

int main(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "--mvg") == 0) {
        if (!preview_open(argv[2], argv[3], kGcHeight))
            return 1;
        gc_draw_window(60);
        return fclose(gOut) == 0 ? 0 : 1;
    }
    test_values();
    test_prefs();
    test_text_and_window();
    test_hits();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
