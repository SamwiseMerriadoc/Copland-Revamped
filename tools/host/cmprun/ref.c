/*
 * ref.c — the comparison harness's native System 7.5.5 machines: the Ref68K and RefPPC classes of machines.py,
 * with mp68.py, qmon.py and type68.py (QEMU q800, through its monitor socket) and macpoint.py and menu.py
 * (DingusPPC, through xdotool). The shell scripts of tools/s755-reference/ that are not Python still start,
 * stop and, on the PPC machine, drive it; the 68K machine's keys, screenshots and settling are done here,
 * because its scripts call qmon.py.
 *
 * As in Python a failed key or pointer command is not an error: the next screenshot shows what happened.
 * One difference: stop.sh is run only after a start of this process, because it would end another run's
 * emulator. boot.sh has a process group of its own, so what a failed one leaves behind can be ended.
 *
 * Environment: S755_68K_WORK, S755_PPC_WORK, COPLAND_SEEK_POLICY. For tests only: CMPRUN_PACE=<f> scales every pause,
 * CMPRUN_REF_DISPLAY replaces :45, CMPRUN_NO_XVFB=1.
 */
#define _DEFAULT_SOURCE 1 /* usleep */
#define _DARWIN_C_SOURCE 1
#include "cmprun.h"

#include <coplandhost/cstfiles.h>
#include <coplandhost/image.h>
#include <coplandhost/screen.h>
#include <coplandhost/shotarchive.h>

#include <ctype.h>
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define LIMIT 600.0 /* seconds for one script */

/* The script or tool that did not end within its limit, since the last step began; "" = none. Python's
 * subprocess raises then and the program is INVALID, so the step that ran it must fail. */
static char g_expired[80];

/* CMPRUN_SCRIPT_LIMIT=<s> shortens the limit (host tests only). */
static double script_limit(void)
{
    const char *v = getenv("CMPRUN_SCRIPT_LIMIT");
    double s = v ? atof(v) : 0;
    return s > 0 ? s : LIMIT;
}
#define MODKEYS 8

typedef struct {
    cmp_machine base;
    cmp_config cfg;
    int ppc, started; /* started: boot.sh ran */
    int warn_only;    /* COPLAND_SEEK_POLICY=warn */
    const char *display;
    char work[CMP_PATH], error[1024];
    char disk[CMP_PATH + 32];
    double pace;
} ref;

/* ------------------------------------------------------------- small things */

static double now_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void pause_for(const ref *m, double sec)
{
    double end = now_s() + sec * m->pace, left;
    while (!cmp_stop && (left = end - now_s()) > 0)
        usleep((useconds_t)((left < 0.1 ? left : 0.1) * 1e6));
}

static int fail(ref *m, const char *type, const char *text)
{
    if (cmp_stop) {
        type = "KeyboardInterrupt";
        text = "interrupted by a signal";
    }
    snprintf(m->error, sizeof m->error, "%.32s: %.900s", type, text);
    return -1;
}

/* Runs argv and keeps what it prints (out may be NULL). Its exit status, -1 when it did not end in time. */
static int run(const char *const *argv, ch_buf *out)
{
    ch_buf o, e;
    int rc;
    ch_buf_init(&o);
    ch_buf_init(&e);
    if (g_expired[0]) { /* the step has failed already: run nothing more for it */
        rc = -1;
    } else {
        rc = ch_proc_run_limited(argv, NULL, out ? out : &o, &e, script_limit());
        if (rc == -1 && !cmp_stop)
            snprintf(g_expired, sizeof g_expired, "%.79s", ch_basename(argv[0]));
    }
    ch_buf_free(&o);
    ch_buf_free(&e);
    return rc;
}

static int xdo(const char *a1, const char *a2, const char *a3, const char *a4, const char *a5, const char *a6)
{
    const char *argv[8];
    argv[0] = "xdotool";
    argv[1] = a1;
    argv[2] = a2;
    argv[3] = a3;
    argv[4] = a4;
    argv[5] = a5;
    argv[6] = a6;
    argv[7] = NULL;
    return run(argv, NULL);
}

/* tools/s755-reference/<m68k|ppc>/<name> with up to two arguments. */
static int script(const ref *m, const char *name, const char *a1, const char *a2)
{
    char path[CMP_PATH];
    const char *argv[4];
    snprintf(path, sizeof path, "%s/tools/s755-reference/%s/%s", m->cfg.repo, m->ppc ? "ppc" : "m68k", name);
    argv[0] = path;
    argv[1] = a1;
    argv[2] = a1 ? a2 : NULL;
    argv[3] = NULL;
    return run(argv, NULL);
}

/* boot.sh in a process group of its own (*group). Its exit status, -1 when it did not end in time. */
static int run_boot(const char *const *argv, pid_t *group)
{
    double end = now_s() + LIMIT;
    int st = 0;
    pid_t pid, w;
    fflush(NULL);
    pid = fork();
    if (pid == 0) {
        setpgid(0, 0);
        if (!freopen("/dev/null", "w", stdout)) /* stderr stays: why it refused */
            _exit(127);
        execv(argv[0], (char *const *)argv);
        _exit(127);
    }
    *group = pid;
    if (pid < 0)
        return -1;
    setpgid(pid, pid); /* also here: no moment without the group */
    while ((w = waitpid(pid, &st, WNOHANG)) != pid) {
        if ((w < 0 && errno != EINTR) || now_s() >= end) {
            kill(pid, SIGKILL);
            waitpid(pid, &st, 0);
            return -1;
        }
        usleep(10000);
    }
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
}

/* After a failed boot.sh: ends what it left running, and nothing when it started nothing. The 68K machine's
 * container outlives its client, so there stop.sh is needed too. */
