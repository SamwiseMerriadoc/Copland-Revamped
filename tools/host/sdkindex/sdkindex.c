/*
 * sdkindex.c -- the export index of the developer kit (C99, ADR-0009).
 *
 * Lists what every PowerPC code fragment of a disk image, or of single MacBinary files, imports and
 * exports, and makes a call list ("kit") from two such listings. The listings hold the names found in
 * the files read; they stay on the local computer unless those names are the project's own.
 *
 *   sdkindex image IMG [--out FILE] [--imports FILE]
 *       every file of the image's HFS volume (read only): the 'pwpc' members of its 'cfrg' 0 that lie
 *       in the data fork, or, without a 'cfrg', a data fork that starts with a PEF container.
 *   sdkindex files FILE.bin... [--out FILE] [--imports FILE]
 *       the same for MacBinary files.
 *   sdkindex kit --index INDEX --list LIST [--list LIST]... --out KIT [--missing FILE]
 *                [--require LIST]... [--replace OLD=NEW]...
 *       the calls of LIST (an index of link libraries) that INDEX also holds, under the same library
 *       and name; type from INDEX. Calls of LIST that INDEX lacks are counted and may be written out.
 *       A --require list is one more list whose every call INDEX must hold (the project's own
 *       additions). --replace lists the calls of library OLD under library NEW instead, where NEW
 *       exports the same name, and leaves the others out.
 *   sdkindex mark --index INDEX --list NAME=LIST... --out FILE
 *       the index with one field more: the names of the lists that hold the same library and name,
 *       joined with ',', or '-' when none does. Lists with the same NAME count as one.
 *   sdkindex needs --imports FILE --library NAME --out FILE
 *       every library that cannot be loaded without library NAME (NAME itself, and each whose imports,
 *       directly or through others, reach it), from a file that --imports wrote. Weak imports count:
 *       a weakly imported library that is present is loaded all the same. An empty file is refused.
 *
 * Needs line:  library TAB the shortest way to NAME, as "library > ... > NAME"
 * Index line:  library TAB name TAB function|data TAB usage TAB file
 * Import line: file TAB fragment TAB library TAB name TAB function|data TAB strong|weak
 * Kit line:    library TAB name TAB function|data
 * Mark line:   library TAB name TAB function|data TAB usage TAB file TAB kinds
 * usage is the 'cfrg' member's (0 import library, 1 application, 2 drop-in, 3 stub, 4 weak stub),
 * or '-' for a file without 'cfrg'. Bytes outside printable ASCII are written as \xNN.
 */
#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"
#include "coplandhost/pef.h"
#include "coplandhost/rsrc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(void)
{
    fprintf(stderr, "usage: sdkindex image IMG [--out FILE] [--imports FILE]\n"
                    "       sdkindex files FILE.bin... [--out FILE] [--imports FILE]\n"
                    "       sdkindex kit --index INDEX --list LIST... --out KIT [--missing FILE]\n"
                    "                    [--require LIST]... [--replace OLD=NEW]...\n"
                    "       sdkindex mark --index INDEX --list NAME=LIST... --out FILE\n"
                    "       sdkindex needs --imports FILE --library NAME --out FILE\n");
    exit(2);
}

/* ---------- lines of text, sorted and unique ---------- */

typedef struct {
    char **v;
    size_t n, cap;
} lines;

static void lines_add(lines *l, const char *s)
{
    if (l->n == l->cap) {
        l->cap = l->cap ? l->cap * 2 : 1024;
        l->v = (char **)ch_xrealloc(l->v, l->cap * sizeof *l->v);
    }
    l->v[l->n++] = ch_xstrdup(s);
}

