/*
 * test_session_code.c — libcoplandhost's emulator session code against stand-ins: this program is also the
 * "Xvfb" and the "emulator" it starts (by argv[0] / argv[1]). No emulator, no X server. Linux (/proc).
 *
 * usage: test_session_code <work directory>
 */
#define _DEFAULT_SOURCE 1
#include <coplandhost/buf.h>
#include <coplandhost/cstfiles.h>
#include <coplandhost/emusession.h>
#include <coplandhost/jsonw.h>
#include <coplandhost/nubinspect.h>

#include <dirent.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static int failures;
#define CHECK(c)                                                                                              \
    do {                                                                                                      \
        if (!(c)) {                                                                                           \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                                      \
            failures++;                                                                                       \
        }                                                                                                     \
    } while (0)

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

/* What a started program finds: its descriptors above 2 and whether SIGPIPE is ignored. */
static void report_self(const char *path)
{
    FILE *f = fopen(path, "w"), *st;
    DIR *d = opendir("/proc/self/fd");
    struct dirent *e;
    char line[256];
    unsigned long long ignored = 0;
    int extra = 0;
    if (!f || !d)
        _exit(2);
    while ((e = readdir(d)) != NULL) {
        int fd = atoi(e->d_name);
        if (e->d_name[0] != '.' && fd > 2 && fd != dirfd(d) && fd != fileno(f))
            extra++;
    }
    closedir(d);
    if ((st = fopen("/proc/self/status", "r")) != NULL) {
        while (fgets(line, sizeof line, st))
            if (strncmp(line, "SigIgn:", 7) == 0)
                ignored = strtoull(line + 7, NULL, 16);
        fclose(st);
    }
    fprintf(f, "%ld %d %d\n", (long)getpid(), extra, (int)(ignored >> (SIGPIPE - 1) & 1));
    fclose(f);
}

static int read_report(const char *path, long *pid, int *extra, int *ignored)
{
    int i, got = 0;
    for (i = 0; i < 100 && got != 3; i++) {
        FILE *f = fopen(path, "r");
        if (f) {
            got = fscanf(f, "%ld %d %d", pid, extra, ignored);
            fclose(f);
        }
        if (got != 3)
            usleep(50000);
    }
    return got == 3;
}

static int gone(long pid)
{
    char path[64], line[512];
    FILE *f;
    int i;
    snprintf(path, sizeof path, "/proc/%ld/stat", pid);
    for (i = 0; i < 40; i++) {
        const char *p;
        if (!(f = fopen(path, "r")))
            return 1;
        p = fgets(line, sizeof line, f) ? strrchr(line, ')') : NULL;
        fclose(f);
        if (p && p[2] == 'Z')
            return 1;
        usleep(50000);
    }
    return 0;
}

static void test_copy(const char *dir)
{
    char *gold = ch_path_join(dir, "gold.img"), *hard = ch_path_join(dir, "hard.img");
    char *soft = ch_path_join(dir, "soft.img"), *other = ch_path_join(dir, "other.img");
    char *fresh = ch_path_join(dir, "fresh.img"), sha[65], err[512];
    const char *refused[3];
    size_t i;
    ch_buf b;
    ch_buf_init(&b);
    unlink(hard);
    unlink(soft);
    unlink(fresh);
    CHECK(ch_write_file(gold, "golden bytes", 12) == 0 && ch_write_file(other, "something else", 14) == 0);
    CHECK(link(gold, hard) == 0 && symlink(other, soft) == 0);
    refused[0] = gold;
    refused[1] = hard;
    refused[2] = soft;
    for (i = 0; i < 3; i++) {
        err[0] = 0;
        CHECK(ch_emu_copy_sha256(gold, refused[i], sha, err, sizeof err) == -1 && strstr(err, "refusing") != NULL);
    }
    b.len = 0;
    CHECK(ch_read_file(gold, &b) == 0 && b.len == 12);
    b.len = 0;
    CHECK(ch_read_file(other, &b) == 0 && b.len == 14);
    CHECK(ch_emu_copy_sha256(gold, fresh, sha, err, sizeof err) == 0);
    b.len = 0;
    CHECK(ch_read_file(fresh, &b) == 0 && b.len == 12);
    ch_buf_free(&b);
    free(gold);
    free(hard);
    free(soft);
    free(other);
    free(fresh);
}

static ch_emu_session s;

static void test_drain_and_wait(const char *dir)
{
    static volatile sig_atomic_t stop;
    char *sock = ch_path_join(dir, "never_there");
    int sv[2];
    double t0;
    pid_t pid;
    ch_emu_session_init(&s, &stop, NULL, NULL);
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    ch_emu_adopt_socket(&s, sv[0]);
    close(sv[1]);
    CHECK(ch_emu_drain(&s, 1.0, NULL, 0) == CH_DRAIN_EOF && s.eof == 1);
    close(s.sock);
    s.sock = -1;

    stop = 1;
    t0 = now();
    CHECK(ch_emu_connect(&s, sock, "tsc_sock") != 0 && now() - t0 < 2.0);
    stop = 0;
    if ((pid = fork()) == 0)
        _exit(0);
    s.child = pid;
    usleep(100000);
    t0 = now();
    CHECK(ch_emu_connect(&s, sock, "tsc_sock") != 0 && now() - t0 < 2.0);
    CHECK(waitpid(pid, NULL, 0) == pid); /* left for its owner to reap */
    s.child = -1;
    free(sock);
}

