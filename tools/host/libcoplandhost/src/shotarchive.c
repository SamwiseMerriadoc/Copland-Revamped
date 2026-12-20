/*
 * shotarchive.c — libcoplandhost: screenshot archive (ADR-0009 Phase 4, second `cstd` slice; Claude,
 * 2026-12-19). Port of tools/screenshots/screenshot_archive.py; see include/coplandhost/shotarchive.h.
 *
 * Port notes:
 *   - The index is appended under flock(LOCK_EX), as the reference does, so the Python harness and C code
 *     running side by side during the transition lock the same way (on Linux flock and fcntl locks do not
 *     see each other).
 *   - CSV quoting as Python's csv module (QUOTE_MINIMAL, "\n" line ends): a field holding a comma, a double
 *     quote, CR or LF is quoted, with quotes doubled.
 *   - The copy keeps the mode and the access and modification times (shutil.copy2).
 *   - The process start stamp is taken at the first call (the reference takes it at import).
 *   - Stem and suffix follow pathlib: the suffix starts at the last '.', unless that dot is the first or
 *     the last character of the name.
 */
#define _DEFAULT_SOURCE 1 /* flock, realpath (glibc) */
#define _DARWIN_C_SOURCE 1
#include <coplandhost/shotarchive.h>

#include <coplandhost/sha256.h>

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static const char *g_png_for_msg;

static int fail(const char *fmt, ...)
{
    va_list ap;
    fprintf(stderr, "[screenshot_archive] WARNING: could not archive %s: ", g_png_for_msg);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    return -1;
}

static int file_sha256_hex(const char *path, char hex[65])
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    ch_sha256_ctx c;
    ch_sha256_init(&c);
    unsigned char buf[65536];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0)
        ch_sha256_update(&c, buf, n);
    int err = ferror(f);
    fclose(f);
    if (err)
        return -1;
    uint8_t d[CH_SHA256_DIGEST_SIZE];
    ch_sha256_final(&c, d);
    static const char hx[] = "0123456789abcdef";
    for (unsigned i = 0; i < CH_SHA256_DIGEST_SIZE; i++) {
        hex[2 * i] = hx[d[i] >> 4];
        hex[2 * i + 1] = hx[d[i] & 15];
    }
    hex[64] = 0;
    return 0;
}

/* snprintf into an array; true when the text did not fit. */
#define FMT(buf, ...) ((size_t)snprintf((buf), sizeof(buf), __VA_ARGS__) >= sizeof(buf))

static int exists(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0;
}

static int is_stamp(const char *s)
{
    for (int i = 0; i < 15; i++) {
        char c = s[i];
        if (i == 8 ? c != '_' : !(c >= '0' && c <= '9'))
            return 0;
    }
    return 1;
}

/* Copies the last path component that ends at p[end) (exclusive) into out. */
static void component_before(const char *p, size_t end, char *out, size_t cap)
{
    size_t b = end;
    while (b > 0 && p[b - 1] != '/')
        b--;
    size_t n = end - b < cap - 1 ? end - b : cap - 1;
    memcpy(out, p + b, n);
    out[n] = 0;
}

static const char *find_machine(const char *s)
{
    const char *a = strstr(s, "pm7500"), *b = strstr(s, "pmg3dt");
    if (a && (!b || a < b))
        return "pm7500";
    return b ? "pmg3dt" : NULL;
}

static int mkdirs(char *path)
{
    for (char *p = path + 1; *p; p++) {
        if (*p != '/')
            continue;
        *p = 0;
        int r = mkdir(path, 0777);
        *p = '/';
        if (r != 0 && errno != EEXIST)
            return -1;
    }
    if (mkdir(path, 0777) != 0 && errno != EEXIST)
        return -1;
    return 0;
}

static int copy_file(const char *src, const char *dst)
{
    struct stat st;
    if (stat(src, &st) != 0)
        return -1;
    FILE *in = fopen(src, "rb");
    if (!in)
        return -1;
    FILE *out = fopen(dst, "wb");
    if (!out) {
        fclose(in);
        return -1;
    }
    unsigned char buf[65536];
    size_t n;
    int ok = 1;
    while ((n = fread(buf, 1, sizeof buf, in)) > 0)
        if (fwrite(buf, 1, n, out) != n)
            ok = 0;
    if (ferror(in))
        ok = 0;
    fclose(in);
    if (fclose(out) != 0)
        ok = 0;
    if (!ok)
        return -1;
    (void)chmod(dst, st.st_mode & 07777);
    struct timespec ts[2];
#ifdef __APPLE__
    ts[0] = st.st_atimespec;
    ts[1] = st.st_mtimespec;
#else
    ts[0] = st.st_atim;
    ts[1] = st.st_mtim;
#endif
    (void)utimensat(AT_FDCWD, dst, ts, 0);
    return 0;
}

static void csv_field(FILE *f, const char *s, int last)
{
    if (!s)
        s = "";
    if (strpbrk(s, ",\"\r\n")) {
        fputc('"', f);
        for (; *s; s++) {
            if (*s == '"')
                fputc('"', f);
            fputc(*s, f);
        }
        fputc('"', f);
    } else {
        fputs(s, f);
    }
    fputc(last ? '\n' : ',', f);
}

