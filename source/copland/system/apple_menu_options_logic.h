/* ---------------------------------------------------------------------------------------------------
 * apple_menu_options_logic.h: what the "AppleMenuOptions" library decides, apart from the Toolbox: the
 * preferences text, the counts, the names of the recent entries and which entry is the oldest.
 *
 * Plain C99, no Toolbox types: the PowerPC library, its control panel and the host tests compile the same text.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_APPLE_MENU_OPTIONS_LOGIC_H
#define COPLAND_APPLE_MENU_OPTIONS_LOGIC_H

#include <stdint.h>

#include "apple_menu_options.h"
#include "small_panel_rules.h"

#define AMO_PREFS_NAME "\x1E" "Apple Menu Options Preferences"

enum {
    kAmoMaxCount = 99,
    kAmoDefaultCount = 10,
    kAmoNameBytes = 31, /* an HFS name */
    kAmoPrefsMax = 80   /* what amo_prefs_format writes at most */
};

enum { kAmoApps = 0, kAmoDocs = 1, kAmoLists = 2 };

static inline void amo_defaults(AMOOptions *o)
{
    o->submenus = 1;
    o->remember = 1;
    o->pad[0] = o->pad[1] = 0;
    o->n_documents = kAmoDefaultCount;
    o->n_applications = kAmoDefaultCount;
    o->n_servers = kAmoDefaultCount;
}

static inline uint16_t amo_clamp(int32_t v)
{
    return (uint16_t)(v < 0 ? 0 : v > kAmoMaxCount ? kAmoMaxCount : v);
}

/* A missing or unreadable line leaves the default. */
static inline void amo_prefs_parse(const char *buf, int n, AMOOptions *o)
{
    int v;
    amo_defaults(o);
    v = sp_prefs_value(buf, n, "submenus");
    if (v == 0 || v == 1)
        o->submenus = (uint8_t)v;
    v = sp_prefs_value(buf, n, "remember");
    if (v == 0 || v == 1)
        o->remember = (uint8_t)v;
    v = sp_prefs_value(buf, n, "docs");
    if (v >= 0)
        o->n_documents = amo_clamp(v);
    v = sp_prefs_value(buf, n, "apps");
    if (v >= 0)
        o->n_applications = amo_clamp(v);
    v = sp_prefs_value(buf, n, "servers");
    if (v >= 0)
        o->n_servers = amo_clamp(v);
}

/* out: at least kAmoPrefsMax bytes. The length. */
static inline int amo_prefs_format(char *out, const AMOOptions *o)
{
    int at = sp_prefs_line(out, 0, "submenus", o->submenus ? 1 : 0);
    at = sp_prefs_line(out, at, "remember", o->remember ? 1 : 0);
    at = sp_prefs_line(out, at, "docs", amo_clamp(o->n_documents));
    at = sp_prefs_line(out, at, "apps", amo_clamp(o->n_applications));
    return sp_prefs_line(out, at, "servers", amo_clamp(o->n_servers));
}

/* The type of a program, which goes to "Recent Applications". */
static inline int amo_is_program(uint32_t type)
{
    return type == 0x4150504Cu /* 'APPL' */ || type == 0x41505043u /* 'APPC' */ || type == 0x41505044u /* 'APPD' */;
}

/* The name of the n-th try (from 1) for an entry called `base` (a Pascal string): the name itself, then
 * the name with " 2", " 3"... behind it, cut so that it stays an HFS name. out: 32 bytes. */
static inline void amo_entry_name(uint8_t *out, const uint8_t *base, int n)
{
    char suffix[8];
    int s = 0, len = base[0] > kAmoNameBytes ? kAmoNameBytes : base[0];
    if (n > 1) {
        suffix[s++] = ' ';
        s = sm_put_dec(suffix, s, (uint32_t)n);
    }
    if (len > kAmoNameBytes - s)
        len = kAmoNameBytes - s;
    for (int i = 0; i < len; i++)
        out[1 + i] = base[1 + i];
    for (int i = 0; i < s; i++)
        out[1 + len + i] = (uint8_t)suffix[i];
    out[0] = (uint8_t)(len + s);
}

/* The same name, as far as ASCII case goes (the File Manager treats both as one). */
static inline int amo_same_name(const uint8_t *a, const uint8_t *b)
{
    if (a[0] != b[0])
        return 0;
    for (int i = 1; i <= a[0]; i++) {
        uint8_t x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z')
            x = (uint8_t)(x + 32);
        if (y >= 'A' && y <= 'Z')
            y = (uint8_t)(y + 32);
        if (x != y)
            return 0;
    }
    return 1;
}

/* An error of an alias's search, or of the file system, that says the item is gone or its volume is away:
 * the entry is removed. Anything else (no memory, a busy file) leaves it. */
static inline int amo_is_gone(int err)
{
    return err == -43 /* fnfErr */ || err == -35 /* nsvErr */ || err == -120 /* dirNFErr */ ||
           err == -128 /* userCanceledErr: an alias that would need a volume mounted */;
}

#endif /* COPLAND_APPLE_MENU_OPTIONS_LOGIC_H */
