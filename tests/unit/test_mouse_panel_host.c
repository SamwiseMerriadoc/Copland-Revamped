/*
 * Host test of what "Mouse" decides and draws (source/copland/system/mouse_panel_logic.h): the double-click
 * times and their radio buttons, the preferences text, the disclaimer, hit testing and the window.
 *
 * Not run by ctest:
 *   test_mouse_panel_host --mvg FONT_TTF OUT.mvg  an ImageMagick drawing of the window, at 1:1
 */
#define _CRT_SECURE_NO_WARNINGS
#include "small_panel_preview.h"
#include "../../source/copland/system/mouse_panel_logic.h"

static void test_values(void)
{
    CHECK(sp_index(kMpTicks, kMpSpeeds, 60) == 0);
    CHECK(sp_index(kMpTicks, kMpSpeeds, 32) == 1);
    CHECK(sp_index(kMpTicks, kMpSpeeds, 16) == 2);
    CHECK(sp_index(kMpTicks, kMpSpeeds, 0) == -1 && sp_index(kMpTicks, kMpSpeeds, 45) == -1);
    CHECK(sp_index(kMpTicks, kMpSpeeds, -1) == -1);
    for (int i = 0; i < kMpSpeeds; i++) {
        reset_drawn(kMpHeight);
        mp_draw_radios(kMpTicks[i]);
        CHECK(gDots == 1 && gDotLeft == kMpRadios[i].left && gDotTop == kMpRadios[i].mid - kSpMark / 2);
    }
    reset_drawn(kMpHeight);
    mp_draw_radios(45); /* another program's value: none is on */
    CHECK(gDots == 0);
}

static int parse(const char *s)
{
    return (int)mp_prefs_parse(s, (int)strlen(s));
}

static void test_prefs(void)
{
    char out[32], big[400];
    CHECK(parse("doubletime=60\n") == 60 && parse("doubletime=32\n") == 32 && parse("doubletime=16\n") == 16);
    CHECK(parse("doubletime=32") == 32);   /* no newline */
    CHECK(parse("doubletime=32\r") == 32); /* a text editor's line end */
    CHECK(parse("other=1\ndoubletime=16\nmore\n") == 16);
    CHECK(parse("doubletime=16\ndoubletime=60\n") == 60); /* the last line */
    CHECK(parse("") == -1 && parse("\n\n") == -1 && parse("doubletime=\n") == -1 && parse("doubletime") == -1);
    CHECK(parse("doubletime=45\n") == -1 && parse("doubletime=0\n") == -1 && parse("doubletime=160\n") == -1);
    CHECK(parse("doubletime=-16\n") == -1 && parse("doubletime= 16\n") == -1 && parse("doubletime=16x\n") == -1);
    CHECK(parse("doubletime=4294967328\n") == -1 && parse("doubletime=00032\n") == -1);
    CHECK(parse("xdoubletime=16\n") == -1 && parse("Doubletime=16\n") == -1);
    CHECK(mp_prefs_parse("doubletime=16\n", 12) == -1); /* cut after "1" */
    /* more than 128 bytes: only the first 128 count, and not a line cut there */
    memset(big, 'a', sizeof big);
    memcpy(big, "doubletime=32\n", 14);
    CHECK(mp_prefs_parse(big, (int)sizeof big) == 32);
    memset(big, 'a', sizeof big);
    big[199] = '\n';
    memcpy(big + 200, "doubletime=32\n", 14);
    CHECK(mp_prefs_parse(big, (int)sizeof big) == -1);
    memset(big, 'a', sizeof big);
    big[114] = '\n';
    memcpy(big + 115, "doubletime=16", 13); /* ends at 128, the newline is past it */
    big[128] = '\n';
    CHECK(mp_prefs_parse(big, 129) == -1 && mp_prefs_parse(big, 128) == -1); /* as a reader of 128 gives it */
    CHECK(mp_prefs_format(out, 60) == 14 && memcmp(out, "doubletime=60\n", 14) == 0);
    for (int i = 0; i < kMpSpeeds; i++)
        CHECK(mp_prefs_parse(out, mp_prefs_format(out, kMpTicks[i])) == kMpTicks[i]);
    CHECK(mp_prefs_format(out, 45) == 0 && mp_prefs_format(out, -1) == 0);
    CHECK(strcmp(MP_PREFS_NAME + 1, "Mouse Preferences") == 0 && MP_PREFS_NAME[0] == 17);
}

static void test_text_and_window(void)
{
    static const char *const lines[kMpBandLines] = {MP_DISCLAIMER_LINE1, MP_DISCLAIMER_LINE2, MP_DISCLAIMER_LINE3};
    check_disclaimer(lines, kMpBandLines,
                     "The greyed part of this control panel is a nonfunctional placeholder prototype: Mouse "
                     "Tracking. The system services it needs are not built yet.");
    reset_drawn(kMpHeight);
    mp_draw_window(60);
    CHECK(gOutside == 0 && gDots == 1);
    CHECK(strcmp(gWords, "Mouse\nMouse Tracking\nSlow\nFast\nDouble-Click Speed\nSlow\nMedium\nFast\n"
                         MP_DISCLAIMER_LINE1 "\n" MP_DISCLAIMER_LINE2 "\n" MP_DISCLAIMER_LINE3 "\n") == 0);
    CHECK(strcmp(gFaceWords, "Mouse\nSlow\nMedium\nFast\n" MP_DISCLAIMER_LINE1 "\n" MP_DISCLAIMER_LINE2
                             "\n" MP_DISCLAIMER_LINE3 "\n") == 0 && gGreyBoxes == 0);
    CHECK(kMpHeight < 480 && kMpRadios[0].mid + kSpHitHalf < kMpHeight - sp_band_height(kMpBandLines));
}

static void test_hits(void)
{
    check_hits(kMpRadios, kMpSpeeds);
    /* the greyed slider and its end labels answer to nothing */
    CHECK(answers(kMpRadios, kMpSpeeds, kMpSliderMid - 14, 0, kMpSliderMid + 14, kSpWidth) == 0);
    CHECK(answers(kMpRadios, kMpSpeeds, 0, 0, 124, kSpWidth) == 0); /* all above the second group */
}

int main(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "--mvg") == 0) {
        if (!preview_open(argv[2], argv[3], kMpHeight))
            return 1;
        mp_draw_window(60);
        return fclose(gOut) == 0 ? 0 : 1;
    }
    test_values();
    test_prefs();
    test_text_and_window();
    test_hits();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