static void end_failed_start(const ref *m, pid_t group)
{
    int i;
    if (group <= 0 || kill(-group, 0) != 0)
        return;
    if (!m->ppc)
        script(m, "stop.sh", NULL, NULL);
    kill(-group, SIGKILL);
    for (i = 0; i < 500 && kill(-group, 0) == 0; i++)
        usleep(10000);
}

/* <work>/<name> in one of a few buffers */
static const char *in_work(const ref *m, const char *name)
{
    static char p[4][CMP_PATH + 160];
    static int i;
    i = (i + 1) % 4;
    snprintf(p[i], sizeof p[i], "%s/%s", m->work, name);
    return p[i];
}

/* A picture file as an image; 0 or -1. */
static int load(const char *path, ch_image *img)
{
    ch_buf b;
    int rc = -1;
    ch_buf_init(&b);
    memset(img, 0, sizeof *img);
    if (ch_read_file(path, &b) == 0)
        rc = ch_image_decode(b.p, b.len, img);
    ch_buf_free(&b);
    return rc;
}

/* ------------------------------------------------------------- QEMU's monitor (qmon.py) */

static void monitor_drain(int fd, char *tail)
{
    for (;;) {
        struct pollfd p;
        char b[4096];
        ssize_t n;
        size_t k;
        p.fd = fd;
        p.events = POLLIN;
        if (poll(&p, 1, 2000) <= 0 || (n = read(fd, b, sizeof b)) <= 0)
            return;
        /* the last 7 bytes received say whether the prompt is there */
        for (k = 0; k < (size_t)n; k++) {
            memmove(tail, tail + 1, 6);
            tail[6] = b[k];
        }
        if (memcmp(tail, "(qemu) ", 7) == 0)
            return;
    }
}

/* One connection, the commands in order, delay seconds after each. 0, or -1 when there is no monitor. */
static int hmp(const ref *m, const char *const *cmds, size_t n, double delay)
{
    struct sockaddr_un a;
    const char *path = in_work(m, "mon.sock");
    char tail[7] = { 0 };
    size_t i;
    int fd;
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    if (strlen(path) >= sizeof a.sun_path)
        return -1;
    memcpy(a.sun_path, path, strlen(path));
    fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0)
        return -1;
    if (connect(fd, (struct sockaddr *)&a, sizeof a) != 0) {
        close(fd);
        return -1;
    }
    monitor_drain(fd, tail);
    for (i = 0; i < n && !cmp_stop; i++) {
        char line[CMP_PATH + 64];
        int len = snprintf(line, sizeof line, "%s\n", cmds[i]);
        if (write(fd, line, (size_t)len) != len) /* SIGPIPE is ignored */
            break;
        pause_for(m, delay);
        monitor_drain(fd, tail);
    }
    close(fd);
    return 0;
}

static int hmp1(const ref *m, const char *cmd, double delay)
{
    return hmp(m, &cmd, 1, delay);
}

/* screendump into <work>/<name>, waiting until the file has something. 1 when it has. */
static int screendump(const ref *m, const char *name)
{
    char cmd[CMP_PATH + 64];
    const char *path = in_work(m, name);
    int i;
    unlink(path);
    snprintf(cmd, sizeof cmd, "screendump %s", path);
    if (hmp1(m, cmd, 0.05) != 0)
        return 0;
    for (i = 0; i < 40; i++) {
        FILE *f = fopen(path, "rb");
        int has = f && fgetc(f) != EOF;
        if (f)
            fclose(f);
        if (has)
            return 1;
        pause_for(m, 0.05);
    }
    return 0;
}

/* ------------------------------------------------------------- the 68K pointer (mp68.py) */

/* Arrow-shaped places on a fresh picture; -1 when there is no picture. */
static long cands68(ref *m, int **xy)
{
    ch_image img;
    long n;
    *xy = NULL;
    if (!screendump(m, ".mp68.ppm"))
        return -1;
    pause_for(m, 0.05);
    if (load(in_work(m, ".mp68.ppm"), &img) != 0)
        return -1;
    n = (long)ch_screen_arrows(&img, xy);
    ch_image_free(&img);
    return n;
}

static void mouse68(const ref *m, int dx, int dy)
{
    char c[48];
    snprintf(c, sizeof c, "mouse_move %d %d", dx, dy);
    hmp1(m, c, 0.05);
}

/* The candidate of c nearest to (x, y). */
static void nearest(const int *c, long n, int x, int y, int *bx, int *by)
{
    long i, best = -1;
    for (i = 0; i < n; i++) {
        long dx = c[2 * i] - x, dy = c[2 * i + 1] - y;
        if (best < 0 || dx * dx + dy * dy < best) {
            best = dx * dx + dy * dy;
            *bx = c[2 * i];
            *by = c[2 * i + 1];
        }
    }
}

/* Index of the first place of b that is not in a, or -1. */
static long first_new(const int *a, long na, const int *b, long nb)
{
    long i, k;
    for (i = 0; i < nb; i++) {
        for (k = 0; k < na && (a[2 * k] != b[2 * i] || a[2 * k + 1] != b[2 * i + 1]); k++) {
        }
        if (k == na)
            return i;
    }
    return -1;
}

/* The arrow's tip: 1 with x, y; 0 not found; -1 no picture. With several matches (or none) the mouse is
 * nudged out and back and the match that moved counts. */
static int locate68(ref *m, int *x, int *y)
{
    int *c1, *c2, *c3, d, found = 0;
    long n1 = cands68(m, &c1), n2, n3, k;
    if (n1 < 0)
        return -1;
    if (n1 == 1) {
        *x = c1[0];
        *y = c1[1];
        free(c1);
        return 1;
    }
    for (d = 6; d >= -6 && !found && !cmp_stop; d -= 12) {
        mouse68(m, d, d);
        n2 = cands68(m, &c2);
        k = n2 < 0 ? -1 : first_new(c1, n1, c2, n2);
        mouse68(m, -d, -d);
        if (n2 < 0) {
            found = -1;
        } else if (k >= 0) {
            n3 = cands68(m, &c3);
            if (n3 > 0) {
                nearest(c3, n3, c2[2 * k] - d, c2[2 * k + 1] - d, x, y);
                found = 1;
            } else {
                found = n3 < 0 ? -1 : 0;
                d = -6; /* no second direction */
            }
            free(c3);
        }
        free(c2);
    }
    free(c1);
    return found;
}

