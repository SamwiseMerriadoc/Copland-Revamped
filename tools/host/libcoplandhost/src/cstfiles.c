/* cstfiles.c — libcoplandhost: see include/coplandhost/cstfiles.h. */
#define _DEFAULT_SOURCE 1 /* mkdtemp (glibc) */
#define _DARWIN_C_SOURCE 1
#include <coplandhost/cstfiles.h>

#include <coplandhost/sha256.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

int ch_on_path(const char *name)
{
    const char *path = getenv("PATH");
    while (path && *path) {
        size_t n = strcspn(path, ":");
        char full[4096];
        struct stat st;
        if (n && snprintf(full, sizeof full, "%.*s/%s", (int)n, path, name) < (int)sizeof full &&
            stat(full, &st) == 0 && S_ISREG(st.st_mode) && access(full, X_OK) == 0)
            return 1;
        path += n;
        if (*path == ':')
            path++;
    }
    return 0;
}

int ch_proc_run(const char *const *argv, const char *home, ch_buf *out, ch_buf *errout)
{
    return ch_proc_run_limited(argv, home, out, errout, 0);
}

static double seconds_now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

int ch_proc_run_limited(const char *const *argv, const char *home, ch_buf *out, ch_buf *errout,
                        double seconds)
{
    int po[2] = { -1, -1 }, pe[2] = { -1, -1 };
    struct pollfd fds[2];
    ch_buf *sink[2];
    pid_t pid;
    int st = 0, open_fds = 0, i, bad = 0;
    double end = seconds > 0 ? seconds_now() + seconds : 0;
    fflush(NULL);
    if ((out && pipe(po) != 0) || (errout && pipe(pe) != 0)) {
        bad = 1;
        pid = -1;
    } else {
        pid = fork();
    }
    if (pid == 0) {
        if (out) {
            dup2(po[1], 1);
            close(po[0]);
            close(po[1]);
        }
        if (errout) {
            dup2(pe[1], 2);
            close(pe[0]);
            close(pe[1]);
        }
        if (home && setenv("HOME", home, 1) != 0)
            _exit(127);
        execvp(argv[0], (char *const *)argv);
        fprintf(stderr, "%s: %s\n", argv[0], strerror(errno));
        _exit(127);
    }
    if (po[1] >= 0)
        close(po[1]);
    if (pe[1] >= 0)
        close(pe[1]);
    fds[0].fd = po[0];
    fds[1].fd = pe[0];
    sink[0] = out;
    sink[1] = errout;
    for (i = 0; i < 2; i++) {
        fds[i].events = POLLIN;
        if (fds[i].fd >= 0)
            open_fds++;
    }
    while (pid > 0 && open_fds > 0) {
        if (end > 0 && seconds_now() >= end) {
            kill(pid, SIGKILL);
            bad = 1;
            break;
        }
        if (poll(fds, 2, end > 0 ? 100 : -1) < 0) {
            if (errno == EINTR)
                continue;
            bad = 1;
            break;
        }
        for (i = 0; i < 2; i++) {
            uint8_t tmp[4096];
            ssize_t n;
            if (fds[i].fd < 0 || !(fds[i].revents & (POLLIN | POLLHUP | POLLERR)))
                continue;
            n = read(fds[i].fd, tmp, sizeof tmp);
            if (n > 0) {
                ch_buf_put(sink[i], tmp, (size_t)n);
            } else if (n == 0 || errno != EINTR) {
                if (n < 0)
                    bad = 1;
                close(fds[i].fd);
                fds[i].fd = -1;
                open_fds--;
            }
        }
    }
    for (i = 0; i < 2; i++)
        if (fds[i].fd >= 0)
            close(fds[i].fd);
    if (pid <= 0)
        return -1;
    for (;;) {
        pid_t w = waitpid(pid, &st, end > 0 ? WNOHANG : 0);
        if (w == pid)
            break;
        if (w < 0 && errno != EINTR)
            return -1;
        if (end > 0 && seconds_now() >= end) {
            kill(pid, SIGKILL);
            bad = 1;
            end = 0; /* now wait for it */
        } else if (w == 0) {
            usleep(10000);
        }
    }
    if (bad)
        return -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
}

