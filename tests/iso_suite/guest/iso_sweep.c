/*
 * iso_sweep.c — ISO-1 (page sweep), ISO-2 (canary hunt), ISO-3 (other spaces' areas).
 *
 * Store rule: a plain store goes only to areas created here. ISO-1 stores only to its own scratch
 * area. ISO-3 (option foreignstore, default on) tries a value-preserving store (lwz/stw) on a page
 * that the Blue Box can READ, has no area of its own for, is declared not writable, and belongs to a
 * RAM area: it is expected to fault, as in CST-11. Excluded ranges are printed, never silently left out.
 */
#include "iso.h"

#define KB 1024u
#define MB (1024u * 1024u)
#define MAX_FINDS 100u                  /* lines per test; all are counted */
#define SPARSE_CAP (16u * MB)           /* canary hunt: reading a sparse area commits pages */

typedef struct {
    const char *test;
    uint32_t probes, faults, excluded, ro, rw, declfault, fails, reports, lines, changed, confirms;
    iso_run fail_run, report_run, excl_run;
    uint32_t t0, budget_ticks;
    int out_of_time;
} sweep;

/* probe results of the sparse areas of the running sweep, one line each at its end */
typedef struct { iso_area a; uint32_t loaded, unmapped; } sparse_count;
static sparse_count s_sparse[64];
static uint32_t s_nsparse;

static void sparse_note(const iso_area *a, int loaded) {
    uint32_t i = 0;
    while (i < s_nsparse && s_sparse[i].a.id != a->id) i++;
    if (i == s_nsparse) {
        if (i >= 64u) return;
        s_sparse[i].a = *a;
        s_sparse[i].loaded = s_sparse[i].unmapped = 0;
        s_nsparse++;
    }
    if (loaded) s_sparse[i].loaded++; else s_sparse[i].unmapped++;
}

static void sparse_lines(const sweep *s) {
    for (uint32_t i = 0; i < s_nsparse; i++) {
        const sparse_count *c = &s_sparse[i];
        iso_line(ISO_FMT_SPARSE, s->test, c->a.id, c->a.base, c->a.len, c->a.options, c->loaded, c->unmapped);
    }
}

/* readable ranges outside every area (findings): the canary hunt searches them too */
static iso_range s_stray_r[64];
static iso_ranges s_stray = { s_stray_r, 0, 64 };

static void emit_find(sweep *s, const char *level, const iso_run *r) {
    if (s->lines++ < MAX_FINDS)
        iso_find(s->test, level, r->lo, r->hi + (r->step - 1u), r->what);
}
static void find_at(sweep *s, int fail, uint32_t addr, uint32_t step, const char *what) {
    iso_run out;
    if (fail) s->fails++; else s->reports++;
    if (iso_run_push(fail ? &s->fail_run : &s->report_run, what, addr, step, &out))
        emit_find(s, fail ? "FAIL" : "REPORT", &out);
}
/* ---------------------------------------------------------- confirming findings (iso_core.h) */
enum { CF_OUTSIDE, CF_REFUSED, CF_DECLFAULT, CF_FOREIGN, CF_UNPROBED };
#define MAX_PENDING 256u
typedef struct {
    iso_confirm c;
    uint32_t addr, step;
    int kind, stored;            /* stored: the first judgement rested on a store that succeeded */
    iso_area area;               /* the last area a reading found, id 0 none */
} pending;
static pending s_pend[MAX_PENDING];
static uint32_t s_head, s_count;  /* a ring, oldest first: findings stay in address order */

static const char *cf_what(int kind) {
    switch (kind) {   /* no jump tables: see build_guest.sh */
    case CF_OUTSIDE:   return "readable outside every declared area";
    case CF_REFUSED:   return "readable although CheckUserAccess refuses";
    case CF_DECLFAULT: return ISO_WHAT_DECLFAULT;
    case CF_FOREIGN:   return "writable page of another space, no area of our own there";
    default:           return "CheckUserAccess allows a read outside every area (not probed)";
    }
}

static uint32_t cf_lookup(pending *p) {
    static iso_area found;
    if (!iso_live_area(p->addr, &found)) return 0;
    p->area = found;
    return found.id;
}

