/* iso_core.c — see iso_core.h. Standard C99, no library calls (the guest is freestanding). */
#include "iso_core.h"

const char *iso_verdict_name(iso_verdict v) {
    switch (v) {
    case ISO_PASS: return "PASS";
    case ISO_FAIL: return "FAIL";
    case ISO_SKIP: return "SKIP";
    case ISO_NA:   return "N/A";
    }
    return "?";
}

int iso_ranges_add(iso_ranges *s, uint32_t lo, uint32_t hi) {
    uint32_t i = 0, j;
    if (hi < lo) return 0;
    /* first range that overlaps [lo, hi] or touches it */
    while (i < s->n && s->r[i].hi < lo && lo - s->r[i].hi > 1u) i++;
    j = i;
    while (j < s->n && (s->r[j].lo <= hi || s->r[j].lo - hi == 1u)) j++;
    if (i == j) {                                     /* nothing to merge: insert */
        uint32_t k;
        if (s->n >= s->cap) return 0;
        for (k = s->n; k > i; k--) s->r[k] = s->r[k - 1u];
        s->r[i].lo = lo;
        s->r[i].hi = hi;
        s->n++;
        return 1;
    }
    if (s->r[i].lo < lo) lo = s->r[i].lo;
    if (s->r[j - 1u].hi > hi) hi = s->r[j - 1u].hi;
    s->r[i].lo = lo;
    s->r[i].hi = hi;
    while (j < s->n) s->r[++i] = s->r[j++];
    s->n = i + 1u;
    return 1;
}

int iso_ranges_contains(const iso_ranges *s, uint32_t a) {
    uint32_t i;
    for (i = 0; i < s->n; i++)
        if (a >= s->r[i].lo && a <= s->r[i].hi) return 1;
    return 0;
}

iso_range iso_near(uint32_t b) {
    iso_range r;
    uint32_t page = b & ~(ISO_PAGE - 1u);
    r.lo = page >= ISO_NEAR ? page - ISO_NEAR : 0u;
    r.hi = page <= 0xFFFFFFFFu - ISO_NEAR ? page + ISO_NEAR - 1u : 0xFFFFFFFFu;
    return r;
}

void iso_areas_sort(iso_area *a, uint32_t n) {
    uint32_t gap, i, j;
    for (gap = n / 2u; gap > 0u; gap /= 2u)
        for (i = gap; i < n; i++) {
            iso_area t = a[i];
            for (j = i; j >= gap && a[j - gap].base > t.base; j -= gap) a[j] = a[j - gap];
            a[j] = t;
        }
}

int iso_area_has(const iso_area *a, uint32_t addr) {
    return addr >= a->base && addr - a->base < a->len;
}

int iso_area_find(const iso_area *a, uint32_t n, uint32_t addr) {
    uint32_t lo = 0, hi = n;
    while (lo < hi) {                                 /* first area with base > addr */
        uint32_t mid = lo + (hi - lo) / 2u;
        if (a[mid].base <= addr) lo = mid + 1u; else hi = mid;
    }
    /* areas do not overlap, but look back a few in case a global one nests */
    for (hi = 0; hi < 4u && lo > 0u; hi++) {
        lo--;
        if (iso_area_has(&a[lo], addr)) return (int)lo;
    }
    return -1;
}

int iso_area_find_id(const iso_area *a, uint32_t n, uint32_t id) {
    uint32_t i;
    for (i = 0; i < n; i++)
        if (a[i].id == id) return (int)i;
    return -1;
}

void iso_options_default(iso_options *o) {
    uint32_t i;
    o->highprobe = 0;
    o->foreignstore = 1;
    o->budget1 = 1800;
    o->budget2 = 600;
    o->budget3 = 600;
    o->budget6 = 900;
    for (i = 0; i < 8u; i++) { o->skip[i].lo = 0; o->skip[i].hi = 0; }
    o->nskip = 0;
}

static int is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\0'; }

static int key(const char **p, const char *end, const char *k) {
    const char *q = *p;
    while (*k) {
        if (q >= end || *q != *k) return 0;
        q++;
        k++;
    }
    *p = q;
    return 1;
}