static int cmp_line(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static void lines_sort(lines *l)
{
    size_t out = 0;
    if (l->n)
        qsort(l->v, l->n, sizeof *l->v, cmp_line);
    for (size_t i = 0; i < l->n; i++) {
        if (out && strcmp(l->v[out - 1], l->v[i]) == 0)
            free(l->v[i]);
        else
            l->v[out++] = l->v[i];
    }
    l->n = out;
}

static void lines_free(lines *l)
{
    for (size_t i = 0; i < l->n; i++)
        free(l->v[i]);
    free(l->v);
    memset(l, 0, sizeof *l);
}

static void lines_write(const lines *l, const char *path)
{
    ch_buf b;
    ch_buf_init(&b);
    for (size_t i = 0; i < l->n; i++) {
        ch_buf_put(&b, l->v[i], strlen(l->v[i]));
        ch_buf_u8(&b, '\n');
    }
    if (ch_write_file(path, b.p ? (const void *)b.p : "", b.len) != 0)
        ch_die("cannot write %s", path);
    ch_buf_free(&b);
}

/* ---------- reading fragments ---------- */

typedef struct {
    lines exports, imports;
    unsigned long files, fragments, unread;
} scan;

/* Append s to out as one text field: printable ASCII as it is, every other byte as \xNN. */
static void put_field(ch_buf *out, const char *s)
{
    static const char hex[] = "0123456789ABCDEF";
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c >= 0x20 && c < 0x7F && c != '\\') {
            ch_buf_u8(out, c);
        } else {
            ch_buf_put(out, "\\x", 2);
            ch_buf_u8(out, (uint8_t)hex[c >> 4]);
            ch_buf_u8(out, (uint8_t)hex[c & 15]);
        }
    }
}

static void add_record(lines *l, const char *const *fields, size_t n)
{
    ch_buf b;
    ch_buf_init(&b);
    for (size_t i = 0; i < n; i++) {
        if (i)
            ch_buf_u8(&b, '\t');
        put_field(&b, fields[i]);
    }
    ch_buf_u8(&b, 0);
    lines_add(l, (const char *)b.p);
    ch_buf_free(&b);
}

/* PEF symbol classes: 0 code, 1 data, 2 transition vector, 3 TOC, 4 glue. */
static const char *kind_of(uint8_t cls)
{
    return (cls == 1 || cls == 3) ? "data" : "function";
}

static void add_fragment(scan *s, const char *file, const char *name, const char *use, const uint8_t *pef, size_t len)
{
    ch_pef_linkage lk;
    char err[200];
    if (ch_pef_linkage_read(pef, len, &lk, err, sizeof err) != 0) {
        fprintf(stderr, "sdkindex: not read: %s (%s): %s\n", file, name, err);
        s->unread++;
        return;
    }
    s->fragments++;
    for (uint32_t i = 0; i < lk.n_exps; i++) {
        const char *f[5];
        f[0] = name;
        f[1] = lk.exps[i].name;
        f[2] = kind_of(lk.exps[i].cls);
        f[3] = use;
        f[4] = file;
        add_record(&s->exports, f, 5);
    }
    for (uint32_t l = 0; l < lk.n_libs; l++) {
        const ch_pef_implib *L = &lk.libs[l];
        for (uint32_t k = L->first; k < L->first + L->count && k < lk.n_imps; k++) {
            const char *f[6];
            f[0] = file;
            f[1] = name;
            f[2] = L->name;
            f[3] = lk.imps[k].name;
            f[4] = kind_of(lk.imps[k].cls);
            f[5] = (L->weak || lk.imps[k].weak) ? "weak" : "strong";
            add_record(&s->imports, f, 6);
        }
    }
    ch_pef_linkage_free(&lk);
}

static int is_pef(const uint8_t *p, size_t n)
{
    return n >= 40 && memcmp(p, "Joy!peffpwpc", 12) == 0;
}

/* One file's two forks. name is the file's own name, used for a fragment without 'cfrg'. */
static void add_file(scan *s, const char *file, const char *name, const uint8_t *data, size_t dlen,
                     const uint8_t *rsrc, size_t rlen)
{
    ch_cfrg_member *mem = NULL;
    size_t n = 0;
    s->files++;
    int got = rlen ? ch_cfrg_read(rsrc, rlen, &mem, &n) : 0;
    if (got == 1) {
        for (size_t i = 0; i < n; i++) {
            const ch_cfrg_member *m = &mem[i];
            char use[8];
            if (memcmp(m->arch, "pwpc", 4) != 0)
                continue;
            if (m->where != 1 || m->offset > dlen || (m->length && (uint64_t)m->offset + m->length > dlen)) {
                fprintf(stderr, "sdkindex: not read: %s (%s): member outside the data fork\n", file,
                        (const char *)m->name);
                s->unread++;
                continue;
            }
            snprintf(use, sizeof use, "%u", (unsigned)m->usage);
            add_fragment(s, file, (const char *)m->name, use, data + m->offset,
                         m->length ? m->length : dlen - m->offset);
        }
    } else if (is_pef(data, dlen)) {
        add_fragment(s, file, name, "-", data, dlen);
    }
    free(mem);
}

