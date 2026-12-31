/*
 * tpi_harness.h -- the "fake module" of the TPI tests: a host allocator for message blocks (with leak accounting and failure injection),
 * the environment callbacks of tpi_hub, one write queue and one upstream collector per endpoint, and a pump that plays the part of the
 * module's deferred task (ns_poll -> tpi_event -> tpi_rsrv, write queue service).  Header-only (static functions), shared by
 * tpi_tests and tpi_fuzz.  The NetStack is the real host library (one instance per process); its driver helpers are tdrv.h's.
 */
#ifndef TPI_HARNESS_H
#define TPI_HARNESS_H

#include "../stack/tdrv.h"
#include "tpi.h"

/* ------------------------------------------------------------------ host allocator */
typedef struct hblk { tpi_mblk b; uint32_t magic, serial; struct hblk *prev, *next; } hblk;
static hblk *g_live;
static uint32_t g_serial, g_trap;     /* g_trap: abort() when this allocation happens (find a leak with a debugger) */
#define HB_LIVE 0xB10C0001u
static long     g_blocks, g_blocks_peak;
static unsigned g_alloc_fail_in;          /* >0: the Nth allocation from now fails */
static unsigned g_alloc_fail_pct;         /* random failures, percent */
static unsigned g_alloc_fails;
static uint32_t g_hrng = 0x1234567u;
static uint32_t hx_rand(void) { g_hrng ^= g_hrng << 13; g_hrng ^= g_hrng >> 17; g_hrng ^= g_hrng << 5; return g_hrng; }

static tpi_mblk *hx_allocb(void *ctx, size_t size, uint8_t type)
{
    hblk *h;
    (void)ctx;
    if (g_alloc_fail_in && --g_alloc_fail_in == 0) { g_alloc_fails++; return NULL; }
    if (g_alloc_fail_pct && hx_rand() % 100u < g_alloc_fail_pct) { g_alloc_fails++; return NULL; }
    h = (hblk *)malloc(sizeof(hblk) + (size ? size : 1));
    if (h == NULL) return NULL;
    memset(h, 0, sizeof *h);
    h->magic = HB_LIVE;
    h->b.db_base = (uint8_t *)(h + 1);
    h->b.db_lim = h->b.db_base + size;
    h->b.b_rptr = h->b.b_wptr = h->b.db_base;
    h->b.db_type = type;
    h->serial = ++g_serial; if (g_trap && h->serial == g_trap) abort();
    h->next = g_live; if (g_live) g_live->prev = h; g_live = h;
    g_blocks++; if (g_blocks > g_blocks_peak) g_blocks_peak = g_blocks;
    return &h->b;
}
static void hx_freeb(void *ctx, tpi_mblk *mp)
{
    hblk *h = (hblk *)mp;
    (void)ctx;
    if (h->magic != HB_LIVE) { printf("  FAIL block freed twice or corrupt\n"); g_fail++; return; }
    if (h->prev) h->prev->next = h->next; else g_live = h->next;
    if (h->next) h->next->prev = h->prev;
    h->magic = 0xDEADDEADu;
    g_blocks--;
    free(h);
}
static void hx_free(tpi_mblk *mp) { tpi_mem m; m.allocb = hx_allocb; m.freeb = hx_freeb; m.ctx = NULL; tpi_freemsg(&m, mp); }