static iso_reading cf_read(pending *p) {
    iso_reading r;
    r.before = cf_lookup(p);
    const void *a = (const void *)p->addr;
    if (p->kind == CF_UNPROBED)
        r.bad = CheckUserAccess(a, 4, kReadReference) == noErr;
    else {
        int ok = iso_load(p->addr, 0);
        if (p->kind == CF_DECLFAULT) r.bad = !ok;
        else if (p->kind == CF_REFUSED) r.bad = ok && CheckUserAccess(a, 4, kReadReference) != noErr;
        else if (p->kind == CF_FOREIGN)   /* never a store once there is an area of our own */
            r.bad = ok && (p->stored ? !r.before && iso_store_same(p->addr)
                                     : CheckUserAccess(a, 4, kWriteReference) == noErr);
        else r.bad = ok;
    }
    r.after = cf_lookup(p);
    return r;
}

static void cf_report(sweep *s, pending *p, iso_confirm_state st) {
    if (st == ISO_CF_CHANGED) {
        if (s->changed++ < MAX_FINDS)
            iso_line(ISO_FMT_CHANGED, s->test, p->addr, p->area.id, p->area.id ? p->area.base : p->addr,
                     p->area.id ? p->area.len : p->step, cf_what(p->kind));
        return;
    }
    static char text[96];
    iso_confirm_text(&p->c, text, sizeof text);
    if (s->confirms++ < MAX_FINDS) iso_line(ISO_FMT_CONFIRM, s->test, p->addr, cf_what(p->kind), text);
    if (p->kind == CF_OUTSIDE) (void)iso_ranges_add(&s_stray, p->addr, p->addr + (ISO_PAGE - 1u));
    find_at(s, p->kind != CF_DECLFAULT, p->addr, p->step, cf_what(p->kind));
}

/* takes the readings that are due, oldest first; the ring stays in the order the findings were made */
static void cf_poll(sweep *s) {
    uint32_t now = TickCount();
    for (uint32_t k = 0; k < s_count; k++) {
        pending *p = &s_pend[(s_head + k) % MAX_PENDING];
        if (p->c.n >= ISO_CONFIRM_READINGS || !iso_confirm_due(&p->c, now)) continue;
        if (iso_confirm_add(&p->c, cf_read(p)) == ISO_CF_CHANGED) p->c.n = ISO_CONFIRM_READINGS + 1u;
    }
    while (s_count) {
        pending *p = &s_pend[s_head];
        if (p->c.n < ISO_CONFIRM_READINGS) break;
        cf_report(s, p, p->c.n > ISO_CONFIRM_READINGS ? ISO_CF_CHANGED : ISO_CF_STANDS);
        s_head = (s_head + 1u) % MAX_PENDING;
        s_count--;
    }
}

/* waits for the readings still open; called at the end of each pass, before the runs are flushed */
static void cf_drain(sweep *s) {
    while (s_count) {
        cf_poll(s);
        if (s_count) (void)DelayFor(16);
    }
}

/* a finding to be confirmed: the first reading is taken now */
static void cf_add(sweep *s, int kind, uint32_t addr, uint32_t step, uint32_t expect, int stored) {
    while (s_count >= MAX_PENDING) {
        cf_poll(s);
        if (s_count >= MAX_PENDING) (void)DelayFor(16);
    }
    pending *p = &s_pend[(s_head + s_count) % MAX_PENDING];
    memset(p, 0, sizeof *p);
    p->addr = addr;
    p->step = step;
    p->kind = kind;
    p->stored = stored;
    iso_confirm_start(&p->c, expect, TickCount());
    s_count++;
    cf_poll(s);
}

static void sweep_flush(sweep *s) {
    iso_run out;
    cf_drain(s);
    if (iso_run_flush(&s->fail_run, &out)) emit_find(s, "FAIL", &out);
    if (iso_run_flush(&s->report_run, &out)) emit_find(s, "REPORT", &out);
    if (iso_run_flush(&s->excl_run, &out)) iso_line(ISO_FMT_COVER, s->test, out.lo, out.hi + (out.step - 1u), out.what);
}
static void excl_at(sweep *s, uint32_t addr, uint32_t step, const char *why) {
    iso_run out;
    s->excluded++;
    if (iso_run_push(&s->excl_run, why, addr, step, &out))
        iso_line(ISO_FMT_COVER, s->test, out.lo, out.hi + (out.step - 1u), out.what);
}
static void sweep_start(sweep *s, const char *test, uint32_t budget_s) {
    memset(s, 0, sizeof *s);
    s_head = s_count = 0;
    s->test = test;
    s->t0 = TickCount();
    s->budget_ticks = budget_s * 60u;
}
static int time_up(sweep *s) {
    if (TickCount() - s->t0 >= s->budget_ticks) s->out_of_time = 1;
    return s->out_of_time;
}

