/* ---------------------------------------------------------------------------------------------------
 * menu_clock.h: the check box "Show clock in menu bar" of Date & Time.
 *
 * The clock is drawn by the program "Control Strip Extension" in "Extensions", which reads "Date & Time
 * Preferences" again when the file changes (control_strip_logic.h: the name and the keys). Without that
 * program there is no clock, and the box is greyed.
 *
 * Types and calls: as settings_files.h says.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_MENU_CLOCK_H
#define COPLAND_MENU_CLOCK_H

#include <stdint.h>

#include "control_strip_logic.h"
#include "settings_files.h"

/* goldenpatch installs the program under this name */
#define MC_HELPER_NAME "\x17" "Control Strip Extension"

/* 0 or 1, the box; -1 without the program that draws the clock. */
static inline int mc_state(void)
{
    FSSpec spec;
    int16_t vref;
    int32_t dir;
    char text[kCsPrefsBytes];
    CsClockPrefs prefs;
    if (FindFolder(kOnSystemDisk, FOURCC('e', 'x', 't', 'n'), 0, &vref, &dir) != noErr ||
        FSMakeFSSpec(vref, dir, (const uint8_t *)MC_HELPER_NAME, &spec) != noErr)
        return -1;
    cs_clock_parse(text, (int)sf_read(CS_CLOCK_PREFS_NAME, text, kCsPrefsBytes), &prefs);
    return prefs.clock;
}

/* The file's text with "clock=" as asked and every other line kept; out has kCsPrefsBytes. The length. */
static inline int mc_prefs_text(const char *old, int n, int on, char *out)
{
    static const char key[] = "clock=";
    const int room = kCsPrefsBytes - 8; /* "clock=1\n" */
    int at = 0, from = 0;
    while (from < n) {
        int end = from, k = 0;
        while (end < n && old[end] != '\n' && old[end] != '\r')
            end++;
        while (key[k] && from + k < end && old[from + k] == key[k])
            k++;
        if (key[k] && end > from && at + (end - from) + 1 <= room) {
            for (int i = from; i < end; i++)
                out[at++] = old[i];
            out[at++] = '\n';
        }
        from = end + 1;
    }
    return cs_line(out, at, "clock", on != 0);
}

/* Asks for the box to be `on`; what became of it is read with mc_state. */
static inline void mc_set(int on)
{
    char old[kCsPrefsBytes], text[kCsPrefsBytes];
    int n = (int)sf_read(CS_CLOCK_PREFS_NAME, old, kCsPrefsBytes);
    (void)sf_write(CS_CLOCK_PREFS_NAME, text, mc_prefs_text(old, n, on, text));
}

#endif /* COPLAND_MENU_CLOCK_H */