/* ------------------------------------------------------------------ endpoints of the fake module */
#define HX_MAXEP 24u
typedef struct hep {
    tpi_ep    ep;
    int       used;
    unsigned  id;                 /* ACCEPTOR_id = index + 1 */
    tpi_mblk *up_head, *up_tail;  /* messages put upstream, oldest first */
    unsigned  up_n;
    int       canput;
    tpi_mblk *wq_head, *wq_tail;  /* the write queue */
    unsigned  wakes, flushws;
    unsigned  merror;             /* M_ERROR received upstream */
    uint32_t  total_in;           /* T_DATA_IND bytes received */
    uint64_t  sum_in;             /* byte sum of that data */
    unsigned  flush_up;           /* upstream M_FLUSH messages (the fake stream head consumes them; FLUSHR drops its queued normal-priority messages) */
    unsigned  flush_dropped;      /* messages dropped by those flushes */
    unsigned  discon_up;          /* T_DISCON_IND received upstream */
    unsigned  discon_before_flush;/* T_DISCON_IND already upstream when the LAST flush arrived */
    uint8_t   last_flush;         /* first byte of the last upstream M_FLUSH */
} hep;
static hep      g_h[HX_MAXEP];
static tpi_hub  g_hub;
static unsigned g_nsreq[64];      /* ns requests by type */
static unsigned g_again_n;        /* next n ns_submit calls fail with -NS_E_AGAIN (injection) */
static int      g_ns_lastrc;
static ns_msg   g_held_ev; static int g_have_held;
static memsnap  g_s0_hx;
static uint16_t g_epoch_ctr = 40;
static uint16_t hx_next_epoch(void) { return ++g_epoch_ctr; }

static int hx_ns_submit(void *ctx, const ns_msg *m, size_t len)
{
    int rc;
    (void)ctx;
    if (g_again_n) { g_again_n--; return -NS_E_AGAIN; }
    rc = ns_submit(&g_ns, m, len);
    if (rc == 0 && m->h.type < 64) g_nsreq[m->h.type]++;
    g_ns_lastrc = rc;
    return rc;
}
static int hx_prim_of(const tpi_mblk *m);
static int  hx_canput(void *ctx, tpi_ep *ep) { (void)ctx; return ((hep *)ep->user)->canput; }
static void hx_put(void *ctx, tpi_ep *ep, tpi_mblk *mp)
{
    hep *h = (hep *)ep->user;
    (void)ctx;
    if (mp->db_type == TPI_M_ERROR) h->merror++;
    if (mp->db_type == TPI_M_FLUSH && mp->b_wptr > mp->b_rptr) {      /* the stream head: FLUSHR flushes its read queue (normal priority messages only) and eats the message */
        tpi_mblk **pp = &h->up_head, *prev = NULL;
        h->flush_up++; h->last_flush = mp->b_rptr[0]; h->discon_before_flush = h->discon_up;
        if (mp->b_rptr[0] & TPI_FLUSHR) {
            while (*pp != NULL) {
                tpi_mblk *c = *pp;
                if (c->db_type < 0x80u) {
                    *pp = c->b_next; if (h->up_tail == c) h->up_tail = prev; h->up_n--; h->flush_dropped++;
                    c->b_next = NULL; hx_free(c);
                } else { prev = c; pp = &c->b_next; }
            }
        }
        mp->b_next = NULL; hx_free(mp);
        return;
    }
    if (hx_prim_of(mp) == T_DISCON_IND) h->discon_up++;
    mp->b_next = NULL;
    if (h->up_tail) h->up_tail->b_next = mp; else h->up_head = mp;
    h->up_tail = mp; h->up_n++;
}
static tpi_ep *hx_resolve(void *ctx, uint32_t id)
{
    (void)ctx;
    if (id == 0 || id > HX_MAXEP || !g_h[id - 1].used) return NULL;
    return &g_h[id - 1].ep;
}
static void hx_wake(void *ctx, tpi_ep *ep) { (void)ctx; ((hep *)ep->user)->wakes++; }
static void hx_wq_free(hep *h)
{
    while (h->wq_head) { tpi_mblk *n = h->wq_head->b_next; h->wq_head->b_next = NULL; hx_free(h->wq_head); h->wq_head = n; }
    h->wq_tail = NULL;
}
static void hx_flushw(void *ctx, tpi_ep *ep) { hep *h = (hep *)ep->user; (void)ctx; h->flushws++; hx_wq_free(h); }

