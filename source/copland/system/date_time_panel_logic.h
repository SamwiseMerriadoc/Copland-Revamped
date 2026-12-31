/* ---------------------------------------------------------------------------------------------------
 * date_time_panel_logic.h: what "Date & Time" decides and draws, apart from the Toolbox: the calendar of
 * the clock's seconds since 1904-01-01 00:00, the six number fields, their arrows, the time zone with its
 * arrows and daylight saving box (time_zone.h), the menu bar clock's check box (menu_clock.h) and the window.
 * The network time server and the formats are greyed.
 *
 * Plain C99, no Toolbox types (small_panel_rules.h). With SP_DRAW_RULES defined, after the primitives,
 * the drawing rules are compiled as well.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_DATE_TIME_PANEL_LOGIC_H
#define COPLAND_DATE_TIME_PANEL_LOGIC_H

#include <stdint.h>

#include "small_panel_rules.h"
#include "time_zone.h"

/* The fields, in on-screen order. */
enum { kDtMonth, kDtDay, kDtYear, kDtHour, kDtMinute, kDtSecond, kDtFields };
/* What else answers: the three arrow pairs. */
enum { kDtDateUp = kDtFields, kDtDateDown, kDtTimeUp, kDtTimeDown, kDtZoneUp, kDtZoneDown };

enum {
    kDtFirstYear = 1904,
    kDtLastYear = 2040,  /* the 32-bit clock ends on 2040-02-06 06:28:15 */
    kDtWrapYear = 2039,  /* the arrows wrap between 1904 and this, the last whole year */
    kDtBandLines = 1,
    kDtHeight = 388,
    kDtDateMid = 78,
    kDtTimeMid = 132,
    kDtFieldHalf = 10,
    kDtArrowLeft = 180,
    kDtZoneMid = 186,
    kDtZoneLeft = 22,
    kDtZoneWide = 84,
    kDtZoneArrowLeft = 112,
    kDtRepeatDelay = 30, /* ticks an arrow is held before it repeats */
    kDtRepeatEvery = 8
};

/* The disclaimer, word for word: one line, so that the window fits a 640 x 480 screen. The greyed groups'
 * titles name what is missing. */
#define DT_DISCLAIMER "The greyed parts are nonfunctional placeholder prototypes."

typedef struct {
    int16_t year, month, day, hour, minute, second;
} DtTime;

/* A number field: its box's left edge, width and middle line. */
typedef struct {
    int16_t left, width, mid;
} DtField;
static const DtField kDtBoxes[kDtFields] = {{22, 30, kDtDateMid},  {64, 30, kDtDateMid},  {106, 48, kDtDateMid},
                                            {22, 30, kDtTimeMid},  {64, 30, kDtTimeMid},  {106, 30, kDtTimeMid}};

/* The zone's daylight saving box, always live. */
static const SpControl kDtDaylight = {200, kDtZoneMid, 160, "Daylight saving"};

/* The greyed controls, drawn and answering to nothing; the first is live where the menu bar clock is
 * there. */
static const SpControl kDtShowClock = {22, 234, 390, "Show clock in menu bar"};
static const SpControl kDtUseServer = {22, 280, 390, "Use a Network Time Server"};

