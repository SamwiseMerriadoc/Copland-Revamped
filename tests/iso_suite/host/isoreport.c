/* isoreport.c — see isoreport.h. Standard C99 only. */
#include "isoreport.h"

#include "coplandhost/json.h"

#include <stdlib.h>
#include <string.h>

static int add_line(iso_log *log, const char *s, size_t len) {
    size_t i;
    char *copy;
    for (i = 0; i < log->n; i++)
        if (strlen(log->line[i]) == len && memcmp(log->line[i], s, len) == 0) return 0;
    if (log->n == log->cap) {
        size_t cap = log->cap ? log->cap * 2u : 256u;
        char **grown = (char **)realloc(log->line, cap * sizeof *grown);
        if (!grown) return -1;
        log->line = grown;
        log->cap = cap;
    }
    copy = (char *)malloc(len + 1u);
    if (!copy) return -1;
    memcpy(copy, s, len);
    copy[len] = '\0';
    log->line[log->n++] = copy;
    return 0;
}

int iso_log_add(iso_log *log, const char *text, size_t len) {
    size_t i = 0;
    while (i + 4u <= len) {
        size_t end;
        if (len - i >= 9u && memcmp(text + i, "SUITE END", 9) == 0) log->suite_end = 1;
        if (memcmp(text + i, "ISO|", 4) != 0) { i++; continue; }
        end = i;
        while (end < len && text[end] != '"' && text[end] != '\\' && text[end] != '\r' && text[end] != '\n' &&
               text[end] != '\0')
            end++;
        if (end - i >= 15u && memcmp(text + i, "ISO|FIND|ISO-", 13) == 0 && text[i + 13] >= '1' &&
            text[i + 13] <= '0' + ISO_TESTS)
            log->finds[text[i + 13] - '0']++;
        if (add_line(log, text + i, end - i) != 0) return -1;
        i = end;
    }
    return 0;
}

void iso_log_free(iso_log *log) {
    size_t i;
    for (i = 0; i < log->n; i++) free(log->line[i]);
    free(log->line);
    log->line = NULL;
    log->n = log->cap = 0;
    log->suite_end = 0;
    memset(log->finds, 0, sizeof log->finds);
}

int iso_field(const char *record, int k, char *out, size_t cap) {
    const char *p = record, *e;
    size_t n;
    while (k > 0) {
        p = strchr(p, '|');
        if (!p) return 0;
        p++;
        k--;
    }
    e = strchr(p, '|');
    n = e ? (size_t)(e - p) : strlen(p);
    if (!cap) return 0;
    if (n >= cap) n = cap - 1u;
    memcpy(out, p, n);
    out[n] = '\0';
    return 1;
}

static int is_kind(const char *record, const char *kind) {
    char f[16];
    return iso_field(record, 1, f, sizeof f) && strcmp(f, kind) == 0;
}

iso_verdict iso_log_verdict(const iso_log *log, int t, int *found) {
    iso_verdict v = ISO_SKIP;
    char name[8];
    size_t i;
    snprintf(name, sizeof name, "ISO-%d", t);
    *found = 0;
    for (i = 0; i < log->n; i++) {
        char test[8], word[8];
        iso_verdict got = ISO_SKIP;
        if (!is_kind(log->line[i], "RESULT") || !iso_field(log->line[i], 2, test, sizeof test) ||
            strcmp(test, name) != 0 || !iso_field(log->line[i], 3, word, sizeof word))
            continue;
        if (strcmp(word, "PASS") == 0) got = ISO_PASS;
        else if (strcmp(word, "FAIL") == 0) got = ISO_FAIL;
        else if (strcmp(word, "N/A") == 0) got = ISO_NA;
        if (!*found || v != ISO_FAIL) v = got;
        *found = 1;
    }
    /* a FAIL finding fails its test even if the result line was lost */
    for (i = 0; i < log->n; i++) {
        char test[8], level[8];
        if (is_kind(log->line[i], "FIND") && iso_field(log->line[i], 2, test, sizeof test) && strcmp(test, name) == 0 &&
            iso_field(log->line[i], 3, level, sizeof level) && strcmp(level, "FAIL") == 0) {
            v = ISO_FAIL;
            *found = 1;
        }
    }
    return v;
}

/* ------------------------------------------------------------------ which runs may be merged */
static void copy_string(char *out, size_t cap, const cj_value *v) {
    const char *s = cj_str(v);
    snprintf(out, cap, "%s", s ? s : "");
}

