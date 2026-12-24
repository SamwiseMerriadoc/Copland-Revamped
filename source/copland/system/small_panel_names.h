/* ---------------------------------------------------------------------------------------------------
 * small_panel_names.h: what the panels that list files ("Launcher", "ColorSync") share: the order of the
 * names and cutting a name to a width.
 *
 * Plain C99, no Toolbox types (small_panel_rules.h). With SP_DRAW_RULES defined, after the primitives,
 * sp_fit is compiled as well; it asks the includer's sp_width(string) for the width in the current font.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_SMALL_PANEL_NAMES_H
#define COPLAND_SMALL_PANEL_NAMES_H

#include <stdint.h>

#include "small_panel_rules.h"

enum { kSpNameBytes = 31 /* an HFS name */ };

/* A Pascal string of at most kSpNameBytes from len bytes. */
static inline void sp_name_copy(uint8_t *out, const uint8_t *name, int len)
{
    if (len > kSpNameBytes)
        len = kSpNameBytes;
    out[0] = (uint8_t)len;
    for (int i = 0; i < len; i++)
        out[1 + i] = name[i];
}

/* By name without regard to the case of A to Z, as "Extensions Manager" sorts. */
static inline int sp_name_compare(const uint8_t *a, const uint8_t *b)
{
    int n = a[0] < b[0] ? a[0] : b[0];
    for (int i = 1; i <= n; i++) {
        int x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z')
            x += 'a' - 'A';
        if (y >= 'A' && y <= 'Z')
            y += 'a' - 'A';
        if (x != y)
            return x - y;
    }
    return a[0] - b[0];
}

/* The place of the last by name among `count` names. */
static inline int sp_name_last(const uint8_t *names, int count, int stride)
{
    int last = 0;
    for (int i = 1; i < count; i++)
        if (sp_name_compare(names + i * stride, names + last * stride) > 0)
            last = i;
    return last;
}

/* Sorts order[0..count); the name of item i is at names + i * stride. */
static inline void sp_name_sort(uint16_t *order, int count, const uint8_t *names, int stride)
{
    for (int i = 1; i < count; i++) {
        uint16_t at = order[i];
        int k = i;
        while (k > 0 && sp_name_compare(names + order[k - 1] * stride, names + at * stride) > 0) {
            order[k] = order[k - 1];
            k--;
        }
        order[k] = at;
    }
}

#endif /* COPLAND_SMALL_PANEL_NAMES_H */

#if defined(SP_DRAW_RULES) && !defined(COPLAND_SMALL_PANEL_FIT_H)
#define COPLAND_SMALL_PANEL_FIT_H

/* The name as a C string no wider than `width`: cut, it ends in an ellipsis. out: kSpNameBytes + 1. */
static inline void sp_fit(char *out, const uint8_t *name, int width)
{
    int n = name[0] > kSpNameBytes ? kSpNameBytes : name[0];
    for (int i = 0; i < n; i++)
        out[i] = (char)name[1 + i];
    out[n] = 0;
    while (n > 1 && sp_width(out) > width) {
        out[n - 1] = (char)0xC9; /* MacRoman */
        out[n] = 0;
        if (sp_width(out) <= width)
            break;
        n--;
    }
}
#endif /* SP_DRAW_RULES */
