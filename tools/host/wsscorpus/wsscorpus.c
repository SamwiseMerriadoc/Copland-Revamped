/*
 * wsscorpus.c — the Whole-System Suite's corpus manifest (ADR-0012; design §4.3; C99, ADR-0009).
 *
 * The manifest (tests/wss/corpus/manifest.tsv) lists the programs WS-P and WS-L use: names,
 * versions and the SHA-256 of both forks, never the programs (owner decision 7, 2026-12-19). The
 * local copies live outside git, as MacBinary II files under assets/corpus/ (git-ignored), the
 * form goldenpatch's hcopy port reads; a program bundled with the image is named by its HFS path
 * and read from the golden image instead. A copy whose hashes differ from the manifest is refused;
 * a copy that is absent is reported "SKIP (asset missing)", loudly (design §4.3).
 *
 * usage:
 *   wsscorpus info FILE.bin...
 *       Facts of MacBinary II files, to write a manifest row: both fork hashes, type/creator, the
 *       short version string of 'vers' 1, and the number of 'cfrg' and 'CODE' resources.
 *   wsscorpus check MANIFEST [--root DIR] [--golden IMAGE]
 *       Every row: OK, MISMATCH, BAD (not MacBinary II) or SKIP (asset missing). DIR defaults to
 *       assets/corpus. Rows whose main file is an HFS path (":Folder:File") are read from IMAGE,
 *       read-only; without --golden they are skipped.
 *   wsscorpus lint MANIFEST
 *       The format only; needs no asset (Rule 17). CTest runs it on the tracked manifest.
 *   wsscorpus links MANIFEST (--golden IMAGE | --system DIR) [--root DIR] [--verbose] [--fragments]
 *       WS-L link closure (step 0c; links.c): every PowerPC program's imports against the fragments
 *       its own folder and the system provide, the loader message predicted, compared with expect.
 *   wsscorpus scan (--golden IMAGE | --system DIR) [--verbose] TARGET...
 *       Import-compatibility scanner (plan item C1; links.c): for any PowerPC program, the imports
 *       Copland's libraries do not provide, without a manifest row. TARGET is a MacBinary II file, a
 *       host folder (every MacBinary II file in it, recursively; its other files are the program's
 *       own folder) or an HFS path on IMAGE (":Folder:File", read-only; its HFS folder is its own
 *       folder). Per program: each 'cfrg' member and, per import library, the missing symbols,
 *       STRONG ones apart from weak ones (the loader tolerates those), then the loader result as
 *       `links` predicts it (-2804 / -2807 / loads); a program without PowerPC code is "68K only".
 *       --verbose also lists the symbols of a library that is not found. Exit 0 = every program
 *       would load, 1 = at least one would not, 2 = usage or I/O error.
 *
 * Manifest: UTF-8 text, '#' comments, one program per line, 11 tab-separated fields:
 *   id kind source name version main data_sha256 rsrc_sha256 expect known evidence
 * (tests/wss/README.md describes each field and the values allowed.)
 *
 * Exit status: 0 = every present copy matches (skips allowed) or the format is right;
 * 1 = a mismatch or a bad copy; 2 = usage, I/O or format error.
 */
#include "corpus.h"

#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"
#include "coplandhost/rsrc.h"
#include "coplandhost/sha256.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_LINE 8192
#define MAX_ROWS 1024
#define MAX_RSRC (64u * 1024u * 1024u) /* a resource map's 24-bit offsets cap real forks at 16 MiB */
#define MAX_DATA (512u * 1024u * 1024u) /* a data fork kept in memory (MB_KEEP_DATA) */

static const char *const FIELD_NAMES[NFIELDS] = { "id", "kind", "source", "name", "version", "main",
                                                  "data_sha256", "rsrc_sha256", "expect", "known",
                                                  "evidence" };

/* ---------- MacBinary II ---------- */

