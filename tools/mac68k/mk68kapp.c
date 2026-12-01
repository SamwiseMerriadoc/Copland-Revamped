/*
 * mk68kapp.c -- wrap a flat, position-independent 68K code image into a classic Macintosh application
 * (resource fork: CODE 0 jump table, CODE 1 segment, SIZE -1) and write it as a MacBinary II file that
 * hfsutils `hcopy -m` can place on an HFS volume.
 *
 *   mk68kapp CODE.bin OUT.bin NAME [TYPE CREATOR [BELOW_A5 [PARTITION]]]
 *
 * The code image must start with its entry point and use only PC- and A5-relative references (as
 * tests/b3_native_reference/busprobe/BusErrProbe.s does). Defaults: TYPE=APPL, CREATOR=????,
 * BELOW_A5=4096 bytes of application globals, PARTITION=393216 bytes (SIZE -1 preferred = minimum).
 *
 * C99, no dependencies (project ADR-0009: new host tools are C99). Copland Reconstruction Project, B3.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint8_t *p; size_t n, cap; } Buf;

static void put(Buf *b, const void *d, size_t n) {
    if (b->n + n > b->cap) {
        b->cap = (b->n + n) * 2 + 256;
        b->p = realloc(b->p, b->cap);
        if (!b->p) { perror("realloc"); exit(1); }
    }
    memcpy(b->p + b->n, d, n);
    b->n += n;
}
static void u8(Buf *b, unsigned v) { uint8_t x = (uint8_t)v; put(b, &x, 1); }
static void u16(Buf *b, unsigned v) { u8(b, v >> 8); u8(b, v); }
static void u32(Buf *b, uint32_t v) { u16(b, v >> 16); u16(b, v & 0xFFFF); }
static void set16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void set32(uint8_t *p, uint32_t v) { set16(p, v >> 16); set16(p + 2, v & 0xFFFF); }

static uint16_t crc16_xmodem(const uint8_t *d, size_t n) {
    uint16_t crc = 0;
    for (size_t i = 0; i < n; i++) {
        crc ^= (uint16_t)(d[i] << 8);
        for (int k = 0; k < 8; k++) crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
    }
    return crc;
}

typedef struct { char type[4]; int16_t id; Buf data; } Res;

/* Build a resource fork holding `nres` resources (grouped by type in the given order). */
static Buf resource_fork(Res *r, int nres) {
    Buf data = {0}, map = {0}, out = {0};
    uint32_t *off = calloc((size_t)nres, sizeof *off);
    for (int i = 0; i < nres; i++) {
        off[i] = (uint32_t)data.n;
        u32(&data, (uint32_t)r[i].data.n);
        put(&data, r[i].data.p, r[i].data.n);
    }
    /* distinct types, in first-appearance order */
    int ntypes = 0, tidx[16];
    for (int i = 0; i < nres; i++) {
        int seen = 0;
        for (int t = 0; t < ntypes; t++) if (!memcmp(r[tidx[t]].type, r[i].type, 4)) seen = 1;
        if (!seen) tidx[ntypes++] = i;
    }
    const uint32_t data_off = 256;
    for (int k = 0; k < 16; k++) u8(&map, 0);           /* header copy (filled below) */
    u32(&map, 0); u16(&map, 0); u16(&map, 0);           /* next map, file ref, attributes */
    u16(&map, 28);                                      /* type list offset (from map start) */
    size_t name_off_pos = map.n; u16(&map, 0);          /* name list offset (patched) */
    size_t tl_start = map.n;
    u16(&map, (unsigned)(ntypes - 1));
    size_t reflist = 2 + 8 * (size_t)ntypes;            /* ref lists follow the type list */
    for (int t = 0; t < ntypes; t++) {
        int cnt = 0;
        for (int i = 0; i < nres; i++) if (!memcmp(r[i].type, r[tidx[t]].type, 4)) cnt++;
        put(&map, r[tidx[t]].type, 4);
        u16(&map, (unsigned)(cnt - 1));
        u16(&map, (unsigned)reflist);
        reflist += 12 * (size_t)cnt;
    }
    for (int t = 0; t < ntypes; t++)
        for (int i = 0; i < nres; i++)
            if (!memcmp(r[i].type, r[tidx[t]].type, 4)) {
                u16(&map, (uint16_t)r[i].id);
                u16(&map, 0xFFFF);                      /* no name */
                u32(&map, off[i] & 0x00FFFFFF);         /* attributes 0 + data offset */
                u32(&map, 0);                           /* handle */
            }
    (void)tl_start;
    set16(map.p + name_off_pos, (unsigned)map.n);       /* empty name list at the end */
    uint8_t hdr[16];
    set32(hdr, data_off);
    set32(hdr + 4, data_off + (uint32_t)data.n);
    set32(hdr + 8, (uint32_t)data.n);
    set32(hdr + 12, (uint32_t)map.n);
    memcpy(map.p, hdr, 16);
    put(&out, hdr, 16);
    for (int k = 16; k < 256; k++) u8(&out, 0);
    put(&out, data.p, data.n);
    put(&out, map.p, map.n);
    free(off); free(data.p); free(map.p);
    return out;
}

