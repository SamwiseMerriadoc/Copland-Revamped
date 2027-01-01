/* disk.c — the comparison harness's work on disk images with hfsutils (HFSImage, extract_files and asset of
 * machines.py). Never used on a golden or a reference master. */
#define _DEFAULT_SOURCE 1 /* mkdtemp */
#define _DARWIN_C_SOURCE 1
#include "cmprun.h"

#include <coplandhost/cstfiles.h>
#include <coplandhost/sha256.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *const MARKERS[] = { "Copland B3 round trip ClarisWorks", "Copland B3 round trip HyperCard",
                                       "T4 UNHANDLED" };

typedef struct {
    char home[CMP_PATH]; /* hfsutils keeps its mount table there */
} hfs;

/* Runs one hfsutils command; out may be NULL. Returns its status; err gets the message of a failure. */
static int run(const hfs *h, ch_buf *out, char *err, size_t errlen, const char *a0, const char *a1,
               const char *a2, const char *a3, const char *a4)
{
    const char *argv[6];
    ch_buf o, e;
    int rc;
    argv[0] = a0;
    argv[1] = a1;
    argv[2] = a2;
    argv[3] = a3;
    argv[4] = a4;
    argv[5] = NULL;
    ch_buf_init(&o);
    ch_buf_init(&e);
    if (out)
        out->len = 0;
    rc = ch_proc_run(argv, h->home, out ? out : &o, &e);
    if (rc != 0 && err)
        snprintf(err, errlen, "RuntimeError: %s %s: %.*s", a0, a1 ? a1 : "", (int)(e.len > 200 ? 200 : e.len),
                 e.len ? (const char *)e.p : "");
    ch_buf_free(&o);
    ch_buf_free(&e);
    return rc;
}

static int mount(hfs *h, const char *image, char *err, size_t errlen)
{
    const char *tmp = getenv("TMPDIR");
    if (snprintf(h->home, sizeof h->home, "%s/cmphfs_XXXXXX", tmp && *tmp ? tmp : "/tmp") >= (int)sizeof h->home ||
        !mkdtemp(h->home)) {
        snprintf(err, errlen, "OSError: cannot make a folder for hfsutils");
        return -1;
    }
    return run(h, NULL, err, errlen, "hmount", image, "1", NULL, NULL) == 0 ? 0 : -1;
}

static void unmount(const hfs *h)
{
    char path[CMP_PATH + 8];
    run(h, NULL, NULL, 0, "humount", NULL, NULL, NULL, NULL);
    snprintf(path, sizeof path, "%s/.hcwd", h->home);
    unlink(path);
    rmdir(h->home);
}

/* The NUL-terminated MacRoman form of utf8 in b. */
static const char *macroman(ch_buf *b, const char *utf8)
{
    b->len = 0;
    ch_utf8_to_macroman(utf8, b);
    ch_buf_u8(b, 0);
    return (const char *)b->p;
}

/* A MacRoman name as UTF-8, through the JSON writer's table. */
static char *utf8_of(const char *mac, size_t n)
{
    ch_buf j;
    ch_jsonw w;
    cj_value *v;
    char err[64], *s;
    ch_buf_init(&j);
    ch_jw_init(&w, &j);
    ch_jw_macroman(&w, mac, n);
    v = cj_parse((const char *)j.p, j.len, err, sizeof err);
    s = ch_xstrdup(v && v->string ? v->string : "?");
    cj_free(v);
    ch_buf_free(&j);
    return s;
}

/* ------------------------------------------------------------- installs */

/* 1 when the line (n bytes) is one of the lines of list */
static int listed(const ch_buf *list, const char *line, size_t n)
{
    const char *p = (const char *)list->p, *end = p + list->len;
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        size_t len = nl ? (size_t)(nl - p) : (size_t)(end - p);
        if (len == n && memcmp(p, line, n) == 0)
            return 1;
        p += len + 1;
    }
    return 0;
}