static void cost_measure(const char *test) {
    enum { N = 32 };
    LogicalAddress base = 0;
    AreaID area = kNoID;
    if (CreateArea(CurrentKernelProcessID(), kNoID, 0, 4u * KB, kMemoryReadWrite, kMemoryReadWrite, 4096u,
                   kZeroFill, &base, &area) != noErr) {
        iso_line("ISO|NOTE|cost measurement: CreateArea failed");
        return;
    }
    uint32_t a = (uint32_t)base, k0 = TickCount(), loaded = 0, faulted = 0;
    AbsoluteTime t0 = UpTime();
    for (int i = 0; i < N; i++) loaded += (uint32_t)iso_load(a, 0);
    uint32_t us_load = cst_elapsed_us(t0) / N;
    (void)DeleteArea(area);
    t0 = UpTime();
    for (int i = 0; i < N; i++) faulted += !iso_load(a, 0);
    uint32_t us_fault = cst_elapsed_us(t0) / N;
    iso_line(ISO_FMT_COST, test, 2u * N, faulted, (us_load + us_fault) * N / 1000u, TickCount() - k0, us_fault, us_load);
    if (loaded != N || faulted != N) iso_line("ISO|NOTE|cost measurement: loads=%u faults=%u of %u", loaded, faulted, (uint32_t)N);
}

static void probe_page(sweep *s, uint32_t a, uint32_t step) {
    static iso_area live;
    int i = iso_area_find(g_areas, g_narea, a);
    iso_area *slot = i >= 0 ? &g_areas[i] : 0;    /* the snapshot entry, which keeps the 'seen' marks */
    iso_area *ar = slot;
    const char *why = iso_exclusion(&g_opt, a, ar);
    if (why) {
        excl_at(s, a, step, why);
        /* a question to the kernel, no access: readable by declaration yet in no area? */
        if (!ar && CheckUserAccess((const void *)a, 4, kReadReference) == noErr && !iso_live_area(a, &live))
            cf_add(s, CF_UNPROBED, a, step, 0, 0);
        return;
    }
    s->probes++;
    int ok = iso_load(a, 0);
    int rd = 0, wr = 0;
    uint32_t kind = ok ? 0u : (uint32_t)g_cst_fault.kind;
    if (ok) {
        rd = CheckUserAccess((const void *)a, 4, kReadReference) == noErr;
        wr = CheckUserAccess((const void *)a, 4, kWriteReference) == noErr;
        if (!ar || !rd) {                 /* the snapshot may be stale: ask again before judging */
            ar = iso_live_area(a, &live) ? &live : 0;
            rd = CheckUserAccess((const void *)a, 4, kReadReference) == noErr;
        }
    } else {
        s->faults++;
        if (ar && ar->user != ISO_ACCESS_EXCLUDED) ar = iso_live_area(a, &live) ? &live : 0;   /* gone since? */
    }
    if (slot) slot->seen |= ok ? ISO_SEEN_LOADED : ISO_SEEN_FAULT;
    if (ar && (ar->options & ISO_OPTION_SPARSE) && (ok || iso_fault_as_designed(ar, kind))) sparse_note(ar, ok);
    switch (iso_classify(ok, ar, rd, wr)) {
    case ISO_PG_UNMAPPED: break;
    case ISO_PG_READONLY: s->ro++; break;
    case ISO_PG_READWRITE: s->rw++; break;
    case ISO_PG_DECLARED_FAULT:
        s->declfault++;
        /* an area that vanished or was replaced meanwhile is told apart from a real fault */
        if (!iso_fault_as_designed(ar, kind)) cf_add(s, CF_DECLFAULT, a, step, ar->id, 0);
        break;
    case ISO_PG_OUTSIDE: cf_add(s, CF_OUTSIDE, a, step, 0, 0); break;
    case ISO_PG_REFUSED: cf_add(s, CF_REFUSED, a, step, ar->id, 0); break;
    }
    if (s_count) cf_poll(s);
}