static void hex32(const uint8_t d[CH_SHA256_DIGEST_SIZE], char out[65])
{
    static const char digits[] = "0123456789abcdef";
    for (unsigned i = 0; i < CH_SHA256_DIGEST_SIZE; i++) {
        out[2 * i] = digits[d[i] >> 4];
        out[2 * i + 1] = digits[d[i] & 15];
    }
    out[64] = '\0';
}

static int skip_bytes(FILE *f, uint32_t n)
{
    uint8_t tmp[128];
    while (n > 0) {
        size_t k = n < sizeof tmp ? n : sizeof tmp;
        if (fread(tmp, 1, k, f) != k)
            return -1;
        n -= (uint32_t)k;
    }
    return 0;
}

static uint32_t pad128(uint32_t n)
{
    return (uint32_t)((128u - (n & 127u)) & 127u);
}

/* Read a MacBinary II file (corpus.h): the forks are kept when keep asks for them. */
int mb_read(const char *path, unsigned keep, mb_file *mb, char *err, size_t errlen)
{
    memset(mb, 0, sizeof *mb);
    FILE *f = fopen(path, "rb");
    if (!f)
        return 1;
    uint8_t h[128];
    int rc = -1;
    if (fread(h, 1, sizeof h, f) != sizeof h) {
        snprintf(err, errlen, "shorter than a MacBinary header");
        goto out;
    }
    if (h[0] != 0 || h[74] != 0 || h[82] != 0 || h[1] < 1 || h[1] > 63) {
        snprintf(err, errlen, "not a MacBinary header (bytes 0/74/82 or the name length)");
        goto out;
    }
    if (h[122] < 129 || ch_rd16(h + 124) != ch_crc_ccitt(h, 124)) {
        snprintf(err, errlen, "not MacBinary II (version %u, or the header CRC does not match)", h[122]);
        goto out;
    }
    mb->name_len = h[1];
    memcpy(mb->name, h + 2, mb->name_len);
    memcpy(mb->type, h + 65, 4);
    memcpy(mb->creator, h + 69, 4);
    mb->dlen = ch_rd32(h + 83);
    mb->rlen = ch_rd32(h + 87);
    uint32_t sec = ch_rd16(h + 120);
    if (sec && skip_bytes(f, sec + pad128(sec)) != 0) {
        snprintf(err, errlen, "truncated in the secondary header");
        goto out;
    }
    ch_sha256_ctx ctx;
    uint8_t dig[CH_SHA256_DIGEST_SIZE];
    static uint8_t chunk[65536];
    if ((keep & MB_KEEP_DATA) && mb->dlen > MAX_DATA) {
        snprintf(err, errlen, "data fork of %lu bytes is too large to keep", (unsigned long)mb->dlen);
        goto out;
    }
    uint8_t *dk = (keep & MB_KEEP_DATA) ? (uint8_t *)ch_xmalloc(mb->dlen ? mb->dlen : 1) : NULL;
    ch_sha256_init(&ctx);
    for (uint32_t left = mb->dlen; left > 0;) {
        size_t k = left < sizeof chunk ? left : sizeof chunk;
        uint8_t *dst = dk ? dk + (mb->dlen - left) : chunk;
        if (fread(dst, 1, k, f) != k) {
            free(dk);
            snprintf(err, errlen, "truncated in the data fork (%lu bytes declared)", (unsigned long)mb->dlen);
            goto out;
        }
        ch_sha256_update(&ctx, dst, k);
        left -= (uint32_t)k;
    }
    ch_sha256_final(&ctx, dig);
    hex32(dig, mb->dhex);
    if (mb->rlen > 0 && skip_bytes(f, pad128(mb->dlen)) != 0) {
        free(dk);
        snprintf(err, errlen, "truncated after the data fork");
        goto out;
    }
    if (mb->rlen > MAX_RSRC) {
        free(dk);
        snprintf(err, errlen, "resource fork of %lu bytes is larger than any real one", (unsigned long)mb->rlen);
        goto out;
    }
    uint8_t *r = (uint8_t *)ch_xmalloc(mb->rlen ? mb->rlen : 1);
    if (fread(r, 1, mb->rlen, f) != mb->rlen) {
        free(r);
        free(dk);
        snprintf(err, errlen, "truncated in the resource fork (%lu bytes declared)", (unsigned long)mb->rlen);
        goto out;
    }
    ch_sha256(r, mb->rlen, dig);
    hex32(dig, mb->rhex);
    if (keep & MB_KEEP_RSRC)
        mb->rsrc = r;
    else
        free(r);
    mb->data = dk;
    rc = 0;
out:
    fclose(f);
    return rc;
}

