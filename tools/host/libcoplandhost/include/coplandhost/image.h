/*
 * image.h — libcoplandhost: the little of PNG, BMP and PPM the host tools need (ADR-0009 Phase 4, `cstd`
 * slice 5), in place of the Python harness's Pillow. Pure logic apart from allocation.
 *
 * Reading gives 8-bit RGB as Pillow's Image.convert("RGB") does: palette looked up, gray samples of 1, 2
 * and 4 bits scaled to 0..255, alpha dropped. Read: PNG of every colour type and bit depth without
 * interlacing (of 16-bit samples the high byte), uncompressed or bit-field BMP of 24 or 32 bits, and binary
 * PPM with 255 levels.
 * Written: 8-bit RGB PNG.
 */
#ifndef COPLANDHOST_IMAGE_H
#define COPLANDHOST_IMAGE_H

#include <coplandhost/buf.h>

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int w, h;
    uint8_t *rgb; /* w * h * 3 bytes, rows top to bottom; NULL when empty */
} ch_image;

/* Decodes a PNG, a BMP or a PPM (by its first bytes). 0, or -1 for anything else, truncated or damaged. */
int ch_image_decode(const uint8_t *data, size_t n, ch_image *img);
void ch_image_free(ch_image *img);
/* Appends a PNG of img to out. */
void ch_png_encode(const ch_image *img, ch_buf *out);

#ifdef __cplusplus
}
#endif

#endif /* COPLANDHOST_IMAGE_H */