static int clamp(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static void move68(const ref *m, int dx, int dy, int step)
{
    char text[20][48];
    const char *cmds[20];
    size_t n = 0;
    while ((dx || dy) && !cmp_stop) {
        int sx = clamp(dx, -step, step), sy = clamp(dy, -step, step);
        snprintf(text[n], sizeof text[n], "mouse_move %d %d", sx, sy);
        cmds[n] = text[n];
        n++;
        dx -= sx;
        dy -= sy;
        if (n == 20 || !(dx || dy)) {
            hmp(m, cmds, n, 0.012);
            n = 0;
        }
    }
}

/* mp68.py X Y act: 0 arrived, 1 not (the button is used all the same), -1 no picture (nothing done). */
static int point68(ref *m, int tx, int ty, const char *act)
{
    static const int nudge[4][2] = { { -60, -60 }, { 60, 60 }, { -60, 60 }, { 60, -60 } };
    int it, ok = 0, x = 0, y = 0, rc, i;
    for (it = 0; it < 12 && !cmp_stop; it++) {
        int ex, ey, big;
        if ((rc = locate68(m, &x, &y)) < 0)
            return -1;
        if (!rc) { /* hidden at an edge, or lost in the artwork */
            move68(m, nudge[it % 4][0], nudge[it % 4][1], 6);
            continue;
        }
        ex = tx - x;
        ey = ty - y;
        if (abs(ex) <= 1 && abs(ey) <= 1) {
            ok = 1;
            break;
        }
        big = abs(ex) > abs(ey) ? abs(ex) : abs(ey);
        move68(m, ex, ey, big < 60 ? 3 : 6);
    }
    if ((rc = locate68(m, &x, &y)) < 0 || cmp_stop)
        return -1;
    if (rc)
        printf("at (%d, %d) target (%d, %d) %s\n", x, y, tx, ty, ok ? "ok" : "NOT REACHED");
    else
        printf("at None target (%d, %d) %s\n", tx, ty, ok ? "ok" : "NOT REACHED");
    fflush(stdout);
    if (strcmp(act, "click") == 0 || strcmp(act, "double") == 0) {
        for (i = 0; i < (act[0] == 'd' ? 2 : 1); i++) {
            hmp1(m, "mouse_button 1", 0.08);
            hmp1(m, "mouse_button 0", 0.08);
        }
    } else if (strcmp(act, "down") == 0) {
        hmp1(m, "mouse_button 1", 0.05);
    } else if (strcmp(act, "up") == 0) {
        hmp1(m, "mouse_button 0", 0.05);
    }
    return ok ? 0 : 1;
}

/* ------------------------------------------------------------- the PPC pointer (macpoint.py) */

typedef struct {
    ref *m;
    char wid[32];
    char png[CMP_PATH + 64];
    int hx, hy, step; /* the host pointer as last put, and the size of its steps */
    double ratio;     /* guest pixels per host pixel */
} pointer;

/* The newest dingusppc's window. 0 or -1. */
static int find_window(pointer *p)
{
    const char *pg[] = { "pgrep", "-nx", "dingusppc", NULL };
    const char *search[] = { "xdotool", "search", "--pid", NULL, "--name", "DingusPPC", NULL };
    ch_buf out;
    char pid[32] = "";
    size_t a, b;
    ch_buf_init(&out);
    if (run(pg, &out) == 0)
        snprintf(pid, sizeof pid, "%.*s", (int)(out.len < 20 ? out.len : 20), (const char *)out.p);
    pid[strspn(pid, "0123456789")] = 0;
    out.len = 0;
    search[3] = pid;
    p->wid[0] = 0;
    if (run(search, &out) == 0 && out.len) { /* the last word */
        for (b = out.len; b && isspace(out.p[b - 1]); b--) {
        }
        for (a = b; a && !isspace(out.p[a - 1]); a--) {
        }
        snprintf(p->wid, sizeof p->wid, "%.*s", (int)(b - a), (const char *)out.p + a);
    }
    ch_buf_free(&out);
    return p->wid[0] ? 0 : -1;
}

static int pointer_init(pointer *p, ref *m)
{
    memset(p, 0, sizeof *p);
    p->m = m;
    p->step = 6;
    p->ratio = 0.47;
    snprintf(p->png, sizeof p->png, "%s", in_work(m, ".macpoint.png"));
    unlink(p->png); /* macpoint.py starts with an empty folder; later a failed capture reads the last one */
    return find_window(p);
}

static long cands_ppc(pointer *p, int **xy)
{
    const char *argv[] = { "import", "-window", p->wid, p->png, NULL };
    ch_image img;
    long n;
    *xy = NULL;
    run(argv, NULL);
    if (load(p->png, &img) != 0)
        return -1;
    n = (long)ch_screen_arrows(&img, xy);
    ch_image_free(&img);
    return n;
}

static void relative(int dx, int dy)
{
    char a[16], b[16];
    snprintf(a, sizeof a, "%d", dx);
    snprintf(b, sizeof b, "%d", dy);
    xdo("mousemove_relative", "--", a, b, NULL, NULL);
}

/* 1 with x, y; 0 not found; -1 no picture. */
static int locate_ppc(pointer *p, int *x, int *y)
{
    int *c1, *c2, *c3, found = 0;
    long n1 = cands_ppc(p, &c1), n2, n3, k;
    if (n1 < 0)
        return -1;
    if (n1 > 1) {
        relative(5, 5);
        pause_for(p->m, 0.15);
        n2 = cands_ppc(p, &c2);
        relative(-5, -5);
        pause_for(p->m, 0.15);
        k = n2 < 0 ? -1 : first_new(c1, n1, c2, n2);
        if (n2 < 0) {
            found = -1;
        } else if (k < 0) {
            *x = c1[0];
            *y = c1[1];
            found = 1;
        } else {
            n3 = cands_ppc(p, &c3);
            if (n3 > 0)
                nearest(c3, n3, c2[2 * k], c2[2 * k + 1], x, y);
            found = n3 > 0 ? 1 : (int)n3;
            free(c3);
        }
        free(c2);
    } else if (n1 == 1) {
        *x = c1[0];
        *y = c1[1];
        found = 1;
    }
    free(c1);
    return found;
}

static void put(const pointer *p, int x, int y)
{
    char a[16], b[16];
    snprintf(a, sizeof a, "%d", x);
    snprintf(b, sizeof b, "%d", y);
    xdo("mousemove", "--window", p->wid, a, b, NULL);
}

static void sweep(const pointer *p, int x, int y, int x1, int y1, int step)
{
    while ((x != x1 || y != y1) && !cmp_stop) {
        x += clamp(x1 - x, -step, step);
        y += clamp(y1 - y, -step, step);
        put(p, x, y);
        pause_for(p->m, 0.012);
    }
}

static int floor_div(int a, int b) /* Python's //, b > 0 */
{
    return a / b - (a % b < 0);
}

static void move_ppc(pointer *p, int dx, int dy)
{
    int n = (abs(dx) > abs(dy) ? abs(dx) : abs(dy)) / p->step + 1, i;
    for (i = 1; i <= n && !cmp_stop; i++) {
        put(p, p->hx + floor_div(dx * i, n), p->hy + floor_div(dy * i, n));
        pause_for(p->m, 0.015);
    }
    p->hx += dx;
    p->hy += dy;
}

/* Python's round(): halves to even */
static int round_even(double v)
{
    int t = (int)v;
    double d = v - t;
    if (d > 0.5 || (d >= 0.5 && (t & 1)))
        t++;
    else if (d < -0.5 || (d <= -0.5 && (t & 1)))
        t--;
    return t;
}

/* 1 arrived, 0 not, -1 no picture. */
static int seek_ppc(pointer *p, int tx, int ty)
{
    int it, x = 0, y = 0, ax, ay, rc;
    for (it = 0; it < 14 && !cmp_stop; it++) {
        int ex, ey, dx, dy;
        if ((rc = locate_ppc(p, &x, &y)) < 0)
            return -1;
        if (!rc) {
            move_ppc(p, 5, 5);
            continue;
        }
        ex = tx - x;
        ey = ty - y;
        if (abs(ex) <= 1 && abs(ey) <= 1)
            return 1;
        dx = round_even(ex / p->ratio);
        dy = round_even(ey / p->ratio);
        /* it would leave the window: larger steps, which Mac OS accelerates */
        if ((p->hx + dx < 0 || p->hx + dx > 639 || p->hy + dy < 0 || p->hy + dy > 479) && p->step < 24) {
            p->step = 24;
            p->ratio = p->ratio > 1.0 ? p->ratio : 1.0;
            dx = round_even(ex / p->ratio);
            dy = round_even(ey / p->ratio);
        }
        /* max(-hx, min(639 - hx, dx)), also when hx is outside the window */
        dx = dx > 639 - p->hx ? 639 - p->hx : dx;
        dx = dx < -p->hx ? -p->hx : dx;
        dy = dy > 479 - p->hy ? 479 - p->hy : dy;
        dy = dy < -p->hy ? -p->hy : dy;
        if (dx == 0 && dy == 0 && (ex || ey)) {
            /* pinned at an edge: fast towards the target, slowly back, until it is free */
            int sx = ex == 0 ? 0 : ex > 0 ? 1 : -1, sy = ey == 0 ? 0 : ey > 0 ? 1 : -1;
            sweep(p, p->hx, p->hy, 320 - sx * 200, 240 - sy * 200, 2);
            pause_for(p->m, 0.2);
            sweep(p, 320 - sx * 200, 240 - sy * 200, 320 + sx * 200, 240 + sy * 200, 24);
            p->hx = 320 + sx * 200;
            p->hy = 240 + sy * 200;
            pause_for(p->m, 0.25);
            continue;
        }
        move_ppc(p, dx, dy);
        pause_for(p->m, 0.25);
        if ((rc = locate_ppc(p, &ax, &ay)) < 0)
            return -1;
        if (rc && (dx || dy)) {
            int moved = abs(ax - x) + abs(ay - y);
            if (moved) {
                double r = (double)moved / (abs(dx) + abs(dy));
                p->ratio = r < 0.15 ? 0.15 : r > 1.5 ? 1.5 : r;
            }
        }
    }
    return 0;
}

static void button(const pointer *p, const char *what, double after)
{
    xdo(what, "1", NULL, NULL, NULL, NULL);
    pause_for(p->m, after);
}

/* macpoint.py X Y act [VIAX VIAY] (via may be NULL). 0 arrived, 1 not (the button is used all the same),
 * -1 when it gave up without a button. */
static int point_ppc(ref *m, int tx, int ty, const char *act, const int *via)
{
    pointer p;
    int ok, x, y, rc, i;
    if (pointer_init(&p, m) != 0)
        return -1;
    /* guest and host both to (0, 0) */
    put(&p, 320, 240);
    pause_for(m, 0.2);
    sweep(&p, 320, 240, 639, 479, 8);
    pause_for(m, 0.2);
    sweep(&p, 639, 479, 0, 0, 8);
    pause_for(m, 0.3);
    if (via && seek_ppc(&p, via[0], via[1]) < 0)
        return -1;
    ok = seek_ppc(&p, tx, ty);
    if (ok < 0 || cmp_stop)
        return -1;
    if (strcmp(act, "click") == 0) {
        button(&p, "mousedown", 0.25);
        button(&p, "mouseup", 0);
    } else if (strcmp(act, "double") == 0) {
        for (i = 0; i < 2; i++) {
            button(&p, "mousedown", 0.08);
            button(&p, "mouseup", 0.12);
        }
    } else if (strcmp(act, "down") == 0) {
        button(&p, "mousedown", 0);
    } else if (strcmp(act, "up") == 0) {
        button(&p, "mouseup", 0);
    }
    rc = locate_ppc(&p, &x, &y);
    if (rc > 0)
        printf("%s %d %d at (%d, %d)\n", ok ? "ok" : "MISSED", tx, ty, x, y);
    else
        printf("%s %d %d at None\n", ok ? "ok" : "MISSED", tx, ty);
    fflush(stdout);
    return ok ? 0 : 1;
}

/* menu.py: press on the title, walk down to the item while holding, release. */
static int menu_ppc(ref *m, int title_x, int target)
{
    pointer p;
    int i, x = 0, y = 0, rc = 0;
    point_ppc(m, title_x, 10, "down", NULL);
    pause_for(m, 0.8);
    if (pointer_init(&p, m) != 0)
        return -1;
    for (i = 0; i < 150 && !cmp_stop; i++) {
        int gap;
        if ((rc = locate_ppc(&p, &x, &y)) < 0)
            break;
        if (rc && abs(y - target) <= 2)
            break;
        gap = target - (rc ? y : 0);
        relative(0, gap > 20 ? 8 : gap > 0 ? 3 : -2);
        pause_for(m, 0.06);
    }
    rc = locate_ppc(&p, &x, &y);
    if (rc > 0)
        printf("released at (%d, %d)\n", x, y);
    else
        printf("released at None\n");
    xdo("mouseup", "1", NULL, NULL, NULL, NULL);
    return rc < 0 ? -1 : 0;
}

/* ------------------------------------------------------------- the verbs */

static void note(cmp_list *l, const char *step, const char *image, const cmp_install *in, size_t n)
{
    ch_buf b, item;
    ch_jsonw w;
    struct timespec t;
    char at[32];
    size_t i;
    ch_buf_init(&b);
    ch_buf_init(&item);
    ch_jw_init(&w, &b);
    ch_jw_obj(&w);
    ch_jw_key(&w, "step");
    ch_jw_str(&w, step);
    if (image) {
        ch_jw_key(&w, "image");
        ch_jw_str(&w, image);
    } else {
        ch_jw_key(&w, "items");
        ch_jw_arr(&w);
        for (i = 0; i < n; i++) {
            const char *tail = in[i].new_name ? in[i].new_name : "";
            item.len = 0;
            ch_buf_put(&item, in[i].asset, strlen(in[i].asset));
            ch_buf_put(&item, " -> ", 4);
            ch_buf_put(&item, in[i].folder, strlen(in[i].folder));
            ch_buf_put(&item, tail, strlen(tail) + 1);
            ch_jw_str(&w, (const char *)item.p);
        }
        ch_jw_end_arr(&w);
    }
    ch_jw_key(&w, "t");
    clock_gettime(CLOCK_REALTIME, &t);
    snprintf(at, sizeof at, "%.1f", (double)t.tv_sec + (double)t.tv_nsec / 1e9);
    ch_jw_double(&w, strtod(at, NULL));
    ch_jw_end_obj(&w);
    cmp_list_add(l, &b);
    ch_buf_free(&b);
    ch_buf_free(&item);
}

/* "cp [--reflink=auto ...] from to" inside the work folder */
static int copy(ref *m, const char *from, const char *to, int sparse)
{
    const char *a = in_work(m, from), *b = in_work(m, to);
    const char *image[] = { "cp", "--reflink=auto", "--sparse=always", a, b, NULL };
    const char *plain[] = { "cp", "--", a, b, NULL };
    char text[CMP_PATH + 64];
    if (run(sparse ? image : plain, NULL) == 0)
        return 0;
    snprintf(text, sizeof text, "cannot copy %s", a);
    return fail(m, sparse ? "CalledProcessError" : "FileNotFoundError", text);
}

/* The central copy with its index row, as for the Copland machines; ch_shot_archive() does nothing when
 * COPLAND_NO_SCREENSHOT_ARCHIVE is 1. */
static void archive_shot(const ref *m, const char *png)
{
    char ram[32], dest[CMP_PATH + 200];
    char *root = ch_path_join(m->cfg.repo, "screenshots"), *ws = ch_dirname(m->cfg.repo);
    ch_shot_meta meta;
    memset(&meta, 0, sizeof meta);
    snprintf(ram, sizeof ram, "%ld", m->cfg.ram_mb);
    meta.ram_mb = ram;
    ch_shot_archive(png, ch_basename(m->cfg.run_dir), m->cfg.machine, &meta, root, ws, dest, sizeof dest);
    free(ws);
    free(root);
}

static int shot(ref *m, const char *name)
{
    char file[160], from[CMP_PATH + 200], to[CMP_PATH + 200], text[256];
    ch_buf b;
    snprintf(file, sizeof file, "shots/cmp_%s.png", name);
    snprintf(from, sizeof from, "%s/%s", m->work, file);
    if (m->ppc) {
        char tag[140];
        snprintf(tag, sizeof tag, "cmp_%s", name);
        script(m, "shot.sh", tag, NULL);
    } else {
        const char *ppm = in_work(m, ".snap.ppm");
        const char *argv[] = { "magick", ppm, from, NULL };
        const char *old[] = { "convert", ppm, from, NULL };
        screendump(m, ".snap.ppm");
        pause_for(m, 0.1);
        run(ch_on_path("magick") ? argv : old, NULL); /* ImageMagick 7, 6 */
    }
    snprintf(text, sizeof text, "screenshot %s was not produced (is the display running?)", name);
    if (!ch_path_exists(from))
        return fail(m, "RuntimeError", text);
    snprintf(to, sizeof to, "%s/screenshots/%s.png", m->cfg.run_dir, name);
    if (rename(from, to) == 0) {
        archive_shot(m, to);
        return 0;
    }
    ch_buf_init(&b); /* another file system */
    if (ch_read_file(from, &b) != 0 || ch_write_file_atomic(to, b.p, b.len) != 0) {
        ch_buf_free(&b);
        return fail(m, "OSError", "cannot move a screenshot");
    }
    ch_buf_free(&b);
    unlink(from);
    archive_shot(m, to);
    return 0;
}

/* wait until the picture stops changing: need identical ones 3 s apart, at most max_s */
static void settle(ref *m, int max_s, int need)
{
    char a[16], b[16], prev[65] = "";
    double t0;
    int n = 0;
    if (m->ppc) {
        snprintf(a, sizeof a, "%d", max_s);
        snprintf(b, sizeof b, "%d", need);
        script(m, "settleppc.sh", a, b);
        return;
    }
    t0 = now_s();
    while (n < need && now_s() - t0 < max_s * m->pace && !cmp_stop) {
        char h[65] = ""; /* no picture compares like no picture, as in settle.sh */
        const char *path;
        pause_for(m, 3.0);
        path = in_work(m, ".settle.ppm");
        unlink(path);
        screendump(m, ".settle.ppm");
        pause_for(m, 0.3);
        if (ch_sha256_path(path, h) != 0)
            h[0] = 0;
        if (strcmp(h, prev) == 0) {
            n++;
        } else {
            n = 0;
            snprintf(prev, sizeof prev, "%s", h);
        }
    }
}

/* "cmd+opt+q" */
static void key(ref *m, const char *spec)
{
    static const char *const names[][3] = { /* spec, QEMU, xdotool */
        { "ret", "ret", "Return" },  { "esc", "esc", "Escape" },     { "tab", "tab", "Tab" },
        { "period", "dot", "period" }, { "space", "spc", "space" }, { "cmd", "meta_l", "cmd" },
        { "opt", "alt", "opt" },
    };
    char copy_of[64], *part[MODKEYS], *p;
    size_t n = 0, i, k;
    snprintf(copy_of, sizeof copy_of, "%s", spec);
    for (p = strtok(copy_of, "+"); p && n < MODKEYS; p = strtok(NULL, "+"))
        part[n++] = p;
    if (!n)
        return;
    if (!m->ppc) {
        char cmd[160] = "sendkey ";
        for (i = 0; i < n; i++) {
            const char *s = part[i];
            size_t at = strlen(cmd);
            for (k = 0; k < sizeof names / sizeof names[0]; k++)
                if (strcmp(part[i], names[k][0]) == 0)
                    s = names[k][1];
            snprintf(cmd + at, sizeof cmd - at, "%s%s", i ? "-" : "", s);
        }
        hmp1(m, cmd, 0.05);
        pause_for(m, 0.3);
        return;
    }
    if (strcmp(part[0], "cmd") == 0 || strcmp(part[0], "opt") == 0) {
        const char *last = part[n - 1];
        for (k = 0; k < 5; k++)
            if (strcmp(last, names[k][0]) == 0)
                last = names[k][2];
        for (i = 0; i + 1 < n; i++) { /* --swap-command-option */
            xdo("keydown", strcmp(part[i], "cmd") == 0 ? "Alt_L" : "Super_L", NULL, NULL, NULL, NULL);
            pause_for(m, 0.1);
        }
        xdo("key", last, NULL, NULL, NULL, NULL);
        pause_for(m, 0.1);
        for (i = n - 1; i-- > 0;)
            xdo("keyup", strcmp(part[i], "cmd") == 0 ? "Alt_L" : "Super_L", NULL, NULL, NULL, NULL);
        pause_for(m, 0.35);
    } else {
        for (k = 0; k < 5; k++)
            if (strcmp(spec, names[k][0]) == 0)
                spec = names[k][2];
        script(m, "key.sh", spec, NULL);
    }
}

/* type68.py: US-keyboard key names for every character; one character it does not know and nothing at all
 * is typed. */
static void type68(ref *m, const char *text)
{
    static const char shifted[] = "!@#$%^&*()_+{}:\"<>?|~", plain[] = " -=[];',./\\`";
    static const char *const shift_name[] = {
        "1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "minus", "equal", "bracket_left", "bracket_right",
        "semicolon", "apostrophe", "comma", "dot", "slash", "backslash", "grave_accent" };
    static const char *const plain_name[] = {
        "spc", "minus", "equal", "bracket_left", "bracket_right", "semicolon", "apostrophe", "comma", "dot",
        "slash", "backslash", "grave_accent" };
    size_t n = strlen(text), i;
    char (*line)[40] = ch_xmalloc_array(n ? n : 1, sizeof *line);
    const char **cmds = ch_xmalloc_array(n ? n : 1, sizeof *cmds);
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)text[i];
        const char *at;
        if (c < 128 && isalpha(c))
            snprintf(line[i], sizeof line[i], "sendkey %s%c", isupper(c) ? "shift-" : "", tolower(c));
        else if (c < 128 && isdigit(c))
            snprintf(line[i], sizeof line[i], "sendkey %c", c);
        else if ((at = strchr(plain, c)) != NULL)
            snprintf(line[i], sizeof line[i], "sendkey %s", plain_name[at - plain]);
        else if ((at = strchr(shifted, c)) != NULL)
            snprintf(line[i], sizeof line[i], "sendkey shift-%s", shift_name[at - shifted]);
        else {
            cmp_say("cannot type a character of '%s': nothing typed", text);
            break;
        }
        cmds[i] = line[i];
    }
    if (i == n)
        hmp(m, cmds, n, 0.15);
    free(line);
    free(cmds);
}

