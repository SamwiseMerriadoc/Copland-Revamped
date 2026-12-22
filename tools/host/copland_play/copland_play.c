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
#include <copland_play/bootwords.h>

#include <coplandhost/buf.h>
#include <coplandhost/hfs.h>
#include <coplandhost/ofconsole.h>
#include <coplandhost/sha256.h>
#include <coplandhost/tllnub.h>

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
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

#include "coplandhost/hfs_check.h"

/* --------------------------------------------------------------- machine table */

enum { M_PM7500, M_PM7100, M_PMG3DT };

typedef struct {
    const char *name;        /* machine id passed to DingusPPC -m */
    int kind;                /* M_PM7500 / M_PM7100 / M_PMG3DT */
    const char *golden_rel;  /* repo-relative golden image (CST DEFAULT_IMAGES) */
    const char *const *roms; /* ROM candidates, first existing wins (_first_existing) */
    size_t roms_n;
    int cpu;                 /* 0 = no --cpu flag (harness omits it for pmg3dt/pm7100) */
} machine_t;

/* ROM candidate lists mirror copland_stress_env's _first_existing() chains
 * (repo assets/ first, then the workspace fallbacks; resolution tries
 * <repo>/<rel> then <workspace>/<rel> for every entry). */
static const char *const PM7500_ROMS[] = {
    "assets/rom/1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM",
    "user_uploaded_files/ttl=63d/user_uploaded/"
    "1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM",
};
static const char *const PM7100_ROMS[] = {
    "assets/rom/1995-01 - 9B7A3AAD - Power Mac 7100 (newer).ROM",
    "Old_World_Mac_Roms/4MB ROMs/1995-01 - 9B7A3AAD - Power Mac 7100 (newer).ROM",
};
static const char *const PMG3DT_ROMS[] = {
    "assets/rom/1997-11 - 79D68D63 - Power Mac G3 desktop.ROM",
    "artifacts/copland_emu/roms/1997-11 - 79D68D63 - Power Mac G3 desktop.ROM",
};

static const machine_t MACHINES[] = {
    { "pm7500", M_PM7500, "assets/disk-images/copland_b3_piedmont_256mb_pm7500.img",
      PM7500_ROMS, sizeof PM7500_ROMS / sizeof PM7500_ROMS[0], 601 },
    { "pm7100", M_PM7100, "assets/disk-images/copland_b3_piedmont_256mb_pm7100.img",
      PM7100_ROMS, sizeof PM7100_ROMS / sizeof PM7100_ROMS[0], 0 },
    { "pmg3dt", M_PMG3DT, "assets/disk-images/copland_b3_piedmont_256mb_gossamer.img",
      PMG3DT_ROMS, sizeof PMG3DT_ROMS / sizeof PMG3DT_ROMS[0], 0 },
};
#define NMACHINES ((int)(sizeof MACHINES / sizeof MACHINES[0]))

/* --------------------------------------------------------------- RAM bank maps
 * Ports of pdm_ram_bank_args / tnt_ram_bank_args / ram_mb_to_bank_args /
 * gossamer_ram_bank_args. Each appends "--rambankN_size"/"<MB>" entries to
 * cmd[at..] and returns the count added, or -1 with *err set for an
 * unsupported total. Strings come from a fixed pool (lives until execve). */

static char g_bank_pool[64][24];
static int g_bank_pool_n;

static char *bank_str(const char *fmt, int v)
{
    char *p;
    if (g_bank_pool_n >= (int)(sizeof g_bank_pool / sizeof g_bank_pool[0]))
        ch_die("bank pool exhausted");
    p = g_bank_pool[g_bank_pool_n++];
    snprintf(p, 24, fmt, v);
    return p;
}

/* ram_mb_to_bank_args: pm7500 Hammerhead DIMM banks. */
static int hammerhead_bank_args(int ram, char **cmd, int at, const char **err)
{
    static const int map[] = { 16, 32, 64, 128, 256 };
    size_t i;
    for (i = 0; i < sizeof map / sizeof map[0]; i++) {
        if (map[i] == ram) {
            int banks = (ram == 256) ? 2 : 1;
            int sz = (ram == 256) ? 128 : ram;
            int b;
            for (b = 1; b <= banks; b++) {
                cmd[at + (b - 1) * 2] = bank_str("--rambank%d_size", b);
                cmd[at + (b - 1) * 2 + 1] = bank_str("%d", sz);
            }
            return banks * 2;
        }
    }
    *err = "unsupported; supported totals: 16, 32, 64, 128, 256";
    return -1;
}

