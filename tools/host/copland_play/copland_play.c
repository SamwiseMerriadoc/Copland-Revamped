/*
 * copland_play.c — interim developer play mode for Copland on DingusPPC
 * (ADR-0009 Phase 3, B4 step 3).
 *
 * Host C99 port of the session/boot handling in
 * tests/b2s_stress_env/copland_stress_env.py (frozen reference harness,
 * commit f7017ddd0dc36cc81c92f8c4703d358dc6a6ec7b): per-machine emulator
 * argv, RAM bank validation, persistent state layout, paced console I/O,
 * the Open Firmware boot words (extractor-generated, see bootwords.h) and
 * the TLLNub responder.
 *
 * Since 2026-12-23 the machine table, bank maps and argv (emumachine.c) and the session handling (spawn,
 * socket, console, boot words, golden copy, seeding, G3 root check: emusession.c) are libcoplandhost
 * modules shared with cstd; this file keeps what is particular to play mode.
 *
 * Deliberate deviations from the harness (play-mode oriented; also in
 * documentation/development/build-instructions.md):
 *   - the session is indefinite: no desktop_wait cap; the responder loop
 *     runs until Ctrl-C, window close or serial EOF;
 *   - responder policy is fixed to propagate mode (0x0451 -> ACK +
 *     Continue(RUN); 0x044d -> ACK + Continue(PROPAGATE); every other type
 *     -> ACK only); no assert capture, no known-benign triage, no verdict;
 *   - the disk is persistent per machine (the harness copies the golden to
 *     a scratch image every run); the first run and --fresh copy the B3
 *     Piedmont golden for the machine, and the sha256 sidecar records the
 *     provenance of that copy at copy time and is never re-verified;
 *   - nvram/pram seeding like the harness's _seed_nvram_files, but only for
 *     files missing (or zero-length) in the workdir: the harness seeds every
 *     fresh run dir, this tool's workdir persists across sessions;
 *   - no Xvfb spawn and no xdotool window/pointer driving: play mode never
 *     drives input, the user works the mouse and keyboard;
 *   - the console ring is bounded (64 KiB, ofconsole.h); phase-local stop
 *     pattern checks use ring offsets (boot phases produce far less than
 *     the cap, so the phase-local semantics hold in practice);
 *   - the PSMotherboard Gossamer check (pmg3dt) reads the persistent boot
 *     image instead of the golden (the harness checks its golden because
 *     its scratch is always a fresh copy; on a later run the boot image is
 *     what actually matters).
 */
#include <coplandhost/buf.h>
#include <coplandhost/emumachine.h>
#include <coplandhost/emusession.h>
#include <coplandhost/ofconsole.h>
#include <coplandhost/tllnub.h>

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "coplandhost/hfs_check.h"

/* --------------------------------------------------------------- session state */

static char *g_repo_root, *g_ws_root;
static char *g_golden, *g_rom, *g_dingus;
static char *g_data_dir, *g_img, *g_sidecar, *g_workdir, *g_nub_log_path;
static char *g_sock_path, *g_errlog;

static FILE *g_nub_log;
static int g_lock = -1; /* held while the session runs: one per data folder and machine */
static ch_emu_session g_emu;       /* child, serial socket, console ring */
static int g_selfstart;            /* the disk starts by itself: nothing is set or typed */
static char *g_sock_path_b;        /* DingusPPC's socket after a guest restart */
static struct stat g_sock_b_seen;  /* the one connected last */

static ch_tllnub_parser g_parser;
static ch_tllnub_responder g_resp;

static volatile sig_atomic_t g_stop;
static int g_shut;
static double g_boot_mono;     /* responder-loop t0 (harness boot_t0) */

static unsigned long g_events, g_dups, g_send_timeouts;
static uint64_t g_parser_overflows_seen;

/* --------------------------------------------------------------- small helpers */

static double mono(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static void iso_now(char *out, size_t cap)
{
    time_t t = time(NULL);
    struct tm tm;
    strftime(out, cap, "%Y-%m-%dT%H:%M:%S%z", localtime_r(&t, &tm));
}

static void log_line(const char *fmt, ...)
{
    va_list ap;
    if (!g_nub_log)
        return;
    va_start(ap, fmt);
    vfprintf(g_nub_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_nub_log);
    fflush(g_nub_log);
}

static void on_signal(int sig)
{
    (void)sig;
    g_stop = 1; /* the only thing a signal handler may do here */
}

/* Append to a log line, clamped so a truncated prefix can never underflow
 * the remaining capacity. Returns the (possibly clamped) offset. */
static int appendf(char *line, size_t cap, int off, const char *fmt, ...)
{
    va_list ap;
    int n;
    if (off < 0)
        off = 0;
    if ((size_t)off >= cap - 1)
        return off;
    va_start(ap, fmt);
    n = vsnprintf(line + off, cap - (size_t)off, fmt, ap);
    va_end(ap);
    if (n < 0)
        return off;
    return off + n; /* may exceed cap-1; the next call clamps */
}

/* Escape control bytes for the human-readable nub log (latin1 text passes
 * through; the harness keeps the decoded text verbatim in its JSON events). */
static void sanitize_log_text(char *s)
{
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c < 0x20 || c == 0x7f)
            *s = '.';
    }
}

