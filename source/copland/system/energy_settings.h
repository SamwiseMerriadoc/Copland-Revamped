/* ---------------------------------------------------------------------------------------------------
 * energy_settings.h: what the "Energy" control panel shares with "Control Panels Startup": the slider
 * stops, the rules between the three times, the preferences text and, with ENERGY_POWER defined, the calls
 * of the Power library.
 *
 * Three times, in seconds, 0 = never: the Mac's sleep, the display and the hard disk. A display or disk
 * time is never longer than the sleep time (PowerServer would raise the sleep time to it).
 *
 * D11E4's own "Power" library has the same names, but its settings calls are debugger stops. Ours is told
 * from it before anything is called, by the code of PMFeatures: ours returns 0x200 at once
 * ("li r3,0x200; blr", behind the entry code every export of our libraries has); D11E4's loads a string
 * and calls DebugStr.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_ENERGY_SETTINGS_H
#define COPLAND_ENERGY_SETTINGS_H

#include "panel_kit.h"

/* The panel's preferences file (a Pascal string). */
#define EN_PREFS_NAME "\x12" "Energy Preferences"

/* Stops 0..8 are times, stop 9 is "Never". */
enum { kEnStops = 10, kEnNever = 9, kEnStopPixels = 30, kEnMostSeconds = 7 * 24 * 3600 };
enum { kEnSleep = 0, kEnDisplay = 1, kEnDisk = 2, kEnTimes = 3 };
/* What a fresh Copland starts with, until the panel has written its preferences file. */
enum { kEnStartSleep = 0, kEnStartDisplay = 900, kEnStartDisk = 1800 };

typedef struct {
    uint32_t seconds[kEnTimes];
} EnTimes;

PK_FN uint32_t en_seconds(int stop)
{
    static const uint16_t minutes[kEnStops] = {5, 10, 15, 20, 30, 45, 60, 120, 180, 0};
    return stop >= 0 && stop < kEnStops ? minutes[stop] * 60u : 0u;
}

/* Where the thumb stands for a time: the nearest stop (of two as near, the shorter one). */
PK_FN int en_stop(uint32_t seconds)
{
    int best = 0;
    if (!seconds)
        return kEnNever;
    for (int i = 1; i < kEnNever; i++) {
        uint32_t here = en_seconds(i), there = en_seconds(best);
        uint32_t to_here = here > seconds ? here - seconds : seconds - here;
        uint32_t to_there = there > seconds ? there - seconds : seconds - there;
        if (to_here < to_there)
            best = i;
    }
    return best;
}

/* A display or disk time under a sleep time. */
PK_FN uint32_t en_limit(uint32_t seconds, uint32_t sleep)
{
    return sleep && seconds > sleep ? sleep : seconds;
}

/* The time a separate box gets when it is ticked: a fresh Copland's (which: kEnDisplay or kEnDisk). */
PK_FN uint32_t en_separate_start(int which, uint32_t sleep)
{
    return en_limit(which == kEnDisplay ? kEnStartDisplay : kEnStartDisk, sleep);
}

/* The last stop a separate slider goes to: the longest time not above the sleep time. */
PK_FN int en_most_stop(uint32_t sleep)
{
    int most = 0;
    for (int i = 0; i < kEnNever; i++)
        if (!sleep || en_seconds(i) <= sleep)
            most = i;
    return most;
}

/* The mouse `offset` pixels right of a slider's left end -> the stop, 0..most. */
PK_FN int en_stop_at(int offset, int most)
{
    int stop = offset <= 0 ? 0 : (offset + kEnStopPixels / 2) / kEnStopPixels;
    return stop > most ? most : stop;
}

/* One time was set. A shorter sleep time takes the other two down with it. */
PK_FN void en_change(EnTimes *t, int which, uint32_t seconds)
{
    if (which == kEnSleep) {
        t->seconds[kEnSleep] = seconds;
        t->seconds[kEnDisplay] = en_limit(t->seconds[kEnDisplay], seconds);
        t->seconds[kEnDisk] = en_limit(t->seconds[kEnDisk], seconds);
    } else {
        t->seconds[which] = en_limit(seconds, t->seconds[kEnSleep]);
    }
}

/* The file's lines "sleep=N", "display=N", "disk=N". Returns a bit (1 << kEn...) for each line found; the
 * other times are left as they are. */
PK_FN int en_prefs_parse(const char *buf, int n, EnTimes *t)
{
    static const char *const key[kEnTimes] = {"sleep=", "display=", "disk="};
    int found = 0;
    for (int i = 0; i < n; i++) {
        if (i && buf[i - 1] != '\r' && buf[i - 1] != '\n')
            continue;
        for (int k = 0; k < kEnTimes; k++) {
            int value = pk_line_number(buf, n, i, key[k], kEnMostSeconds + 1);
            if (value >= 0 && value <= kEnMostSeconds) {
                t->seconds[k] = (uint32_t)value;
                found |= 1 << k;
            }
        }
    }
    return found;
}

/* The times to set when the Mac starts: each is its starting time unless a line of the file replaces it
 * ("0", the user's "Never", stays 0); then the display and disk times are not later than the sleep time.
 * n is 0 without a file. */
PK_FN void en_start_times(const char *buf, int n, EnTimes *t)
{
    t->seconds[kEnSleep] = kEnStartSleep;
    t->seconds[kEnDisplay] = kEnStartDisplay;
    t->seconds[kEnDisk] = kEnStartDisk;
    (void)en_prefs_parse(buf, n, t);
    t->seconds[kEnDisplay] = en_limit(t->seconds[kEnDisplay], t->seconds[kEnSleep]);
    t->seconds[kEnDisk] = en_limit(t->seconds[kEnDisk], t->seconds[kEnSleep]);
}