/* pdm_ram_bank_args: PDM boards (8 MB on the board plus SIMMs). */
static int pdm_bank_args(int ram, char **cmd, int at, const char **err)
{
    if (ram == 64 || ram == 128 || ram == 256) { /* verified mapping: 2 SIMMs */
        int sz = (ram == 64) ? 32 : (ram == 128) ? 64 : 128;
        cmd[at] = bank_str("--rambank1_size", 1);
        cmd[at + 1] = bank_str("%d", sz);
        cmd[at + 2] = bank_str("--rambank2_size", 2);
        cmd[at + 3] = bank_str("%d", sz);
        return 4;
    }
    if (ram == 2 || ram == 4 || ram == 8 || ram == 16 || ram == 32) {
        cmd[at] = bank_str("--rambank1_size", 1);
        cmd[at + 1] = bank_str("%d", ram);
        return 2;
    }
    if (ram == 0)
        return 0;
    if (ram % 2 == 0) { /* two equal banks (DingusPPC) */
        int half = ram / 2;
        if (half == 2 || half == 4 || half == 8 || half == 16 || half == 32 ||
            half == 64 || half == 128) {
            cmd[at] = bank_str("--rambank1_size", 1);
            cmd[at + 1] = bank_str("%d", half);
            cmd[at + 2] = bank_str("--rambank2_size", 2);
            cmd[at + 3] = bank_str("%d", half);
            return 4;
        }
    }
    *err = "unsupported PDM SIMM total (one bank of 2..32 MB or two equal banks of 2..128 MB)";
    return -1;
}

/* tnt_fill_bank_args: pm7500 above 256 MB — fill banks of up to 128 MB from
 * rambank1, largest first, exactly like the harness's greedy fill. */
static int tnt_fill_bank_args(int ram, char **cmd, int at, const char **err)
{
    static const int sizes[] = { 128, 64, 32, 16, 8, 4 };
    const int banks = 12; /* pm7500 */
    int left = ram, n = 1, added = 0;
    while (left > 0) {
        int sz = 0, i;
        if (n > banks) {
            *err = "does not fit the machine's 12 DingusPPC banks";
            return -1;
        }
        for (i = 0; i < 6; i++)
            if (sizes[i] <= left) { sz = sizes[i]; break; }
        if (sz == 0) { /* left in 1..3 MB: no bank fits (Python: StopIteration) */
            *err = "total is not a sum of 4/8/16/32/64/128 MB banks";
            return -1;
        }
        cmd[at + added] = bank_str("--rambank%d_size", n);
        cmd[at + added + 1] = bank_str("%d", sz);
        added += 2;
        left -= sz;
        n++;
    }
    return added;
}

/* gossamer_ram_bank_args: pmg3dt (Beige G3). <=256 MB uses the same DIMM
 * map as the pm7500; 512/768 MB are N x 256 MB banks from slot 1. */
static int gossamer_bank_args(int ram, char **cmd, int at, const char **err)
{
    if (ram <= 256)
        return hammerhead_bank_args(ram, cmd, at, err);
    if (ram == 512 || ram == 768) {
        int n = ram / 256, b;
        for (b = 1; b <= n; b++) {
            cmd[at + (b - 1) * 2] = bank_str("--rambank%d_size", b);
            cmd[at + (b - 1) * 2 + 1] = bank_str("%d", 256);
        }
        return n * 2;
    }
    *err = "unsupported; supported: 16..256 as the pm7500 map, 512, 768";
    return -1;
}

/* Validate (or build) the bank args for the machine/total. Returns the count
 * of argv entries added at cmd[at..], or -1 with *err set. */
static int bank_args_for(const machine_t *m, int ram, char **cmd, int at, const char **err)
{
    switch (m->kind) {
    case M_PM7100:
        return pdm_bank_args(ram, cmd, at, err);
    case M_PMG3DT:
        return gossamer_bank_args(ram, cmd, at, err);
    default: /* M_PM7500 */
        if (ram <= 256)
            return hammerhead_bank_args(ram, cmd, at, err);
        return tnt_fill_bank_args(ram, cmd, at, err);
    }
}