/* Print bytes that may be MacRoman: printable ASCII as is, the rest as \xNN. */
void put_escaped(const uint8_t *s, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (s[i] >= 0x20 && s[i] < 0x7F && s[i] != '\\' && s[i] != '"')
            putchar(s[i]);
        else
            printf("\\x%02X", s[i]);
    }
}

static int cmd_info(int argc, char **argv)
{
    int status = 0;
    for (int i = 0; i < argc; i++) {
        mb_file mb;
        char err[160];
        int r = mb_read(argv[i], MB_KEEP_RSRC, &mb, err, sizeof err);
        if (r != 0) {
            fprintf(stderr, "wsscorpus: %s: %s\n", argv[i], r == 1 ? "cannot open" : err);
            status = 2;
            continue;
        }
        printf("file\t%s\nname\t\"", argv[i]);
        put_escaped(mb.name, mb.name_len);
        printf("\"\ntype\t");
        put_escaped((const uint8_t *)mb.type, 4);
        printf("/");
        put_escaped((const uint8_t *)mb.creator, 4);
        printf("\ndata\t%lu\t%s\nrsrc\t%lu\t%s\n", (unsigned long)mb.dlen, mb.dhex, (unsigned long)mb.rlen, mb.rhex);
        const uint8_t *v;
        size_t vlen;
        int got = ch_rsrc_get(mb.rsrc, mb.rlen, "vers", 1, &v, &vlen);
        if (got < 0) {
            printf("map\tMALFORMED resource fork\n");
        } else {
            printf("vers\t");
            if (got == 1 && vlen >= 7 && (size_t)v[6] + 7 <= vlen) {
                putchar('"');
                put_escaped(v + 7, v[6]);
                printf("\"\n");
            } else {
                printf("-\n");
            }
            size_t code_bytes = 0;
            long ncfrg = ch_rsrc_count(mb.rsrc, mb.rlen, "cfrg", NULL);
            long ncode = ch_rsrc_count(mb.rsrc, mb.rlen, "CODE", &code_bytes);
            printf("cfrg\t%ld\nCODE\t%ld\t%lu\n", ncfrg, ncode, (unsigned long)code_bytes);
        }
        printf("\n");
        free(mb.rsrc);
    }
    return status;
}

/* ---------- the manifest ---------- */

static int one_of(const char *s, const char *const *set)
{
    for (; *set; set++)
        if (strcmp(s, *set) == 0)
            return 1;
    return 0;
}

static int is_hex64(const char *s)
{
    size_t n = 0;
    for (; s[n]; n++)
        if (!isdigit((unsigned char)s[n]) && !(s[n] >= 'a' && s[n] <= 'f'))
            return 0;
    return n == 64;
}

static int is_slug(const char *s, size_t max, int dots)
{
    size_t n = strlen(s);
    if (n == 0 || n > max || !(islower((unsigned char)s[0]) || isdigit((unsigned char)s[0])))
        return 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (!(islower(c) || isdigit(c) || c == '-' || (dots && c == '.')))
            return 0;
    }
    return 1;
}

/* F-<digits>, FBB-<digits> or "unnumbered". */
static int is_known_token(const char *s, size_t n)
{
    size_t p;
    if (n == 10 && strncmp(s, "unnumbered", 10) == 0)
        return 1;
    if (n > 4 && strncmp(s, "FBB-", 4) == 0)
        p = 4;
    else if (n > 2 && strncmp(s, "F-", 2) == 0)
        p = 2;
    else
        return 0;
    for (; p < n; p++)
        if (!isdigit((unsigned char)s[p]))
            return 0;
    return 1;
}

