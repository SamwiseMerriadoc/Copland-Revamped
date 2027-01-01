/*
 * cstd.c — the Copland Stress Suite host in C99 (ADR-0009 Phase 4, `cstd` slices 3 and 4): the port of
 * tests/b3_stress_suite/run_cst.py and of the parts of copland_stress_env.py a CST run uses.
 *
 * One run: build the guest runner, copy the golden into the run directory and install the runner (never in
 * place), boot DingusPPC, run CST-01/02 in Open Firmware, type the boot words, answer the debugger nub and
 * collect "[CST]" lines until "SUITE END", read "CST Results" back, write cst_report.json and result.json,
 * keep or delete the disks. The session start-up is libcoplandhost's (emusession.c), shared with
 * copland_play.
 *
 * The screen part is libcoplandhost's screenio.c, the CST-15 alert check alert.c; reading a halted task over the nub
 * (--capture-halts-after, --capture-reads) is libcoplandhost's nubinspect.c. --capture-halts-after takes a
 * POSIX extended expression, where the reference takes a Python one.
 *
 * Differences from the Python host, on purpose: a failed boot, an emulator that exits or a serial line that
 * breaks ends the run at once (Python waits out --timeout or stops with a traceback); both reports are then
 * still written, with a "host_error" key and verdict FAIL.
 *
 * Environment: COPLAND_REPO_ROOT, COPLAND_EMU_DISPLAY (default :45), SDL_AUDIODRIVER (default dummy).
 * Screenshot archive: COPLAND_SCREENSHOT_ROOT, COPLAND_NO_SCREENSHOT_ARCHIVE=1.
 * For tests only: CSTD_NO_XVFB=1 starts no X server, CSTD_DESKTOP_WAIT=<s> replaces the 45 s wait,
 * CSTD_PACE=<f> scales the pauses after cst01/cst02 and between looks for
 * the CST-15 alert.
 */
#define _DEFAULT_SOURCE 1 /* realpath, usleep (glibc) */
#define _DARWIN_C_SOURCE 1
#include <coplandhost/buf.h>
#include <coplandhost/cstfiles.h>
#include <coplandhost/cstreport.h>
#include <coplandhost/csttext.h>
#include <coplandhost/emumachine.h>
#include <coplandhost/emusession.h>
#include <coplandhost/json.h>
#include <coplandhost/nubinspect.h>
#include <coplandhost/tllnub.h>

#include "alert.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <regex.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define DESKTOP_WAIT 45.0
#define ALERT_MARKER "[CST] CST-15 ALERT-CHECK"
#define HALT_CAPTURES_MAX 6
#define ASSERT_CAPTURES_MAX 8
#define READS_MAX 64
#define MACH64_ROM_NAME "113-32900-004_Apple_MACH64.bin"
#define PATHLEN 4096

typedef struct {
    const ch_emu_machine *machine;
    const char *model, *cpu, *image, *rom, *runner, *reply, *keep_disk;
    double cpu_mhz, timeout;
    int cpu_mhz_is_int;
    long ram_mb;
    int *only;
    size_t only_n;
    int only_given;
    int no_firmware, no_build, keep_source, compact_result;
    const char *capture_after; /* --capture-halts-after */
    const char *capture_assert; /* --capture-assert-context */
    ch_nub_read reads[READS_MAX];
    size_t nreads;
} options;

typedef struct {
    options opt;
    char *repo, *ws;
    char run_dir[PATHLEN];
    ch_emu_session emu;
    ch_tllnub_parser parser;
    ch_tllnub_responder resp;
    ch_cst_log log;
    double boot_t0;       /* 0 until the boot words are sent */
    pid_t xvfb;           /* the X server this run started, or -1 */
    char **fw_lines;
    size_t fw_n;
    ch_buf transcript;
    char host_error[1024];
    ch_screenio screen;
    regex_t capture_re;
    int capture_armed, captures;
    regex_t assert_re;
    int assert_captures;
    ch_tllnub_parser inspect_parser; /* the replies to the inspector's requests */
    double inspect_deadline;
} cstd;

static volatile sig_atomic_t g_stop;
static cstd *g_cstd; /* for the exit handler only: no emulator may outlive this process */

static void on_signal(int sig)
{
    (void)sig;
    g_stop = 1;
}

static double mono(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

static void stamp(const char *fmt, char *out, size_t cap)
{
    time_t t = time(NULL);
    struct tm tm;
    if (!localtime_r(&t, &tm) || strftime(out, cap, fmt, &tm) == 0)
        out[0] = 0;
}

static void say(const char *fmt, ...)
{
    char t[16];
    va_list ap;
    stamp("%H:%M:%S", t, sizeof t);
    printf("[%s] ", t);
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
    fflush(stdout);
}

/* latin1 guest text on a UTF-8 terminal */
static void say_latin1(const char *prefix, const char *s, size_t n)
{
    ch_buf b;
    size_t i;
    ch_buf_init(&b);
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x80) {
            ch_buf_u8(&b, c);
        } else {
            ch_buf_u8(&b, (uint8_t)(0xC0 | (c >> 6)));
            ch_buf_u8(&b, (uint8_t)(0x80 | (c & 0x3F)));
        }
    }
    ch_buf_u8(&b, 0);
    say("%s%s", prefix, (const char *)b.p);
    ch_buf_free(&b);
}

/* The first reason the host gave the run up. */
static void give_up(cstd *c, const char *fmt, ...)
{
    va_list ap;
    if (c->host_error[0])
        return;
    va_start(ap, fmt);
    vsnprintf(c->host_error, sizeof c->host_error, fmt, ap);
    va_end(ap);
    say("HOST ERROR: %s", c->host_error);
}

static void at_exit(void)
{
    if (g_cstd) {
        ch_emu_stop_child(&g_cstd->emu);
        ch_emu_stop_xvfb(&g_cstd->xvfb);
    }
}

/* ------------------------------------------------------------- command line */

