/*
 * cmprun.c — run the B3 comparison scenarios (plan B3-NATIVE-CMP-01 section 5) on one machine: the port of
 * tests/b3_native_reference/compare/run_compare.py (ADR-0009 group E). Same command line, exit codes, log
 * lines, run folders and result.json. The scenarios are data: compare/scenarios.txt.
 *
 * One fresh boot per program (A-01/02) or recipe entry (A-03 ..), so a program that hangs cannot affect the
 * next. Results go to build/compare/runs/<time>_<scenario>_<machine>[_slotK]/. Exit status: 0 PASS, 1 FAIL,
 * 2 INVALID or a wrong command line (see cmpverdict.h).
 *
 * --keep-disks failed (default) | all | none: each boot's disk (scratch.img in its session folder under
 * build/b2s_stress_env/runs) is deleted for a PASS program and kept as scratch.img.zst otherwise.
 *
 * Not ported: --copland-overrides.
 */
#define _DEFAULT_SOURCE 1
#define _DARWIN_C_SOURCE 1
#include "cmprun.h"

#include <coplandhost/cmpverdict.h>
#include <coplandhost/cstfiles.h>
#include <coplandhost/emumachine.h>
#include <coplandhost/emusession.h>
#include <coplandhost/image.h>
#include <coplandhost/screen.h>

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define SCENARIO_FILE "tests/b3_native_reference/compare/scenarios.txt"
#define STOP_ICON "tests/b3_stress_suite/reference/cst15_alert_stop_icon.png"

static const char *const NOTABLE[] = { "fatal", "SysError", "Unhandled", "Assert", "assert",
                                       "not yet implemented", "Mixed Mode" };

volatile sig_atomic_t cmp_stop;
static cmp_machine *g_machine;
static const char *g_repo; /* for the pictures of "shows" */
static int g_family;       /* CH_CMP_COPLAND or CH_CMP_REF: which steps run */

typedef struct {
    const char *key, *title, *contains;
    cmp_list steps, files, disks;
    int completed, has_files, has_verdict, has_disks;
    char error[1024], extract_error[1024], stress_run[CMP_PATH];
    ch_cmp_verdict v;
    int has_volume;
    ch_vol_check volume; /* the post-run disk against the image the run started from */
} entry;

typedef struct {
    const char *scenario, *machine, *model, *run_dir, *image; /* model, image: may be NULL */
    const char *source_image;                                 /* the image the disks are copies of */
    long ram_mb;
    entry **prog;
    size_t n;
    char started[32], finished[32], image_sha[65], commit[64], branch[256];
    int dirty;
    const char *verdict;
    char verdict_error[512];
    int has_source;
    char source_sha[65];
    long long source_size;
    int interrupted; /* a signal ended the run: INVALID whatever the programs that ran showed */
} result;

/* ------------------------------------------------------------- small things */

static void on_signal(int sig)
{
    (void)sig;
    cmp_stop = 1;
}

static pid_t g_pid; /* of the run itself: a child that dies must not end the run's machine */

static void at_exit(void)
{
    if (getpid() != g_pid)
        return;
    if (g_machine)
        g_machine->ops->free(g_machine);
    g_machine = NULL;
}

static void stamp(const char *fmt, char *out, size_t cap)
{
    time_t t = time(NULL);
    struct tm *tm = localtime(&t);
    if (!tm || !strftime(out, cap, fmt, tm))
        out[0] = 0;
}

void cmp_say(const char *fmt, ...)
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

void cmp_say_latin1(const char *prefix, const char *s)
{
    ch_buf b;
    ch_buf_init(&b);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c < 0x80) {
            ch_buf_u8(&b, c);
        } else {
            ch_buf_u8(&b, (uint8_t)(0xC0 | (c >> 6)));
            ch_buf_u8(&b, (uint8_t)(0x80 | (c & 0x3F)));
        }
    }
    ch_buf_u8(&b, 0);
    cmp_say("%s%s", prefix, (const char *)b.p);
    ch_buf_free(&b);
}

void cmp_list_add(cmp_list *l, const ch_buf *json)
{
    char err[128];
    cj_value *v = cj_parse((const char *)json->p, json->len, err, sizeof err);
    if (!v)
        ch_die("record not readable: %s", err);
    l->v = (cj_value **)ch_xrealloc(l->v, (l->n + 1) * sizeof *l->v);
    l->v[l->n++] = v;
}

void cmp_list_move(cmp_list *to, cmp_list *from)
{
    size_t i;
    for (i = 0; i < from->n; i++) {
        to->v = (cj_value **)ch_xrealloc(to->v, (to->n + 1) * sizeof *to->v);
        to->v[to->n++] = from->v[i];
    }
    free(from->v);
    from->v = NULL;
    from->n = 0;
}

void cmp_list_free(cmp_list *l)
{
    size_t i;
    for (i = 0; i < l->n; i++)
        cj_free(l->v[i]);
    free(l->v);
    l->v = NULL;
    l->n = 0;
}

/* ------------------------------------------------------------- result.json */

static void member(ch_jsonw *w, const char *key, const char *value)
{
    ch_jw_key(w, key);
    ch_jw_str(w, value);
}

static void list(ch_jsonw *w, const char *key, const cmp_list *l)
{
    size_t i;
    ch_jw_key(w, key);
    ch_jw_arr(w);
    for (i = 0; i < l->n; i++)
        ch_jw_value(w, l->v[i]);
    ch_jw_end_arr(w);
}

