/*
 * coplandhost/sha256.c — SHA-256 (FIPS 180-4) for libcoplandhost.
 *
 * See sha256.h for provenance: clean-room public-domain C99 implementation for the ADR-0009
 * Phase 3 goldenpatch port; KAT-tested in tests/unit/test_sha256.c.
 */
#include "coplandhost/sha256.h"

#include <string.h>

#define ROTR32(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
#define CH_EPS(x, y, z) (((x) & (y)) | (~(x) & (z)))
#define MAJ3(x, y, z) (((x) & (y)) | ((x) & (z)) | ((y) & (z)))
#define SIG0(x) (ROTR32((x), 7) ^ ROTR32((x), 18) ^ ((x) >> 3))
#define SIG1(x) (ROTR32((x), 17) ^ ROTR32((x), 19) ^ ((x) >> 10))
#define CAPSIG0(x) (ROTR32((x), 2) ^ ROTR32((x), 13) ^ ROTR32((x), 22))
#define CAPSIG1(x) (ROTR32((x), 6) ^ ROTR32((x), 11) ^ ROTR32((x), 25))

static const uint32_t k_ch_sha256_h0[8] = {
    0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
    0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u,
};

/* FIPS 180-4 §4.2.2: first 32 bits of the fractional parts of the cube roots of the first 64 primes. */
static const uint32_t k_ch_sha256_k[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
    0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
    0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
    0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
};

static void ch_sha256_compress(ch_sha256_ctx *ctx, const uint8_t block[CH_SHA256_BLOCK_SIZE])
{
    uint32_t w[64];
    uint32_t a, b, c, d, e, f, g, h;
    int i;

    for (i = 0; i < 16; i++) {
        w[i] = ((uint32_t)block[i * 4] << 24) | ((uint32_t)block[i * 4 + 1] << 16) |
               ((uint32_t)block[i * 4 + 2] << 8) | (uint32_t)block[i * 4 + 3];
    }
    for (i = 16; i < 64; i++) {
        w[i] = SIG1(w[i - 2]) + w[i - 7] + SIG0(w[i - 15]) + w[i - 16];
    }

    a = ctx->h[0];
    b = ctx->h[1];
    c = ctx->h[2];
    d = ctx->h[3];
    e = ctx->h[4];
    f = ctx->h[5];
    g = ctx->h[6];
    h = ctx->h[7];

    for (i = 0; i < 64; i++) {
        uint32_t t1 = h + CAPSIG1(e) + CH_EPS(e, f, g) + k_ch_sha256_k[i] + w[i];
        uint32_t t2 = CAPSIG0(a) + MAJ3(a, b, c);
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }

    ctx->h[0] += a;
    ctx->h[1] += b;
    ctx->h[2] += c;
    ctx->h[3] += d;
    ctx->h[4] += e;
    ctx->h[5] += f;
    ctx->h[6] += g;
    ctx->h[7] += h;
}

void ch_sha256_init(ch_sha256_ctx *ctx)
{
    memcpy(ctx->h, k_ch_sha256_h0, sizeof(ctx->h));
    ctx->len_bits = 0;
    ctx->buf_len = 0;
}

void ch_sha256_update(ch_sha256_ctx *ctx, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;

    if (len == 0) {
        return; /* data may be NULL here */
    }
    ctx->len_bits += (uint64_t)len * 8u;

    if (ctx->buf_len > 0) {
        size_t take = CH_SHA256_BLOCK_SIZE - ctx->buf_len;
        if (take > len) {
            take = len;
        }
        memcpy(ctx->buf + ctx->buf_len, p, take);
        ctx->buf_len += take;
        p += take;
        len -= take;
        if (ctx->buf_len == CH_SHA256_BLOCK_SIZE) {
            ch_sha256_compress(ctx, ctx->buf);
            ctx->buf_len = 0;
        }
    }
    while (len >= CH_SHA256_BLOCK_SIZE) {
        ch_sha256_compress(ctx, p);
        p += CH_SHA256_BLOCK_SIZE;
        len -= CH_SHA256_BLOCK_SIZE;
    }
    if (len > 0) {
        memcpy(ctx->buf, p, len);
        ctx->buf_len = len;
    }
}

void ch_sha256_final(ch_sha256_ctx *ctx, uint8_t out[CH_SHA256_DIGEST_SIZE])
{
    uint8_t tail[128];
    size_t tail_len;
    size_t pad_to;
    size_t rem;
    size_t off;
    int i;

    /* Padding does not count toward len_bits (update already accumulated the message length). */
    tail_len = ctx->buf_len;
    memcpy(tail, ctx->buf, tail_len); /* the buffered message bytes come first */
    tail[tail_len++] = 0x80u;
    /* Pad to the next 56-mod-64 position of the tail. The 0x80 can land exactly on a block
     * boundary (message length ≡ 63 mod 64 -> tail_len == 64): tail_len % 64 == 0 is position 0
     * of the NEXT block, which needs the full 120-byte pad. The original ternary picked 56 there,
     * emitted no zeros, and placed the length field at offset 64 with 56 uninitialized bytes after
     * it — a wrong digest for every message length ≡ 63 (mod 64). Found 2026-12-13 by the absolute
     * padding-edge KATs (63B 'a'); fixed the same day. */
    rem = tail_len % CH_SHA256_BLOCK_SIZE;
    pad_to = tail_len + (rem <= 56u ? 56u - rem : 120u - rem);
    while (tail_len < pad_to) {
        tail[tail_len++] = 0x00u;
    }
    for (i = 7; i >= 0; i--) {
        tail[tail_len++] = (uint8_t)(ctx->len_bits >> (i * 8u));
    }
    /* tail_len is now exactly 64 or 128. */
    for (off = 0; off < tail_len; off += CH_SHA256_BLOCK_SIZE) {
        ch_sha256_compress(ctx, tail + off);
    }

    for (i = 0; i < 8; i++) {
        out[i * 4] = (uint8_t)(ctx->h[i] >> 24);
        out[i * 4 + 1] = (uint8_t)(ctx->h[i] >> 16);
        out[i * 4 + 2] = (uint8_t)(ctx->h[i] >> 8);
        out[i * 4 + 3] = (uint8_t)(ctx->h[i]);
    }
    ch_sha256_init(ctx); /* defined state for any reuse */
}

void ch_sha256(const void *data, size_t len, uint8_t out[CH_SHA256_DIGEST_SIZE])
{
    ch_sha256_ctx ctx;
    ch_sha256_init(&ctx);
    ch_sha256_update(&ctx, data, len);
    ch_sha256_final(&ctx, out);
}

char *ch_sha256_hex(const void *data, size_t len, char out[65])
{
    static const char hex[] = "0123456789abcdef";
    uint8_t d[CH_SHA256_DIGEST_SIZE];
    int i;

    ch_sha256(data, len, d);
    for (i = 0; i < (int)CH_SHA256_DIGEST_SIZE; i++) {
        out[i * 2] = hex[d[i] >> 4];
        out[i * 2 + 1] = hex[d[i] & 0x0fu];
    }
    out[64] = '\0';
    return out;
}