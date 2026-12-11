/*
 * elf32.h — libcoplandhost: reader for big-endian 32-bit ELF relocatable objects (PowerPC .o),
 * as needed by elf2pef. Mirrors tools/binary-analysis/elf2pef.py parse_elf32_be().
 */
#ifndef COPLANDHOST_ELF32_H
#define COPLANDHOST_ELF32_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CH_SHT_RELA 4u
#define CH_SHT_NOBITS 8u
#define CH_SHF_ALLOC 0x2u
#define CH_STB_GLOBAL 1u
#define CH_STT_FUNC 2u

typedef struct {
    int idx;
    uint32_t name_off, type, flags, offset, size, link, info, align, entsize;
    const char *name;
    const uint8_t *bytes;   /* size bytes (zeros for SHT_NOBITS) */
} ch_shdr;

typedef struct {
    size_t idx;
    const char *name;
    uint32_t value, size;
    uint8_t bind, type;
    uint16_t shndx;
} ch_sym;

typedef struct {
    uint32_t offset, sym;
    uint8_t type;
    int32_t addend;
} ch_rela;

/* Relocations grouped by the name of the section they apply to. Python keeps a dict keyed by that
 * name: key order = first appearance, value = the last RELA section naming it. */
typedef struct {
    const char *target;
    const ch_rela *r;
    size_t n;
} ch_relgroup;

typedef struct {
    ch_shdr *sh;
    int nsh;
    ch_sym *sym;
    size_t nsym;
    ch_relgroup *rel;
    int nrel;
    /* owned storage */
    uint8_t *zeros;
    ch_rela *rela_store;
    char **names;
    size_t nnames;
} ch_elf;

/* Parse an ELF32 big-endian relocatable object. Dies (ch_die) on malformed input. */
void ch_elf_parse(const uint8_t *data, size_t len, ch_elf *out);
void ch_elf_free(ch_elf *e);

/* Section by name: the last one with that name (Python dict semantics), or NULL. */
const ch_shdr *ch_elf_section(const ch_elf *e, const char *name);
/* Relocation group for a target section name, or NULL. */
const ch_relgroup *ch_elf_relas(const ch_elf *e, const char *target);

#ifdef __cplusplus
}
#endif
#endif