/* 1 when the three extents of the catalog record hold the whole fork. */
static int covered(const ch_hfs *v, const uint16_t exts[6], uint32_t len)
{
    uint64_t have = ((uint64_t)exts[1] + exts[3] + exts[5]) * v->dr_al_blk_siz;
    return len <= have;
}

static void scan_image(scan *s, const char *image)
{
    ch_hfs v;
    ch_hfs_file *files = NULL;
    ch_hfs_open(image, &v);
    size_t n = ch_hfs_catalog(&v, &files);
    for (size_t i = 0; i < n; i++) {
        const ch_hfs_file *f = &files[i];
        ch_buf data, rsrc;
        if (!covered(&v, f->d_exts, f->d_lg_len) || !covered(&v, f->r_exts, f->r_lg_len)) {
            fprintf(stderr, "sdkindex: not read: %s: fork continues in the extents overflow file\n", f->path);
            s->unread++;
            continue;
        }
        ch_hfs_read_fork(&v, f->d_exts, f->d_lg_len, &data);
        ch_hfs_read_fork(&v, f->r_exts, f->r_lg_len, &rsrc);
        add_file(s, f->path, f->name, data.p, data.len, rsrc.p, rsrc.len);
        ch_buf_free(&data);
        ch_buf_free(&rsrc);
    }
    ch_hfs_free_catalog(files, n);
    ch_hfs_close(&v);
}

static void scan_macbinary(scan *s, const char *path)
{
    ch_buf b;
    if (ch_read_file(path, &b) != 0)
        ch_die("cannot read %s", path);
    if (b.len < 128 || b.p[0] != 0 || b.p[1] < 1 || b.p[1] > 63 || b.p[74] != 0)
        ch_die("%s is not a MacBinary file", path);
    uint64_t dlen = ch_rd32(b.p + 83), rlen = ch_rd32(b.p + 87);
    uint64_t roff = 128 + ((dlen + 127) & ~(uint64_t)127);
    if (128 + dlen > b.len || (rlen && roff + rlen > b.len))
        ch_die("%s: MacBinary forks run past the end of the file", path);
    char name[64];
    memcpy(name, b.p + 2, b.p[1]);
    name[b.p[1]] = '\0';
    add_file(s, ch_basename(path), name, b.p + 128, (size_t)dlen, rlen ? b.p + roff : NULL, (size_t)rlen);
    ch_buf_free(&b);
}

/* ---------- kit lists ---------- */

/* Read a text file into lines (empty lines and lines starting with '#' left out). */
static void read_lines(const char *path, lines *out)
{
    ch_buf b;
    if (ch_read_file(path, &b) != 0)
        ch_die("cannot read %s", path);
    ch_buf_u8(&b, 0);
    char *p = (char *)b.p;
    while (*p) {
        char *e = p + strcspn(p, "\r\n");
        char c = *e;
        *e = '\0';
        if (*p && *p != '#')
            lines_add(out, p);
        p = c ? e + 1 : e;
    }
    ch_buf_free(&b);
}

/* Cut "library TAB name TAB type[...]" after the name; returns the type field (cut too) or NULL. */
static char *split_key(char *line)
{
    char *t = strchr(line, '\t');
    t = t ? strchr(t + 1, '\t') : NULL;
    if (!t)
        return NULL;
    *t++ = '\0';
    t[strcspn(t, "\t")] = '\0';
    return t;
}

/* Reduce index lines to "library TAB name\0type", sorted by key. */
static void keyed(const char *path, lines *out, char ***types)
{
    read_lines(path, out);
    if (out->n)
        qsort(out->v, out->n, sizeof *out->v, cmp_line);
    *types = (char **)ch_xmalloc_array(out->n ? out->n : 1, sizeof **types);
    for (size_t i = 0; i < out->n; i++) {
        (*types)[i] = split_key(out->v[i]);
        if (!(*types)[i])
            ch_die("%s: line without three fields: %s", path, out->v[i]);
    }
}