static void render(const result *r, ch_buf *out)
{
    ch_jsonw w;
    size_t i;
    out->len = 0;
    ch_jw_init(&w, out);
    ch_jw_obj(&w);
    member(&w, "scenario", r->scenario);
    member(&w, "machine", r->machine);
    member(&w, "model", r->model);
    ch_jw_key(&w, "ram_mb");
    ch_jw_int(&w, r->ram_mb);
    ch_jw_key(&w, "programs");
    ch_jw_obj(&w);
    for (i = 0; i < r->n; i++) {
        const entry *e = r->prog[i];
        ch_jw_key(&w, e->key);
        ch_jw_obj(&w);
        member(&w, "program", e->title);
        list(&w, "steps", &e->steps);
        ch_jw_key(&w, "completed");
        ch_jw_bool(&w, e->completed);
        if (e->error[0]) {
            member(&w, "error", e->error);
            member(&w, "traceback", e->error); /* no Python stack here */
        }
        if (e->extract_error[0])
            member(&w, "extract_error", e->extract_error);
        if (e->has_files)
            list(&w, "files", &e->files);
        if (e->has_volume) {
            ch_jw_key(&w, "volume_check");
            ch_vol_write(&w, &e->volume);
        }
        if (e->has_verdict) {
            ch_jw_key(&w, "verdict");
            ch_cmp_verdict_write(&w, &e->v);
        }
        if (e->has_disks)
            list(&w, "disks", &e->disks);
        ch_jw_end_obj(&w);
    }
    ch_jw_end_obj(&w);
    member(&w, "run_dir", r->run_dir);
    member(&w, "started", r->started);
    ch_jw_key(&w, "provenance");
    ch_jw_obj(&w);
    member(&w, "copland_image", r->image);
    member(&w, "copland_image_sha256", r->image_sha[0] ? r->image_sha : NULL);
    ch_jw_key(&w, "git");
    ch_jw_obj(&w);
    member(&w, "commit", r->commit[0] ? r->commit : NULL);
    member(&w, "branch", r->branch[0] ? r->branch : NULL);
    ch_jw_key(&w, "dirty");
    if (r->dirty < 0)
        ch_jw_null(&w);
    else
        ch_jw_bool(&w, r->dirty);
    ch_jw_end_obj(&w);
    ch_jw_end_obj(&w);
    if (r->finished[0])
        member(&w, "finished", r->finished);
    if (r->interrupted) {
        ch_jw_key(&w, "interrupted");
        ch_jw_bool(&w, 1);
    }
    if (r->verdict)
        member(&w, "verdict", r->verdict);
    if (r->verdict_error[0])
        member(&w, "verdict_error", r->verdict_error);
    else if (r->verdict)
        member(&w, "verdict_basis", ch_cmp_basis(r->machine));
    if (r->has_source) {
        ch_jw_key(&w, "copland_source");
        ch_jw_obj(&w);
        member(&w, "sha256", r->source_sha);
        ch_jw_key(&w, "size");
        ch_jw_int(&w, r->source_size);
        ch_jw_key(&w, "deleted");
        ch_jw_bool(&w, 1);
        ch_jw_end_obj(&w);
    }
    ch_jw_end_obj(&w);
}

/* ------------------------------------------------------------- verdict */

typedef struct {
    const char *run_dir;
    ch_image icon;
    char bad[CMP_PATH]; /* a screenshot that could not be read */
} looker;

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

static int look(void *user, const char *file)
{
    looker *l = (looker *)user;
    char path[CMP_PATH];
    ch_image img;
    int x, y, rc;
    snprintf(path, sizeof path, "%s/screenshots/%s", l->run_dir, file);
    if (!ch_path_exists(path))
        return -1;
    if (load(path, &img) != 0) {
        snprintf(l->bad, sizeof l->bad, "%s", path);
        return -2;
    }
    rc = ch_screen_find(&img, &l->icon, &x, &y);
    ch_image_free(&img);
    return rc;
}

static int open_looker(looker *l, const char *repo, const char *run_dir)
{
    char *icon = ch_path_join(repo, STOP_ICON);
    int rc;
    memset(l, 0, sizeof *l);
    l->run_dir = run_dir;
    rc = load(icon, &l->icon);
    free(icon);
    return rc;
}

/* a stored run's extracted file, searched for a text its record does not answer */
static int find_stored(void *user, const char *macbinary, const char *text)
{
    const looker *l = (const looker *)user;
    const char *name = strrchr(macbinary, '/');
    char path[CMP_PATH * 2];
    ch_buf b;
    int found = -1;
    snprintf(path, sizeof path, "%s/extracted/%s", l->run_dir, name ? name + 1 : macbinary);
    ch_buf_init(&b);
    if (ch_read_file(path, &b) == 0)
        found = cmp_mb_holds(b.p, b.len, text);
    ch_buf_free(&b);
    return found;
}

/* Fills every entry's verdict and r->verdict, from the record as it will be written. */
static void run_verdict(result *r, const char *repo)
{
    ch_buf text;
    cj_value *v;
    const cj_value *progs;
    looker l;
    char err[128];
    size_t i;
    ch_cmp_result worst = r->n ? CH_CMP_PASS : CH_CMP_INVALID;
    ch_buf_init(&text);
    render(r, &text);
    v = cj_parse((const char *)text.p, text.len, err, sizeof err);
    progs = cj_get(v, "programs");
    if (open_looker(&l, repo, r->run_dir) != 0)
        snprintf(r->verdict_error, sizeof r->verdict_error, "FileNotFoundError: %s", STOP_ICON);
    else if (!progs)
        snprintf(r->verdict_error, sizeof r->verdict_error, "ValueError: %s", err);
    for (i = 0; !r->verdict_error[0] && i < r->n; i++) {
        entry *e = r->prog[i];
        if (ch_cmp_program_verdict(e->key, &progs->items[i], e->contains, r->machine, look, NULL, &l, &e->v) != 0) {
            ch_cmp_verdict_free(&e->v);
            snprintf(r->verdict_error, sizeof r->verdict_error, "OSError: cannot read %.400s", l.bad);
            break;
        }
        e->has_verdict = 1;
        if (e->v.result > worst)
            worst = e->v.result;
    }
    r->verdict = r->verdict_error[0] || r->interrupted ? "INVALID" : ch_cmp_result_names[worst];
    ch_image_free(&l.icon);
    cj_free(v);
    ch_buf_free(&text);
}

static int read_scenarios(const char *repo, ch_cmp_scen *s);

/* the 'contains' text of the recipe entry a stored run's program came from, by today's scenario file */
static const char *recipe_text(const ch_cmp_scen *s, const char *scenario, const char *name)
{
    size_t i;
    for (i = 0; scenario && i < s->nboot; i++)
        if (strcmp(s->boot[i].scenario, scenario) == 0 && strcmp(s->boot[i].name, name) == 0)
            return s->boot[i].contains;
    return NULL;
}