void iso_meta_read(iso_meta *meta, const char *text, size_t len) {
    char err[128];
    cj_value *doc;
    const cj_value *p, *ram;
    memset(meta, 0, sizeof *meta);
    doc = cj_parse(text, len, err, sizeof err);
    if (!doc) return;
    p = cj_get(doc, "provenance");
    if (p) {
        meta->present = 1;
        copy_string(meta->machine, sizeof meta->machine, cj_get(doc, "machine"));
        copy_string(meta->disk, sizeof meta->disk, cj_get(p, "source_image_sha256"));
        copy_string(meta->runner, sizeof meta->runner, cj_get(p, "runner_sha256"));
        copy_string(meta->rom, sizeof meta->rom, cj_get(p, "rom_sha256"));
        copy_string(meta->emulator, sizeof meta->emulator, cj_get(p, "emulator_sha256"));
        ram = cj_get(doc, "ram_mb");
        if (ram && ram->type == CJ_NUMBER && ram->number > 0) meta->ram_mb = (unsigned long)ram->number;
    }
    cj_free(doc);
}

static int differ(const char *what, const char *a, const char *b, char *out, size_t cap) {
    if (a[0] && strcmp(a, b) == 0) return 0;
    snprintf(out, cap, "the %s differs or is not recorded: '%s' and '%s'", what, a, b);
    return 1;
}

int iso_meta_differs(const iso_meta *a, const iso_meta *b, char *out, size_t cap) {
    if (!a->present || !b->present) {
        snprintf(out, cap, "a file is not a cst_report.json with provenance, so the machine and disk are unknown");
        return 1;
    }
    if (differ("machine", a->machine, b->machine, out, cap) || differ("disk hash", a->disk, b->disk, out, cap) ||
        differ("ISO Runner hash", a->runner, b->runner, out, cap) || differ("ROM hash", a->rom, b->rom, out, cap) ||
        differ("emulator hash", a->emulator, b->emulator, out, cap))
        return 1;
    if (a->ram_mb != b->ram_mb) {
        snprintf(out, cap, "the amount of RAM differs: %lu MB and %lu MB", a->ram_mb, b->ram_mb);
        return 1;
    }
    return 0;
}

/* ------------------------------------------------------------------ areas and ranges */
typedef struct {
    unsigned long space, base, len, user, priv, usage, options;
    char id[16], owner[16], access[16];
} rec_area;
typedef struct { rec_area *a; size_t n; } area_list;
typedef struct { unsigned long lo, hi; } span;

static unsigned long hex(const char *s) { return strtoul(s, NULL, 16); }

static int parse_area(const char *line, rec_area *a) {
    char f[11][16];
    int k;
    for (k = 0; k < 11; k++)
        if (!iso_field(line, k + 2, f[k], sizeof f[k])) return 0;
    a->space = hex(f[0]);
    snprintf(a->id, sizeof a->id, "%s", f[1]);
    a->base = hex(f[2]);
    a->len = hex(f[3]);
    a->user = hex(f[4]);
    a->priv = hex(f[5]);
    a->usage = hex(f[6]);
    a->options = hex(f[7]);
    snprintf(a->owner, sizeof a->owner, "%s", f[9]);
    snprintf(a->access, sizeof a->access, "%s", f[10]);
    return 1;
}

/* the cooperative and global space identifiers, from the runner's first NOTE */
static int spaces_of(const iso_log *log, unsigned long *me, unsigned long *global) {
    size_t i;
    for (i = 0; i < log->n; i++) {
        char text[96];
        if (is_kind(log->line[i], "NOTE") && iso_field(log->line[i], 2, text, sizeof text) &&
            sscanf(text, "space=%lx global=%lx", me, global) == 2)
            return 1;
    }
    return 0;
}

/* records of the given kind; cooperative_only keeps the areas of the cooperative and global spaces */
static int areas_add(area_list *list, const iso_log *log, const char *kind, int cooperative_only) {
    unsigned long me = 0, global = 0;
    size_t i;
    if (cooperative_only && !spaces_of(log, &me, &global)) return 0;
    for (i = 0; i < log->n; i++) {
        rec_area a;
        rec_area *grown;
        if (!is_kind(log->line[i], kind) || !parse_area(log->line[i], &a)) continue;
        if (cooperative_only && a.space != me && a.space != global) continue;
        grown = (rec_area *)realloc(list->a, (list->n + 1u) * sizeof *grown);
        if (!grown) return -1;
        list->a = grown;
        list->a[list->n++] = a;
    }
    return 0;
}