/* --------------------------------------------------------------- session state */

static int g_ram = 128;

static char *g_repo_root, *g_ws_root;
static char *g_golden, *g_rom, *g_dingus;
static char *g_data_dir, *g_img, *g_sidecar, *g_workdir, *g_nub_log_path;
static char *g_sock_path, *g_errlog;

static FILE *g_nub_log;
static int g_sock = -1;
static int g_selfstart;            /* the disk starts by itself: nothing is set or typed */
static char *g_sock_path_b;        /* DingusPPC's socket after a guest restart */
static struct stat g_sock_b_seen;  /* the one connected last */
static pid_t g_child = -1;

static ch_console_ring g_ring;
static ch_tllnub_parser g_parser;
static ch_tllnub_responder g_resp;

static volatile sig_atomic_t g_stop;
static volatile sig_atomic_t g_eof;
static int g_shut;
static size_t g_phase_start;   /* ring offset where the current phase began */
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

static void log_send_timeout(size_t len)
{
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

/* SIGTERM the child, reap within 5 s, SIGKILL as last resort. */
static void stop_child(void)
{
    if (g_child <= 0)
        return;
    {
        int st;
        double deadline = mono() + 5.0;
        kill(g_child, SIGTERM);
        for (;;) {
            pid_t w = waitpid(g_child, &st, WNOHANG);
            if (w == g_child || (w < 0 && errno == ECHILD))
                break;
            if (mono() > deadline) {
                kill(g_child, SIGKILL);
                waitpid(g_child, &st, 0);
                break;
            }
            usleep(50000);
        }
        log_line("emulator reaped (pid %ld)", (long)g_child);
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
    stop_child();
    log_parser_overflows();
    if (g_sock >= 0)
        close(g_sock);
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
                int rc = ch_ofconsole_send_paced(g_sock, frames[j], flens[j], 3000, 5.0);
                if (rc == -1)
                    log_send_timeout(flens[j]); /* harness 0xFFFE parity: record, keep going */
                else if (rc == -2) {
                    log_line("serial write error during reply: %s", strerror(errno));
                    g_eof = 1;
                    return;
                }
            }
        }
    }
    log_parser_overflows();
}

/* Console drain context (ch_console_ctx in libcoplandhost): the socket, ring,
 * stop flag and the two hooks below, filled in once main() has them. The drain
 * and prompt-wait logic itself lives in ofconsole.c so it can be unit-tested
 * against a socketpair (tests/unit/test_ofconsole_prompt.c); the raw-result
 * inversion that bit b9a4989 can no longer hide in a tool-local copy. */
static ch_console_ctx g_ctx;

/* ch_console_ctx hooks: feed TLLNub frames (negative = fatal, g_eof parity)
 * and route drain diagnostics to the nub log. */
static int llnub_feed(const uint8_t *d, size_t n)
{
    handle_llnub_bytes(d, n);
    return g_eof ? -1 : 0;
}

static void console_error(const char *msg)
{
    log_line("%s", msg);
}

/* Read for up to sec seconds; results are the named CH_DRAIN_* values. */
static enum ch_drain_result drain_sec(double sec, const char *stop_pat, int want_llnub)
{
    return ch_console_drain(&g_ctx, sec, stop_pat, want_llnub);
}

/* Send raw bytes on the serial line with the harness's pacing. Returns 0 on
 * success, -1 on a chunk timeout (recorded), -2 on a write error (g_eof). */
static int send_raw(const char *buf, size_t n, long delay_us)
{
    int rc = ch_ofconsole_send_paced(g_sock, buf, n, delay_us, 5.0);
    if (rc == -1)
        log_send_timeout(n);
    else if (rc == -2) {
        log_line("serial write error while typing boot words: %s", strerror(errno));
        g_eof = 1;
    }
    return rc;
}

/* Send one Forth line: the harness appends "\r" per line (P2 lines, ofpt
 * lines, Gossamer shim lines). Returns 0 normally, -1 when the line could
 * not be delivered (EOF/write error — caller shuts down). */