static void usage(FILE *out)
{
    fprintf(out,
"cstd — run the Copland Stress Suite (CST-01..CST-15) in DingusPPC\n"
"\n"
"Usage: cstd [options]\n"
"  --machine <m>     pm7500 (default), pm7100, pmg3dt, pm6100, pm8100, pm7200, pm8500, pm9500\n"
"  --model <name>    named Power Macintosh model: sets --machine, --cpu and --cpu-mhz\n"
"  --image <file>    golden source image (default: the B3 Piedmont image for the machine)\n"
"  --ram-mb <n>      guest RAM (default 128)\n"
"  --cpu-mhz <f>     emulated CPU clock\n"
"  --cpu <c>         DingusPPC --cpu for Open Firmware machines (601/604/604e/750)\n"
"  --rom <file>      boot ROM (default: the machine's usual ROM)\n"
"  --only <n,...>    in-guest tests to run (3..15); writes a CST Plan. A number the suite does not\n"
"                    have is a usage error (with --runner: seen after the run, when the guest named it)\n"
"  --no-firmware     skip CST-01/02 (Open Firmware layer)\n"
"  --no-build        use the existing build/cst/CSTRunner.bin\n"
"  --runner <file>   in-guest runner (MacBinary) to install instead; implies --no-build\n"
"  --keep-source-image  keep the run's cst_source.img\n"
"  --keep-disk <p>   post-run disk: failed (default), all or none\n"
"  --compact-result  a smaller result.json: of each test's declined task halts only the first and\n"
"                    last 100, with totals in \"halt_counts\" (cst_report.json is as without it)\n"
"  --timeout <s>     seconds to wait for SUITE END after boot (default 1200)\n"
"  --task-exception-reply propagate|decline   (default propagate)\n"
"  --capture-halts-after <ere>  after a guest message that matches, read registers, back chain and\n"
"                    symbols at the next 6 task halts before passing them on\n"
"  --capture-assert-context <ere>  read the same at a guest message that matches, before it is\n"
"                    continued (the first 8 matching messages)\n"
"  --capture-reads <addr:len,...>  memory (hex) to add to each capture\n"
"Exit status: 0 PASS, 1 FAIL, 2 usage error.\n");
}

static void bad_usage(const char *fmt, ...)
{
    va_list ap;
    fprintf(stderr, "cstd: ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputs(" (see --help)\n", stderr);
    exit(2);
}

static double number(const char *name, const char *v)
{
    char *end;
    double d = strtod(v, &end);
    if (!*v || *end || !(d >= 0 && d < 1e9))
        bad_usage("bad value '%s' for %s", v, name);
    return d;
}

static void add_only(options *o, const char *v)
{
    const char *p = v;
    for (;;) {
        char *end;
        long n = strtol(p, &end, 10);
        if (end == p || (*end && *end != ',') || n < 0 || n > 99)
            bad_usage("bad --only value '%s'", v);
        o->only = (int *)ch_xrealloc(o->only, (o->only_n + 1) * sizeof *o->only);
        o->only[o->only_n++] = (int)n;
        if (!*end)
            return;
        p = end + 1;
    }
}

/* "addr:len,addr:len", hex */
static void add_reads(options *o, const char *v)
{
    const char *p = v;
    while (*p) {
        char *end;
        unsigned long addr, len;
        if (*p == ',') {
            p++;
            continue;
        }
        addr = strtoul(p, &end, 16);
        if (end == p || *end != ':')
            bad_usage("bad --capture-reads value '%s'", v);
        p = end + 1;
        len = strtoul(p, &end, 16);
        if (end == p || (*end && *end != ',') || addr > 0xFFFFFFFFul || len > 0xFFFF || o->nreads == READS_MAX)
            bad_usage("bad --capture-reads value '%s'", v);
        o->reads[o->nreads].addr = (uint32_t)addr;
        o->reads[o->nreads++].len = (uint32_t)len;
        p = end;
    }
}

static void parse_options(int argc, char **argv, options *o)
{
    const char *machine = "pm7500";
    const ch_emu_model *model = NULL;
    int i;
    memset(o, 0, sizeof *o);
    o->ram_mb = 128;
    o->timeout = 1200.0;
    o->reply = "propagate";
    o->keep_disk = "failed";
    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        const char *eq = strchr(a, '=');
        char name[64];
        const char *v = NULL;
        if (strncmp(a, "--", 2) != 0 && strcmp(a, "-h") != 0)
            bad_usage("unknown argument '%s'", a);
        snprintf(name, sizeof name, "%.*s", eq ? (int)(eq - a) : (int)strlen(a), a);
        if (strcmp(name, "--help") == 0 || strcmp(name, "-h") == 0) {
            usage(stdout);
            exit(0);
        }
        if (strcmp(name, "--no-firmware") == 0) {
            o->no_firmware = 1;
        } else if (strcmp(name, "--compact-result") == 0) {
            o->compact_result = 1;
        } else if (strcmp(name, "--no-build") == 0) {
            o->no_build = 1;
        } else if (strcmp(name, "--keep-source-image") == 0) {
            o->keep_source = 1;
        } else if (strcmp(name, "--only") == 0) {
            o->only_given = 1;
            if (eq)
                add_only(o, eq + 1);
            while (!eq && i + 1 < argc && strncmp(argv[i + 1], "--", 2) != 0)
                add_only(o, argv[++i]);
        } else {
            v = eq ? eq + 1 : (i + 1 < argc ? argv[++i] : NULL);
            if (!v)
                bad_usage("%s needs a value, or is unknown", name);
            if (strcmp(name, "--machine") == 0) {
                machine = v;
            } else if (strcmp(name, "--model") == 0) {
                if (!(model = ch_emu_model_find(v)))
                    bad_usage("unknown --model '%s'", v);
                o->model = v;
            } else if (strcmp(name, "--capture-halts-after") == 0) {
                o->capture_after = v;
            } else if (strcmp(name, "--capture-assert-context") == 0) {
                o->capture_assert = v;
            } else if (strcmp(name, "--capture-reads") == 0) {
                add_reads(o, v);
            } else if (strcmp(name, "--image") == 0) {
                o->image = v;
            } else if (strcmp(name, "--ram-mb") == 0) {
                double d = number(name, v);
                if (d != (double)(long)d || d > 65536)
                    bad_usage("bad value '%s' for %s", v, name);
                o->ram_mb = (long)d;
            } else if (strcmp(name, "--cpu-mhz") == 0) {
                o->cpu_mhz = number(name, v);
            } else if (strcmp(name, "--cpu") == 0) {
                o->cpu = v;
            } else if (strcmp(name, "--rom") == 0) {
                o->rom = v;
            } else if (strcmp(name, "--runner") == 0) {
                o->runner = v;
            } else if (strcmp(name, "--keep-disk") == 0) {
                if (strcmp(v, "failed") != 0 && strcmp(v, "all") != 0 && strcmp(v, "none") != 0)
                    bad_usage("--keep-disk takes failed, all or none, not '%s'", v);
                o->keep_disk = v;
            } else if (strcmp(name, "--timeout") == 0) {
                o->timeout = number(name, v);
            } else if (strcmp(name, "--task-exception-reply") == 0) {
                if (strcmp(v, "propagate") != 0 && strcmp(v, "decline") != 0)
                    bad_usage("--task-exception-reply takes propagate or decline, not '%s'", v);
                o->reply = v;
            } else {
                bad_usage("unknown argument '%s'", name);
            }
        }
    }
    {
        size_t k; /* CST has 01..15; another runner's count is only known once it has run (see main) */
        for (k = 0; k < o->only_n; k++)
            if (o->only[k] < 1 || (!o->runner && o->only[k] > CH_CST_STAGES))
                bad_usage("--only %d: the suite has no such test", o->only[k]);
    }
    if (model) {
        machine = model->machine;
        if (!o->cpu)
            o->cpu = model->cpu;
        if (o->cpu_mhz == 0) {
            o->cpu_mhz = model->mhz;
            o->cpu_mhz_is_int = 1;
        }
    }
    if (!(o->machine = ch_emu_machine_find(machine)))
        bad_usage("unknown --machine '%s'", machine);
}