static inline int dt_is_leap(int year)
{
    return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

static inline int dt_month_days(int year, int month)
{
    static const uint8_t days[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return days[month - 1] + (month == 2 && dt_is_leap(year));
}

static inline void dt_from_seconds(uint32_t seconds, DtTime *t)
{
    uint32_t days = seconds / 86400u, rest = seconds % 86400u;
    int year = kDtFirstYear, month = 1;
    while (days >= 365u + (uint32_t)dt_is_leap(year)) {
        days -= 365u + (uint32_t)dt_is_leap(year);
        year++;
    }
    while (days >= (uint32_t)dt_month_days(year, month)) {
        days -= (uint32_t)dt_month_days(year, month);
        month++;
    }
    t->year = (int16_t)year;
    t->month = (int16_t)month;
    t->day = (int16_t)(days + 1);
    t->hour = (int16_t)(rest / 3600u);
    t->minute = (int16_t)(rest / 60u % 60u);
    t->second = (int16_t)(rest % 60u);
}

/* 1 and *seconds, or 0 for a time that is not one or that the 32-bit clock cannot hold. */
static inline int dt_to_seconds(const DtTime *t, uint32_t *seconds)
{
    uint32_t days = 0, rest;
    if (t->year < kDtFirstYear || t->year > kDtLastYear || t->month < 1 || t->month > 12 || t->day < 1 ||
        t->day > dt_month_days(t->year, t->month) || t->hour < 0 || t->hour > 23 || t->minute < 0 ||
        t->minute > 59 || t->second < 0 || t->second > 59)
        return 0;
    for (int y = kDtFirstYear; y < t->year; y++)
        days += 365u + (uint32_t)dt_is_leap(y);
    for (int m = 1; m < t->month; m++)
        days += (uint32_t)dt_month_days(t->year, m);
    days += (uint32_t)(t->day - 1);
    rest = (uint32_t)t->hour * 3600u + (uint32_t)t->minute * 60u + (uint32_t)t->second;
    if (days > 0xFFFFFFFFu / 86400u || (days == 0xFFFFFFFFu / 86400u && rest > 0xFFFFFFFFu % 86400u))
        return 0;
    *seconds = days * 86400u + rest;
    return 1;
}

static inline int dt_wrap(int value, int low, int high)
{
    return value < low ? high : value > high ? low : value;
}

/* One step of an arrow (delta 1 or -1): the field wraps in itself and carries nothing; a day that the new
 * month or year does not have becomes its last. */
static inline void dt_step(DtTime *t, int field, int delta)
{
    if (field == kDtMonth) {
        t->month = (int16_t)dt_wrap(t->month + delta, 1, 12);
    } else if (field == kDtDay) {
        t->day = (int16_t)dt_wrap(t->day + delta, 1, dt_month_days(t->year, t->month));
    } else if (field == kDtYear) {
        /* from 2040, past the wrap: up to 1904, down to 2039 */
        t->year = (int16_t)(t->year > kDtWrapYear ? (delta > 0 ? kDtFirstYear : kDtWrapYear)
                                                  : dt_wrap(t->year + delta, kDtFirstYear, kDtWrapYear));
    } else if (field == kDtHour) {
        t->hour = (int16_t)dt_wrap(t->hour + delta, 0, 23);
    } else if (field == kDtMinute) {
        t->minute = (int16_t)dt_wrap(t->minute + delta, 0, 59);
    } else if (field == kDtSecond) {
        t->second = (int16_t)dt_wrap(t->second + delta, 0, 59);
    }
    if (t->day > dt_month_days(t->year, t->month))
        t->day = (int16_t)dt_month_days(t->year, t->month);
}

/* The clock's seconds after one step of `field`; 0 if the clock cannot hold the result. */
static inline int dt_step_seconds(uint32_t now, int field, int delta, uint32_t *out)
{
    DtTime t;
    dt_from_seconds(now, &t);
    dt_step(&t, field, delta);
    return dt_to_seconds(&t, out);
}

/* The field or arrow at (h, v), or -1. */
static inline int dt_hit(int h, int v)
{
    for (int i = 0; i < kDtFields; i++)
        if (h >= kDtBoxes[i].left && h < kDtBoxes[i].left + kDtBoxes[i].width &&
            v >= kDtBoxes[i].mid - kDtFieldHalf && v < kDtBoxes[i].mid + kDtFieldHalf)
            return i;
    static const int16_t mids[3] = {kDtDateMid, kDtTimeMid, kDtZoneMid};
    static const int16_t lefts[3] = {kDtArrowLeft, kDtArrowLeft, kDtZoneArrowLeft};
    int wide = kSpArrowWide, high = kSpArrowHigh;
    for (int i = 0; i < 3; i++)
        if (h >= lefts[i] && h < lefts[i] + wide && v >= mids[i] - high && v < mids[i] + high)
            return kDtDateUp + 2 * i + (v >= mids[i]);
    return -1;
}

/* The clock's check box at (h, v), where it is live (state >= 0): 0, or -1. */
static inline int dt_hit_clock(int h, int v, int state)
{
    return state >= 0 ? sp_hit(&kDtShowClock, 1, h, v) : -1;
}

/* The digits of a field: two for all but the year and the month and day, which have no leading zero. */
static inline void dt_field_text(char out[16], const DtTime *t, int field)
{
    const int16_t value[kDtFields] = {t->month, t->day, t->year, t->hour, t->minute, t->second};
    int at = 0;
    if (field >= kDtHour && value[field] < 10)
        out[at++] = '0';
    at = sm_put_dec(out, at, (uint32_t)value[field]);
    out[at] = 0;
}

#endif /* COPLAND_DATE_TIME_PANEL_LOGIC_H */

#if defined(SP_DRAW_RULES) && !defined(COPLAND_DATE_TIME_PANEL_DRAW_H)
#define COPLAND_DATE_TIME_PANEL_DRAW_H

/* our own clock, 4-bit indexes into kPalette, 0 = transparent */
static const uint8_t kClockArt[512] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x11, 0x19, 0x99, 0x99, 0x99, 0x99, 0x91, 0x11, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x01, 0x19, 0x99, 0x99, 0x33, 0x33, 0x99, 0x99, 0x91, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x11, 0x99, 0x93, 0x32, 0x22, 0x22, 0x23, 0x39, 0x99, 0x11, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x01, 0x19, 0x93, 0x32, 0x22, 0x25, 0x52, 0x22, 0x23, 0x39, 0x91, 0x10, 0x00, 0x00,
    0x00, 0x00, 0x11, 0x99, 0x32, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x23, 0x99, 0x11, 0x00, 0x00,
    0x00, 0x01, 0x19, 0x93, 0x22, 0x22, 0x22, 0x21, 0x12, 0x22, 0x22, 0x22, 0x39, 0x91, 0x10, 0x00,
    0x00, 0x01, 0x99, 0x32, 0x22, 0x22, 0x22, 0x21, 0x12, 0x22, 0x22, 0x22, 0x23, 0x99, 0x10, 0x00,
    0x00, 0x11, 0x99, 0x32, 0x22, 0x22, 0x22, 0x21, 0x12, 0x22, 0x22, 0x22, 0x23, 0x99, 0x11, 0x00,
    0x00, 0x19, 0x93, 0x22, 0x22, 0x22, 0x22, 0x21, 0x12, 0x22, 0x22, 0x22, 0x22, 0x39, 0x91, 0x00,
    0x00, 0x19, 0x93, 0x22, 0x22, 0x22, 0x22, 0x21, 0x12, 0x22, 0x22, 0x22, 0x22, 0x39, 0x91, 0x00,
    0x00, 0x19, 0x92, 0x22, 0x22, 0x22, 0x22, 0x21, 0x12, 0x22, 0x22, 0x22, 0x22, 0x29, 0x91, 0x00,
    0x01, 0x19, 0x32, 0x22, 0x22, 0x22, 0x22, 0x21, 0x12, 0x22, 0x22, 0x22, 0x22, 0x23, 0x91, 0x10,
    0x01, 0x19, 0x32, 0x52, 0x22, 0x22, 0x22, 0x28, 0x81, 0x11, 0x11, 0x12, 0x25, 0x23, 0x91, 0x10,
    0x01, 0x19, 0x32, 0x52, 0x22, 0x22, 0x22, 0x28, 0x81, 0x11, 0x11, 0x12, 0x25, 0x23, 0x91, 0x10,
    0x01, 0x19, 0x32, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x23, 0x91, 0x10,
    0x00, 0x19, 0x92, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x29, 0x91, 0x00,
    0x00, 0x19, 0x93, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x39, 0x91, 0x00,
    0x00, 0x19, 0x93, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x39, 0x91, 0x00,
    0x00, 0x11, 0x99, 0x32, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x23, 0x99, 0x11, 0x00,
    0x00, 0x01, 0x99, 0x32, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x23, 0x99, 0x10, 0x00,
    0x00, 0x01, 0x19, 0x93, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x39, 0x91, 0x10, 0x00,
    0x00, 0x00, 0x11, 0x99, 0x32, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x23, 0x99, 0x11, 0x00, 0x00,
    0x00, 0x00, 0x01, 0x19, 0x93, 0x32, 0x22, 0x25, 0x52, 0x22, 0x23, 0x39, 0x91, 0x10, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x11, 0x99, 0x93, 0x32, 0x22, 0x22, 0x23, 0x39, 0x99, 0x11, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x01, 0x19, 0x99, 0x99, 0x33, 0x33, 0x99, 0x99, 0x91, 0x10, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x11, 0x19, 0x99, 0x99, 0x99, 0x99, 0x91, 0x11, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static void dt_draw_field(const DtTime *t, int field, int selected)
{
    char words[16];
    int top = kDtBoxes[field].mid - kDtFieldHalf, bottom = kDtBoxes[field].mid + kDtFieldHalf;
    int left = kDtBoxes[field].left, right = left + kDtBoxes[field].width;
    sp_set(selected ? 0 : 0xFF);
    sp_box(top, left, bottom, right);
    sp_set(0);
    sp_frame(top, left, bottom, right);
    sp_set(selected ? 0xFF : 0);
    dt_field_text(words, t, field);
    sp_text((left + right) / 2, kDtBoxes[field].mid + 4, words, 1);
}

/* All six fields; date and time: the selected field of each group. */
static void dt_draw_fields(const DtTime *t, int date, int time)
{
    for (int i = 0; i < kDtFields; i++)
        dt_draw_field(t, i, i == date || i == time);
}

/* A live check box: off or on (a box with a cross). */
static void dt_draw_check(const SpControl *c, int on, int pressed)
{
    int top = c->mid - kSpMark / 2, left = c->left;
    sp_set(pressed ? 0x88 : 0xFF);
    sp_box(top, left, top + kSpMark, left + kSpMark);
    sp_set(0);
    sp_frame(top, left, top + kSpMark, left + kSpMark);
    if (on)
        for (int i = 2; i < kSpMark - 2; i++) {
            sp_box(top + i, left + i, top + i + 1, left + i + 1);
            sp_box(top + i, left + kSpMark - 1 - i, top + i + 1, left + kSpMark - i);
        }
    sp_title(c, 0);
}

/* "Show clock in menu bar": greyed for -1. */
static void dt_draw_clock(int state, int pressed)
{
    if (state < 0)
        sp_check_off(&kDtShowClock);
    else
        dt_draw_check(&kDtShowClock, state, pressed);
}

/* The zone's offset in its box, from the machine location's third word. */
static void dt_draw_offset(uint32_t zone)
{
    char words[kTzTextBytes];
    int top = kDtZoneMid - kDtFieldHalf, bottom = kDtZoneMid + kDtFieldHalf;
    sp_set(0xFF);
    sp_box(top, kDtZoneLeft, bottom, kDtZoneLeft + kDtZoneWide);
    sp_set(0);
    sp_frame(top, kDtZoneLeft, bottom, kDtZoneLeft + kDtZoneWide);
    tz_format(words, tz_offset(zone));
    sp_text(kDtZoneLeft + kDtZoneWide / 2, kDtZoneMid + 4, words, 1);
}

static void dt_draw_window(const DtTime *t, int date, int time, int clock, uint32_t zone)
{
    static const char *const lines[kDtBandLines] = {DT_DISCLAIMER};
    sp_header(kClockArt, "Date & Time");
    sp_group_box(58, 98, "Current Date");
    sp_group_box(112, 152, "Current Time");
    sp_face_ink();
    sp_text(58, kDtDateMid + 4, "/", 1);
    sp_text(100, kDtDateMid + 4, "/", 1);
    sp_text(58, kDtTimeMid + 4, ":", 1);
    sp_text(100, kDtTimeMid + 4, ":", 1);
    dt_draw_fields(t, date, time);
    sp_arrows(kDtArrowLeft, kDtDateMid, 0, 0);
    sp_arrows(kDtArrowLeft, kDtTimeMid, 0, 0);
    sp_group_box(166, 204, "Time Zone");
    dt_draw_offset(zone);
    sp_arrows(kDtZoneArrowLeft, kDtZoneMid, 0, 0);
    dt_draw_check(&kDtDaylight, tz_daylight(zone), 0);
    sp_group_box(218, 250, "Menu Bar Clock");
    dt_draw_clock(clock, 0);
    sp_group_box(264, 296, "Network Time Server");
    sp_check_off(&kDtUseServer);
    sp_group_box(310, 350, "Formats");
    sp_button_off(320, 22, 340, 182, "Date Formats\xC9");
    sp_button_off(320, 198, 340, 358, "Time Formats\xC9");
    sp_band(lines, kDtBandLines, kDtHeight);
}
#endif /* SP_DRAW_RULES */
