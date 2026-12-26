/*
 * test_pef_encoders.c — CTest for libcoplandhost's checked PEF loader-word encoders (code review A1-13;
 * Claude, 2026-12-19). Asset-free (Rule 17). Each field's largest value encodes exactly as the
 * unchecked shifts in elf2pef did; one past it is refused instead of truncated. Also: the relocation
 * ch_pef_append_import writes for a new import still reaches its slot when the import's index is past the
 * 9 bits of RelocSmByImport (the Finder has 827 imports).
 */
#include <coplandhost/pef.h>

#include <coplandhost/buf.h>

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

/* A PEF with an (empty) data section of 8 bytes and `nimp` imports of one library, relocating the first. */
static void synthetic_pef(uint32_t nimp, ch_buf *out)
{
    ch_buf ld;
    uint32_t rel_off = 56 + 24 + 4 * nimp + 12, str_off = rel_off + 2, hash_off = str_off + 4;
    ch_buf_init(&ld);
    for (int k = 0; k < 6; k++)
        ch_buf_u32(&ld, k & 1 ? 0u : 0xFFFFFFFFu); /* no main, init or term routine */
    ch_buf_u32(&ld, 1);       /* libraries */
    ch_buf_u32(&ld, nimp);    /* imports */
    ch_buf_u32(&ld, 1);       /* relocation headers */
    ch_buf_u32(&ld, rel_off);
    ch_buf_u32(&ld, str_off);
    ch_buf_u32(&ld, hash_off);
    ch_buf_u32(&ld, 0); /* hash power */
    ch_buf_u32(&ld, 0); /* exports */
    ch_buf_u32(&ld, 0); /* library: name "L" */
    ch_buf_u32(&ld, 0);
    ch_buf_u32(&ld, 0);
    ch_buf_u32(&ld, nimp);
    ch_buf_u32(&ld, 0);
    ch_buf_u32(&ld, 0);
    for (uint32_t i = 0; i < nimp; i++)
        ch_buf_u32(&ld, 0x02000002u); /* TVector symbol "s" */
    ch_buf_u16(&ld, 0);               /* data section */
    ch_buf_u16(&ld, 0);
    ch_buf_u32(&ld, 1); /* halfwords */
    ch_buf_u32(&ld, 0); /* first */
    ch_buf_u16(&ld, 0x4A00u); /* RelocImportRun of 1 */
    ch_buf_put(&ld, (const uint8_t *)"L\0s", 4);
    ch_buf_u32(&ld, 0); /* hash table of one empty slot */

    ch_buf_init(out);
    ch_buf_put(out, (const uint8_t *)"Joy!peffpwpc", 12);
    ch_buf_zero(out, 20);
    ch_buf_u16(out, 2);
    ch_buf_u16(out, 1);
    ch_buf_u32(out, 0);
    for (int i = 0; i < 2; i++) {
        ch_buf_u32(out, 0xFFFFFFFFu);
        ch_buf_u32(out, 0);
        ch_buf_u32(out, i ? (uint32_t)ld.len : 8u);
        ch_buf_u32(out, i ? (uint32_t)ld.len : 8u);
        ch_buf_u32(out, i ? (uint32_t)ld.len : 8u);
        ch_buf_u32(out, i ? 104u : 96u);
        ch_buf_u32(out, i ? 0x04040400u : 0x01010400u);
    }
    ch_buf_zero(out, 8); /* the data section */
    ch_buf_put(out, ld.p, ld.len);
    ch_buf_free(&ld);
}

/* Appends two imports to a fragment with `nimp` and runs the relocation program of the result. */
static void append_reaches_slot(uint32_t nimp)
{
    ch_buf in, one, two;
    ch_pef p;
    ch_pef_slot *slots = NULL;
    uint32_t a = 0, b = 0;
    size_t n;
    int got_a = 0, got_b = 0;

    synthetic_pef(nimp, &in);
    ch_pef_append_import(in.p, in.len, "Lib", "First", CH_PEF_TVECT_SYMBOL, 1, &one, &a, NULL);
    ch_pef_append_import(one.p, one.len, "Lib", "Second", CH_PEF_TVECT_SYMBOL, 1, &two, &b, NULL);
    ch_pef_open(two.p, two.len, 0, &p);
    CHECK(p.n_imps == nimp + 2);
    n = ch_pef_import_slots(&p, &slots);
    CHECK(n == 3);
    for (size_t i = 0; i < n; i++) {
        got_a += slots[i].pos == a && slots[i].imp == nimp;
        got_b += slots[i].pos == b && slots[i].imp == nimp + 1;
    }
    CHECK(got_a == 1);
    CHECK(got_b == 1);
    free(slots);
    ch_pef_close(&p);
    ch_buf_free(&in);
    ch_buf_free(&one);
    ch_buf_free(&two);
}

int main(void)
{
    uint32_t w = 0;
    uint16_t sp[2] = {0, 0};

    /* export hash slot: 14-bit chain count, 18-bit first index */
    CHECK(ch_pef_enc_hash_slot(3, 7, &w) == 0 && w == ((3u << 18) | 7u));
    CHECK(ch_pef_enc_hash_slot(0x3FFF, 0x3FFFF, &w) == 0 && w == 0xFFFFFFFFu);
    CHECK(ch_pef_enc_hash_slot(0x4000, 0, &w) == -1);
    CHECK(ch_pef_enc_hash_slot(0, 0x40000, &w) == -1);

    /* symbol entry: 8-bit class, 24-bit name offset */
    CHECK(ch_pef_enc_symbol(CH_PEF_TVECT_SYMBOL, 0x123456, &w) == 0 && w == 0x02123456u);
    CHECK(ch_pef_enc_symbol(CH_PEF_DATA_SYMBOL, 0xFFFFFF, &w) == 0 && w == 0x01FFFFFFu);
    CHECK(ch_pef_enc_symbol(CH_PEF_TVECT_SYMBOL, 0x1000000, &w) == -1);
    CHECK(ch_pef_enc_symbol(0x100, 0, &w) == -1);

    /* RelocSetPosition: 26-bit offset as 0xA000|hi10, lo16 */
    CHECK(ch_pef_enc_set_position(0x12345, sp) == 0 && sp[0] == 0xA001u && sp[1] == 0x2345u);
    CHECK(ch_pef_enc_set_position(0x3FFFFFF, sp) == 0 && sp[0] == 0xA3FFu && sp[1] == 0xFFFFu);
    CHECK(ch_pef_enc_set_position(0x4000000, sp) == -1);

    append_reaches_slot(10);
    append_reaches_slot(510); /* the last short index, then the first long one */
    append_reaches_slot(512);
    append_reaches_slot(827);

    if (failures) {
        fprintf(stderr, "test_pef_encoders: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_pef_encoders: all checks passed\n");
    return 0;
}
