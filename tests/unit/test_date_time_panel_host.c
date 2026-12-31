/*
 * Host test of what "Date & Time" decides and draws (source/copland/system/date_time_panel_logic.h):
 * the calendar over 1904 to 2040, the arrows' steps, the fields and arrows, the greyed controls, the
 * disclaimer and the window.
 *
 * Not run by ctest:
 *   test_date_time_panel_host --mvg FONT_TTF OUT.mvg  an ImageMagick drawing of the window, at 1:1
 */
#define _CRT_SECURE_NO_WARNINGS
#include "small_panel_preview.h"
#include "../../source/copland/system/date_time_panel_logic.h"

static DtTime at(int y, int mo, int d, int h, int mi, int s)
{
    DtTime t;
    t.year = (int16_t)y;
    t.month = (int16_t)mo;
    t.day = (int16_t)d;
    t.hour = (int16_t)h;
    t.minute = (int16_t)mi;
    t.second = (int16_t)s;
    return t;
}

static int same(const DtTime *a, const DtTime *b)
{
    return a->year == b->year && a->month == b->month && a->day == b->day && a->hour == b->hour &&
           a->minute == b->minute && a->second == b->second;
}

static uint32_t secs(int y, int mo, int d, int h, int mi, int s)
{
    DtTime t = at(y, mo, d, h, mi, s);
    uint32_t out = 12345;
    CHECK(dt_to_seconds(&t, &out));
    return out;
}

static void check_is(uint32_t seconds, int y, int mo, int d, int h, int mi, int s)
{
    DtTime t, want = at(y, mo, d, h, mi, s);
    dt_from_seconds(seconds, &t);
    CHECK(same(&t, &want));
}

static void test_calendar(void)
{
    CHECK(secs(1904, 1, 1, 0, 0, 0) == 0 && secs(1904, 1, 2, 0, 0, 0) == 86400u);
    CHECK(secs(1970, 1, 1, 0, 0, 0) == 2082844800u); /* the known distance of the two epochs */
    CHECK(secs(2040, 2, 6, 6, 28, 15) == 0xFFFFFFFFu);
    check_is(0, 1904, 1, 1, 0, 0, 0);
    check_is(0xFFFFFFFFu, 2040, 2, 6, 6, 28, 15);
    check_is(secs(1996, 2, 29, 23, 59, 59), 1996, 2, 29, 23, 59, 59);
    check_is(secs(1996, 2, 29, 23, 59, 59) + 1, 1996, 3, 1, 0, 0, 0);
    check_is(secs(2000, 2, 29, 12, 0, 0), 2000, 2, 29, 12, 0, 0);
    CHECK(dt_is_leap(1904) && dt_is_leap(2000) && !dt_is_leap(1900) && !dt_is_leap(1995));
    /* every day of 1904..2040 that the clock holds: one after the other, and back again */
    uint32_t day = 0;
    int bad = 0, ends = 0;
    for (int y = 1904; y <= 2040; y++)
        for (int m = 1; m <= 12; m++)
            for (int d = 1; d <= dt_month_days(y, m); d++, day++) {
                DtTime t = at(y, m, d, 0, 0, 0), back;
                uint32_t out;
                if (day > 0xFFFFFFFFu / 86400u) {
                    bad += dt_to_seconds(&t, &out) != 0;
                    continue;
                }
                bad += !dt_to_seconds(&t, &out) || out != day * 86400u;
                dt_from_seconds(day * 86400u, &back);
                bad += !same(&t, &back);
                ends += m == 12 && d == 31;
            }
    CHECK(bad == 0);
    CHECK(ends == 136); /* 31 December of 1904..2039 */
    for (uint32_t s = 0; s < 0xFFF00000u; s += 1000003u) { /* round trips through the times of day */
        DtTime t;
        uint32_t out = 0;
        dt_from_seconds(s, &t);
        bad += !dt_to_seconds(&t, &out) || out != s;
    }
    CHECK(bad == 0);
}

static void test_refused(void)
{
    static const int cases[][6] = {{1903, 12, 31, 0, 0, 0}, {2041, 1, 1, 0, 0, 0}, {1995, 2, 29, 0, 0, 0},
                                   {1996, 0, 1, 0, 0, 0},   {1996, 13, 1, 0, 0, 0}, {1996, 4, 31, 0, 0, 0},
                                   {1996, 1, 0, 0, 0, 0},   {1996, 1, 1, 24, 0, 0}, {1996, 1, 1, 0, 60, 0},
                                   {1996, 1, 1, 0, 0, 60},  {2040, 2, 6, 6, 28, 16}, {2040, 12, 31, 0, 0, 0}};
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const int *c = cases[i];
        DtTime t = at(c[0], c[1], c[2], c[3], c[4], c[5]);
        uint32_t out = 7;
        CHECK(!dt_to_seconds(&t, &out) && out == 7);
    }
}

