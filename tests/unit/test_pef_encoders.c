/*
 * test_pef_encoders.c — CTest for libcoplandhost's checked PEF loader-word encoders (code review A1-13;
 * Claude, 2026-12-19). Asset-free (Rule 17). Each field's largest value encodes exactly as the
 * unchecked shifts in elf2pef did; one past it is refused instead of truncated.
 */
#include <coplandhost/pef.h>

#include <stdio.h>

static int failures;
#define CHECK(cond)                                                                                  \
    do {                                                                                             \
        if (!(cond)) {                                                                               \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                          \
            failures++;                                                                              \
        }                                                                                            \
    } while (0)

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

    if (failures) {
        fprintf(stderr, "test_pef_encoders: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_pef_encoders: all checks passed\n");
    return 0;
}
