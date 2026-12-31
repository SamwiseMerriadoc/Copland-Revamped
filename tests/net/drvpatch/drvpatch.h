/* drvpatch.h -- two binary patches to Apple's D11E4 files, as a checked, refusing library (PROPOSAL for review; they are meant to become a
 * goldenpatch operation later). Nothing here is approved by the owner.
 *
 *   ethdrv       driver EthernetPCIBuiltIn (PEF, data fork, 56080 bytes): InitStreamModule (code offset 0x108..0x13c) gets the
 *                "validate the hardware on the first open" call that its first open never made; the result of an open whose pointer
 *                is already set is unchanged.
 *   otlib-guard  OpenTransportLib (data fork, 630782 bytes), PEF container 15 (file offset 0x3f630), cleanup function at code offset
 *                0x12a8: a NULL or misaligned record pointer at port+0x38 is no longer dereferenced (it branches to the epilogue 0x13b8).
 *
 * Every function REFUSES (distinct negative code, buffer untouched) when the size, the SHA-256 or any word of the old code differs.
 * C99, no dependencies; the SHA-256 is our own (drvpatch.c). */
#ifndef DRVPATCH_H
#define DRVPATCH_H

#include <stddef.h>
#include <stdint.h>

#define DP_MAX_WORDS 16
#define DP_MAX_EDITS 4

enum {
    DP_OK = 0,          /* check: the patch can be applied; apply: it was applied and read back */
    DP_ALREADY = 1,     /* the NEW words are in place and undoing them gives the expected input (nothing changed) */
    DP_E_ARG = -1,
    DP_E_SIZE = -2,     /* wrong size */
    DP_E_SHA = -3,      /* the SHA-256 of the input (with the known variant edits and the patch undone) is not the expected one */
    DP_E_OLD = -4,      /* the patch range holds neither exactly the old words nor exactly the new words */
    DP_E_RANGE = -5,    /* the patch range lies outside the buffer / overlaps an edit (descriptor error) */
    DP_E_MEM = -6
};

/* A KNOWN, earlier edit of the project that the input may or may not carry (e.g. the configurator-name patch in the scratch images).
 * dp_check undoes every edit that is present before it computes the SHA-256, so the proof is "the input differs from the pristine
 * D11E4 file in nothing but the listed edits and the patch's own words". */
typedef struct {
    const char *what;
    unsigned long off;
    unsigned len;                       /* <= 32 */
    unsigned char old_b[32];            /* pristine D11E4 bytes */
    unsigned char new_b[32];            /* edited bytes */
} dp_edit;

typedef struct {
    const char *name;
    const char *what;
    unsigned long in_size;              /* size of the pristine D11E4 file */
    const char *in_sha256;              /* lowercase hex of the pristine D11E4 file */
    unsigned long file_off;             /* file offset of the first patched word */
    unsigned nwords;                    /* words in the patched range (old and new have the same count) */
    uint32_t old_w[DP_MAX_WORDS];
    uint32_t new_w[DP_MAX_WORDS];
    unsigned nedits;
    dp_edit edits[DP_MAX_EDITS];
} dp_patch;

extern const dp_patch dp_ethdrv;
extern const dp_patch dp_otlib_guard;

const dp_patch *dp_find(const char *name);                    /* "ethdrv" | "otlib-guard" | NULL */
const char *dp_strerror(int code);
/* SHA-256 of buf[0..len) as 64 lowercase hex characters + NUL. */
void dp_sha256_hex(const unsigned char *buf, size_t len, char out[65]);
/* DP_OK (can be applied), DP_ALREADY, or a negative refusal. Never modifies buf. */
int dp_check(const dp_patch *p, const unsigned char *buf, size_t len);
/* dp_check, then write the new words (big endian). DP_OK, DP_ALREADY (no change) or a refusal (no change). */
int dp_apply(const dp_patch *p, unsigned char *buf, size_t len);
/* DP_OK when the new words are in place and undoing them (and the known edits) gives the expected SHA-256; else a refusal code. */
int dp_verify_applied(const dp_patch *p, const unsigned char *buf, size_t len);

#endif