static int in_plan(const options *o, int stage)
{
    size_t i;
    if (o->only_n == 0)
        return 1;
    for (i = 0; i < o->only_n; i++)
        if (o->only[i] == stage)
            return 1;
    return 0;
}

/* ------------------------------------------------------------- repository */

static char *in_repo(const cstd *c, const char *rel)
{
    return ch_path_join(c->repo, rel);
}

/* The first of <repo>/rel, <workspace>/rel for every candidate that exists, else NULL. */
static char *first_existing(const cstd *c, const char *const *rels, size_t n)
{
    size_t i;
    for (i = 0; i < n * 2; i++) {
        char *p = ch_path_join(i % 2 == 0 ? c->repo : c->ws, rels[i / 2]);
        if (ch_path_exists(p))
            return p;
        free(p);
    }
    return NULL;
}

/* ------------------------------------------------------------- guest build and image */

static int run_script(const char *shell, const char *script)
{
    const char *argv[] = { shell, script, NULL };
    int rc = ch_proc_run(argv, NULL, NULL, NULL);
    if (rc != 0)
        fprintf(stderr, "cstd: %s failed (%d)\n", script, rc);
    return rc;
}

static time_t newest_in(const char *dir)
{
    char **names;
    long n = ch_list_dir(dir, &names), i;
    time_t newest = 0;
    for (i = 0; i < n; i++) {
        char *p = ch_path_join(dir, names[i]);
        struct stat st;
        if (stat(p, &st) == 0 && st.st_mtime > newest)
            newest = st.st_mtime;
        free(p);
    }
    if (n >= 0)
        ch_free_names(names, n);
    return newest;
}

/* CST-15 (ii) helper program (68K): built when missing or older than its sources. */
static int build_helper(const cstd *c)
{
    char *bin = in_repo(c, "build/cst68k/CSTFaultHelper.bin");
    char *src = in_repo(c, "tests/b3_stress_suite/guest68k");
    char *script = ch_path_join(src, "build.sh");
    struct stat st;
    int rc = 0;
    if (stat(bin, &st) != 0 || st.st_mtime < newest_in(src)) {
        say("building CST-15 68K helper (tests/b3_stress_suite/guest68k/build.sh)");
        rc = run_script("bash", script);
    }
    free(script);
    free(src);
    free(bin);
    return rc;
}

/* Copies the golden to out and installs the runner, the plan and the helper (hfs_install_app.sh). */
static int prepare_image(const cstd *c, const char *golden, const char *out, const char *runner)
{
    const char *argv[16];
    char *script = in_repo(c, "tools/image-analysis/hfs_install_app.sh");
    char *built = in_repo(c, "build/cst/CSTRunner.bin");
    char *helper = in_repo(c, "build/cst68k/CSTFaultHelper.bin");
    char *plan_bin = ch_path_join(c->run_dir, "CST_Plan.bin");
    ch_buf o, e;
    int n = 0, rc = 0;
    argv[n++] = "sh";
    argv[n++] = script;
    argv[n++] = "--src";
    argv[n++] = golden;
    argv[n++] = "--out";
    argv[n++] = out;
    argv[n++] = "--folder";
    argv[n++] = ":Mac OS Folder:Startup Items:";
    argv[n++] = runner ? runner : built;
    if (c->opt.only_n) {
        ch_buf plan;
        ch_buf_init(&plan);
        if (ch_cst_plan_file(c->opt.only, c->opt.only_n, &plan) != 0 ||
            ch_write_file(plan_bin, plan.p, plan.len) != 0) {
            fprintf(stderr, "cstd: cannot write %s\n", plan_bin);
            rc = -1;
        }
        ch_buf_free(&plan);
        argv[n++] = plan_bin;
    }
    if (in_plan(&c->opt, 15)) /* the Finder launches the helper as a startup item */
        argv[n++] = helper;
    argv[n] = NULL;
    ch_buf_init(&o);
    ch_buf_init(&e);
    if (rc == 0 && (rc = ch_proc_run(argv, NULL, &o, &e)) != 0)
        fprintf(stderr, "cstd: hfs_install_app.sh failed (%d): %.*s\n", rc, (int)e.len,
                e.len ? (const char *)e.p : "");
    ch_buf_free(&o);
    ch_buf_free(&e);
    free(plan_bin);
    free(helper);
    free(built);
    free(script);
    return rc;
}

/* ------------------------------------------------------------- the debugger nub */

static double since_boot(const cstd *c)
{
    return c->boot_t0 != 0 ? ch_cst_round2(mono() - c->boot_t0) : 0.0;
}

static void on_send_timeout(void *user, size_t len)
{
    cstd *c = (cstd *)user;
    ch_cst_log_timeout(&c->log, since_boot(c), len);
}

/* Paced, as every host frame: unpaced replies are dropped. 0, or -1 when the line is gone. */
static int nub_send(cstd *c, const uint8_t *frame, size_t n)
{
    int rc = ch_ofconsole_send_paced(c->emu.sock, frame, n, 3000, 5.0);
    if (rc == -1) {
        on_send_timeout(c, n);
    } else if (rc == -2) {
        c->emu.eof = 1;
        return -1;
    }
    return 0;
}

static void nub_frame(cstd *c, uint16_t seq, uint16_t type, const uint8_t *body, size_t n)
{
    static uint8_t out[CH_TLLNUB_FRAME_CAP];
    size_t len;
    if (ch_tllnub_encode(out, sizeof out, seq, type, body, n, &len) == 0)
        nub_send(c, out, len);
}

/* the inspector's side of the serial line; the start of an unfinished frame goes back to the listener */
static void inspect_leftover(cstd *c)
{
    ch_tllnub_parser_feed(&c->parser, c->inspect_parser.buf, c->inspect_parser.len);
    ch_tllnub_parser_init(&c->inspect_parser);
}