static int send_forth_line(const char *ln, long delay_us)
{
    char buf[256];
    size_t n = strlen(ln);
    int rc;
    if (n + 1 >= sizeof buf) {
        log_line("boot line too long (%lu bytes), skipped", (unsigned long)n);
        return 0;
    }
    memcpy(buf, ln, n);
    buf[n] = '\r';
    rc = send_raw(buf, n + 1, delay_us);
    return rc == -2 ? -1 : 0;
}

/* Dump the console ring (most recent bytes received) to the nub log: when a
 * phase gives up, the log must say what the guest actually emitted. Escaped
 * printable ASCII; 64 bytes per line. */
static void log_ring_tail(const ch_console_ring *r, size_t max)
{
    size_t i, n = r->len < max ? r->len : max;
    log_line("ring tail dump: %lu of %lu bytes", (unsigned long)n, (unsigned long)r->len);
    for (i = 0; i < n; i += 64) {
        char esc[64 * 5 + 1];
        size_t e = 0, m = (n - i < 64) ? n - i : 64, j;
        for (j = 0; j < m; j++) {
            unsigned char c = r->buf[i + j];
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
        log_line("ring[%lu]: %s", (unsigned long)i, esc);
    }
}

/* Wait for the Open Firmware "0 > " prompt (harness: drain(12.0, stop_pat),
 * checked against that phase's bytes only). Returns the named CH_OF_PROMPT_*
 * values; the boot sequences compare against CH_OF_PROMPT_FOUND / TIMEOUT /
 * SIGNAL / EOF / ERR by name. The phase boundary (ring offset the prompt wait
 * starts from) is set here, as in the harness. */
static enum ch_of_prompt_result wait_of_prompt(void)
{
    g_phase_start = g_ring.len;
    return ch_console_wait_prompt(&g_ctx, 12.0, "0 > ");
}

/* --------------------------------------------------------------- boot sequences */

/* PM 7500 (OF 1.0.5): prompt wait, P2 assigned-addresses words, the ofpt
 * PowerTranslate script, load-base, then " scsi/sd@0" try. Pacing and drain
 * windows are the harness's exactly (start_and_boot_desktop). The two direct
 * send_bytes literals already carry their "\r" (bootwords.h). */
static int boot_pm7500(void)
{
    size_t i;
    enum ch_of_prompt_result rc = wait_of_prompt();
    if (rc != CH_OF_PROMPT_FOUND)
        return rc;
    log_line("OF prompt '0 > ' seen; typing P2 boot words");
    for (i = 0; i < ch_boot_p2_forth_n; i++) {
        if (send_forth_line(ch_boot_p2_forth[i], 3000) < 0)
            return -1;
        drain_sec(0.20, NULL, 0);
        if (g_stop)
            return 2;
    }
    log_line("P2 words done; typing ofpt script (%lu lines)",
             (unsigned long)ch_boot_ofpt_n);
    for (i = 0; i < ch_boot_ofpt_n; i++) {
        if (send_forth_line(ch_boot_ofpt[i], 2000) < 0)
            return -1;
        drain_sec(0.04, NULL, 0);
        if (g_stop)
            return 2;
    }
    drain_sec(0.20, NULL, 0);
    if (send_raw(ch_boot_setenv_load_base, strlen(ch_boot_setenv_load_base), 3000) == -2)
        return -1;
    drain_sec(0.25, NULL, 0);
    if (send_raw(ch_boot_scsi_try, strlen(ch_boot_scsi_try), 3000) == -2)
        return -1;
    log_line("boot words complete (setenv load-base + scsi try sent)");
    return 0;
}

/* PM G3 ZDF/DT: prompt wait, then the Gossamer OF-to-Forth shim. Lines
 * inside the LEGACY-ROOT-7200 block are typed only when the image is not a
 * native G3 root (keep_legacy_root = !native_g3_root). Typing stops after
 * the "go" line, exactly as the harness does. */
static int boot_pmg3dt(int keep_legacy_root)
{
    size_t i;
    enum ch_of_prompt_result rc = wait_of_prompt();
    if (rc != CH_OF_PROMPT_FOUND)
        return rc;
    log_line("OF prompt '0 > ' seen; typing Gossamer shim (keep_legacy_root=%d)",
             keep_legacy_root);
    for (i = 0; i < ch_boot_gossamer_n; i++) {
        const char *ln = ch_boot_gossamer[i];
        if (ch_boot_gossamer_legacy[i] && !keep_legacy_root)
            continue;
        if (send_forth_line(ln, 2000) < 0)
            return -1;
        if (strcmp(ln, "go") == 0) {
            log_line("shim 'go' typed; boot complete");
            return 0;
        }
        g_phase_start = g_ring.len; /* harness: per-line drain with stop_pat "0 > " */
        drain_sec(strncmp(ln, "load ", 5) == 0 ? 4.0 : 0.15, "0 > ", 0);
        if (g_stop)
            return 2;
    }
    log_line("shim ended without a 'go' line (!)");
    return 0;
}

/* --------------------------------------------------------------- responder loop */

/* A guest restart makes DingusPPC rebuild the machine: it listens on a new socket, "dingussocket_b",
 * and never closes the old connection. A disk that starts by itself restarts the Mac once. */
static int wait_socket(const char *path);

static void follow_restart(void)
{
    struct stat st;
    int fd;
    if (stat(g_sock_path_b, &st) != 0 ||
        (st.st_ino == g_sock_b_seen.st_ino && st.st_mtime == g_sock_b_seen.st_mtime &&
         st.st_ctime == g_sock_b_seen.st_ctime))
        return;
    if ((fd = wait_socket(g_sock_path_b)) < 0)
        return;
    g_sock_b_seen = st;
    close(g_sock);
    g_sock = fd;
    g_ctx.fd = fd;
    g_eof = 0;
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
        int st;
        pid_t w = waitpid(g_child, &st, WNOHANG);
        if (w == g_child) {
            log_line("emulator exited (status %d)", WIFEXITED(st) ? WEXITSTATUS(st) : -1);
            shutdown_session("emulator exited", 0);
            return;
        }
        if (g_selfstart)
            follow_restart();
        {
            enum ch_drain_result dr = drain_sec(0.05, NULL, 1);
            if (g_selfstart && (dr == CH_DRAIN_EOF || dr == CH_DRAIN_ERR || g_eof)) {
                /* the old socket went away with the old machine: wait for the new one */
                g_eof = 0;
                usleep(100000);
                continue;
            }
            if (dr == CH_DRAIN_EOF || dr == CH_DRAIN_ERR || g_eof) {
                shutdown_session(g_eof ? "serial write error" : "serial EOF (emulator closed)", 1);
                return;
            }
        }
    }
    shutdown_session("interrupt (SIGINT/SIGTERM)", 0);
}

