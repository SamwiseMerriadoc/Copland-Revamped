/*
 * emuboot.c — the start of an emulator session, shared by cstd and cmprun (see emusession.h): the X server,
 * NVRAM and PRAM seeds, the display card ROM, the environment and the spawn. Moved here from cstd.c.
 */
#define _DEFAULT_SOURCE 1 /* usleep */
#define _DARWIN_C_SOURCE 1
#include "coplandhost/buf.h"
#include "coplandhost/cstfiles.h"
#include "coplandhost/emusession.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif

#define PATHLEN 4096
#define MACH64_ROM_NAME "113-32900-004_Apple_MACH64.bin"

/* ------------------------------------------------------------- X server */

/* 1 when an Xvfb whose first argument is exactly display runs */
int ch_emu_xvfb_running(const char *display)
{
    char **names;
    long n = ch_list_dir("/proc", &names), i;
    int found = 0;
    for (i = 0; i < n && !found; i++) {
        char path[320], buf[512];
        size_t got, a;
        FILE *f;
        if (names[i][0] < '0' || names[i][0] > '9')
            continue;
        snprintf(path, sizeof path, "/proc/%.64s/cmdline", names[i]);
        if (!(f = fopen(path, "rb")))
            continue;
        got = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
        buf[got] = 0;
        a = strlen(buf) + 1;
        found = a < got && strcmp(ch_basename(buf), "Xvfb") == 0 && strcmp(buf + a, display) == 0;
    }
    if (n >= 0)
        ch_free_names(names, n);
    return found;
}

/* 1 when the X lock file names a live X server, so it is not stale */
static int x_lock_live(const char *lock)
{
    char path[64], comm[32] = { 0 };
    long pid = 0;
    FILE *f = fopen(lock, "r");
    if (!f)
        return 0;
    if (fscanf(f, "%ld", &pid) != 1)
        pid = 0;
    fclose(f);
    snprintf(path, sizeof path, "/proc/%ld/comm", pid);
    if (pid <= 0 || !(f = fopen(path, "r")))
        return 0;
    if (!fgets(comm, sizeof comm, f))
        comm[0] = 0;
    fclose(f);
    return comm[0] == 'X';
}

/* ensure_xvfb(): only this display's stale lock and socket are removed; the guard file is the harness's, so
 * the C hosts and the Python harness starting the same display wait for each other. */
static int ensure_xvfb(const char *display, pid_t *started, char *err, size_t errlen, int die_with_parent)
{
    const char *num = display + (display[0] == ':');
    char sock[96], lock[64], guard[96];
    int g, i;
    err[0] = 0;
    if (!*num || strspn(num, "0123456789") != strlen(num) || strlen(num) > 8) {
        snprintf(err, errlen, "bad X display '%s'", display);
        return -1;
    }
    snprintf(sock, sizeof sock, "/tmp/.X11-unix/X%s", num);
    snprintf(lock, sizeof lock, "/tmp/.X%s-lock", num);
    snprintf(guard, sizeof guard, "/tmp/.copland-xvfb-%s.guard", num);
    g = open(guard, O_RDWR | O_CREAT | O_APPEND | O_CLOEXEC, 0666);
    if (g < 0 || flock(g, LOCK_EX) != 0) {
        snprintf(err, errlen, "cannot lock %s: %s", guard, strerror(errno));
        if (g >= 0)
            close(g);
        return -1;
    }
    if (ch_emu_xvfb_running(display)) {
        for (i = 0; i < 30 && !ch_path_exists(sock); i++)
            usleep(100000);
    } else if (!x_lock_live(lock)) {
        pid_t pid, parent = getpid();
        int report[2], failed = 0, st;
        unlink(lock);
        unlink(sock);
        if (pipe(report) != 0) {
            snprintf(err, errlen, "cannot start Xvfb: %s", strerror(errno));
            close(g);
            return -1;
        }
        fcntl(report[0], F_SETFD, FD_CLOEXEC);
        fcntl(report[1], F_SETFD, FD_CLOEXEC);
        pid = fork();
        if (pid == 0) {
            int devnull = open("/dev/null", O_RDWR), e, keep = fcntl(report[1], F_DUPFD, 3);
            if (devnull >= 0) {
                dup2(devnull, 0);
                dup2(devnull, 1);
                dup2(devnull, 2);
            }
            fcntl(keep, F_SETFD, FD_CLOEXEC);
            ch_emu_child_setup(keep);
#ifdef __linux__
            /* the parent may have died between fork() and prctl() */
            if (die_with_parent && (prctl(PR_SET_PDEATHSIG, SIGTERM) != 0 || getppid() != parent))
                _exit(127);
#else
            (void)parent;
            (void)die_with_parent;
#endif
            execlp("Xvfb", "Xvfb", display, "-screen", "0", "1024x768x24", "-s", "0", (char *)NULL);
            e = errno; /* the report pipe is descriptor 3 now; a successful exec closes it unwritten */
            if (write(3, &e, sizeof e) < 0)
                _exit(127);
            _exit(127);
        }
        close(report[1]);
        if (pid < 0) {
            snprintf(err, errlen, "cannot start Xvfb: %s", strerror(errno));
        } else {
            ssize_t got;
            while ((got = read(report[0], &failed, sizeof failed)) < 0 && errno == EINTR) {
            }
            if (got == (ssize_t)sizeof failed) {
                snprintf(err, errlen, "cannot start Xvfb: %s", strerror(failed));
                waitpid(pid, &st, 0);
            } else {
                *started = pid;
                for (i = 0; i < 30 && !ch_path_exists(sock); i++) {
                    if (waitpid(pid, &st, WNOHANG) == pid) {
                        snprintf(err, errlen, "Xvfb ended at once on display %s", display);
                        *started = -1;
                        break;
                    }
                    usleep(100000);
                }
            }
        }
        close(report[0]);
    }
    close(g); /* releases the lock */
    return err[0] ? -1 : 0;
}

