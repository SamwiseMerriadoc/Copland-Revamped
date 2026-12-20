/*
 * links.c — WS-L, link closure (WSS step 0c; ADR-0012; design §4.1; C99, ADR-0009).
 *
 * For each program in the corpus manifest, follow its PowerPC application fragment's imports the way the
 * Code Fragment Manager would and say, without booting, whether it loads:
 *   - a library is looked up by its fragment name ('cfrg' 0 member name), first among the fragments in
 *     the program's own folder (every file beside the main file, the main file included), then among the
 *     system's fragments: every file under ":Mac OS Folder:" of the golden image (--golden) or every
 *     MacBinary file in a host folder (--system, used by the asset-free test);
 *   - only members of architecture 'pwpc' whose usage is import library, stub library or weak stub
 *     library can be imported, and only data-fork members are read (others are counted as unreadable);
 *   - every library found is followed in turn (depth first, in import order), so a library the
 *     program brings with it is checked against the system too;
 *   - a required import is one that is neither a weak symbol nor in a weak library.
 * The first required library that is missing gives the loader's -2804 message ("Can't load X, from Y,
 * from Z", as D11E4 shows it); with every library present, the first required symbol missing gives -2807
 * ("Can't resolve S from L"). Libraries are prepared before symbols are resolved, and a library's own
 * symbols before its importer's.
 *
 * The prediction is compared with the manifest's expect field: a program expected to stop at the
 * loader must have a missing required import; one expected to run, to show an alert or to crash must
 * have none. A difference is a finding (exit 1). "unknown" rows are reported for information.
 * Version numbers (oldImpVersion / currentVersion against the 'cfrg' versions) are not checked.
 *
 * It also gives metric M3 (design §6): how many of the system fragments' exports the corpus imports.
 */
#include "corpus.h"

#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"
#include "coplandhost/pef.h"
#include "coplandhost/rsrc.h"
#include "coplandhost/sha256.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------- fragments ---------- */

typedef struct {
    char *name;      /* 'cfrg' member name, raw MacRoman */
    char *file;      /* where it lives, for messages: an HFS path or a host path */
    uint8_t usage;
    int readable;    /* the linkage below is valid */
    char *why;       /* when not readable */
    ch_pef_linkage lk;
    char **sorted;   /* export names, sorted by strcmp (point into lk) */
    uint8_t *used;   /* per sorted export: imported by a corpus program (M3) */
    unsigned mark;   /* DFS generation that last entered it */
} frag;

typedef struct {
    frag *v;
    size_t n, cap;
} fragset;

static int cmp_str(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static frag *frag_add(fragset *s, const ch_cfrg_member *m, const char *file)
{
    if (s->n == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 64;
        s->v = (frag *)ch_xrealloc(s->v, s->cap * sizeof *s->v);
    }
    frag *f = &s->v[s->n++];
    memset(f, 0, sizeof *f);
    f->name = ch_xstrdup((const char *)m->name);
    f->file = ch_xstrdup(file);
    f->usage = m->usage;
    return f;
}

static void frag_unreadable(frag *f, const char *why)
{
    f->readable = 0;
    f->why = ch_xstrdup(why);
}

static void frag_set_linkage(frag *f, const ch_pef_linkage *lk)
{
    f->lk = *lk;
    f->readable = 1;
    f->sorted = (char **)ch_xmalloc_array(lk->n_exps ? lk->n_exps : 1, sizeof *f->sorted);
    for (uint32_t i = 0; i < lk->n_exps; i++)
        f->sorted[i] = lk->exps[i].name;
    qsort(f->sorted, lk->n_exps, sizeof *f->sorted, cmp_str);
    f->used = (uint8_t *)ch_xmalloc(lk->n_exps ? lk->n_exps : 1);
    memset(f->used, 0, lk->n_exps ? lk->n_exps : 1);
}

static void fragset_free(fragset *s)
{
    for (size_t i = 0; i < s->n; i++) {
        frag *f = &s->v[i];
        free(f->name);
        free(f->file);
        free(f->why);
        free(f->sorted);
        free(f->used);
        ch_pef_linkage_free(&f->lk);
    }
    free(s->v);
    memset(s, 0, sizeof *s);
}

/* Index of name among f's exports, or -1. */
static long frag_export(const frag *f, const char *name)
{
    size_t lo = 0, hi = f->lk.n_exps;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int c = strcmp(name, f->sorted[mid]);
        if (c == 0)
            return (long)mid;
        if (c < 0)
            hi = mid;
        else
            lo = mid + 1;
    }
    return -1;
}