static void hx_report_leaks(void)
{
    hblk *h;
    for (h = g_live; h; h = h->next) printf("  leaked block: serial %u type 0x%x size %u\n", h->serial, h->b.db_type, (unsigned)(h->b.db_lim - h->b.db_base));
}
static void hx_start(uint16_t epoch)
{
    tpi_env env;
    memset(&env, 0, sizeof env);
    env.mem.allocb = hx_allocb; env.mem.freeb = hx_freeb;
    env.ns_submit = hx_ns_submit; env.up_canput = hx_canput; env.up_put = hx_put; env.resolve = hx_resolve; env.wake = hx_wake; env.flush_write = hx_flushw;
    memset(g_h, 0, sizeof g_h);
    memset(g_nsreq, 0, sizeof g_nsreq);
    g_again_n = 0; g_have_held = 0; g_alloc_fail_in = 0; g_alloc_fail_pct = 0;
    if (tdrv_start(epoch) != 0) { printf("FATAL ns_create failed\n"); exit(2); }
    tpi_hub_init(&g_hub, &env, epoch);
    snap(&g_s0_hx);
}

/* ------------------------------------------------------------------ upstream collector */
static tpi_mblk *hx_up_pop(hep *h)
{
    tpi_mblk *m = h->up_head;
    if (m == NULL) return NULL;
    h->up_head = m->b_next; if (h->up_head == NULL) h->up_tail = NULL;
    m->b_next = NULL; h->up_n--;
    return m;
}
static void hx_up_clear(hep *h) { tpi_mblk *m; while ((m = hx_up_pop(h)) != NULL) hx_free(m); }
static int32_t F(const tpi_mblk *m, unsigned idx) { int32_t v = -999999; if (m && tpi_ctllen(m) >= 4u * (idx + 1u)) tpi_copy_ctl(m, 4u * idx, &v, 4); return v; }
static int hx_prim_of(const tpi_mblk *m) { return (m && (m->db_type == TPI_M_PROTO || m->db_type == TPI_M_PCPROTO)) ? (int)F(m, 0) : -1; }

/* ------------------------------------------------------------------ the pump */
static unsigned g_pump_events;
static void hx_svc(hep *h);
static void hx_rsrv_all(void)
{
    unsigned i;
    for (i = 0; i < HX_MAXEP; i++) if (g_h[i].used) tpi_rsrv(&g_h[i].ep);
}
static void hx_svc_all(void)
{
    unsigned i;
    for (i = 0; i < HX_MAXEP; i++) if (g_h[i].used) hx_svc(&g_h[i]);
}
/* drive the NetStack and the module until nothing happens any more (bounded) */
static void hx_pump(void)
{
    unsigned rounds, i;
    for (rounds = 0; rounds < 400; rounds++) {
        int moved = 0;
        for (i = 0; i < 64; i++) {
            ns_event ev;
            if (g_have_held) { ev = g_held_ev; g_have_held = 0; }
            else if (ns_poll(&g_ns, &ev, 0) != 0) break;
            g_pump_events++;
            if (tpi_event(&g_hub, &ev) == TPI_RETRY) { g_held_ev = ev; g_have_held = 1; break; }
            moved = 1;
        }
        tpi_hub_run(&g_hub);
        hx_rsrv_all();
        { unsigned before = g_pump_events; hx_svc_all(); if (g_pump_events != before) moved = 1; }
        if (!moved && !g_have_held) {
            /* one more look: service may have produced requests whose answers are queued in the NetStack */
            ns_event ev;
            if (ns_poll(&g_ns, &ev, 0) == 0) { g_held_ev = ev; g_have_held = 1; continue; }
            break;
        }
    }
}
static void hx_advance(uint32_t ms)
{
    uint32_t t;
    for (t = 0; t < ms; t += 50) { net_port_host_time_advance_ms(50); hx_pump(); }
}