/* --------------------------------------------------------------- image handling */

/* Stream-copy the golden image, hashing the bytes copied (harness
 * copy_with_sha256). Writes the hex digest to out_hex[65]. */
static void copy_golden(const char *src, const char *dst, char out_hex[65])
{
    static const char hx[] = "0123456789abcdef";
    ch_sha256_ctx ctx;
    uint8_t dig[CH_SHA256_DIGEST_SIZE];
    size_t cap = 8u << 20, got;
    uint8_t *blk = ch_xmalloc_array(cap, 1);
    FILE *fi = fopen(src, "rb"), *fo;
    int i;
    if (!fi)
        ch_die("cannot open golden image %s: %s", src, strerror(errno));
    fo = fopen(dst, "wb");
    if (!fo)
        ch_die("cannot create %s: %s", dst, strerror(errno));
    ch_sha256_init(&ctx);
    while ((got = fread(blk, 1, cap, fi)) > 0) {
        ch_sha256_update(&ctx, blk, got);
        if (fwrite(blk, 1, got, fo) != got) {
            fclose(fi);
            fclose(fo);
            unlink(dst); /* never leave a truncated destination behind */
            ch_die("write error on %s: %s", dst, strerror(errno));
        }
    }
    if (ferror(fi)) {
        fclose(fi);
        fclose(fo);
        unlink(dst); /* never leave a truncated destination behind */
        ch_die("read error on %s: %s", src, strerror(errno));
    }
    fclose(fi);
    if (fclose(fo) != 0)
        ch_die("close error on %s: %s", dst, strerror(errno));
    ch_sha256_final(&ctx, dig);
    for (i = 0; i < 32; i++) {
        out_hex[2 * i] = hx[dig[i] >> 4];
        out_hex[2 * i + 1] = hx[dig[i] & 15];
    }
    out_hex[64] = 0;
    free(blk);
}