static int install_one(const hfs *h, const char *bin, const char *folder, const char *new_name, char *err,
                       size_t errlen)
{
    ch_buf path, name, before, after;
    const char *f;
    size_t i;
    int rc = 0;
    ch_buf_init(&path);
    ch_buf_init(&name);
    ch_buf_init(&before);
    ch_buf_init(&after);
    f = macroman(&path, folder);
    /* every level of ":a:b:" */
    for (i = 1; f[0] && f[i]; i++)
        if (f[i] == ':') {
            char level[512];
            snprintf(level, sizeof level, "%.*s", (int)i, f);
            run(h, NULL, NULL, 0, "hmkdir", level, NULL, NULL, NULL);
        }
    run(h, &before, NULL, 0, "hls", "-a", "-1", f, NULL);
    if (run(h, NULL, err, errlen, "hcopy", "-m", bin, f, NULL) != 0)
        rc = -1;
    else if (new_name && run(h, &after, err, errlen, "hls", "-a", "-1", f, NULL) == 0) {
        const char *p = (const char *)after.p, *end = p + after.len;
        while (p < end) {
            const char *nl = memchr(p, '\n', (size_t)(end - p));
            size_t len = nl ? (size_t)(nl - p) : (size_t)(end - p);
            if (len && !listed(&before, p, len)) {
                char from[1024], to[1024];
                const char *n = macroman(&name, new_name);
                snprintf(from, sizeof from, "%s%.*s", f, (int)len, p);
                snprintf(to, sizeof to, "%s%s", f, n);
                if (run(h, NULL, err, errlen, "hrename", from, to, NULL, NULL) != 0)
                    rc = -1;
                break;
            }
            p += len + 1;
        }
    }
    ch_buf_free(&path);
    ch_buf_free(&name);
    ch_buf_free(&before);
    ch_buf_free(&after);
    return rc;
}

int cmp_install_into(const char *repo, const char *image, const cmp_install *in, size_t n, char *err,
                     size_t errlen)
{
    hfs h;
    size_t i;
    int rc = 0;
    if (mount(&h, image, err, errlen) != 0)
        return -1;
    for (i = 0; rc == 0 && i < n; i++) {
        char *bin = cmp_asset(repo, in[i].asset, err, errlen);
        rc = bin ? install_one(&h, bin, in[i].folder, in[i].new_name, err, errlen) : -1;
        free(bin);
    }
    unmount(&h);
    return rc;
}

/* The 7.5.5 reference's System file, taken once from its programs image. */
static int make_system755(const char *repo, const char *out, char *err, size_t errlen)
{
    const char *work = getenv("S755_PPC_WORK");
    char *dir = ch_dirname(out);
    char master[CMP_PATH], copy[CMP_PATH], tmp[CMP_PATH];
    const char *cp[] = { "cp", "--reflink=auto", master, copy, NULL };
    hfs h;
    int rc = -1;
    if (work && *work)
        snprintf(master, sizeof master, "%s/s755_reference_programs_v1.img", work);
    else
        snprintf(master, sizeof master, "%s/build/s755_reference/s755_reference_programs_v1.img", repo);
    /* per process: runs in parallel slots */
    snprintf(copy, sizeof copy, "%s/_ppcref_copy_%ld.img", dir, (long)getpid());
    snprintf(tmp, sizeof tmp, "%s/System_755.%ld.tmp", dir, (long)getpid());
    if (ch_mkdirs(dir) != 0 || ch_proc_run(cp, NULL, NULL, NULL) != 0) {
        snprintf(err, errlen, "RuntimeError: cannot copy %s", master);
    } else if (mount(&h, copy, err, errlen) == 0) {
        rc = run(&h, NULL, err, errlen, "hcopy", "-m", ":System Folder:System", tmp, NULL);
        unmount(&h);
        if (rc == 0 && rename(tmp, out) != 0) { /* atomic: no half-written file seen by another slot */
            snprintf(err, errlen, "OSError: cannot rename %s", tmp);
            rc = -1;
        }
    }
    unlink(copy);
    free(dir);
    return rc ? -1 : 0;
}