static const rec_area *area_at(const area_list *list, unsigned long addr) {
    size_t i;
    for (i = 0; i < list->n; i++)
        if (addr >= list->a[i].base && addr - list->a[i].base < list->a[i].len) return &list->a[i];
    return NULL;
}

/* Every sampled address of a finding lies in a sparse area. A range on 64 KiB bounds came from the
 * 64 KiB grid and is checked at those samples: the gaps between areas fall between them. */
static int all_sparse(const area_list *list, span s) {
    unsigned long step = (s.lo & 0xFFFFul) == 0 && (s.hi & 0xFFFFul) == 0xFFFFul ? 0x10000ul : 0x1000ul;
    unsigned long a = s.lo;
    for (;;) {
        const rec_area *ar = area_at(list, a);
        if (!ar || !(ar->options & ISO_OPTION_SPARSE)) return 0;
        if (s.hi - a < step) return 1;
        a += step;
    }
}

static int by_lo(const void *x, const void *y) {
    const span *a = (const span *)x, *b = (const span *)y;
    if (a->lo != b->lo) return a->lo < b->lo ? -1 : 1;
    if (a->hi != b->hi) return a->hi < b->hi ? -1 : 1;
    return 0;
}

/* prints sorted ranges; three or more of one length at one distance make one line */
static void print_joined(span *s, size_t n, FILE *out) {
    size_t i = 0;
    qsort(s, n, sizeof *s, by_lo);
    while (i < n) {
        size_t j = i + 1u;
        if (j < n && s[j].hi - s[j].lo == s[i].hi - s[i].lo && s[j].lo > s[i].lo) {
            unsigned long step = s[j].lo - s[i].lo;
            while (j < n && s[j].hi - s[j].lo == s[i].hi - s[i].lo && s[j].lo - s[j - 1u].lo == step) j++;
            if (j - i >= 3u) {
                fprintf(out, "    %08lx-%08lx every %lx bytes to %08lx (%lu ranges)\n", s[i].lo, s[i].hi, step,
                        s[j - 1u].lo, (unsigned long)(j - i));
                i = j;
                continue;
            }
        }
        fprintf(out, "    %08lx-%08lx\n", s[i].lo, s[i].hi);
        i++;
    }
}

/* ------------------------------------------------------------------ findings */
typedef struct { char test[8], level[8], what[96]; span s; } finding;

static int parse_find(const char *line, finding *f) {
    char lo[16], hi[16];
    if (!is_kind(line, "FIND") || !iso_field(line, 2, f->test, sizeof f->test) ||
        !iso_field(line, 3, f->level, sizeof f->level) || !iso_field(line, 4, lo, sizeof lo) ||
        !iso_field(line, 5, hi, sizeof hi) || !iso_field(line, 6, f->what, sizeof f->what))
        return 0;
    f->s.lo = hex(lo);
    f->s.hi = hex(hi);
    return 1;
}

/* the runner prints at most 100 finding lines per sweep; its totals note says how many there were */
static unsigned long reports_counted(const iso_log *log, const char *test) {
    size_t i;
    char head[24];
    snprintf(head, sizeof head, "%s totals:", test);
    for (i = 0; i < log->n; i++) {
        char text[200];
        const char *p;
        if (!is_kind(log->line[i], "NOTE") || !iso_field(log->line[i], 2, text, sizeof text) ||
            strncmp(text, head, strlen(head)) != 0)
            continue;
        p = strstr(text, " report=");
        if (p) return strtoul(p + 8, NULL, 10);
    }
    return 0;
}

/* whether the runner held back finding lines: its own NOTE says so; a runner without that NOTE printed
 * exactly 100 and counted more reports */
static int truncated(const iso_log *log, int t) {
    char test[8], head[48];
    size_t i;
    snprintf(test, sizeof test, "ISO-%d", t);
    snprintf(head, sizeof head, "%s finding lines not printed:", test);
    for (i = 0; i < log->n; i++) {
        char text[96];
        if (is_kind(log->line[i], "NOTE") && iso_field(log->line[i], 2, text, sizeof text) &&
            strncmp(text, head, strlen(head)) == 0)
            return 1;
    }
    return log->finds[t] >= 100u && reports_counted(log, test) > 100ul;
}