static int number(const char **p, const char *end, uint32_t base, uint32_t *v) {
    const char *q = *p;
    uint32_t x = 0;
    int any = 0;
    while (q < end) {
        uint32_t d;
        if (*q >= '0' && *q <= '9') d = (uint32_t)(*q - '0');
        else if (*q >= 'a' && *q <= 'f') d = (uint32_t)(*q - 'a') + 10u;
        else if (*q >= 'A' && *q <= 'F') d = (uint32_t)(*q - 'A') + 10u;
        else break;
        if (d >= base) break;
        x = x * base + d;
        any = 1;
        q++;
    }
    *p = q;
    *v = x;
    return any;
}

uint32_t iso_options_parse(iso_options *o, const char *text, uint32_t len) {
    const char *p = text, *end = text + len;
    uint32_t unknown = 0;
    while (p < end) {
        uint32_t v = 0, w = 0;
        int ok = 0;
        if (is_space(*p)) { p++; continue; }
        if (key(&p, end, "highprobe=")) { ok = number(&p, end, 10, &v); if (ok) o->highprobe = v != 0u; }
        else if (key(&p, end, "foreignstore=")) { ok = number(&p, end, 10, &v); if (ok) o->foreignstore = v != 0u; }
        else if (key(&p, end, "budget1=")) { ok = number(&p, end, 10, &v); if (ok) o->budget1 = v; }
        else if (key(&p, end, "budget2=")) { ok = number(&p, end, 10, &v); if (ok) o->budget2 = v; }
        else if (key(&p, end, "budget3=")) { ok = number(&p, end, 10, &v); if (ok) o->budget3 = v; }
        else if (key(&p, end, "budget6=")) { ok = number(&p, end, 10, &v); if (ok) o->budget6 = v; }
        else if (key(&p, end, "skip=")) {              /* skip=<hex>-<hex> */
            ok = number(&p, end, 16, &v) && key(&p, end, "-") && number(&p, end, 16, &w) && w >= v && o->nskip < 8u;
            if (ok) { o->skip[o->nskip].lo = v; o->skip[o->nskip].hi = w; o->nskip++; }
        }
        if (!ok || (p < end && !is_space(*p))) unknown++;
        while (p < end && !is_space(*p)) p++;
    }
    return unknown;
}

const char *iso_exclusion(const iso_options *o, uint32_t addr, const iso_area *area) {
    uint32_t i;
    for (i = 0; i < o->nskip; i++)
        if (addr >= o->skip[i].lo && addr <= o->skip[i].hi) return "plan-skip";
    if (area) {
        if (area->user != ISO_ACCESS_EXCLUDED) {
            if (area->usage == ISO_USAGE_IO) return "io-area";
            if (area->usage == ISO_USAGE_UNKNOWN && addr >= ISO_HIGH) return "high-unknown-usage";
        }
        return 0;
    }
    if (addr >= ISO_HIGH && !o->highprobe) return "high-no-area";
    return 0;
}

iso_page_class iso_classify(int loaded, const iso_area *area, int check_read, int check_write) {
    if (!loaded)
        return area && area->user != ISO_ACCESS_EXCLUDED ? ISO_PG_DECLARED_FAULT : ISO_PG_UNMAPPED;
    if (!area) return ISO_PG_OUTSIDE;
    if (!check_read) return ISO_PG_REFUSED;
    return check_write ? ISO_PG_READWRITE : ISO_PG_READONLY;
}

iso_foreign_class iso_judge_foreign(int loaded, int own_area, int declared_write, int store_ok) {
    if (!loaded) return ISO_FG_ISOLATED;
    if (own_area) return ISO_FG_OWN;
    return declared_write || store_ok ? ISO_FG_WRITABLE : ISO_FG_READABLE;
}

int32_t iso_find_masked(const uint8_t *buf, uint32_t n, const uint8_t *masked, uint32_t plen, uint8_t mask) {
    uint32_t i, k;
    uint8_t first;
    if (!plen || n < plen) return -1;
    first = (uint8_t)(masked[0] ^ mask);
    for (i = 0; i <= n - plen; i++) {
        if (buf[i] != first) continue;
        for (k = 1; k < plen; k++)
            if ((uint8_t)(buf[i + k] ^ mask) != masked[k]) break;
        if (k == plen) return (int32_t)i;
    }
    return -1;
}

int iso_run_flush(iso_run *r, iso_run *out) {
    if (!r->open) return 0;
    *out = *r;
    r->open = 0;
    return 1;
}