static int verdict_only(const char *repo, const char *run_dir)
{
    char *path = ch_path_join(run_dir, "result.json"), err[128];
    ch_buf b, reasons;
    cj_value *v = NULL;
    const cj_value *progs;
    const char *machine;
    ch_cmp_scen scen;
    looker l;
    size_t i;
    ch_cmp_result worst;
    ch_buf_init(&b);
    ch_buf_init(&reasons);
    if (ch_read_file(path, &b) != 0 || !(v = cj_parse((const char *)b.p, b.len, err, sizeof err))) {
        fprintf(stderr, "cmprun: cannot read %s\n", path);
        return 1;
    }
    progs = cj_get(v, "programs");
    machine = cj_str(cj_get(v, "machine"));
    if (!progs || progs->type != CJ_OBJECT || !machine || open_looker(&l, repo, run_dir) != 0) {
        fprintf(stderr, "cmprun: %s: not a run record, or the stop icon is missing\n", path);
        return 1;
    }
    if (read_scenarios(repo, &scen) != 0)
        return 1;
    worst = progs->count ? CH_CMP_PASS : CH_CMP_INVALID;
    for (i = 0; i < progs->count; i++) {
        ch_cmp_verdict pv;
        if (ch_cmp_program_verdict(progs->keys[i], &progs->items[i],
                                   recipe_text(&scen, cj_str(cj_get(v, "scenario")), progs->keys[i]), machine,
                                   look, find_stored, &l, &pv) != 0) {
            fprintf(stderr, "cmprun: cannot read %s\n", l.bad);
            return 1;
        }
        reasons.len = 0;
        ch_cmp_reasons(&pv, &reasons);
        ch_buf_u8(&reasons, 0);
        printf("%-8s %-7s %s\n", progs->keys[i], ch_cmp_result_names[pv.result], (const char *)reasons.p);
        if (pv.result > worst)
            worst = pv.result;
        ch_cmp_verdict_free(&pv);
    }
    if (cj_get(v, "interrupted") && cj_get(v, "interrupted")->type == CJ_TRUE) {
        printf("interrupted by a signal\n");
        worst = CH_CMP_INVALID;
    }
    printf("VERDICT %s\n", ch_cmp_result_names[worst]);
    ch_image_free(&l.icon);
    ch_cmp_scen_free(&scen);
    cj_free(v);
    ch_buf_free(&b);
    ch_buf_free(&reasons);
    free(path);
    return worst == CH_CMP_PASS ? 0 : worst == CH_CMP_FAIL ? 1 : 2;
}

/* ------------------------------------------------------------- running */

/* "['<HD>', 'Test Programs']", as Python prints a list of names */
static void path_repr(ch_buf *b, const ch_cmp_step *st)
{
    size_t i;
    ch_buf_u8(b, '[');
    for (i = 0; i < st->nparts; i++) {
        const char *s = st->part[i];
        char q = strchr(s, '\'') && !strchr(s, '"') ? '"' : '\'';
        if (i)
            ch_buf_put(b, ", ", 2);
        ch_buf_u8(b, (uint8_t)q);
        for (; *s; s++) {
            if (*s == q || *s == '\\')
                ch_buf_u8(b, '\\');
            ch_buf_u8(b, (uint8_t)*s);
        }
        ch_buf_u8(b, (uint8_t)q);
    }
    ch_buf_u8(b, ']');
}

typedef struct {
    char msg[304];
    long count;
} seen_msg;

/* "changed A B N": 0 when the run's shots <prefix>_A and <prefix>_B differ in at least N pixels, else -1 with
 * the reason in g_unchanged: a step that did nothing on the screen must not end in PASS. */
static char g_unchanged[200];

static int changed(const char *run_dir, const ch_cmp_step *st, const char *prefix)
{
    ch_image img[2];
    char path[CMP_PATH + 160];
    long diff = 0, i, n;
    int k, ok = 0;
    g_unchanged[0] = 0;
    for (k = 0; k < 2; k++) {
        snprintf(path, sizeof path, "%s/screenshots/%s_%s.png", run_dir, prefix, st->part[k]);
        ok += load(path, &img[k]) == 0;
    }
    if (ok != 2 || img[0].w != img[1].w || img[0].h != img[1].h) {
        snprintf(g_unchanged, sizeof g_unchanged, "Unchanged: cannot compare %.60s with %.60s", st->part[0],
                 st->part[1]);
    } else {
        n = (long)img[0].w * img[0].h;
        for (i = 0; i < n; i++)
            diff += memcmp(img[0].rgb + 3 * i, img[1].rgb + 3 * i, 3) != 0;
        if (diff < st->n[0])
            snprintf(g_unchanged, sizeof g_unchanged, "Unchanged: %.60s and %.60s differ in %ld pixels, not %d",
                     st->part[0], st->part[1], diff, st->n[0]);
    }
    ch_image_free(&img[0]);
    ch_image_free(&img[1]);
    return g_unchanged[0] ? -1 : 0;
}

/* "shows SHOT FILE": 0 when the picture of compare/reference/FILE is on the shot, dark and light matching
 * exactly; else -1 with the reason in g_unchanged. "changed" alone accepts any other page or window. */
static int shows(const char *run_dir, const ch_cmp_step *st, const char *prefix)
{
    ch_image img, want;
    char path[CMP_PATH + 160];
    int x, y, ok;
    g_unchanged[0] = 0;
    snprintf(path, sizeof path, "%s/screenshots/%s_%s.png", run_dir, prefix, st->part[0]);
    ok = load(path, &img) == 0;
    snprintf(path, sizeof path, "%s/tests/b3_native_reference/compare/reference/%s", g_repo, st->part[1]);
    ok += load(path, &want) == 0;
    if (ok != 2)
        snprintf(g_unchanged, sizeof g_unchanged, "NotShown: cannot compare %.60s with %.60s", st->part[0],
                 st->part[1]);
    else if (!ch_screen_find(&img, &want, &x, &y))
        snprintf(g_unchanged, sizeof g_unchanged, "NotShown: %.60s does not show %.60s", st->part[0], st->part[1]);
    ch_image_free(&img);
    ch_image_free(&want);
    return g_unchanged[0] ? -1 : 0;
}

