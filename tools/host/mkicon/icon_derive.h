/*
 * icon_derive.h — the six classic icon resources ('ICN#' 'icl4' 'icl8' 'ics#' 'ics4' 'ics8') from one 32 x 32
 * RGBA picture, by the rules in mkicon.c's header comment. Shared by mkicon and goldenpatch.
 */
#ifndef MKICON_ICON_DERIVE_H
#define MKICON_ICON_DERIVE_H

#include <stdint.h>

enum { kSide = 32, kPixels = kSide * kSide, kMaskBytes = 128 };

typedef struct {
    uint8_t icn[2 * kMaskBytes], icl4[kPixels / 2], icl8[kPixels];
    uint8_t ics[64], ics4[128], ics8[256];
} icon_set;

/* s is cleared and filled from rgba (4 bytes a pixel, 32 x 32). */
void icon_make_set(const uint8_t *rgba, icon_set *s);

#endif