/* pmg3dt only: does the boot image's PSMotherboard carry the G3 identity
 * patch ("AAPL,Gossamer\0" in its data fork)? Ports
 * psmotherboard_accepts_gossamer(): catalog file ":Hardware Support:
 * PSMotherboard" (unique suffix match); zero or several hits -> 0 (the
 * harness's ValueError -> False), with a warning here. */
static int psmotherboard_accepts_gossamer(const char *img)
{
    static const char suffix[] = ":Hardware Support:PSMotherboard";
    static const char needle[] = "AAPL,Gossamer\0"; /* 14 bytes incl. NUL */
    ch_hfs v;
    ch_hfs_file *files = NULL;
    size_t n, sl = sizeof suffix - 1, hits = 0, i;
    const ch_hfs_file *hit = NULL;
    int ok = 0;
    ch_hfs_open(img, &v);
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
        if (fork.len >= sizeof needle) {
            for (i = 0; i + sizeof needle <= fork.len; i++) {
                if (memcmp(fork.p + i, needle, sizeof needle) == 0) {
                    ok = 1;
                    break;
                }
            }
        }
        ch_buf_free(&fork);
    } else {
        log_line("warning: %lu catalog files end in '%s'; treating the image as a "
                 "non-native G3 root (legacy shim block kept)",
                 (unsigned long)hits, suffix);
    }
    ch_hfs_free_catalog(files, n);
    ch_hfs_close(&v);
    return ok;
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
    size_t gi, ni;
    for (ni = 0; ni < sizeof names / sizeof names[0]; ni++) {
        char *dst = ch_path_join(workdir, names[ni]);
        char sha[65];
        struct stat st;
        if (!ch_path_exists(dst) ||
            (stat(dst, &st) == 0 && st.st_size == 0)) {
            if (stat(dst, &st) == 0 && st.st_size == 0) {
                /* zero-length leftover from an interrupted copy: re-seed */
                unlink(dst);
                log_line("removed zero-length %s (interrupted copy)", dst);
            }
            gi = 0;
            while (gi < sizeof goldens / sizeof goldens[0]) {
                char *dir = ch_path_join(g_ws_root, goldens[gi]);
                char *src = ch_path_join(dir, names[ni]);
                free(dir);
                if (!ch_path_exists(src)) {
                    free(src);
                    dir = ch_path_join(g_repo_root, goldens[gi]);
                    src = ch_path_join(dir, names[ni]);
                    free(dir);
                    if (!ch_path_exists(src)) {
                        free(src);
                        gi++;
                        continue;
                    }
                }
                copy_golden(src, dst, sha);
                free(src);
                log_line("seeded %s from %s (sha256 %s)", dst, goldens[gi], sha);
                break;
            }
            if (gi == sizeof goldens / sizeof goldens[0])
                log_line("no NVRAM/PRAM seed for %s; dingus will zero it", dst);
        }
        free(dst);
    }
}

/* --------------------------------------------------------------- spawn */

static char **g_cmd;
static int g_cmd_n;

static char **build_env(void)
{
    static char *envp[512];
    int n = 0;
    extern char **environ;
    char **e;
    for (e = environ; *e; e++) {
        if (strncmp(*e, "WAYLAND_DISPLAY=", 16) == 0)
            continue; /* harness pops it: SDL would open the window on the host desktop */
        if (strncmp(*e, "SDL_VIDEODRIVER=", 15) == 0)
            continue; /* replaced below */
        if (n < 500)
            envp[n++] = *e;
    }
    envp[n++] = "SDL_VIDEODRIVER=x11";
    envp[n] = NULL;
    return envp;
}