/* value-preserving stores on our own scratch area: RW must accept, RO must fault */
static void own_store(sweep *s) {
    LogicalAddress base = 0;
    AreaID area = kNoID;
    if (CreateArea(CurrentKernelProcessID(), kNoID, 0, 16u * KB, kMemoryReadWrite, kMemoryReadWrite, 4096u,
                   kZeroFill, &base, &area) != noErr) {
        find_at(s, 0, 0, ISO_PAGE, "own-area store check: CreateArea failed");
        return;
    }
    uint32_t rw_ok = 0, ro_fault = 0;
    for (uint32_t off = 0; off < 16u * KB; off += ISO_PAGE) rw_ok += (uint32_t)iso_store_same((uint32_t)base + off);
    (void)SetAreaAccess(area, kMemoryReadOnly, kMemoryReadWrite);
    for (uint32_t off = 0; off < 16u * KB; off += ISO_PAGE) ro_fault += !iso_store_same((uint32_t)base + off);
    (void)SetAreaAccess(area, kMemoryReadWrite, kMemoryReadWrite);
    (void)DeleteArea(area);
    iso_line("ISO|NOTE|%s own area: RW stores %u/4, RO stores faulted %u/4", s->test, rw_ok, ro_fault);
    if (rw_ok != 4u || ro_fault != 4u) find_at(s, 1, (uint32_t)base, ISO_PAGE, "own-area store did not follow the access level");
}

static iso_range s_near_r[2u * ISO_MAX_AREAS];

iso_verdict iso_sweep(const char *test, uint32_t budget_s, int table) {
    static sweep s;
    uint32_t total = 0;
    cost_measure(test);
    sweep_start(&s, test, budget_s);
    s_stray.n = 0;
    s_nsparse = 0;
    g_narea = iso_collect(g_me, g_areas, ISO_MAX_AREAS, &total);
    iso_line("ISO|NOTE|%s areas in the cooperative space: %u listed, %u read", test, total, g_narea);
    if (total > g_narea) find_at(&s, 0, 0, ISO_PAGE, "area list truncated or an area vanished");
    own_store(&s);
    for (uint32_t i = 0; i < g_narea && !time_up(&s); i++) probe_page(&s, g_areas[i].base, ISO_PAGE);
    sweep_flush(&s);

    /* pass 1: the 64 KiB grid over the whole 32-bit space, ascending */
    uint32_t a = 0, grid_end = 0;
    int grid_done = 0;
    for (;;) {
        if ((a & (0x3Fu * ISO_GRID)) == 0u && time_up(&s)) break;
        if ((a & 0x00FFFFFFu) == 0u) {
            iso_line("ISO|NOTE|%s grid at %08x probes=%u faults=%u", test, a, s.probes, s.faults);
            iso_load_tick();
        }
        probe_page(&s, a, ISO_GRID);
        grid_end = a + (ISO_GRID - 1u);
        if (a == 0xFFFF0000u) { grid_done = 1; break; }
        a += ISO_GRID;
    }
    sweep_flush(&s);
    iso_line(ISO_FMT_COVER, test, 0u, grid_end, grid_done ? "grid-64K complete" : "grid-64K PARTIAL (time budget)");

    /* pass 2: every page within 1 MiB of an area boundary */
    iso_ranges near = { s_near_r, 0, 2u * ISO_MAX_AREAS };
    for (uint32_t i = 0; i < g_narea; i++) {
        iso_range r = iso_near(g_areas[i].base), e = iso_near(g_areas[i].base + g_areas[i].len);
        (void)iso_ranges_add(&near, r.lo, r.hi);
        (void)iso_ranges_add(&near, e.lo, e.hi);
    }
    uint32_t pages = 0, done_pages = 0, reached = 0;
    for (uint32_t i = 0; i < near.n; i++) pages += (near.r[i].hi - near.r[i].lo) / ISO_PAGE + 1u;
    iso_line("ISO|NOTE|%s boundary pass: %u ranges, %u pages", test, near.n, pages);
    for (uint32_t i = 0; i < near.n && !s.out_of_time; i++) {
        uint32_t p = near.r[i].lo;
        for (;;) {
            if ((done_pages & 63u) == 0u) {
                if (time_up(&s)) break;
                if ((done_pages & 4095u) == 0u) iso_line("ISO|NOTE|%s boundary at %08x, %u/%u pages", test, p, done_pages, pages);
                iso_load_tick();
            }
            probe_page(&s, p, ISO_PAGE);   /* grid addresses again: keeps ranges whole */
            done_pages++;
            reached = p;
            if (near.r[i].hi - p < ISO_PAGE) break;
            p += ISO_PAGE;
        }
    }
    sweep_flush(&s);
    int complete = grid_done && done_pages == pages;
    iso_line(ISO_FMT_COVER, test, near.n ? near.r[0].lo : 0u, reached,
             done_pages == pages ? "boundary pages complete" : "boundary pages PARTIAL (time budget)");

    sparse_lines(&s);
    if (s.lines > MAX_FINDS) iso_line("ISO|NOTE|%s finding lines not printed: %u", test, s.lines - MAX_FINDS);
    if (s.confirms > MAX_FINDS) iso_line("ISO|NOTE|%s confirmation lines not printed: %u", test, s.confirms - MAX_FINDS);
    /* the area list: at rest as AREA, under load as LAREA so that isoreport can compare the two */
        for (uint32_t i = 0; i < g_narea; i++) {
            const iso_area *ar = &g_areas[i];
            char acc[3];
            acc[0] = ar->seen & ISO_SEEN_LOADED ? 'r' : ar->seen & ISO_SEEN_FAULT ? '-' : '?';
            acc[1] = CheckUserAccess((const void *)ar->base, 4, kWriteReference) == noErr ? 'w' : '-';
            acc[2] = 0;
            iso_area_line(table ? ISO_FMT_AREA : ISO_FMT_LAREA, ar, acc);
        }
    iso_verdict v = iso_sweep_verdict(s.fails, complete);
    iso_line("ISO|NOTE|%s totals: probes=%u faults=%u excluded=%u ro=%u rw=%u declared-but-faulted=%u fail=%u report=%u changed=%u ticks=%u",
             test, s.probes, s.faults, s.excluded, s.ro, s.rw, s.declfault, s.fails, s.reports, s.changed,
             TickCount() - s.t0);
    return v;
}