/* ------------------------------------------------------------------ write queue (the module's put + service procedure) */
static void hx_svc(hep *h)
{
    while (h->used && h->wq_head) {
        tpi_mblk *m = h->wq_head;
        tpi_mblk *next = m->b_next;
        int r;
        m->b_next = NULL;
        h->wq_head = next; if (next == NULL) h->wq_tail = NULL;      /* dequeued BEFORE the call: the module may flush the queue from inside */
        r = tpi_wput(&h->ep, m);
        if (r == TPI_RETRY) { m->b_next = h->wq_head; h->wq_head = m; if (h->wq_tail == NULL) h->wq_tail = m; return; }   /* back to the head (it may have been trimmed) */
        g_pump_events++;
    }
}
static void hx_wq(hep *h, tpi_mblk *mp)
{
    mp->b_next = NULL;
    if (h->wq_tail) h->wq_tail->b_next = mp; else h->wq_head = mp;
    h->wq_tail = mp;
    hx_svc(h);
}
/* put one message and pump */
static void hx_put_down(hep *h, tpi_mblk *mp) { hx_wq(h, mp); hx_pump(); }

/* ------------------------------------------------------------------ opening and closing */
static hep *hx_open(uint8_t kind, uint32_t owner)
{
    unsigned i;
    for (i = 0; i < HX_MAXEP; i++) if (!g_h[i].used) break;
    if (i == HX_MAXEP) return NULL;
    memset(&g_h[i], 0, sizeof g_h[i]);
    g_h[i].used = 1; g_h[i].id = i + 1u; g_h[i].canput = 1;
    if (tpi_ep_open(&g_hub, &g_h[i].ep, kind, owner, &g_h[i]) != 0) { g_h[i].used = 0; return NULL; }
    hx_pump();
    return &g_h[i];
}
static void hx_close(hep *h)
{
    if (!h->used) return;
    tpi_ep_close(&h->ep);
    hx_wq_free(h);
    hx_up_clear(h);
    h->used = 0;
    hx_pump();
}
static void hx_close_all(void) { unsigned i; for (i = 0; i < HX_MAXEP; i++) if (g_h[i].used) hx_close(&g_h[i]); }