int ch_emu_ensure_xvfb(const char *display, pid_t *started, char *err, size_t errlen)
{
    return ensure_xvfb(display, started, err, errlen, 1);
}

int ch_emu_ensure_shared_xvfb(const char *display, char *err, size_t errlen)
{
    pid_t started = -1;
    return ensure_xvfb(display, &started, err, errlen, 0);
}

void ch_emu_stop_xvfb(pid_t *xvfb)
{
    int st, i;
    if (*xvfb <= 0)
        return;
    kill(*xvfb, SIGTERM);
    for (i = 0; i < 60; i++) {
        if (waitpid(*xvfb, &st, WNOHANG) != 0)
            break;
        usleep(50000);
    }
    if (i == 60) {
        kill(*xvfb, SIGKILL);
        waitpid(*xvfb, &st, 0);
    }
    *xvfb = -1;
}

/* ------------------------------------------------------------- what the start needs */

char *ch_emu_env_root(const char *repo, const char *workspace)
{
    char *old = ch_path_join(workspace, "artifacts/copland_emu/b2s_stress_env");
    if (ch_path_exists(old))
        return old;
    free(old);
    return ch_path_join(repo, "build/b2s_stress_env");
}

static int seed_nvram(ch_emu_session *s, const ch_emu_launch *l, char *err, size_t errlen)
{
    static const char *const base[] = { "nvram", "pram" };
    char *ws = ch_dirname(l->repo);
    char *env_root = ch_emu_env_root(l->repo, ws);
    int i, rc = 0;
    for (i = 0; rc == 0 && i < 2; i++) {
        char by_ram[PATHLEN], plain[PATHLEN], dst[PATHLEN + 16];
        ch_emu_seed cand[2];
        snprintf(by_ram, sizeof by_ram, "%s/golden/%s_%ldmb.bin", env_root, base[i], l->ram_mb);
        snprintf(plain, sizeof plain, "%s/golden/%s.bin", env_root, base[i]);
        snprintf(dst, sizeof dst, "%s/%s.bin", l->run_dir, base[i]);
        cand[0].path = cand[0].label = by_ram;
        cand[1].path = cand[1].label = plain;
        rc = ch_emu_seed_file(s, dst, cand, 2, err, errlen);
    }
    free(env_root);
    free(ws);
    return rc;
}

/* does the emulator write its frame where COPLAND_FRAME_BMP says? */
int ch_emu_binary_writes_frame_env(const char *binary)
{
    static const char name[] = "COPLAND_FRAME_BMP";
    ch_buf b;
    size_t i, n = sizeof name - 1;
    int found = 0;
    ch_buf_init(&b);
    if (ch_read_file(binary, &b) == 0)
        for (i = 0; !found && i + n <= b.len; i++)
            found = memcmp(b.p + i, name, n) == 0;
    ch_buf_free(&b);
    return found;
}

/* pm9500: the project's stand-in card ROM, built by its C99 tool */
static int card_rom(const ch_emu_launch *l)
{
    char *tool_src = ch_path_join(l->repo, "tools/pci-display/mach64_fcode_rom.c");
    char *dir = ch_path_join(l->repo, "build/pci_display");
    char *exe = ch_path_join(dir, "mach64_fcode_rom");
    char *dst = ch_path_join(l->run_dir, MACH64_ROM_NAME);
    const char *cc[] = { "cc", "-std=c99", "-Wall", "-Wextra", "-O2", "-o", exe, tool_src, NULL };
    const char *gen[] = { exe, dst, NULL };
    ch_buf out;
    struct stat a, b;
    int rc = 0;
    ch_buf_init(&out);
    if (ch_mkdirs(dir) != 0 ||
        ((stat(exe, &a) != 0 || stat(tool_src, &b) != 0 || a.st_mtime < b.st_mtime) &&
         ch_proc_run(cc, NULL, NULL, NULL) != 0) ||
        ch_proc_run(gen, NULL, &out, NULL) != 0)
        rc = -1;
    ch_buf_free(&out);
    free(dst);
    free(exe);
    free(dir);
    free(tool_src);
    return rc;
}

/* ------------------------------------------------------------- the start */

