/*
 * os_mock.c -- host implementation of otmod_os.h (see otmod_mock.h).  Tests only; ordinary POSIX malloc/printf.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net_port.h"
#include "otmod_mock.h"

struct queue {
    int       rd;
    struct queue *other;
    mblk_t   *h, *t;
    size_t    n;
    void     *q_ptr;
    int       en;                 /* service procedure scheduled */
    int       wantw;              /* a canputnext failed: back-enable when the downstream drains */
    int       bufcall;
    mstream  *ms;
    /* read queue only: the stream head's inbox */
    mblk_t   *ih, *it;
    size_t    in_n, in_limit;
    unsigned  flush_n, flush_dropped;   /* upstream M_FLUSH messages seen / queued messages they dropped */
    uint8_t   flush_last;
};
struct mstream { struct queue rq, wq; struct mstream *next; int open; int lower; };
typedef struct mtimer { mblk_t mb; struct datab d; uint8_t buf[8]; queue_t *rq; int armed, fired; uint64_t due; struct mtimer *next; } mtimer;

static mstream *g_streams;
static mtimer *g_timers;
static uint64_t g_now_ms;
static long g_blocks, g_mem;
static unsigned g_fail_allocb_in, g_fail_allocb_pct, g_fail_mem_in, g_flush_calls;
static uint32_t g_rng = 0x2545F491u;
static uint32_t g_stack_rem;
int mock_last_open_err;
unsigned mock_dt_foreign;   /* deferred-task procedures handed to OT that are NOT the vetted OT entry (on the target such a pointer is a plain code address and OT's call crashes) */
unsigned mock_timer_mode, mock_log_lines, mock_log_percent, mock_dt_runs, mock_bufcalls;
int mock_log_verbose;
static struct { void (*proc)(void *); void *arg; int pending, live; } g_dt[4];

static uint32_t rnd(void) { g_rng ^= g_rng << 13; g_rng ^= g_rng >> 17; g_rng ^= g_rng << 5; return g_rng; }

/* ---------------------------------------------------------------- messages */
mblk_t *os_allocb(size_t size, int pri)
{
    mblk_t *mp;
    (void)pri;
    if (g_fail_allocb_in && --g_fail_allocb_in == 0) return NULL;
    if (g_fail_allocb_pct && rnd() % 100u < g_fail_allocb_pct) return NULL;
    mp = (mblk_t *)calloc(1, sizeof(mblk_t) + sizeof(struct datab) + size + 8u);
    if (mp == NULL) return NULL;
    mp->b_datap = (struct datab *)(void *)(mp + 1);
    mp->b_datap->db_base = (uint8_t *)(void *)(mp->b_datap + 1);
    mp->b_datap->db_lim = mp->b_datap->db_base + size;
    mp->b_datap->db_ref = 1;
    mp->b_datap->db_type = OS_M_DATA;
    mp->b_rptr = mp->b_wptr = mp->b_datap->db_base;
    g_blocks++;
    return mp;
}
void os_freeb(mblk_t *mp)
{
    if (mp == NULL) return;
    if (mp->b_datap == NULL) { printf("  FAIL freeb of a freed block\n"); abort(); }
    mp->b_datap = NULL;
    g_blocks--;
    free(mp);
}
void os_freemsg(mblk_t *mp)
{
    while (mp != NULL) { mblk_t *n = mp->b_cont; os_freeb(mp); mp = n; }
}
void *os_alloc_mem(size_t n)
{
    void *p;
    if (g_fail_mem_in && --g_fail_mem_in == 0) return NULL;
    p = calloc(1, n);
    if (p != NULL) g_mem++;
    return p;
}
void os_free_mem(void *p) { if (p != NULL) { g_mem--; free(p); } }