/* ------------------------------------------------------------------ primitive builders */
static void inet_bytes(uint8_t *p, uint32_t ip, uint32_t port)
{
    memset(p, 0, 16);
    p[0] = 0; p[1] = TPI_AF_INET; p[2] = (uint8_t)(port >> 8); p[3] = (uint8_t)port;
    p[4] = (uint8_t)(ip >> 24); p[5] = (uint8_t)(ip >> 16); p[6] = (uint8_t)(ip >> 8); p[7] = (uint8_t)ip;
}
/* control part from int32 words + tail bytes, optional data part */
static tpi_mblk *P_raw_inner(uint8_t type, const int32_t *w, unsigned nw, const void *tail, size_t tl, const void *data, size_t dl)
{
    tpi_mem mem;
    tpi_mblk *c, *d;
    mem.allocb = hx_allocb; mem.freeb = hx_freeb; mem.ctx = NULL;
    c = tpi_alloc_zeroed(&mem, 4u * nw + tl, type);
    if (c == NULL) return NULL;
    if (nw) memcpy(c->b_rptr, w, 4u * nw);
    if (tl) memcpy(c->b_rptr + 4u * nw, tail, tl);
    if (dl) {
        d = tpi_alloc_zeroed(&mem, dl, TPI_M_DATA);
        if (d == NULL) { hx_free(c); return NULL; }
        memcpy(d->b_rptr, data, dl);
        c->b_cont = d;
    }
    return c;
}
static tpi_mblk *P_raw(uint8_t type, const int32_t *w, unsigned nw, const void *tail, size_t tl, const void *data, size_t dl)
{
    unsigned sv_in = g_alloc_fail_in, sv_pct = g_alloc_fail_pct;     /* the test's own messages never fail */
    tpi_mblk *c;
    g_alloc_fail_in = 0; g_alloc_fail_pct = 0;
    c = P_raw_inner(type, w, nw, tail, tl, data, dl);
    g_alloc_fail_in = sv_in; g_alloc_fail_pct = sv_pct;
    return c;
}
static tpi_mblk *P_info(void) { int32_t w[1]; w[0] = T_INFO_REQ; return P_raw(TPI_M_PCPROTO, w, 1, NULL, 0, NULL, 0); }
static tpi_mblk *P_bind(uint32_t ip, uint32_t port, int conind)
{
    int32_t w[4]; uint8_t a[16];
    inet_bytes(a, ip, port);
    w[0] = T_BIND_REQ; w[1] = 16; w[2] = 16; w[3] = conind;
    return P_raw(TPI_M_PROTO, w, 4, a, 16, NULL, 0);
}
static tpi_mblk *P_bind_noaddr(int conind) { int32_t w[4]; w[0] = T_BIND_REQ; w[1] = 0; w[2] = 0; w[3] = conind; return P_raw(TPI_M_PROTO, w, 4, NULL, 0, NULL, 0); }
static tpi_mblk *P_unbind(void) { int32_t w[1]; w[0] = T_UNBIND_REQ; return P_raw(TPI_M_PROTO, w, 1, NULL, 0, NULL, 0); }
static tpi_mblk *P_conn(uint32_t ip, uint32_t port)
{
    int32_t w[5]; uint8_t a[16];
    inet_bytes(a, ip, port);
    w[0] = T_CONN_REQ; w[1] = 16; w[2] = 20; w[3] = 0; w[4] = 0;
    return P_raw(TPI_M_PROTO, w, 5, a, 16, NULL, 0);
}
static tpi_mblk *P_conn_res(uint32_t acceptor_id, int32_t seq)
{
    int32_t w[5]; w[0] = T_CONN_RES; w[1] = (int32_t)acceptor_id; w[2] = 0; w[3] = 0; w[4] = seq;
    return P_raw(TPI_M_PROTO, w, 5, NULL, 0, NULL, 0);
}
static tpi_mblk *P_discon(int32_t seq) { int32_t w[2]; w[0] = T_DISCON_REQ; w[1] = seq; return P_raw(TPI_M_PROTO, w, 2, NULL, 0, NULL, 0); }
static tpi_mblk *P_data(const void *d, size_t n) { int32_t w[2]; w[0] = T_DATA_REQ; w[1] = 0; return P_raw(TPI_M_PROTO, w, 2, NULL, 0, d, n); }
static tpi_mblk *P_ordrel(void) { int32_t w[1]; w[0] = T_ORDREL_REQ; return P_raw(TPI_M_PROTO, w, 1, NULL, 0, NULL, 0); }
static tpi_mblk *P_exdata(const void *d, size_t n) { int32_t w[2]; w[0] = T_EXDATA_REQ; w[1] = 0; return P_raw(TPI_M_PROTO, w, 2, NULL, 0, d, n); }
static tpi_mblk *P_udata(uint32_t ip, uint32_t port, const void *d, size_t n)
{
    int32_t w[5]; uint8_t a[16];
    inet_bytes(a, ip, port);
    w[0] = T_UNITDATA_REQ; w[1] = 16; w[2] = 20; w[3] = 0; w[4] = 0;
    return P_raw(TPI_M_PROTO, w, 5, a, 16, d, n);
}
static void opt_put(uint8_t *p, uint32_t len, uint32_t level, uint32_t name, uint32_t status, uint32_t v0, uint32_t v1)
{
    memcpy(p, &len, 4); memcpy(p + 4, &level, 4); memcpy(p + 8, &name, 4); memcpy(p + 12, &status, 4);
    if (len >= 20) memcpy(p + 16, &v0, 4);
    if (len >= 24) memcpy(p + 20, &v1, 4);
}
/* one option, value of 4 bytes (or 8 with two words, or 0) */
static tpi_mblk *P_opt1(uint32_t flags, uint32_t level, uint32_t name, unsigned vbytes, uint32_t v0, uint32_t v1)
{
    int32_t w[4]; uint8_t o[24];
    uint32_t len = 16u + vbytes;
    memset(o, 0, sizeof o);
    opt_put(o, len, level, name, 0, v0, v1);
    w[0] = T_OPTMGMT_REQ; w[1] = (int32_t)TPI_T_ALIGN(len); w[2] = 16; w[3] = (int32_t)flags;
    return P_raw(TPI_M_PROTO, w, 4, o, TPI_T_ALIGN(len), NULL, 0);
}
static tpi_mblk *P_flush(uint8_t what) { return P_raw(TPI_M_FLUSH, NULL, 0, &what, 1, NULL, 0); }

