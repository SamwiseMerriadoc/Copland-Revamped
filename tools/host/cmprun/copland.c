/*
 * copland.c — the comparison harness's Copland machine: the Copland class of machines.py and what it uses of
 * CoplandStressSession in tests/b2s_stress_env/copland_stress_env.py. The session start, the screenshots and
 * the pointer are libcoplandhost's, shared with cstd.
 *
 * Environment: COPLAND_EMU_SLOT, COPLAND_EMU_DISPLAY, COPLAND_SEEK_POLICY (strict, warn).
 * For tests only: CMPRUN_NO_XVFB=1, CMPRUN_DESKTOP_WAIT=<s> for the 45 s wait, CMPRUN_PACE=<f> scales every
 * pause.
 */
#define _DEFAULT_SOURCE 1 /* usleep, readlink */
#define _DARWIN_C_SOURCE 1
#include "cmprun.h"

#include <coplandhost/cstfiles.h>
#include <coplandhost/cstreport.h>
#include <coplandhost/emumachine.h>
#include <coplandhost/emusession.h>
#include <coplandhost/hfs.h>
#include <coplandhost/image.h>
#include <coplandhost/screenio.h>
#include <coplandhost/tllnub.h>

#include <ctype.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define W 640
#define H 480

typedef struct copland {
    cmp_machine base;
    cmp_config cfg;
    const ch_emu_machine *m;
    const char *cpu;
    char *ws;
    char error[1024];
    double pace;
    int warn_only; /* COPLAND_SEEK_POLICY=warn */
    /* one boot */
    int session, stopped;
    ch_emu_session emu;
    pid_t xvfb;
    ch_screenio scr;
    ch_tllnub_parser parser;
    ch_tllnub_responder resp;
    ch_cst_log log;
    int held, held_x, held_y; /* the button is down since click(.., "down"), last moved here */
    size_t seen;
    char msg[304];
    double boot_t0;
    char dir[CMP_PATH], scratch[CMP_PATH + 16], source[CMP_PATH + 32], run_name[512], bmp[CMP_PATH + 16];
    char *rom, *dingus;
    int native_g3;
    ch_cst_provenance prov;
    char sha[5][65], commit[64], branch[256], recorded[32];
} copland;