static void log_event(const ch_tllnub_event *ev, int dup)
{
    char msg[512];
    char line[768];
    int off;
    double t = mono() - g_boot_mono;
    const char *name = ch_tllnub_type_name(ev->ptype);
    msg[0] = 0;
    if (ev->ptype == CH_TLLNUB_NOTE_PRINTF_MSG) {
        ch_tllnub_decode_0451(ev->pay, ev->pay_len, msg, sizeof msg);
        sanitize_log_text(msg);
    }
    off = appendf(line, sizeof line, 0,
                  "[+%7.2fs] seq=0x%04x type=0x%04x name=%s len=%lu dup=%d",
                  t, ev->seq, ev->ptype, name ? name : "?", (unsigned long)ev->pay_len, dup);
    if (ev->ptype == CH_TLLNUB_NOTE_PRINTF_MSG && msg[0])
        off = appendf(line, sizeof line, off, " msg=\"%s\"", msg);
    if (ev->ptype == CH_TLLNUB_NOTE_TASK_HALTED) {
        uint32_t hdr = 0, sub = 0;
        uint16_t exc = 0;
        int mask = ch_tllnub_decode_044d(ev->pay, ev->pay_len, &hdr, &exc, &sub);
        if (mask & 1)
            off = appendf(line, sizeof line, off, " hdr=0x%08x", hdr);
        if (mask & 2)
            off = appendf(line, sizeof line, off, " exc=0x%04x", exc);
        if (mask & 4)
            off = appendf(line, sizeof line, off, " sub=0x%08x", sub);
    }
    log_line("%s", line);
}

static void log_send_timeout(void *user, size_t len)
{
    (void)user;
    g_send_timeouts++;
    log_line("[+%7.2fs] type=0xfffe status=SERIAL_SEND_TIMEOUT detail=%lu B send blocked > 5 s",
             mono() - g_boot_mono, (unsigned long)len);
}

static void log_parser_overflows(void)
{
    if (g_parser.overflows != g_parser_overflows_seen) {
        g_parser_overflows_seen = g_parser.overflows;
        log_line("parser overflows: %llu byte(s) dropped at cap without a frame",
                 (unsigned long long)g_parser.overflows);
    }
}

/* Clean shutdown: stop the emulator, close everything, exit 0 (spec: no
 * stray processes, Ctrl-C clean). */
/* End the session and exit with <status>: 0 for normal endings (user stop,
 * window closed), 1 for tool-detected failures (OF prompt timeout, serial
 * error) so scripts and CI can tell them apart. */
static void shutdown_session(const char *reason, int status)
{
    if (g_shut)
        return;
    g_shut = 1;
    log_line("shutdown: %s", reason);
    ch_emu_stop_child(&g_emu);
    log_parser_overflows();
    if (g_emu.sock >= 0)
        close(g_emu.sock);
    log_line("totals: events=%lu duplicates=%lu send_timeouts=%lu", g_events, g_dups,
             g_send_timeouts);
    if (g_nub_log) {
        fclose(g_nub_log);
        g_nub_log = NULL;
    }
    printf("copland_play: session ended (%s). Log: %s\n", reason,
           g_nub_log_path ? g_nub_log_path : "(none)");
    exit(status);
}

/* --------------------------------------------------------------- serial I/O */

/* Feed bytes to the TLLNub parser and answer every whole frame per the
 * responder policy (paced, 3 ms per chunk — unpaced nub replies get dropped
 * by the guest; harness drain() comment, verified 2026-11-30). */
static void handle_llnub_bytes(const uint8_t *d, size_t n)
{
    ch_tllnub_event ev[CH_TLLNUB_PARSE_SLOTS];
    size_t k;
    ch_tllnub_parser_feed(&g_parser, d, n);
    while ((k = ch_tllnub_parser_parse(&g_parser, ev, CH_TLLNUB_PARSE_SLOTS)) > 0) {
        size_t i;
        for (i = 0; i < k; i++) {
            int dup = g_resp.have_last && ev[i].seq == g_resp.last_seq &&
                      ev[i].ptype == g_resp.last_type;
            uint8_t frames[2][CH_TLLNUB_FRAME_CAP];
            size_t flens[2], j, nf;
            g_events++;
            if (dup)
                g_dups++;
            log_event(&ev[i], dup);
            nf = ch_tllnub_responder_reply(&g_resp, ev[i].seq, ev[i].ptype,
                                           CH_TLLNUB_RESP_DEFAULT, frames, 2, flens);
            for (j = 0; j < nf; j++) {
                int rc = ch_ofconsole_send_paced(g_emu.sock, frames[j], flens[j], 3000, 5.0);
                if (rc == -1)
                    log_send_timeout(NULL, flens[j]); /* harness 0xFFFE parity: record, keep going */
                else if (rc == -2) {
                    log_line("serial write error during reply: %s", strerror(errno));
                    g_emu.eof = 1;
                    return;
                }
            }
        }
    }
    log_parser_overflows();
}

/* Session hooks: feed TLLNub frames (negative = fatal) and route diagnostics to the nub log. */
static int llnub_feed(void *user, const uint8_t *d, size_t n)
{
    (void)user;
    handle_llnub_bytes(d, n);
    return g_emu.eof ? -1 : 0;
}

static void session_log(void *user, const char *line)
{
    (void)user;
    log_line("%s", line);
}