static frag *fragset_find(fragset *s, const char *name)
{
    for (size_t i = 0; i < s->n; i++)
        if (strcmp(s->v[i].name, name) == 0)
            return &s->v[i];
    return NULL;
}

static int importable(const ch_cfrg_member *m)
{
    return memcmp(m->arch, "pwpc", 4) == 0 && (m->usage == 0 || m->usage == 3 || m->usage == 4);
}

/* Read the PEF of a data-fork member: 0 with lk filled, or -1 with why set. */
static int member_linkage(const ch_cfrg_member *m, const uint8_t *data, size_t dlen, ch_pef_linkage *lk, char *why,
                          size_t whylen)
{
    if (m->where != 1) {
        snprintf(why, whylen, "location kind %u, not the data fork", (unsigned)m->where);
        return -1;
    }
    if (m->offset > dlen || (m->length && (uint64_t)m->offset + m->length > dlen)) {
        snprintf(why, whylen, "member at %lu (+%lu) lies outside the %lu-byte data fork", (unsigned long)m->offset,
                 (unsigned long)m->length, (unsigned long)dlen);
        return -1;
    }
    size_t n = m->length ? m->length : dlen - m->offset;
    char err[200];
    if (ch_pef_linkage_read(data + m->offset, n, lk, err, sizeof err) != 0) {
        snprintf(why, whylen, "%s", err);
        return -1;
    }
    return 0;
}

/* Add the importable members of one file (its forks in memory) to s. data may be NULL when the data
 * fork could not be read (then why_no_data says why). */
static void add_file_fragments(fragset *s, const char *file, const ch_cfrg_member *mem, size_t nmem,
                               const uint8_t *data, size_t dlen, const char *why_no_data)
{
    for (size_t i = 0; i < nmem; i++) {
        if (!importable(&mem[i]))
            continue;
        frag *f = frag_add(s, &mem[i], file);
        if (!data && mem[i].where == 1) {
            frag_unreadable(f, why_no_data);
            continue;
        }
        ch_pef_linkage lk;
        char why[256];
        if (member_linkage(&mem[i], data, dlen, &lk, why, sizeof why) != 0)
            frag_unreadable(f, why);
        else
            frag_set_linkage(f, &lk);
    }
}

static int has_importable(const ch_cfrg_member *mem, size_t n)
{
    for (size_t i = 0; i < n; i++)
        if (importable(&mem[i]))
            return 1;
    return 0;
}

static int g_list_unread; /* --fragments: name each resource fork that is not read */

/* One file of the golden (read-only): its importable fragments into s. Returns 1 when the file has a
 * 'cfrg' 0 (counted), 0 otherwise. */
static int golden_file_fragments(golden *g, const ch_hfs_file *hf, fragset *s, unsigned *bad_rsrc)
{
    if (hf->r_lg_len == 0)
        return 0;
    if (!golden_fork_inline(g, hf->r_exts, hf->r_lg_len)) {
        (*bad_rsrc)++; /* cannot be read without the extents overflow file */
        if (g_list_unread)
            printf("unread   %s: resource fork extends past its three inline extents\n", hf->path);
        return 0;
    }
    ch_buf r;
    ch_hfs_read_fork(&g->v, hf->r_exts, hf->r_lg_len, &r);
    ch_cfrg_member *mem;
    size_t nmem;
    int got = ch_cfrg_read(r.p, r.len, &mem, &nmem);
    ch_buf_free(&r);
    if (got < 0) {
        (*bad_rsrc)++;
        if (g_list_unread)
            printf("unread   %s: resource fork or 'cfrg' 0 malformed\n", hf->path);
        return 0;
    }
    if (got == 0)
        return 0;
    if (has_importable(mem, nmem)) {
        if (!golden_fork_inline(g, hf->d_exts, hf->d_lg_len)) {
            add_file_fragments(s, hf->path, mem, nmem, NULL, 0, "data fork extends past its three inline extents");
        } else {
            ch_buf d;
            ch_hfs_read_fork(&g->v, hf->d_exts, hf->d_lg_len, &d);
            add_file_fragments(s, hf->path, mem, nmem, d.p, d.len, NULL);
            ch_buf_free(&d);
        }
    }
    free(mem);
    return 1;
}