/* findings grouped by (test, level, text); declared-but-faulted pages of sparse areas are named as designed */
static int print_findings(const iso_log *log, const area_list *areas, FILE *out) {
    finding *f = NULL;
    span *s = NULL;
    char *done = NULL;
    size_t i, j, n = 0;
    int t, designed, header = 0, rc = -1;
    for (i = 0; i < log->n; i++) n += (size_t)is_kind(log->line[i], "FIND");
    f = (finding *)calloc(n + 1u, sizeof *f);
    s = (span *)calloc(n + 1u, sizeof *s);
    done = (char *)calloc(n + 1u, 1);
    if (!f || !s || !done) goto out_free;
    for (i = 0, n = 0; i < log->n; i++)
        if (parse_find(log->line[i], &f[n])) n++;
    for (designed = 0; designed < 2; designed++) {
        int first = 1;
        for (i = 0; i < n; i++) done[i] = 0;
        for (i = 0; i < n; i++) {
            size_t m = 0;
            if (done[i]) continue;
            for (j = i; j < n; j++) {
                int d = strcmp(f[j].what, ISO_WHAT_DECLFAULT) == 0 && all_sparse(areas, f[j].s);
                if (strcmp(f[j].test, f[i].test) != 0 || strcmp(f[j].level, f[i].level) != 0 ||
                    strcmp(f[j].what, f[i].what) != 0 || d != designed)
                    continue;
                done[j] = 1;
                if (f[j].s.hi) s[m++] = f[j].s;          /* 0-0: a finding with no address */
            }
            if (!done[i]) continue;
            if (first)
                fprintf(out, designed ? "\nAS DESIGNED: not-present pages of sparse areas (allocated on demand; not findings)\n"
                                      : "\nFINDINGS\n");
            first = 0;
            fprintf(out, "  %s %s: %s\n", f[i].test, designed ? "DESIGN" : f[i].level, f[i].what);
            print_joined(s, m, out);
        }
    }
    for (t = 1; t <= ISO_TESTS; t++) {
        char test[8];
        snprintf(test, sizeof test, "ISO-%d", t);
        if (!truncated(log, t)) continue;
        if (!header++) fprintf(out, "\n");
        fprintf(out, "  %s: the finding list is cut off after 100 lines (%lu reports counted); the others are not in this log\n",
                test, reports_counted(log, test));
    }
    rc = 0;
out_free:
    free(f);
    free(s);
    free(done);
    return rc;
}

/* ------------------------------------------------------------------ plain sections */
static void print_kind(const iso_log *log, const char *kind, const char *title, FILE *out) {
    size_t i, n = 0;
    for (i = 0; i < log->n; i++) {
        const char *body;
        if (!is_kind(log->line[i], kind)) continue;
        body = log->line[i] + 5u + strlen(kind);
        /* progress lines are for finding a hang, in the log */
        if (strstr(body, " grid at ") || strstr(body, " boundary at ") || strncmp(body, "ISO-5 sample ", 13) == 0)
            continue;
        if (!n++) fprintf(out, "\n%s\n", title);
        fprintf(out, "  %s\n", body);
    }
}

static void print_areas(const iso_log *log, FILE *out) {
    area_list list = { NULL, 0 };
    size_t i;
    if (areas_add(&list, log, "AREA", 0) != 0 || !list.n) { free(list.a); return; }
    fprintf(out, "\nAREAS (access: r a probe loaded, - faulted, ? neither recorded; w declared writable)\n"
                 "  space    area     range              user priv usage options owner access\n");
    for (i = 0; i < list.n; i++) {
        const rec_area *a = &list.a[i];
        fprintf(out, "  %-8lx %-8s %08lx-%08lx  %-4lu %-4lu %-5lu %-7lx %-5s %s\n", a->space, a->id, a->base,
                (a->base + (a->len ? a->len - 1u : 0u)) & 0xFFFFFFFFul, a->user, a->priv, a->usage, a->options,
                a->owner, a->access);
    }
    free(list.a);
}

/* ------------------------------------------------------------------ verdicts over all runs */
static int rank(iso_verdict v) { return v == ISO_FAIL ? 3 : v == ISO_PASS ? 2 : v == ISO_NA ? 1 : 0; }

