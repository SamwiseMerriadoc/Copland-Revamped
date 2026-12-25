/* ---------------------------------------------------------------------------------------------------
 * shutdown_state.h: did the last session end with Shut Down or Restart, and is the user to be told when
 * it did not.
 *
 * The mark of F-54 on the disk cannot be asked: every mount clears it before any program runs. So there
 * is a file of our own in the Preferences folder, "Shut Down State": "Control Panels Startup" writes
 * "running=1" at the start of a session, "Shut Down Helper" and "Restart Helper" (F-58) write "running=0"
 * when every program has agreed to quit. A start that finds "running=1" follows a session that ended in
 * another way (power lost, a halt, or a Shut Down that did not come from the Finder's menu). Without the
 * file nothing is known and nothing is said.
 *
 * The setting is "warn=1" or "warn=0" in "Shut Down Warning Preferences"; without the file it is off.
 * General Controls calls shutdown_warning_is_on() and shutdown_warning_set().
 *
 * Types and calls: as settings_files.h says.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_SHUTDOWN_STATE_H
#define COPLAND_SHUTDOWN_STATE_H

#include <stdint.h>

#include "settings_files.h"
#include "small_panel_rules.h"

#define SHUTDOWN_STATE_FILE "\x0F" "Shut Down State"
#define SHUTDOWN_WARNING_PREFS "\x1D" "Shut Down Warning Preferences"

enum { kShutdownTextBytes = 32 };

static inline int shutdown_file_value(const char *file, const char *key)
{
    char text[kShutdownTextBytes];
    int32_t n = sf_read(file, text, (int32_t)sizeof text);
    return sp_prefs_value(text, (int)n, key);
}

static inline int shutdown_file_set(const char *file, const char *key, int value)
{
    char text[kShutdownTextBytes];
    return sf_write(file, text, sp_prefs_line(text, 0, key, value));
}

static inline int shutdown_warning_is_on(void)
{
    return shutdown_file_value(SHUTDOWN_WARNING_PREFS, "warn") == 1;
}

/* 1 when the setting is stored. */
static inline int shutdown_warning_set(int on)
{
    return shutdown_file_set(SHUTDOWN_WARNING_PREFS, "warn", on ? 1 : 0);
}

/* Once at the start of a session: 1 if the last one did not end properly; the state now says "running". */
static inline int shutdown_session_begin(void)
{
    int unclean = shutdown_file_value(SHUTDOWN_STATE_FILE, "running") == 1;
    (void)shutdown_file_set(SHUTDOWN_STATE_FILE, "running", 1);
    return unclean;
}

/* When the Mac is about to be switched off or restarted. */
static inline void shutdown_session_end(void)
{
    (void)shutdown_file_set(SHUTDOWN_STATE_FILE, "running", 0);
}

#endif /* COPLAND_SHUTDOWN_STATE_H */