/* ---------------------------------------------------------------- queues */
static void q_append(queue_t *q, mblk_t *mp) { mp->b_next = NULL; if (q->t) q->t->b_next = mp; else q->h = mp; q->t = mp; q->n++; }
void os_qenable(queue_t *q) { q->en = 1; }
int os_putq(queue_t *q, mblk_t *mp) { q_append(q, mp); q->en = 1; return 1; }
int os_putbq(queue_t *q, mblk_t *mp)
{
    mblk_t *n = mp;
    while (n->b_next != NULL) n = n->b_next;
    mp->b_next = q->h; q->h = mp; if (q->t == NULL) q->t = mp; q->n++;
    return 1;
}
mblk_t *os_getq(queue_t *q)
{
    mblk_t *m = q->h;
    if (m == NULL) return NULL;
    q->h = m->b_next; if (q->h == NULL) q->t = NULL;
    m->b_next = NULL; q->n--;
    return m;
}
void os_flushq(queue_t *q, int all)
{
    mblk_t *m;
    (void)all;
    g_flush_calls++;
    while ((m = os_getq(q)) != NULL) os_freemsg(m);
}
size_t os_qsize(queue_t *q) { return q->n; }
queue_t *os_other(queue_t *q) { return q->other; }
void *os_q_ptr(queue_t *q) { return q->q_ptr; }
void os_bufcall(queue_t *q, size_t size) { (void)size; q->bufcall = 1; mock_bufcalls++; }
int os_canputnext(queue_t *q)
{
    /* q is the read queue of a driver: its neighbour is the stream head */
    queue_t *rq = q->rd ? q : q->other;
    if (rq->in_n < rq->in_limit) return 1;
    rq->wantw = 1;
    return 0;
}
void os_putnext(queue_t *q, mblk_t *mp)
{
    queue_t *rq = q->rd ? q : q->other;
    if (mp->b_datap->db_type == OS_M_FLUSH && mp->b_wptr > mp->b_rptr) {    /* ROUND 4: the mock stream head honours M_FLUSH(FLUSHR): it drops its queued normal-priority messages and consumes the flush */
        mblk_t **pp = &rq->ih, *prev = NULL;
        rq->flush_n++; rq->flush_last = mp->b_rptr[0];
        if (mp->b_rptr[0] & 0x01u) {
            while (*pp != NULL) {
                mblk_t *c = *pp;
                if (c->b_datap->db_type < 0x80u) {
                    *pp = c->b_next; if (rq->it == c) rq->it = prev; rq->in_n--; rq->flush_dropped++;
                    c->b_next = NULL; os_freemsg(c);
                } else { prev = c; pp = &c->b_next; }
            }
        }
        os_freemsg(mp);
        return;
    }
    mp->b_next = NULL;
    if (rq->it) rq->it->b_next = mp; else rq->ih = mp;
    rq->it = mp; rq->in_n++;
}
void os_qreply(queue_t *wq, mblk_t *mp) { os_putnext(wq->other, mp); }

int os_open_comm(void **head, size_t size, queue_t *rq, uint32_t *devp, int oflag, int sflag, void *cred)
{
    (void)head; (void)devp; (void)oflag; (void)sflag; (void)cred;
    rq->q_ptr = calloc(1, size);
    if (rq->q_ptr == NULL) return 12;
    rq->other->q_ptr = rq->q_ptr;
    g_mem++;
    return 0;
}
int os_close_comm(void **head, queue_t *rq)
{
    (void)head;
    if (rq->q_ptr != NULL) { free(rq->q_ptr); g_mem--; }
    rq->q_ptr = rq->other->q_ptr = NULL;
    return 0;
}

/* ---------------------------------------------------------------- timers */
mblk_t *os_timer_alloc(queue_t *rq, size_t size)
{
    mtimer *t;
    (void)size;
    t = (mtimer *)calloc(1, sizeof *t);
    if (t == NULL) return NULL;
    t->mb.b_datap = &t->d;
    t->d.db_base = t->buf; t->d.db_lim = t->buf + sizeof t->buf; t->d.db_ref = 1; t->d.db_type = 0x8Fu;
    t->mb.b_rptr = t->mb.b_wptr = t->buf;
    t->rq = rq; t->next = g_timers; g_timers = t;
    g_mem++;
    return &t->mb;
}
static mtimer *tm_of(mblk_t *m) { return (mtimer *)(void *)m; }
void os_timer_arm(mblk_t *tmr, unsigned ms) { mtimer *t = tm_of(tmr); t->armed = 1; t->fired = 0; t->due = g_now_ms + ms; }
int os_timer_cancel(mblk_t *tmr) { mtimer *t = tm_of(tmr); int was = t->armed; t->armed = 0; t->fired = 0; return was; }
void os_timer_free(mblk_t *tmr)
{
    mtimer **pp, *t = tm_of(tmr);
    {   /* a timer message that is still queued on its read queue is taken out (Mentat mi_timer_free: HYPOTHESIS that it copes with this) */
        mblk_t **mp = &t->rq->h, *prev = NULL;
        for (; *mp != NULL; prev = *mp, mp = &(*mp)->b_next)
            if (*mp == tmr) { *mp = tmr->b_next; if (t->rq->t == tmr) t->rq->t = prev; t->rq->n--; break; }
    }
    for (pp = &g_timers; *pp != NULL; pp = &(*pp)->next) if (*pp == t) { *pp = t->next; break; }
    free(t); g_mem--;
}
int os_timer_valid(mblk_t *tmr) { return tm_of(tmr)->fired; }