static const char *check_main(const char *m)
{
    size_t n = strlen(m);
    if (m[0] == ':')
        return (n < 2 || m[n - 1] == ':' || strstr(m, "::")) ? "an HFS path must name a file (\":Folder:File\")"
                                                               : NULL;
    if (n < 5 || strcmp(m + n - 4, ".bin") != 0)
        return "a local copy must be a MacBinary file ending in .bin";
    if (m[0] == '/' || strchr(m, '\\') || strstr(m, "//") || (n > 1 && m[1] == ':'))
        return "a local copy must be a relative path with forward slashes";
    for (const char *p = m; p;) {
        if (strncmp(p, "..", 2) == 0 && (p[2] == '/' || p[2] == '\0'))
            return "a local copy must not leave the corpus folder (\"..\")";
        p = strchr(p, '/');
        if (p)
            p++;
    }
    return NULL;
}

static const char *check_row(const row *r)
{
    static const char *const kinds[] = { "68k", "ppc", "fat", "installer", NULL };
    static const char *const expects[] = { "runs", "alert", "loader", "crash", "unknown", NULL };
    static char msg[200];
    for (int i = 0; i < NFIELDS; i++)
        if (r->f[i][0] == '\0') {
            snprintf(msg, sizeof msg, "field %s is empty", FIELD_NAMES[i]);
            return msg;
        }
    if (!is_slug(r->f[F_ID], 40, 1))
        return "id must be 1-40 characters of a-z, 0-9, '-' and '.', starting with a letter or digit";
    if (!one_of(r->f[F_KIND], kinds))
        return "kind must be 68k, ppc, fat or installer";
    if (!is_slug(r->f[F_SOURCE], 32, 0))
        return "source must be 1-32 characters of a-z, 0-9 and '-'";
    const char *m = check_main(r->f[F_MAIN]);
    if (m)
        return m;
    if (!is_hex64(r->f[F_DATA]) || !is_hex64(r->f[F_RSRC]))
        return "data_sha256 and rsrc_sha256 must be 64 lower-case hex digits";
    if (!one_of(r->f[F_EXPECT], expects))
        return "expect must be runs, alert, loader, crash or unknown";
    if (strcmp(r->f[F_KNOWN], "-") != 0) {
        const char *s = r->f[F_KNOWN];
        for (;;) {
            const char *c = strchr(s, ',');
            size_t n = c ? (size_t)(c - s) : strlen(s);
            if (!is_known_token(s, n))
                return "known must be '-' or a comma list of F-NN, FBB-NN or unnumbered";
            if (!c)
                break;
            s = c + 1;
        }
    }
    return NULL;
}