static void inspect_send(void *user, uint16_t seq, uint16_t op, const uint8_t *body, size_t n)
{
    cstd *c = (cstd *)user;
    inspect_leftover(c);
    nub_frame(c, seq, op, body, n);
    c->inspect_deadline = mono() + 3.0;
}

static int inspect_recv(void *user, const uint8_t **pay, size_t *n)
{
    cstd *c = (cstd *)user;
    ch_tllnub_event ev;
    for (;;) {
        struct pollfd p;
        uint8_t buf[4096];
        ssize_t got;
        if (ch_tllnub_parser_parse(&c->inspect_parser, &ev, 1) == 1) {
            *pay = ev.pay;
            *n = ev.pay_len;
            return 1;
        }
        if (g_stop || mono() >= c->inspect_deadline)
            return 0;
        p.fd = c->emu.sock;
        p.events = POLLIN;
        if (poll(&p, 1, 50) <= 0)
            continue;
        got = recv(c->emu.sock, buf, sizeof buf, 0);
        if (got == 0)
            return 0;
        if (got > 0)
            ch_tllnub_parser_feed(&c->inspect_parser, buf, (size_t)got);
    }
}

/* Reads the halted task and attaches what it found to event number at. */
static void capture_context(cstd *c, size_t at, const uint8_t *pay, size_t n)
{
    ch_nub_io io;
    ch_buf out;
    char err[128];
    io.send = inspect_send;
    io.recv = inspect_recv;
    io.user = c;
    ch_buf_init(&out);
    ch_nub_capture(&io, pay, n, c->opt.reads, c->opt.nreads, &out);
    inspect_leftover(c);
    c->log.ev[at].halt_context = cj_parse((const char *)out.p, out.len, err, sizeof err);
    if (!c->log.ev[at].halt_context)
        say("halt capture not recorded: %s", err);
    ch_buf_free(&out);
}

/* Records every notification and answers each guest sequence number once (ch_tllnub_responder_reply):
 * a retransmitted copy that were ACKed again would leave a stale ACK that poisons the next transaction. */
static int on_llnub(void *user, const uint8_t *d, size_t n)
{
    static const uint8_t propagate[22] = { [21] = 1 }; /* Continue body, final W = 1 */
    cstd *c = (cstd *)user;
    ch_tllnub_event ev;
    ch_tllnub_parser_feed(&c->parser, d, n);
    while (ch_tllnub_parser_parse(&c->parser, &ev, 1) == 1) {
        static uint8_t frames[2][CH_TLLNUB_FRAME_CAP];
        static uint8_t pay[CH_TLLNUB_MAX_PAYLOAD];
        size_t flens[2], nf, j, len = ev.pay_len;
        uint16_t seq = ev.seq, type = ev.ptype;
        int decline = strcmp(c->opt.reply, "decline") == 0;
        int dup = c->resp.have_last && seq == c->resp.last_seq && type == c->resp.last_type;
        ch_cst_rec *r;
        memcpy(pay, ev.pay, len);
        r = ch_cst_log_nub(&c->log, since_boot(c), pay, len);
        r->duplicate = dup;
        if (!dup && type == CH_CST_TYPE_PRINTF && c->opt.capture_after &&
            regexec(&c->capture_re, r->msg, 0, NULL, 0) == 0)
            c->capture_armed = 1;
        if (!dup && type == CH_CST_TYPE_HALT && c->capture_armed && c->captures < HALT_CAPTURES_MAX) {
            /* ACK first (the nub serves requests after it), then read, then pass the fault on: always
             * propagate here, as the reference does. */
            size_t at = c->log.n - 1; /* r may move: a blocked send adds an event */
            c->captures++;
            c->resp.have_last = 1;
            c->resp.last_seq = seq;
            c->resp.last_type = type;
            nub_frame(c, seq, CH_TLLNUB_TYPE_REPLY_ACK, NULL, 0);
            capture_context(c, at, pay, len);
            c->log.ev[at].declined = 1;
            c->log.ev[at].reply = "propagate";
            nub_frame(c, (uint16_t)(seq + 1), CH_TLLNUB_TYPE_CONTINUE, propagate, sizeof propagate);
            /* what arrived while reading that was no reply is sent again by the guest */
            continue;
        }
        if (!dup && type == CH_CST_TYPE_HALT) {
            r->declined = 1;
            r->reply = c->opt.reply;
        }
        nf = ch_tllnub_responder_reply(&c->resp, seq, type,
                                       decline ? CH_TLLNUB_RESP_DECLINE : CH_TLLNUB_RESP_DEFAULT,
                                       frames, 2, flens);
        {
            /* an assert to triage: acknowledge it, read the halted task, then continue it */
            int triage = !dup && type == CH_CST_TYPE_PRINTF && c->opt.capture_assert &&
                         c->assert_captures < ASSERT_CAPTURES_MAX && regexec(&c->assert_re, r->msg, 0, NULL, 0) == 0;
            size_t at = c->log.n - 1;
            for (j = 0; j < nf; j++) {
                if (nub_send(c, frames[j], flens[j]) != 0) /* may move the log: r is not used again */
                    return -1;
                if (triage && j == 0) {
                    c->assert_captures++;
                    capture_context(c, at, pay, len);
                }
            }
        }
    }
    return 0;
}

static void session_log(void *user, const char *line)
{
    (void)user;
    say("%s", line);
}

/* ------------------------------------------------------------- firmware stage */

/* Sends one line and appends what the console said, until stop (or for sec seconds). */
static int fw_send(cstd *c, const char *line, size_t n)
{
    char *buf = (char *)ch_xmalloc(n + 1);
    int rc;
    memcpy(buf, line, n);
    buf[n] = '\r';
    ch_console_begin_phase(&c->emu.ctx);
    rc = ch_emu_send(&c->emu, buf, n + 1, 3000);
    free(buf);
    return rc == -2 ? -1 : 0;
}

static enum ch_drain_result fw_drain(cstd *c, double sec, const char *stop, ch_buf *raw)
{
    enum ch_drain_result r;
    ch_console_begin_phase(&c->emu.ctx);
    r = ch_emu_drain(&c->emu, sec, stop, 0);
    ch_buf_put(raw, c->emu.ring.buf + c->emu.ctx.phase_start, c->emu.ring.len - c->emu.ctx.phase_start);
    return r;
}

static int fw_lost(cstd *c, enum ch_drain_result r)
{
    if (r == CH_DRAIN_EOF || r == CH_DRAIN_ERR || c->emu.eof) {
        give_up(c, "the serial line closed during the firmware stage");
        return 1;
    }
    return g_stop != 0;
}