static void type_text(ref *m, const char *text)
{
    if (m->ppc)
        script(m, "type.sh", text, NULL);
    else
        type68(m, text);
}

/* As on the Copland machines: a pointer that did not arrive fails the step, except for "home" (open loop,
 * for programs that draw their own cursor) and under COPLAND_SEEK_POLICY=warn. */
static int click(ref *m, int x, int y, const char *how_at)
{
    char how[16];
    const char *at = strchr(how_at, '@');
    int via[2], have_via = 0, home, rc;
    char t[128];
    snprintf(how, sizeof how, "%.*s", (int)strcspn(how_at, "@"), how_at);
    if (at && sscanf(at + 1, "%d,%d", &via[0], &via[1]) == 2)
        have_via = 1; /* a waypoint for the PPC seek */
    home = strcmp(how, "home") == 0;
    if (strcmp(how, "arrow") == 0 || home)
        snprintf(how, sizeof how, "click"); /* both pointers seek the arrow anyway */
    rc = m->ppc ? point_ppc(m, x, y, how, have_via ? via : NULL) : point68(m, x, y, how);
    /* a signal or a script past its limit is reported by the caller */
    if (rc == 0 || cmp_stop || g_expired[0] || (rc > 0 && (home || m->warn_only)))
        return 0;
    snprintf(t, sizeof t, "cursor not found at (%d,%d) before %s", x, y, how);
    return fail(m, "SeekMissed", t);
}