char *cmp_asset(const char *repo, const char *name, char *err, size_t errlen)
{
    static const char *const assets[][2] = {
        { "busprobe", "build/busprobe/BusErrProbe.bin" },
        { "launchprobe", "build/launchprobe/LaunchProbe.bin" },
        { "gestaltprobe", "build/gestaltprobe/GestaltProbe.bin" },
        { "truncprobe", "build/truncprobe/TruncProbe.bin" },
    };
    size_t i;
    for (i = 0; i < sizeof assets / sizeof assets[0]; i++)
        if (strcmp(name, assets[i][0]) == 0)
            return ch_path_join(repo, assets[i][1]);
    if (strcmp(name, "system755") == 0) {
        char *out = ch_path_join(repo, "build/compare/assets/System_755.bin");
        if (ch_path_exists(out) || make_system755(repo, out, err, errlen) == 0)
            return out;
        free(out);
        return NULL;
    }
    snprintf(err, errlen, "ValueError: %s", name);
    return NULL;
}

/* ------------------------------------------------------------- read back */

/* Appends every path (NUL-terminated) below dir whose last part is want. */
static void find(const hfs *h, const char *dir, const char *want, ch_buf *hits, int depth)
{
    ch_buf out;
    const char *p, *end;
    ch_buf_init(&out);
    run(h, &out, NULL, 0, "hls", "-a", "-1", "-F", dir);
    p = (const char *)out.p;
    end = p + out.len;
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        size_t len = nl ? (size_t)(nl - p) : (size_t)(end - p), n = len;
        char path[1024];
        if (len) {
            int isdir = p[len - 1] == ':';
            if (isdir || p[len - 1] == '*')
                n--;
            if (snprintf(path, sizeof path, "%s%.*s%s", dir, (int)n, p, isdir ? ":" : "") < (int)sizeof path) {
                if (isdir && depth < 32)
                    find(h, path, want, hits, depth + 1);
                else if (!isdir && n == strlen(want) && memcmp(p, want, n) == 0)
                    ch_buf_put(hits, path, strlen(path) + 1);
            }
        }
        p += len + 1;
    }
    ch_buf_free(&out);
}

static int has_bytes(const uint8_t *p, size_t n, const char *s)
{
    size_t i, len = strlen(s);
    for (i = 0; i + len <= n; i++)
        if (memcmp(p + i, s, len) == 0)
            return 1;
    return 0;
}

/* The record of one file, read back as MacBinary. */
int cmp_mb_holds(const uint8_t *mb, size_t len, const char *text)
{
    size_t dl, rl, rs, k, n;
    if (len < 128)
        return 0;
    dl = ch_rd32(mb + 83);
    rl = ch_rd32(mb + 87);
    rs = 128 + (dl + 127) / 128 * 128;
    k = dl > len - 128 ? len - 128 : dl;
    if (text[0] == '^') { /* the data fork begins with the rest */
        n = strlen(text + 1);
        return k >= n && memcmp(mb + 128, text + 1, n) == 0;
    }
    return has_bytes(mb + 128, k, text) || (rs < len && has_bytes(mb + rs, rl > len - rs ? len - rs : rl, text));
}

