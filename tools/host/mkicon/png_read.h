/*
 * png_read.h — a small PNG reader for mkicon: exactly 32 x 32 pixels, 8 bits, RGB (colour type 2) or RGBA
 * (6), not interlaced. Own inflate (stored, fixed and dynamic Huffman blocks); no library. The input is
 * untrusted: every length is checked, the output is bounded, and anything else is refused with a message.
 */
#ifndef MKICON_PNG_READ_H
#define MKICON_PNG_READ_H

#include <stddef.h>
#include <stdint.h>

enum { kPngSide = 32, kPngPixels = kPngSide * kPngSide };

/* 0 and rgba filled (4 bytes a pixel, alpha 255 for RGB input), or -1 and err holds why (errlen bytes). */
int png_read_32(const uint8_t *data, size_t len, uint8_t rgba[kPngPixels * 4], char *err, size_t errlen);

/* The same for a zlib stream, for tests: inflates data (header, blocks, Adler-32) into out, which has room
 * for cap bytes; 0 and *n set, or -1. A stream that would give more than cap bytes is refused. */
int png_zlib_inflate(const uint8_t *data, size_t len, uint8_t *out, size_t cap, size_t *n, char *err,
                     size_t errlen);

#endif