/* Dump the console ring (most recent bytes received) to the nub log: when a
 * phase gives up, the log must say what the guest actually emitted. Escaped
 * printable ASCII; 64 bytes per line. */
static void log_ring_tail(const ch_console_ring *r, size_t max)
{
    size_t i, n = r->len < max ? r->len : max;
    log_line("ring tail dump: %lu of %lu bytes", (unsigned long)n, (unsigned long)r->len);
    const unsigned char *tail = r->buf + (r->len - n); /* the newest bytes */
    for (i = 0; i < n; i += 64) {
        char esc[64 * 5 + 1];
        size_t e = 0, m = (n - i < 64) ? n - i : 64, j;
        for (j = 0; j < m; j++) {
            unsigned char c = tail[i + j];
            if (c == '\r')
                esc[e++] = '\\', esc[e++] = 'r';
            else if (c == '\n')
                esc[e++] = '\\', esc[e++] = 'n';
            else if (c < 0x20 || c >= 0x7f)
                e += (size_t)sprintf(esc + e, "\\x%02x", c);
            else
                esc[e++] = (char)c;
        }
        esc[e] = '\0';
        log_line("ring[%lu]: %s", (unsigned long)(r->len - n + i), esc);
    }
}

/* --------------------------------------------------------------- responder loop */

/* The session's emulator, if it has ended (within about a second): reaped here, so that it is not signalled
 * afterwards (its number may be another process's by then). */
static int emulator_exited(int tries)
{
    for (;;) {
        int st;
        pid_t w = g_emu.child > 0 ? waitpid(g_emu.child, &st, WNOHANG) : 0;
        if (g_emu.child > 0 && w == g_emu.child) {
            log_line("emulator exited (status %d)", WIFEXITED(st) ? WEXITSTATUS(st) : -1);
            g_emu.child = -1;
            return 1;
        }
        if (--tries <= 0)
            return 0;
        usleep(50000);
    }
}

/* A guest restart makes DingusPPC rebuild the machine: it listens on a new socket, "dingussocket_b",
 * and never closes the old connection. A disk that starts by itself restarts the Mac once. */
static void follow_restart(void)
{
    struct stat st;
    int fd;
    if (stat(g_sock_path_b, &st) != 0 ||
        (st.st_ino == g_sock_b_seen.st_ino && st.st_mtime == g_sock_b_seen.st_mtime &&
         st.st_ctime == g_sock_b_seen.st_ctime))
        return;
    if ((fd = ch_emu_wait_socket(&g_emu, g_sock_path_b, "copland_play_sock")) < 0)
        return;
    g_sock_b_seen = st;
    ch_emu_adopt_socket(&g_emu, fd);
    ch_tllnub_parser_init(&g_parser);
    memset(&g_resp, 0, sizeof g_resp);
    log_line("the emulated Mac restarted; serial socket reconnected");
}

/* Indefinite single-threaded loop: pump the serial line, answer every nub
 * notification per policy, log everything. Ends on Ctrl-C (g_stop), serial
 * EOF, emulator exit or a serial write error. */
static void responder_loop(void)
{
    g_boot_mono = mono();
    log_line("responder loop start (indefinite; Ctrl-C or closing the window stops it)");
    while (!g_stop) {
        if (emulator_exited(1)) {
            shutdown_session("emulator exited", 0);
            return;
        }
        if (g_selfstart)
            follow_restart();
        {
            enum ch_drain_result dr = ch_emu_drain(&g_emu, 0.05, NULL, 1);
            if (g_selfstart && (dr == CH_DRAIN_EOF || dr == CH_DRAIN_ERR || g_emu.eof)) {
                /* the old socket went away with the old machine: wait for the new one */
                g_emu.eof = 0;
                usleep(100000);
                continue;
            }
            if (dr == CH_DRAIN_EOF || dr == CH_DRAIN_ERR || g_emu.eof) {
                /* a closed window ends the line a moment before the process can be reaped */
                if (emulator_exited(20))
                    shutdown_session("emulator exited", 0);
                shutdown_session(dr == CH_DRAIN_EOF ? "serial EOF, the emulator is still running"
                                                    : "serial line error", 1);
                return;
            }
        }
    }
    shutdown_session("interrupt (signal)", 0);
}

/* --------------------------------------------------------------- image handling */

/* The golden copy: any failure ends the program (no emulator is running yet). */
static void copy_golden(const char *src, const char *dst, char out_hex[65])
{
    char err[4096];
    if (ch_emu_copy_sha256(src, dst, out_hex, err, sizeof err) != 0)
        ch_die("%s", err);
}

/* 1 when the disk starts by itself: one of its Apple_Driver43 partitions begins with Power
 * Patcher's loader (source/boot/selfstart/loader.s, "CLdr" at byte 4). Such a disk needs no boot
 * words: on Open Firmware machines its 'boot' 2 stores the start settings and restarts once. */
static int disk_starts_itself(const char *img)
{
    unsigned char map[64 * 512], head[8];
    FILE *f = fopen(img, "rb");
    int i, ok = 0;
    if (!f)
        return 0;
    if (fread(map, 1, sizeof map, f) == sizeof map) {
        for (i = 1; !ok && i < 64 && map[i * 512] == 'P' && map[i * 512 + 1] == 'M'; i++) {
            const unsigned char *e = map + i * 512;
            long start = (long)e[8] << 24 | (long)e[9] << 16 | (long)e[10] << 8 | e[11];
            if (strncmp((const char *)e + 48, "Apple_Driver43", 32) == 0 && start >= 0 && start < 0x400000 &&
                fseek(f, start * 512, SEEK_SET) == 0 && fread(head, 1, sizeof head, f) == sizeof head)
                ok = memcmp(head + 4, "CLdr", 4) == 0;
        }
    }
    fclose(f);
    return ok;
}