static int read_one(const hfs *h, const char *mac, const char *text, const char *dest, cmp_list *files,
                    char *err, size_t errlen)
{
    const char *marks[sizeof MARKERS / sizeof MARKERS[0] + 1];
    size_t nmarks = sizeof MARKERS / sizeof MARKERS[0];
    ch_buf info, mb, json;
    ch_jsonw w;
    char type[64] = "?", fn[CMP_PATH], sha[65], found[200] = "";
    char *path, *flat, *s;
    const char *p, *last;
    size_t dl, rl, i, k;
    int rc = 0;
    memcpy(marks, MARKERS, sizeof MARKERS);
    for (i = 0; text && i < nmarks && strcmp(marks[i], text) != 0; i++) {
    }
    if (text && i == nmarks)
        marks[nmarks++] = text;
    ch_buf_init(&info);
    ch_buf_init(&mb);
    ch_buf_init(&json);
    run(h, &info, NULL, 0, "hls", "-l", "-d", mac, NULL);
    ch_buf_u8(&info, 0);
    p = (const char *)info.p;
    p += strspn(p, " \t\r\n");
    if (!*p)
        goto done; /* no such file */
    p += strcspn(p, " \t\r\n");
    p += strspn(p, " \t\r\n");
    if (*p)
        snprintf(type, sizeof type, "%.*s", (int)strcspn(p, " \t\r\n"), p);
    path = utf8_of(mac, strlen(mac));
    /* file name: the path without the outer colons, ':' as "__" */
    flat = (char *)ch_xmalloc(2 * strlen(path) + 1);
    s = flat;
    p = path + strspn(path, ":");
    for (last = p + strlen(p); last > p && last[-1] == ':'; last--) {
    }
    for (; p < last; p++)
        if (*p == ':') {
            *s++ = '_';
            *s++ = '_';
        } else {
            *s++ = *p;
        }
    *s = 0;
    snprintf(fn, sizeof fn, "%s/%s.bin", dest, flat);
    free(flat);
    if (run(h, NULL, err, errlen, "hcopy", "-m", mac, fn, NULL) != 0 || ch_read_file(fn, &mb) != 0 || mb.len < 128) {
        rc = -1;
    } else {
        dl = ch_rd32(mb.p + 83);
        rl = ch_rd32(mb.p + 87);
        k = dl > mb.len - 128 ? mb.len - 128 : dl;
        ch_sha256_hex(mb.p + 128, k, sha);
        ch_jw_init(&w, &json);
        ch_jw_obj(&w);
        ch_jw_key(&w, "path");
        ch_jw_str(&w, path);
        ch_jw_key(&w, "type_creator");
        ch_jw_str(&w, type);
        ch_jw_key(&w, "data_len");
        ch_jw_int(&w, (long long)dl);
        ch_jw_key(&w, "rsrc_len");
        ch_jw_int(&w, (long long)rl);
        ch_jw_key(&w, "data_sha256");
        ch_jw_str(&w, sha);
        ch_jw_key(&w, "markers");
        ch_jw_obj(&w);
        for (i = 0; i < nmarks; i++) {
            int in = cmp_mb_holds(mb.p, mb.len, marks[i]);
            ch_jw_key(&w, marks[i]);
            ch_jw_bool(&w, in);
            if (in) {
                size_t at = strlen(found);
                snprintf(found + at, sizeof found - at, "%s'%s'", at ? ", " : "", marks[i]);
            }
        }
        ch_jw_end_obj(&w);
        ch_jw_key(&w, "macbinary");
        ch_jw_str(&w, fn);
        ch_jw_end_obj(&w);
        cmp_list_add(files, &json);
        cmp_say("  file %s %s data %lu rsrc %lu markers [%s]", path, type, (unsigned long)dl, (unsigned long)rl,
                found);
    }
    free(path);
done:
    ch_buf_free(&info);
    ch_buf_free(&mb);
    ch_buf_free(&json);
    return rc;
}

int cmp_extract(const char *image, const char *const *paths, size_t n, const char *text, const char *dest,
                cmp_list *files, char *err, size_t errlen)
{
    char copy[CMP_PATH];
    const char *cp[] = { "cp", "--reflink=auto", image, copy, NULL };
    hfs h;
    ch_buf name, hits;
    size_t i;
    int rc = 0;
    snprintf(copy, sizeof copy, "%s/_extract_copy.img", dest);
    if (ch_mkdirs(dest) != 0 || ch_proc_run(cp, NULL, NULL, NULL) != 0) {
        snprintf(err, errlen, "RuntimeError: cannot copy %s", image);
        return -1;
    }
    if (mount(&h, copy, err, errlen) != 0) {
        unlink(copy);
        return -1;
    }
    ch_buf_init(&name);
    ch_buf_init(&hits);
    for (i = 0; rc == 0 && i < n; i++) {
        hits.len = 0;
        if (strncmp(paths[i], ":*:", 3) == 0) { /* search the whole volume */
            const char *colon = strrchr(paths[i], ':');
            find(&h, ":", macroman(&name, colon + 1), &hits, 0);
        } else {
            const char *m = macroman(&name, paths[i]);
            ch_buf_put(&hits, m, strlen(m) + 1);
        }
        {
            const char *c = (const char *)hits.p, *end = c + hits.len;
            for (; rc == 0 && c < end; c += strlen(c) + 1)
                rc = read_one(&h, c, text, dest, files, err, errlen);
        }
    }
    unmount(&h);
    unlink(copy);
    ch_buf_free(&name);
    ch_buf_free(&hits);
    return rc;
}