/* Runs one step and appends its record. 0, or -1 with the reason in cmp_error(). */
static int run_step(cmp_machine *m, const char *run_dir, const ch_cmp_step *st, const char *prefix,
                    cmp_list *record)
{
    struct timespec t0, t1;
    ch_buf label, out;
    ch_jsonw w;
    seen_msg *uniq = NULL;
    size_t nuniq = 0, i, k;
    long messages = 0, halts = 0;
    const char *msg;
    int halt;
    char dt[40];

    clock_gettime(CLOCK_MONOTONIC, &t0);
    if (st->op == CH_CMP_CHANGED ? changed(run_dir, st, prefix) != 0
        : st->op == CH_CMP_SHOWS ? shows(run_dir, st, prefix) != 0
                                 : m->ops->step(m, st, prefix) != 0)
        return -1;
    while (m->ops->event(m, &msg, &halt)) {
        messages++;
        if (halt) {
            halts++;
            continue;
        }
        for (i = 0; i < sizeof NOTABLE / sizeof NOTABLE[0] && !strstr(msg, NOTABLE[i]); i++) {
        }
        if (i == sizeof NOTABLE / sizeof NOTABLE[0])
            continue;
        for (k = 0; k < nuniq && strcmp(uniq[k].msg, msg) != 0; k++) {
        }
        if (k == nuniq) {
            uniq = (seen_msg *)ch_xrealloc(uniq, (nuniq + 1) * sizeof *uniq);
            snprintf(uniq[nuniq].msg, sizeof uniq[nuniq].msg, "%s", msg);
            uniq[nuniq++].count = 0;
        }
        uniq[k].count++;
    }
    clock_gettime(CLOCK_MONOTONIC, &t1);
    snprintf(dt, sizeof dt, "%.1f",
             (double)(t1.tv_sec - t0.tv_sec) + (double)(t1.tv_nsec - t0.tv_nsec) / 1e9);

    ch_buf_init(&label);
    ch_buf_put(&label, prefix, strlen(prefix));
    ch_buf_u8(&label, ':');
    ch_buf_put(&label, ch_cmp_op_names[st->op], strlen(ch_cmp_op_names[st->op]));
    if (st->op == CH_CMP_SHOT || st->op == CH_CMP_KEY || st->op == CH_CMP_OPEN) {
        ch_buf_u8(&label, ':');
        if (st->op == CH_CMP_OPEN)
            path_repr(&label, st);
        else
            ch_buf_put(&label, st->part[0], strlen(st->part[0]));
    }
    ch_buf_u8(&label, 0);
    ch_buf_init(&out);
    ch_jw_init(&w, &out);
    ch_jw_obj(&w);
    member(&w, "step", (const char *)label.p);
    ch_jw_key(&w, "dt");
    ch_jw_double(&w, strtod(dt, NULL));
    if (messages) {
        ch_jw_key(&w, "nub_messages");
        ch_jw_int(&w, messages);
        ch_jw_key(&w, "task_halts");
        ch_jw_int(&w, halts);
    }
    if (nuniq) {
        ch_jw_key(&w, "notable");
        ch_jw_arr(&w);
        for (k = 0; k < nuniq; k++) {
            char head[64], shown[161];
            ch_jw_obj(&w);
            ch_jw_key(&w, "msg");
            ch_jw_latin1(&w, uniq[k].msg, strlen(uniq[k].msg));
            ch_jw_key(&w, "count");
            ch_jw_int(&w, uniq[k].count);
            ch_jw_end_obj(&w);
            snprintf(head, sizeof head, "  NUB x%ld: ", uniq[k].count);
            snprintf(shown, sizeof shown, "%.160s", uniq[k].msg);
            cmp_say_latin1(head, shown);
        }
        ch_jw_end_arr(&w);
    }
    ch_jw_end_obj(&w);
    cmp_list_add(record, &out);
    ch_buf_free(&out);
    ch_buf_free(&label);
    free(uniq);
    return 0;
}

static int run_steps(cmp_machine *m, const char *run_dir, const ch_cmp_steps *s, const char *prefix,
                     cmp_list *record)
{
    size_t i;
    for (i = 0; i < s->n; i++)
        if ((!s->s[i].on || s->s[i].on == g_family) && run_step(m, run_dir, &s->s[i], prefix, record) != 0)
            return -1;
    return 0;
}

/* The entry for key; a key asked for twice keeps its place and starts again. */
static entry *new_entry(result *r, const char *key, const char *title)
{
    entry *e = NULL;
    size_t i;
    for (i = 0; i < r->n; i++)
        if (strcmp(r->prog[i]->key, key) == 0)
            e = r->prog[i];
    if (!e) {
        e = (entry *)ch_xmalloc(sizeof *e);
        r->prog = (entry **)ch_xrealloc(r->prog, (r->n + 1) * sizeof *r->prog);
        r->prog[r->n++] = e;
    } else {
        cmp_list_free(&e->steps);
        cmp_list_free(&e->files);
    }
    memset(e, 0, sizeof *e);
    e->key = key;
    e->title = title;
    return e;
}

static void free_entry(entry *e)
{
    cmp_list_free(&e->steps);
    cmp_list_free(&e->files);
    cmp_list_free(&e->disks);
    if (e->has_verdict)
        ch_cmp_verdict_free(&e->v);
    free(e);
}

static void failed(cmp_machine *m, entry *e)
{
    snprintf(e->error, sizeof e->error, "%s", g_unchanged[0] ? g_unchanged : m->ops->error(m));
    g_unchanged[0] = 0;
    cmp_say("  ERROR %s", e->error);
}