/* One MacBinary file on the host: its importable fragments into s. 1 = has 'cfrg' 0, 0 = none or not
 * MacBinary, -1 = cannot be read. */
static int host_file_fragments(const char *path, fragset *s)
{
    mb_file mb;
    char err[160];
    int rc = mb_read(path, MB_KEEP_RSRC | MB_KEEP_DATA, &mb, err, sizeof err);
    if (rc != 0)
        return rc == 1 ? -1 : 0;
    ch_cfrg_member *mem;
    size_t nmem;
    int got = ch_cfrg_read(mb.rsrc, mb.rlen, &mem, &nmem);
    if (got == 1) {
        add_file_fragments(s, path, mem, nmem, mb.data, mb.dlen, NULL);
        free(mem);
    }
    free(mb.data);
    free(mb.rsrc);
    return got == 1;
}

static int ends_with(const char *s, const char *suffix)
{
    size_t n = strlen(s), k = strlen(suffix);
    return n >= k && strcmp(s + n - k, suffix) == 0;
}

/* Every *.bin of a host folder (not its subfolders). Returns the number of files with a 'cfrg' 0, or -1
 * when the folder cannot be listed. */
static long host_folder_fragments(const char *dir, fragset *s)
{
    char **names;
    long n = ch_list_dir(dir, &names);
    if (n < 0)
        return -1;
    long with_cfrg = 0;
    for (long i = 0; i < n; i++) {
        if (!ends_with(names[i], ".bin"))
            continue;
        char *p = ch_path_join(dir, names[i]);
        if (host_file_fragments(p, s) == 1)
            with_cfrg++;
        free(p);
    }
    ch_free_names(names, n);
    return with_cfrg;
}

/* ---------- one program ---------- */

#define MAX_DEPTH 64

typedef struct {
    fragset *ctx, *local, *sys; /* ctx: the application itself, already loaded when its libraries are */
    int verbose;
    unsigned gen;
    const char *chain[MAX_DEPTH]; /* importer names, outermost first */
    int depth;
    char loader_msg[1024];        /* the first required library missing (-2804) */
    char symbol_msg[512];         /* the first required symbol missing (-2807) */
    unsigned libs, libs_missing, libs_weak_missing, libs_unreadable, too_deep;
    unsigned long imps, imps_missing, imps_weak_missing, imps_unverifiable;
} walk;

static void out_name(const char *s)
{
    put_escaped((const uint8_t *)s, strlen(s));
}

static frag *lookup(walk *w, const char *name, int *is_sys)
{
    frag *f = fragset_find(w->ctx, name);
    *is_sys = 0;
    if (f)
        return f;
    f = fragset_find(w->local, name);
    if (!f) {
        f = fragset_find(w->sys, name);
        *is_sys = f != NULL;
    }
    return f;
}

