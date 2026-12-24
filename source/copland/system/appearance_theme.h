/* ---------------------------------------------------------------------------------------------------
 * appearance_theme.h: what "Appearance" and "Control Panels Startup" share about a theme's name, apart
 * from the Toolbox: the default's name and the record of the theme in use.
 *
 * The record is the file "Appearance Panel Preferences" of one line, "inuse=<name>": the theme that the
 * system started with. "Control Panels Startup" writes it at each start; "Appearance" only reads it.
 *
 * Plain C99, no Toolbox types (small_panel_names.h).
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_APPEARANCE_THEME_H
#define COPLAND_APPEARANCE_THEME_H

#include <stdint.h>

#include "small_panel_names.h"

/* The theme of a system that has none chosen. */
#define AP_DEFAULT_NAME "\x0D" "Default Theme"

enum { kApRecordBytes = 64 /* the record is shorter; a file this long is not one */ };

/* The name of the theme that a file's name stands for: the default's if there is none (NULL or empty).
 * out: kSpNameBytes + 1. */
static inline void ap_theme_name(uint8_t *out, const uint8_t *file)
{
    if (!file || !file[0])
        file = (const uint8_t *)AP_DEFAULT_NAME;
    sp_name_copy(out, file + 1, file[0]);
}

/* The name in the record's text, that line and nothing else; 1 if it is so. name: kSpNameBytes + 1,
 * written only on success. */
static inline int ap_record_parse(const char *buf, int n, uint8_t *name)
{
    static const char key[] = "inuse=";
    int at = 0;
    if (n >= kApRecordBytes)
        return 0;
    for (; key[at]; at++)
        if (at >= n || buf[at] != key[at])
            return 0;
    int from = at;
    while (at < n && (uint8_t)buf[at] >= 0x20)
        at++;
    int len = at - from;
    if (len < 1 || len > kSpNameBytes || at != n - 1 || (buf[at] != '\n' && buf[at] != '\r'))
        return 0;
    sp_name_copy(name, (const uint8_t *)buf + from, len);
    return 1;
}

/* The record's text for that name; its length. out: kApRecordBytes. */
static inline int ap_record_text(char *out, const uint8_t *name)
{
    int at = sm_put(out, 0, "inuse=");
    for (int i = 1; i <= name[0] && i <= kSpNameBytes; i++)
        out[at++] = (char)name[i];
    out[at++] = '\n';
    return at;
}

#endif /* COPLAND_APPEARANCE_THEME_H */
