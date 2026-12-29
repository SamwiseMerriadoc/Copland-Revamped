/* buf.c — libcoplandhost byte buffers, big-endian access, files, paths, errors (ADR-0009). */
#include "coplandhost/buf.h"

#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#include <fcntl.h>
#include <io.h> /* _findfirst: ch_list_dir; _sopen_s: ch_create_new */
#include <share.h>
#define getcwd _getcwd
#define mkdir_one(p) _mkdir(p)
#else
#include <dirent.h>
#include <fcntl.h>
#include <unistd.h>
#define mkdir_one(p) mkdir((p), 0777)
#endif

static const char *g_progname = "coplandhost";

void ch_set_progname(const char *name) { g_progname = name; }

void ch_die(const char *fmt, ...)
{
    va_list ap;
    fprintf(stderr, "%s: ", g_progname);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    exit(1);
}

void *ch_xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p)
        ch_die("out of memory (%lu bytes)", (unsigned long)n);
    return p;
}

void *ch_xmalloc_array(size_t n, size_t size)
{
    if (size && n > SIZE_MAX / size)
        ch_die("allocation size overflow (%lu x %lu bytes)", (unsigned long)n, (unsigned long)size);
    return ch_xmalloc(n * size);
}

void *ch_xrealloc(void *p, size_t n)
{
    void *q = realloc(p, n ? n : 1);
    if (!q)
        ch_die("out of memory (%lu bytes)", (unsigned long)n);
    return q;
}

char *ch_xstrdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *d = (char *)ch_xmalloc(n);
    memcpy(d, s, n);
    return d;
}

void ch_buf_init(ch_buf *b) { b->p = NULL; b->len = b->cap = 0; }

void ch_buf_free(ch_buf *b)
{
    free(b->p);
    ch_buf_init(b);
}

void ch_buf_reserve(ch_buf *b, size_t extra)
{
    if (extra > SIZE_MAX - b->len)
        ch_die("buffer size overflow (%lu + %lu bytes)", (unsigned long)b->len, (unsigned long)extra);
    size_t need = b->len + extra;
    if (need <= b->cap)
        return;
    size_t cap = b->cap ? b->cap : 256;
    while (cap < need)
        cap = cap > SIZE_MAX / 2 ? need : cap * 2;
    b->p = (uint8_t *)ch_xrealloc(b->p, cap);
    b->cap = cap;
}

void ch_buf_put(ch_buf *b, const void *data, size_t n)
{
    ch_buf_reserve(b, n);
    if (n)
        memcpy(b->p + b->len, data, n);
    b->len += n;
}

void ch_buf_zero(ch_buf *b, size_t n)
{
    ch_buf_reserve(b, n);
    memset(b->p + b->len, 0, n);
    b->len += n;
}

void ch_buf_u8(ch_buf *b, uint8_t v) { ch_buf_put(b, &v, 1); }

void ch_buf_u16(ch_buf *b, uint16_t v)
{
    uint8_t t[2];
    ch_wr16(t, v);
    ch_buf_put(b, t, 2);
}

void ch_buf_u32(ch_buf *b, uint32_t v)
{
    uint8_t t[4];
    ch_wr32(t, v);
    ch_buf_put(b, t, 4);
}

void ch_buf_align(ch_buf *b, size_t align)
{
    size_t rem = b->len % align;
    if (rem)
        ch_buf_zero(b, align - rem);
}

uint16_t ch_rd16(const uint8_t *p) { return (uint16_t)((p[0] << 8) | p[1]); }

uint32_t ch_rd32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

void ch_wr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

void ch_wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

int ch_read_file(const char *path, ch_buf *out)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    ch_buf_init(out);
    uint8_t chunk[65536];
    size_t n;
    while ((n = fread(chunk, 1, sizeof chunk, f)) > 0)
        ch_buf_put(out, chunk, n);
    int err = ferror(f);
    fclose(f);
    return err ? -1 : 0;
}

int ch_write_file(const char *path, const void *data, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return -1;
    size_t w = n ? fwrite(data, 1, n, f) : 0;
    int bad = (w != n);
    if (fclose(f) != 0)
        bad = 1;
    return bad ? -1 : 0;
}

FILE *ch_create_new(const char *path)
{
    FILE *f;
    int fd = -1;
#ifdef _WIN32
    int err = _sopen_s(&fd, path, _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _SH_DENYRW, _S_IREAD | _S_IWRITE);
    if (err != 0) {
        errno = err;
        return NULL;
    }
    f = _fdopen(fd, "wb");
    if (!f)
        _close(fd);
#else
    fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0)
        return NULL;
    f = fdopen(fd, "wb");
    if (!f)
        close(fd);
#endif
    return f;
}

static int is_sep(char c)
{
#ifdef _WIN32
    return c == '/' || c == '\\';
#else
    return c == '/';
#endif
}

int ch_path_is_absolute(const char *path)
{
#ifdef _WIN32
    if (path[0] && path[1] == ':')
        return 1;
#endif
    return is_sep(path[0]);
}

int ch_path_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

int ch_mkdirs(const char *path)
{
    char *p = ch_xstrdup(path);
    size_t n = strlen(p);
    int rc = 0;
    for (size_t i = 1; i <= n && rc == 0; i++) {
        if (i < n && !is_sep(p[i]))
            continue;
        char c = p[i];
        p[i] = '\0';
        if (!ch_path_exists(p) && mkdir_one(p) != 0 && errno != EEXIST)
            rc = -1;
        p[i] = c;
    }
    free(p);
    return rc;
}

