/*
 * pef.h — libcoplandhost: Apple PEF (Preferred Executable Format) constants and the export hash.
 * The hash is Inside Macintosh's PEFComputeHashWord (signed 32-bit shifts), as in elf2pef.py.
 */
#ifndef COPLANDHOST_PEF_H
#define COPLANDHOST_PEF_H

#include <stddef.h>
#include <stdint.h>

#include "coplandhost/buf.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CH_PEF_CONTAINER_HEADER_SIZE 40u
#define CH_PEF_SECTION_HEADER_SIZE 28u
#define CH_PEF_LOADER_HEADER_SIZE 56u
#define CH_PEF_MAC_EPOCH_OFFSET 2082844800u /* seconds from 1904-01-01 to 1970-01-01 */

enum { CH_PEF_CODE_SYMBOL = 0, CH_PEF_DATA_SYMBOL = 1, CH_PEF_TVECT_SYMBOL = 2 };

uint32_t ch_pef_hash_word(const uint8_t *name, size_t len);
uint32_t ch_pef_hash_index(uint32_t hash_word, unsigned table_power);

/* ---- reader (mirrors tools/binary-analysis/pef_dump.py) ---- */
typedef struct {
    int32_t name_off;
    uint32_t default_addr, total_len, unpacked_len, packed_len, container_off;
    uint8_t kind, share, align, reserved;
} ch_pef_section;

typedef struct {
    const uint8_t *data;   /* whole buffer (the container starts at data + base) */
    size_t len, base;
    unsigned nsec;
    ch_pef_section *sec;
    size_t lo;             /* absolute offset of the loader section */
    int32_t entry_sec[3];  /* main, init, term */
    uint32_t entry_off[3];
    uint32_t n_libs, n_imps, n_rel, rel_off, str_off, hash_off, hash_pow, n_exp;
} ch_pef;

/* Parse the container and loader headers. Dies (ch_die) on malformed input. */
void ch_pef_open(const uint8_t *data, size_t len, size_t base, ch_pef *out);
void ch_pef_close(ch_pef *p);
/* Bounds-checked big-endian reads at an absolute offset (die if out of range). */
uint32_t ch_pef_u32(const ch_pef *p, size_t off);
uint16_t ch_pef_u16(const ch_pef *p, size_t off);
/* NUL-terminated loader string at string-table offset off, decoded MacRoman -> UTF-8 (malloc'd). */
char *ch_pef_cstr(const ch_pef *p, uint32_t off);
/* len bytes of MacRoman at absolute offset off, decoded to UTF-8 (malloc'd). */
char *ch_macroman_to_utf8(const uint8_t *s, size_t len);

/* Expand pattern-initialized data (section kind 2) to exactly total bytes. */
void ch_pef_unpack_pidata(const uint8_t *packed, size_t plen, size_t total, ch_buf *out);
/* In-memory image of section index (pidata expanded; zero-filled to totalLength). */
void ch_pef_section_image(const ch_pef *p, unsigned index, ch_buf *out);

/* Run the loader relocation program; report each word that receives an imported symbol, in
 * first-assignment order with the last name assigned (Python dict semantics). */
typedef struct {
    uint16_t sec;
    uint32_t pos;
    uint32_t imp;   /* import symbol index */
} ch_pef_slot;
size_t ch_pef_import_slots(const ch_pef *p, ch_pef_slot **out);

#ifdef __cplusplus
}
#endif
#endif