/* ---------------------------------------------------------------- deferred task */
long os_dt_create(void (*proc)(void *), void *arg)
{
    int i;
    if (proc != otm_ot_dt_entry()) mock_dt_foreign++;
    for (i = 0; i < 4; i++) if (!g_dt[i].live) { g_dt[i].live = 1; g_dt[i].proc = proc; g_dt[i].arg = arg; g_dt[i].pending = 0; return 0x100 + i; }
    return 0;
}
int os_dt_schedule(long c) { g_dt[c - 0x100].pending = 1; return 0; }
void os_dt_destroy(long c) { g_dt[c - 0x100].live = 0; g_dt[c - 0x100].pending = 0; }

/* ---------------------------------------------------------------- environment */
#define MOCK_LOG_KEEP 2048
#define MOCK_LOG_W 256
static char g_logbuf[MOCK_LOG_KEEP][MOCK_LOG_W];
static unsigned g_logn;
static int has_sub(const char *hay, const char *needle)       /* no libc: the big-endian check is freestanding */
{
    size_t i, j;
    for (i = 0; hay[i] != '\0'; i++) {
        for (j = 0; needle[j] != '\0' && hay[i + j] == needle[j]; j++) {}
        if (needle[j] == '\0') return 1;
    }
    return 0;
}
unsigned mock_log_count(const char *needle)
{
    unsigned i, n = 0, lim = g_logn < MOCK_LOG_KEEP ? g_logn : MOCK_LOG_KEEP;
    for (i = 0; i < lim; i++) if (has_sub(g_logbuf[i], needle)) n++;
    return n;
}
const char *mock_log_last(const char *needle)
{
    unsigned i, lim = g_logn < MOCK_LOG_KEEP ? g_logn : MOCK_LOG_KEEP;
    for (i = lim; i > 0; i--) if (has_sub(g_logbuf[i - 1u], needle)) return g_logbuf[i - 1u];
    return NULL;
}
void mock_log_clear(void) { g_logn = 0; }
void os_log(const char *line)
{
    { char *d = g_logbuf[g_logn % MOCK_LOG_KEEP]; size_t k; for (k = 0; k < MOCK_LOG_W - 1u && line[k] != '\0'; k++) d[k] = line[k]; d[k] = '\0'; }
    g_logn++;
    mock_log_lines++;
    { const char *c; for (c = line; *c; c++) if (*c == '%') { mock_log_percent++; break; } }
    if (mock_log_verbose) printf("    | %s\n", line);
}
void mock_set_stack(uint32_t remaining) { g_stack_rem = remaining; }
uint32_t os_stack_remaining(void) { return g_stack_rem; }
void os_stack_paint(uint32_t *window) { (void)window; }
uint32_t os_stack_depth(void) { return g_stack_rem ? 1500u : 0u; }
uint32_t os_task_id(void) { return 7u; }
uint32_t os_exec_level(void) { return 0u; }
uint32_t os_random_seed(void) { return 0x1234ABCDu; }
uint32_t os_clock_secs(void) { return 3000000000u; }
void net_port_copland_seed(const uint8_t mac[6], uint32_t rtc_seconds)
{
    uint8_t b[10];
    memcpy(b, mac, 6);
    memcpy(b + 6, &rtc_seconds, 4);
    net_port_entropy_mix_credit(b, sizeof b, 8);
}