/* Closes what is open (68K: Option-Command-W), then type-select and Cmd-O for each part. */
static void open_path(ref *m, const ch_cmp_step *st)
{
    size_t i;
    if (m->ppc) {
        for (i = 0; i < 6; i++)
            key(m, "cmd+w");
    } else {
        key(m, "cmd+opt+w");
    }
    settle(m, 15, 1);
    for (i = 0; i < st->nparts && !cmp_stop; i++) {
        const char *c = st->part[i];
        type_text(m, strcmp(c, "<HD>") == 0 ? "Macintosh HD" : strcmp(c, "<SYS>") == 0 ? "System Folder" : c);
        pause_for(m, 0.5);
        key(m, "cmd+o");
        settle(m, m->ppc ? 40 : 30, 1);
    }
    settle(m, 240, m->ppc ? 3 : 4);
}

static int expired(ref *m)
{
    char text[160];
    snprintf(text, sizeof text, "%s did not end within %g s", g_expired, script_limit());
    return fail(m, "TimeoutExpired", text);
}

static int op_step(cmp_machine *b, const ch_cmp_step *st, const char *prefix)
{
    ref *m = (ref *)b;
    char name[128];
    int rc = 0;
    m->error[0] = 0;
    g_expired[0] = 0;
    switch (st->op) {
    case CH_CMP_OPEN: open_path(m, st); break;
    case CH_CMP_KEY: key(m, st->part[0]); break;
    case CH_CMP_TEXT: type_text(m, st->part[0]); break;
    case CH_CMP_CLICK: rc = click(m, st->n[0], st->n[1], st->nparts ? st->part[0] : "click"); break;
    case CH_CMP_DRAG:
        if ((rc = click(m, st->n[0], st->n[1], "down")) == 0)
            rc = click(m, st->n[2], st->n[3], "up");
        break;
    case CH_CMP_WIGGLE:
        if (m->ppc) {
            relative(10, 10);
        } else {
            mouse68(m, 10, 10);
            mouse68(m, -10, -10);
        }
        break;
    case CH_CMP_WAIT: pause_for(m, st->n[0]); break;
    case CH_CMP_SETTLE: settle(m, st->n[0], st->n[1]); break;
    case CH_CMP_SHOT:
        snprintf(name, sizeof name, "%s_%s", prefix, st->part[0]);
        rc = shot(m, name);
        break;
    default: break;
    }
    if (cmp_stop)
        return fail(m, "KeyboardInterrupt", "interrupted by a signal");
    if (g_expired[0])
        return expired(m);
    return rc;
}