/* The latin1 lines of text that start with "[CST]", to the log (prefix not NULL) or to c->fw_lines. */
static void cst_lines(cstd *c, const ch_buf *text, const char *prefix)
{
    const char *line;
    size_t pos = 0, len;
    while (ch_cst_next_line((const char *)text->p, text->len, &pos, &line, &len)) {
        if (len < 5 || memcmp(line, "[CST]", 5) != 0)
            continue;
        if (prefix) {
            say_latin1(prefix, line, len);
        } else {
            char *s;
            len = ch_cst_rstrip(line, len);
            s = (char *)ch_xmalloc(len + 1);
            memcpy(s, line, len);
            s[len] = 0;
            c->fw_lines = (char **)ch_xrealloc(c->fw_lines, (c->fw_n + 1) * sizeof *c->fw_lines);
            c->fw_lines[c->fw_n++] = s;
        }
    }
}

static double pace(void)
{
    const char *v = getenv("CSTD_PACE");
    return v ? strtod(v, NULL) : 1.0;
}

/* At the "0 >" prompt: define the Forth suite, run cst01 and cst02, record the transcript. */
static void firmware_stage(cstd *c)
{
    static const char *const words[] = { "cst01", "cst02" };
    char *path = in_repo(c, "tests/b3_stress_suite/firmware/cst_firmware.fs");
    ch_buf src, lines, raw;
    const char *line;
    size_t pos = 0, len, i;
    int lost = 0;
    ch_buf_init(&src);
    ch_buf_init(&lines);
    ch_buf_init(&raw);
    if (ch_read_file(path, &src) != 0 ||
        ch_cst_forth_lines(src.p, src.len, (unsigned long long)c->opt.ram_mb * 1024 * 1024, &lines) != 0) {
        give_up(c, "cannot read %s", path);
        lost = 1;
    }
    while (!lost && ch_cst_next_line((const char *)lines.p, lines.len, &pos, &line, &len)) {
        if (fw_send(c, line, len) != 0)
            lost = fw_lost(c, CH_DRAIN_ERR);
        else
            lost = fw_lost(c, fw_drain(c, 0.5, "> ", &raw));
    }
    for (i = 0; !lost && i < 2; i++) {
        ch_buf chunk, clean;
        ch_buf_init(&chunk);
        ch_buf_init(&clean);
        if (fw_send(c, words[i], strlen(words[i])) != 0) {
            lost = fw_lost(c, CH_DRAIN_ERR);
        } else {
            lost = fw_lost(c, fw_drain(c, 180.0, "RESULT", &chunk));
            if (!lost)
                lost = fw_lost(c, fw_drain(c, 2.0 * pace(), "0 > ", &chunk));
        }
        ch_buf_put(&raw, chunk.p, chunk.len);
        ch_cst_clean_of_text(chunk.p, chunk.len, &clean);
        cst_lines(c, &clean, "OF  ");
        ch_buf_free(&clean);
        ch_buf_free(&chunk);
    }
    /* Back to hex: the Gossamer shim and the boot words are written in hex, the CST Forth runs in
     * decimal. Leaving decimal gave a garbage device tree on pmg3dt (run 20261130_132222). */
    if (!lost && fw_send(c, "hex", 3) == 0)
        lost = fw_lost(c, fw_drain(c, 0.5, "0 > ", &raw));
    ch_cst_clean_of_text(raw.p, raw.len, &c->transcript);
    cst_lines(c, &c->transcript, NULL);
    ch_buf_u8(&c->transcript, 0);
    c->transcript.len--;
    if (strstr((const char *)c->transcript.p, "CATCH"))
        say("OF  firmware reported a CATCH (see report transcript)");
    if (!lost)
        ch_emu_drain(&c->emu, 0.5, NULL, 0);
    ch_buf_free(&raw);
    ch_buf_free(&lines);
    ch_buf_free(&src);
    free(path);
}

/* ------------------------------------------------------------- screen */

/* a wait of the screen code: the debugger nub is still answered */
static void screen_wait(void *user, double seconds)
{
    cstd *c = (cstd *)user;
    if (!c->emu.eof)
        ch_emu_drain(&c->emu, seconds, NULL, 1);
    else
        usleep((useconds_t)(seconds * 1e6));
}

static double screen_since_boot(void *user)
{
    return since_boot((cstd *)user);
}

/* ------------------------------------------------------------- the session */

static int emulator_exited(cstd *c)
{
    int st;
    pid_t w = c->emu.child > 0 ? waitpid(c->emu.child, &st, WNOHANG) : 0;
    if (w <= 0)
        return 0;
    give_up(c, "the emulator exited (status %d; see emu_stderr.log)",
            WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st));
    c->emu.child = -1; /* reaped: nothing to stop */
    return 1;
}

static void line_lost(cstd *c, enum ch_drain_result r)
{
    if (r != CH_DRAIN_EOF && r != CH_DRAIN_ERR && !c->emu.eof)
        return;
    usleep(100000); /* let an emulator that is ending become reapable */
    if (!emulator_exited(c))
        give_up(c, "the serial line closed");
}

