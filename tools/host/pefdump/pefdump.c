/*
 * pefdump.c — list the imports and exports of an Apple PEF (Joy!peff/pwpc) code fragment; C99 port
 * of tools/binary-analysis/pef_dump.py (ADR-0009 Phase 2). Same text and --json output.
 *
 * usage: pefdump FILE [--json]
 *        pefdump --image IMG --path 'System Libraries:Kernel' [--json]   read a data fork from an HFS image
 *        pefdump FILE --section-image N --out OUT   write section N's in-memory image (pidata expanded)
 *        pefdump FILE --import-slots                list the words the loader fills with imports
 *
 * The last two expose pef_dump.py's section_image() and import_slots() library functions (used by
 * the golden patcher's tests) on the command line; pef_dump.py has no CLI for them. --image reads
 * the fragment's data fork through libcoplandhost's read-only HFS layer (inline extents only, as the
 * Python). Never writes to the image.
 */
#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"
#include "coplandhost/pef.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const SYM_CLASS[5] = {"code", "data", "tvect", "toc", "glue"};

typedef struct {
    char *name;
    char cls[12];
    int16_t section;
    uint32_t value;
    size_t order;
} export_t;

typedef struct {
    char *name;
    uint32_t first, count;
    int weak;
} lib_t;

static void usage(void)
{
    fprintf(stderr, "usage: pefdump (FILE | --image IMG --path HFS:PATH) [--json | --section-image N --out OUT | "
                    "--import-slots]\n");
    exit(2);
}

static void class_name(unsigned c, char out[12])
{
    if (c < 5)
        snprintf(out, 12, "%s", SYM_CLASS[c]);
    else
        snprintf(out, 12, "%u", c);
}

/* Python json.dumps string (ensure_ascii=True) */
static void json_str(const char *s)
{
    putchar('"');
    const unsigned char *u = (const unsigned char *)s;
    while (*u) {
        unsigned c = *u++;
        if (c >= 0x80) { /* decode UTF-8 (our own MacRoman decoder output: at most 3 bytes) */
            if ((c & 0xE0) == 0xC0) {
                c = ((c & 0x1Fu) << 6) | (*u++ & 0x3Fu);
            } else {
                c = ((c & 0x0Fu) << 12) | ((u[0] & 0x3Fu) << 6) | (u[1] & 0x3Fu);
                u += 2;
            }
            printf("\\u%04x", c);
            continue;
        }
        switch (c) {
        case '"': fputs("\\\"", stdout); break;
        case '\\': fputs("\\\\", stdout); break;
        case '\n': fputs("\\n", stdout); break;
        case '\r': fputs("\\r", stdout); break;
        case '\t': fputs("\\t", stdout); break;
        case '\b': fputs("\\b", stdout); break;
        case '\f': fputs("\\f", stdout); break;
        default:
            if (c < 0x20)
                printf("\\u%04x", c);
            else
                putchar((int)c);
        }
    }
    putchar('"');
}

static int cmp_export(const void *a, const void *b)
{
    const export_t *x = (const export_t *)a, *y = (const export_t *)b;
    int r = strcmp(x->name, y->name); /* UTF-8 byte order = code point order, as Python sorts str */
    if (r)
        return r;
    return x->order < y->order ? -1 : x->order > y->order; /* stable */
}

static void indent(int n)
{
    putchar('\n');
    for (int i = 0; i < n; i++)
        putchar(' ');
}