static int op_boot(cmp_machine *b, const cmp_install *in, size_t nin, cmp_list *steps, char *stress_run, size_t cap)
{
    ref *m = (ref *)b;
    const char *image = m->ppc ? "s755_reference_programs_v1.img" : "s755_ref68k_programs_v1.img";
    char err[1024], path[CMP_PATH + 64];
    cmp_list notes = { NULL, 0 };
    int rc = -1, booted;
    pid_t group = -1;
    (void)stress_run;
    (void)cap;
    m->error[0] = 0;
    g_expired[0] = 0;
    /* these machines are alone, also inside a slot: fixed display, shared files, scripts that end every
     * emulator */
    if (cmp_emulator_running())
        return fail(m, "RuntimeError", "an emulator is already running");
    if (!getenv("CMPRUN_NO_XVFB") && cmp_shared_display(err, sizeof err) != 0)
        return fail(m, "RuntimeError", err);
    if (copy(m, image, "cmp_run.img", 1) != 0)
        return -1;
    if (nin) {
        if (cmp_install_into(m->cfg.repo, m->disk, in, nin, err, sizeof err) != 0) {
            snprintf(m->error, sizeof m->error, "%.900s", err);
            return -1;
        }
        note(&notes, "install", NULL, in, nin);
    }
    if (!m->ppc && strlen(in_work(m, "mon.sock")) >= sizeof ((struct sockaddr_un *)0)->sun_path)
        cmp_say("  the monitor socket's path is too long for a UNIX socket: %s", in_work(m, "mon.sock"));
    setenv(m->ppc ? "S755_PPC_WORK" : "S755_68K_WORK", m->work, 1);
    if (m->ppc) { /* 256 colours: DingusPPC keeps the depth in these two files */
        if (copy(m, "nvram_256c_v1.bin", "nvram.bin", 0) != 0 || copy(m, "pram_256c_v1.bin", "pram.bin", 0) != 0)
            goto done;
        snprintf(path, sizeof path, "%s/tools/s755-reference/ppc/boot.sh", m->cfg.repo);
    } else {
        if (copy(m, "pram_programs_v1.img", "cmp_pram.img", 0) != 0)
            goto done;
        setenv("DISK", "cmp_run.img", 1);
        setenv("PRAM", "cmp_pram.img", 1);
        setenv("CD", "none", 1);
        snprintf(path, sizeof path, "%s/tools/s755-reference/m68k/boot.sh", m->cfg.repo);
    }
    {
        const char *ppc[] = { path, "--hdd_img", "cmp_run.img", NULL };
        const char *m68k[] = { path, NULL };
        booted = run_boot(m->ppc ? ppc : m68k, &group);
    }
    if (booted != 0) {
        snprintf(err, sizeof err, "boot.sh returned exit status %d", booted);
        fail(m, "CalledProcessError", err);
        end_failed_start(m, group);
        goto done;
    }
    m->started = 1;
    pause_for(m, m->ppc ? 20 : 25);
    settle(m, 300, 4);
    if (m->ppc) {
        key(m, "ret"); /* the Energy Saver notice of every start */
        settle(m, 30, 2);
    }
    if (cmp_stop) {
        fail(m, "KeyboardInterrupt", "interrupted by a signal");
        goto done;
    }
    if (g_expired[0]) {
        expired(m);
        goto done;
    }
    note(&notes, "boot", image, NULL, 0);
    cmp_list_move(steps, &notes);
    rc = 0;
done:
    cmp_list_free(&notes);
    return rc;
}