static iso_verdict merged(const iso_input *in, int n, int t, int *found) {
    iso_verdict v = ISO_SKIP;
    int i;
    *found = 0;
    for (i = 0; i < n; i++) {
        int f;
        iso_verdict got = iso_log_verdict(&in[i].log, t, &f);
        if (!f) continue;
        if (!*found || rank(got) > rank(v)) v = got;
        *found = 1;
    }
    return v;
}

/* ------------------------------------------------------------------ ISO-6 against the pass at rest */
/* the runner's two NOTE lines of a load pass */
typedef struct { unsigned long started, errors, runs, failed; long wait; } load_note;

static int note_load(const iso_log *log, load_note *out) {
    size_t i;
    for (i = 0; i < log->n; i++) {
        char text[200];
        unsigned long counter;
        if (is_kind(log->line[i], "NOTE") && iso_field(log->line[i], 2, text, sizeof text) &&
            sscanf(text, "ISO-6 load: tasks started=%lu create errors=%lu exit wait=%ld counter=%lu; CST-13 runs=%lu failed=%lu",
                   &out->started, &out->errors, &out->wait, &counter, &out->runs, &out->failed) == 6)
            return 1;
    }
    return 0;
}

static int note_sweeps(const iso_log *log, iso_verdict *sweep, iso_verdict *canary) {
    size_t i;
    for (i = 0; i < log->n; i++) {
        char text[200], s1[8], s2[8];
        if (is_kind(log->line[i], "NOTE") && iso_field(log->line[i], 2, text, sizeof text) &&
            sscanf(text, "ISO-6 sweep=%7s canary=%7s", s1, s2) == 2) {
            *sweep = strncmp(s1, "PASS", 4) == 0 ? ISO_PASS : strncmp(s1, "FAIL", 4) == 0 ? ISO_FAIL : ISO_SKIP;
            *canary = strncmp(s2, "PASS", 4) == 0 ? ISO_PASS : strncmp(s2, "FAIL", 4) == 0 ? ISO_FAIL : ISO_SKIP;
            return 1;
        }
    }
    return 0;
}

/* What the load NOTE of every run says against ISO-6, whatever that run's own result line says (runners
 * before this rule passed a load with failed file system passes). */
static void apply_load_notes(const iso_input *in, int n, iso_verdict *six, int *six_found, FILE *out) {
    int i;
    for (i = 0; i < n; i++) {
        load_note note;
        if (!note_load(&in[i].log, &note)) continue;
        if (note.failed > 0u) {
            fprintf(out, "\nISO-6 FAIL (run %d): " ISO_FSFAIL_TEXT "\n", i + 1, (unsigned)note.failed, (unsigned)note.runs);
            *six = ISO_FAIL;
            *six_found = 1;
        }
        if (note.errors > 0u) {
            fprintf(out, "\nISO-6 SKIP (run %d): %s (%lu)\n", i + 1, iso_why_text[3], note.errors);
            if (!*six_found || *six != ISO_FAIL) *six = ISO_SKIP;
            *six_found = 1;
        }
    }
}

static int same_area(const rec_area *a, const rec_area *b) {
    return a->base == b->base && a->len == b->len && a->user == b->user && a->priv == b->priv &&
           a->usage == b->usage && a->options == b->options;
}

static int list_has(const area_list *list, const rec_area *a) {
    size_t i;
    for (i = 0; i < list->n; i++)
        if (same_area(&list->a[i], a)) return 1;
    return 0;
}

static void list_only(const area_list *a, const area_list *b, const char *which, FILE *out) {
    size_t i;
    for (i = 0; i < a->n; i++)
        if (!list_has(b, &a->a[i]))
            fprintf(out, "    only %s: area %s %08lx len %lx user %lu options %lx (not compared, not a failure)\n",
                    which, a->a[i].id, a->a[i].base, a->a[i].len, a->a[i].user, a->a[i].options);
}

static int has_find(const iso_log *log, const char *test, span s) {
    size_t i;
    for (i = 0; i < log->n; i++) {
        finding f;
        if (parse_find(log->line[i], &f) && strcmp(f.test, test) == 0 && f.s.lo == s.lo && f.s.hi == s.hi) return 1;
    }
    return 0;
}