/* ---------------------------------------------------------------- stream head */
mstream *ms_open(unsigned kind)
{
    mstream *s = (mstream *)calloc(1, sizeof *s);
    uint32_t dev = 0;
    int r;
    if (s == NULL) return NULL;
    s->rq.rd = 1; s->rq.other = &s->wq; s->rq.ms = s; s->rq.in_limit = 64;
    s->wq.rd = 0; s->wq.other = &s->rq; s->wq.ms = s;
    r = otm_open(kind, &s->rq, &dev, 0, 0, NULL);
    mock_last_open_err = r;
    if (r != 0) { free(s); return NULL; }
    s->open = 1; s->next = g_streams; g_streams = s;
    mock_run();
    return s;
}
void ms_close(mstream *s)
{
    mstream **pp;
    mblk_t *m;
    otm_close(&s->rq, 0, NULL);
    for (pp = &g_streams; *pp != NULL; pp = &(*pp)->next) if (*pp == s) { *pp = s->next; break; }
    while ((m = s->rq.ih) != NULL) { s->rq.ih = m->b_next; os_freemsg(m); }
    while ((m = os_getq(&s->rq)) != NULL) os_freemsg(m);
    while ((m = os_getq(&s->wq)) != NULL) os_freemsg(m);
    free(s);
    mock_run();
}
int ms_send(mstream *s, mblk_t *mp)
{
    if (mp->b_datap->db_type == OS_M_DATA || mp->b_datap->db_type == OS_M_PROTO)
        if (s->wq.n >= 8u) return -1;
    otm_wput(&s->wq, mp);
    return 0;
}
mblk_t *ms_recv(mstream *s)
{
    mblk_t *m = s->rq.ih;
    if (m == NULL) return NULL;
    s->rq.ih = m->b_next; if (s->rq.ih == NULL) s->rq.it = NULL;
    m->b_next = NULL; s->rq.in_n--;
    if (s->rq.wantw && s->rq.in_n < s->rq.in_limit / 2u + 1u) { s->rq.wantw = 0; s->rq.en = 1; }    /* back-enable */
    return m;
}
mstream *ms_lower_new(void)
{
    mstream *s = (mstream *)calloc(1, sizeof *s);
    if (s == NULL) return NULL;
    s->rq.rd = 1; s->rq.other = &s->wq; s->rq.ms = s; s->rq.in_limit = 64;
    s->wq.rd = 0; s->wq.other = &s->rq; s->wq.ms = s;
    s->open = 1; s->lower = 1; s->next = g_streams; g_streams = s;
    return s;
}
void ms_lower_free(mstream *s)
{
    mstream **pp;
    mblk_t *m;
    for (pp = &g_streams; *pp != NULL; pp = &(*pp)->next) if (*pp == s) { *pp = s->next; break; }
    while ((m = s->rq.ih) != NULL) { s->rq.ih = m->b_next; os_freemsg(m); }
    while ((m = os_getq(&s->rq)) != NULL) os_freemsg(m);
    while ((m = os_getq(&s->wq)) != NULL) os_freemsg(m);
    free(s);
}
void ms_lower_up(mstream *s, mblk_t *mp) { (void)otm_lrput(&s->rq, mp); mock_run(); }
queue_t *ms_rq(mstream *s) { return &s->rq; }
queue_t *ms_wq(mstream *s) { return &s->wq; }
size_t ms_inbox(const mstream *s) { return s->rq.in_n; }
unsigned ms_flushes(const mstream *s) { return s->rq.flush_n; }
unsigned ms_flush_dropped(const mstream *s) { return s->rq.flush_dropped; }
unsigned ms_flush_last(const mstream *s) { return s->rq.flush_last; }
size_t ms_wq_queued(mstream *s) { return s->wq.n; }
void mock_set_inbox_limit(mstream *s, size_t n) { s->rq.in_limit = n; if (s->rq.in_n < n) s->rq.en = s->rq.wantw ? 1 : s->rq.en; }