int ch_shot_archive(const char *png, const char *run_id, const char *machine, const ch_shot_meta *meta,
                    const char *root, const char *workspace, char *dest, size_t dest_cap)
{
    static char stamp[16];
    const char *off = getenv("COPLAND_NO_SCREENSHOT_ARCHIVE");
    if (off && strcmp(off, "1") == 0)
        return 0;
    if (!stamp[0]) {
        time_t now = time(NULL);
        struct tm tmv;
        localtime_r(&now, &tmv);
        strftime(stamp, sizeof stamp, "%Y%m%d_%H%M%S", &tmv);
    }
    g_png_for_msg = png ? png : "(null)";
    char src[PATH_MAX];
    struct stat st;
    if (!png || !realpath(png, src) || stat(src, &st) != 0 || !S_ISREG(st.st_mode))
        return 0;

    char run[512], tmp[256];
    if (run_id && *run_id) {
        if (FMT(run, "%s", run_id))
            return fail("run name too long");
    } else {
        size_t slash = strrchr(src, '/') - src;
        component_before(src, slash, tmp, sizeof tmp);
        if (strcmp(tmp, "screenshots") == 0 && slash > 0) {
            size_t up = slash - 1;
            while (up > 0 && src[up] != '/')
                up--;
            component_before(src, up, tmp, sizeof tmp);
        }
        if (FMT(run, "%s", tmp))
            return fail("run name too long");
    }
    if (strlen(run) < 15 || !is_stamp(run)) {
        char t2[sizeof run];
        if (FMT(t2, "%s_%s", stamp, run))
            return fail("run name too long");
        memcpy(run, t2, sizeof run);
    }
    if (!machine || !*machine) {
        machine = find_machine(run);
        if (!machine)
            machine = find_machine(src);
        if (!machine)
            machine = "unknown";
    }
    char folder[600];
    if (strstr(run, machine) ? FMT(folder, "%s", run) : FMT(folder, "%s_%s", run, machine))
        return fail("run name too long");
    char date[11];
    if (FMT(date, "%.4s-%.2s-%.2s", run, run + 4, run + 6))
        return fail("bad run stamp");

    const char *env_root = getenv("COPLAND_SCREENSHOT_ROOT");
    if (env_root && *env_root)
        root = env_root;
    if (!root || !*root)
        return fail("no screenshots root");
    char dir[PATH_MAX];
    if (FMT(dir, "%s/%s/%s", root, date, folder))
        return fail("path too long");
    if (mkdirs(dir) != 0)
        return fail("mkdir %s: %s", dir, strerror(errno));

    char digest[65], other[65];
    if (file_sha256_hex(src, digest) != 0)
        return fail("read %s: %s", src, strerror(errno));
    const char *name = strrchr(src, '/') + 1;
    size_t nlen = strlen(name);
    const char *dot = strrchr(name, '.');
    size_t stem_len = (dot && dot > name && (size_t)(dot - name) < nlen - 1) ? (size_t)(dot - name) : nlen;
    const char *suffix = name + stem_len;

    char path[PATH_MAX];
    if (FMT(path, "%s/%s", dir, name))
        return fail("path too long");
    for (int n = 2; exists(path); n++) {
        if (file_sha256_hex(path, other) != 0)
            return fail("read %s: %s", path, strerror(errno));
        if (strcmp(other, digest) == 0)
            break; /* identical file already archived under this name */
        if (FMT(path, "%s/%.*s_%d%s", dir, (int)stem_len, name, n, suffix))
            return fail("path too long");
    }
    if (dest && dest_cap)
        snprintf(dest, dest_cap, "%s", path);
    if (exists(path))
        return 1;
    if (copy_file(src, path) != 0)
        return fail("copy to %s: %s", path, strerror(errno));

    const char *source = src;
    size_t wl = workspace ? strlen(workspace) : 0;
    while (wl > 1 && workspace[wl - 1] == '/')
        wl--;
    if (wl && strncmp(src, workspace, wl) == 0 && src[wl] == '/')
        source = src + wl + 1;
    char file[PATH_MAX];
    if (FMT(file, "%s/%s/%s", date, folder, strrchr(path, '/') + 1))
        return fail("path too long");

    char index[PATH_MAX];
    if (FMT(index, "%s/index.csv", root))
        return fail("path too long");
    FILE *f = fopen(index, "a+");
    if (!f)
        return fail("open %s: %s", index, strerror(errno));
    if (flock(fileno(f), LOCK_EX) != 0) {
        fclose(f);
        return fail("lock %s: %s", index, strerror(errno));
    }
    struct stat ist;
    int empty = fstat(fileno(f), &ist) == 0 && ist.st_size == 0;
    if (empty)
        fputs("date,run,machine,cpu,ram_mb,verdict,file,source,sha256\n", f);
    csv_field(f, date, 0);
    csv_field(f, folder, 0);
    csv_field(f, machine, 0);
    csv_field(f, meta ? meta->cpu : NULL, 0);
    csv_field(f, meta ? meta->ram_mb : NULL, 0);
    csv_field(f, meta ? meta->verdict : NULL, 0);
    csv_field(f, file, 0);
    csv_field(f, source, 0);
    csv_field(f, digest, 1);
    int werr = fflush(f) != 0;
    flock(fileno(f), LOCK_UN);
    if (fclose(f) != 0 || werr)
        return fail("write %s", index);
    return 1;
}
