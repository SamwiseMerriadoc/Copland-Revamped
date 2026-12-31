/* drvpatch.c -- see drvpatch.h. Own SHA-256 (FIPS 180-4), C99. */
#include "drvpatch.h"

#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- SHA-256 */
typedef struct {
    uint32_t h[8];
    unsigned char blk[64];
    size_t nblk;
    uint64_t total;
} sha_ctx;

static const uint32_t K256[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

#define ROR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void sha_block(sha_ctx *c, const unsigned char *p)
{
    uint32_t w[64], a, b, cc, d, e, f, g, h, t1, t2;
    int i;
    for (i = 0; i < 16; i++)
        w[i] = ((uint32_t)p[4 * i] << 24) | ((uint32_t)p[4 * i + 1] << 16) | ((uint32_t)p[4 * i + 2] << 8) | (uint32_t)p[4 * i + 3];
    for (i = 16; i < 64; i++) {
        uint32_t s0 = ROR(w[i - 15], 7) ^ ROR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ROR(w[i - 2], 17) ^ ROR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = c->h[0]; b = c->h[1]; cc = c->h[2]; d = c->h[3]; e = c->h[4]; f = c->h[5]; g = c->h[6]; h = c->h[7];
    for (i = 0; i < 64; i++) {
        t1 = h + (ROR(e, 6) ^ ROR(e, 11) ^ ROR(e, 25)) + ((e & f) ^ (~e & g)) + K256[i] + w[i];
        t2 = (ROR(a, 2) ^ ROR(a, 13) ^ ROR(a, 22)) + ((a & b) ^ (a & cc) ^ (b & cc));
        h = g; g = f; f = e; e = d + t1; d = cc; cc = b; b = a; a = t1 + t2;
    }
    c->h[0] += a; c->h[1] += b; c->h[2] += cc; c->h[3] += d; c->h[4] += e; c->h[5] += f; c->h[6] += g; c->h[7] += h;
}

static void sha_init(sha_ctx *c)
{
    static const uint32_t iv[8] = { 0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au, 0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u };
    memcpy(c->h, iv, sizeof iv);
    c->nblk = 0;
    c->total = 0;
}

static void sha_update(sha_ctx *c, const unsigned char *p, size_t n)
{
    c->total += (uint64_t)n;
    while (n > 0) {
        size_t take = 64 - c->nblk;
        if (take > n) take = n;
        memcpy(c->blk + c->nblk, p, take);
        c->nblk += take; p += take; n -= take;
        if (c->nblk == 64) { sha_block(c, c->blk); c->nblk = 0; }
    }
}

static void sha_final_hex(sha_ctx *c, char out[65])
{
    static const char hx[] = "0123456789abcdef";
    uint64_t bits = c->total * 8u;
    unsigned char pad = 0x80, z = 0, len8[8];
    int i, j;
    sha_update(c, &pad, 1);
    while (c->nblk != 56) sha_update(c, &z, 1);
    for (i = 0; i < 8; i++) len8[i] = (unsigned char)(bits >> (56 - 8 * i));
    sha_update(c, len8, 8);
    for (i = 0; i < 8; i++)
        for (j = 0; j < 4; j++) {
            unsigned v = (unsigned)((c->h[i] >> (24 - 8 * j)) & 0xffu);
            out[8 * i + 2 * j] = hx[v >> 4];
            out[8 * i + 2 * j + 1] = hx[v & 15u];
        }
    out[64] = 0;
}

void dp_sha256_hex(const unsigned char *buf, size_t len, char out[65])
{
    sha_ctx c;
    sha_init(&c);
    sha_update(&c, buf, len);
    sha_final_hex(&c, out);
}

/* ---------------------------------------------------------------- the two patches */
/* ethdrv: file offset = code section 0 offset 0x6d0 (PEF section table, kind code) + code offset 0x108.
 * The old range is 13 code words + the word 0x00000000 at code offset 0x13c (the start of InitStreamModule's traceback table): the new
 * 14th word (blr) overwrites it. */
const dp_patch dp_ethdrv = {
    "ethdrv",
    "EthernetPCIBuiltIn InitStreamModule: validate the hardware on the first open (bl code offset 0)",
    56080ul,
    "d9a9643e1c7ba2db0fa33b32f21cebe1c99ee3f6b44309126e11aa6a67af6f50",
    0x6d0ul + 0x108ul,
    14,
    { 0x9421ffc0u, 0x90610058u, 0x38600001u, 0x98610038u, 0x38820080u, 0x80a40000u, 0x28050000u, 0x4082000cu,
      0x38c00000u, 0x98c10038u, 0x88610038u, 0x38210040u, 0x4e800020u, 0x00000000u },
    { 0x7c0802a6u, 0x90010008u, 0x9421ffc0u, 0x80a20080u, 0x28050000u, 0x4082000cu, 0x4bfffee1u, 0x80a20080u,
      0x3085ffffu, 0x7c642910u, 0x38210040u, 0x80010008u, 0x7c0803a6u, 0x4e800020u },
    0,
    { { 0, 0, 0, { 0 }, { 0 } } }
};

/* otlib-guard: container 15 at file offset 0x3f630, its code section 0 at container offset 0x80, code offset 0x1310. */
const dp_patch dp_otlib_guard = {
    "otlib-guard",
    "OpenTransportLib cleanup (code offset 0x12a8): skip a NULL / misaligned record at port+0x38 (branch to epilogue 0x13b8)",
    630782ul,
    "0906cc1a74af9578decfd8dd91811e3ab62a57a4c85435dc7f392034b72f192a",
    0x3f630ul + 0x80ul + 0x1310ul,
    5,
    { 0x81610068u, 0x818b0008u, 0x9181003cu, 0x80610068u, 0x80830038u },
    { 0x80830038u, 0x28040000u, 0x418200a0u, 0x70860003u, 0x40820098u },
    2,
    {
        { "configurator name OTATalkConfiguratorLib -> OTNetConfiguratorLib (make_otmod_image.sh)", 18488ul, 24,
          { 'O', 'T', 'A', 'T', 'a', 'l', 'k', 'C', 'o', 'n', 'f', 'i', 'g', 'u', 'r', 'a', 't', 'o', 'r', 'L', 'i', 'b', 0, 0 },
          { 'O', 'T', 'N', 'e', 't', 'C', 'o', 'n', 'f', 'i', 'g', 'u', 'r', 'a', 't', 'o', 'r', 'L', 'i', 'b', 0, 0, 0, 0 } },
        { "word at 81148 = the project's own F-78 repair (OTNativeClientLib code+0x276c): 99070019 -> b1070018", 81148ul, 4,
          { 0x99, 0x07, 0x00, 0x19 },
          { 0xb1, 0x07, 0x00, 0x18 } }
    }
};

const dp_patch *dp_find(const char *name)
{
    if (name == NULL) return NULL;
    if (strcmp(name, dp_ethdrv.name) == 0) return &dp_ethdrv;
    if (strcmp(name, dp_otlib_guard.name) == 0) return &dp_otlib_guard;
    return NULL;
}

const char *dp_strerror(int code)
{
    switch (code) {
    case DP_OK: return "ok";
    case DP_ALREADY: return "already patched (new words in place, rest as expected)";
    case DP_E_ARG: return "bad argument";
    case DP_E_SIZE: return "REFUSED: wrong size";
    case DP_E_SHA: return "REFUSED: SHA-256 is not the expected input";
    case DP_E_OLD: return "REFUSED: the patch range holds neither the old nor the new words";
    case DP_E_RANGE: return "REFUSED: patch range outside the buffer (descriptor error)";
    case DP_E_MEM: return "out of memory";
    default: return "unknown";
    }
}

static uint32_t rd32(const unsigned char *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void wr32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v;
}

/* 0: all words equal a[], 1: all equal b[], -1: neither */
static int region_state(const dp_patch *p, const unsigned char *buf, int *is_old, int *is_new)
{
    unsigned i;
    *is_old = 1;
    *is_new = 1;
    for (i = 0; i < p->nwords; i++) {
        uint32_t w = rd32(buf + p->file_off + 4ul * i);
        if (w != p->old_w[i]) *is_old = 0;
        if (w != p->new_w[i]) *is_new = 0;
    }
    return (*is_old || *is_new) ? 0 : -1;
}

static int check_core(const dp_patch *p, const unsigned char *buf, size_t len)
{
    int is_old, is_new;
    unsigned i;
    unsigned char *tmp;
    char hex[65];
    if (p == NULL || buf == NULL) return DP_E_ARG;
    if (p->nwords == 0 || p->nwords > DP_MAX_WORDS || p->nedits > DP_MAX_EDITS) return DP_E_ARG;
    if ((unsigned long)len != p->in_size) return DP_E_SIZE;
    if (p->file_off + 4ul * p->nwords > (unsigned long)len) return DP_E_RANGE;
    for (i = 0; i < p->nedits; i++) {
        const dp_edit *e = &p->edits[i];
        if (e->len == 0 || e->len > 32 || e->off + e->len > (unsigned long)len) return DP_E_RANGE;
        if (e->off < p->file_off + 4ul * p->nwords && p->file_off < e->off + e->len) return DP_E_RANGE;
    }
    if (region_state(p, buf, &is_old, &is_new) != 0) return DP_E_OLD;
    /* the proof of the rest: undo the known edits and the patch in a copy; the pristine file has the expected SHA-256 */
    tmp = (unsigned char *)malloc(len);
    if (tmp == NULL) return DP_E_MEM;
    memcpy(tmp, buf, len);
    for (i = 0; i < p->nedits; i++) {
        const dp_edit *e = &p->edits[i];
        if (memcmp(tmp + e->off, e->new_b, e->len) == 0) memcpy(tmp + e->off, e->old_b, e->len);
        else if (memcmp(tmp + e->off, e->old_b, e->len) != 0) { free(tmp); return DP_E_SHA; }
    }
    if (is_new)
        for (i = 0; i < p->nwords; i++) wr32(tmp + p->file_off + 4ul * i, p->old_w[i]);
    dp_sha256_hex(tmp, len, hex);
    free(tmp);
    if (strcmp(hex, p->in_sha256) != 0) return DP_E_SHA;
    return is_new ? DP_ALREADY : DP_OK;
}

int dp_check(const dp_patch *p, const unsigned char *buf, size_t len)
{
    return check_core(p, buf, len);
}

int dp_verify_applied(const dp_patch *p, const unsigned char *buf, size_t len)
{
    int r = check_core(p, buf, len);
    if (r == DP_ALREADY) return DP_OK;
    if (r == DP_OK) return DP_E_OLD;        /* still the old words */
    return r;
}

int dp_apply(const dp_patch *p, unsigned char *buf, size_t len)
{
    unsigned i;
    int r = check_core(p, buf, len);
    if (r != DP_OK) return r;               /* DP_ALREADY and every refusal leave the buffer alone */
    for (i = 0; i < p->nwords; i++) wr32(buf + p->file_off + 4ul * i, p->new_w[i]);
    return dp_verify_applied(p, buf, len);
}