/* "OLD TAB name" becomes "NEW TAB name" for a --replace OLD=NEW pair; otherwise the key itself. */
static const char *replaced(const char *key, const char *const *pairs, int n_pairs, ch_buf *room)
{
    for (int i = 0; i < n_pairs; i++) {
        size_t old = strcspn(pairs[i], "=");
        if (strncmp(key, pairs[i], old) == 0 && key[old] == '\t') {
            room->len = 0;
            ch_buf_put(room, pairs[i] + old + 1, strlen(pairs[i] + old + 1));
            ch_buf_put(room, key + old, strlen(key + old) + 1);
            return (const char *)room->p;
        }
    }
    return key;
}

static int cmd_kit(int argc, char **argv)
{
    const char *index = NULL, *out = NULL, *missing = NULL;
    const char *lists[32], *required[8], *pairs[8];
    int n_lists = 0, n_required = 0, n_pairs = 0;
    for (int i = 0; i < argc; i++) {
        if (i + 1 >= argc)
            usage();
        if (strcmp(argv[i], "--index") == 0)
            index = argv[++i];
        else if (strcmp(argv[i], "--list") == 0 && n_lists < 32)
            lists[n_lists++] = argv[++i];
        else if (strcmp(argv[i], "--require") == 0 && n_required < 8)
            required[n_required++] = argv[++i];
        else if (strcmp(argv[i], "--replace") == 0 && n_pairs < 8 && strchr(argv[i + 1], '='))
            pairs[n_pairs++] = argv[++i];
        else if (strcmp(argv[i], "--out") == 0)
            out = argv[++i];
        else if (strcmp(argv[i], "--missing") == 0)
            missing = argv[++i];
        else
            usage();
    }
    if (!index || !out || !n_lists)
        usage();
    lines have = {0, 0, 0}, kit = {0, 0, 0}, gone = {0, 0, 0}, seen = {0, 0, 0};
    char **types;
    keyed(index, &have, &types);
    for (int k = 0; k < n_lists; k++)
        read_lines(lists[k], &seen);
    for (int k = 0; k < n_required; k++) {
        lines must = {0, 0, 0};
        read_lines(required[k], &must);
        for (size_t i = 0; i < must.n; i++) {
            lines_add(&seen, must.v[i]);
            if (!split_key(must.v[i]))
                ch_die("%s: line without three fields: %s", required[k], must.v[i]);
            if (!have.n || !bsearch(&must.v[i], have.v, have.n, sizeof *have.v, cmp_line))
                ch_die("%s: the index does not hold %s", required[k], must.v[i]);
        }
        lines_free(&must);
    }
    for (size_t i = 0; i < seen.n; i++)
        if (!split_key(seen.v[i]))
            ch_die("line without three fields: %s", seen.v[i]);
    lines_sort(&seen);
    ch_buf room;
    ch_buf_init(&room);
    for (size_t i = 0; i < seen.n; i++) {
        char *key = (char *)replaced(seen.v[i], pairs, n_pairs, &room);
        char **hit = have.n ? (char **)bsearch(&key, have.v, have.n, sizeof *have.v, cmp_line) : NULL;
        ch_buf b;
        ch_buf_init(&b);
        ch_buf_put(&b, key, strlen(key));
        if (hit) {
            const char *t = types[hit - have.v];
            ch_buf_u8(&b, '\t');
            ch_buf_put(&b, t, strlen(t));
        }
        ch_buf_u8(&b, 0);
        lines_add(hit ? &kit : &gone, (const char *)b.p);
        ch_buf_free(&b);
    }
    ch_buf_free(&room);
    lines_sort(&kit); /* a replaced call may now stand twice */
    lines_sort(&gone);
    lines_write(&kit, out);
    if (missing)
        lines_write(&gone, missing);
    printf("sdkindex: %lu calls listed, %lu in the index, %lu not\n", (unsigned long)seen.n, (unsigned long)kit.n,
           (unsigned long)gone.n);
    free(types);
    lines_free(&have);
    lines_free(&kit);
    lines_free(&gone);
    lines_free(&seen);
    return 0;
}