int main(int argc, char **argv)
{
    ch_set_progname("pefdump");
    const char *file = NULL, *out = NULL, *image = NULL, *hpath = NULL;
    int json = 0, slots = 0;
    long sec_image = -1;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "--json") == 0)
            json = 1;
        else if (strcmp(a, "--import-slots") == 0)
            slots = 1;
        else if (strcmp(a, "--section-image") == 0 && i + 1 < argc)
            sec_image = strtol(argv[++i], NULL, 10);
        else if (strcmp(a, "--out") == 0 && i + 1 < argc)
            out = argv[++i];
        else if (strcmp(a, "--image") == 0 && i + 1 < argc)
            image = argv[++i];
        else if (strcmp(a, "--path") == 0 && i + 1 < argc)
            hpath = argv[++i];
        else if (a[0] == '-' && a[1])
            usage();
        else if (!file)
            file = a;
        else
            usage();
    }
    if ((!file && !image) || (image && (file || !hpath)) || (sec_image >= 0) != (out != NULL))
        usage();
    ch_buf data;
    if (image) {
        ch_hfs v;
        ch_hfs_open(image, &v);
        ch_hfs_file *files;
        size_t n = ch_hfs_catalog(&v, &files);
        while (*hpath == ':')
            hpath++;
        char *suffix = (char *)ch_xmalloc(strlen(hpath) + 2);
        suffix[0] = ':';
        strcpy(suffix + 1, hpath);
        const ch_hfs_file *f = ch_hfs_find(files, n, suffix);
        ch_hfs_read_fork(&v, f->d_exts, f->d_lg_len, &data);
        free(suffix);
        ch_hfs_free_catalog(files, n);
        ch_hfs_close(&v);
    } else if (ch_read_file(file, &data) != 0) {
        ch_die("cannot read %s", file);
    }
    ch_pef p;
    ch_pef_open(data.p, data.len, 0, &p);

    if (sec_image >= 0) {
        ch_buf img;
        ch_pef_section_image(&p, (unsigned)sec_image, &img);
        if (ch_write_file(out, img.p, img.len) != 0)
            ch_die("cannot write %s", out);
        printf("section %ld: %lu bytes -> %s\n", sec_image, (unsigned long)img.len, out);
        return 0;
    }

    /* imports */
    char **imp = (char **)ch_xmalloc_array(p.n_imps, sizeof *imp);
    size_t imp_base = p.lo + 56 + (size_t)p.n_libs * 24;
    for (uint32_t i = 0; i < p.n_imps; i++)
        imp[i] = ch_pef_cstr(&p, ch_pef_u32(&p, imp_base + 4 * (size_t)i) & 0xFFFFFFu);

    if (slots) {
        ch_pef_slot *s;
        size_t n = ch_pef_import_slots(&p, &s);
        for (size_t k = 0; k < n; k++)
            printf("slot sec%u 0x%08x %s\n", (unsigned)s[k].sec, (unsigned)s[k].pos, imp[s[k].imp]);
        printf("# %lu import slots\n", (unsigned long)n);
        return 0;
    }

    lib_t *lib = (lib_t *)ch_xmalloc_array(p.n_libs, sizeof *lib);
    for (uint32_t i = 0; i < p.n_libs; i++) {
        size_t e = p.lo + 56 + (size_t)i * 24;
        lib[i].name = ch_pef_cstr(&p, ch_pef_u32(&p, e));
        lib[i].count = ch_pef_u32(&p, e + 12);
        lib[i].first = ch_pef_u32(&p, e + 16);
        lib[i].weak = (ch_pef_u32(&p, e + 20) >> 24) & 0x40;
    }

    /* exports */
    size_t key_base = p.lo + p.hash_off + ((size_t)1 << p.hash_pow) * 4, sym_base = key_base + (size_t)p.n_exp * 4;
    export_t *ex = (export_t *)ch_xmalloc_array(p.n_exp, sizeof *ex);
    for (uint32_t i = 0; i < p.n_exp; i++) {
        uint32_t key = ch_pef_u32(&p, key_base + 4 * (size_t)i);
        size_t sp = sym_base + 10 * (size_t)i;
        uint32_t ca = ch_pef_u32(&p, sp);
        size_t noff = p.lo + p.str_off + (ca & 0xFFFFFFu), nlen = key >> 16;
        if (noff > data.len)
            noff = data.len;
        if (nlen > data.len - noff) /* Python slices clamp */
            nlen = data.len - noff;
        ex[i].name = ch_macroman_to_utf8(data.p + noff, nlen);
        class_name((ca >> 24) & 0xFu, ex[i].cls);
        ex[i].value = ch_pef_u32(&p, sp + 4);
        ex[i].section = (int16_t)ch_pef_u16(&p, sp + 8);
        ex[i].order = i;
    }
    qsort(ex, p.n_exp, sizeof *ex, cmp_export);

    static const char *const ekind[3] = {"main", "init", "term"};
    if (json) {
        printf("{");
        indent(1);
        printf("\"sections\": %u,", p.nsec);
        indent(1);
        printf("\"libraries\": [");
        for (uint32_t i = 0; i < p.n_libs; i++) {
            indent(2);
            printf("{");
            indent(3);
            printf("\"name\": ");
            json_str(lib[i].name);
            printf(",");
            indent(3);
            printf("\"first\": %u,", (unsigned)lib[i].first);
            indent(3);
            printf("\"count\": %u,", (unsigned)lib[i].count);
            indent(3);
            printf("\"weak\": %s,", lib[i].weak ? "true" : "false");
            indent(3);
            printf("\"symbols\": [");
            int any = 0;
            for (uint32_t k = lib[i].first; k < lib[i].first + lib[i].count && k < p.n_imps; k++) {
                if (any)
                    printf(",");
                indent(4);
                json_str(imp[k]);
                any = 1;
            }
            if (any)
                indent(3);
            printf("]");
            indent(2);
            printf("}%s", i + 1 < p.n_libs ? "," : "");
        }
        if (p.n_libs)
            indent(1);
        printf("],");
        indent(1);
        printf("\"exports\": [");
        for (uint32_t i = 0; i < p.n_exp; i++) {
            indent(2);
            printf("{");
            indent(3);
            printf("\"name\": ");
            json_str(ex[i].name);
            printf(",");
            indent(3);
            printf("\"class\": ");
            json_str(ex[i].cls);
            printf(",");
            indent(3);
            printf("\"section\": %d,", (int)ex[i].section);
            indent(3);
            printf("\"value\": %u", (unsigned)ex[i].value);
            indent(2);
            printf("}%s", i + 1 < p.n_exp ? "," : "");
        }
        if (p.n_exp)
            indent(1);
        printf("],");
        indent(1);
        printf("\"entry_points\": {");
        int any = 0;
        for (int k = 0; k < 3; k++) {
            if (p.entry_sec[k] < 0)
                continue;
            if (any)
                printf(",");
            indent(2);
            printf("\"%s\": [", ekind[k]);
            indent(3);
            printf("%d,", (int)p.entry_sec[k]);
            indent(3);
            printf("%u", (unsigned)p.entry_off[k]);
            indent(2);
            printf("]");
            any = 1;
        }
        if (any)
            indent(1);
        printf("}");
        indent(0);
        printf("}\n");
        /* indent(0) printed the newline before the closing brace */
        return 0;
    }

    unsigned long total_imports = 0;
    for (uint32_t i = 0; i < p.n_libs; i++) {
        printf("import %s%s: ", lib[i].name, lib[i].weak ? " (weak)" : "");
        int any = 0;
        for (uint32_t k = lib[i].first; k < lib[i].first + lib[i].count && k < p.n_imps; k++) {
            printf("%s%s", any ? ", " : "", imp[k]);
            any = 1;
        }
        printf("\n");
        total_imports += lib[i].count;
    }
    for (uint32_t i = 0; i < p.n_exp; i++)
        printf("export %-5s sec%-2d %s\n", ex[i].cls, (int)ex[i].section, ex[i].name);
    printf("# %u exports, %lu imports, entry {", (unsigned)p.n_exp, total_imports);
    int any = 0;
    for (int k = 0; k < 3; k++) {
        if (p.entry_sec[k] < 0)
            continue;
        printf("%s'%s': (%d, %u)", any ? ", " : "", ekind[k], (int)p.entry_sec[k], (unsigned)p.entry_off[k]);
        any = 1;
    }
    printf("}\n");
    return 0;
}