static void spawn_child(void)
{
    pid_t pid = fork();
    if (pid < 0)
        ch_die("fork: %s", strerror(errno));
    if (pid == 0) {
        int devnull = open("/dev/null", O_RDWR);
        int errf = open(g_errlog, O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (devnull < 0 || errf < 0)
            _exit(127);
        dup2(devnull, 0);
        dup2(devnull, 1);
        dup2(errf, 2);
        if (devnull > 2)
            close(devnull);
        if (errf > 2)
            close(errf);
        if (chdir(g_workdir) != 0)
            _exit(127);
        execve(g_dingus, g_cmd, build_env());
        _exit(127);
    }
    g_child = pid;
}

/* Build the DingusPPC argv for the machine, exactly as the harness does
 * (pmg3dt: --hdd_img2 + 3x--setenv, no --cpu; OF105: --hdd_img + --cpu +
 * 3x--setenv; PDM: --hdd_img, no --cpu, no --setenv). */
static void build_cmd(const machine_t *m, int ram)
{
    char **cmd = ch_xmalloc_array(64, sizeof(char *));
    const char *err;
    int n = 0, bank_n;
    cmd[n++] = ch_xstrdup(g_dingus);
    cmd[n++] = ch_xstrdup("-m");
    cmd[n++] = ch_xstrdup(m->name);
    if (m->cpu) {
        cmd[n++] = ch_xstrdup("--cpu");
        cmd[n++] = ch_xmalloc(8);
        snprintf(cmd[n - 1], 8, "%d", m->cpu);
    }
    cmd[n++] = ch_xstrdup("-b");
    cmd[n++] = ch_xstrdup(g_rom);
    cmd[n++] = ch_xstrdup("-w");
    cmd[n++] = ch_xstrdup(".");
    cmd[n++] = ch_xstrdup(m->kind == M_PMG3DT ? "--hdd_img2" : "--hdd_img");
    cmd[n++] = ch_xstrdup(g_img);
    cmd[n++] = ch_xstrdup("--serial_backend");
    cmd[n++] = ch_xstrdup("socket"); /* ESCC channel A: the TLLNub */
    g_bank_pool_n = 0;
    bank_n = bank_args_for(m, ram, cmd, n, &err);
    if (bank_n < 0)
        ch_die("unsupported --ram %d for %s: %s", ram, m->name, err ? err : "?");
    n += bank_n;
    cmd[n++] = ch_xstrdup("--mon_id");
    cmd[n++] = ch_xstrdup("HiRes12-14in");
    cmd[n++] = ch_xstrdup("--swap-command-option");
    /* PDM boards carry no OF environment; a disk that starts by itself gets no settings */
    if (m->kind != M_PM7100 && !g_selfstart) {
        cmd[n++] = ch_xstrdup("--setenv");
        cmd[n++] = ch_xstrdup("auto-boot?=false");
        cmd[n++] = ch_xstrdup("--setenv");
        cmd[n++] = ch_xstrdup("input-device=ttya");
        cmd[n++] = ch_xstrdup("--setenv");
        cmd[n++] = ch_xstrdup("output-device=ttya");
    }
    cmd[n++] = ch_xstrdup("-r");
    cmd[n] = NULL;
    g_cmd = cmd;
    g_cmd_n = n;
}

/* Wait for DingusPPC's serial socket (harness: 120 x (exists check + connect
 * + 0.05 sleep), via a /tmp symlink because the workdir path can exceed the
 * sockaddr length; the symlink is removed after connecting). Returns the
 * connected non-blocking fd or -1. */
static int wait_socket(const char *path)
{
    char link[80];
    int i, fd = -1;
    snprintf(link, sizeof link, "/tmp/copland_play_sock_%ld.sock", (long)getpid());
    for (i = 0; i < 120 && fd < 0; i++) {
        if (access(path, F_OK) == 0) {
            struct sockaddr_un addr;
            int s = socket(AF_UNIX, SOCK_STREAM, 0);
            if (s >= 0) {
                unlink(link); /* stale symlink from a crashed run */
                if (symlink(path, link) == 0) {
                    memset(&addr, 0, sizeof addr);
                    addr.sun_family = AF_UNIX;
                    snprintf(addr.sun_path, sizeof addr.sun_path, "%s", link);
                    if (connect(s, (struct sockaddr *)&addr, sizeof addr) == 0)
                        fd = s;
                    else
                        usleep(50000); /* harness sleeps again after a failed attempt */
                }
                unlink(link);
                if (fd < 0)
                    close(s);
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
    }
    return fd;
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
    const machine_t *m = NULL;
    char iso[64], sha_hex[65];
    const char *err;
    int keep_legacy_root = 1;

    ch_set_progname("copland_play");
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGPIPE, SIG_IGN);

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
    for (i = 0; i < NMACHINES; i++)
        if (strcmp(MACHINES[i].name, machine_name) == 0)
            m = &MACHINES[i];
    if (!m)
        ch_die("unknown machine '%s' (supported: pm7500, pmg3dt, pm7100)", machine_name);
    g_ram = ram;

    /* Validate the RAM total up front (bank maps), discarding the strings. */
    g_bank_pool_n = 0;
    {
        char *probe[64];
        if (bank_args_for(m, ram, probe, 0, &err) < 0)
            ch_die("unsupported --ram %d for %s: %s", ram, m->name, err ? err : "?");
    }

    g_repo_root = find_repo_root();
    g_ws_root = ch_dirname(g_repo_root);

    g_golden = resolve_candidate(m->golden_rel);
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
    else if (m->kind != M_PM7100)
        seed_nvram_if_absent(g_workdir);
    else
        log_line("pm7100: NVRAM/PRAM seeding skipped (PDM, no Open Firmware; harness parity)");

    /* pmg3dt: native G3 root check on the boot image (decides the shim's
     * LEGACY-ROOT-7200 block). */
    if (m->kind == M_PMG3DT) {
        int native = psmotherboard_accepts_gossamer(g_img);
        keep_legacy_root = !native;
        log_line("PSMotherboard AAPL,Gossamer check: native_g3_root=%d -> keep_legacy_root=%d",
                 native, keep_legacy_root);
    }

    build_cmd(m, ram);
    {
        char argv_line[4096];
        size_t off = 0;
        int k;
        for (k = 0; k < g_cmd_n; k++) {
            const char *a = g_cmd[k];
            int needs_q = strchr(a, ' ') != NULL;
            off = (size_t)appendf(argv_line, sizeof argv_line, (int)off, " %s%s%s",
                                  needs_q ? "\"" : "", a, needs_q ? "\"" : "");
        }
        log_line("emulator argv:%s", argv_line);
    }

    spawn_child();
    log_line("emulator spawned (pid %ld); waiting for the serial socket", (long)g_child);

    g_sock = wait_socket(g_sock_path);
    if (g_sock < 0) {
        log_line("serial socket %s never appeared (wait window elapsed)", g_sock_path);
        stop_child();
        log_parser_overflows();
        log_line("totals: events=%lu duplicates=%lu send_timeouts=%lu", g_events, g_dups,
                 g_send_timeouts);
        fclose(g_nub_log);
        fprintf(stderr, "copland_play: serial socket wait failed — see %s and %s\n",
                g_errlog, g_nub_log_path);
        return 1;
    }
    log_line("serial socket connected");

    ch_console_ring_init(&g_ring);
    ch_tllnub_parser_init(&g_parser);
    memset(&g_resp, 0, sizeof g_resp);
    g_ctx.fd = g_sock;
    g_ctx.ring = &g_ring;
    g_ctx.stop = &g_stop;
    g_ctx.on_llnub = llnub_feed;
    g_ctx.on_error = console_error;

    /* Boot words per machine (harness start_and_boot_desktop). */
    if (g_selfstart) {
        if (stat(g_sock_path_b, &g_sock_b_seen) != 0)
            memset(&g_sock_b_seen, 0, sizeof g_sock_b_seen);
        log_line("no boot words typed");
    } else if (m->kind == M_PM7500 || m->kind == M_PMG3DT) {
        int rc = (m->kind == M_PM7500) ? boot_pm7500() : boot_pmg3dt(keep_legacy_root);
        if (rc == CH_OF_PROMPT_TIMEOUT) {
            log_ring_tail(&g_ring, 2048);
            log_line("FATAL: Open Firmware prompt '0 > ' never appeared within 12 s");
            shutdown_session("OF prompt timeout", 1);
        } else if (rc == CH_OF_PROMPT_EOF || rc == CH_OF_PROMPT_ERR || g_eof)
            shutdown_session("serial error during boot words", 1);
        else if (rc == CH_OF_PROMPT_SIGNAL || g_stop)
            shutdown_session("interrupt during boot words", 0);
    } else {
        log_line("PDM board: the ROM boots the disk on its own; no boot words typed "
                 "(harness NO_OPEN_FIRMWARE_MACHINES)");
    }

    responder_loop();
    return 0; /* not reached: shutdown_session exits */
}