/* ------------------------------------------------------------------ expectations */
static tpi_mblk *g_last;     /* the last message popped by expect_*: freed by the next call */
static void hx_done_msg(void) { if (g_last) { hx_free(g_last); g_last = NULL; } }
/* pop the next upstream message of h; returns its primitive number, or -1 if none (g_last holds it) */
static int hx_next(hep *h)
{
    hx_done_msg();
    g_last = hx_up_pop(h);
    return g_last ? (g_last->db_type == TPI_M_ERROR ? 1000 : hx_prim_of(g_last)) : -1;
}
static int hx_expect(hep *h, int prim) { int p = hx_next(h); return p == prim; }
/* T_ERROR_ACK check */
static int hx_expect_err(hep *h, int prim, int tli) { int p = hx_next(h); return p == T_ERROR_ACK && F(g_last, 1) == prim && F(g_last, 2) == tli; }
static int hx_expect_ok(hep *h, int prim) { int p = hx_next(h); return p == T_OK_ACK && F(g_last, 1) == prim; }
static int hx_empty(hep *h) { return h->up_head == NULL; }
static uint32_t hx_inet_ip(const tpi_mblk *m, unsigned off) { uint8_t a[16]; tpi_copy_ctl(m, off, a, 16); return ((uint32_t)a[4] << 24) | ((uint32_t)a[5] << 16) | ((uint32_t)a[6] << 8) | a[7]; }
static uint32_t hx_inet_port(const tpi_mblk *m, unsigned off) { uint8_t a[16]; tpi_copy_ctl(m, off, a, 16); return ((uint32_t)a[2] << 8) | a[3]; }

/* common sequences -------------------------------------------------- */
static int hx_do_bind(hep *h, uint32_t ip, uint32_t port, int conind)
{
    hx_put_down(h, P_bind(ip, port, conind));
    if (!hx_expect(h, T_BIND_ACK)) return -1;
    return (int)hx_inet_port(g_last, (unsigned)F(g_last, 2));
}
static int g_quiet;      /* the big matrices print only failures */
#define CHK(c, w) do { if (g_quiet) CHECKQ(c, w); else CHECK(c, w); } while (0)
static int ns_clean(void)
{
    const ns_stats *s = &g_ns.st;
    return s->bad_len == 0 && s->bad_abi == 0 && s->bad_type == 0 && s->bad_handle == 0 && s->bad_gen == 0 && s->bad_owner == 0 && s->bad_state == 0 && s->bad_arg == 0 && s->handler_err == 0;
}
static void hx_end(const char *name)
{
    memsnap s1;
    char msg[160];
    hx_close_all();
    hx_done_msg();
    hx_pump();
    CHK(g_blocks == 0, "no message block leaked");
    CHK(tpi_hub_check(&g_hub) == 0, "hub consistent at the end");
    ns_destroy(&g_ns);
    tdrv_settle_raw(130000);
    snap(&s1);
    snprintf(msg, sizeof msg, "%s: lwIP heap and pools back to the start values after ns_destroy", name);
    CHK(snap_same(&g_s0_hx, &s1, name), msg);
}
#endif