/* After the emulator has ended and before the disk can be deleted: damage the source image did not have. */
static void check_volume(const result *r, entry *e)
{
    char path[CMP_PATH + 32];
    size_t i;
    if (!e->stress_run[0]) /* no booted Copland session: no disk of ours to delete either */
        return;
    snprintf(path, sizeof path, "%s/scratch.img", e->stress_run);
    if (!ch_path_exists(path)) {
        if (e->completed) { /* nothing says the disk came through: the program does not count */
            e->completed = 0;
            snprintf(e->error, sizeof e->error, "the disk is gone after the run: no volume check");
            cmp_say("  ERROR %s", e->error);
        }
        return;
    }
    ch_vol_check_images(r->source_image, path, &e->volume);
    e->has_volume = 1;
    if (e->volume.ok)
        return;
    if (e->volume.error[0])
        cmp_say("  volume check: FAIL, %s", e->volume.error);
    else
        cmp_say("  volume check: FAIL, %lu problem(s) the source image did not have",
                (unsigned long)e->volume.n_new);
    for (i = 0; i < e->volume.n_lines; i++)
        cmp_say_latin1("    NEW: ", e->volume.lines[i]);
}

/* a program the run never reached is listed, so a shortened run cannot read as a short one */
static void not_run(entry *e)
{
    snprintf(e->error, sizeof e->error, "not run: the run was interrupted by a signal");
}

static void run_a01(cmp_machine *m, const char *kind, const ch_cmp_scen *s, char *const *keys, size_t n,
                    result *r)
{
    size_t i, k, notable;
    for (i = 0; i < n; i++) {
        const ch_cmp_program *p = ch_cmp_program_find(s, keys[i]);
        entry *e = new_entry(r, p->key, p->title);
        ch_cmp_steps open = { NULL, 1, 1 };
        char a01[80], a02[80];
        if (cmp_stop) {
            not_run(e);
            continue;
        }
        open.s = (ch_cmp_step *)&p->open;
        snprintf(a01, sizeof a01, "%s_a01", p->key);
        snprintf(a02, sizeof a02, "%s_a02", p->key);
        cmp_say("%s: %s: boot", kind, p->title);
        if (m->ops->boot(m, NULL, 0, &e->steps, e->stress_run, sizeof e->stress_run) == 0 &&
            run_steps(m, r->run_dir, &open, a01, &e->steps) == 0 && run_steps(m, r->run_dir, &p->first, a01, &e->steps) == 0 &&
            run_steps(m, r->run_dir, &open, a02, &e->steps) == 0 && run_steps(m, r->run_dir, &p->again, a02, &e->steps) == 0)
            e->completed = 1;
        else
            failed(m, e); /* the next program still runs; the error is part of the result */
        m->ops->shutdown(m);
        check_volume(r, e);
        for (k = 0, notable = 0; k < e->steps.n; k++) {
            const cj_value *v = cj_get(e->steps.v[k], "notable");
            notable += v && v->count;
        }
        cmp_say("%s: %s: done (%lu steps with notable nub output)", kind, p->title, (unsigned long)notable);
    }
}

static void run_generic(cmp_machine *m, const char *kind, const ch_cmp_scen *s, const char *sid,
                        char *const *only, size_t nonly, result *r)
{
    size_t i, k;
    for (i = 0; i < s->nboot; i++) {
        const ch_cmp_boot *b = &s->boot[i];
        cmp_install in[CH_CMP_EXTRAS];
        entry *e;
        if (strcmp(b->scenario, sid) != 0)
            continue;
        for (k = 0; k < nonly && strcmp(only[k], b->name) != 0; k++) {
        }
        if (nonly && k == nonly)
            continue;
        e = new_entry(r, b->name, b->name);
        e->contains = b->contains;
        if (cmp_stop) {
            not_run(e);
            continue;
        }
        for (k = 0; k < b->ninstall; k++) {
            in[k].asset = b->install[k].asset;
            in[k].folder = b->install[k].folder;
            in[k].new_name = b->install[k].new_name;
        }
        cmp_say("%s: %s %s: boot", kind, sid, b->name);
        if (m->ops->boot(m, in, b->ninstall, &e->steps, e->stress_run, sizeof e->stress_run) == 0 &&
            run_steps(m, r->run_dir, &b->steps, b->name, &e->steps) == 0)
            e->completed = 1;
        else
            failed(m, e);
        m->ops->shutdown(m);
        check_volume(r, e);
        if (b->nextract && !e->completed) {
            snprintf(e->extract_error, sizeof e->extract_error,
                     "skipped: the run did not complete (files on the disk would be a previous run's)");
            cmp_say("  extract skipped: run did not complete");
        } else if (b->nextract) {
            char dest[CMP_PATH], err[1024];
            snprintf(dest, sizeof dest, "%s/extracted", r->run_dir);
            if (cmp_extract(m->ops->disk_image(m), b->extract, b->nextract, b->contains, dest, &e->files, err,
                            sizeof err) != 0) {
                snprintf(e->extract_error, sizeof e->extract_error, "%s", err);
                cmp_say("  extract ERROR %s", err);
            } else {
                size_t any = 0; /* ':*:' lines are other places for the same file */
                for (k = 0; k < b->nextract; k++)
                    any += strncmp(b->extract[k], ":*:", 3) == 0;
                e->has_files = 1;
                if (!e->files.n)
                    cmp_say("  file: none found");
                else if (!any && e->files.n < b->nextract)
                    snprintf(e->extract_error, sizeof e->extract_error, "only %lu of %lu files are on the disk",
                             (unsigned long)e->files.n, (unsigned long)b->nextract);
            }
        }
        cmp_say("%s: %s %s: done", kind, sid, b->name);
    }
}

/* ------------------------------------------------------------- disks */