/* Parse the manifest into rows; 0, or 2 after printing every format error. */
int load_manifest(const char *path, row **rows_out, size_t *n_out)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "wsscorpus: cannot open %s\n", path);
        return 2;
    }
    row *rows = (row *)ch_xmalloc_array(MAX_ROWS, sizeof *rows);
    size_t n = 0;
    int bad = 0;
    unsigned lineno = 0;
    static char line[MAX_LINE];
    while (fgets(line, sizeof line, f)) {
        lineno++;
        size_t len = strlen(line);
        if (len == sizeof line - 1 && line[len - 1] != '\n') {
            fprintf(stderr, "%s:%u: line longer than %d bytes\n", path, lineno, MAX_LINE - 2);
            bad = 1;
            break;
        }
        while (len && (line[len - 1] == '\n' || line[len - 1] == '\r'))
            line[--len] = '\0';
        if (len == 0 || line[0] == '#')
            continue;
        if (n == MAX_ROWS) {
            fprintf(stderr, "%s:%u: more than %d rows\n", path, lineno, MAX_ROWS);
            bad = 1;
            break;
        }
        row r;
        r.line = lineno;
        char *copy = (char *)ch_xmalloc(len + 1);
        memcpy(copy, line, len + 1);
        int nf = 0;
        for (char *p = copy;;) {
            if (nf < NFIELDS)
                r.f[nf] = p;
            nf++;
            char *t = strchr(p, '\t');
            if (!t)
                break;
            *t = '\0';
            p = t + 1;
        }
        if (nf != NFIELDS) {
            fprintf(stderr, "%s:%u: %d fields, expected %d (tab-separated)\n", path, lineno, nf, NFIELDS);
            free(copy);
            bad = 1;
            continue;
        }
        const char *e = check_row(&r);
        for (size_t k = 0; !e && k < n; k++)
            if (strcmp(rows[k].f[F_ID], r.f[F_ID]) == 0)
                e = "id is used twice";
        if (e) {
            fprintf(stderr, "%s:%u: %s: %s\n", path, lineno, r.f[F_ID], e);
            free(copy);
            bad = 1;
            continue;
        }
        rows[n++] = r;
    }
    fclose(f);
    if (bad) {
        for (size_t k = 0; k < n; k++)
            free(rows[k].f[0]);
        free(rows);
        return 2;
    }
    *rows_out = rows;
    *n_out = n;
    return 0;
}

void free_rows(row *rows, size_t n)
{
    for (size_t k = 0; k < n; k++)
        free(rows[k].f[0]);
    free(rows);
}

static int cmd_lint(const char *manifest)
{
    row *rows;
    size_t n;
    if (load_manifest(manifest, &rows, &n) != 0)
        return 2;
    printf("wsscorpus: %s: %lu rows, format OK\n", manifest, (unsigned long)n);
    free_rows(rows, n);
    return 0;
}

/* The golden image, opened once on first use (read-only; Rule 15). */
void golden_load(golden *g)
{
    if (!g->open) {
        ch_hfs_open(g->path, &g->v);
        g->n = ch_hfs_catalog(&g->v, &g->files);
        g->open = 1;
    }
}

void golden_close(golden *g)
{
    if (g->open) {
        ch_hfs_free_catalog(g->files, g->n);
        ch_hfs_close(&g->v);
        g->open = 0;
    }
}

int golden_fork_inline(const golden *g, const uint16_t exts[6], uint32_t length)
{
    uint64_t have = 0;
    for (int i = 0; i < 6; i += 2)
        have += (uint64_t)exts[i + 1] * g->v.dr_al_blk_siz;
    return have >= length;
}

const ch_hfs_file *golden_find(golden *g, const char *hfs_path)
{
    golden_load(g);
    for (size_t i = 0; i < g->n; i++) {
        const char *colon = strchr(g->files[i].path, ':'); /* after the volume name */
        if (colon && strcmp(colon, hfs_path) == 0)
            return &g->files[i];
    }
    return NULL;
}