/* Boots, runs the firmware stage and the telemetry loop. Sets *suite_end and *alert. */
static void run_session(cstd *c, const ch_cst_run *run, const char *rom, const char *dingus,
                        const char *scratch, int *suite_end, cj_value **alert)
{
    const ch_emu_machine *m = c->opt.machine;
    const char *wait_env = getenv("CSTD_DESKTOP_WAIT");
    double desktop_wait = wait_env ? strtod(wait_env, NULL) : DESKTOP_WAIT, t0;
    char sock[PATHLEN + 32], frame[PATHLEN + 32], err[PATHLEN + 256];
    ch_emu_launch l;
    ch_buf record;
    size_t seen = 0;
    enum ch_drain_result dr;

    snprintf(sock, sizeof sock, "%s/dingussocket", c->run_dir);

    if (!dingus) {
        give_up(c, "emulator not found (third_party/dingusppc/build/bin/dingusppc)");
        return;
    }
    memset(&l, 0, sizeof l);
    l.machine = m;
    l.repo = c->repo;
    l.run_dir = c->run_dir;
    l.dingus = dingus;
    l.rom = rom;
    l.image = scratch;
    l.ram_mb = c->opt.ram_mb;
    l.cpu = run->cpu;
    l.cpu_mhz = c->opt.cpu_mhz;
    l.no_xvfb = getenv("CSTD_NO_XVFB") != NULL;
    if (ch_emu_launch_start(&c->emu, &l, &c->xvfb, frame, sizeof frame, &g_stop, err, sizeof err) != 0) {
        if (err[0])
            give_up(c, "%s", err);
        return;
    }
    c->screen.bmp_path = ch_xstrdup(frame);
    if (ch_emu_connect(&c->emu, sock, "cstd_sock") != 0) {
        if (!g_stop && !emulator_exited(c))
            give_up(c, "the serial socket never appeared (see emu_stderr.log)");
        return;
    }

    if (m->family != CH_EMU_PDM) {
        int rc = ch_emu_wait_prompt(&c->emu);
        if (rc == CH_OF_PROMPT_TIMEOUT) {
            give_up(c, "the Open Firmware prompt '0 > ' never appeared within 12 s");
            return;
        }
        if (rc == CH_OF_PROMPT_EOF || rc == CH_OF_PROMPT_ERR) {
            line_lost(c, CH_DRAIN_EOF);
            return;
        }
        if (rc == CH_OF_PROMPT_SIGNAL)
            return;
        if (!run->skip_firmware)
            firmware_stage(c);
        if (c->host_error[0] || g_stop)
            return;
        rc = m->family == CH_EMU_OF105 ? ch_emu_type_pm7500(&c->emu)
                                       : ch_emu_type_gossamer(&c->emu, !run->native_g3_root);
        if (rc == -1) {
            line_lost(c, CH_DRAIN_ERR);
            return;
        }
        if (rc != 0)
            return;
    }

    c->boot_t0 = mono();
    dr = ch_emu_drain(&c->emu, desktop_wait, NULL, 1);
    line_lost(c, dr);
    if (!c->host_error[0] && !g_stop)
        ch_scr_attach(&c->screen);
    say("boot sequence sent: True");
    t0 = mono();
    while (!g_stop && !*suite_end && mono() - t0 < c->opt.timeout) {
        if (!c->host_error[0]) {
            dr = ch_emu_drain(&c->emu, 2.0, NULL, 1);
            line_lost(c, dr);
        }
        /* what arrived before the line closed still counts */
        for (; seen < c->log.n; seen++) {
            const ch_cst_rec *r = &c->log.ev[seen];
            if (r->type != CH_CST_TYPE_PRINTF || r->duplicate)
                continue;
            say_latin1("OS  ", r->msg, r->msg_len);
            if (strncmp(r->msg, "[CST] SUITE END", 15) == 0)
                *suite_end = 1;
            /* last in the loop body: the check serves the line, and the log may move under r */
            if (!*alert && !c->host_error[0] && strncmp(r->msg, ALERT_MARKER, strlen(ALERT_MARKER)) == 0) {
                ch_buf_init(&record);
                if (screen_check_alert(&c->screen, &record) != 0 ||
                    !(*alert = cj_parse((const char *)record.p, record.len, err, sizeof err)))
                    give_up(c, "the CST-15 alert check could not be made");
                ch_buf_free(&record);
            }
        }
        if (!c->host_error[0])
            emulator_exited(c);
        if (c->host_error[0])
            break;
    }
    if (*suite_end && !c->host_error[0])
        ch_emu_drain(&c->emu, 3.0, NULL, 1);
    if (!c->host_error[0] && !g_stop && !ch_scr_snapshot(&c->screen, "cst_final", 0))
        give_up(c, "no final screenshot");
}

/* ------------------------------------------------------------- reports and summary */

static int write_out(const char *dir, const char *name, const ch_buf *b)
{
    char *path = ch_path_join(dir, name);
    int rc = ch_write_file_atomic(path, b->p, b->len);
    if (rc != 0)
        fprintf(stderr, "cstd: cannot write %s: %s\n", path, strerror(errno));
    free(path);
    return rc;
}

static void id_list(char *out, size_t cap, const char *suite, const int *stages, size_t n)
{
    size_t i, off = 0;
    if (n == 0) {
        snprintf(out, cap, "none");
        return;
    }
    out[0] = 0;
    for (i = 0; i < n && off + 12 < cap; i++)
        off += (size_t)snprintf(out + off, cap - off, "%s'%s-%02d'", i ? ", " : "[", suite, stages[i]);
    snprintf(out + off, cap - off, "]");
}

static void summary(const ch_cst_run *run, const ch_cst_log *log, const ch_cst_eval *e)
{
    char missing[512], failed[1600];
    int list[100], k;
    size_t n = 0, i, shown = 0;
    const char *suite = e->res.suite[0] ? e->res.suite : "CST";
    say("------------------------------------------------------------------");
    if (run->no_firmware) {
        say("CST-01 N/A (%s)", run->no_firmware);
        say("CST-02 N/A (%s)", run->no_firmware);
    }
    for (k = 0; k < 100; k++) {
        char head[32];
        if (e->res.r[k] == CH_CST_NONE)
            continue;
        snprintf(head, sizeof head, "%s-%02d %s ", suite, k,
                 e->res.r[k] == CH_CST_PASS ? "PASS" : e->res.r[k] == CH_CST_FAIL ? "FAIL" : "SKIP");
        say_latin1(head, e->detail[k].detail, e->detail[k].len);
    }
    say("task halts reported to LL nub: %lu (passed to task handler [%s] %lu); expected unhandled: %lu; "
        "UNEXPECTED: %lu", (unsigned long)e->counts.halts, run->reply,
        (unsigned long)e->counts.halts_declined, (unsigned long)e->counts.expected,
        (unsigned long)e->counts.unexpected);
    for (i = 0; i < log->n && shown < 10; i++)
        if (e->cls[i] == CH_CST_EV_UNEXPECTED) {
            say_latin1("  UNEXPECTED: ", log->ev[i].msg, log->ev[i].msg_len);
            shown++;
        }
    for (k = 1; k < CH_CST_NUMBERS; k++)
        if (e->v.missing[k])
            list[n++] = k;
    id_list(missing, sizeof missing, suite, list, n);
    for (n = 0, i = 0; i < e->n_order; i++)
        if (e->res.r[e->order[i]] == CH_CST_FAIL)
            list[n++] = e->order[i];
    id_list(failed, sizeof failed, suite, list, n);
    say("missing: %s; failed: %s; results file read back: %s", missing, failed,
        run->results_file && run->results_file_len ? "yes" : "no");
    for (k = 0; k <= CH_CST_STAGES; k++)
        if (e->fw_fail[k].seen) {
            char head[32];
            snprintf(head, sizeof head, "firmware failed: CST-%02d ", k);
            say_latin1(head, e->fw_fail[k].detail, e->fw_fail[k].len);
        }
    if (!e->v.executed)
        say("no expected test was executed");
    if (run->volume && !run->volume->ok) {
        if (run->volume->error[0])
            say("volume check: FAIL, %s", run->volume->error);
        else
            say("volume check: FAIL, %lu problem(s) the source image did not have",
                (unsigned long)run->volume->n_new);
        for (i = 0; i < run->volume->n_lines; i++)
            say_latin1("  NEW: ", run->volume->lines[i], strlen(run->volume->lines[i]));
    }
}