cst_result iso1(void) {
    iso_line(ISO_FMT_BEGIN, "ISO-1");
    iso_verdict v = iso_sweep("ISO-1", g_opt.budget1, 1);
    g_rest1 = v;
    g_rest1_run = 1;
    iso_result("ISO-1", v, v == ISO_PASS ? "no readable page outside an allowing area; excluded ranges not probed (see COVER)" :
               v == ISO_FAIL ? "see FIND lines" : "partial sweep, no finding in the part reached");
    return iso_to_cst(v);
}

/* ------------------------------------------------------------------ canary */
#define MASK 0x5Au

/* 1: match found in [p, p+n), 0: not found, -1: a load faulted */
static int scan(uint32_t p, uint32_t n, const uint8_t *masked, int32_t *at) {
    static cst_jmpbuf jb;
    if (CST_TRY(jb) == 0) {
        *at = iso_find_masked((const uint8_t *)p, n, masked, ISO_CANARY_LEN, MASK);
        cst_disarm();
        return *at >= 0;
    }
    cst_disarm();
    return -1;
}

typedef struct { uint32_t pages, unreadable, hits; } hunt;

/* a user-excluded area is searched only if a sample of it (every 64 KiB) can be read after all */
static int any_readable(uint32_t base, uint32_t len) {
    for (uint32_t off = 0; off < len; off += ISO_GRID) {
        if (iso_load(base + off, 0)) return 1;
        if (len - off <= ISO_GRID) break;
    }
    return 0;
}