static void check_step(DtTime from, int field, int delta, DtTime want)
{
    dt_step(&from, field, delta);
    CHECK(same(&from, &want));
}

static void test_steps(void)
{
    check_step(at(1996, 5, 13, 14, 5, 9), kDtMonth, 1, at(1996, 6, 13, 14, 5, 9));
    check_step(at(1996, 12, 13, 0, 0, 0), kDtMonth, 1, at(1996, 1, 13, 0, 0, 0)); /* no carry */
    check_step(at(1996, 1, 13, 0, 0, 0), kDtMonth, -1, at(1996, 12, 13, 0, 0, 0));
    check_step(at(1996, 1, 31, 0, 0, 0), kDtMonth, 1, at(1996, 2, 29, 0, 0, 0));
    check_step(at(1995, 3, 31, 0, 0, 0), kDtMonth, -1, at(1995, 2, 28, 0, 0, 0));
    check_step(at(1996, 2, 29, 0, 0, 0), kDtYear, 1, at(1997, 2, 28, 0, 0, 0));
    check_step(at(1996, 2, 29, 0, 0, 0), kDtDay, 1, at(1996, 2, 1, 0, 0, 0));
    check_step(at(1996, 2, 1, 0, 0, 0), kDtDay, -1, at(1996, 2, 29, 0, 0, 0));
    check_step(at(1995, 2, 28, 0, 0, 0), kDtDay, 1, at(1995, 2, 1, 0, 0, 0));
    check_step(at(1996, 12, 31, 0, 0, 0), kDtDay, 1, at(1996, 12, 1, 0, 0, 0));
    check_step(at(1904, 6, 1, 0, 0, 0), kDtYear, -1, at(2039, 6, 1, 0, 0, 0));
    check_step(at(2039, 6, 1, 0, 0, 0), kDtYear, 1, at(1904, 6, 1, 0, 0, 0));
    check_step(at(2040, 1, 1, 0, 0, 0), kDtYear, 1, at(1904, 1, 1, 0, 0, 0));
    check_step(at(2040, 1, 1, 0, 0, 0), kDtYear, -1, at(2039, 1, 1, 0, 0, 0));
    check_step(at(1996, 5, 13, 23, 5, 9), kDtHour, 1, at(1996, 5, 13, 0, 5, 9));
    check_step(at(1996, 5, 13, 0, 5, 9), kDtHour, -1, at(1996, 5, 13, 23, 5, 9));
    check_step(at(1996, 5, 13, 1, 59, 9), kDtMinute, 1, at(1996, 5, 13, 1, 0, 9));
    check_step(at(1996, 5, 13, 1, 0, 9), kDtMinute, -1, at(1996, 5, 13, 1, 59, 9));
    check_step(at(1996, 5, 13, 1, 2, 59), kDtSecond, 1, at(1996, 5, 13, 1, 2, 0));
    check_step(at(1996, 5, 13, 1, 2, 0), kDtSecond, -1, at(1996, 5, 13, 1, 2, 59));
    uint32_t out = 0;
    CHECK(dt_step_seconds(secs(1996, 5, 13, 14, 5, 9), kDtHour, 1, &out) && out == secs(1996, 5, 13, 15, 5, 9));
    CHECK(!dt_step_seconds(0xFFFFFFFFu, kDtMonth, 1, &out)); /* 2040-03-06: past the clock */
    CHECK(out == secs(1996, 5, 13, 15, 5, 9));
}

static void test_hits(void)
{
    static const DtTime t = {1996, 5, 13, 14, 5, 9};
    char words[16];
    for (int i = 0; i < kDtFields; i++) {
        const DtField *f = &kDtBoxes[i];
        CHECK(dt_hit(f->left, f->mid - kDtFieldHalf) == i);
        CHECK(dt_hit(f->left + f->width - 1, f->mid + kDtFieldHalf - 1) == i);
        CHECK(dt_hit(f->left - 1, f->mid) != i && dt_hit(f->left + f->width, f->mid) != i);
        CHECK(dt_hit(f->left, f->mid - kDtFieldHalf - 1) != i && dt_hit(f->left, f->mid + kDtFieldHalf) != i);
    }
    static const int mids[3] = {kDtDateMid, kDtTimeMid, kDtZoneMid};
    static const int ups[3] = {kDtDateUp, kDtTimeUp, kDtZoneUp};
    static const int lefts[3] = {kDtArrowLeft, kDtArrowLeft, kDtZoneArrowLeft};
    for (int i = 0; i < 3; i++) {
        int up = ups[i], l = lefts[i], r = l + kSpArrowWide - 1;
        CHECK(dt_hit(l, mids[i] - kSpArrowHigh) == up && dt_hit(r, mids[i] - 1) == up);
        CHECK(dt_hit(l, mids[i]) == up + 1 && dt_hit(r, mids[i] + kSpArrowHigh - 1) == up + 1);
        CHECK(dt_hit(l - 1, mids[i]) == -1 && dt_hit(r + 1, mids[i]) == -1);
        CHECK(dt_hit(l, mids[i] - kSpArrowHigh - 1) == -1 && dt_hit(l, mids[i] + kSpArrowHigh) == -1);
    }
    int answered = 0; /* everything below the three live groups is greyed and inert */
    for (int v = kDtZoneMid + kSpArrowHigh; v < kDtHeight; v++)
        for (int h = 0; h < kSpWidth; h++)
            answered += dt_hit(h, v) >= 0;
    CHECK(answered == 0);
    dt_field_text(words, &t, kDtMonth);
    CHECK(strcmp(words, "5") == 0);
    dt_field_text(words, &t, kDtYear);
    CHECK(strcmp(words, "1996") == 0);
    dt_field_text(words, &t, kDtMinute);
    CHECK(strcmp(words, "05") == 0);
    dt_field_text(words, &t, kDtSecond);
    CHECK(strcmp(words, "09") == 0);
}