/* ------------------------------------------------------------- main */

static const char *opt_str(const char *s)
{
    return *s ? s : NULL;
}

static char *real_file(const char *path, const char *what)
{
    char *r = realpath(path, NULL);
    struct stat st;
    if (!r || stat(r, &st) != 0 || !S_ISREG(st.st_mode))
        bad_usage("%s not found: %s", what, path);
    return r;
}

int main(int argc, char **argv)
{
    static cstd c; /* over 100 KiB of session state */
    options *o = &c.opt;
    const ch_emu_machine *m;
    ch_cst_run run;
    ch_cst_eval eval;
    ch_cst_retained disk;
    ch_vol_check volume;
    ch_buf name, results, report, result;
    cj_value *alert = NULL;
    char *golden, *runner = NULL, *rom = NULL, *dingus, *patch, *runs;
    char ts[32], recorded[32], prepared[PATHLEN + 32], scratch[PATHLEN + 32], out_path[PATHLEN + 32];
    char source_sha[65], runner_sha[65], image_sha[65], rom_sha[65], emu_sha[65], patch_sha[65];
    char commit[64], branch[256], ram_note[64], err[PATHLEN + 256];
    struct sigaction sa;
    int suite_end = 0, dirty = -1, keep, write_failed = 0, wrong_only = 0;
    static const int no_stage = 0;

    ch_set_progname("cstd");
    parse_options(argc, argv, o);
    m = o->machine;
    c.xvfb = -1;
    ch_buf_init(&c.transcript);
    ch_emu_session_init(&c.emu, &g_stop, on_llnub, &c);
    c.emu.log = session_log;
    c.emu.send_timeout = on_send_timeout;
    c.emu.die_with_parent = 1;
    ch_tllnub_parser_init(&c.parser);
    g_cstd = &c;
    ch_tllnub_parser_init(&c.inspect_parser);
    if (atexit(at_exit) != 0)
        ch_die("atexit failed");
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal; /* no SA_RESTART: waits must notice the flag */
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
    sigaction(SIGQUIT, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    c.repo = ch_find_repo();
    c.ws = ch_dirname(c.repo);
    if (o->capture_after &&
        regcomp(&c.capture_re, o->capture_after, REG_EXTENDED | REG_NOSUB) != 0)
        bad_usage("bad --capture-halts-after expression '%s'", o->capture_after);
    if (o->capture_assert && regcomp(&c.assert_re, o->capture_assert, REG_EXTENDED | REG_NOSUB) != 0)
        bad_usage("bad --capture-assert-context expression '%s'", o->capture_assert);
    if (o->image) {
        golden = real_file(o->image, "golden image");
    } else {
        char *def = in_repo(&c, m->image_rel);
        golden = real_file(def, "golden image");
        free(def);
    }
    if (o->runner) {
        runner = real_file(o->runner, "--runner file");
        o->no_build = 1;
    }
    if (o->rom)
        rom = real_file(o->rom, "ROM");
    else if (!(rom = first_existing(&c, m->roms, m->roms_n)))
        bad_usage("ROM missing for %s (checked assets/rom and the workspace fallbacks)", m->name);
    {
        static const char *const emu[] = { "third_party/dingusppc/build/bin/dingusppc" };
        dingus = first_existing(&c, emu, 1);
        if (!dingus) {
            dingus = ch_path_join(c.ws, "artifacts/copland_emu/dingusppc/build/bin/dingusppc");
            if (!ch_path_exists(dingus)) {
                free(dingus);
                bad_usage("emulator not found (third_party/dingusppc/build/bin/dingusppc)");
            }
        }
    }
    {
        int sizes[CH_EMU_MAX_BANKS];
        const char *why;
        if (ch_emu_bank_sizes(m, o->ram_mb, sizes, &why) < 0)
            bad_usage("unsupported --ram-mb %ld for %s: %s", o->ram_mb, m->name, why);
    }
    if (!o->no_build) {
        char *script = in_repo(&c, "tests/b3_stress_suite/build_guest.sh");
        say("building guest runner (tests/b3_stress_suite/build_guest.sh)");
        if (run_script("bash", script) != 0)
            return 1;
        free(script);
    }
    if (in_plan(o, 15) && build_helper(&c) != 0)
        return 1;
    if (g_stop)
        return 1;

    /* the run directory */
    {
        char *ws_env = ch_path_join(c.ws, "artifacts/copland_emu/b2s_stress_env");
        runs = ch_path_exists(ws_env) ? ch_path_join(ws_env, "runs")
                                      : ch_path_join(c.repo, "build/b2s_stress_env/runs");
        free(ws_env);
    }
    ch_buf_init(&name);
    ch_cst_run_name(m->name, o->only, o->only_n, &name);
    stamp("%Y%m%d_%H%M%S", ts, sizeof ts);
    if (ch_cst_make_run_dir(runs, ts, (const char *)name.p, c.run_dir, sizeof c.run_dir) != 0)
        ch_die("cannot create a run directory in %s: %s", runs, strerror(errno));
    snprintf(prepared, sizeof prepared, "%s/cst_source.img", c.run_dir);
    snprintf(scratch, sizeof scratch, "%s/scratch.img", c.run_dir);
    if (ch_sha256_path(golden, source_sha) != 0)
        ch_die("cannot read %s", golden);
    say("source image sha256 %s", source_sha);
    if (runner) {
        if (ch_sha256_path(runner, runner_sha) != 0)
            ch_die("cannot read %s", runner);
        say("runner %s sha256 %s", runner, runner_sha);
    }
    if (prepare_image(&c, golden, prepared, runner) != 0) {
        unlink(prepared);
        return 1;
    }
    say("run dir %s", c.run_dir);
    say("machine %s, %ld MiB, source %s -> cst_source.img", m->name, o->ram_mb, ch_basename(golden));

    memset(&run, 0, sizeof run);
    run.machine = m->name;
    run.model = o->model;
    run.ram_mb = o->ram_mb;
    run.cpu = ch_emu_effective_cpu(m, o->cpu);
    run.run_name = (const char *)name.p;
    run.prepared_image = prepared;
    run.golden_image = golden;
    run.plan = o->only_given ? (o->only ? o->only : &no_stage) : NULL; /* an empty --only stays [] */
    run.plan_n = o->only_n;
    run.run_dir = c.run_dir;
    run.reply = o->reply;
    run.no_firmware = m->no_firmware;
    run.skip_firmware = o->no_firmware || m->no_firmware != NULL;
    run.cpu_mhz = o->cpu_mhz;
    run.cpu_mhz_is_int = o->cpu_mhz_is_int;
    if (m->family == CH_EMU_PDM) {
        snprintf(ram_note, sizeof ram_note, "%ld MB in SIMMs + 8 MB on the board", o->ram_mb);
        run.ram_note = ram_note;
    }
    c.screen.run_dir = c.run_dir;
    c.screen.repo = c.repo;
    c.screen.workspace = c.ws;
    c.screen.machine = m->name;
    c.screen.cpu = run.cpu;
    c.screen.ram_mb = o->ram_mb;
    c.screen.pace = pace();
    c.screen.wait = screen_wait;
    c.screen.since_boot = screen_since_boot;
    c.screen.say = say;
    c.screen.user = &c;
    run.source_image_sha256 = source_sha;
    run.runner = runner;
    run.runner_sha256 = runner ? runner_sha : NULL;
    run.prov.dirty = -1;

    /* the session: its own scratch copy of the prepared image, and what is being tested, by content */
    if (m->family == CH_EMU_GOSSAMER)
        run.native_g3_root = ch_emu_native_g3_root(&c.emu, prepared, CH_EMU_G3_NAME_LEN);
    if (ch_emu_copy_sha256(prepared, scratch, image_sha, err, sizeof err) != 0) {
        give_up(&c, "%s", err);
    } else {
        patch = in_repo(&c, "tools/scripts/dingusppc_copland.patch");
        ch_cst_git(c.repo, commit, branch, &dirty);
        stamp("%Y-%m-%d %H:%M:%S", recorded, sizeof recorded);
        run.prov.image = prepared;
        run.prov.image_sha256 = image_sha;
        run.prov.rom = rom;
        run.prov.rom_sha256 = ch_sha256_path(rom, rom_sha) == 0 ? rom_sha : NULL;
        run.prov.emulator = dingus;
        run.prov.emulator_sha256 = ch_sha256_path(dingus, emu_sha) == 0 ? emu_sha : NULL;
        run.prov.patch_sha256 = ch_sha256_path(patch, patch_sha) == 0 ? patch_sha : NULL;
        run.prov.commit = opt_str(commit);
        run.prov.branch = opt_str(branch);
        run.prov.dirty = dirty;
        run.prov.recorded = recorded;
        free(patch);
        if (!g_stop)
            run_session(&c, &run, rom, dingus, scratch, &suite_end, &alert);
    }
    ch_scr_close(&c.screen);
    ch_emu_stop_child(&c.emu);
    if (c.emu.sock >= 0) {
        close(c.emu.sock);
        c.emu.sock = -1;
    }
    ch_emu_stop_xvfb(&c.xvfb);
    if (g_stop)
        give_up(&c, "interrupted by a signal");

    run.compact_result = o->compact_result;
    run.fw_lines = c.fw_lines;
    run.fw_n = c.fw_n;
    run.transcript = c.transcript.len ? (const char *)c.transcript.p : "";
    run.transcript_len = c.transcript.len;
    run.alert_check = alert;
    run.shots = c.screen.shots;
    run.nshots = c.screen.nshots;
    run.suite_end = suite_end;
    run.host_error = c.host_error[0] ? c.host_error : NULL;

    /* result.json first, with the session classifier's verdict, so a run that dies here still has it */
    ch_buf_init(&result);
    ch_cst_write_result(&run, &c.log, NULL, &result);
    write_failed |= write_out(c.run_dir, "result.json", &result) != 0;

    ch_buf_init(&results);
    if (ch_cst_read_results(scratch, c.run_dir, &results) == 0) {
        run.results_file = results.p ? (const char *)results.p : "";
        run.results_file_len = results.len;
    }
    /* did the run damage the volume? Before the disk can be deleted. */
    if (ch_path_exists(scratch)) {
        ch_vol_check_images(golden, scratch, &volume);
        run.volume = &volume;
    } else { /* the run's disk is gone: nothing says it was not damaged */
        memset(&volume, 0, sizeof volume);
        snprintf(volume.error, sizeof volume.error, "the post-run disk is missing");
        run.volume = &volume;
    }
    ch_cst_evaluate(&run, &c.log, &eval);
    /* a failing run keeps its disk, compressed; a passing one deletes it */
    /* a damaged disk is the evidence: kept whatever --keep-disk says */
    keep = strcmp(o->keep_disk, "all") == 0 || (strcmp(o->keep_disk, "failed") == 0 && !eval.pass) ||
           (run.volume && !volume.ok);
    ch_cst_retain_disk(scratch, keep, &disk);
    run.disk = disk.rec;

    ch_buf_init(&report);
    ch_cst_write_report(&run, &c.log, &eval, &report);
    write_failed |= write_out(c.run_dir, "cst_report.json", &report) != 0;
    result.len = 0;
    ch_cst_write_result(&run, &c.log, eval.pass ? "PASS" : "FAIL", &result);
    write_failed |= write_out(c.run_dir, "result.json", &result) != 0;

    if (!o->keep_source && ch_path_exists(prepared)) {
        if (unlink(prepared) == 0)
            say("deleted cst_source.img (--keep-source-image keeps it)");
        else
            fprintf(stderr, "cstd: cannot delete %s: %s\n", prepared, strerror(errno));
    }
    summary(&run, &c.log, &eval);
    snprintf(out_path, sizeof out_path, "%s/cst_report.json", c.run_dir);
    say("VERDICT %s%s  report: %s", eval.pass ? "PASS" : "FAIL",
        eval.no_results_file ? " (the results file was not read back)" : "", out_path);
    if (fflush(stdout) != 0)
        write_failed = 1;
    keep = eval.pass && !write_failed; /* the exit status */
    /* another runner's test count is in its telemetry, so a number it lacks shows only now */
    if (o->runner && eval.res.suite[0] && eval.res.declared > 0) {
        size_t k;
        for (k = 0; k < o->only_n; k++)
            if (o->only[k] > eval.res.declared) {
                fprintf(stderr, "cstd: --only %d: the %s suite has %d tests\n", o->only[k], eval.res.suite,
                        eval.res.declared);
                wrong_only = 1;
            }
    }
    /* nothing may be left for the leak checker */
    ch_cst_eval_free(&eval);
    cj_free(alert);
    ch_buf_free(&name);
    ch_buf_free(&results);
    ch_buf_free(&report);
    ch_buf_free(&result);
    ch_buf_free(&c.transcript);
    ch_cst_log_free(&c.log);
    free(c.screen.shots);
    free(golden);
    free(runner);
    free(rom);
    free(dingus);
    free(runs);
    free(c.repo);
    free(c.ws);
    return wrong_only ? 2 : keep ? 0 : 1;
}