static void retain_disks(result *r, const char *policy)
{
    size_t i;
    char path[CMP_PATH + 32];
    struct stat st;
    for (i = 0; i < r->n; i++) {
        entry *e = r->prog[i];
        /* a damaged disk is the evidence: kept whatever --keep-disks says */
        int keep = strcmp(policy, "all") == 0 ||
                   (strcmp(policy, "failed") == 0 && !(e->has_verdict && e->v.result == CH_CMP_PASS)) ||
                   (e->has_volume && !e->volume.ok);
        ch_cst_retained d;
        ch_buf out;
        ch_jsonw w;
        e->has_disks = 1;
        if (!e->stress_run[0])
            continue;
        snprintf(path, sizeof path, "%s/scratch.img", e->stress_run);
        ch_cst_retain_disk(path, keep, &d);
        if (!d.rec.present)
            continue;
        ch_buf_init(&out);
        ch_jw_init(&w, &out);
        ch_jw_obj(&w);
        member(&w, "disk", d.rec.disk);
        member(&w, "sha256", d.rec.sha256);
        ch_jw_key(&w, "size");
        ch_jw_int(&w, (long long)d.rec.size);
        if (d.rec.kept)
            member(&w, "kept", d.rec.kept);
        if (d.rec.note)
            member(&w, "note", d.rec.note);
        if (d.rec.deleted) {
            ch_jw_key(&w, "deleted");
            ch_jw_bool(&w, 1);
        }
        if (d.rec.error)
            member(&w, "error", d.rec.error);
        ch_jw_end_obj(&w);
        cmp_list_add(&e->disks, &out);
        ch_buf_free(&out);
    }
    snprintf(path, sizeof path, "%s/copland_source.img", r->run_dir);
    if (stat(path, &st) == 0 && S_ISREG(st.st_mode) && ch_sha256_path(path, r->source_sha) == 0) {
        r->has_source = 1;
        r->source_size = (long long)st.st_size;
        unlink(path);
    }
}

/* ------------------------------------------------------------- scenarios and the command line */

static int read_scenarios(const char *repo, ch_cmp_scen *s)
{
    char *path = ch_path_join(repo, SCENARIO_FILE), err[256];
    ch_buf b;
    int rc = -1;
    ch_buf_init(&b);
    memset(s, 0, sizeof *s);
    if (ch_read_file(path, &b) != 0)
        fprintf(stderr, "cmprun: cannot read %s\n", path);
    else if ((rc = ch_cmp_scen_parse(s, (const char *)b.p, b.len, err, sizeof err)) != 0)
        fprintf(stderr, "cmprun: %s: %s\n", path, err);
    ch_buf_free(&b);
    free(path);
    return rc;
}

static void dump_step(const char *ctx, const char *sub, const ch_cmp_step *st)
{
    size_t i;
    int nn = st->op == CH_CMP_DRAG ? 4 : st->op == CH_CMP_CLICK || st->op == CH_CMP_SETTLE ? 2
             : st->op == CH_CMP_WAIT || st->op == CH_CMP_CHANGED                           ? 1
                                                                                           : 0;
    printf("%s%s%s\t%s%s", ctx, *sub ? "." : "", sub,
           st->on == CH_CMP_COPLAND ? "copland " : st->on == CH_CMP_REF ? "ref " : "", ch_cmp_op_names[st->op]);
    for (i = 0; i < (size_t)nn; i++)
        printf("\t%d", st->n[i]);
    for (i = 0; i < st->nparts; i++)
        printf("%s%s", i ? "|" : "\t", st->part[i]);
    putchar('\n');
}

/* every step list, expanded (--dump-scenarios) */
static void dump(const ch_cmp_scen *s)
{
    size_t i, k;
    for (i = 0; i < s->nprog; i++) {
        const ch_cmp_program *p = &s->prog[i];
        printf("program\t%s\t%s\n", p->key, p->title);
        dump_step(p->key, "open", &p->open);
        for (k = 0; k < p->first.n; k++)
            dump_step(p->key, "first", &p->first.s[k]);
        for (k = 0; k < p->again.n; k++)
            dump_step(p->key, "again", &p->again.s[k]);
    }
    printf("order\t");
    for (i = 0; i < s->nprog; i++)
        printf("%s%s", i ? "," : "", s->prog[i].key);
    putchar('\n');
    for (i = 0; i < s->nboot; i++) {
        const ch_cmp_boot *b = &s->boot[i];
        char ctx[160];
        snprintf(ctx, sizeof ctx, "%s.%s", b->scenario, b->name);
        printf("boot\t%s\n", ctx);
        for (k = 0; k < b->ninstall; k++)
            printf("%s\tinstall\t%s\t%s\t%s\n", ctx, b->install[k].asset, b->install[k].folder,
                   b->install[k].new_name ? b->install[k].new_name : "");
        for (k = 0; k < b->nextract; k++)
            printf("%s\textract\t%s\n", ctx, b->extract[k]);
        for (k = 0; k < b->steps.n; k++)
            dump_step(ctx, "", &b->steps.s[k]);
    }
}

static void usage(FILE *out)
{
    fprintf(out,
"cmprun — run the B3 comparison scenarios on one machine\n"
"\n"
"Usage: cmprun --machine copland_<m> --scenario <id> [options]\n"
"       cmprun --verdict-only <run dir>\n"
"       cmprun montage <run dir>... [--out DIR] [--prefix P] [--scale F]\n"
"       cmprun point refppc|ref68k X Y [click|double|down|up|none] [VIAX VIAY]\n"
"       cmprun menu TITLE_X ITEM_Y   (the 7.5.5 PPC reference, running)\n"
"  --machine <m>        refppc, ref68k, copland_pm7500, copland_pmg3dt, copland_pm7100, ...\n"
"  --model <name>       named Power Macintosh model: machine, CPU and clock\n"
"  --ram-mb <n>         Copland RAM (default 128)\n"
"  --scenario <id>      A-01, A-02, A-03 .. or X-..\n"
"  --programs <a,b>     A-01/02: program keys; other scenarios: recipe entry names (default: all)\n"
"  --copland-image <f>  Copland image with the test programs (default build/compare/b4/)\n"
"  --keep-disks <p>     post-run disks to keep: failed (default), all or none\n"
"  --verdict-only <dir> print the verdict of a finished run\n"
"  --dump-scenarios     print the expanded step lists\n"
"Exit status: 0 PASS, 1 FAIL, 2 INVALID or a wrong command line.\n"
"Limits: a picture is compared only where the recipe has a 'changed' or 'shows' step; a pointer step\n"
"proves only the mouse, and a guest that hangs after the last compared picture still passes. 'shows'\n"
"asks for menu titles, a dialog or the Finder's icon, not for the whole window: a wrong drawing beside\n"
"it passes, and so does a program still running behind the Finder. Not checked at all: which resource\n"
"list A-06 opens, the reopened HyperCard field on screen (its file is searched), which menu or window\n"
"X-MENUS, X-MN and X-MENUCMD bring up, Show Balloons, that the H after Tab does anything in X-TS (the\n"
"file is already selected), and on 7.5.5 X-TS's dialog and selection, A-03's reopened rectangle,\n"
"X-RE2's type names and "
"MacDraw's rectangle beyond 'something changed'. A probe log is checked for its first words only, not\n"
"for what follows. Look at the pictures.\n");
}