/* ---------------------------------------------------------------- scheduler */
void mock_run(void)
{
    unsigned guard;
    for (guard = 0; guard < 100000u; guard++) {
        mstream *s;
        int did = 0, i;
        for (s = g_streams; s != NULL && !did; s = s->next) {
            if (s->wq.en) { s->wq.en = 0; if (s->lower) otm_lwsrv(&s->wq); else otm_wsrv(&s->wq); did = 1; }
            else if (s->rq.en) { s->rq.en = 0; if (s->lower) otm_lrsrv(&s->rq); else otm_rsrv(&s->rq); did = 1; }
        }
        for (i = 0; i < 4 && !did; i++)
            if (g_dt[i].live && g_dt[i].pending) { g_dt[i].pending = 0; mock_dt_runs++; g_dt[i].proc(g_dt[i].arg); did = 1; }
        if (!did) return;
    }
    printf("  FAIL mock_run: no quiescence after 100000 steps\n");
    abort();
}
void mock_advance(unsigned ms)
{
    unsigned t;
    for (t = 0; t < ms; t += 10u) {
        mtimer *tm;
        mstream *s;
        g_now_ms += 10u;
        net_port_host_time_advance_ms(10u);
        for (s = g_streams; s != NULL; s = s->next)
            if (s->rq.bufcall || s->wq.bufcall) { s->rq.bufcall = 0; s->wq.bufcall = 0; s->wq.en = 1; s->rq.en = 1; }    /* the module may name either queue of the pair */
        for (tm = g_timers; tm != NULL; tm = tm->next) {
            if (tm->armed && tm->due <= g_now_ms) {
                tm->armed = 0; tm->fired = 1;
                if (mock_timer_mode == 1u) otm_rput(tm->rq, &tm->mb);
                else { os_putq(tm->rq, &tm->mb); }
            }
        }
        mock_run();
    }
}
void mock_reset(void)
{
    g_fail_allocb_in = g_fail_allocb_pct = g_fail_mem_in = 0;
    mock_timer_mode = 0; mock_log_lines = mock_log_percent = mock_dt_runs = mock_bufcalls = mock_dt_foreign = 0; g_flush_calls = 0;
    g_stack_rem = 0;
    g_logn = 0;
    memset(g_dt, 0, sizeof g_dt);
}
long mock_blocks(void) { return g_blocks; }
long mock_mem(void) { return g_mem; }
long mock_timers_live(void) { long n = 0; mtimer *t; for (t = g_timers; t; t = t->next) n++; return n; }
long mock_timers_armed(void) { long n = 0; mtimer *t; for (t = g_timers; t; t = t->next) if (t->armed) n++; return n; }
long mock_streams_open(void) { long n = 0; mstream *s; for (s = g_streams; s; s = s->next) n++; return n; }
void mock_fail_allocb_in(unsigned n) { g_fail_allocb_in = n; }
void mock_fail_allocb_pct(unsigned pct) { g_fail_allocb_pct = pct; }
void mock_fail_mem_in(unsigned n) { g_fail_mem_in = n; }
unsigned mock_flush_calls(void) { return g_flush_calls; }

/* ---------------------------------------------------------------- message helpers */
mblk_t *mk_msg(uint8_t type, const int32_t *w, unsigned nw, const void *tail, size_t tl, const void *data, size_t dl)
{
    unsigned sf = g_fail_allocb_in, sp = g_fail_allocb_pct;
    mblk_t *c, *d;
    g_fail_allocb_in = g_fail_allocb_pct = 0;
    c = os_allocb(4u * nw + tl + 1u, OS_BPRI_MED);
    c->b_datap->db_type = type;
    if (nw) memcpy(c->b_wptr, w, 4u * nw);
    c->b_wptr += 4u * nw;
    if (tl) memcpy(c->b_wptr, tail, tl);
    c->b_wptr += tl;
    if (dl) {
        d = os_allocb(dl, OS_BPRI_MED);
        memcpy(d->b_wptr, data, dl);
        d->b_wptr += dl;
        c->b_cont = d;
    }
    g_fail_allocb_in = sf; g_fail_allocb_pct = sp;
    return c;
}
int32_t mw(const mblk_t *m, unsigned idx)
{
    int32_t v = -999999;
    if (m && (size_t)(m->b_wptr - m->b_rptr) >= 4u * (idx + 1u)) memcpy(&v, m->b_rptr + 4u * idx, 4);
    return v;
}
int mprim(const mblk_t *m)
{
    unsigned t = m->b_datap->db_type;
    return (t == OS_M_PROTO || t == OS_M_PCPROTO) ? (int)mw(m, 0) : -1;
}
size_t mdatalen(const mblk_t *m)
{
    size_t n = 0;
    if (m->b_datap->db_type == OS_M_DATA) { for (; m; m = m->b_cont) n += (size_t)(m->b_wptr - m->b_rptr); return n; }
    for (m = m->b_cont; m; m = m->b_cont) n += (size_t)(m->b_wptr - m->b_rptr);
    return n;
}
size_t mcopy_data(const mblk_t *m, size_t off, void *dst, size_t n)
{
    size_t got = 0;
    if (m->b_datap->db_type != OS_M_DATA) m = m->b_cont;
    for (; m && n; m = m->b_cont) {
        size_t bl = (size_t)(m->b_wptr - m->b_rptr);
        if (off >= bl) { off -= bl; continue; }
        bl -= off;
        if (bl > n) bl = n;
        memcpy((uint8_t *)dst + got, m->b_rptr + off, bl);
        got += bl; n -= bl; off = 0;
    }
    return got;
}
