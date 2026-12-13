/*
 * coplandhost/sha256.h — SHA-256 (FIPS 180-4) for libcoplandhost.
 *
 * Clean-room public-domain C99 implementation written for the ADR-0009 Phase 3 goldenpatch port
 * (Claude ruling 2026-12-13 14:06 (a): embed a small public-domain C99 SHA-256; no OpenSSL — the
 * MinGW/Wine build matrix carries no crypto library). Correctness is established by the CTest
 * known-answer vectors in tests/unit/test_sha256.c (empty string, "abc", the 448-bit two-block
 * message, one million 'a'; expected values verified against the system sha256sum before being
 * embedded) plus the sha256sum-match check against the tracked pm7500 golden — not by inspection.
 *
 * Streaming API for large images (the golden is 256 MiB; never buffer it twice).
 */
#ifndef COPPLANDHOST_SHA256_H
#define COPPLANDHOST_SHA256_H

#include <stddef.h>
#include <stdint.h>

#define CH_SHA256_BLOCK_SIZE 64u
#define CH_SHA256_DIGEST_SIZE 32u

typedef struct {
    uint32_t h[8]; /* chaining value */
    uint64_t len_bits; /* total length of the message so far, in bits */
    uint8_t buf[CH_SHA256_BLOCK_SIZE];
    size_t buf_len; /* bytes held in buf (0..63) */
} ch_sha256_ctx;

void ch_sha256_init(ch_sha256_ctx *ctx);
void ch_sha256_update(ch_sha256_ctx *ctx, const void *data, size_t len);
void ch_sha256_final(ch_sha256_ctx *ctx, uint8_t out[CH_SHA256_DIGEST_SIZE]);

/* One-shot convenience: data may be NULL only when len == 0. */
void ch_sha256(const void *data, size_t len, uint8_t out[CH_SHA256_DIGEST_SIZE]);

/* Hex form: writes 64 lowercase hex digits + NUL into out (must hold 65 bytes). Returns out. */
char *ch_sha256_hex(const void *data, size_t len, char out[65]);

#endif /* COPPLANDHOST_SHA256_H */