/* Visit fragment lk (named name; corpus = it belongs to the program, not the system). */
static void visit(walk *w, const char *name, const ch_pef_linkage *lk, int corpus)
{
    if (w->depth >= MAX_DEPTH) { /* never seen: real chains are far shorter; reported, not hidden */
        w->too_deep++;
        return;
    }
    w->chain[w->depth++] = name;
    frag **found = (frag **)ch_xmalloc_array(lk->n_libs ? lk->n_libs : 1, sizeof *found);
    int *found_sys = (int *)ch_xmalloc_array(lk->n_libs ? lk->n_libs : 1, sizeof *found_sys);
    /* libraries first, depth first */
    for (uint32_t i = 0; i < lk->n_libs; i++) {
        const ch_pef_implib *L = &lk->libs[i];
        frag *f = lookup(w, L->name, &found_sys[i]);
        found[i] = f;
        if (!f) {
            if (L->weak) {
                w->libs_weak_missing++;
                if (w->verbose) {
                    printf("           weak library missing: ");
                    out_name(L->name);
                    printf(" (%u imports)\n", (unsigned)L->count);
                }
            } else {
                w->libs_missing++;
                if (!w->loader_msg[0]) {
                    size_t o = 0;
                    o += (size_t)snprintf(w->loader_msg + o, sizeof w->loader_msg - o, "-2804 Can't load %s", L->name);
                    for (int k = w->depth - 1; k >= 0 && o < sizeof w->loader_msg; k--)
                        o += (size_t)snprintf(w->loader_msg + o, sizeof w->loader_msg - o, ", from %s", w->chain[k]);
                }
                if (w->verbose) {
                    printf("           library missing: ");
                    out_name(L->name);
                    printf(" (%u imports, from ", (unsigned)L->count);
                    out_name(name);
                    printf(")\n");
                }
            }
            continue;
        }
        if (f->mark == w->gen)
            continue;
        f->mark = w->gen;
        w->libs++;
        if (!f->readable) {
            w->libs_unreadable++;
            if (w->verbose) {
                printf("           library unreadable: ");
                out_name(L->name);
                printf(" in %s: %s\n", f->file, f->why);
            }
            continue;
        }
        visit(w, f->name, &f->lk, corpus && !found_sys[i]);
    }
    /* then this fragment's own symbols */
    for (uint32_t i = 0; i < lk->n_libs; i++) {
        const ch_pef_implib *L = &lk->libs[i];
        frag *f = found[i];
        for (uint32_t k = L->first; k < L->first + L->count; k++) {
            const ch_pef_imp *s = &lk->imps[k];
            w->imps++;
            if (!f) {
                if (L->weak)
                    w->imps_weak_missing++;
                else
                    w->imps_missing++;
                continue;
            }
            if (!f->readable) {
                w->imps_unverifiable++;
                continue;
            }
            long e = frag_export(f, s->name);
            if (e >= 0) {
                if (corpus && found_sys[i])
                    f->used[e] = 1;
                continue;
            }
            if (s->weak || L->weak) {
                w->imps_weak_missing++;
                if (w->verbose) {
                    printf("           weak symbol missing: ");
                    out_name(s->name);
                    printf(" from ");
                    out_name(L->name);
                    printf("\n");
                }
            } else {
                w->imps_missing++;
                if (!w->symbol_msg[0])
                    snprintf(w->symbol_msg, sizeof w->symbol_msg, "-2807 Can't resolve %s from %s", s->name, L->name);
                if (w->verbose) {
                    printf("           symbol missing: ");
                    out_name(s->name);
                    printf(" from ");
                    out_name(L->name);
                    printf(" (imported by ");
                    out_name(name);
                    printf(")\n");
                }
            }
        }
    }
    free(found);
    free(found_sys);
    w->depth--;
}

/* ---------- the command ---------- */

static int usage_links(void)
{
    fputs("usage: wsscorpus links MANIFEST (--golden IMAGE | --system DIR) [--root DIR] [--verbose] [--fragments]\n",
          stderr);
    return 2;
}

static const char *usage_name(uint8_t u)
{
    switch (u) {
    case 0: return "library";
    case 3: return "stub";
    case 4: return "weak-stub";
    default: return "other";
    }
}

static int hfs_dir_of(const char *path, char *out, size_t n)
{
    const char *c = strrchr(path, ':');
    if (!c || (size_t)(c - path) + 2 > n)
        return -1;
    memcpy(out, path, (size_t)(c - path) + 1);
    out[c - path + 1] = '\0';
    return 0;
}

