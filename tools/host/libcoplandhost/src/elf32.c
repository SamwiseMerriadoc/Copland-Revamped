/* elf32.c — libcoplandhost big-endian ELF32 relocatable-object reader (ADR-0009). */
#include "coplandhost/elf32.h"
#include "coplandhost/buf.h"

#include <stdlib.h>
#include <string.h>

static char *dup_name(ch_elf *e, const uint8_t *tab, size_t tablen, uint32_t off, const char *what)
{
    if (off >= tablen)
        ch_die("ELF %s name offset %u outside its string table", what, (unsigned)off);
    const uint8_t *end = (const uint8_t *)memchr(tab + off, 0, tablen - off);
    if (!end)
        ch_die("ELF %s name at %u is not NUL-terminated", what, (unsigned)off);
    size_t n = (size_t)(end - (tab + off));
    char *s = (char *)ch_xmalloc(n + 1);
    memcpy(s, tab + off, n);
    s[n] = '\0';
    for (size_t k = 0; k < n; k++)    /* Python decodes as ASCII with errors="replace" */
        if ((unsigned char)s[k] >= 0x80)
            s[k] = '?';
    e->names = (char **)ch_xrealloc(e->names, (e->nnames + 1) * sizeof *e->names);
    e->names[e->nnames++] = s;
    return s;
}

void ch_elf_parse(const uint8_t *data, size_t len, ch_elf *e)
{
    memset(e, 0, sizeof *e);
    if (len < 52 || memcmp(data, "\x7f" "ELF", 4) != 0 || data[4] != 1 || data[5] != 2)
        ch_die("Expected 32-bit big-endian ELF");
    uint32_t shoff = ch_rd32(data + 32);
    uint16_t shentsize = ch_rd16(data + 46), shnum = ch_rd16(data + 48), shstrndx = ch_rd16(data + 50);
    if (shentsize < 40 || (uint64_t)shoff + (uint64_t)shnum * shentsize > len)
        ch_die("ELF section header table out of range");
    if (shstrndx >= shnum)
        ch_die("ELF e_shstrndx %u out of range", (unsigned)shstrndx);

    e->nsh = shnum;
    e->sh = (ch_shdr *)ch_xmalloc((size_t)shnum * sizeof *e->sh);
    size_t maxnobits = 0;
    for (int i = 0; i < shnum; i++) {
        const uint8_t *h = data + shoff + (size_t)i * shentsize;
        ch_shdr *s = &e->sh[i];
        s->idx = i;
        s->name_off = ch_rd32(h);
        s->type = ch_rd32(h + 4);
        s->flags = ch_rd32(h + 8);
        s->offset = ch_rd32(h + 16);
        s->size = ch_rd32(h + 20);
        s->link = ch_rd32(h + 24);
        s->info = ch_rd32(h + 28);
        s->align = ch_rd32(h + 32);
        s->entsize = ch_rd32(h + 36);
        if (s->type == CH_SHT_NOBITS) {
            if (s->size > maxnobits)
                maxnobits = s->size;
        } else if ((uint64_t)s->offset + s->size > len) {
            ch_die("ELF section %d data out of range", i);
        }
    }
    e->zeros = (uint8_t *)calloc(maxnobits ? maxnobits : 1, 1);
    if (!e->zeros)
        ch_die("out of memory");
    for (int i = 0; i < shnum; i++)
        e->sh[i].bytes = e->sh[i].type == CH_SHT_NOBITS ? e->zeros : data + e->sh[i].offset;
    const ch_shdr *shstr = &e->sh[shstrndx];
    for (int i = 0; i < shnum; i++)
        e->sh[i].name = dup_name(e, shstr->bytes, shstr->size, e->sh[i].name_off, "section");

    const ch_shdr *symtab = ch_elf_section(e, ".symtab");
    if (!symtab)
        ch_die("ELF has no .symtab");
    if (symtab->link >= (uint32_t)shnum)
        ch_die("ELF .symtab sh_link out of range");
    const ch_shdr *strtab = &e->sh[symtab->link];
    e->nsym = symtab->size / 16;
    e->sym = (ch_sym *)ch_xmalloc_array(e->nsym, sizeof *e->sym);
    for (size_t k = 0; k < e->nsym; k++) {
        const uint8_t *p = symtab->bytes + 16 * k;
        ch_sym *y = &e->sym[k];
        y->idx = k;
        y->name = dup_name(e, strtab->bytes, strtab->size, ch_rd32(p), "symbol");
        y->value = ch_rd32(p + 4);
        y->size = ch_rd32(p + 8);
        y->bind = (uint8_t)(p[12] >> 4);
        y->type = (uint8_t)(p[12] & 0xF);
        y->shndx = ch_rd16(p + 14);
    }

    size_t total = 0;
    for (int i = 0; i < shnum; i++)
        if (e->sh[i].type == CH_SHT_RELA)
            total += e->sh[i].size / 12;
    e->rela_store = (ch_rela *)ch_xmalloc_array(total, sizeof *e->rela_store);
    e->rel = (ch_relgroup *)ch_xmalloc((size_t)(shnum ? shnum : 1) * sizeof *e->rel);
    size_t used = 0;
    for (int i = 0; i < shnum; i++) {
        const ch_shdr *s = &e->sh[i];
        if (s->type != CH_SHT_RELA)
            continue;
        if (s->info >= (uint32_t)shnum)
            ch_die("ELF RELA section %s targets section %u (out of range)", s->name, (unsigned)s->info);
        const char *target = e->sh[s->info].name;
        ch_rela *r = e->rela_store + used;
        size_t n = s->size / 12;
        for (size_t k = 0; k < n; k++) {
            const uint8_t *p = s->bytes + 12 * k;
            uint32_t info = ch_rd32(p + 4);
            r[k].offset = ch_rd32(p);
            r[k].sym = info >> 8;
            r[k].type = (uint8_t)(info & 0xFF);
            r[k].addend = (int32_t)ch_rd32(p + 8);
            if (r[k].sym >= e->nsym)
                ch_die("ELF relocation in %s names symbol %u (out of range)", s->name, (unsigned)r[k].sym);
        }
        used += n;
        int g;
        for (g = 0; g < e->nrel; g++)
            if (strcmp(e->rel[g].target, target) == 0)
                break;
        if (g == e->nrel)
            e->nrel++;
        e->rel[g].target = target;
        e->rel[g].r = r;
        e->rel[g].n = n;
    }
}

void ch_elf_free(ch_elf *e)
{
    for (size_t k = 0; k < e->nnames; k++)
        free(e->names[k]);
    free(e->names);
    free(e->sh);
    free(e->sym);
    free(e->rel);
    free(e->rela_store);
    free(e->zeros);
    memset(e, 0, sizeof *e);
}

const ch_shdr *ch_elf_section(const ch_elf *e, const char *name)
{
    for (int i = e->nsh; i-- > 0;)
        if (strcmp(e->sh[i].name, name) == 0)
            return &e->sh[i];
    return NULL;
}

const ch_relgroup *ch_elf_relas(const ch_elf *e, const char *target)
{
    for (int g = 0; g < e->nrel; g++)
        if (strcmp(e->rel[g].target, target) == 0)
            return &e->rel[g];
    return NULL;
}