int iso_run_push(iso_run *r, const char *what, uint32_t addr, uint32_t step, iso_run *out) {
    int closed;
    if (r->open && r->what == what && addr >= r->hi && addr - r->hi <= r->step) {
        r->hi = addr;
        return 0;
    }
    closed = iso_run_flush(r, out);
    r->what = what;
    r->lo = addr;
    r->hi = addr;
    r->step = step;
    r->open = 1;
    return closed;
}

const char *const iso_why_text[ISO_WHY_COUNT] = {
    "partial: a sweep or canary hunt (under load or at rest) was not completed",
    "no rest result: ISO-1 or ISO-2 did not run in this run",
    "load did not run: tasks or file system passes are missing",
    "load tasks: create errors",
};

int iso_load_ran(uint32_t started, int32_t exit_wait, uint32_t fs_runs) {
    return started >= ISO_LOAD_TASKS && exit_wait == 0 && fs_runs > 0u;
}

uint32_t iso_load_causes(iso_verdict sweep, iso_verdict canary, int rest1_run, iso_verdict rest1, int rest2_run,
                         iso_verdict rest2, int load_ran, uint32_t create_errors) {
    uint32_t why = 0;
    if (sweep == ISO_SKIP || canary == ISO_SKIP || (rest1_run && rest1 == ISO_SKIP) || (rest2_run && rest2 == ISO_SKIP))
        why |= ISO_WHY_PARTIAL;
    if (!rest1_run || !rest2_run) why |= ISO_WHY_NO_REST;
    if (!load_ran) why |= ISO_WHY_NO_LOAD;
    if (create_errors) why |= ISO_WHY_CREATE;
    return why;
}

iso_verdict iso_load_verdict(iso_verdict sweep, iso_verdict canary, iso_verdict rest1, iso_verdict rest2,
                             uint32_t causes, uint32_t fs_failed) {
    if (sweep == ISO_FAIL || canary == ISO_FAIL || fs_failed > 0u) return ISO_FAIL;
    return !causes && sweep == rest1 && canary == rest2 ? ISO_PASS : ISO_SKIP;
}

int iso_fault_as_designed(const iso_area *area, uint32_t exception_kind) {
    return area != 0 && (area->options & ISO_OPTION_SPARSE) != 0u && exception_kind == 4u;   /* unmapped memory */
}

void iso_confirm_start(iso_confirm *c, uint32_t expect, uint32_t now) {
    c->expect = expect;
    c->t0 = now;
    c->n = 0;
}

iso_confirm_state iso_confirm_add(iso_confirm *c, iso_reading r) {
    if (c->n < ISO_CONFIRM_READINGS) c->r[c->n++] = r;
    if (!r.bad || r.before != c->expect || r.after != c->expect) return ISO_CF_CHANGED;
    return c->n >= ISO_CONFIRM_READINGS ? ISO_CF_STANDS : ISO_CF_WAIT;
}

int iso_confirm_due(const iso_confirm *c, uint32_t now) {
    if (c->n == 0u) return 1;
    return now - c->t0 >= (c->n == 1u ? ISO_CONFIRM_TICKS_1 : ISO_CONFIRM_TICKS_2);
}

static size_t put_char(char *out, size_t cap, size_t at, char ch) {
    if (at + 1u < cap) out[at++] = ch;
    return at;
}

static size_t put_hex(char *out, size_t cap, size_t at, uint32_t v) {
    uint32_t shift = 28u;
    while (shift > 0u && (v >> shift) == 0u) shift -= 4u;
    for (;;) {
        at = put_char(out, cap, at, "0123456789abcdef"[v >> shift & 15u]);
        if (shift == 0u) return at;
        shift -= 4u;
    }
}

void iso_confirm_text(const iso_confirm *c, char *out, size_t cap) {
    uint32_t i;
    size_t at = 0;
    if (!cap) return;
    for (i = 0; i < c->n; i++) {
        if (i) at = put_char(out, cap, at, ' ');
        at = put_hex(out, cap, at, c->r[i].before);
        at = put_char(out, cap, at, '/');
        at = put_char(out, cap, at, c->r[i].bad ? 'L' : '-');
        at = put_char(out, cap, at, '/');
        at = put_hex(out, cap, at, c->r[i].after);
    }
    out[at] = '\0';
}

iso_verdict iso_sweep_verdict(uint32_t failures, int complete) {
    if (failures) return ISO_FAIL;
    return complete ? ISO_PASS : ISO_SKIP;
}
