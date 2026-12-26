/* The window of "QuickTime Settings": long component names are cut to their column and end in an ellipsis,
 * and "N more" stands clear of its group's line. `--mvg FONT OUT.mvg` writes a drawing. */
#define _CRT_SECURE_NO_WARNINGS
#include <stdint.h>

#define PK_FN static inline
#include "../../source/copland/system/panel_kit.h"
#include "small_panel_preview.h"
#include "../../source/copland/system/quicktime_panel_logic.h"

static void add(QtColumn *c, const char *s)
{
    uint8_t p[64];
    size_t n = strlen(s);
    p[0] = (uint8_t)n;
    memcpy(p + 1, s, n);
    qt_add(c, p);
}

static void fill(QtColumn *c)
{
    static const char *const seen[] = {"Apple Component Video - YUV422", "Apple TimeCode Media Handler",
                                       "Apple Standard Media Handler", "Apple Video"};
    memset(c, 0, kQtColumns * sizeof *c);
    for (int i = 0; i < kQtColumns; i++) {
        for (int k = 0; k < 4; k++)
            add(&c[i], seen[k]);
        for (int k = 0; k < 8; k++) {
            char name[16];
            snprintf(name, sizeof name, "Codec %d", k);
            add(&c[i], name);
        }
    }
}

static void test_fit(void)
{
    static const char *const names[] = {"Apple Component Video - YUV422", "Apple Component Video - YUV\xC9",
                                        "Apple TimeCode Media Handler", "Apple Standard Media Handler",
                                        "An extremely long component name that goes on and on"};
    sp_small(1);
    for (int i = 0; i < 5; i++) {
        uint8_t p[64];
        char out[kQtNameBytes + 1];
        size_t n = strlen(names[i]);
        if (n > kQtNameBytes)
            n = kQtNameBytes;
        p[0] = (uint8_t)n;
        memcpy(p + 1, names[i], n);
        qt_fit(p, out);
        size_t len = strlen(out);
        CHECK(sp_width(out) <= kQtNameWide);
        CHECK(len > 1 && (unsigned char)out[len - 1] == 0xC9 && out[len - 2] != ' ');
        CHECK((unsigned char)out[len - 2] != 0xC9 && memcmp(out, names[i], len - 1) == 0);
    }
    { /* a name that fits is left alone */
        static const uint8_t p[] = "\x0B" "Apple Video";
        char out[kQtNameBytes + 1];
        qt_fit(p, out);
        CHECK(strcmp(out, "Apple Video") == 0);
    }
    sp_small(0);
}

static void test_window(void)
{
    static QtColumn c[kQtColumns];
    fill(c);
    reset_drawn(kQtHeight);
    qt_draw_window(1, 1, 0x02500000u, 44, c);
    CHECK(gOutside == 0);
    CHECK(strstr(gWords, "Apple Standard Media Handler") == NULL);
    CHECK(strstr(gWords, "Apple Video\n") != NULL && strstr(gWords, "2 more\n") != NULL);
    /* the columns stay apart and inside the group */
    CHECK(kQtNameWide < kQtColumnStep);
    CHECK(kQtColumnLeft + (kQtColumns - 1) * kQtColumnStep + kQtNameWide < kSpGroupRight);
    /* small-font descenders of "N more" end above the group's line (drawn from kQtInfoBottom - 1) */
    CHECK(kQtMoreBase + 3 < kQtInfoBottom - 1);
    CHECK(kQtInfoBottom <= kQtHeight - sp_band_height(kQtBandLines));
    CHECK(kQtRowBase - 9 > kQtTitleBase);
    reset_drawn(kQtHeight);
    qt_draw_window(0, 0, 0, 0, c);
    CHECK(strstr(gWords, "QuickTime is not installed\n") != NULL && gOutside == 0);
}

int main(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "--mvg") == 0) {
        static QtColumn c[kQtColumns];
        fill(c);
        if (!preview_open(argv[2], argv[3], kQtHeight))
            return 1;
        qt_draw_window(1, 1, 0x02500000u, 44, c);
        return fclose(gOut) != 0;
    }
    test_fit();
    test_window();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