static int cmd_mark(int argc, char **argv)
{
    const char *index = NULL, *out = NULL;
    const char *names[32];
    size_t name_len[32];
    lines held[32];
    int n_lists = 0;
    memset(held, 0, sizeof held);
    for (int i = 0; i < argc; i++) {
        if (i + 1 >= argc)
            usage();
        if (strcmp(argv[i], "--index") == 0) {
            index = argv[++i];
        } else if (strcmp(argv[i], "--out") == 0) {
            out = argv[++i];
        } else if (strcmp(argv[i], "--list") == 0) {
            const char *a = argv[++i], *eq = strchr(a, '=');
            if (!eq || eq == a || !eq[1])
                usage();
            int k = 0;
            while (k < n_lists && !(name_len[k] == (size_t)(eq - a) && memcmp(names[k], a, name_len[k]) == 0))
                k++;
            if (k == n_lists) {
                if (n_lists == 32)
                    ch_die("more than 32 list names");
                names[k] = a;
                name_len[k] = (size_t)(eq - a);
                n_lists++;
            }
            read_lines(eq + 1, &held[k]);
        } else {
            usage();
        }
    }
    if (!index || !out || !n_lists)
        usage();
    for (int k = 0; k < n_lists; k++) {
        for (size_t i = 0; i < held[k].n; i++)
            if (!split_key(held[k].v[i]))
                ch_die("line without three fields: %s", held[k].v[i]);
        lines_sort(&held[k]);
    }
    lines all = {0, 0, 0}, marked = {0, 0, 0};
    read_lines(index, &all);
    for (size_t i = 0; i < all.n; i++) {
        ch_buf b;
        ch_buf_init(&b);
        ch_buf_put(&b, all.v[i], strlen(all.v[i]));
        ch_buf_u8(&b, '\t');
        if (!split_key(all.v[i])) /* all.v[i] is now "library TAB name" */
            ch_die("%s: line without three fields: %s", index, all.v[i]);
        int found = 0;
        for (int k = 0; k < n_lists; k++) {
            if (!held[k].n || !bsearch(&all.v[i], held[k].v, held[k].n, sizeof *held[k].v, cmp_line))
                continue;
            if (found++)
                ch_buf_u8(&b, ',');
            ch_buf_put(&b, names[k], name_len[k]);
        }
        if (!found)
            ch_buf_u8(&b, '-');
        ch_buf_u8(&b, 0);
        lines_add(&marked, (const char *)b.p);
        ch_buf_free(&b);
    }
    lines_write(&marked, out);
    printf("sdkindex: %lu lines marked from %d lists\n", (unsigned long)marked.n, n_lists);
    lines_free(&all);
    lines_free(&marked);
    for (int k = 0; k < n_lists; k++)
        lines_free(&held[k]);
    return 0;
}

/* ---------- what a library cannot be loaded without ---------- */

typedef struct {
    const char *from, *to; /* fragment "from" imports library "to" */
} edge;

typedef struct {
    const char *name, *next; /* "next" is one step nearer the wanted library */
} way;

static const way *way_of(const way *w, size_t n, const char *name)
{
    for (size_t i = 0; i < n; i++)
        if (strcmp(w[i].name, name) == 0)
            return &w[i];
    return NULL;
}