static int cmd_check(const char *manifest, const char *root, const char *golden_path)
{
    row *rows;
    size_t n;
    if (golden_path) { /* ch_hfs_open() dies with status 1 (a mismatch); an unreadable image is an I/O error */
        FILE *gf = fopen(golden_path, "rb");
        if (!gf) {
            fprintf(stderr, "wsscorpus: cannot open %s\n", golden_path);
            return 2;
        }
        fclose(gf);
    }
    if (load_manifest(manifest, &rows, &n) != 0)
        return 2;
    golden g;
    memset(&g, 0, sizeof g);
    g.path = golden_path;
    unsigned ok = 0, skip = 0, mismatch = 0, badcopy = 0;
    for (size_t k = 0; k < n; k++) {
        const row *r = &rows[k];
        const char *id = r->f[F_ID], *m = r->f[F_MAIN];
        char dhex[65], rhex[65];
        if (m[0] == ':') {
            if (!golden_path) {
                printf("SKIP (asset missing) %s: %s is on the image; no --golden given\n", id, m);
                skip++;
                continue;
            }
            const ch_hfs_file *hf = golden_find(&g, m);
            if (!hf) {
                printf("MISMATCH %s: %s is not on %s\n", id, m, golden_path);
                mismatch++;
                continue;
            }
            ch_buf d, rs;
            uint8_t dig[CH_SHA256_DIGEST_SIZE];
            ch_hfs_read_fork(&g.v, hf->d_exts, hf->d_lg_len, &d);
            ch_hfs_read_fork(&g.v, hf->r_exts, hf->r_lg_len, &rs);
            ch_sha256(d.p, d.len, dig);
            hex32(dig, dhex);
            ch_sha256(rs.p, rs.len, dig);
            hex32(dig, rhex);
            ch_buf_free(&d);
            ch_buf_free(&rs);
        } else {
            size_t plen = strlen(root) + 1 + strlen(m) + 1;
            char *path = (char *)ch_xmalloc(plen);
            snprintf(path, plen, "%s/%s", root, m);
            mb_file mb;
            char err[160];
            int rc = mb_read(path, 0, &mb, err, sizeof err);
            if (rc == 1) {
                printf("SKIP (asset missing) %s: %s\n", id, path);
                skip++;
                free(path);
                continue;
            }
            if (rc != 0) {
                printf("BAD      %s: %s: %s\n", id, path, err);
                badcopy++;
                free(path);
                continue;
            }
            free(path);
            memcpy(dhex, mb.dhex, sizeof dhex);
            memcpy(rhex, mb.rhex, sizeof rhex);
        }
        int dbad = strcmp(dhex, r->f[F_DATA]) != 0, rbad = strcmp(rhex, r->f[F_RSRC]) != 0;
        if (dbad || rbad) {
            printf("MISMATCH %s:%s%s%s%s\n", id, dbad ? " data fork " : "", dbad ? dhex : "",
                   rbad ? " resource fork " : "", rbad ? rhex : "");
            mismatch++;
        } else {
            printf("OK       %s\n", id);
            ok++;
        }
    }
    golden_close(&g);
    printf("wsscorpus: %lu rows: %u OK, %u SKIP (asset missing), %u MISMATCH, %u BAD\n", (unsigned long)n, ok,
           skip, mismatch, badcopy);
    if (skip)
        printf("*** %u program%s SKIPPED: asset missing ***\n", skip, skip == 1 ? "" : "s");
    free_rows(rows, n);
    return (mismatch || badcopy) ? 1 : 0;
}

static int usage(void)
{
    fputs("usage: wsscorpus info FILE.bin...\n"
          "       wsscorpus check MANIFEST [--root DIR] [--golden IMAGE]\n"
          "       wsscorpus lint MANIFEST\n"
          "       wsscorpus links MANIFEST (--golden IMAGE | --system DIR) [--root DIR] [--verbose] [--fragments]\n"
          "       wsscorpus scan (--golden IMAGE | --system DIR) [--verbose] TARGET...\n",
          stderr);
    return 2;
}

int main(int argc, char **argv)
{
    ch_set_progname("wsscorpus");
    if (argc < 3)
        return usage();
    if (strcmp(argv[1], "info") == 0)
        return cmd_info(argc - 2, argv + 2);
    if (strcmp(argv[1], "links") == 0)
        return cmd_links(argc - 2, argv + 2);
    if (strcmp(argv[1], "scan") == 0)
        return cmd_scan(argc - 2, argv + 2);
    if (strcmp(argv[1], "lint") == 0)
        return argc == 3 ? cmd_lint(argv[2]) : usage();
    if (strcmp(argv[1], "check") == 0) {
        const char *root = "assets/corpus", *golden_path = NULL;
        for (int i = 3; i < argc; i++) {
            if (strcmp(argv[i], "--root") == 0 && i + 1 < argc)
                root = argv[++i];
            else if (strcmp(argv[i], "--golden") == 0 && i + 1 < argc)
                golden_path = argv[++i];
            else
                return usage();
        }
        return cmd_check(argv[2], root, golden_path);
    }
    return usage();
}