int cmd_links(int argc, char **argv)
{
    if (argc < 1)
        return usage_links();
    const char *manifest = argv[0], *root = "assets/corpus", *golden_path = NULL, *sys_dir = NULL;
    int verbose = 0, list_frags = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--root") == 0 && i + 1 < argc)
            root = argv[++i];
        else if (strcmp(argv[i], "--golden") == 0 && i + 1 < argc)
            golden_path = argv[++i];
        else if (strcmp(argv[i], "--system") == 0 && i + 1 < argc)
            sys_dir = argv[++i];
        else if (strcmp(argv[i], "--verbose") == 0)
            verbose = 1;
        else if (strcmp(argv[i], "--fragments") == 0)
            list_frags = 1;
        else
            return usage_links();
    }
    if ((golden_path == NULL) == (sys_dir == NULL))
        return usage_links();
    if (golden_path) { /* ch_hfs_open() dies with status 1; an unreadable image is an I/O error */
        FILE *gf = fopen(golden_path, "rb");
        if (!gf) {
            fprintf(stderr, "wsscorpus: cannot open %s\n", golden_path);
            return 2;
        }
        fclose(gf);
    }
    row *rows;
    size_t nrows;
    if (load_manifest(manifest, &rows, &nrows) != 0)
        return 2;

    /* the system's fragments */
    golden g;
    memset(&g, 0, sizeof g);
    g.path = golden_path;
    fragset sys;
    memset(&sys, 0, sizeof sys);
    unsigned long sys_files = 0;
    unsigned bad_rsrc = 0;
    if (golden_path) {
        golden_load(&g);
        g_list_unread = list_frags;
        for (size_t i = 0; i < g.n; i++) {
            const char *c = strchr(g.files[i].path, ':');
            if (c && strncmp(c, ":Mac OS Folder:", 15) == 0)
                sys_files += (unsigned long)golden_file_fragments(&g, &g.files[i], &sys, &bad_rsrc);
        }
        g_list_unread = 0;
    } else {
        long k = host_folder_fragments(sys_dir, &sys);
        if (k < 0) {
            fprintf(stderr, "wsscorpus: cannot list %s\n", sys_dir);
            free_rows(rows, nrows);
            return 2;
        }
        sys_files = (unsigned long)k;
    }
    unsigned long sys_exports = 0, sys_readable = 0, sys_dups = 0;
    for (size_t i = 0; i < sys.n; i++) {
        if (sys.v[i].readable) {
            sys_readable++;
            sys_exports += sys.v[i].lk.n_exps;
        }
        if (fragset_find(&sys, sys.v[i].name) != &sys.v[i])
            sys_dups++;
    }
    if (list_frags) {
        for (size_t i = 0; i < sys.n; i++) {
            const frag *f = &sys.v[i];
            printf("fragment ");
            out_name(f->name);
            if (f->readable)
                printf("\t%s\t%u exports\t%s", usage_name(f->usage), (unsigned)f->lk.n_exps, f->file);
            else
                printf("\t%s\tUNREADABLE (%s)\t%s", usage_name(f->usage), f->why, f->file);
            printf("%s\n", fragset_find(&sys, f->name) != f ? "\tDUPLICATE NAME (the first one is used)" : "");
        }
    }

    unsigned ok = 0, differs = 0, info = 0, skip = 0;
    for (size_t r = 0; r < nrows; r++) {
        const char *id = rows[r].f[F_ID], *m = rows[r].f[F_MAIN], *kind = rows[r].f[F_KIND];
        const char *expect = rows[r].f[F_EXPECT];
        fragset local;
        memset(&local, 0, sizeof local);
        uint8_t *data = NULL, *rsrc = NULL;
        size_t dlen = 0, rlen = 0;
        if (m[0] == ':') {
            const ch_hfs_file *hf = golden_path ? golden_find(&g, m) : NULL;
            if (!hf && !golden_path) {
                printf("SKIP     %-20s %s is on the image; no --golden given\n", id, m);
                skip++;
                continue;
            }
            if (!hf) { /* as wsscorpus check: a bundled program missing from the golden is a difference */
                printf("DIFFERS  %-20s %s is not on %s\n", id, m, golden_path);
                differs++;
                continue;
            }
            if (!golden_fork_inline(&g, hf->d_exts, hf->d_lg_len) || !golden_fork_inline(&g, hf->r_exts, hf->r_lg_len)) {
                printf("DIFFERS  %-20s %s: a fork extends past its three inline extents (not read)\n", id, m);
                differs++;
                continue;
            }
            ch_buf d, rs;
            ch_hfs_read_fork(&g.v, hf->d_exts, hf->d_lg_len, &d);
            ch_hfs_read_fork(&g.v, hf->r_exts, hf->r_lg_len, &rs);
            char dh[65], rh[65];
            ch_sha256_hex(d.p, d.len, dh);
            ch_sha256_hex(rs.p, rs.len, rh);
            if (strcmp(dh, rows[r].f[F_DATA]) != 0 || strcmp(rh, rows[r].f[F_RSRC]) != 0) {
                printf("DIFFERS  %-20s %s does not match the manifest's hashes (see wsscorpus check)\n", id, m);
                differs++;
                ch_buf_free(&d);
                ch_buf_free(&rs);
                continue;
            }
            data = d.p;
            dlen = d.len;
            rsrc = rs.p;
            rlen = rs.len;
            char dir[1024];
            unsigned local_bad = 0; /* the system count covers the same files when the folder is in Mac OS Folder */
            if (hfs_dir_of(hf->path, dir, sizeof dir) == 0) {
                size_t dl = strlen(dir);
                for (size_t i = 0; i < g.n; i++)
                    if (strncmp(g.files[i].path, dir, dl) == 0 && !strchr(g.files[i].path + dl, ':'))
                        golden_file_fragments(&g, &g.files[i], &local, &local_bad);
            }
        } else {
            char *path = ch_path_join(root, m);
            mb_file mb;
            char err[160];
            int rc = mb_read(path, MB_KEEP_RSRC | MB_KEEP_DATA, &mb, err, sizeof err);
            if (rc == 1) {
                printf("SKIP (asset missing) %s: %s\n", id, path);
                skip++;
                free(path);
                continue;
            }
            if (rc != 0) {
                printf("DIFFERS  %-20s %s: %s\n", id, path, err);
                differs++;
                free(path);
                continue;
            }
            if (strcmp(mb.dhex, rows[r].f[F_DATA]) != 0 || strcmp(mb.rhex, rows[r].f[F_RSRC]) != 0) {
                printf("DIFFERS  %-20s %s does not match the manifest's hashes (see wsscorpus check)\n", id, path);
                differs++;
                free(mb.data);
                free(mb.rsrc);
                free(path);
                continue;
            }
            data = mb.data;
            dlen = mb.dlen;
            rsrc = mb.rsrc;
            rlen = mb.rlen;
            char *dir = ch_dirname(path);
            host_folder_fragments(dir, &local);
            free(dir);
            free(path);
        }

        /* the application fragment */
        ch_cfrg_member *mem = NULL;
        size_t nmem = 0;
        int got = ch_cfrg_read(rsrc, rlen, &mem, &nmem);
        const ch_cfrg_member *app = NULL;
        for (size_t i = 0; got == 1 && i < nmem; i++)
            if (memcmp(mem[i].arch, "pwpc", 4) == 0 && mem[i].usage == 1) {
                app = &mem[i];
                break;
            }
        const char *verdict;
        int is_unknown = strcmp(expect, "unknown") == 0;
        if (got < 0) {
            printf("DIFFERS  %-20s its resource fork or 'cfrg' 0 is malformed\n", id);
            differs++;
        } else if (!app) {
            int fine = strcmp(kind, "68k") == 0 || strcmp(kind, "installer") == 0;
            verdict = fine ? "OK      " : "DIFFERS ";
            printf("%s %-20s 68K     no PowerPC application fragment%s\n", verdict, id,
                   fine ? "" : " (the manifest says it has one)");
            if (fine)
                ok++;
            else
                differs++;
        } else {
            ch_pef_linkage lk;
            char err[200];
            if (member_linkage(app, data, dlen, &lk, err, sizeof err) != 0) {
                printf("DIFFERS  %-20s its application fragment cannot be read: %s\n", id, err);
                differs++;
            } else {
                fragset ctx; /* the application, so that a library can import from it (Netscape 4's NSPR) */
                memset(&ctx, 0, sizeof ctx);
                frag *af = frag_add(&ctx, app, m);
                frag_set_linkage(af, &lk); /* ctx owns lk from here */
                walk w;
                memset(&w, 0, sizeof w);
                w.ctx = &ctx;
                w.local = &local;
                w.sys = &sys;
                w.verbose = verbose;
                static unsigned gen;
                w.gen = ++gen;
                if (verbose)
                    printf("--       %s\n", id);
                af->mark = w.gen;
                visit(&w, af->name, &af->lk, 1);
                int stops = w.loader_msg[0] || w.symbol_msg[0];
                int fine;
                if (is_unknown)
                    fine = -1;
                else if (strcmp(expect, "loader") == 0)
                    fine = stops;
                else
                    fine = !stops;
                if (strcmp(kind, "68k") == 0)
                    fine = 0; /* the manifest says 68K, but it has PowerPC code */
                verdict = fine < 0 ? "INFO    " : fine ? "OK      " : "DIFFERS ";
                printf("%s %-20s %s  ", verdict, id, stops ? "LOADER" : "LOADS ");
                if (stops)
                    out_name(w.loader_msg[0] ? w.loader_msg : w.symbol_msg);
                else
                    printf("%u libraries, %lu imports resolved", w.libs, w.imps - w.imps_weak_missing - w.imps_unverifiable);
                if (w.imps_weak_missing || w.libs_weak_missing)
                    printf("; weak unresolved: %lu imports (%u libraries)", w.imps_weak_missing, w.libs_weak_missing);
                if (w.libs_unreadable)
                    printf("; %u libraries unreadable, %lu imports unverified", w.libs_unreadable, w.imps_unverifiable);
                if (w.too_deep)
                    printf("; %u libraries deeper than %d levels not followed", w.too_deep, MAX_DEPTH);
                if (stops && (w.libs_missing > 1 || w.imps_missing > 1 || (w.loader_msg[0] && w.imps_missing)))
                    printf(" (in all: %u libraries missing, %lu required imports unresolved)", w.libs_missing,
                           w.imps_missing);
                printf("  [expect %s]\n", expect);
                if (fine < 0)
                    info++;
                else if (fine)
                    ok++;
                else
                    differs++;
                fragset_free(&ctx);
            }
        }
        free(mem);
        free(data);
        free(rsrc);
        fragset_free(&local);
    }

    unsigned long used = 0;
    for (size_t i = 0; i < sys.n; i++)
        if (sys.v[i].readable)
            for (uint32_t k = 0; k < sys.v[i].lk.n_exps; k++)
                used += sys.v[i].used[k];
    printf("system: %lu files with 'cfrg' 0, %lu importable fragments (%lu readable, %lu duplicate names), "
           "%lu exports",
           sys_files, (unsigned long)sys.n, sys_readable, sys_dups, sys_exports);
    if (bad_rsrc)
        printf("; %u resource forks not read (malformed or past their inline extents)", bad_rsrc);
    printf("\nM3: the corpus imports %lu of the %lu exports (%.1f%%)\n", used, sys_exports,
           sys_exports ? 100.0 * (double)used / (double)sys_exports : 0.0);
    printf("wsscorpus links: %lu rows: %u OK, %u DIFFERS, %u INFO (expect unknown), %u SKIP\n", (unsigned long)nrows,
           ok, differs, info, skip);
    if (skip)
        printf("*** %u program%s SKIPPED: asset missing ***\n", skip, skip == 1 ? "" : "s");
    fragset_free(&sys);
    golden_close(&g);
    free_rows(rows, nrows);
    return differs ? 1 : 0;
}