static double clock_now(clockid_t id)
{
    struct timespec t;
    clock_gettime(id, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void stamp(const char *fmt, char *out, size_t cap)
{
    time_t t = time(NULL);
    struct tm *tm = localtime(&t);
    if (!tm || !strftime(out, cap, fmt, tm))
        out[0] = 0;
}

static int fail(copland *m, const char *type, const char *text)
{
    if (cmp_stop) { /* whatever failed, it failed because the run is being ended */
        type = "KeyboardInterrupt";
        text = "interrupted by a signal";
    }
    snprintf(m->error, sizeof m->error, "%.32s: %.900s", type, text);
    return -1;
}

static const char *cmp_error(const copland *m)
{
    return m->error;
}

/* ------------------------------------------------------------- serial line */

static double since_boot(const copland *m)
{
    return m->boot_t0 != 0 ? ch_cst_round2(clock_now(CLOCK_MONOTONIC) - m->boot_t0) : 0.0;
}

static void on_send_timeout(void *user, size_t len)
{
    copland *m = (copland *)user;
    ch_cst_log_timeout(&m->log, since_boot(m), len);
}

/* Records each notification and answers each guest sequence number once: ACK, Continue after a message,
 * and a task halt passed on to the task's own handler. */
static int on_llnub(void *user, const uint8_t *d, size_t n)
{
    static uint8_t frames[2][CH_TLLNUB_FRAME_CAP];
    copland *m = (copland *)user;
    ch_tllnub_event ev;
    ch_tllnub_parser_feed(&m->parser, d, n);
    while (ch_tllnub_parser_parse(&m->parser, &ev, 1) == 1) {
        size_t flens[2], nf, j;
        uint16_t seq = ev.seq, type = ev.ptype;
        ch_cst_rec *r = ch_cst_log_nub(&m->log, since_boot(m), ev.pay, ev.pay_len);
        r->duplicate = m->resp.have_last && seq == m->resp.last_seq && type == m->resp.last_type;
        if (!r->duplicate && type == CH_TLLNUB_NOTE_TASK_HALTED) {
            r->declined = 1;
            r->reply = "propagate";
        }
        nf = ch_tllnub_responder_reply(&m->resp, seq, type, CH_TLLNUB_RESP_DEFAULT, frames, 2, flens);
        for (j = 0; j < nf; j++) {
            int rc = ch_ofconsole_send_paced(m->emu.sock, frames[j], flens[j], 3000, 5.0);
            if (rc == -1) {
                on_send_timeout(m, flens[j]);
            } else if (rc == -2) {
                m->emu.eof = 1;
                return -1;
            }
        }
    }
    return 0;
}

/* wait, with the debugger nub answered */
static void drain(copland *m, double sec)
{
    if (m->session && m->emu.sock >= 0 && !m->emu.eof && !cmp_stop)
        ch_emu_drain(&m->emu, sec * m->pace, NULL, 1);
}

/* 1 when the emulator has ended: what it still had to say is read first. A run without its emulator is not
 * judged: the frame on disk is only the last one it wrote. */
static int emulator_gone(copland *m)
{
    drain(m, 0.05);
    return m->emu.eof != 0;
}

static void pause_for(const copland *m, double sec)
{
    double end = clock_now(CLOCK_MONOTONIC) + sec * m->pace, left;
    while (!cmp_stop && (left = end - clock_now(CLOCK_MONOTONIC)) > 0)
        usleep((useconds_t)((left < 0.1 ? left : 0.1) * 1e6));
}

static int cmp_event(copland *m, const char **msg, int *halt)
{
    for (; m->seen < m->log.n;) {
        const ch_cst_rec *r = &m->log.ev[m->seen++];
        if (r->duplicate || (r->type != CH_TLLNUB_NOTE_PRINTF_MSG && r->type != CH_TLLNUB_NOTE_TASK_HALTED))
            continue;
        snprintf(m->msg, sizeof m->msg, "%.300s", r->msg ? r->msg : "");
        *msg = m->msg;
        *halt = r->type == CH_TLLNUB_NOTE_TASK_HALTED;
        return 1;
    }
    return 0;
}

/* ------------------------------------------------------------- keyboard and pointer */

static void xdo2(const char *a, const char *b)
{
    ch_scr_xdo(NULL, a, b, NULL, NULL, NULL, NULL);
}

static unsigned code_point(const unsigned char *s, size_t n)
{
    unsigned c = n == 1 ? s[0] : s[0] & (0x7Fu >> n);
    size_t i;
    for (i = 1; i < n; i++)
        c = c << 6 | (s[i] & 0x3Fu);
    return c;
}

/* one xdotool key per character (UTF-8), space by its name */
static void press_keys(copland *m, const char *text)
{
    while (*text && !cmp_stop) {
        char ch[8];
        size_t n = 1;
        while ((text[n] & 0xC0) == 0x80 && n < sizeof ch - 1)
            n++;
        memcpy(ch, text, n);
        ch[n] = 0;
        /* xdotool takes key names and drops "@", "." and other punctuation given as the character: the
         * code point form works for any of them */
        if (strcmp(ch, " ") == 0)
            snprintf(ch, sizeof ch, "space");
        else if (n > 1 || !isalnum((unsigned char)ch[0]))
            snprintf(ch, sizeof ch, "U%04X", code_point((const unsigned char *)text, n));
        xdo2("key", ch);
        drain(m, 0.14); /* answers the debugger: a program that reports per key would stall and lose keys */
        text += n;
    }
}

static void cmd_key(copland *m, const char *ch)
{
    xdo2("keydown", "Alt_L");
    pause_for(m, 0.08);
    xdo2("key", ch);
    pause_for(m, 0.08);
    xdo2("keyup", "Alt_L");
}

/* Finder type-select and Cmd-O */
static void open_by_name(copland *m, const char *text, double wait)
{
    press_keys(m, text);
    drain(m, 0.8);
    cmd_key(m, "o");
    drain(m, wait);
}

/* "cmd+opt+q" */
static void key(copland *m, const char *spec)
{
    static const char *const names[][2] = { { "ret", "Return" }, { "esc", "Escape" } , { "tab", "Tab" } };
    char copy[64], *part[5], *p;
    const char *k;
    size_t n = 0, i;
    snprintf(copy, sizeof copy, "%s", spec);
    for (p = copy; p && n < 5; n++) {
        part[n] = p;
        if ((p = strchr(p, '+')) != NULL)
            *p++ = 0;
    }
    k = part[n - 1];
    for (i = 0; i < sizeof names / sizeof names[0]; i++)
        if (strcmp(k, names[i][0]) == 0)
            k = names[i][1];
    for (i = 0; i + 1 < n; i++) {
        xdo2("keydown", strcmp(part[i], "cmd") == 0 ? "Alt_L" : "Super_L");
        pause_for(m, 0.08);
    }
    xdo2("key", k);
    pause_for(m, 0.08);
    for (i = n - 1; i-- > 0;)
        xdo2("keyup", strcmp(part[i], "cmd") == 0 ? "Alt_L" : "Super_L");
    drain(m, 0.35);
}

/* Arrow-shaped places on a fresh picture. -1 when there is no picture. */
static long arrows(copland *m, int **xy)
{
    ch_image img;
    long n;
    *xy = NULL;
    if (ch_scr_grab(&m->scr, &img) != 0) {
        fail(m, "RuntimeError", "cannot capture the emulator's window");
        return -1;
    }
    n = (long)ch_screen_arrows(&img, xy);
    ch_image_free(&img);
    return n;
}

static int lower(int a, int b)
{
    return a < b ? a : b;
}

/* The arrow's tip: 1 with x, y; 0 none; -1 error. With several matches the one that moves with the
 * pointer. */
static int arrow_locate(copland *m, int *x, int *y)
{
    int *c1, *c2, *c3, hx, hy, found = 0, moved = -1;
    long n1 = arrows(m, &c1), n2, n3, i, k;
    if (n1 < 0)
        return -1;
    if (n1 <= 1) {
        if (n1) {
            *x = c1[0];
            *y = c1[1];
        }
        free(c1);
        return (int)n1;
    }
    hx = m->scr.cur_x;
    hy = m->scr.cur_y;
    ch_scr_step_to(&m->scr, lower(W - 1, hx + 5), lower(H - 1, hy + 5), 5);
    drain(m, 0.2);
    n2 = arrows(m, &c2);
    ch_scr_step_to(&m->scr, hx, hy, 5);
    drain(m, 0.2);
    for (i = 0; i < n2 && moved < 0; i++) {
        for (k = 0; k < n1 && (c1[2 * k] != c2[2 * i] || c1[2 * k + 1] != c2[2 * i + 1]); k++) {
        }
        if (k == n1)
            moved = (int)i;
    }
    if (n2 < 0) {
        found = -1;
    } else if (moved < 0) {
        *x = c1[0];
        *y = c1[1];
        found = 1;
    } else if ((n3 = arrows(m, &c3)) < 0) {
        found = -1;
    } else {
        long best = 0;
        for (i = 0; i < n3; i++) {
            long dx = c3[2 * i] - c2[2 * moved], dy = c3[2 * i + 1] - c2[2 * moved + 1];
            if (!found || dx * dx + dy * dy < best) {
                best = dx * dx + dy * dy;
                *x = c3[2 * i];
                *y = c3[2 * i + 1];
                found = 1;
            }
        }
        free(c3);
    }
    free(c1);
    free(c2);
    return found;
}

/* Python's round(): halves to even */
static long round_even(double v)
{
    long t = (long)v;
    double d = v - (double)t;
    if (d > 0.5 || (d >= 0.5 && (t & 1)))
        t++;
    else if (d < -0.5 || (d <= -0.5 && (t & 1)))
        t--;
    return t;
}

static int clamp(long v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : (int)v;
}

/* closed loop on the arrow's shape: 1 arrived, 0 not, -1 error */
static int arrow_seek(copland *m, int x, int y, double settle)
{
    double ratio = 1.0;
    int i;
    for (i = 0; i < 14 && !cmp_stop; i++) {
        int px, py, ax, ay, ex, ey, dx, dy, rc = arrow_locate(m, &px, &py);
        if (rc < 0)
            return -1;
        if (!rc) {
            ch_scr_step_to(&m->scr, lower(W - 1, m->scr.cur_x + 5), lower(H - 1, m->scr.cur_y + 5), 5);
            drain(m, 0.2);
            continue;
        }
        ex = x - px;
        ey = y - py;
        if (abs(ex) <= 1 && abs(ey) <= 1)
            return 1;
        dx = clamp(round_even(ex / ratio), -m->scr.cur_x, W - 1 - m->scr.cur_x);
        dy = clamp(round_even(ey / ratio), -m->scr.cur_y, H - 1 - m->scr.cur_y);
        if (dx == 0 && dy == 0) {
            ch_scr_home(&m->scr); /* pinned at a window edge */
            continue;
        }
        ch_scr_step_to(&m->scr, m->scr.cur_x + dx, m->scr.cur_y + dy, 2);
        drain(m, settle);
        rc = arrow_locate(m, &ax, &ay);
        if (rc < 0)
            return -1;
        if (rc) {
            int moved = abs(ax - px) + abs(ay - py);
            if (moved) {
                double r = (double)moved / (abs(dx) + abs(dy));
                ratio = r < 0.15 ? 0.15 : r > 1.5 ? 1.5 : r;
            }
        }
    }
    return 0;
}

static int at_target(const int *c, long n, int x, int y)
{
    long i;
    for (i = 0; i < n; i++)
        if (abs(c[2 * i] - x) <= 1 && abs(c[2 * i + 1] - y) <= 1)
            return 1;
    return 0;
}

/* the arrow found at (x,y) follows the pointer down-right and back; a drawing of one does not */
static int arrow_confirm(copland *m, int x, int y)
{
    int *first, *moved, *back, hx = m->scr.cur_x, hy = m->scr.cur_y, followed = 0, rc;
    long n0 = arrows(m, &first), nm, nb, i;
    free(first);
    if (n0 < 0)
        return -1;
    ch_scr_step_to(&m->scr, lower(W - 1, hx + 6), lower(H - 1, hy + 6), 2);
    drain(m, 0.3);
    nm = arrows(m, &moved);
    ch_scr_step_to(&m->scr, hx, hy, 2);
    drain(m, 0.3);
    nb = arrows(m, &back);
    for (i = 0; i < nm; i++) {
        int dx = moved[2 * i] - x, dy = moved[2 * i + 1] - y;
        if (dx >= 1 && dx <= 12 && dy >= 1 && dy <= 12)
            followed = 1;
    }
    rc = nm < 0 || nb < 0 ? -1 : followed && !at_target(moved, nm, x, y) && at_target(back, nb, x, y);
    free(moved);
    free(back);
    return rc;
}

/* frame difference, once more after re-homing, then the arrow's shape */
static int seek(copland *m, int x, int y)
{
    int ok = ch_scr_seek(&m->scr, x, y);
    if (!ok) {
        printf("[compare] pointer seek to (%d,%d) failed; re-homing\n", x, y);
        fflush(stdout);
        ch_scr_home(&m->scr);
        ok = ch_scr_seek(&m->scr, x, y);
    }
    if (!ok) {
        ok = arrow_seek(m, x, y, 0.3);
        if (ok == 0)
            ok = arrow_seek(m, x, y, 1.0);
        if (ok == 1) {
            ok = arrow_confirm(m, x, y);
            if (ok == 0) {
                printf("[compare] arrow at (%d,%d) did not follow the pointer; not counted\n", x, y);
                fflush(stdout);
            }
        }
    }
    return ok;
}

/* no button event unless the cursor was found at (x,y) */
static int require_seek(copland *m, int x, int y, const char *what)
{
    char t[128];
    int rc = seek(m, x, y);
    if (rc != 0)
        return rc < 0 ? -1 : 0;
    if (m->warn_only) {
        printf("[compare] pointer seek to (%d,%d) failed; clicking open-loop (COPLAND_SEEK_POLICY=warn)\n", x, y);
        fflush(stdout);
        return 0;
    }
    printf("[compare] pointer seek to (%d,%d) failed; %s not done, step INVALID\n", x, y, what);
    fflush(stdout);
    snprintf(t, sizeof t, "cursor not found at (%d,%d) before %s", x, y, what);
    return fail(m, "SeekMissed", t);
}

static void press(copland *m, double held, double after)
{
    xdo2("mousedown", "1");
    drain(m, held);
    xdo2("mouseup", "1");
    drain(m, after);
}

static int refuse_while_held(copland *m, const char *what)
{
    char t[200];
    if (!m->held)
        return 0;
    snprintf(t, sizeof t, "the mouse button is still held from click(%d, %d, down): %s is not possible before up",
             m->held_x, m->held_y, what);
    return fail(m, "RuntimeError", t);
}

/* With the button held: move from the last held target to (x,y) in small steps, relative to where the host
 * pointer is. No search and no re-homing: homing would drag the held button across the menu bar, which closes
 * the open menu and opens others. */
static int held_move(copland *m, int x, int y)
{
    int hx = m->scr.cur_x + x - m->held_x, hy = m->scr.cur_y + y - m->held_y;
    if (hx < 0 || hx >= 640 || hy < 0 || hy >= 480) {
        char t[160];
        snprintf(t, sizeof t, "held move to (%d,%d) would take the host pointer out of the window, to (%d,%d)", x, y,
                 hx, hy);
        return fail(m, "RuntimeError", t);
    }
    ch_scr_step_to(&m->scr, hx, hy, 2);
    m->held_x = x;
    m->held_y = y;
    return 0;
}

static int click(copland *m, int x, int y, const char *how_at)
{
    char how[16];
    snprintf(how, sizeof how, "%.*s", (int)strcspn(how_at, "@"), how_at); /* "@x,y": the 7.5.5 seek's */
    /* "down" with the button already held moves it (a menu item), "up" releases it */
    if (strcmp(how, "down") != 0 && strcmp(how, "up") != 0 && refuse_while_held(m, "another pointer step") != 0)
        return -1;
    if (strcmp(how, "click") == 0) {
        if (require_seek(m, x, y, "click") != 0)
            return -1;
        press(m, 0.3, 1.0);
    } else if (strcmp(how, "home") == 0) {
        /* open loop, for programs that draw their own cursor */
        ch_scr_home(&m->scr);
        ch_scr_step_to(&m->scr, x, y, 2);
        drain(m, 0.3);
        press(m, 0.3, 1.0);
    } else if (strcmp(how, "arrow") == 0) {
        int ok = arrow_seek(m, x, y, 0.3);
        if (ok == 0)
            ok = arrow_seek(m, x, y, 1.0); /* a slow guest lags the pointer */
        if (ok < 0)
            return -1;
        if (!ok) {
            if (!m->warn_only) {
                char t[128];
                printf("[compare] arrow seek to (%d,%d) missed; click not done, step INVALID\n", x, y);
                fflush(stdout);
                snprintf(t, sizeof t, "cursor not found at (%d,%d) before click", x, y);
                return fail(m, "SeekMissed", t);
            }
            printf("[compare] arrow seek to (%d,%d) missed; clicking where the cursor is\n", x, y);
            fflush(stdout);
        }
        press(m, 0.3, 1.0);
    } else if (strcmp(how, "double") == 0) {
        if (require_seek(m, x, y, "double-click") != 0)
            return -1;
        ch_scr_xdo(NULL, "click", "--repeat", "2", "--delay", "120", "1");
        drain(m, 1.0);
    } else if (strcmp(how, "down") == 0) {
        if (!m->held) {
            if (require_seek(m, x, y, "button down") != 0)
                return -1;
            xdo2("mousedown", "1");
            m->held = 1;
            m->held_x = x;
            m->held_y = y;
        } else if (held_move(m, x, y) != 0) {
            return -1;
        }
        drain(m, 0.5);
    } else if (strcmp(how, "up") == 0) {
        if (!m->held) {
            ch_scr_seek(&m->scr, x, y);
        } else if (x != m->held_x || y != m->held_y) {
            if (held_move(m, x, y) != 0)
                return -1;
            drain(m, 0.5);
        }
        xdo2("mouseup", "1");
        m->held = 0;
        drain(m, 0.5);
    } else {
        ch_scr_seek(&m->scr, x, y);
    }
    return 0;
}

static int drag(copland *m, const int *n)
{
    if (refuse_while_held(m, "a drag") != 0)
        return -1;
    if (require_seek(m, n[0], n[1], "drag") != 0)
        return -1;
    xdo2("mousedown", "1");
    drain(m, 0.5);
    ch_scr_move_to(&m->scr, n[2], n[3], 3);
    drain(m, 0.5);
    xdo2("mouseup", "1");
    drain(m, 0.5);
    return 0;
}

/* until `polls` pictures 3 s apart are the same as the one before */
static void settle(copland *m, double max_s, int polls)
{
    double t0 = clock_now(CLOCK_MONOTONIC);
    ch_image prev, cur;
    int n = 0;
    memset(&prev, 0, sizeof prev);
    while (n < polls && !cmp_stop && clock_now(CLOCK_MONOTONIC) - t0 < max_s * m->pace) {
        drain(m, 3.0);
        if (m->emu.eof) /* nothing to wait on any more */
            pause_for(m, 3.0);
        if (ch_scr_grab(&m->scr, &cur) != 0)
            memset(&cur, 0, sizeof cur);
        n = cur.rgb && prev.rgb && cur.w == prev.w && cur.h == prev.h &&
                    memcmp(cur.rgb, prev.rgb, (size_t)cur.w * (size_t)cur.h * 3) == 0
                ? n + 1
                : 0;
        ch_image_free(&prev);
        prev = cur;
    }
    ch_image_free(&prev);
}

static int open_path(copland *m, const ch_cmp_step *st)
{
    size_t i, k;
    for (i = 0; i < 6; i++) {
        cmd_key(m, "w");
        drain(m, 0.4);
    }
    for (i = 0; i < st->nparts; i++) {
        const char *c = st->part[i];
        char name[256];
        if (strcmp(c, "<HD>") == 0)
            c = "copland";
        else if (strcmp(c, "<SYS>") == 0)
            c = "Mac OS Folder";
        snprintf(name, sizeof name, "%s", c);
        for (k = 0; name[k]; k++)
            if (name[k] >= 'A' && name[k] <= 'Z')
                name[k] = (char)(name[k] - 'A' + 'a');
        open_by_name(m, name, 4.0);
    }
    settle(m, 240, 3);
    return 0;
}

/* <session>/screenshots/cmp_<name>.png, archived, and a copy as <run>/screenshots/<name>.png */
static int shot(copland *m, const char *name)
{
    char full[128], dst[CMP_PATH + 160], text[CMP_PATH + 200];
    const ch_shot *s;
    ch_buf png;
    int rc;
    snprintf(full, sizeof full, "cmp_%s", name);
    s = ch_scr_snapshot(&m->scr, full, 0);
    if (!s) {
        snprintf(text, sizeof text, "DingusPPC did not write %s for snapshot %s", m->bmp, full);
        return fail(m, "RuntimeError", text);
    }
    ch_buf_init(&png);
    snprintf(dst, sizeof dst, "%s/screenshots/%s.png", m->cfg.run_dir, name);
    rc = ch_read_file(s->path, &png) == 0 && ch_write_file(dst, png.p, png.len) == 0 ? 0 : -1;
    ch_buf_free(&png);
    return rc == 0 ? 0 : fail(m, "OSError", "cannot copy a screenshot");
}

static int cmp_step(copland *m, const ch_cmp_step *st, const char *prefix)
{
    char name[128];
    int rc = 0;
    m->error[0] = 0;
    switch (st->op) {
    case CH_CMP_OPEN: rc = open_path(m, st); break;
    case CH_CMP_KEY: key(m, st->part[0]); break;
    case CH_CMP_TEXT:
        press_keys(m, st->part[0]);
        drain(m, 0.3);
        break;
    case CH_CMP_CLICK: rc = click(m, st->n[0], st->n[1], st->nparts ? st->part[0] : "click"); break;
    case CH_CMP_DRAG: rc = drag(m, st->n); break;
    case CH_CMP_WIGGLE:
        ch_scr_xdo(NULL, "mousemove_relative", "--", "10", "10", NULL, NULL);
        drain(m, 0.3);
        break;
    case CH_CMP_WAIT:
        drain(m, st->n[0]);
        if (m->emu.eof)
            pause_for(m, st->n[0]);
        break;
    case CH_CMP_SETTLE: settle(m, st->n[0], st->n[1]); break;
    case CH_CMP_SHOT:
        snprintf(name, sizeof name, "%s_%s", prefix, st->part[0]);
        rc = shot(m, name);
        break;
    default: break;
    }
    if (cmp_stop)
        return fail(m, "KeyboardInterrupt", "interrupted by a signal");
    if (emulator_gone(m))
        return fail(m, "RuntimeError", "the emulator ended");
    return rc;
}

/* ------------------------------------------------------------- the session */

static void screen_wait(void *user, double seconds)
{
    drain((copland *)user, seconds);
}

static double screen_since_boot(void *user)
{
    return since_boot((copland *)user);
}

static void session_log(void *user, const char *line)
{
    (void)user;
    cmp_say("%s", line);
}

/* first of <repo>/rel, <workspace>/rel over the candidates; malloc'd or NULL */
static char *first_existing(const copland *m, const char *const *rels, size_t n)
{
    size_t i;
    for (i = 0; i < n * 2; i++) {
        char *p = ch_path_join(i % 2 == 0 ? m->cfg.repo : m->ws, rels[i / 2]);
        if (ch_path_exists(p))
            return p;
        free(p);
    }
    return NULL;
}

static const char *or_null(const char *s)
{
    return *s ? s : NULL;
}

static const char *sha_of(const char *path, char out[65])
{
    return ch_sha256_path(path, out) == 0 ? out : NULL;
}

/* ------------------------------------------------------------- outside an emulator slot */

/* 1 if an emulator is still running after 30 s (a run before may still be ending) */
int cmp_emulator_running(void)
{
    static const char *const names[] = { "dingusppc", "qemu-system-m68" };
    double t0 = clock_now(CLOCK_MONOTONIC);
    for (;;) {
        int running = 0, i;
        for (i = 0; i < 2; i++) {
            const char *argv[] = { "pgrep", "-x", names[i], NULL };
            ch_buf out, err;
            ch_buf_init(&out);
            ch_buf_init(&err);
            running |= ch_proc_run(argv, NULL, &out, &err) == 0;
            ch_buf_free(&out);
            ch_buf_free(&err);
        }
        if (!running)
            return 0;
        if (clock_now(CLOCK_MONOTONIC) - t0 >= 30.0 || cmp_stop)
            return 1;
        sleep(1);
    }
}

/* Ends the Xvfb processes of exactly this display. */
static void kill_xvfb(const char *display)
{
    char **names;
    long n = ch_list_dir("/proc", &names), i;
    for (i = 0; i < n; i++) {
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
        if (a < got && strcmp(ch_basename(buf), "Xvfb") == 0 && strcmp(buf + a, display) == 0)
            kill((pid_t)strtol(names[i], NULL, 10), SIGTERM);
    }
    if (n >= 0)
        ch_free_names(names, n);
}

int cmp_shared_display(char *err, size_t errlen)
{
    const char *info[] = { "xdpyinfo", "-display", ":45", NULL };
    ch_buf out, e;
    int rc;
    if (ch_emu_ensure_shared_xvfb(":45", err, errlen) != 0)
        return -1;
    ch_buf_init(&out);
    ch_buf_init(&e);
    rc = ch_proc_run_limited(info, NULL, &out, &e, 10.0);
    ch_buf_free(&out);
    ch_buf_free(&e);
    if (rc == 0)
        return 0;
    kill_xvfb(":45");
    sleep(2);
    unlink("/tmp/.X45-lock");
    unlink("/tmp/.X11-unix/X45");
    return ch_emu_ensure_shared_xvfb(":45", err, errlen);
}

/* start_and_boot_desktop(): 1 booted, 0 the firmware prompt never came, -1 error */
static int start(copland *m, const char *src, const char *image_sha)
{
    static const char *const emu_rel[] = { "third_party/dingusppc/build/bin/dingusppc" };
    char sock[CMP_PATH + 32], err[CMP_PATH + 256];
    const char *wait_env = getenv("CMPRUN_DESKTOP_WAIT");
    char *patch;
    ch_emu_launch l;
    int dirty = -1;

    m->rom = first_existing(m, m->m->roms, m->m->roms_n);
    if (!m->rom)
        return fail(m, "FileNotFoundError", "ROM missing");
    if (!(m->dingus = first_existing(m, emu_rel, 1)))
        m->dingus = ch_path_join(m->ws, "artifacts/copland_emu/dingusppc/build/bin/dingusppc");
    if (m->m->family == CH_EMU_GOSSAMER)
        m->native_g3 = ch_emu_native_g3_root(&m->emu, src, CH_EMU_G3_NAME_LEN);

    /* what is tested, by content */
    patch = ch_path_join(m->cfg.repo, "tools/scripts/dingusppc_copland.patch");
    ch_cst_git(m->cfg.repo, m->commit, m->branch, &dirty);
    stamp("%Y-%m-%d %H:%M:%S", m->recorded, sizeof m->recorded);
    snprintf(m->source, sizeof m->source, "%s", src);
    m->prov.image = m->source;
    m->prov.image_sha256 = image_sha;
    m->prov.rom = m->rom;
    m->prov.rom_sha256 = sha_of(m->rom, m->sha[1]);
    m->prov.emulator = m->dingus;
    m->prov.emulator_sha256 = sha_of(m->dingus, m->sha[2]);
    m->prov.patch_sha256 = sha_of(patch, m->sha[3]);
    m->prov.commit = or_null(m->commit);
    m->prov.branch = or_null(m->branch);
    m->prov.dirty = dirty;
    m->prov.recorded = m->recorded;
    free(patch);

    memset(&l, 0, sizeof l);
    l.machine = m->m;
    l.repo = m->cfg.repo;
    l.run_dir = m->dir;
    l.dingus = m->dingus;
    l.rom = m->rom;
    l.image = m->scratch;
    l.ram_mb = m->cfg.ram_mb;
    l.cpu = m->cpu;
    l.cpu_mhz = m->cfg.cpu_mhz;
    l.no_xvfb = getenv("CMPRUN_NO_XVFB") != NULL;
    if (ch_emu_launch_start(&m->emu, &l, &m->xvfb, m->bmp, sizeof m->bmp, &cmp_stop, err, sizeof err) != 0)
        return fail(m, "RuntimeError", err);
    m->scr.bmp_path = m->bmp;
    snprintf(sock, sizeof sock, "%s/dingussocket", m->dir);
    if (ch_emu_connect(&m->emu, sock, "cmp_sock") != 0)
        return cmp_stop ? fail(m, "KeyboardInterrupt", "interrupted by a signal")
                        : fail(m, "AssertionError", "the serial socket never appeared (see emu_stderr.log)");

    if (m->m->family != CH_EMU_PDM) {
        int rc = ch_emu_wait_prompt(&m->emu);
        if (rc != CH_OF_PROMPT_FOUND)
            return 0;
        rc = m->m->family == CH_EMU_OF105 ? ch_emu_type_pm7500(&m->emu)
                                          : ch_emu_type_gossamer(&m->emu, !m->native_g3);
        if (rc == -1)
            return fail(m, "BrokenPipeError", "the serial line failed while the boot words were typed");
    }
    m->boot_t0 = clock_now(CLOCK_MONOTONIC);
    ch_emu_drain(&m->emu, wait_env ? strtod(wait_env, NULL) : 45.0, NULL, 1);
    ch_scr_attach(&m->scr);
    return 1;
}

/*
 * 256 colours, as the 7.5.5 references run (plan 6.4), set in our "Sounds & Monitors" panel. A disk made
 * before that panel (B2-S and older images) still has Apple's Monitors panel, which is used there only.
 *
 * Positions come from source/copland/system/sounds_monitors.c: the window's content is at 104,60 (kFirstLeft,
 * kFirstTop); the depth list is kDepthList {85,90,154,204} with rows of 12, its first row "Black & White"
 * followed by the depths the display has in colour. The Power Mac 7100 (PDM) also has 4 and 16 colours, so
 * 256 is its row 3; on the others it is row 1. The picture decides whether that was right.
 */
#define PANEL_PATH ":Mac OS Folder:Control Panels:Sounds & Monitors"
enum { PANEL_LEFT = 104, PANEL_TOP = 60, DEPTH_TOP = 85, DEPTH_ROW = 12, DEPTH_X = 140 };
enum { STRIP_LEFT = 38, STRIP_TOP = 162, STRIP_WIDTH = 140, STRIP_BAND = 5 }; /* kStrip, inside its frame */

/* The disk's files at the two paths (below the volume's name). Only the leaf nodes the catalog still chains
 * together count: ch_hfs_catalog reads every node marked as a leaf, and a node that was freed keeps the
 * records of files deleted since. */
static void find_panel(const char *image, int *panel)
{
    ch_hfs v;
    ch_hfs_file *files = NULL;
    ch_buf ct;
    uint8_t *used;
    size_t n = 0, i, nodes;
    uint32_t node;
    *panel = 0;
    ch_hfs_open(image, &v);
    ch_hfs_read_fork(&v, v.ct_exts, v.ct_fl_sz, &ct);
    nodes = ct.len / 512;
    used = (uint8_t *)ch_xmalloc(nodes + 1);
    memset(used, 0, nodes + 1);
    /* node 0 is the header: its record holds the first leaf at byte 24; each leaf starts with the next */
    for (node = ct.len >= 512 ? ch_rd32(ct.p + 24) : 0; node && node < nodes && !used[node];
         node = ch_rd32(ct.p + 512 * (size_t)node))
        used[node] = 1;
    for (i = 1; i < nodes; i++)
        if (!used[i])
            ct.p[512 * i + 8] = 0;
    if (ct.len >= 512)
        n = ch_hfs_parse_catalog(ct.p, ct.len, &files);
    for (i = 0; i < n; i++) {
        const char *below = strchr(files[i].path, ':');
        if (below && strcmp(below, PANEL_PATH) == 0)
            *panel = 1;
    }
    ch_hfs_free_catalog(files, n);
    free(used);
    ch_buf_free(&ct);
    ch_hfs_close(&v);
}

/* The panel's colour strip has ramps of red, green and blue in rows of STRIP_BAND pixels. At 256 colours a
 * ramp shows 16 levels; at thousands 32, at millions more than 100, in black and white 2, in 4 or 16 colours
 * a few. levels[] gets the three counts; red is set when the first ramp is coloured (not grays). */
static int strip_levels(const char *png, int levels[3], int *red)
{
    ch_buf data;
    ch_image img = { 0, 0, NULL };
    int band, x, k, rc = -1;
    *red = 0;
    ch_buf_init(&data);
    if (ch_read_file(png, &data) == 0 && ch_image_decode(data.p, data.len, &img) == 0 && img.w >= 640 &&
        img.h >= 480) {
        for (band = 0; band < 3; band++) {
            int y = PANEL_TOP + STRIP_TOP + 1 + band * STRIP_BAND + 2, n = 0;
            const uint8_t *seen[STRIP_WIDTH];
            for (x = 0; x < STRIP_WIDTH; x++) {
                const uint8_t *p = img.rgb + 3 * ((size_t)y * (size_t)img.w + (size_t)(PANEL_LEFT + STRIP_LEFT + 1 + x));
                for (k = 0; k < n && memcmp(seen[k], p, 3) != 0; k++)
                    ;
                if (k == n)
                    seen[n++] = p;
                if (band == 0 && p[0] > p[1] + 40)
                    *red = 1;
            }
            levels[band] = n;
        }
        rc = 0;
    }
    ch_image_free(&img);
    ch_buf_free(&data);
    return rc;
}

static void close_windows(copland *m)
{
    int i;
    cmd_key(m, "w");
    drain(m, 2.0);
    for (i = 0; i < 4; i++) {
        cmd_key(m, "w");
        drain(m, 0.6);
    }
}

static int set_256_colors(copland *m)
{
    char path[CMP_PATH + 64], text[256];
    int row = m->m->family == CH_EMU_PDM ? 3 : 1, levels[3] = { 0, 0, 0 }, red = 0;
    open_by_name(m, "copland", 4.0);
    open_by_name(m, "mac os f", 4.0);
    open_by_name(m, "control p", 4.0);
    open_by_name(m, "sounds", 10.0);
    ch_scr_click(&m->scr, PANEL_LEFT + DEPTH_X, PANEL_TOP + DEPTH_TOP + 1 + row * DEPTH_ROW + DEPTH_ROW / 2, 3.0);
    if (shot(m, "00_monitors_256") != 0)
        return -1;
    snprintf(path, sizeof path, "%s/screenshots/00_monitors_256.png", m->cfg.run_dir);
    if (strip_levels(path, levels, &red) != 0)
        return fail(m, "RuntimeError", "cannot read the picture of the Sounds & Monitors panel");
    if (!red || levels[0] < 10 || levels[0] > 24 || levels[1] < 10 || levels[1] > 24 || levels[2] < 10 ||
        levels[2] > 24) {
        snprintf(text, sizeof text,
                 "the screen is not at 256 colours: the panel's colour strip shows %d/%d/%d levels%s "
                 "(16 expected; see 00_monitors_256.png)",
                 levels[0], levels[1], levels[2], red ? "" : ", not in colour");
        return fail(m, "RuntimeError", text);
    }
    close_windows(m);
    return 0;
}

static double now_1(void)
{
    char t[40];
    snprintf(t, sizeof t, "%.1f", clock_now(CLOCK_REALTIME));
    return strtod(t, NULL);
}

static void note_open(ch_jsonw *w, ch_buf *b, const char *step)
{
    b->len = 0;
    ch_jw_init(w, b);
    ch_jw_obj(w);
    ch_jw_key(w, "step");
    ch_jw_str(w, step);
}

static void note_close(ch_jsonw *w, ch_buf *b, cmp_list *l)
{
    ch_jw_key(w, "t");
    ch_jw_double(w, now_1());
    ch_jw_end_obj(w);
    cmp_list_add(l, b);
}

/* find_panel() and ch_emu_native_g3_root() (in start()) read the disk with readers that end the process
 * (ch_die) on a disk they cannot take. A child reads it first, so that such a disk fails this program only, as
 * the exception does in Python. 1 = readable; 0 with the reader's message in why. */
static int disk_readable(copland *m, const char *image, char *why, size_t cap)
{
    int fd[2], st = 0, panel;
    size_t n = 0;
    ssize_t got;
    pid_t pid;
    why[0] = 0;
    fflush(NULL);
    if (pipe(fd) != 0)
        return 0;
    if ((pid = fork()) == 0) {
        close(fd[0]);
        if (dup2(fd[1], 2) != 2)
            _exit(1);
        find_panel(image, &panel);
        if (m->m->family == CH_EMU_GOSSAMER)
            ch_emu_native_g3_root(&m->emu, image, CH_EMU_G3_NAME_LEN);
        _exit(0);
    }
    close(fd[1]);
    while (pid > 0 && n + 1 < cap && ((got = read(fd[0], why + n, cap - 1 - n)) > 0 || (got < 0 && errno == EINTR)))
        n += got > 0 ? (size_t)got : 0;
    close(fd[0]);
    why[n] = 0;
    why[strcspn(why, "\n")] = 0;
    if (pid < 0)
        return 0;
    while (waitpid(pid, &st, 0) < 0)
        if (errno != EINTR)
            return 0;
    return WIFEXITED(st) && WEXITSTATUS(st) == 0;
}

static int cmp_boot(copland *m, const cmp_install *in, size_t nin, cmp_list *steps, char *stress_run, size_t cap)
{
    char ts[32], err[1024], image_sha[65];
    const char *src = m->cfg.image;
    char *env_root, *runs;
    cmp_list notes = { NULL, 0 };
    ch_buf b;
    ch_jsonw w;
    int booted, panel = 0, rc = -1;
    size_t i;

    m->error[0] = 0;
    /* in a slot (emu_slot.sh) the slot tool admitted this emulator */
    {
        const char *slot = getenv("COPLAND_EMU_SLOT");
        if (!slot || !slot[strspn(slot, " \t\n")]) {
            if (cmp_emulator_running())
                return fail(m, "RuntimeError", "an emulator is already running");
            if (!getenv("CMPRUN_NO_XVFB") && cmp_shared_display(err, sizeof err) != 0)
                return fail(m, "RuntimeError", err);
        }
    }
    /* a new session */
    ch_cst_log_free(&m->log);
    memset(&m->log, 0, sizeof m->log);
    free(m->scr.shots);
    free(m->rom);
    free(m->dingus);
    m->rom = m->dingus = NULL;
    memset(&m->scr, 0, sizeof m->scr);
    memset(&m->resp, 0, sizeof m->resp);
    memset(&m->prov, 0, sizeof m->prov);
    ch_tllnub_parser_init(&m->parser);
    m->seen = 0;
    m->held = 0; /* a new emulator: no button is down */
    m->boot_t0 = 0;
    m->native_g3 = 0;
    ch_emu_session_init(&m->emu, &cmp_stop, on_llnub, m);
    m->emu.log = session_log;
    m->emu.send_timeout = on_send_timeout;
    m->emu.die_with_parent = 1;

    env_root = ch_emu_env_root(m->cfg.repo, m->ws);
    runs = ch_path_join(env_root, "runs");
    stamp("%Y%m%d_%H%M%S", ts, sizeof ts);
    snprintf(m->run_name, sizeof m->run_name, "cmp_%s", ch_basename(m->cfg.run_dir));
    if (ch_mkdirs(runs) != 0 || ch_cst_make_run_dir(runs, ts, m->run_name, m->dir, sizeof m->dir) != 0) {
        free(env_root);
        free(runs);
        return fail(m, "OSError", "cannot create the session folder");
    }
    free(env_root);
    free(runs);
    snprintf(m->scratch, sizeof m->scratch, "%s/scratch.img", m->dir);
    ch_buf_init(&b);
    if (nin) {
        char source[CMP_PATH + 32];
        const char *cp[] = { "cp", "--reflink=auto", m->cfg.image, source, NULL };
        ch_buf items;
        snprintf(source, sizeof source, "%s/copland_source.img", m->cfg.run_dir);
        if (ch_proc_run(cp, NULL, NULL, NULL) != 0) {
            fail(m, "CalledProcessError", "cannot copy the programs image");
            goto done;
        }
        if (cmp_install_into(m->cfg.repo, source, in, nin, err, sizeof err) != 0) {
            snprintf(m->error, sizeof m->error, "%s", err);
            goto done;
        }
        note_open(&w, &b, "install");
        ch_jw_key(&w, "items");
        ch_jw_arr(&w);
        ch_buf_init(&items);
        for (i = 0; i < nin; i++) {
            const char *tail = in[i].new_name ? in[i].new_name : "";
            items.len = 0;
            ch_buf_put(&items, in[i].asset, strlen(in[i].asset));
            ch_buf_put(&items, " -> ", 4);
            ch_buf_put(&items, in[i].folder, strlen(in[i].folder));
            ch_buf_put(&items, tail, strlen(tail) + 1);
            ch_jw_str(&w, (const char *)items.p);
        }
        ch_buf_free(&items);
        ch_jw_end_arr(&w);
        note_close(&w, &b, &notes);
        snprintf(m->source, sizeof m->source, "%s", source);
        src = m->source;
    }
    if (!ch_path_exists(src)) {
        snprintf(err, sizeof err, "Golden image missing: %.900s", src);
        fail(m, "FileNotFoundError", err);
        goto done;
    }
    {
        char copy_err[CMP_PATH], path[CMP_PATH + 32];
        snprintf(path, sizeof path, "%s", src);
        if (ch_emu_copy_sha256(path, m->scratch, m->sha[0], copy_err, sizeof copy_err) != 0) {
            fail(m, "OSError", copy_err);
            goto done;
        }
        m->session = 1;
        m->scr.run_dir = m->dir;
        m->scr.repo = m->cfg.repo;
        m->scr.workspace = m->ws;
        m->scr.machine = m->m->name;
        m->scr.cpu = m->cpu;
        m->scr.ram_mb = m->cfg.ram_mb;
        m->scr.pace = m->pace;
        m->scr.wait = screen_wait;
        m->scr.since_boot = screen_since_boot;
        m->scr.say = cmp_say;
        m->scr.user = m;
        {
            char why[600];
            if (!disk_readable(m, m->scratch, why, sizeof why)) {
                snprintf(err, sizeof err, "cannot read the disk: %.900s", why);
                fail(m, "RuntimeError", err);
                goto done;
            }
        }
        find_panel(m->scratch, &panel);
        if (!panel) {
            fail(m, "RuntimeError", "the disk has no \"Sounds & Monitors\": cannot set 256 colours");
            goto done;
        }
        booted = start(m, path, m->sha[0]);
    }
    if (booted < 0)
        goto done;
    drain(m, 5.0);
    if (ch_sha256_path(m->cfg.image, image_sha) != 0) {
        fail(m, "OSError", "cannot read the programs image");
        goto done;
    }
    note_open(&w, &b, "boot");
    ch_jw_key(&w, "image");
    ch_jw_str(&w, m->cfg.image);
    ch_jw_key(&w, "booted");
    ch_jw_bool(&w, booted);
    ch_jw_key(&w, "stress_run");
    ch_jw_str(&w, m->dir);
    ch_jw_key(&w, "image_sha256");
    ch_jw_str(&w, image_sha);
    ch_jw_key(&w, "provenance");
    ch_cst_write_provenance(&w, &m->prov);
    note_close(&w, &b, &notes);
    if (set_256_colors(m) != 0)
        goto done;
    note_open(&w, &b, "set_256_colors");
    ch_jw_key(&w, "panel");
    ch_jw_str(&w, "Sounds & Monitors");
    note_close(&w, &b, &notes);
    if (cmp_stop) {
        fail(m, "KeyboardInterrupt", "interrupted by a signal");
        goto done;
    }
    cmp_list_move(steps, &notes);
    snprintf(stress_run, cap, "%s", m->dir);
    rc = 0;
done:
    if (!cmp_stop && emulator_gone(m)) { /* whatever else failed, this is why */
        fail(m, "RuntimeError", "the emulator ended");
        rc = -1;
    }
    cmp_list_free(&notes);
    ch_buf_free(&b);
    return rc;
}

static void cmp_shutdown(copland *m)
{
    ch_cst_run run;
    ch_buf out;
    char *path;
    if (!m->session)
        return;
    memset(&run, 0, sizeof run);
    run.run_name = m->run_name;
    run.machine = m->m->name;
    run.ram_mb = m->cfg.ram_mb;
    run.cpu = m->cpu;
    run.prepared_image = m->source;
    run.native_g3_root = m->native_g3;
    run.prov = m->prov;
    run.shots = m->scr.shots;
    run.nshots = m->scr.nshots;
    run.probe = "compare";
    run.probe_run = ch_basename(m->cfg.run_dir);
    ch_buf_init(&out);
    ch_cst_write_result(&run, &m->log, NULL, &out);
    path = ch_path_join(m->dir, "result.json");
    if (ch_write_file_atomic(path, out.p, out.len) != 0)
        cmp_say("cannot write %s", path);
    free(path);
    ch_buf_free(&out);
    ch_scr_close(&m->scr);
    if (m->emu.sock >= 0) {
        close(m->emu.sock);
        m->emu.sock = -1;
    }
    ch_emu_stop_child(&m->emu);
    ch_emu_stop_xvfb(&m->xvfb);
    m->session = 0;
}

static const char *cmp_disk_image(const copland *m)
{
    return m->scratch;
}

static void cmp_free(copland *m)
{
    if (!m)
        return;
    cmp_shutdown(m);
    ch_emu_stop_child(&m->emu);
    ch_emu_stop_xvfb(&m->xvfb);
    ch_cst_log_free(&m->log);
    free(m->scr.shots);
    free(m->rom);
    free(m->dingus);
    free(m->ws);
    free(m);
}

/* ------------------------------------------------------------- the machine's verbs */

static int op_boot(cmp_machine *b, const cmp_install *in, size_t nin, cmp_list *steps, char *stress_run, size_t cap)
{
    return cmp_boot((copland *)b, in, nin, steps, stress_run, cap);
}

static int op_step(cmp_machine *b, const ch_cmp_step *st, const char *prefix)
{
    return cmp_step((copland *)b, st, prefix);
}

static int op_event(cmp_machine *b, const char **msg, int *halt)
{
    return cmp_event((copland *)b, msg, halt);
}

static void op_shutdown(cmp_machine *b)
{
    cmp_shutdown((copland *)b);
}

static const char *op_disk_image(const cmp_machine *b)
{
    return cmp_disk_image((const copland *)b);
}

static const char *op_error(const cmp_machine *b)
{
    return cmp_error((const copland *)b);
}

static void op_free(cmp_machine *b)
{
    cmp_free((copland *)b);
}

static const cmp_ops OPS = { op_boot, op_step, op_event, op_shutdown, op_disk_image, op_error, op_free };

cmp_machine *cmp_copland_new(const cmp_config *cfg)
{
    copland *m = (copland *)ch_xmalloc(sizeof *m);
    const char *pace = getenv("CMPRUN_PACE"), *policy = getenv("COPLAND_SEEK_POLICY");
    memset(m, 0, sizeof *m);
    m->base.ops = &OPS;
    m->cfg = *cfg;
    m->m = ch_emu_machine_find(cfg->machine);
    m->cpu = ch_emu_effective_cpu(m->m, cfg->cpu);
    m->ws = ch_dirname(cfg->repo);
    m->pace = pace ? strtod(pace, NULL) : 1.0;
    m->warn_only = policy && strcmp(policy, "warn") == 0;
    m->xvfb = -1;
    m->emu.sock = -1;
    m->emu.child = -1;
    return &m->base;
}