/* Differences of the report-level findings, one direction. Returns how many of them count. */
static int diff_finds(const iso_log *from, const char *from_test, const iso_log *to, const char *to_test,
                      const char *which, const area_list *rest, const area_list *load, FILE *out) {
    size_t i;
    int counted = 0;
    for (i = 0; i < from->n; i++) {
        finding f;
        const rec_area *a;
        const char *why;
        if (!parse_find(from->line[i], &f) || strcmp(f.test, from_test) != 0 || has_find(to, to_test, f.s)) continue;
        a = area_at(rest, f.s.lo);
        if (!a) a = area_at(load, f.s.lo);
        if (all_sparse(rest, f.s) || (load->n && all_sparse(load, f.s)))
            why = "sparse area: which pages are present depends on what was allocated";
        else if (a && load->n && (!list_has(rest, a) || !list_has(load, a)))
            why = "the area exists in one run only";
        else {
            why = "DIFFERS in an area that is not sparse";
            counted++;
        }
        fprintf(out, "    only %s: %08lx-%08lx, %s\n", which, f.s.lo, f.s.hi, why);
    }
    return counted;
}

/* Decides ISO-6 when no run could by itself. Returns the verdict and prints every rule it applied. */
static iso_verdict compare_load(const iso_input *in, int n, iso_verdict so_far, FILE *out) {
    int i, l = -1, r = -1, ran, f1 = 0, f2 = 0, counted;
    load_note note = { 0, 0, 0, 0, 0 };
    iso_verdict sweep = ISO_SKIP, canary = ISO_SKIP, rest1, rest2;
    area_list rest = { NULL, 0 }, load = { NULL, 0 };
    uint32_t why;
    size_t k, shared = 0;
    iso_verdict v = ISO_SKIP;
    for (i = 0; i < n; i++) {
        int f;
        (void)iso_log_verdict(&in[i].log, 1, &f);
        if (f && r < 0) r = i;
        if (l < 0 && note_load(&in[i].log, &note) && note_sweeps(&in[i].log, &sweep, &canary)) l = i;
    }
    if (l < 0) return so_far;                    /* no load pass anywhere */
    rest1 = merged(in, n, 1, &f1);
    rest2 = merged(in, n, 2, &f2);
    ran = iso_load_ran((uint32_t)note.started, (int32_t)note.wait, (uint32_t)note.runs);
    why = iso_load_causes(sweep, canary, f1, rest1, f2, rest2, ran, (uint32_t)note.errors);
    fprintf(out, "\nISO-6 COMPARISON (load pass: run %d; pass at rest: %s)\n", l + 1, r >= 0 ? "see below" : "none");
    if (r >= 0) fprintf(out, "  ISO-1 at rest: run %d\n", r + 1);
    fprintf(out, "  load pass: sweep %s, canary %s, load ran: %s\n", iso_verdict_name(sweep), iso_verdict_name(canary),
            ran ? "yes" : "no");
    for (i = 0; i < ISO_WHY_COUNT; i++)
        if (why >> i & 1u) fprintf(out, "  not comparable, %s\n", i == 1 ? "no rest result: ISO-1 or ISO-2 is in none of the runs"
                                                                          : iso_why_text[i]);
    if (sweep == ISO_FAIL || canary == ISO_FAIL || rest1 == ISO_FAIL || rest2 == ISO_FAIL) return ISO_FAIL;
    if (why || r < 0) return ISO_SKIP;
    if (areas_add(&rest, &in[r].log, "AREA", 1) != 0 || areas_add(&load, &in[l].log, "LAREA", 1) != 0) goto done;
    if (load.n) {
        for (k = 0; k < rest.n; k++) shared += (size_t)list_has(&load, &rest.a[k]);
        fprintf(out, "  rule: areas with the same base, length, access, usage and options are compared (%lu);\n"
                     "  an area that only one run has is listed and is not a failure:\n", (unsigned long)shared);
        list_only(&rest, &load, "at rest", out);
        list_only(&load, &rest, "under load", out);
    } else
        fprintf(out, "  areas NOT compared: the load run has no area list (ISO Runner without LAREA records). Both\n"
                     "  sweeps passed, so each found every readable page inside an allowing area of its own run.\n"
                     "  The findings are compared line by line, against the area list at rest.\n");
    fprintf(out, "  rule: a reported address in one run only fails ISO-6, unless its area is sparse or in one run only\n");
    counted = diff_finds(&in[r].log, "ISO-1", &in[l].log, "ISO-6", "at rest", &rest, &load, out);
    counted += diff_finds(&in[l].log, "ISO-6", &in[r].log, "ISO-1", "under load", &rest, &load, out);
    if (truncated(&in[r].log, 1) || truncated(&in[l].log, 6)) {
        fprintf(out, "  the finding lists are cut off at 100 lines: only the printed ones were compared\n");
        v = counted ? ISO_SKIP : ISO_PASS;
    } else
        v = counted ? ISO_FAIL : ISO_PASS;
done:
    free(rest.a);
    free(load.a);
    return v;
}