static int op_event(cmp_machine *b, const char **msg, int *halt)
{
    (void)b;
    (void)msg;
    (void)halt;
    return 0;
}

static void op_shutdown(cmp_machine *b)
{
    ref *m = (ref *)b;
    volatile sig_atomic_t was = cmp_stop;
    if (!m->started)
        return;
    cmp_stop = 0;     /* the machine is ended also after a signal */
    g_expired[0] = 0; /* and after a script that did not end */
    script(m, "stop.sh", NULL, NULL);
    pause_for(m, m->ppc ? 2 : 3);
    cmp_stop = was;
    m->started = 0;
}

static const char *op_disk_image(const cmp_machine *b)
{
    return ((const ref *)b)->disk;
}

static const char *op_error(const cmp_machine *b)
{
    return ((const ref *)b)->error;
}

static void op_free(cmp_machine *b)
{
    op_shutdown(b);
    free(b);
}

static const cmp_ops OPS = { op_boot, op_step, op_event, op_shutdown, op_disk_image, op_error, op_free };

static ref *ref_new(const cmp_config *cfg)
{
    ref *m = (ref *)ch_xmalloc(sizeof *m);
    const char *pace = getenv("CMPRUN_PACE"), *display = getenv("CMPRUN_REF_DISPLAY"), *work;
    const char *policy = getenv("COPLAND_SEEK_POLICY");
    memset(m, 0, sizeof *m);
    m->base.ops = &OPS;
    m->cfg = *cfg;
    m->ppc = strcmp(cfg->machine, "refppc") == 0;
    m->pace = pace ? strtod(pace, NULL) : 1.0;
    m->warn_only = policy && strcmp(policy, "warn") == 0;
    m->display = display ? display : ":45";
    work = getenv(m->ppc ? "S755_PPC_WORK" : "S755_68K_WORK");
    if (work)
        snprintf(m->work, sizeof m->work, "%s", work);
    else
        snprintf(m->work, sizeof m->work, "%s/build/%s", cfg->repo, m->ppc ? "s755_reference" : "s755_ref68k");
    snprintf(m->disk, sizeof m->disk, "%s/cmp_run.img", m->work);
    setenv("DISPLAY", m->display, 1); /* for xdotool, import and the scripts */
    return m;
}