static void test_children(const char *dir, const char *self)
{
    char *report = ch_path_join(dir, "report"), *bin = ch_path_join(dir, "bin"), *xvfb_name;
    char err[512], *log = ch_path_join(dir, "err.log"), *path = ch_xstrdup(getenv("PATH"));
    const char *argv[4];
    extern char **environ;
    long pid = 0;
    int extra = -1, ignored = -1, held, st;
    pid_t x = -1, mid;

    signal(SIGPIPE, SIG_IGN);
    held = open(log, O_WRONLY | O_CREAT, 0644); /* stands for a lock or a socket, not close-on-exec */
    CHECK(held > 2);
    ch_emu_session_init(&s, NULL, NULL, NULL);
    argv[0] = self;
    argv[1] = "emulator";
    argv[2] = report;
    argv[3] = NULL;
    unlink(report);
    CHECK(ch_emu_spawn(&s, argv, environ, dir, log) == 0);
    CHECK(read_report(report, &pid, &extra, &ignored) && extra == 0 && ignored == 0);
    ch_emu_stop_child(&s);

    CHECK(ch_mkdirs(bin) == 0);
    xvfb_name = ch_path_join(bin, "Xvfb");
    unlink(xvfb_name);
    CHECK(symlink(self, xvfb_name) == 0);
    setenv("PATH", bin, 1);
    setenv("FAKE_XVFB_REPORT", report, 1);

    /* its parent is killed: the server it started dies too */
    unlink(report);
    if ((mid = fork()) == 0) {
        pid_t started = -1;
        if (ch_emu_ensure_xvfb(":987", &started, err, sizeof err) != 0)
            _exit(3);
        raise(SIGKILL);
    }
    CHECK(mid > 0 && waitpid(mid, &st, 0) == mid && WIFSIGNALED(st));
    CHECK(read_report(report, &pid, &extra, &ignored) && extra == 0 && ignored == 0);
    CHECK(pid > 0 && gone(pid));
    if (pid > 0 && !gone(pid))
        kill((pid_t)pid, SIGKILL);

    setenv("FAKE_XVFB_EXIT", "1", 1);
    err[0] = 0;
    CHECK(ch_emu_ensure_xvfb(":988", &x, err, sizeof err) == -1 && strstr(err, "ended at once") != NULL);
    ch_emu_stop_xvfb(&x);
    unsetenv("FAKE_XVFB_EXIT");
    setenv("PATH", "/nonexistent", 1);
    x = -1;
    err[0] = 0;
    CHECK(ch_emu_ensure_xvfb(":989", &x, err, sizeof err) == -1 && strstr(err, "cannot start Xvfb") != NULL);
    ch_emu_stop_xvfb(&x);
    setenv("PATH", path, 1);
    close(held);
    free(xvfb_name);
    free(report);
    free(bin);
    free(log);
    free(path);
}

static int nsent;
static uint16_t sent[2][64];
static int capture_no, count[2];

static void nub_send(void *u, uint16_t seq, uint16_t op, const uint8_t *body, size_t n)
{
    (void)u;
    (void)op;
    (void)body;
    (void)n;
    nsent++;
    if (count[capture_no] < 64)
        sent[capture_no][count[capture_no]++] = seq;
}

static int nub_recv(void *u, const uint8_t **p, size_t *n)
{
    (void)u;
    (void)p;
    (void)n;
    return 0; /* no reply: the capture gives up */
}

static void test_capture_and_json(void)
{
    ch_nub_io io = { nub_send, nub_recv, NULL };
    uint8_t pay[64] = { 0 };
    ch_buf b;
    ch_jsonw w;
    int i, j;
    ch_buf_init(&b);
    for (capture_no = 0; capture_no < 2; capture_no++) {
        b.len = 0;
        ch_nub_capture(&io, pay, 40, NULL, 0, &b);
    }
    CHECK(count[0] > 0 && count[1] > 0);
    for (i = 0; i < count[0]; i++)
        for (j = 0; j < count[1]; j++)
            CHECK(sent[0][i] != sent[1][j]);

    b.len = 0;
    ch_jw_init(&w, &b);
    ch_jw_arr(&w);
    ch_jw_double(&w, (double)NAN);
    ch_jw_double(&w, (double)INFINITY);
    ch_jw_double(&w, -(double)INFINITY);
    ch_jw_double(&w, 0.5);
    ch_jw_end_arr(&w);
    ch_buf_u8(&b, 0);
    CHECK(strcmp((const char *)b.p, "[\n  null,\n  null,\n  null,\n  0.5\n]") == 0);
    ch_buf_free(&b);
}

int main(int argc, char **argv)
{
    char *self;
    if (strcmp(ch_basename(argv[0]), "Xvfb") == 0) {
        if (getenv("FAKE_XVFB_EXIT"))
            return 1;
        report_self(getenv("FAKE_XVFB_REPORT"));
        alarm(30); /* never outlive a broken test */
        for (;;)
            pause();
    }
    if (argc == 3 && strcmp(argv[1], "emulator") == 0) {
        report_self(argv[2]);
        alarm(30);
        for (;;)
            pause();
    }
    if (argc != 2 || ch_mkdirs(argv[1]) != 0) {
        fprintf(stderr, "usage: %s <work directory>\n", argv[0]);
        return 2;
    }
    self = ch_abspath(argv[0]);
    test_copy(argv[1]);
    test_drain_and_wait(argv[1]);
    test_children(argv[1], self);
    test_capture_and_json();
    free(self);
    if (failures) {
        fprintf(stderr, "test_session_code: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_session_code: all checks passed\n");
    return 0;
}