int main(int argc, char **argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: %s CODE.bin OUT.bin NAME [TYPE CREATOR [BELOW_A5 [PARTITION]]]\n", argv[0]);
        return 2;
    }
    const char *type = argc > 4 ? argv[4] : "APPL", *creator = argc > 5 ? argv[5] : "????";
    uint32_t below_a5 = argc > 6 ? (uint32_t)strtoul(argv[6], NULL, 0) : 4096;
    uint32_t partition = argc > 7 ? (uint32_t)strtoul(argv[7], NULL, 0) : 393216;
    const char *name = argv[3];
    if (strlen(type) != 4 || strlen(creator) != 4 || strlen(name) > 63) {
        fprintf(stderr, "TYPE/CREATOR must be 4 chars, NAME at most 63\n");
        return 2;
    }
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror(argv[1]); return 1; }
    Buf code = {0};
    uint8_t chunk[4096];
    size_t got;
    while ((got = fread(chunk, 1, sizeof chunk, f)) > 0) put(&code, chunk, got);
    fclose(f);

    Res r[3];
    memset(r, 0, sizeof r);
    /* CODE 0: above-A5 size, below-A5 size, jump-table size, jump-table offset, one entry */
    memcpy(r[0].type, "CODE", 4); r[0].id = 0;
    u32(&r[0].data, 32 + 8); u32(&r[0].data, below_a5); u32(&r[0].data, 8); u32(&r[0].data, 32);
    u16(&r[0].data, 0);                                  /* entry offset within segment 1 */
    u16(&r[0].data, 0x3F3C); u16(&r[0].data, 1);         /* move.w #1,-(sp) */
    u16(&r[0].data, 0xA9F0);                             /* _LoadSeg */
    /* CODE 1: first jump-table entry 0, one entry, then the code */
    memcpy(r[1].type, "CODE", 4); r[1].id = 1;
    u16(&r[1].data, 0); u16(&r[1].data, 1);
    put(&r[1].data, code.p, code.n);
    /* SIZE -1: flags (is32BitCompatible), preferred, minimum */
    memcpy(r[2].type, "SIZE", 4); r[2].id = -1;
    u16(&r[2].data, 0x0080); u32(&r[2].data, partition); u32(&r[2].data, partition);
    Buf rsrc = resource_fork(r, 3);

    /* MacBinary II: 128-byte header, (empty) data fork, resource fork padded to 128 */
    uint8_t h[128] = {0};
    h[1] = (uint8_t)strlen(name);
    memcpy(h + 2, name, strlen(name));
    memcpy(h + 65, type, 4);
    memcpy(h + 69, creator, 4);
    set32(h + 83, 0);
    set32(h + 87, (uint32_t)rsrc.n);
    h[122] = 129; h[123] = 129;
    set16(h + 124, crc16_xmodem(h, 124));
    FILE *o = fopen(argv[2], "wb");
    if (!o) { perror(argv[2]); return 1; }
    fwrite(h, 1, 128, o);
    fwrite(rsrc.p, 1, rsrc.n, o);
    static const uint8_t zero[128];
    fwrite(zero, 1, (128 - rsrc.n % 128) % 128, o);
    fclose(o);
    printf("%s: %zu code bytes, resource fork %zu bytes (CODE 0, CODE 1, SIZE -1), %s/%s\n",
           argv[2], code.n, rsrc.n, type, creator);
    free(code.p); free(rsrc.p);
    for (int i = 0; i < 3; i++) free(r[i].data.p);
    return 0;
}