/* out: at least 64 bytes. Returns the length. */
PK_FN int en_prefs_format(char *out, const EnTimes *t)
{
    static const char *const key[kEnTimes] = {"sleep=", "display=", "disk="};
    int at = 0;
    for (int k = 0; k < kEnTimes; k++) {
        at = sm_put(out, at, key[k]);
        at = sm_put_dec(out, at, t->seconds[k]);
        out[at++] = '\r';
    }
    return at;
}

/* "Never", "5 minutes", "1 hour", "1 h 30 min". out: at least 32 bytes. */
PK_FN void en_words(char *out, uint32_t seconds)
{
    uint32_t minutes = (seconds + 59u) / 60u, hours = minutes / 60u;
    int at = 0;
    if (!seconds) {
        at = sm_put(out, at, "Never");
    } else if (!hours) {
        at = sm_put_dec(out, at, minutes);
        at = sm_put(out, at, minutes == 1 ? " minute" : " minutes");
    } else if (minutes % 60u == 0) {
        at = sm_put_dec(out, at, hours);
        at = sm_put(out, at, hours == 1 ? " hour" : " hours");
    } else {
        at = sm_put_dec(out, at, hours);
        at = sm_put(out, at, " h ");
        at = sm_put_dec(out, at, minutes % 60u);
        at = sm_put(out, at, " min");
    }
    out[at] = 0;
}

/* 1 if `code`, the code of a library's PMFeatures, is ours (see above). */
PK_FN int en_power_is_ours(const uint32_t *code)
{
    /* mflr r0; stw r0,8(r1); stwu r1,-64(r1); bl <routine>; addi r1,r1,64 */
    if (code[0] == 0x7C0802A6u && code[1] == 0x90010008u && code[2] == 0x9421FFC0u &&
        (code[3] & 0xFC000003u) == 0x48000001u && code[4] == 0x38210040u) {
        int32_t bytes = (int32_t)((code[3] & 0x03FFFFFCu) ^ 0x02000000u) - 0x02000000;
        code += 3 + bytes / 4;
    }
    return code[0] == 0x38600200u && code[1] == 0x4E800020u; /* li r3,0x200; blr */
}

#endif /* COPLAND_ENERGY_SETTINGS_H */

#if defined(ENERGY_POWER) && !defined(COPLAND_ENERGY_POWER_H)
#define COPLAND_ENERGY_POWER_H

/* C convention: long f(void) and long f(long). */
enum { kEnGetProcInfo = 0x31, kEnSetProcInfo = 0xF1 };

typedef struct {
    UniversalProcPtr get[kEnTimes], set[kEnTimes];
} EnPower;

PK_FN void *en_symbol(uint32_t library, const char *name)
{
    uint8_t p[40];
    void *address = 0;
    uint8_t class_ = 0;
    int n = 0;
    while (name[n] && n < 39) {
        p[n + 1] = (uint8_t)name[n];
        n++;
    }
    p[0] = (uint8_t)n;
    if (FindSymbol(library, p, &address, &class_) != noErr)
        return 0;
    return address;
}

/* 1 if this Mac has our Power library with all six calls. Nothing of another library is called. */
PK_FN int en_power_open(EnPower *power)
{
    static const char *const get[kEnTimes] = {"PMGetIdleStateTimeout", "PMGetDisplayDimmingTimeout",
                                              "PMGetDiskSpinDownTimeout"};
    static const char *const set[kEnTimes] = {"PMSetIdleStateTimeout", "PMSetDisplayDimmingTimeout",
                                              "PMSetDiskSpinDownTimeout"};
    uint32_t library = 0;
    void *main_address = 0;
    uint8_t error_name[256];
    if (GetSharedLibrary((const uint8_t *)"\x05" "Power", FOURCC('p', 'w', 'p', 'c'), 1 /* load */, &library,
                         &main_address, error_name) != noErr)
        return 0;
    const uint32_t *const *features = (const uint32_t *const *)en_symbol(library, "PMFeatures");
    if (!features || !en_power_is_ours(features[0])) /* a transition vector: the code comes first */
        return 0;
    for (int k = 0; k < kEnTimes; k++) {
        void *g = en_symbol(library, get[k]), *s = en_symbol(library, set[k]);
        if (!g || !s)
            return 0;
        power->get[k] = NewRoutineDescriptor(g, kEnGetProcInfo, 1 /* PowerPC */);
        power->set[k] = NewRoutineDescriptor(s, kEnSetProcInfo, 1);
        if (!power->get[k] || !power->set[k])
            return 0;
    }
    return 1;
}

PK_FN void en_read(const EnPower *power, EnTimes *t)
{
    for (int k = 0; k < kEnTimes; k++)
        t->seconds[k] = (uint32_t)CallUniversalProc(power->get[k], kEnGetProcInfo);
}

/* Sets the times named by `which` (bits 1 << kEn...): display and disk first, the sleep time last, so that
 * no step on the way raises it for good. */
PK_FN void en_write(const EnPower *power, const EnTimes *t, int which)
{
    for (int k = kEnTimes - 1; k >= 0; k--)
        if (which & (1 << k))
            (void)CallUniversalProc(power->set[k], kEnSetProcInfo, t->seconds[k]);
}

#endif /* COPLAND_ENERGY_POWER_H */
