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

/* Loader-section word encoders that refuse a value its PEF field cannot hold, instead of truncating
 * it (code review A1-13; Claude, 2026-12-19). Each returns 0 and sets *out, or -1 when a value does not
 * fit. Export hash slot: chain count (14 bits) and first export index (18 bits). Symbol entry: class
 * (8 bits) and name offset in the loader string table (24 bits). RelocSetPosition: a section offset of
 * 26 bits, as the opcode's two halfwords. */
int ch_pef_enc_hash_slot(uint32_t chain_count, uint32_t first_index, uint32_t *out);
int ch_pef_enc_symbol(uint32_t sym_class, uint32_t name_offset, uint32_t *out);
int ch_pef_enc_set_position(uint32_t offset, uint16_t out[2]);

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

/* Frozen b2s_golden_patcher.py _fragment_toc: data-section offset of the fragment's TOC — word 1
 * of the fragment's first own exported transition vector (class 2, section 1) in pef_dump's
 * name-sorted export order. Dies if the fragment exports no such vector. */
uint32_t ch_pef_fragment_toc(const ch_pef *p);

/* ---- linkage of a fragment someone else built (WSS step 0c, link closure; 2026-12-20) ----
 * Unlike ch_pef_open(), this reader never dies: every offset is checked against len, and a malformed
 * container is reported through err. Names are raw MacRoman bytes, copied and NUL-terminated.
 * Library options: 0x40 = weak library (kPEFWeakImportLibMask). Import class: low nibble = symbol
 * class, 0x80 = weak symbol (kPEFWeakImportSymMask). */
typedef struct {
    char *name;
    uint32_t old_imp_version, current_version;
    uint32_t first, count; /* range in imps[] */
    int weak;
} ch_pef_implib;

typedef struct {
    char *name;
    uint8_t cls;
    int weak;
} ch_pef_imp;

typedef struct {
    char *name;
    uint8_t cls;
} ch_pef_exp;

typedef struct {
    uint32_t n_libs, n_imps, n_exps;
    ch_pef_implib *libs;
    ch_pef_imp *imps;
    ch_pef_exp *exps; /* in the container's order */
} ch_pef_linkage;

/* 0 with *out filled (free with ch_pef_linkage_free), or -1 with a reason in err. */
int ch_pef_linkage_read(const uint8_t *data, size_t len, ch_pef_linkage *out, char *err, size_t errlen);
void ch_pef_linkage_free(ch_pef_linkage *l);

/* ---- PowerPC instruction encodings used by the compatibility stubs (mirror b2s_golden_patcher.py
 * _ppc / _ppc_branch; displacements and immediates mask to their field width like the Python) ---- */
static inline uint32_t ch_ppc_lwz(unsigned d, int disp, unsigned ra)
{ return 0x80000000u | (d << 21) | (ra << 16) | ((uint32_t)(int32_t)disp & 0xFFFFu); }
static inline uint32_t ch_ppc_stw(unsigned s, int disp, unsigned ra)
{ return 0x90000000u | (s << 21) | (ra << 16) | ((uint32_t)(int32_t)disp & 0xFFFFu); }
static inline uint32_t ch_ppc_li(unsigned d, int imm)
{ return 0x38000000u | (d << 21) | ((uint32_t)(int32_t)imm & 0xFFFFu); }
static inline uint32_t ch_ppc_addi(unsigned d, unsigned ra, int imm)
{ return 0x38000000u | (d << 21) | (ra << 16) | ((uint32_t)(int32_t)imm & 0xFFFFu); }
static inline uint32_t ch_ppc_cmpwi(unsigned ra, int imm)
{ return 0x2C000000u | (ra << 16) | ((uint32_t)(int32_t)imm & 0xFFFFu); }
static inline uint32_t ch_ppc_add(unsigned d, unsigned ra, unsigned rb)
{ return 0x7C000214u | (d << 21) | (ra << 16) | (rb << 11); }
static inline uint32_t ch_ppc_mr(unsigned d, unsigned s)
{ return 0x7C000378u | (s << 21) | (d << 16) | (s << 11); }
#define CH_PPC_BLRR 0x4E800020u
static inline uint32_t ch_ppc_branch(uint32_t frm, uint32_t to, int link)
{ return 0x48000000u | ((to - frm) & 0x03FFFFFCu) | (link ? 1u : 0u); }

/* ---- container writers (mirror b2s_golden_patcher.py pidata_encode / pef_grow_code_section /
 * pef_replace_last_pidata; these mutate a copy, never the input buffer) ---- */

/* Encode bytes as a PEF pattern-initialized data stream: Zero runs (8 bytes or more) and BlockCopy
 * for the rest. pef_dump.unpack_pidata(ch_pef_pidata_encode(x)) == x. */
void ch_pef_pidata_encode(const uint8_t *image, size_t len, ch_buf *out);

/* Append extra (a multiple of 4 bytes) to the end of the plain unpacked (kind 0) code section:
 * every section stored after the code section moves down by extra_len; section contents,
 * relocations (section-relative) and exports are unchanged. code_len receives the pre-grow code
 * section size (the offset of extra within the code section). */
void ch_pef_grow_code_section(const uint8_t *pef, size_t len, const uint8_t *extra, size_t extra_len,
                              ch_buf *out, uint32_t *code_len);

/* Re-encode the pattern-initialized data section (which must be the last section stored in the
 * file) from its new initialized image (exactly the initialized size); totalSize (zero-filled
 * tail) is kept. */
void ch_pef_replace_last_pidata(const uint8_t *pef, size_t len, const uint8_t *image, size_t image_len,
                                ch_buf *out);