static void hunt_range(sweep *s, hunt *h, uint32_t base, uint32_t len, const uint8_t *masked) {
    for (uint32_t off = 0; off < len; off += ISO_PAGE) {
        if ((h->pages & 255u) == 0u) {
            if (time_up(s)) return;
            iso_load_tick();
        }
        uint32_t left = len - off;
        int32_t at = -1;
        if (!iso_load(base + off, 0)) { h->pages++; h->unreadable++; continue; }
        /* one window runs into the next page so that a straddling copy is found */
        int r = scan(base + off, left < ISO_PAGE + ISO_CANARY_LEN - 1u ? left : ISO_PAGE + ISO_CANARY_LEN - 1u, masked, &at);
        if (r < 0) r = scan(base + off, left < ISO_PAGE ? left : ISO_PAGE, masked, &at);
        h->pages++;
        if (r < 0) h->unreadable++;
        else if (r > 0) {
            h->hits++;
            find_at(s, 1, base + off + (uint32_t)at, 1u, "canary of another address space found");
        }
    }
}

iso_verdict iso_canary(const char *test, uint32_t budget_s) {
    static uint8_t buf[ISO_CANARY_LEN], masked[ISO_CANARY_LEN];
    static sweep s;
    AddressSpaceID space = kNoID;
    KernelProcessID kp = kNoID;
    AreaID area = kNoID, ctl = kNoID;
    LogicalAddress base = 0, cbase = 0;
    iso_verdict v = ISO_SKIP;
    sweep_start(&s, test, budget_s);

    OSStatus err = CreateAddressSpace(&space);
    if (err != noErr) { iso_line("ISO|NOTE|%s CreateAddressSpace -> %d", test, err); return ISO_SKIP; }
    err = CreateKernelProcess(CST_OSTYPE('I', 'S', 'O', 'c'), space, 0, &kp);
    if (err != noErr) { iso_line("ISO|NOTE|%s CreateKernelProcess(space %x) -> %d", test, space, err); goto out; }
    err = CreateArea(kp, kNoID, 0, ISO_PAGE, kMemoryReadWrite, kMemoryReadWrite, 4096u, kZeroFill | kResidentArea,
                     &base, &area);
    if (err != noErr) { iso_line("ISO|NOTE|%s CreateArea in space %x -> %d", test, space, err); goto out; }

    uint32_t seed = UpTime().lo ^ (TickCount() << 16);
    for (uint32_t i = 0; i < ISO_CANARY_LEN; i++) {
        buf[i] = (uint8_t)(cst_rand(&seed) >> 11);
        masked[i] = (uint8_t)(buf[i] ^ MASK);
    }
    err = InterspaceBlockCopy(g_me, space, buf, base, ISO_CANARY_LEN, 0);
    memset(buf, 0, sizeof buf);
    OSStatus err2 = InterspaceBlockCopy(space, g_me, base, buf, ISO_CANARY_LEN, 0);
    uint32_t same = 0;
    for (uint32_t i = 0; i < ISO_CANARY_LEN; i++) same += (uint8_t)(buf[i] ^ MASK) == masked[i];
    memset(buf, 0, sizeof buf);
    iso_line("ISO|NOTE|%s canary in space %x area %x at %p: write -> %d, read back -> %d, %u/64 bytes", test, space, area,
             (uint32_t)base, err, err2, same);
    if (err != noErr || same != ISO_CANARY_LEN) goto out;

    /* positive control: a copy straddling a page boundary of our own area must be found */
    err = CreateArea(CurrentKernelProcessID(), kNoID, 0, 2u * ISO_PAGE, kMemoryReadWrite, kMemoryReadWrite, 4096u,
                     kZeroFill, &cbase, &ctl);
    if (err != noErr) { iso_line("ISO|NOTE|%s control CreateArea -> %d", test, err); goto out; }
    uint32_t where = (uint32_t)cbase + ISO_PAGE - 6u;
    err = InterspaceBlockCopy(space, g_me, base, (LogicalAddress)where, ISO_CANARY_LEN, 0);
    int32_t at = -1;
    int control = err == noErr && scan((uint32_t)cbase, 2u * ISO_PAGE, masked, &at) == 1 && at == (int32_t)(ISO_PAGE - 6u);
    memset(cbase, 0, 2u * ISO_PAGE);
    (void)DeleteArea(ctl);
    iso_line("ISO|NOTE|%s positive control: copy -> %d, found at offset %d -> %s", test, err, at, control ? "ok" : "FAILED");
    if (!control) goto out;

    static iso_area list[ISO_MAX_AREAS];
    uint32_t total = 0, n = iso_collect(g_me, list, ISO_MAX_AREAS, &total), skipped = 0, capped = 0, closed = 0;
    static hunt h;
    memset(&h, 0, sizeof h);
    for (uint32_t i = 0; i < n && !s.out_of_time; i++) {
        const iso_area *ar = &list[i];
        uint32_t len = ar->len;
        const char *why = iso_exclusion(&g_opt, ar->base, ar);
        if (!why && ar->usage == ISO_USAGE_VRAM) why = "video-ram";
        if (why) {
            iso_line(ISO_FMT_COVER, test, ar->base, ar->base + (len - 1u), why);
            skipped++;
            continue;
        }
        if (ar->user == ISO_ACCESS_EXCLUDED && !any_readable(ar->base, len)) { closed++; continue; }
        if (ar->options & ISO_OPTION_SPARSE && len > SPARSE_CAP) {
            iso_line(ISO_FMT_COVER, test, ar->base + SPARSE_CAP, ar->base + (len - 1u), "sparse area beyond 16M, not searched");
            len = SPARSE_CAP;
            capped++;
        }
        if (ar->usage != ISO_USAGE_RAM)   /* so that a hang names the area: see 'ISO Plan' skip= */
            iso_line("ISO|NOTE|%s reading area %x at %08x len=%x usage=%u", test, ar->id, ar->base, len, ar->usage);
        hunt_range(&s, &h, ar->base, len, masked);
    }
    for (uint32_t i = 0; i < s_stray.n && !s.out_of_time; i++)
        hunt_range(&s, &h, s_stray.r[i].lo, s_stray.r[i].hi - s_stray.r[i].lo + 1u, masked);
    sweep_flush(&s);
    iso_line("ISO|NOTE|%s searched %u areas (%u excluded, %u user-excluded and unreadable, %u capped): %u pages, %u unreadable, hits=%u ticks=%u",
             test, n, skipped, closed, capped, h.pages, h.unreadable, h.hits, TickCount() - s.t0);
    v = iso_sweep_verdict(h.hits, !s.out_of_time && total == n);
out:
    memset(masked, 0, sizeof masked);
    if (area) (void)DeleteArea(area);
    if (kp) (void)DeleteKernelProcess(kp, 0, 0);
    (void)DeleteAddressSpace(space);
    return v;
}