static int cmd_needs(int argc, char **argv)
{
    const char *imports = NULL, *library = NULL, *out = NULL;
    for (int i = 0; i < argc; i += 2) {
        if (i + 1 >= argc)
            usage();
        if (strcmp(argv[i], "--imports") == 0)
            imports = argv[i + 1];
        else if (strcmp(argv[i], "--library") == 0)
            library = argv[i + 1];
        else if (strcmp(argv[i], "--out") == 0)
            out = argv[i + 1];
        else
            usage();
    }
    if (!imports || !library || !out)
        usage();
    lines in = {0, 0, 0}, pairs = {0, 0, 0}, result = {0, 0, 0};
    read_lines(imports, &in);
    if (!in.n)
        ch_die("%s: no import lines (make it with sdkindex image ... --imports)", imports);
    for (size_t i = 0; i < in.n; i++) {
        char *field[6];
        char *p = in.v[i];
        for (int k = 0; k < 6; k++) {
            field[k] = p;
            p += strcspn(p, "\t");
            if (k < 5) {
                if (!*p)
                    ch_die("%s: a line without six fields: %s", imports, in.v[i]);
                *p++ = '\0';
            }
        }
        ch_buf b;
        ch_buf_init(&b);
        ch_buf_put(&b, field[1], strlen(field[1]));
        ch_buf_u8(&b, '\t');
        ch_buf_put(&b, field[2], strlen(field[2]) + 1);
        lines_add(&pairs, (const char *)b.p);
        ch_buf_free(&b);
    }
    lines_sort(&pairs);
    edge *e = (edge *)ch_xmalloc_array(pairs.n ? pairs.n : 1, sizeof *e);
    way *w = (way *)ch_xmalloc_array(pairs.n + 1, sizeof *w);
    for (size_t i = 0; i < pairs.n; i++) {
        char *tab = strchr(pairs.v[i], '\t');
        *tab = '\0';
        e[i].from = pairs.v[i];
        e[i].to = tab + 1;
    }
    size_t n = 1;
    w[0].name = library;
    w[0].next = NULL;
    /* breadth first from the wanted library, so that each way found is a shortest one */
    for (size_t done = 0; done < n; done++)
        for (size_t i = 0; i < pairs.n; i++)
            if (strcmp(e[i].to, w[done].name) == 0 && !way_of(w, n, e[i].from)) {
                w[n].name = e[i].from;
                w[n].next = w[done].name;
                n++;
            }
    for (size_t i = 0; i < n; i++) {
        ch_buf b;
        ch_buf_init(&b);
        ch_buf_put(&b, w[i].name, strlen(w[i].name));
        ch_buf_u8(&b, '\t');
        for (const way *s = &w[i]; s; s = s->next ? way_of(w, n, s->next) : NULL) {
            if (s != &w[i])
                ch_buf_put(&b, " > ", 3);
            ch_buf_put(&b, s->name, strlen(s->name));
        }
        ch_buf_u8(&b, 0);
        lines_add(&result, (const char *)b.p);
        ch_buf_free(&b);
    }
    lines_sort(&result);
    lines_write(&result, out);
    printf("sdkindex: %lu libraries cannot be loaded without %s\n", (unsigned long)result.n, library);
    free(e);
    free(w);
    lines_free(&in);
    lines_free(&pairs);
    lines_free(&result);
    return 0;
}

int main(int argc, char **argv)
{
    ch_set_progname("sdkindex");
    if (argc < 3)
        usage();
    if (strcmp(argv[1], "kit") == 0)
        return cmd_kit(argc - 2, argv + 2);
    if (strcmp(argv[1], "mark") == 0)
        return cmd_mark(argc - 2, argv + 2);
    if (strcmp(argv[1], "needs") == 0)
        return cmd_needs(argc - 2, argv + 2);
    int image = strcmp(argv[1], "image") == 0;
    if (!image && strcmp(argv[1], "files") != 0)
        usage();
    const char *out = NULL, *imports = NULL;
    int n_in = 0;
    scan s;
    memset(&s, 0, sizeof s);
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--out") == 0 && i + 1 < argc)
            out = argv[++i];
        else if (strcmp(argv[i], "--imports") == 0 && i + 1 < argc)
            imports = argv[++i];
        else if (argv[i][0] == '-')
            usage();
        else
            argv[2 + n_in++] = argv[i];
    }
    if (n_in < 1 || (image && n_in != 1))
        usage();
    for (int i = 0; i < n_in; i++) {
        if (image)
            scan_image(&s, argv[2 + i]);
        else
            scan_macbinary(&s, argv[2 + i]);
    }
    lines_sort(&s.exports);
    lines_sort(&s.imports);
    if (out)
        lines_write(&s.exports, out);
    if (imports)
        lines_write(&s.imports, imports);
    printf("sdkindex: %lu files, %lu fragments, %lu exports, %lu imports, %lu not read\n", s.files, s.fragments,
           (unsigned long)s.exports.n, (unsigned long)s.imports.n, s.unread);
    lines_free(&s.exports);
    lines_free(&s.imports);
    return 0;
}