char *ch_path_join(const char *dir, const char *rel)
{
    size_t a = strlen(dir), b = strlen(rel);
    char *r = (char *)ch_xmalloc(a + b + 2);
    memcpy(r, dir, a);
    size_t k = a;
    if (k && !is_sep(r[k - 1]))
        r[k++] = '/';
    memcpy(r + k, rel, b + 1);
    return r;
}

/* Lexical normalisation of an absolute path: drops "." and resolves ".." (as pathlib's resolve()
 * does for paths without symlinks; the tools only use it to find a manifest's parent folders). */
static void normalise(char *p)
{
    char *out = p;
    const char *in = p;
    size_t root = 0;
#ifdef _WIN32
    if (in[0] && in[1] == ':') {
        out[0] = in[0];
        out[1] = ':';
        out += 2;
        in += 2;
        root = 2;
    }
#endif
    if (is_sep(*in)) {
        *out++ = '/';
        in++;
        root++;
    }
    char *base = p;
    while (*in) {
        while (is_sep(*in))
            in++;
        if (!*in)
            break;
        const char *s = in;
        while (*in && !is_sep(*in))
            in++;
        size_t n = (size_t)(in - s);
        if (n == 1 && s[0] == '.')
            continue;
        if (n == 2 && s[0] == '.' && s[1] == '.') {
            while (out > base + root && !is_sep(out[-1]))
                out--;
            if (out > base + root)
                out--;
            continue;
        }
        if (out > base + root && !is_sep(out[-1]))
            *out++ = '/';
        memmove(out, s, n);
        out += n;
    }
    *out = '\0';
}

char *ch_abspath(const char *path)
{
    /* Path.resolve() semantics (goldenpatch.c header): resolve symlinks where the path
     * exists, absolute-path fallback otherwise. POSIX realpath() does both; MSVC
     * _fullpath() is lexical only — symlinks/reparse points stay unresolved (documented
     * shortfall). A missing or failed resolution falls back to the lexical absolute path;
     * the result is normalised either way. */
    char *r = NULL;
#ifdef _WIN32
    /* Only relative paths go through _fullpath: it would also drive-qualify an absolute path
     * ("/a/b" -> "D:\a\b"), which changed ch_abspath's result for absolute paths on Windows
     * (unit_coplandhost, Windows CI on fa628d8). An absolute path stays lexical, as before
     * d02036c; _fullpath does no symlink resolution anyway. */
    if (!ch_path_is_absolute(path))
        r = _fullpath(NULL, path, 0);
#else
    r = realpath(path, NULL);
#endif
    if (!r) {
        if (ch_path_is_absolute(path)) {
            r = ch_xstrdup(path);
        } else {
            char cwd[4096];
            if (!getcwd(cwd, sizeof cwd))
                ch_die("cannot read the current directory: %s", strerror(errno));
            r = ch_path_join(cwd, path);
        }
    }
    normalise(r);
    return r;
}

char *ch_dirname(const char *path)
{
    char *r = ch_xstrdup(path);
    size_t n = strlen(r);
    while (n > 1 && is_sep(r[n - 1]))
        r[--n] = '\0';
    while (n > 0 && !is_sep(r[n - 1]))
        n--;
    if (n == 0) {
        /* No separator left: the parent is ".". This also covers the empty path, and the copy
         * made for "" is a single byte, so it cannot hold "." — free it and return a fresh
         * two-byte copy instead (2026-12-15 repository review, RV-08: the old strcpy wrote two bytes into
         * that one-byte block; reachable via enduserpatch --out ""). */
        free(r);
        return ch_xstrdup(".");
    }
    while (n > 1 && is_sep(r[n - 1]))
        n--;
    r[n] = '\0';
    return r;
}

const char *ch_basename(const char *path)
{
    const char *b = path;
    for (const char *s = path; *s; s++)
        if (is_sep(*s))
            b = s + 1;
    return b;
}

const char *ch_thousands(unsigned long long v)
{
    static char out[40];
    char tmp[32];
    int n = snprintf(tmp, sizeof tmp, "%llu", v);
    int o = 0;
    for (int i = 0; i < n; i++) {
        if (i && (n - i) % 3 == 0)
            out[o++] = ',';
        out[o++] = tmp[i];
    }
    out[o] = '\0';
    return out;
}

static int cmp_name(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

void ch_free_names(char **names, long n)
{
    for (long i = 0; names && i < n; i++)
        free(names[i]);
    free(names);
}

long ch_list_dir(const char *dir, char ***names)
{
    size_t n = 0, cap = 16;
    char **v = (char **)ch_xmalloc_array(cap, sizeof *v);
#ifdef _WIN32
    char *pat = ch_path_join(dir, "*");
    struct _finddata_t fd;
    intptr_t h = _findfirst(pat, &fd);
    free(pat);
    if (h == -1) {
        free(v);
        return -1;
    }
    do {
        const char *e = fd.name;
#else
    DIR *d = opendir(dir);
    if (!d) {
        free(v);
        return -1;
    }
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        const char *e = de->d_name;
#endif
        if (strcmp(e, ".") == 0 || strcmp(e, "..") == 0)
            continue;
        if (n == cap) {
            cap *= 2;
            v = (char **)ch_xrealloc(v, cap * sizeof *v);
        }
        v[n++] = ch_xstrdup(e);
#ifdef _WIN32
    } while (_findnext(h, &fd) == 0);
    _findclose(h);
#else
    }
    closedir(d);
#endif
    qsort(v, n, sizeof *v, cmp_name);
    *names = v;
    return (long)n;
}