static const DtTime kShown = {1996, 5, 13, 14, 5, 9};

static void test_text_and_window(void)
{
    static const char *const lines[kDtBandLines] = {DT_DISCLAIMER};
    CHECK(kDtBandLines == 1); /* and check_disclaimer: the line is the sentence and fits the width */
    check_disclaimer(lines, kDtBandLines, "The greyed parts are nonfunctional placeholder prototypes.");
    reset_drawn(kDtHeight);
    dt_draw_window(&kShown, kDtMonth, kDtHour, -1, 0x00004D58u); /* +05:30 */
    CHECK(gOutside == 0);
    CHECK(strcmp(gWords, "Date & Time\nCurrent Date\nCurrent Time\n/\n/\n:\n:\n5\n13\n1996\n14\n05\n09\n"
                         "Time Zone\nGMT+05:30\nDaylight saving\nMenu Bar Clock\nShow clock in menu bar\n"
                         "Network Time Server\nUse a Network Time Server\nFormats\nDate Formats\xC9\n"
                         "Time Formats\xC9\n" DT_DISCLAIMER "\n") == 0);
    CHECK(strcmp(gFaceWords, "Date & Time\n/\n/\n:\n:\nDaylight saving\n" DT_DISCLAIMER "\n") == 0 &&
          gGreyBoxes == 0);
    /* the Formats group ends above the band; the window at its top of 42, with its frame, ends inside 480 */
    CHECK(350 < kDtHeight - sp_band_height(kDtBandLines) && 42 + kDtHeight + 2 <= 478);
}

/* The clock's box: greyed it answers to nothing; live it answers in its own row and shows a cross. */
static void test_clock_box(void)
{
    CHECK(dt_hit_clock(kDtShowClock.left, kDtShowClock.mid, -1) == -1);
    CHECK(dt_hit_clock(kDtShowClock.left, kDtShowClock.mid, 0) == 0);
    CHECK(dt_hit_clock(kDtShowClock.left, kDtUseServer.mid, 1) == -1);
    reset_drawn(kDtHeight);
    dt_draw_clock(0, 0);
    int empty = gBoxes;
    reset_drawn(kDtHeight);
    dt_draw_clock(1, 0);
    CHECK(gBoxes > empty && gOutside == 0);
}

/* The zone's group: its arrows and box answer apart from each other, the box shows the daylight byte. */
static void test_zone(void)
{
    CHECK(sp_hit(&kDtDaylight, 1, kDtDaylight.left, kDtDaylight.mid) == 0);
    CHECK(dt_hit(kDtDaylight.left, kDtDaylight.mid) == -1);
    CHECK(sp_hit(&kDtDaylight, 1, kDtZoneArrowLeft, kDtZoneMid) == -1);
    CHECK(kDtZoneLeft + kDtZoneWide < kDtZoneArrowLeft && kDtZoneArrowLeft + kSpArrowWide < kDtDaylight.left);
    CHECK(kDtDaylight.left + 18 + (int)strlen(kDtDaylight.title) * kCharWidth <= kDtDaylight.left + kDtDaylight.width);
    reset_drawn(kDtHeight);
    dt_draw_offset(0x80FFB9B0u);
    CHECK(strcmp(gWords, "GMT-05:00\n") == 0 && gOutside == 0);
    reset_drawn(kDtHeight);
    dt_draw_check(&kDtDaylight, tz_daylight(0x00000000u), 0);
    int empty = gBoxes;
    reset_drawn(kDtHeight);
    dt_draw_check(&kDtDaylight, tz_daylight(0x80000000u), 0);
    CHECK(gBoxes > empty);
}

int main(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "--mvg") == 0) {
        if (!preview_open(argv[2], argv[3], kDtHeight))
            return 1;
        dt_draw_window(&kShown, kDtMonth, kDtHour, -1, 0x00004D58u);
        return fclose(gOut) == 0 ? 0 : 1;
    }
    test_calendar();
    test_refused();
    test_steps();
    test_hits();
    test_text_and_window();
    test_clock_box();
    test_zone();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