/* The G3 root check of a disk that was not checked: the readers end the process on a disk they cannot take,
 * so a child reads it. 0 (not a native root) when it cannot be read, which is said; the disk boots anyway. */
static int native_g3_root_unchecked(const char *image)
{
    int st = 0;
    pid_t pid;
    fflush(NULL);
    pid = fork();
    if (pid == 0) {
        if (g_nub_log)
            fclose(g_nub_log);
        g_nub_log = NULL;
        _exit(10 + ch_emu_native_g3_root(&g_emu, image, CH_EMU_G3_PLAY_LEN));
    }
    while (pid > 0 && waitpid(pid, &st, 0) < 0)
        if (errno != EINTR)
            pid = -1;
    if (pid > 0 && WIFEXITED(st) && (WEXITSTATUS(st) == 10 || WEXITSTATUS(st) == 11))
        return WEXITSTATUS(st) - 10;
    fprintf(stderr, "copland_play: the volume on %s cannot be read; booting it as --skip-disk-check asks\n", image);
    log_line("the volume cannot be read: booting with the legacy root block");
    return 0;
}

/* --------------------------------------------------------------- paths */

/* Resolve a repo-relative candidate against <repo>/<rel> then
 * <workspace>/<rel> (the harness's _first_existing chains). Dies listing
 * every path tried when none exists. */
static char *resolve_candidate(const char *rel)
{
    char *in_repo = ch_path_join(g_repo_root, rel);
    char *in_ws = ch_path_join(g_ws_root, rel);
    char tried[4096];
    size_t off;
    if (ch_path_exists(in_repo))
        return in_repo;
    off = (size_t)snprintf(tried, sizeof tried, "%s", in_repo);
    if (ch_path_exists(in_ws))
        return in_ws;
    snprintf(tried + off, sizeof tried - off, "; %s", in_ws);
    ch_die("required file not found; tried: %s", tried);
    return NULL; /* not reached */
}

/* Walk up from start looking for a directory that holds third_party/dingusppc
 * (the repo-root marker). Returns a malloc'd path or NULL. */
static char *find_repo_from(const char *start)
{
    char buf[4096];
    if (!start || !*start)
        return NULL;
    snprintf(buf, sizeof buf, "%s", start);
    for (;;) {
        char *probe = ch_path_join(buf, "third_party/dingusppc");
        int found = ch_path_exists(probe);
        free(probe);
        if (found)
            return ch_xstrdup(buf);
        {
            char *slash = strrchr(buf + 1, '/');
            if (slash) {
                *slash = 0; /* move up one directory */
                continue;
            }
            if (buf[0] == '/' && buf[1] != 0) {
                buf[1] = 0; /* last candidate: the root "/" */
                probe = ch_path_join(buf, "third_party/dingusppc");
                found = ch_path_exists(probe);
                free(probe);
                if (found)
                    return ch_xstrdup(buf);
            }
            break;
        }
    }
    return NULL;
}

static char *find_repo_root(void)
{
    const char *env = getenv("COPLAND_REPO_ROOT");
    char *r, cwd[4096], exe[4096];
    ssize_t l;
    if (env && *env) {
        char *abs = ch_abspath(env);
        char *probe = ch_path_join(abs, "third_party/dingusppc");
        int found = ch_path_exists(probe);
        free(probe);
        if (found)
            return abs;
        fprintf(stderr, "copland_play: COPLAND_REPO_ROOT=%s does not look like the repo\n", env);
        free(abs);
    }
    if (getcwd(cwd, sizeof cwd)) {
        r = find_repo_from(cwd);
        if (r)
            return r;
    }
    l = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (l > 0) {
        exe[l] = 0;
        {
            char *slash = strrchr(exe, '/');
            if (slash)
                *slash = 0;
            r = find_repo_from(exe);
            if (r)
                return r;
        }
    }
    ch_die("cannot locate the copland-os repo root (run from inside the repo "
           "tree, or set COPLAND_REPO_ROOT)");
    return NULL; /* not reached */
}

/* First-use NVRAM/PRAM seeding. The harness seeds every fresh run directory from
 * env_root/golden (copland_stress_env._seed_nvram_files: nvram.bin + pram.bin);
 * without seeds dingus zeroes both NVRAM devices and Open Firmware takes a much
 * slower boot path (observed 2026-12-13: the "0 > " prompt missed the 12 s wait
 * window, then the boot words were typed blind). This tool's workdir is
 * persistent, so only missing files are seeded. Env-root fallback mirrors the
 * harness's DEFAULT_ENV_ROOT: workspace artifacts/copland_emu/b2s_stress_env
 * first, then the repo's build/b2s_stress_env. Missing seeds are tolerated:
 * dingus falls back to zeroed NVRAM, like a virgin machine. */
