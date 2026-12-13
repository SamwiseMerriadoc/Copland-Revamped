/*
 * test_sha256.c — CTest for libcoplandhost's SHA-256 (FIPS 180-4) (ADR-0009 Phase 3).
 *
 * Known-answer vectors required by Claude's 2026-12-13 14:06 ruling (a): the empty string, "abc",
 * the 448-bit (56-byte) two-block message, and one million 'a's. All four expected digests were
 * verified on the host with the system sha256sum on 2026-12-13 before being embedded here (one
 * value recalled from memory first proved wrong — the verified one is embedded, not the memory).
 *
 * Also checked: streaming in uneven chunks equals the one-shot digest (buffer-boundary handling at
 * 55/56-byte splits and across the 64-byte block edge), and the hex helper's formatting.
 *
 * File-match mode (the sha256sum-match check on the golden, ruling (a)):
 *   test_sha256 <file> <expected-sha256-hex>
 * streams <file> through ch_sha256 in 64 KiB chunks and compares against the expected digest. The
 * root CMakeLists registers this against the tracked pm7500 golden when the local-only asset
 * exists (assets/ is .gitignore'd, so fresh clones simply lack that one test).
 *
 * usage: test_sha256                                (known-answer vectors)
 *        test_sha256 <file> <expected-sha256-hex>   (file match against a sha256sum value)
 */
#include "coplandhost/sha256.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                                                  \
    do {                                                                                             \
        if (!(cond)) {                                                                               \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                          \
            failures++;                                                                              \
        }                                                                                            \
    } while (0)

/* The 448-bit two-block message (56 bytes; FIPS 180-4 example message). */
#define KAT_MSG56 "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"

static void kat(const char *label, const void *data, size_t len, const char *expected_hex)
{
    char hex[65];
    ch_sha256_hex(data, len, hex);
    printf("KAT %s: %s\n", label, hex);
    if (strcmp(hex, expected_hex) != 0) {
        fprintf(stderr, "FAIL KAT %s: expected %s, got %s\n", label, expected_hex, hex);
        failures++;
    }
}

/* One-shot digest of a message, for the streaming-equivalence checks. */
static void digest_of(const void *data, size_t len, uint8_t out[CH_SHA256_DIGEST_SIZE])
{
    ch_sha256(data, len, out);
}

static void kat_streaming(const char *label, const uint8_t *msg, size_t len, size_t first_chunk)
{
    ch_sha256_ctx ctx;
    uint8_t one_shot[CH_SHA256_DIGEST_SIZE];
    uint8_t streamed[CH_SHA256_DIGEST_SIZE];
    size_t first = first_chunk < len ? first_chunk : len;

    digest_of(msg, len, one_shot);
    ch_sha256_init(&ctx);
    ch_sha256_update(&ctx, msg, first);
    ch_sha256_update(&ctx, msg + first, len - first);
    ch_sha256_final(&ctx, streamed);
    printf("STREAM %s (%zu+%zu bytes)\n", label, first, len - first);
    CHECK(memcmp(one_shot, streamed, sizeof(one_shot)) == 0);
}

static int hex_val(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int run_file_match(const char *path, const char *expected_hex)
{
    static uint8_t chunk[65536];
    ch_sha256_ctx ctx;
    uint8_t digest[CH_SHA256_DIGEST_SIZE];
    uint8_t expected[CH_SHA256_DIGEST_SIZE];
    size_t n;
    int i;

    if (strlen(expected_hex) != 64) {
        fprintf(stderr, "FAIL file match: expected digest must be 64 hex digits\n");
        return 1;
    }
    for (i = 0; i < 64; i++) {
        if (hex_val(expected_hex[i]) < 0) {
            fprintf(stderr, "FAIL file match: non-hex digit '%c' at position %d\n", expected_hex[i], i);
            return 1;
        }
    }
    for (i = 0; i < 32; i++) {
        expected[i] = (uint8_t)((hex_val(expected_hex[i * 2]) << 4) | hex_val(expected_hex[i * 2 + 1]));
    }

    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        fprintf(stderr, "FAIL file match: cannot open %s\n", path);
        return 2;
    }
    ch_sha256_init(&ctx);
    while ((n = fread(chunk, 1, sizeof(chunk), f)) > 0) {
        ch_sha256_update(&ctx, chunk, n);
    }
    if (ferror(f)) {
        fprintf(stderr, "FAIL file match: read error on %s\n", path);
        fclose(f);
        return 2;
    }
    fclose(f);
    ch_sha256_final(&ctx, digest);

    printf("FILE %s: ", path);
    for (i = 0; i < 32; i++) {
        printf("%02x", digest[i]);
    }
    printf("\n");

    if (memcmp(digest, expected, sizeof(expected)) != 0) {
        fprintf(stderr, "FAIL file match: %s does not match the expected sha256sum\n", path);
        return 1;
    }
    printf("FILE MATCH OK: %s\n", path);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 3) {
        return run_file_match(argv[1], argv[2]);
    }
    if (argc != 1) {
        fprintf(stderr, "usage: %s | %s <file> <expected-sha256-hex>\n", argv[0], argv[0]);
        return 2;
    }

    /* KAT 1: empty string. */
    kat("empty", "", 0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

    /* KAT 2: "abc". */
    kat("abc", "abc", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    /* KAT 3: 448-bit (56-byte) two-block message. */
    kat("448-bit two-block", KAT_MSG56, 56,
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

    /* KAT 4: one million 'a', streamed one byte at a time. */
    {
        ch_sha256_ctx ctx;
        uint8_t d[CH_SHA256_DIGEST_SIZE];
        int i;
        ch_sha256_init(&ctx);
        for (i = 0; i < 1000000; i++) {
            ch_sha256_update(&ctx, "a", 1);
        }
        ch_sha256_final(&ctx, d);
        printf("KAT 1M 'a': ");
        for (i = 0; i < 32; i++) {
            printf("%02x", d[i]);
        }
        printf("\n");
        CHECK(memcmp(d,
                     "\xcd\xc7\x6e\x5c\x99\x14\xfb\x92\x81\xa1\xc7\xe2\x84\xd7\x3e\x67"
                     "\xf1\x80\x9a\x48\xa4\x97\x20\x0e\x04\x6d\x39\xcc\xc7\x11\x2c\xd0",
                     32) == 0);
    }

    /* Streaming equivalence across buffer boundaries. */
    kat_streaming("448-bit msg 55+1", (const uint8_t *)KAT_MSG56, 56, 55);
    kat_streaming("448-bit msg 1+55", (const uint8_t *)KAT_MSG56, 56, 1);
    {
        uint8_t msg64[64];
        memset(msg64, 'a', sizeof(msg64));
        kat_streaming("64B 'a' 63+1", msg64, 64, 63);
        kat_streaming("64B 'a' 1+63", msg64, 64, 1);
        kat_streaming("64B 'a' 32+32", msg64, 64, 32);
    }

    if (failures == 0) {
        printf("test_sha256: PASS\n");
    } else {
        printf("test_sha256: %d failure(s)\n", failures);
    }
    return failures == 0 ? 0 : 1;
}