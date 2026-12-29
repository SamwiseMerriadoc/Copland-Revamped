/* GPL-3.0-or-later.
 * euro_fonts.h -- a euro at Mac Roman 0xDB in D11E4's own fonts (goldenpatch euro_fonts_install, B4).
 *
 * The euro is drawn by this code from each font's own digits: the digit's advance width, its height and its
 * stroke weights, two bars across a C. No outline or bitmap of any release is carried here.
 *
 * Every function returns NULL when it did its work, else what is wrong with the input; nothing is written then.
 * Plain C99, no HFS: the caller reads and writes the forks. */
#ifndef COPLAND_EURO_FONTS_H
#define COPLAND_EURO_FONTS_H

#include <stddef.h>
#include <stdint.h>

#include "coplandhost/buf.h"

enum { kEfEuro = 0xDB };

/* A TrueType 'sfnt', in place: the glyph of Mac Roman 0xDB (and of U+00A4 where the font has a Unicode
 * table) becomes the euro, in the old glyph's room, with no instructions. 'hmtx' and 'hdmx' give it the
 * digit's widths; the checksums are made anew. The character map and the glyph count stay.
 * `sizes` (bit n = n pixels) are the sizes this outline itself is drawn at: the sign is narrowed, where needed,
 * so that a pixel column stays free beside a digit or '$' there. */
const char *ef_sfnt_euro(uint8_t *font, size_t len, unsigned sizes);

/* A 1-bit 'NFNT' with the euro added or replaced at 0xDB, the digit's width; a strike that ends below 0xDB
 * is extended to it. A column stays free beside a digit or '$'; the sign is narrowed for it, not the width
 * changed. */
const char *ef_nfnt_euro(const uint8_t *in, size_t len, ch_buf *out);

/* A 'FOND', in place: 0xDB gets the width of '0' in every width table, and no kerning pair names it. */
const char *ef_fond_euro(uint8_t *fond, size_t len);

/* One resource to put in place of another of the same type and id. */
typedef struct {
    char type[4];
    int16_t id;
    const uint8_t *data;
    size_t len;
} ef_change;

/* The resource fork with those resources replaced: map, names, attributes and order stay. *out is at least
 * as long as the old fork (the room after the map is kept as zeros). */
const char *ef_fork_replace(const uint8_t *fork, size_t len, const ef_change *changes, size_t n, ch_buf *out);

#endif