cmp_machine *cmp_ref_new(const cmp_config *cfg)
{
    return &ref_new(cfg)->base;
}

int cmp_point(const char *repo, int argc, char **argv, int menu)
{
    cmp_config cfg;
    ref *m;
    int v[4] = { 0, 0, 0, 0 }, rc, i, first = menu ? 0 : 1;
    const char *act = "click";
    int usage = menu ? argc != 2 : argc < 3 || argc == 5 || argc > 6 ||
                                       (strcmp(argv[0], "refppc") != 0 && strcmp(argv[0], "ref68k") != 0);
    for (i = 0; !usage && i < 4; i++) { /* X Y [VIAX VIAY], or TITLE_X ITEM_Y */
        int at = first + i + (!menu && i > 1); /* the act sits between them */
        char *end;
        if (at >= argc || (menu && i > 1))
            break;
        v[i] = (int)strtol(argv[at], &end, 10);
        usage = !*argv[at] || *end;
    }
    if (usage) {
        fprintf(stderr, "usage: cmprun point refppc|ref68k X Y [click|double|down|up|none] [VIAX VIAY]\n"
                        "       cmprun menu TITLE_X ITEM_Y\n");
        return 2;
    }
    if (!menu && argc > 3)
        act = argv[3];
    signal(SIGPIPE, SIG_IGN);
    memset(&cfg, 0, sizeof cfg);
    cfg.repo = repo;
    cfg.machine = menu ? "refppc" : argv[0];
    m = ref_new(&cfg);
    if (menu)
        rc = menu_ppc(m, v[0], v[1]) != 0;
    else if (m->ppc)
        rc = point_ppc(m, v[0], v[1], act, argc == 6 ? v + 2 : NULL) < 0; /* MISSED: 0, as macpoint.py */
    else
        rc = point68(m, v[0], v[1], act) != 0;
    free(m);
    return rc;
}