int ch_sha256_path(const char *path, char out[65])
{
    static const char hx[] = "0123456789abcdef";
    ch_sha256_ctx ctx;
    uint8_t dig[CH_SHA256_DIGEST_SIZE], *blk;
    struct stat st;
    size_t got, cap = 1u << 20;
    FILE *f;
    int i, bad;
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode) || (f = fopen(path, "rb")) == NULL)
        return -1;
    blk = (uint8_t *)ch_xmalloc(cap);
    ch_sha256_init(&ctx);
    while ((got = fread(blk, 1, cap, f)) > 0)
        ch_sha256_update(&ctx, blk, got);
    bad = ferror(f);
    fclose(f);
    free(blk);
    if (bad)
        return -1;
    ch_sha256_final(&ctx, dig);
    for (i = 0; i < 32; i++) {
        out[2 * i] = hx[dig[i] >> 4];
        out[2 * i + 1] = hx[dig[i] & 15];
    }
    out[64] = 0;
    return 0;
}

int ch_cst_make_run_dir(const char *runs_dir, const char *stamp, const char *name, char *out, size_t cap)
{
    int n;
    if (ch_mkdirs(runs_dir) != 0)
        return -1;
    for (n = 1; n < 1000; n++) {
        int len = n == 1 ? snprintf(out, cap, "%s/%s_%s", runs_dir, stamp, name)
                         : snprintf(out, cap, "%s/%s_%s_%d", runs_dir, stamp, name, n);
        if (len < 0 || (size_t)len >= cap) {
            errno = ENAMETOOLONG;
            return -1;
        }
        if (mkdir(out, 0777) == 0)
            return 0;
        if (errno != EEXIST)
            return -1;
    }
    return -1;
}

/* git's answer without the surrounding white space; 0 when it succeeded */
static int git_out(const char *repo, const char *a, const char *b, const char *c, char *out, size_t cap)
{
    const char *argv[8];
    ch_buf o, e;
    size_t n;
    int rc;
    argv[0] = "git";
    argv[1] = "-C";
    argv[2] = repo;
    argv[3] = a;
    argv[4] = b;
    argv[5] = c;
    argv[6] = NULL;
    ch_buf_init(&o);
    ch_buf_init(&e);
    rc = ch_proc_run(argv, NULL, &o, &e);
    n = o.len;
    while (n && (o.p[n - 1] == '\n' || o.p[n - 1] == '\r' || o.p[n - 1] == ' '))
        n--;
    snprintf(out, cap, "%.*s", (int)n, n ? (const char *)o.p : "");
    ch_buf_free(&o);
    ch_buf_free(&e);
    return rc == 0 ? 0 : -1;
}

void ch_cst_git(const char *repo, char commit[64], char branch[256], int *dirty)
{
    char status[16];
    if (git_out(repo, "rev-parse", "HEAD", NULL, commit, 64) != 0)
        commit[0] = 0;
    if (git_out(repo, "rev-parse", "--abbrev-ref", "HEAD", branch, 256) != 0)
        branch[0] = 0;
    if (git_out(repo, "status", "--porcelain", "--untracked-files=no", status, sizeof status) != 0)
        *dirty = -1;
    else
        *dirty = status[0] != 0;
}

int ch_cst_read_results(const char *image, const char *scratch_dir, ch_buf *out)
{
    char home[4096], cwd_file[4200];
    const char *mount[] = { "hmount", image, "1", NULL };
    const char *copy[] = { "hcopy", "-t", ":Mac OS Folder:Startup Items:CST Results", "-", NULL };
    const char *umount[] = { "humount", NULL };
    ch_buf o, e;
    int rc;
    if (snprintf(home, sizeof home, "%s/hfs.XXXXXX", scratch_dir) >= (int)sizeof home || !mkdtemp(home))
        return -1;
    ch_buf_init(&o);
    ch_buf_init(&e);
    rc = ch_proc_run(mount, home, &o, &e);
    if (rc == 0) {
        o.len = 0;
        rc = ch_proc_run(copy, home, &o, &e);
        if (rc == 0)
            ch_buf_put(out, o.p, o.len);
    }
    o.len = 0;
    ch_proc_run(umount, home, &o, &e);
    ch_buf_free(&o);
    ch_buf_free(&e);
    snprintf(cwd_file, sizeof cwd_file, "%s/.hcwd", home);
    unlink(cwd_file);
    rmdir(home);
    return rc == 0 ? 0 : -1;
}