static void seed_nvram_if_absent(const char *workdir)
{
    static const char *goldens[] = {
        "artifacts/copland_emu/b2s_stress_env/golden",
        "build/b2s_stress_env/golden"
    };
    static const char *names[] = { "nvram.bin", "pram.bin" };
    size_t ni, i;
    for (ni = 0; ni < sizeof names / sizeof names[0]; ni++) {
        ch_emu_seed cand[4]; /* each folder in the workspace, then in the repository */
        char *src[4];
        char err[4096];
        char *dst = ch_path_join(workdir, names[ni]);
        for (i = 0; i < 4; i++) {
            char *dir = ch_path_join(i % 2 == 0 ? g_ws_root : g_repo_root, goldens[i / 2]);
            src[i] = ch_path_join(dir, names[ni]);
            free(dir);
            cand[i].path = src[i];
            cand[i].label = goldens[i / 2];
        }
        if (ch_emu_seed_file(&g_emu, dst, cand, 4, err, sizeof err) != 0)
            ch_die("%s", err);
        for (i = 0; i < 4; i++)
            free(src[i]);
        free(dst);
    }
}

/* --------------------------------------------------------------- one session */

/* Takes the lock of this machine's state in the data folder, or ends the program naming the session that has
 * it. Held until the process ends; the emulator does not inherit it (close-on-exec, and its child closes
 * every descriptor above 2). Taken before anything there is copied, truncated or removed. */
static void lock_session(const char *path, const char *machine)
{
    char who[128] = { 0 }, iso[64];
    ssize_t n;
    g_lock = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (g_lock < 0)
        ch_die("cannot open %s: %s", path, strerror(errno));
    if (flock(g_lock, LOCK_EX | LOCK_NB) != 0) {
        if (errno != EWOULDBLOCK)
            ch_die("cannot lock %s: %s", path, strerror(errno));
        n = read(g_lock, who, sizeof who - 1);
        who[n > 0 ? n : 0] = 0;
        who[strcspn(who, "\n")] = 0;
        ch_die("a session for %s is already running on this data folder (%s). Close it first.", machine,
               who[0] ? who : "it has not written its number yet");
    }
    iso_now(iso, sizeof iso);
    snprintf(who, sizeof who, "process %ld, started %s\n", (long)getpid(), iso);
    if (ftruncate(g_lock, 0) != 0 || write(g_lock, who, strlen(who)) != (ssize_t)strlen(who))
        ch_die("cannot write %s: %s", path, strerror(errno));
}

/* --------------------------------------------------------------- usage */

static void usage(FILE *out)
{
    fprintf(out,
"copland_play — INTERIM DEVELOPER play mode for Copland on DingusPPC\n"
"(ADR-0009 Phase 3, B4 step 3; not a product)\n"
"\n"
"Usage: copland_play --machine pm7500|pmg3dt|pm7100 [--ram MB] [--fresh]\n"
"                   [--skip-disk-check]\n"
"\n"
"  --machine <m>  target machine (required)\n"
"  --ram <MB>     total RAM (default 128; validated per machine's bank map)\n"
"  --fresh        re-copy the golden image and wipe nvram.bin/pram.bin\n"
"  --skip-disk-check  boot even if the disk check below finds problems\n"
"  --help         this text\n"
"\n"
"Before every boot the persistent image gets a read-only HFS check (a fraction of\n"
"a second). Copland never checks a volume itself after a hard stop. If the\n"
"check finds problems they are listed, nothing boots and the exit status is\n"
"1: run again with --skip-disk-check to boot anyway, or with --fresh to\n"
"start over from the golden copy (this discards the changes you made on the\n"
"disk, and the emulator's nvram.bin/pram.bin).\n"
"\n"
"Boots the current Copland golden for the machine in a visible DingusPPC\n"
"window, types the Open Firmware boot words (pm7500), the Gossamer shim\n"
"(pmg3dt) or nothing at all (pm7100: its ROM self-boots), then runs the\n"
"interim TLLNub responder: guest PrintfMsg notifications are continued and\n"
"TaskHalted notifications propagate, so the system stays alive instead of\n"
"halting for a debugger. Mouse and keyboard are yours — this tool never\n"
"drives input. Ctrl-C (or closing the window) stops the session cleanly.\n"
"\n"
"A disk that starts by itself (one Power Patcher built) gets no emulator\n"
"settings and no boot words; on Open Firmware machines it restarts once the\n"
"first time.\n"
"\n"
"State lives in $XDG_DATA_HOME/copland-play (default ~/.local/share/...):\n"
"  <machine>.img        persistent disk — your changes survive restarts\n"
"  <machine>.img.sha256 provenance of the last golden copy (never re-checked)\n"
"  <machine>/           emulator workdir (nvram.bin, pram.bin, emu_stderr.log)\n"
"  <machine>-nub.log    appended session log (every nub event, timestamped)\n"
"  <machine>.lock       one session at a time per data folder and machine\n"
"\n"
"Requires DISPLAY (X11). SDL_VIDEODRIVER=x11 is forced and WAYLAND_DISPLAY\n"
"removed, like the B2-S harness. For a silent session set\n"
"SDL_AUDIODRIVER=dummy in the environment.\n");
}

/* --------------------------------------------------------------- main */