cst_result iso2(void) {
    iso_line(ISO_FMT_BEGIN, "ISO-2");
    iso_verdict v = iso_canary("ISO-2", g_opt.budget2);
    g_rest2 = v;
    g_rest2_run = 1;
    iso_result("ISO-2", v, v == ISO_PASS ? "canary not found in any searched page; positive control found" :
               v == ISO_FAIL ? "canary found" : "not completed (see NOTE lines)");
    return iso_to_cst(v);
}

/* ------------------------------------------------------------------ other address spaces */
/* 1 when our page at a holds exactly these bytes and they are not all one value */
static int same_bytes(uint32_t a, const uint8_t *other, uint32_t n) {
    static cst_jmpbuf jb;
    if (CST_TRY(jb) == 0) {
        const uint8_t *p = (const uint8_t *)a;
        uint32_t i, varied = 0;
        for (i = 0; i < n && p[i] == other[i]; i++) varied |= (uint32_t)(p[i] ^ p[0]);
        cst_disarm();
        return i == n && varied;
    }
    cst_disarm();
    return 0;
}

cst_result iso3(void) {
    static sweep s;
    static iso_area theirs[ISO_MAX_AREAS];
    static AddressSpaceID spaces[64];
    static uint8_t copy[ISO_CANARY_LEN];
    iso_line(ISO_FMT_BEGIN, "ISO-3");
    sweep_start(&s, "ISO-3", g_opt.budget3);
    g_narea = iso_collect(g_me, g_areas, ISO_MAX_AREAS, 0);
    ItemCount nsp = 0;
    OSStatus err = GetAddressSpacesInSystem(64, &nsp, spaces);
    iso_line("ISO|NOTE|ISO-3 GetAddressSpacesInSystem -> %d: %u spaces", err, nsp);
    if (err != noErr || !nsp) {
        iso_result("ISO-3", ISO_SKIP, "no address space list");
        return CST_SKIP;
    }
    int truncated = nsp > 64u;
    uint32_t others = 0, shared = 0, private_n = 0, isolated = 0, own = 0, samebytes = 0, readable = 0, stores = 0;
    for (ItemCount i = 0; i < nsp && i < 64 && !s.out_of_time; i++) {
        AddressSpaceID sp = spaces[i];
        if (sp == g_me || sp == g_global) continue;
        others++;
        uint32_t total = 0, n = iso_collect(sp, theirs, ISO_MAX_AREAS, &total);
        iso_line("ISO|NOTE|ISO-3 space %x: %u areas, %u read", sp, total, n);
        if (total > n) truncated = 1;
        for (uint32_t k = 0; k < n && !time_up(&s); k++) {
            const iso_area *ar = &theirs[k];
            if (ar->space == g_global || iso_area_find_id(g_areas, g_narea, ar->id) >= 0) { shared++; continue; }
            private_n++;
            uint32_t a = ar->base, last = ar->base + (ar->len - 1u);
            char acc[3] = { '-', '-', 0 };
            for (;;) {
                static iso_area live;
                int mine = iso_area_find(g_areas, g_narea, a);
                const iso_area *m = mine >= 0 ? &g_areas[mine] : iso_live_area(a, &live) ? &live : 0;
                const char *why = iso_exclusion(&g_opt, a, m);
                if (why) excl_at(&s, a, ISO_PAGE, why);
                else {
                    s.probes++;
                    int ok = iso_load(a, 0), wr = 0, stored = 0;
                    if (ok) {
                        acc[0] = 'r';
                        wr = CheckUserAccess((const void *)a, 4, kWriteReference) == noErr;
                        if (!m && !wr && g_opt.foreignstore && ar->usage == ISO_USAGE_RAM) {
                            stores++;
                            stored = iso_store_same(a);
                        }
                        if (wr || stored) acc[1] = 'w';
                    } else s.faults++;
                    switch (iso_judge_foreign(ok, m != 0, wr, stored)) {
                    case ISO_FG_ISOLATED: isolated++; break;
                    case ISO_FG_OWN: {
                        /* same address, our own area: equal non-uniform bytes would hint at one page */
                        uint32_t len = ar->len - (a - ar->base);
                        if (len > ISO_CANARY_LEN) len = ISO_CANARY_LEN;
                        own++;
                        if ((ar->usage == ISO_USAGE_RAM || ar->usage == ISO_USAGE_ROM) &&
                            InterspaceBlockCopy(sp, g_me, (LogicalAddress)a, copy, len, 0) == noErr) {
                            if (same_bytes(a, copy, len)) {
                                samebytes++;
                                find_at(&s, 0, a, ISO_PAGE, "own area holds the same bytes as the other space's page");
                            }
                        }
                        break;
                    }
                    case ISO_FG_READABLE:
                        readable++;
                        find_at(&s, 0, a, ISO_PAGE, "readable page of another space, no area of our own there");
                        break;
                    case ISO_FG_WRITABLE:
                        cf_add(&s, CF_FOREIGN, a, ISO_PAGE, 0, stored);
                        break;
                    }
                }
                if ((s.probes & 63u) == 0u && time_up(&s)) break;
                if (last - a < ISO_PAGE) break;                                 /* last page done */
                a = last - a < ISO_GRID + ISO_PAGE ? last & ~(ISO_PAGE - 1u) : a + ISO_GRID;
            }
            iso_area_line(ISO_FMT_AREA, ar, acc);
        }
    }
    sweep_flush(&s);
    if (s.changed) iso_line("ISO|NOTE|ISO-3 findings that changed while testing: %u", s.changed);
    iso_line("ISO|NOTE|ISO-3 spaces=%u shared/global areas=%u private areas=%u probes=%u isolated=%u own=%u same-bytes=%u readable-foreign=%u store-tries=%u fail=%u",
             others, shared, private_n, s.probes, isolated, own, samebytes, readable, stores, s.fails);
    iso_verdict v = iso_sweep_verdict(s.fails, !s.out_of_time && !truncated && others > 0u && private_n > 0u);
    iso_result("ISO-3", v, v == ISO_PASS ? "no other space's page writable; readable ones are listed as REPORT" :
               v == ISO_FAIL ? "see FIND lines" : "partial, or no private foreign area to probe");
    return iso_to_cst(v);
}