/* zstd -q -t, then the frame's decompressed size against size; 0, or -1 with the reason in r->error */
static int compress_verified(const char *path, unsigned long long size, ch_cst_retained *r)
{
    const char *pack[] = { "zstd", "-q", "-f", "-12", "--long=27", "-T2", path, "-o", r->kept, NULL };
    const char *test[] = { "zstd", "-q", "-t", "--long=27", r->kept, NULL };
    const char *list[] = { "zstd", "-l", "-v", r->kept, NULL };
    ch_buf o, e, plain;
    char want[64];
    const char *line;
    size_t i;
    int rc, ok = 0;
    if ((rc = ch_proc_run(pack, NULL, NULL, NULL)) != 0 || (rc = ch_proc_run(test, NULL, NULL, NULL)) != 0) {
        snprintf(r->error, sizeof r->error, "CalledProcessError: zstd returned %d", rc);
        return -1;
    }
    ch_buf_init(&o);
    ch_buf_init(&e);
    ch_buf_init(&plain);
    ch_proc_run(list, NULL, &o, &e);
    for (i = 0; i < o.len; i++)
        if (o.p[i] != ',')
            ch_buf_u8(&plain, o.p[i]);
    ch_buf_u8(&plain, 0);
    snprintf(want, sizeof want, "(%llu B)", size);
    line = strstr((const char *)plain.p, "Decompressed Size:");
    if (line) {
        size_t n = strcspn(line, "\n"), w = strlen(want);
        ok = n >= w && memcmp(line + n - w, want, w) == 0;
    }
    ch_buf_free(&o);
    ch_buf_free(&e);
    ch_buf_free(&plain);
    if (!ok) {
        snprintf(r->error, sizeof r->error, "RuntimeError: decompressed size does not match %llu B", size);
        return -1;
    }
    if (unlink(path) != 0) {
        snprintf(r->error, sizeof r->error, "OSError: %s", strerror(errno));
        return -1;
    }
    return 0;
}

void ch_cst_retain_disk(const char *path, int keep, ch_cst_retained *r)
{
    struct stat st;
    memset(r, 0, sizeof *r);
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode))
        return;
    snprintf(r->disk, sizeof r->disk, "%s", path);
    snprintf(r->kept, sizeof r->kept, "%s.zst", path);
    r->rec.present = 1;
    r->rec.disk = r->disk;
    r->rec.size = (unsigned long long)st.st_size;
    if (ch_sha256_path(path, r->sha) == 0)
        r->rec.sha256 = r->sha;
    if (keep && ch_on_path("zstd")) {
        if (compress_verified(path, r->rec.size, r) == 0)
            r->rec.kept = r->kept;
        else
            r->rec.error = r->error;
    } else if (keep) {
        r->rec.kept = r->disk;
        r->rec.note = "zstd not found: kept uncompressed";
    } else if (unlink(path) == 0) {
        r->rec.deleted = 1;
    } else {
        snprintf(r->error, sizeof r->error, "OSError: %s", strerror(errno));
        r->rec.error = r->error;
    }
}

int ch_write_file_atomic(const char *path, const void *data, size_t n)
{
    char tmp[4200];
    int saved;
    if (snprintf(tmp, sizeof tmp, "%s.tmp", path) >= (int)sizeof tmp) {
        errno = ENAMETOOLONG;
        return -1;
    }
    errno = 0;
    if (ch_write_file(tmp, data, n) == 0 && rename(tmp, path) == 0)
        return 0;
    saved = errno ? errno : EIO;
    unlink(tmp);
    errno = saved;
    return -1;
}