/* Append a weak import-library entry (no imported symbols) to a PEF container's loader section
 * (mirror b2s_golden_patcher.py pef_add_weak_import_library). The loader section must be the last
 * section stored and must end at the end of the file. Imported-symbol indices, relocations and
 * existing string offsets are unchanged; the relocation, string and export-hash offsets move by the
 * 24-byte library entry, and the library name (ASCII, NUL-terminated, padded to a multiple of 4) is
 * appended to the loader string table. lib_name must be ASCII (mac_roman maps 0x00..0x7F to
 * themselves). Dies if lib_name is already an import library. */
void ch_pef_add_weak_import_library(const uint8_t *pef, size_t len, const char *lib_name, ch_buf *out);

/* Append-only import of sym_name from lib_name into a PEF container's loader section (mirror
 * b2s_golden_patcher.py pef_append_import). Adds one import-library entry (one symbol, index = the
 * old symbol count), one imported-symbol word, and a RelocSetPosition(slot)+RelocSmByImport(index)
 * pair appended to the data section's relocation block; the data section's totalSize grows by one
 * zero word at offset slot (the new TOC slot). The loader section must be the last section stored
 * and must end at the end of the file; its data block for the first kind-1/2 data section must be
 * the last relocation block. lib_name and sym_name must be ASCII (mac_roman maps 0x00..0x7F to
 * themselves). sym_class is the symbol class nibble (2 = data import); weak sets the weak library
 * option (0x40) and weak symbol flag (0x80). Returns the new container in out, the TOC slot offset
 * within the data section in *slot and the data section index in *di (either may be NULL). */
void ch_pef_append_import(const uint8_t *pef, size_t len, const char *lib_name, const char *sym_name,
                          uint32_t sym_class, int weak, ch_buf *out, uint32_t *slot, uint32_t *di);

/* Re-lay a PEF container so its loader section is stored last (mirror b2s_golden_patcher.py
 * pef_loader_last; some D11E4 fragments store it first). Section headers keep their order; each
 * section's bytes move unchanged to a 16-byte-aligned offset, in the order: every non-loader
 * section with a nonzero packed size by its old file offset, then the loader. Sections with a zero
 * packed size drop out of the container body. Loader-internal offsets and relocations are
 * section-relative, so nothing else changes. If the loader is already the last section stored, the
 * container passes through unchanged. */
void ch_pef_loader_last(const uint8_t *pef, size_t len, ch_buf *out);

/* Loader-only PEF fragments (one section, the loader; no relocations): the "public name" libraries
 * D11E4 uses to re-export other libraries' symbols (InterfaceLib, DragLib). Re-export = an export
 * symbol of section -3 whose value is an imported-symbol index.
 *
 * ch_pef_loader_only_rebuild: re-lay the loader (header, library table, imported symbols, strings,
 * export hash slots grouped by slot, keys, exported symbols) from its parsed tables, adding nothing.
 * On a fragment whose export tables are already slot-ordered (D11E4's are) the output is
 * byte-identical to the input; it dies on a container that is not loader-only or whose loader does
 * not end exactly after the export tables. The output is zero-padded to a multiple of 16.
 *
 * ch_pef_add_reexport: adds one import-library entry for lib_name (reusing the name string and the
 * version words of an existing entry of the same name; a new name is appended with versions 0/0),
 * ONE imported symbol sym_name of class sym_class (CH_PEF_*_SYMBOL) as that entry's only symbol
 * (index = the old import count), and ONE exported symbol sym_name (the same name string) with
 * section -3 and value = that import index. The export hash table keeps its power, its slots are
 * rebuilt and the keys/symbols regrouped by slot (the new export goes last in its chain); every
 * existing export keeps its class, name, value and section. Loader header counts and offsets and the
 * section header's three sizes are updated; the output is padded to 16. Before changing anything it
 * checks that the unchanged rebuild reproduces the input byte for byte, and dies if it does not, if
 * the input has relocations, if sym_name is already exported, or if a field cannot hold the new
 * value. lib_name and sym_name must be ASCII. */
void ch_pef_loader_only_rebuild(const uint8_t *pef, size_t len, ch_buf *out);
void ch_pef_add_reexport(const uint8_t *pef, size_t len, const char *lib_name, const char *sym_name,
                         uint32_t sym_class, ch_buf *out);

/* ---- adding exports to a fragment with code (D11E4's QuickTimeLib front; 2026-12-23) ----
 * The fragment must have one plain code section, one pattern-initialized data section and one loader
 * section, and a data-section relocation block that ends the relocation instructions. Both helpers
 * first check that re-laying the container unchanged reproduces it byte for byte (sections in their
 * file order, each at a 16-byte-aligned offset) and die if it does not. Section contents, existing
 * imports, relocations and exports stay as they are; the export hash table keeps its power and its
 * slots are regrouped (a new export goes last in its chain). Names must be ASCII and not exported.
 *
 * ch_pef_add_export_aliases: export n symbols that the fragment already imports from import_lib under
 * other names (section -3 re-exports of the existing import; no new imports).
 *
 * ch_pef_add_local_function: append code (a multiple of 4 bytes, position independent, no TOC use) to
 * the code section, one transition vector for it to the data section with its two relocations
 * (RelocSetPosition, RelocSmBySection code, RelocSmBySection data), and export that one vector under
 * all n_names names. */
typedef struct {
    const char *name;        /* the new export name */
    const char *import_name; /* the imported symbol it stands for */
} ch_pef_alias;
void ch_pef_add_export_aliases(const uint8_t *pef, size_t len, const char *import_lib,
                               const ch_pef_alias *aliases, size_t n, ch_buf *out);
void ch_pef_add_local_function(const uint8_t *pef, size_t len, const uint8_t *code, size_t code_len,
                               const char *const *names, size_t n_names, ch_buf *out);

#ifdef __cplusplus
}
#endif
#endif