static void bad_usage(const char *fmt, ...)
{
    va_list ap;
    fprintf(stderr, "cmprun: ");
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputs(" (see --help)\n", stderr);
    exit(2);
}

/* "./a//b/" -> "a/b", as str(Path(...)) writes a path */
static char *tidy(const char *p)
{
    char *out = (char *)ch_xmalloc(strlen(p) + 2), *o = out;
    if (*p == '/')
        *o++ = '/';
    while (*p) {
        size_t n;
        p += strspn(p, "/");
        n = strcspn(p, "/");
        if (n && !(n == 1 && *p == '.')) {
            if (o > out && o[-1] != '/')
                *o++ = '/';
            memcpy(o, p, n);
            o += n;
        }
        p += n;
    }
    if (o == out)
        *o++ = '.';
    *o = 0;
    return out;
}

int main(int argc, char **argv)
{
    const char *machine = NULL, *model = NULL, *scenario = NULL, *verdict_dir = NULL, *image = NULL;
    const char *keep = "failed", *programs = NULL, *sid, *slot, *cpu = NULL;
    double cpu_mhz = 0;
    long ram_mb = 128;
    int i, rc, dump_only = 0, a01, ref;
    char *repo, **keys = NULL, *list_copy = NULL, *p;
    size_t nkeys = 0, k;
    static ch_cmp_scen scen;
    static result r;
    cmp_config cfg;
    cmp_machine *m;
    const ch_emu_machine *em;
    char run_dir[CMP_PATH], ts[32], *runs, *default_image = NULL, *image_arg = NULL, slot_text[32] = "";
    struct sigaction sa;
    ch_buf out;
    char *path;

    ch_set_progname("cmprun");
    if (argc > 1 && strcmp(argv[1], "montage") == 0) {
        repo = ch_find_repo();
        i = cmp_montage(repo, argc - 2, argv + 2);
        free(repo);
        return i;
    }
    if (argc > 1 && (strcmp(argv[1], "point") == 0 || strcmp(argv[1], "menu") == 0)) {
        repo = ch_find_repo();
        i = cmp_point(repo, argc - 2, argv + 2, argv[1][0] == 'm');
        free(repo);
        return i;
    }
    for (i = 1; i < argc; i++) {
        const char *a = argv[i], *eq = strchr(a, '='), *v;
        char name[64];
        snprintf(name, sizeof name, "%.*s", eq ? (int)(eq - a) : (int)strlen(a), a);
        if (strcmp(name, "--help") == 0 || strcmp(name, "-h") == 0) {
            usage(stdout);
            return 0;
        }
        if (strcmp(name, "--dump-scenarios") == 0) {
            dump_only = 1;
            continue;
        }
        v = eq ? eq + 1 : i + 1 < argc ? argv[++i] : NULL;
        if (!v)
            bad_usage("%s needs a value, or is unknown", name);
        if (strcmp(name, "--machine") == 0) {
            machine = v;
        } else if (strcmp(name, "--model") == 0) {
            model = v;
        } else if (strcmp(name, "--scenario") == 0) {
            scenario = v;
        } else if (strcmp(name, "--verdict-only") == 0) {
            verdict_dir = v;
        } else if (strcmp(name, "--programs") == 0) {
            programs = v;
        } else if (strcmp(name, "--copland-image") == 0) {
            image = v;
        } else if (strcmp(name, "--keep-disks") == 0) {
            if (strcmp(v, "failed") != 0 && strcmp(v, "all") != 0 && strcmp(v, "none") != 0)
                bad_usage("--keep-disks takes failed, all or none, not '%s'", v);
            keep = v;
        } else if (strcmp(name, "--ram-mb") == 0) {
            char *end;
            ram_mb = strtol(v, &end, 10);
            if (!*v || *end || ram_mb < 0 || ram_mb > 65536)
                bad_usage("bad value '%s' for %s", v, name);
        } else if (strcmp(name, "--copland-overrides") == 0) {
            if (*v)
                bad_usage("--copland-overrides is not ported; use run_compare.py");
        } else {
            bad_usage("unknown argument '%s'", name);
        }
    }
    repo = ch_find_repo();
    if (verdict_dir) {
        rc = verdict_only(repo, verdict_dir);
        free(repo);
        return rc;
    }
    if (read_scenarios(repo, &scen) != 0)
        return 1;
    if (dump_only) {
        dump(&scen);
        ch_cmp_scen_free(&scen);
        free(repo);
        return 0;
    }

    if (model) {
        const ch_emu_model *mm = ch_emu_model_find(model);
        static char board[48];
        if (!mm)
            bad_usage("unknown model '%s'", model);
        cpu = mm->cpu;
        cpu_mhz = mm->mhz;
        snprintf(board, sizeof board, "copland_%s", mm->machine);
        if (!machine)
            machine = board;
    }
    if (!machine || !scenario)
        bad_usage("--machine (or --model) and --scenario are required");
    ref = strcmp(machine, "ref68k") == 0 || strcmp(machine, "refppc") == 0;
    em = strncmp(machine, "copland_", 8) == 0 ? ch_emu_machine_find(machine + 8) : NULL;
    if (!ref && !em)
        bad_usage("unknown --machine '%s'", machine);
    a01 = strcmp(scenario, "A-01") == 0 || strcmp(scenario, "A-02") == 0;
    if (!a01 && !ch_cmp_has_scenario(&scen, scenario))
        bad_usage("unknown --scenario '%s'", scenario);
    sid = a01 ? "A-01_02" : scenario;

    /* --programs, or every program (A-01/02) or every recipe entry */
    if (programs) {
        list_copy = ch_xstrdup(programs);
        for (p = strtok(list_copy, ","); p; p = strtok(NULL, ",")) {
            keys = (char **)ch_xrealloc(keys, (nkeys + 1) * sizeof *keys);
            keys[nkeys++] = p;
        }
        if (!nkeys)
            bad_usage("--programs holds no name");
    } else if (a01) {
        for (k = 0; k < scen.nprog; k++) {
            keys = (char **)ch_xrealloc(keys, (nkeys + 1) * sizeof *keys);
            keys[nkeys++] = (char *)scen.prog[k].key;
        }
    }
    for (k = 0; a01 && k < nkeys; k++)
        if (!ch_cmp_program_find(&scen, keys[k]))
            bad_usage("unknown program '%s'", keys[k]);
    for (k = 0; !a01 && k < nkeys; k++) {
        size_t b;
        for (b = 0; b < scen.nboot && (strcmp(scen.boot[b].scenario, sid) || strcmp(scen.boot[b].name, keys[k])); b++) {
        }
        if (b == scen.nboot)
            bad_usage("unknown program '%s'", keys[k]);
    }

    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal; /* no SA_RESTART: waits must notice the flag */
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
    sigaction(SIGQUIT, &sa, NULL);
    signal(SIGPIPE, SIG_IGN);

    /* in an emulator slot the folder carries the slot, so parallel runs cannot collide */
    slot = getenv("COPLAND_EMU_SLOT");
    if (slot) {
        slot += strspn(slot, " \t\n");
        if (*slot)
            snprintf(slot_text, sizeof slot_text, "_slot%.*s", (int)strcspn(slot, " \t\n"), slot);
    }
    runs = ch_path_join(repo, "build/compare/runs");
    stamp("%Y%m%d_%H%M%S", ts, sizeof ts);
    snprintf(run_dir, sizeof run_dir, "%s/%s_%s_%s%s", runs, ts, sid, machine, slot_text);
    if (ch_mkdirs(runs) != 0 || mkdir(run_dir, 0777) != 0)
        ch_die("cannot create %s: %s", run_dir, strerror(errno));
    free(runs);
    {
        char *shots = ch_path_join(run_dir, "screenshots");
        if (ch_mkdirs(shots) != 0)
            ch_die("cannot create %s", shots);
        free(shots);
    }
    if (image)
        image_arg = tidy(image); /* a reference machine only records it */
    if (em) {
        if (!image) {
            char rel[96];
            snprintf(rel, sizeof rel, "build/compare/b4/copland_b4_programs_%s.img",
                     em->family == CH_EMU_GOSSAMER ? "pmg3dt" : em->family == CH_EMU_PDM ? "pm7100" : "pm7500");
            default_image = ch_path_join(repo, rel);
        }
        if (!ch_path_exists(image ? image_arg : default_image)) {
            fprintf(stderr,
                    "FileNotFoundError: %s not found; build it with tools/scripts/hfs_sets.sh programs (see "
                    "PROGRAMS_IMAGE_FOR in compare/machines.py)\n",
                    image ? image_arg : default_image);
            return 1;
        }
    }

    g_repo = repo;
    g_family = em ? CH_CMP_COPLAND : CH_CMP_REF;
    memset(&cfg, 0, sizeof cfg);
    cfg.machine = em ? em->name : machine;
    cfg.repo = repo;
    cfg.run_dir = run_dir;
    cfg.image = image ? image_arg : default_image;
    r.source_image = cfg.image;
    cfg.cpu = cpu;
    cfg.cpu_mhz = cpu_mhz;
    cfg.ram_mb = ram_mb;
    m = g_machine = em ? cmp_copland_new(&cfg) : cmp_ref_new(&cfg);
    g_pid = getpid();
    if (atexit(at_exit) != 0)
        ch_die("atexit failed");

    r.scenario = sid;
    r.machine = machine;
    r.model = model;
    r.ram_mb = ram_mb;
    r.run_dir = run_dir;
    r.image = image_arg;
    stamp("%Y-%m-%d %H:%M:%S", r.started, sizeof r.started);
    if (image_arg && ch_sha256_path(image_arg, r.image_sha) != 0)
        r.image_sha[0] = 0;
    ch_cst_git(repo, r.commit, r.branch, &r.dirty);
    cmp_say("run dir %s", run_dir);

    if (a01)
        run_a01(m, machine, &scen, keys, nkeys, &r);
    else
        run_generic(m, machine, &scen, sid, keys, nkeys, &r);

    stamp("%Y-%m-%d %H:%M:%S", r.finished, sizeof r.finished);
    r.interrupted = cmp_stop != 0;
    run_verdict(&r, repo);
    retain_disks(&r, keep);
    ch_buf_init(&out);
    render(&r, &out);
    ch_buf_u8(&out, '\n');
    path = ch_path_join(run_dir, "result.json");
    if (ch_write_file_atomic(path, out.p, out.len) != 0)
        ch_die("cannot write %s: %s", path, strerror(errno));
    for (k = 0; k < r.n; k++) {
        const entry *e = r.prog[k];
        ch_buf why;
        ch_buf_init(&why);
        if (e->has_verdict)
            ch_cmp_reasons(&e->v, &why);
        ch_buf_u8(&why, 0);
        cmp_say("%s: %s %s", e->key, e->has_verdict ? ch_cmp_result_names[e->v.result] : "?", (const char *)why.p);
        ch_buf_free(&why);
    }
    cmp_say("VERDICT %s  result: %s", r.verdict, path);
    rc = strcmp(r.verdict, "PASS") == 0 ? 0 : strcmp(r.verdict, "FAIL") == 0 ? 1 : 2;
    if (fflush(stdout) != 0)
        rc = 1;
    /* nothing may be left for the leak checker */
    for (k = 0; k < r.n; k++)
        free_entry(r.prog[k]);
    free(r.prog);
    at_exit();
    ch_cmp_scen_free(&scen);
    ch_buf_free(&out);
    free(path);
    free(keys);
    free(list_copy);
    free(default_image);
    free(image_arg);
    free(repo);
    return rc;
}