int iso_report(const iso_input *in, int n, FILE *out) {
    int i, t, fail = 0, incomplete = 0, ended = 1, seven = 0, isolation = 0;
    iso_verdict six = ISO_SKIP;
    int six_found = 0;
    area_list all = { NULL, 0 };
    char why[256];
    if (n < 1) return 3;
    for (i = 1; i < n; i++)
        if (iso_meta_differs(&in[0].meta, &in[i].meta, why, sizeof why)) {
            fprintf(out, "isoreport: not merged: %s and %s: %s\n", in[0].name, in[i].name, why);
            return 3;
        }
    for (i = 0; i < n; i++)
        if (areas_add(&all, &in[i].log, "AREA", 1) != 0) { free(all.a); return 3; }
    for (i = 0; i < n; i++) {
        const iso_log *log = &in[i].log;
        fprintf(out, "\n=== run %d: %s\n", i + 1, in[i].name);
        if (in[i].meta.present)
            fprintf(out, "  machine %s, %lu MB, disk %.16s, ISO Runner %.16s\n", in[i].meta.machine,
                    in[i].meta.ram_mb, in[i].meta.disk, in[i].meta.runner);
        print_areas(log, out);
        print_kind(log, "COVER", "COVERAGE (test|from|to|state)", out);
        print_kind(log, "SPARSE", "SPARSE AREAS (test|area|base|length|options|probes)", out);
        if (print_findings(log, &all, out) != 0) { free(all.a); return 3; }
        print_kind(log, "CONFIRM", "CONFIRMED FINDINGS (test|address|STANDS|what|area before/probe/area after, at 0, 1 and 5 s)", out);
        print_kind(log, "CHANGED", "CHANGED WHILE TESTING (test|address|area|base|length|what; not failures)", out);
        print_kind(log, "COST", "PROBE COST", out);
        print_kind(log, "CASE", "SERVER REQUESTS (test|case|verdict|statuses|what was sent: outcome)", out);
        print_kind(log, "NOTE", "NOTES", out);
        if (!log->suite_end) { ended = 0; fprintf(out, "\n  this run did not reach SUITE END\n"); }
    }
    free(all.a);
    six = merged(in, n, 6, &six_found);
    if (six_found && six == ISO_SKIP && n > 0) six = compare_load(in, n, six, out);
    apply_load_notes(in, n, &six, &six_found, out);
    fprintf(out, "\nRESULTS over %d run%s\n", n, n == 1 ? "" : "s");
    /* ISO-7 is a run of its own: it is listed when a run began it, and ISO-1 to ISO-6 are then listed only
     * when a run has a result of one of them. */
    for (i = 0; i < n; i++) {
        int f;
        size_t k;
        for (k = 0; k < in[i].log.n; k++)
            if (strcmp(in[i].log.line[k], "ISO|BEGIN|ISO-7") == 0) seven = 1;
        (void)iso_log_verdict(&in[i].log, 7, &f);
        if (f) seven = 1;
        for (t = 1; t <= 6; t++) {
            (void)iso_log_verdict(&in[i].log, t, &f);
            if (f) isolation = 1;
        }
    }
    if (six_found) isolation = 1;
    for (t = 1; t <= ISO_TESTS; t++) {
        int found;
        iso_verdict v;
        if (t == 7 ? !seven : seven && !isolation) continue;
        v = merged(in, n, t, &found);
        if (t == 6 && six_found) { v = six; found = 1; }
        fprintf(out, "  ISO-%d %s\n", t, found ? iso_verdict_name(v) : "SKIP (no result)");
        if (found && v == ISO_FAIL) fail = 1;
        if (!found || v == ISO_SKIP) incomplete = 1;
    }
    return fail ? 1 : incomplete || !ended ? 2 : 0;
}