int ch_emu_launch_start(ch_emu_session *s, const ch_emu_launch *l, pid_t *xvfb, char *bmp, size_t bmp_cap,
                        const volatile sig_atomic_t *stop, char *err, size_t errlen)
{
    static char set_display[96], set_frame[PATHLEN + 64];
    const char *set[3], *defaults[] = { "SDL_AUDIODRIVER=dummy" };
    const ch_emu_machine *m = l->machine;
    const char *display = getenv("COPLAND_EMU_DISPLAY");
    char sock[PATHLEN + 32], errlog[PATHLEN + 32], frame[PATHLEN + 32], mhz[32];
    ch_emu_argv_opts o;
    ch_emu_argv cmd;
    const char *why;
    char **envp;
    int rc;

    err[0] = 0;
    snprintf(sock, sizeof sock, "%s/dingussocket", l->run_dir);
    snprintf(errlog, sizeof errlog, "%s/emu_stderr.log", l->run_dir);
    snprintf(frame, sizeof frame, "%s/frame.bmp", l->run_dir);

    /* the NVRAM and PRAM seeds are pm7500 Open Firmware files: PDM boards start without them */
    if (m->family != CH_EMU_PDM && seed_nvram(s, l, err, errlen) != 0)
        return -1;
    unlink(sock);
    /* an emulator without the Copland patch for it writes its frame to the one fixed place */
    snprintf(bmp, bmp_cap, "%s", ch_emu_binary_writes_frame_env(l->dingus) ? frame : "/tmp/frame.bmp");
    unlink(bmp);

    if (!l->no_xvfb) {
        char d[64];
        const char *a = display ? display : "";
        size_t n;
        while (*a == ' ')
            a++;
        n = strcspn(a, " \t\n");
        snprintf(d, sizeof d, "%.*s", n ? (int)n : 3, n ? a : ":45");
        if (ch_emu_ensure_xvfb(d, xvfb, err, errlen) != 0)
            return -1;
        snprintf(set_display, sizeof set_display, "DISPLAY=%s", d);
    } else {
        snprintf(set_display, sizeof set_display, "DISPLAY=%s", display && *display ? display : ":45");
    }
    if (stop && *stop)
        return -1;
    if (setenv("DISPLAY", set_display + 8, 1) != 0) /* xdotool and import */
        ch_die("setenv failed");
    snprintf(set_frame, sizeof set_frame, "COPLAND_FRAME_BMP=%s", frame);
    set[0] = set_display;
    set[1] = set_frame;
    set[2] = "SDL_VIDEODRIVER=x11";

    memset(&o, 0, sizeof o);
    o.dingus = l->dingus;
    o.rom = l->rom;
    o.image = l->image;
    o.ram_mb = l->ram_mb;
    o.cpu = l->cpu;
    if (l->cpu_mhz != 0) {
        snprintf(mhz, sizeof mhz, "%g", l->cpu_mhz);
        o.cpu_mhz = mhz;
    }
    o.setenv = 1;
    o.pci_card = 1;
    if (ch_emu_argv_build(m, &o, &cmd, &why) != 0) {
        snprintf(err, errlen, "unsupported RAM total %ld MB for %s: %s", l->ram_mb, m->name, why);
        return -1;
    }
    if (m->pci_slot && card_rom(l) != 0) {
        snprintf(err, errlen, "cannot make the display card ROM");
        return -1;
    }

    envp = ch_emu_build_env(set, 3, defaults, 1);
    rc = ch_emu_spawn(s, cmd.argv, envp, l->run_dir, errlog);
    if (rc != 0)
        snprintf(err, errlen, "cannot start the emulator: %s", strerror(errno));
    free(envp);
    return rc != 0 ? -1 : 0;
}

/* ------------------------------------------------------------- the checkout */

static char *repo_above(const char *start)
{
    char buf[PATHLEN];
    snprintf(buf, sizeof buf, "%s", start);
    while (buf[0] == '/') {
        char *probe = ch_path_join(buf, "tests/b3_stress_suite/firmware/cst_firmware.fs");
        int found = ch_path_exists(probe);
        char *slash;
        free(probe);
        if (found)
            return ch_xstrdup(buf);
        slash = strrchr(buf, '/');
        if (!slash || slash == buf)
            break;
        *slash = 0;
    }
    return NULL;
}

/* COPLAND_REPO_ROOT, else the checkout this program was built in, else the current one. */
char *ch_find_repo(void)
{
    const char *env = getenv("COPLAND_REPO_ROOT");
    char buf[PATHLEN], *r = NULL;
    ssize_t l;
    if (env && *env) {
        r = ch_abspath(env);
        {
            char *again = repo_above(r);
            if (!again || strcmp(again, r) != 0)
                ch_die("COPLAND_REPO_ROOT=%s does not look like the repo", env);
            free(again);
        }
        return r;
    }
    l = readlink("/proc/self/exe", buf, sizeof buf - 1);
    if (l > 0) {
        buf[l] = 0;
        r = repo_above(buf);
    }
    if (!r && getcwd(buf, sizeof buf))
        r = repo_above(buf);
    if (!r)
        ch_die("cannot locate the copland-os repo root (set COPLAND_REPO_ROOT)");
    return r;
}