int main(int argc, char **argv)
{
    const char *machine_name = NULL;
    int ram = 128, fresh = 0, skip_check = 0, i;
    const ch_emu_machine *m = NULL;
    char iso[64], sha_hex[65];
    const char *err;
    int keep_legacy_root = 1;

    ch_set_progname("copland_play");
    ch_emu_session_init(&g_emu, &g_stop, llnub_feed, NULL);
    g_emu.log = session_log;
    g_emu.send_timeout = log_send_timeout;
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGHUP, on_signal); /* the terminal closed */
    signal(SIGQUIT, on_signal);
    signal(SIGPIPE, SIG_IGN);
    g_emu.die_with_parent = 1; /* also a killed copland_play leaves no emulator behind */

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--machine") == 0 && i + 1 < argc)
            machine_name = argv[++i];
        else if (strcmp(argv[i], "--ram") == 0 && i + 1 < argc) {
            char *end;
            long v = strtol(argv[++i], &end, 10);
            if (*end != 0 || v < 0 || v > 4096)
                ch_die("bad --ram value '%s'", argv[i]);
            ram = (int)v;
        } else if (strcmp(argv[i], "--fresh") == 0)
            fresh = 1;
        else if (strcmp(argv[i], "--skip-disk-check") == 0)
            skip_check = 1;
        else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            usage(stdout);
            return 0;
        } else
            ch_die("unknown argument '%s' (see --help)", argv[i]);
    }
    if (!machine_name) {
        usage(stderr);
        return 1;
    }
    /* play mode supports the three current builds; the library's table also holds cstd's model rows */
    if (strcmp(machine_name, "pm7500") == 0 || strcmp(machine_name, "pm7100") == 0 ||
        strcmp(machine_name, "pmg3dt") == 0)
        m = ch_emu_machine_find(machine_name);
    if (!m)
        ch_die("unknown machine '%s' (supported: pm7500, pmg3dt, pm7100)", machine_name);

    /* Validate the RAM total up front (bank maps). */
    {
        int sizes[CH_EMU_MAX_BANKS];
        if (ch_emu_bank_sizes(m, ram, sizes, &err) < 0)
            ch_die("unsupported --ram %d for %s: %s", ram, m->name, err ? err : "?");
    }

    g_repo_root = find_repo_root();
    g_ws_root = ch_dirname(g_repo_root);

    g_golden = resolve_candidate(m->image_rel);
    {
        size_t k;
        for (k = 0; k < m->roms_n && !g_rom; k++) {
            char *in_repo = ch_path_join(g_repo_root, m->roms[k]);
            char *in_ws = ch_path_join(g_ws_root, m->roms[k]);
            if (ch_path_exists(in_repo))
                g_rom = in_repo;
            else if (ch_path_exists(in_ws))
                g_rom = in_ws;
            if (!g_rom) {
                free(in_repo);
                free(in_ws);
            }
        }
        if (!g_rom)
            ch_die("ROM missing for %s (checked assets/rom and the workspace fallbacks)",
                   m->name);
    }
    g_dingus = resolve_candidate("third_party/dingusppc/build/bin/dingusppc");

    /* Persistent state layout. */
    {
        const char *xdg = getenv("XDG_DATA_HOME");
        const char *home = getenv("HOME");
        char *base;
        if (xdg && *xdg)
            base = ch_path_join(xdg, "copland-play");
        else if (home && *home) {
            char *h = ch_path_join(home, ".local/share");
            base = ch_path_join(h, "copland-play");
            free(h);
        } else
            ch_die("neither XDG_DATA_HOME nor HOME is set; cannot place play state");
        if (ch_mkdirs(base) != 0)
            ch_die("cannot create %s: %s", base, strerror(errno));
        g_data_dir = base;
    }
    {
        char nm[512];
        snprintf(nm, sizeof nm, "%s.img", m->name);
        g_img = ch_path_join(g_data_dir, nm);
        snprintf(nm, sizeof nm, "%s.img.sha256", m->name);
        g_sidecar = ch_path_join(g_data_dir, nm);
        snprintf(nm, sizeof nm, "%s-nub.log", m->name);
        g_nub_log_path = ch_path_join(g_data_dir, nm);
    }
    {
        char nm[512];
        char *lock;
        snprintf(nm, sizeof nm, "%s.lock", m->name);
        lock = ch_path_join(g_data_dir, nm);
        lock_session(lock, m->name);
        free(lock);
    }
    g_workdir = ch_path_join(g_data_dir, m->name);
    if (ch_mkdirs(g_workdir) != 0)
        ch_die("cannot create %s: %s", g_workdir, strerror(errno));
    g_sock_path = ch_path_join(g_workdir, "dingussocket");
    g_sock_path_b = ch_path_join(g_workdir, "dingussocket_b");
    g_errlog = ch_path_join(g_workdir, "emu_stderr.log");

    g_nub_log = fopen(g_nub_log_path, "a");
    if (!g_nub_log)
        ch_die("cannot open log %s: %s", g_nub_log_path, strerror(errno));

    iso_now(iso, sizeof iso);
    log_line("=== copland_play session %s ===", iso);
    log_line("machine=%s ram=%d MB fresh=%d", m->name, ram, fresh);
    log_line("golden=%s", g_golden);
    log_line("rom=%s", g_rom);
    log_line("emulator=%s", g_dingus);
    log_line("image=%s", g_img);
    log_line("workdir=%s", g_workdir);

    /* DISPLAY: play mode needs a visible window and does not spawn Xvfb.
     * Checked before the banner and any image copying. */
    if (!getenv("DISPLAY") || !*getenv("DISPLAY"))
        ch_die("DISPLAY is not set; play mode needs an X display (start your "
               "desktop session, or Xvfb, and set DISPLAY — the B2-S harness "
               "spawns Xvfb itself, this interim tool does not)");

    /* Banner: stdout + log (spec: the interim tool says it is interim). */
    printf(
"==================================================================\n"
" copland_play — INTERIM DEVELOPER play mode (B4 step 3, ADR-0009)\n"
"==================================================================\n"
" machine: %s   ram: %d MB\n"
" image:   %s\n"
" This is an interim developer tool, not a product. The built-in\n"
" TLLNub responder answers guest debugger notifications automatically\n"
" (PrintfMsg continued, TaskHalted propagated), so the system stays\n"
" alive instead of halting for a debugger. Mouse and keyboard are\n"
" yours: this tool never drives input. Ctrl-C stops the session\n"
" cleanly; closing the emulator window ends it too.\n"
"==================================================================\n",
        m->name, ram, g_img);
    log_line("banner: INTERIM DEVELOPER play mode announced on stdout");

    {
        struct stat a, b;
        if (stat(g_img, &a) == 0 && stat(g_golden, &b) == 0 && a.st_dev == b.st_dev && a.st_ino == b.st_ino)
            ch_die("%s is the golden image %s itself (a link): it is not booted (Rule 15)", g_img, g_golden);
    }

    /* Persistent image: copy the golden on first run / --fresh; the sha256
     * sidecar records provenance at copy time and is never re-verified. */
    if (fresh || !ch_path_exists(g_img)) {
        copy_golden(g_golden, g_img, sha_hex);
        {
            char side[8192];
            snprintf(side, sizeof side, "golden=%s\ngolden_sha256=%s\ncopied=%s\n",
                     g_golden, sha_hex, iso);
            if (ch_write_file(g_sidecar, side, strlen(side)) != 0)
                ch_die("cannot write sidecar %s", g_sidecar);
        }
        log_line("golden image copied to %s (sha256 %s); sidecar written", g_img, sha_hex);
    } else {
        log_line("using persistent image %s (sidecar provenance not re-checked)", g_img);
    }
    if (fresh) {
        char *nv = ch_path_join(g_workdir, "nvram.bin");
        char *pr = ch_path_join(g_workdir, "pram.bin");
        if (unlink(nv) == 0)
            log_line("--fresh: removed %s", nv);
        if (unlink(pr) == 0)
            log_line("--fresh: removed %s", pr);
        free(nv);
        free(pr);
    }
    /* Disk check (owner decision 2026-12-19): Copland never checks a volume after a hard stop,
     * so look at the persistent image before booting it. Read-only; problems stop the boot. */
    if (skip_check) {
        log_line("disk check skipped (--skip-disk-check)");
    } else {
        ch_hfs_check hc;
        if (ch_hfs_check_image(g_img, &hc) != 0) {
            fprintf(stderr, "copland_play: the disk check could not read %s: %s\n", g_img, hc.error);
            fprintf(stderr, "Run again with --skip-disk-check to boot anyway%s.\n",
                    fresh ? "" : ", or with --fresh to start over from the golden copy");
            return 1;
        }
        if (ch_hfs_check_total(&hc) == 0) {
            log_line("disk check: %s is clean (%lu files, %lu folders)", g_img, (unsigned long)hc.n_files,
                     (unsigned long)hc.n_folders);
            ch_hfs_check_free(&hc);
        } else {
            size_t k;
            fprintf(stderr, "\ncopland_play: the disk check found %lu problem(s) on %s:\n",
                    (unsigned long)ch_hfs_check_total(&hc), g_img);
            for (k = 0; k < hc.n_problems; k++)
                fprintf(stderr, "  - %s\n", hc.problems[k].text);
            if (hc.n_dropped)
                fprintf(stderr, "  - ... and %lu more\n", (unsigned long)hc.n_dropped);
            fprintf(stderr,
                    "\nNothing was booted. Copland does not repair a disk after a hard stop, so booting this\n"
                    "image may make the damage worse. To continue:\n"
                    "  * boot anyway:             run the same command again with --skip-disk-check\n");
            if (fresh)
                fprintf(stderr, "  * the golden copy itself failed the check: report it, it should be clean.\n");
            else
                fprintf(stderr,
                        "  * start over from the golden copy:  run again with --fresh\n"
                        "    (this throws away everything you changed on the disk, and nvram.bin/pram.bin)\n");
            log_line("disk check: %lu problem(s); not booting", (unsigned long)ch_hfs_check_total(&hc));
            ch_hfs_check_free(&hc);
            return 1;
        }
    }
    g_selfstart = disk_starts_itself(g_img);
    {
        /* NVRAM and PRAM made for the other kind of disk would get in the way (auto-boot off), so
         * they go when the kind changes; the marker file says what the last session used */
        char *mark = ch_path_join(g_workdir, "selfstart");
        if (g_selfstart != ch_path_exists(mark)) {
            char *nv = ch_path_join(g_workdir, "nvram.bin");
            char *pr = ch_path_join(g_workdir, "pram.bin");
            unlink(nv);
            unlink(pr);
            free(nv);
            free(pr);
            if (g_selfstart) {
                if (ch_write_file(mark, "", 0) != 0)
                    ch_die("cannot write %s", mark);
            } else {
                unlink(mark);
            }
        }
        free(mark);
        if (g_selfstart)
            log_line("the disk starts by itself: no settings, no boot words");
    }
    unlink(g_sock_path);
    unlink(g_sock_path_b);
    /* Harness parity (copland_stress_env.py _seed_nvram_files): the seeds are
     * pm7500 Open Firmware NVRAM/PRAM files, and PDM boards have no OF to
     * read them, so pm7100 starts without them, as the verified 7100 boots do. */
    if (g_selfstart)
        log_line("NVRAM/PRAM seeding skipped (the disk stores its own start settings)");
    else if (m->family != CH_EMU_PDM)
        seed_nvram_if_absent(g_workdir);
    else
        log_line("pm7100: NVRAM/PRAM seeding skipped (PDM, no Open Firmware; harness parity)");

    /* pmg3dt: native G3 root check on the boot image (decides the shim's
     * LEGACY-ROOT-7200 block). */
    if (m->family == CH_EMU_GOSSAMER) {
        int native = skip_check ? native_g3_root_unchecked(g_img)
                                : ch_emu_native_g3_root(&g_emu, g_img, CH_EMU_G3_PLAY_LEN);
        keep_legacy_root = !native;
        log_line("PSMotherboard AAPL,Gossamer check: native_g3_root=%d -> keep_legacy_root=%d",
                 native, keep_legacy_root);
    }

    {
        static const char *const set[] = { "SDL_VIDEODRIVER=x11" };
        ch_emu_argv_opts opts;
        ch_emu_argv cmd;
        char argv_line[4096];
        char **envp;
        size_t off = 0, k;
        memset(&opts, 0, sizeof opts);
        opts.dingus = g_dingus;
        opts.rom = g_rom;
        opts.image = g_img;
        opts.ram_mb = ram;
        /* PDM boards carry no OF environment; a disk that starts by itself gets no settings */
        opts.setenv = !g_selfstart;
        if (ch_emu_argv_build(m, &opts, &cmd, &err) != 0)
            ch_die("unsupported --ram %d for %s: %s", ram, m->name, err ? err : "?");
        for (k = 0; k < cmd.argc; k++) {
            const char *a = cmd.argv[k];
            int needs_q = strchr(a, ' ') != NULL;
            off = (size_t)appendf(argv_line, sizeof argv_line, (int)off, " %s%s%s",
                                  needs_q ? "\"" : "", a, needs_q ? "\"" : "");
        }
        log_line("emulator argv:%s", argv_line);

        envp = ch_emu_build_env(set, 1, NULL, 0);
        if (ch_emu_spawn(&g_emu, cmd.argv, envp, g_workdir, g_errlog) != 0)
            ch_die("fork: %s", strerror(errno));
        free(envp);
    }
    log_line("emulator spawned (pid %ld); waiting for the serial socket", (long)g_emu.child);

    if (ch_emu_connect(&g_emu, g_sock_path, "copland_play_sock") != 0) {
        if (g_stop)
            shutdown_session("interrupt (signal)", 0);
        if (emulator_exited(1))
            log_line("the emulator ended before it opened its serial socket");
        log_line("serial socket %s never appeared (wait window elapsed)", g_sock_path);
        ch_emu_stop_child(&g_emu);
        log_parser_overflows();
        log_line("totals: events=%lu duplicates=%lu send_timeouts=%lu", g_events, g_dups,
                 g_send_timeouts);
        fclose(g_nub_log);
        fprintf(stderr, "copland_play: serial socket wait failed — see %s and %s\n",
                g_errlog, g_nub_log_path);
        return 1;
    }
    log_line("serial socket connected");

    ch_tllnub_parser_init(&g_parser);
    memset(&g_resp, 0, sizeof g_resp);

    /* Boot words per machine (harness start_and_boot_desktop). */
    if (g_selfstart) {
        if (stat(g_sock_path_b, &g_sock_b_seen) != 0)
            memset(&g_sock_b_seen, 0, sizeof g_sock_b_seen);
        log_line("no boot words typed");
    } else if (m->family != CH_EMU_PDM) {
        int rc = ch_emu_wait_prompt(&g_emu);
        if (rc == CH_OF_PROMPT_FOUND)
            rc = m->family == CH_EMU_OF105 ? ch_emu_type_pm7500(&g_emu)
                                           : ch_emu_type_gossamer(&g_emu, keep_legacy_root);
        if (rc == CH_OF_PROMPT_TIMEOUT) {
            log_ring_tail(&g_emu.ring, 2048);
            log_line("FATAL: Open Firmware prompt '0 > ' never appeared within 12 s");
            shutdown_session("OF prompt timeout", 1);
        } else if (rc == CH_OF_PROMPT_EOF || rc == CH_OF_PROMPT_ERR || g_emu.eof) {
            if (emulator_exited(20))
                shutdown_session("emulator exited", 0);
            shutdown_session("serial error during boot words", 1);
        }
        else if (rc == CH_OF_PROMPT_SIGNAL || g_stop)
            shutdown_session("interrupt during boot words", 0);
    } else {
        log_line("PDM board: the ROM boots the disk on its own; no boot words typed "
                 "(harness NO_OPEN_FIRMWARE_MACHINES)");
    }

    responder_loop();
    return 0; /* not reached: shutdown_session exits */
}