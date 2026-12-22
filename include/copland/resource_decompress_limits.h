/*
 * resource_decompress_limits.h — bounded decoders for compressed resources (F-38, 2026-12-22).
 *
 * The two routines replace DonnDecompress and GreggyDecompress of Copland D11E4's Resources library. A
 * compressed resource sits at the END of the block that receives its expansion, so one limit (dst + h) bounds
 * both the data that is read and the data that is written. On a violation the caller's status gets -186
 * (CantDecompress) and the routine returns.
 */
#ifndef COPLAND_RESOURCE_DECOMPRESS_LIMITS_H
#define COPLAND_RESOURCE_DECOMPRESS_LIMITS_H

#include <stdint.h>

#define RDL_CANT_DECOMPRESS (-186)

/* Resources of header version 8. table: the caller's work buffer of tsize bytes (the "remember" table);
 * h: size of the block at dst; words: the library's 179 constant words (opcodes 0x4B..0xFD), big-endian. */
void rdl_donn(const uint8_t *src, uint8_t *dst, uint8_t *table, int32_t tsize, uint32_t h, int16_t *status,
              const uint8_t *words);

/* The other header versions. hdr: the 18-byte resource header; unused: whatever r6 holds; h: size of the
 * block at dst; defaults: the library's 256 constant words, used when the data brings no table. */
void rdl_greggy(const uint8_t *src, uint8_t *dst, const uint8_t *hdr, uint32_t unused, uint32_t h,
                int32_t *status, const uint8_t *defaults);

#endif
