/*
 * emusession.c — libcoplandhost: the DingusPPC session; see include/coplandhost/emusession.h. Moved out of
 * tools/host/copland_play/copland_play.c so that cstd runs the same start-up.
 */
#define _DEFAULT_SOURCE 1
#include <coplandhost/emusession.h>

#include <coplandhost/buf.h>
#include <coplandhost/hfs.h>
#include <coplandhost/sha256.h>
#include <copland_play/bootwords.h>

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#include <sys/syscall.h>
#endif

static void say(ch_emu_session *s, const char *fmt, ...)
{
    char line[4096];
    va_list ap;
    if (!s->log)
        return;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    s->log(s->user, line);
}

static double mono(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static void console_error(void *user, const char *msg)
{
    ch_emu_session *s = (ch_emu_session *)user;
    say(s, "%s", msg);
}

void ch_emu_session_init(ch_emu_session *s, const volatile sig_atomic_t *stop,
                         int (*on_llnub)(void *user, const uint8_t *d, size_t n), void *user)
{
    memset(s, 0, sizeof *s);
    s->child = -1;
    s->sock = -1;
    s->user = user;
    ch_console_ring_init(&s->ring);
    s->ctx.fd = -1;
    s->ctx.ring = &s->ring;
    s->ctx.stop = stop;
    s->ctx.on_llnub = on_llnub;
    s->ctx.llnub_user = user;
    s->ctx.on_error = console_error;
    s->ctx.error_user = s;
}

/* ------------------------------------------------------------- process */

static int same_name(const char *a, const char *b)
{
    size_t n = strcspn(a, "=");
    return strncmp(a, b, n) == 0 && b[n] == '=';
}

char **ch_emu_build_env(const char *const *set, size_t nset, const char *const *defaults, size_t ndefaults)
{
    extern char **environ;
    size_t count = 0, n = 0, i;
    char **e, **envp;
    for (e = environ; *e; e++)
        count++;
    envp = (char **)ch_xmalloc_array(count + nset + ndefaults + 1, sizeof *envp);
    for (e = environ; *e; e++) {
        int drop = strncmp(*e, "WAYLAND_DISPLAY=", 16) == 0;
        for (i = 0; i < nset && !drop; i++)
            drop = same_name(set[i], *e);
        if (!drop)
            envp[n++] = *e;
    }
    for (i = 0; i < nset; i++)
        envp[n++] = (char *)set[i];
    for (i = 0; i < ndefaults; i++) {
        size_t k;
        int found = 0;
        for (k = 0; k < n && !found; k++)
            found = same_name(defaults[i], envp[k]);
        if (!found)
            envp[n++] = (char *)defaults[i];
    }
    envp[n] = NULL;
    return envp;
}

void ch_emu_child_setup(int keep)
{
    long fd, max;
    signal(SIGPIPE, SIG_DFL);
    if (keep >= 0 && keep != 3 && dup2(keep, 3) == 3) { /* the caller moved it itself if this fails */
        close(keep);
        keep = 3;
        fcntl(keep, F_SETFD, FD_CLOEXEC);
    }
#if defined(__linux__) && defined(SYS_close_range)
    if (syscall(SYS_close_range, keep == 3 ? 4u : 3u, ~0u, 0u) == 0)
        return;
#endif
    max = sysconf(_SC_OPEN_MAX);
    if (max < 0 || max > 65536)
        max = 65536;
    for (fd = keep == 3 ? 4 : 3; fd < max; fd++)
        close((int)fd);
}

int ch_emu_spawn(ch_emu_session *s, const char *const *argv, char *const *envp, const char *workdir,
                 const char *errlog)
{
    pid_t parent = getpid();
    pid_t pid = fork();
    if (pid < 0)
        return -1;
    if (pid == 0) {
        int devnull = open("/dev/null", O_RDWR);
        int errf = open(errlog, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (devnull < 0 || errf < 0)
            _exit(127);
        dup2(devnull, 0);
        dup2(devnull, 1);
        dup2(errf, 2);
        ch_emu_child_setup(-1);
#ifdef __linux__
        if (s->die_with_parent && (prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || getppid() != parent))
            _exit(127);
#else
        (void)parent;
#endif
        if (chdir(workdir) != 0)
            _exit(127);
        execve(argv[0], (char *const *)argv, envp);
        _exit(127);
    }
    s->child = pid;
    return 0;
}

void ch_emu_stop_child(ch_emu_session *s)
{
    int st;
    double deadline;
    if (s->child <= 0)
        return;
    deadline = mono() + 5.0;
    kill(s->child, SIGTERM);
    for (;;) {
        pid_t w = waitpid(s->child, &st, WNOHANG);
        if (w == s->child || (w < 0 && errno == ECHILD))
            break;
        if (mono() > deadline) {
            kill(s->child, SIGKILL);
            waitpid(s->child, &st, 0);
            break;
        }
        usleep(50000);
    }
    say(s, "emulator reaped (pid %ld)", (long)s->child);
    s->child = -1;
}

/* ------------------------------------------------------------- serial */

/* has the session's emulator ended? It is left for its owner to reap. */
static int child_ended(const ch_emu_session *s)
{
    siginfo_t si;
    if (s->child <= 0)
        return 0;
    memset(&si, 0, sizeof si);
    if (waitid(P_PID, (id_t)s->child, &si, WEXITED | WNOHANG | WNOWAIT) != 0)
        return errno == ECHILD;
    return si.si_pid != 0;
}

int ch_emu_wait_socket(const ch_emu_session *s, const char *path, const char *tag)
{
    char link[96];
    int i, fd = -1;
    snprintf(link, sizeof link, "/tmp/%s_%ld.sock", tag, (long)getpid());
    for (i = 0; i < 120 && fd < 0; i++) {
        if ((s->ctx.stop && *s->ctx.stop) || child_ended(s))
            return -1;
        if (access(path, F_OK) == 0) {
            struct sockaddr_un addr;
            int sk = socket(AF_UNIX, SOCK_STREAM, 0);
            if (sk >= 0) {
                unlink(link); /* stale link from a crashed run */
                if (symlink(path, link) == 0) {
                    memset(&addr, 0, sizeof addr);
                    addr.sun_family = AF_UNIX;
                    snprintf(addr.sun_path, sizeof addr.sun_path, "%s", link);
                    if (connect(sk, (struct sockaddr *)&addr, sizeof addr) == 0)
                        fd = sk;
                    else
                        usleep(50000); /* harness sleeps again after a failed attempt */
                }
                unlink(link);
                if (fd < 0)
                    close(sk);
            }
        }
        if (fd < 0)
            usleep(50000);
    }
    if (fd < 0)
        return -1;
    {
        int fl = fcntl(fd, F_GETFL, 0);
        if (fl >= 0)
            fcntl(fd, F_SETFL, fl | O_NONBLOCK);
        fcntl(fd, F_SETFD, FD_CLOEXEC);
    }
    return fd;
}

void ch_emu_adopt_socket(ch_emu_session *s, int fd)
{
    if (s->sock >= 0)
        close(s->sock);
    s->sock = fd;
    s->ctx.fd = fd;
    s->eof = 0;
}

int ch_emu_connect(ch_emu_session *s, const char *path, const char *tag)
{
    int fd = ch_emu_wait_socket(s, path, tag);
    if (fd < 0)
        return -1;
    ch_emu_adopt_socket(s, fd);
    return 0;
}

int ch_emu_send(ch_emu_session *s, const void *data, size_t n, long delay_us)
{
    int rc = ch_ofconsole_send_paced(s->sock, data, n, delay_us, 5.0);
    if (rc == -1 && s->send_timeout)
        s->send_timeout(s->user, n);
    else if (rc == -2) {
        say(s, "serial write error while typing boot words: %s", strerror(errno));
        s->eof = 1;
    }
    return rc;
}

enum ch_drain_result ch_emu_drain(ch_emu_session *s, double sec, const char *stop_pat, int want_llnub)
{
    enum ch_drain_result r = ch_console_drain(&s->ctx, sec, stop_pat, want_llnub);
    if (r == CH_DRAIN_EOF || r == CH_DRAIN_ERR)
        s->eof = 1;
    return r;
}

enum ch_of_prompt_result ch_emu_wait_prompt(ch_emu_session *s)
{
    ch_console_begin_phase(&s->ctx);
    return ch_console_wait_prompt(&s->ctx, 12.0, "0 > ");
}

/* ------------------------------------------------------------- boot words */

static int stopped(const ch_emu_session *s)
{
    return s->ctx.stop && *s->ctx.stop;
}

/* One Forth line with its "\r". Returns -1 when the line could not be delivered. */
static int forth_line(ch_emu_session *s, const char *ln, long delay_us)
{
    char buf[256];
    size_t n = strlen(ln);
    if (n + 1 >= sizeof buf) {
        say(s, "boot line too long (%lu bytes), skipped", (unsigned long)n);
        return 0;
    }
    memcpy(buf, ln, n);
    buf[n] = '\r';
    return ch_emu_send(s, buf, n + 1, delay_us) == -2 ? -1 : 0;
}

int ch_emu_type_pm7500(ch_emu_session *s)
{
    size_t i;
    say(s, "OF prompt '0 > ' seen; typing P2 boot words");
    for (i = 0; i < ch_boot_p2_forth_n; i++) {
        if (forth_line(s, ch_boot_p2_forth[i], 3000) < 0)
            return -1;
        ch_emu_drain(s, 0.20, NULL, 0);
        if (stopped(s))
            return 2;
    }
    say(s, "P2 words done; typing ofpt script (%lu lines)", (unsigned long)ch_boot_ofpt_n);
    for (i = 0; i < ch_boot_ofpt_n; i++) {
        if (forth_line(s, ch_boot_ofpt[i], 2000) < 0)
            return -1;
        ch_emu_drain(s, 0.04, NULL, 0);
        if (stopped(s))
            return 2;
    }
    ch_emu_drain(s, 0.20, NULL, 0);
    if (ch_emu_send(s, ch_boot_setenv_load_base, strlen(ch_boot_setenv_load_base), 3000) == -2)
        return -1;
    ch_emu_drain(s, 0.25, NULL, 0);
    if (ch_emu_send(s, ch_boot_scsi_try, strlen(ch_boot_scsi_try), 3000) == -2)
        return -1;
    say(s, "boot words complete (setenv load-base + scsi try sent)");
    return 0;
}

/* Lines inside the LEGACY-ROOT-7200 block are typed only for an image that is not a native G3 root. Typing
 * stops after "go", as the harness does. */
int ch_emu_type_gossamer(ch_emu_session *s, int keep_legacy_root)
{
    size_t i;
    say(s, "OF prompt '0 > ' seen; typing Gossamer shim (keep_legacy_root=%d)", keep_legacy_root);
    for (i = 0; i < ch_boot_gossamer_n; i++) {
        const char *ln = ch_boot_gossamer[i];
        if (ch_boot_gossamer_legacy[i] && !keep_legacy_root)
            continue;
        if (forth_line(s, ln, 2000) < 0)
            return -1;
        if (strcmp(ln, "go") == 0) {
            say(s, "shim 'go' typed; boot complete");
            return 0;
        }
        ch_console_begin_phase(&s->ctx); /* per-line drain with stop pattern "0 > " */
        ch_emu_drain(s, strncmp(ln, "load ", 5) == 0 ? 4.0 : 0.15, "0 > ", 0);
        if (stopped(s))
            return 2;
    }
    say(s, "shim ended without a 'go' line (!)");
    return 0;
}

/* ------------------------------------------------------------- images */

/* dst opened for writing and emptied, unless it is the source itself (under another name too: a hard link)
 * or a symbolic link, which may lead anywhere: nothing is truncated before that is known (Rule 15). */
static FILE *open_dst(FILE *fi, const char *src, const char *dst, char *err, size_t errlen)
{
    struct stat a, b;
    FILE *fo = NULL;
    int fd = open(dst, O_WRONLY | O_CREAT | O_NOFOLLOW, 0666);
    if (fd < 0) {
        if (lstat(dst, &b) == 0 && S_ISLNK(b.st_mode))
            snprintf(err, errlen, "refusing to write %s: it is a symbolic link (Rule 15)", dst);
        else
            snprintf(err, errlen, "cannot create %s: %s", dst, strerror(errno));
        return NULL;
    }
    if (fstat(fileno(fi), &a) != 0 || fstat(fd, &b) != 0)
        snprintf(err, errlen, "cannot examine %s: %s", dst, strerror(errno));
    else if (a.st_dev == b.st_dev && a.st_ino == b.st_ino)
        snprintf(err, errlen, "refusing to write %s: it is the source image %s (Rule 15)", dst, src);
    else if (ftruncate(fd, 0) != 0 || !(fo = fdopen(fd, "wb")))
        snprintf(err, errlen, "cannot create %s: %s", dst, strerror(errno));
    if (!fo)
        close(fd);
    return fo;
}

int ch_emu_copy_sha256(const char *src, const char *dst, char out_hex[65], char *err, size_t errlen)
{
    static const char hx[] = "0123456789abcdef";
    ch_sha256_ctx ctx;
    uint8_t dig[CH_SHA256_DIGEST_SIZE];
    size_t cap = 8u << 20, got;
    uint8_t *blk;
    FILE *fi, *fo;
    int i;
    fi = fopen(src, "rb");
    if (!fi) {
        snprintf(err, errlen, "cannot open golden image %s: %s", src, strerror(errno));
        return -1;
    }
    if (!(fo = open_dst(fi, src, dst, err, errlen))) {
        fclose(fi);
        return -1;
    }
    blk = (uint8_t *)ch_xmalloc(cap);
    ch_sha256_init(&ctx);
    while ((got = fread(blk, 1, cap, fi)) > 0) {
        ch_sha256_update(&ctx, blk, got);
        if (fwrite(blk, 1, got, fo) != got) {
            snprintf(err, errlen, "write error on %s: %s", dst, strerror(errno));
            fclose(fi);
            fclose(fo);
            unlink(dst); /* never leave a truncated destination behind */
            free(blk);
            return -1;
        }
    }
    free(blk);
    if (ferror(fi)) {
        snprintf(err, errlen, "read error on %s: %s", src, strerror(errno));
        fclose(fi);
        fclose(fo);
        unlink(dst);
        return -1;
    }
    fclose(fi);
    if (fclose(fo) != 0) {
        snprintf(err, errlen, "close error on %s: %s", dst, strerror(errno));
        unlink(dst);
        return -1;
    }
    ch_sha256_final(&ctx, dig);
    for (i = 0; i < 32; i++) {
        out_hex[2 * i] = hx[dig[i] >> 4];
        out_hex[2 * i + 1] = hx[dig[i] & 15];
    }
    out_hex[64] = 0;
    return 0;
}

int ch_emu_seed_file(ch_emu_session *s, const char *dst, const ch_emu_seed *cand, size_t n, char *err,
                     size_t errlen)
{
    struct stat st;
    char sha[65];
    size_t i;
    if (stat(dst, &st) == 0) {
        if (st.st_size != 0)
            return 0;
        unlink(dst); /* zero-length leftover from an interrupted copy */
        say(s, "removed zero-length %s (interrupted copy)", dst);
    }
    for (i = 0; i < n; i++) {
        if (!ch_path_exists(cand[i].path))
            continue;
        if (ch_emu_copy_sha256(cand[i].path, dst, sha, err, errlen) != 0)
            return -1;
        say(s, "seeded %s from %s (sha256 %s)", dst, cand[i].label, sha);
        return 0;
    }
    say(s, "no NVRAM/PRAM seed for %s; dingus will zero it", dst);
    return 0;
}

int ch_emu_native_g3_root(ch_emu_session *s, const char *image, size_t needle_len)
{
    static const char suffix[] = ":Hardware Support:PSMotherboard";
    static const char needle[] = "AAPL,Gossamer\0"; /* CH_EMU_G3_NAME_LEN or _PLAY_LEN bytes of it */
    ch_hfs v;
    ch_hfs_file *files = NULL;
    size_t n, sl = sizeof suffix - 1, hits = 0, i;
    const ch_hfs_file *hit = NULL;
    int ok = 0;
    ch_hfs_open(image, &v);
    n = ch_hfs_catalog(&v, &files);
    for (i = 0; i < n; i++) {
        size_t pl = strlen(files[i].path);
        if (pl >= sl && memcmp(files[i].path + pl - sl, suffix, sl) == 0) {
            hits++;
            hit = &files[i];
        }
    }
    if (hits == 1) {
        ch_buf fork;
        ch_buf_init(&fork);
        ch_hfs_read_fork(&v, hit->d_exts, hit->d_lg_len, &fork);
        for (i = 0; !ok && i + needle_len <= fork.len; i++)
            ok = memcmp(fork.p + i, needle, needle_len) == 0;
        ch_buf_free(&fork);
    } else {
        say(s, "warning: %lu catalog files end in '%s'; treating the image as a non-native G3 root "
               "(legacy shim block kept)", (unsigned long)hits, suffix);
    }
    ch_hfs_free_catalog(files, n);
    ch_hfs_close(&v);
    return ok;
}
