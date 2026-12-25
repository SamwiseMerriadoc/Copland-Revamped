/* ---------------------------------------------------------------------------------------------------
 * time_zone.h: the machine's time zone, for the control panels ("Date & Time").
 *
 * Copland keeps it in the machine location record, parameter RAM 0xE4, 12 bytes: latitude, longitude and
 * one word whose high byte is the daylight saving flag (0x80 = in effect) and whose low 24 bits are the
 * offset from GMT in seconds, east positive. ReadLocation and WriteLocation do that (InterfaceLib; the
 * Map panel uses them too). D11E4's GetMachineLocation and SetMachineLocation are stubs.
 *
 * A new offset does not move the clock: the clock holds local time.
 *
 * Plain C99, no Toolbox types. With TIME_ZONE_SYSTEM defined, the calls that read and write are
 * compiled as well.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_TIME_ZONE_H
#define COPLAND_TIME_ZONE_H

#include <stdint.h>

typedef struct {
    int32_t latitude, longitude;
    uint32_t delta; /* MachineLocation's third word */
} TzLocation;

enum {
    kTzLowest = -12 * 3600,
    kTzHighest = 14 * 3600,
    kTzStep = 1800,    /* one step of tz_step */
    kTzQuarter = 900,  /* every zone in use is a multiple of 15 minutes */
    kTzTextBytes = 12  /* "GMT+05:30" and its end */
};

#define TZ_DAYLIGHT_BIT 0x80000000u

static inline int32_t tz_offset(uint32_t delta)
{
    int32_t v = (int32_t)(delta & 0x00FFFFFFu);
    return v >= 0x800000 ? v - 0x1000000 : v;
}

static inline int tz_daylight(uint32_t delta)
{
    return (delta & TZ_DAYLIGHT_BIT) != 0;
}

static inline int tz_offset_valid(int32_t seconds)
{
    return seconds >= kTzLowest && seconds <= kTzHighest && seconds % kTzQuarter == 0;
}

/* The word with a new offset; the daylight byte stays. */
static inline uint32_t tz_with_offset(uint32_t delta, int32_t seconds)
{
    return (delta & 0xFF000000u) | ((uint32_t)seconds & 0x00FFFFFFu);
}

static inline uint32_t tz_with_daylight(uint32_t delta, int on)
{
    return (delta & 0x00FFFFFFu) | (on ? TZ_DAYLIGHT_BIT : 0u);
}

/* The next half hour above (direction > 0) or below the offset; past one end it starts at the other. An
 * offset between two half hours (a quarter-hour zone, or a stored value of another source) goes to the
 * nearest one in that direction. */
static inline int32_t tz_step(int32_t seconds, int direction)
{
    int32_t n = seconds / kTzStep, rest = seconds % kTzStep;
    if (rest < 0) /* n * kTzStep must lie at or below the offset */
        n--;
    if (direction > 0)
        n++;
    else if (rest == 0)
        n--;
    if (n * kTzStep > kTzHighest)
        return kTzLowest;
    if (n * kTzStep < kTzLowest)
        return kTzHighest;
    return n * kTzStep;
}

/* "GMT+05:30", "GMT-08:00", "GMT+00:00". Seconds beyond a full minute are left out. */
static inline void tz_format(char out[kTzTextBytes], int32_t seconds)
{
    uint32_t minutes = (uint32_t)(seconds < 0 ? -seconds : seconds) / 60u, hours = minutes / 60u % 100u;
    out[0] = 'G';
    out[1] = 'M';
    out[2] = 'T';
    out[3] = seconds < 0 && minutes ? '-' : '+';
    out[4] = (char)('0' + hours / 10u);
    out[5] = (char)('0' + hours % 10u);
    out[6] = ':';
    out[7] = (char)('0' + minutes % 60u / 10u);
    out[8] = (char)('0' + minutes % 60u % 10u);
    out[9] = 0;
}

#endif /* COPLAND_TIME_ZONE_H */

#if defined(TIME_ZONE_SYSTEM) && !defined(COPLAND_TIME_ZONE_SYSTEM_H)
#define COPLAND_TIME_ZONE_SYSTEM_H

extern void ReadLocation(TzLocation *location);
extern void WriteLocation(const TzLocation *location);

static inline TzLocation tz_read(void)
{
    TzLocation l = {0, 0, 0};
    ReadLocation(&l);
    return l;
}

/* Writes the record with its third word changed, reads it back; 1 if the system holds it. */
static inline int tz_write_delta(TzLocation l, uint32_t delta)
{
    TzLocation back;
    l.delta = delta;
    WriteLocation(&l);
    back = tz_read();
    return back.latitude == l.latitude && back.longitude == l.longitude && back.delta == l.delta;
}

/* 1 if the offset is kept; 0 if it is not allowed or did not read back. */
static inline int tz_set_offset(int32_t seconds)
{
    TzLocation l;
    if (!tz_offset_valid(seconds))
        return 0;
    l = tz_read();
    return tz_write_delta(l, tz_with_offset(l.delta, seconds));
}

static inline int tz_set_daylight(int on)
{
    TzLocation l = tz_read();
    return tz_write_delta(l, tz_with_daylight(l.delta, on));
}

#endif /* TIME_ZONE_SYSTEM */
