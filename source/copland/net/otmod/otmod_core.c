/*
 * otmod_core.c -- the glue between Open Transport (STREAMS) and the TPI layer (source/copland/net/tpi) with NetStack IN THE
 * MODULE'S OWN CONTEXT (SHIM_DESIGN.md section 16).  Freestanding C99, MSVC-clean, no OT symbol is used directly: everything
 * goes through otmod_os.h (real: otmod_os_ot.c, host: tests/net/otmod/os_mock.c).
 *
 * Threading: ONE caller at a time (the OT kernel task: put/service procedures and the Mentat timer message arrive there);
 * `in_pump` guards the one place that could be entered again from inside a callback.  Nothing blocks.
 * Memory: the NetStack instance, the TPI hub and the event buffer are static data of the fragment (about 137 KB zero fill).
 *
 * Message mapping: a tpi_mblk is wrapped around an OT mblk without copying.
 *   - a block that tpi allocates (acknowledgements, indications) lives INSIDE the OT buffer: [otm_blk][bytes];
 *   - an incoming OT block gets a small wrapper from OTAllocMem (`sep` = 1) that points into the OT block's own buffer.
 * to_ot() writes the (possibly trimmed) pointers back to the OT blocks and frees separate wrappers.
 */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "net_port.h"
#include "ns.h"
#include "otmod.h"
#include "dlpi.h"
#include "ethlink.h"
#include "tpi.h"
#include "ent_tick_rule.h"

#ifdef OTMOD_DEBUG_LINES
#define OTM_PRE "OTMOD: "
#else
#define OTM_PRE "" /* the shipped module keeps no debugger text (tests/net/wire/check_shipping_pefs.sh) */
#endif
#define OTM_TIMER_MS 100u
/* ONE owner for every stream of the module: T_CONN_RES may only accept onto an endpoint of the SAME owner (tpi.c h_conn_res: TPROVMISMATCH),
 * and OT gives a module no identity of the opening client that is certain to be shared by listener and acceptor (UNKNOWN). */
#define OTM_OWNER 1u
#define OTM_PAINT 4096u            /* bytes of stack painted below an entry point (must match otmod_os_ot.c) */
#define OTM_STACK_MAX 0x100000u    /* a task stack is never this large: a larger RemainingStackSpace is a value for another stack (live: 4294507568 = -459728) */
#define OTM_IDLE_TICKS 50u         /* 5 s without open/close/write while a stream is open: dump the streams once */
#define OTM_ENT_OPEN_SAMPLES 16u

typedef struct otm_blk {
    tpi_mblk t;
    mblk_t  *om;
    uint32_t sep;
} otm_blk;

/* E5: one lookup of a dnr stream.  state: free, pending (waiting for the stack), orphan (its stream closed: the answer is dropped), owed (the stack went away: NETDOWN
 * is still to be sent, seq is 0 so no late event can match it) */
enum { DE_FREE = 0, DE_PEND, DE_ORPHAN, DE_OWED };
#define DNR_TAB (OTM_DNR_MAX_STREAMS * OTM_DNR_PER_STREAM + OTM_DNR_ORPHANS)
#define DNR_SEQ_END 0x7FFFFFFFu
typedef struct dnr_ent { uint32_t serial, seq, cookie, ord; uint32_t state; uint32_t kind; /* 0: a lookup (1 was the connection-log record; the log is gone) */ } dnr_ent;

typedef struct otm_stream {
    tpi_ep   ep;
    queue_t *rq;
    uint32_t serial;
    uint32_t kind;
    uint32_t raw;
    uint32_t dnr;                       /* a `dnr` stream (E5): no TPI endpoint (ep is NOT initialised), no timer, no deferred task; allowed while TCP/IP is off */
    uint32_t orphan;                    /* an old control stream whose TCP/IP was switched off because the holder stopped: inert for good */
    uint32_t dead;                      /* TCP/IP was switched off under this endpoint (M_ERROR sent); it only waits for its close */
    uint32_t open_ticks, open_ms;       /* ROUND 4 (leak diagnosis): module tick counter and clock at open */
    uint32_t last_ticks;                /* tick counter at the last event */
    char     last_dir;                  /* 'o' opened, 'd' primitive/data from above, 'u' message put upstream, 'f' flush upstream */
    const char *last_name;              /* what it was (a static string) */
    struct otm_stream *next;
} otm_stream;

/* a lower stream linked by the control stream (I_LINK): wq = l_qbot (what we put down to the driver), rq = its read queue (what lrput gets) */
typedef struct otm_lower {
    queue_t *wq, *rq;
    uint32_t muxid;
    int      dead;                  /* M_HANGUP / M_ERROR from below: nothing is written any more */
    int      closing;               /* unlinked: its queue of outgoing messages (UNBIND) is flushed, then the slot waits for the acks (acks_left) before it is free */
    uint32_t acks_left;             /* DL_UNBIND_REQ / DL_DETACH_REQ sent whose DL_OK_ACK has not arrived; wq/rq stay valid until 0, an error, a hangup or the timeout */
    uint32_t tick0;                 /* module tick counter when the unlink started (the wait is bounded by OTM_UNL_TICKS) */
    mblk_t  *pend_mp;               /* the I_UNLINK ioctl whose reply waits for the end of the wait (NULL for a control-stream close) */
    queue_t *pend_wq;
} otm_lower;
#define OTM_UNL_TICKS 50u           /* bound of the wait for the driver's acks after an unlink: 50 module ticks (5 s) */
#define OTM_HOLDER_BEAT_TIMEOUT_MS 60000u   /* kill-switch: switch TCP/IP off if a heartbeating holder is silent for 60 s (safe past 10 s DNS weak-seed wait + app launches) */
#define OTM_HOLDER_DRAIN_TICKS 3u           /* wait 3 ticks (300 ms) between DHCPRELEASE and UNBIND so MACE/macegrc- finishes transmitting before soft reset */

static struct {
    int       inited, init_failed;
    uint32_t  magic;
    void     *head;                 /* mi_open_comm list head */
    uint16_t  epoch;
    int       in_pump, pump_again, have_held;
    otm_stream *streams;
    uint32_t  serial;
    mblk_t   *tmr;
    queue_t  *tmr_q;
    uint32_t  tmr_last_ms;
    long      dt;                   /* deferred task probe */
    int       dt_scheduled, dt_ran;
    char      name[16];             /* copied from the last wrapper fragment (never a pointer into an unloadable fragment) */
    uint32_t  n_ns, n_ev, n_prim, n_misc, n_flush;
    uint32_t  act, act_seen, idle_ticks;   /* idle watchdog: opens/closes/writes since start, value at the last tick, ticks without any */
    int       idle_dumped;
    uint32_t  ent_last_us;
    ent_tick_state ent_tick;        /* the block rule and the one cap for open + tick samples (ent_tick_rule.h) */
    int       pool_seeded;          /* the boot/clock seed and the open samples were credited to this pool (round 36b: once per pool = per loaded fragment) */
    uint32_t  pw;                   /* painted stack window of the current entry, 0 = none */
    uint32_t  entry_depth;          /* nesting of otm_enter (an entry called from inside an entry is not re-painted) */
    uint32_t  entry_rem;
    mblk_t   *restore;              /* from_ot() failure: the OT chain, intact */
    ns_msg    ev;                   /* static: 1.5 KB must not live on the 8 KB kernel stack */
    ns_msg    rq;                   /* a request to NetStack built for ethlink */
    ethlink   el;                   /* ROUND 10: the glue to the Ethernet driver's DLPI streams */
    int       el_live;              /* el is initialised and not yet finished */
    int       logged_cfg;           /* round 12: the "ETH configured" line was written for this link-up */
    unsigned  logged_fail;          /* round 12: bit per DLPI instance whose failure was logged */
    unsigned  link_serial;          /* round 12: counter for a mux id when the I_LINK data carries only a pointer (reading B) */
    otm_lower low[2];               /* the lower streams, by ethlink slot (0 = IP 0x0800, 1 = ARP 0x0806) */
    otm_lower drn[2];               /* unlinked lower streams that still wait for their UNBIND/DETACH acks (their slot is free again, the queue pointers are kept) */
    otm_stream *ctl;                /* the control stream: while it is open TCP/IP is on */
    int       allow_off;            /* test switch: 1 = opens of TCP/UDP endpoints need no control stream (host tests). 0 = the module default: TCP/IP must be ON */
    unsigned  mods;                 /* bit per loaded module name (tcp 1, udp 2, rawip 4): the stack goes with the LAST terminate */
    uint8_t   rx[DLPI_MAX_FRAME];   /* data part of a message from the driver */
    tpi_hub   hub;
    ns_t      ns;
    dnr_ent   dnr[DNR_TAB];         /* E5: lookups in flight (stream serial, module seq, library cookie) */
    uint32_t  dnr_seq, dnr_ord;
    ns_ifinfo ifc;                  /* E5: the latest NS_IFE_ADDRS payload the pump saw (the answer to IFACE_GET) */
    int       ifc_valid;
    uint32_t  dhcp_state;           /* panel calls: the last NS_IFE_DHCP state the pump saw (0 = none) */
    int       link_seen, link;      /* panel calls: the last NS_IFE_LINK report */
    struct { int manual; uint32_t ip, mask, gw, dns0, dns1; } cfg;   /* panel calls: the choice for the NEXT switch-on (SET_ADDR); manual 0 = DHCP */
    mblk_t   *disk_applied;         /* the DISK_TIMES message whose times were already applied (a retry after a memory wait must not apply them twice) */
    uint32_t  hs_state, hs_error;   /* HOLDER_STATE: what the holder program last said (display + the fail-closed rule below) */
    uint32_t  hs_closing;           /* the owner announced that it closes the control stream on purpose (DNRC_HE_CLOSING): that close is not a death */
    uint32_t  hs_gone;              /* sticky: the module switched TCP/IP off because the holder stopped; shown as holder_error while no holder is live; cleared by DNRC_HE_ACK_GONE (the next holder wrote the line) */
    uint32_t  hs_owner;             /* serial of the dnr stream that sent a live HOLDER_STATE (starting/running/sleeping); 0 = none. Its close while the state is live switches TCP/IP off (round 29) */
    uint32_t  hs_beat_ms;           /* net_port_millis() of the last DNRC_HS_RUNNING from G.hs_owner */
    uint32_t  hs_beat_seen;         /* 1 once G.hs_owner repeats DNRC_HS_RUNNING (opts into heartbeat timeout; older single-shot callers stay unaffected) */
    uint32_t  hb_drain_ticks;       /* >0 while draining DHCPRELEASE before calling holder_off(hb_drain_ctl) */
    otm_stream *hb_drain_ctl;       /* control stream waiting for DHCPRELEASE to drain before UNBIND */
    uint32_t  ent_win_t, ent_win_n;  /* ENTROPY_TIMES rate window (1 s) */
    uint32_t  prn_ev, prn_dr, prn_fl; /* last printed input counters (test-build line) */
    int       disk_credited;        /* DISK_TIMES already offered its times in this switch-on period (reset when the control stream closes): new reads are new measurements, but the pool's own cap (24 bits for disk) holds for the whole boot */
    int       cfg_sent;             /* the typed address was handed to the stack for this switch-on */
} G;

static otm_stats S;
static uint16_t gEpochCtr;          /* survives otm_test_reset: lwIP refuses an epoch equal to the previous instance's */

/* TPI control words are int32 in NATIVE byte order (tpi_prim.h): big-endian on the PowerPC, little-endian in the host tests */
static uint32_t rd32n(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static void wr32n(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static const char *kname(uint32_t k) { return k == OTM_KIND_TCP ? "tcp" : (k == OTM_KIND_UDP ? "udp" : (k == OTM_KIND_DNR ? "dnr" : "rawip")); }

/* ---------------------------------------------------------------------------------------------------- log */
static char LB[216];
static unsigned LN;
static void lb(const char *what)
{
    LN = 0;
    LB[0] = '\0';
    {
        const char *p = OTM_PRE;
        while (*p != '\0' && LN < sizeof LB - 1u) LB[LN++] = *p++;
    }
    if (G.name[0] != '\0') {
        const char *q = G.name;
        while (*q != '\0' && LN < sizeof LB - 2u) LB[LN++] = *q++;
        LB[LN++] = ' ';
    }
    {
        const char *p = what;
        while (*p != '\0' && LN < sizeof LB - 1u) LB[LN++] = (*p == '%') ? '#' : *p, p++;
    }
}
static void ls(const char *s)
{
    while (*s != '\0' && LN < sizeof LB - 1u) LB[LN++] = (*s == '%') ? '#' : *s, s++;
}
static void ld(long v)
{
    char t[16];
    int n = 0;
    unsigned long u = v < 0 ? (unsigned long)(-(v + 1)) + 1u : (unsigned long)v;
    if (v < 0 && LN < sizeof LB - 1u) LB[LN++] = '-';
    do { t[n++] = (char)('0' + (int)(u % 10u)); u /= 10u; } while (u != 0u && n < 15);
    while (n > 0 && LN < sizeof LB - 1u) LB[LN++] = t[--n];
}
static void lx(uint32_t v)
{
    int i;
    if (LN < sizeof LB - 3u) { LB[LN++] = '0'; LB[LN++] = 'x'; }
    for (i = 28; i >= 0 && LN < sizeof LB - 1u; i -= 4) LB[LN++] = "0123456789abcdef"[(v >> i) & 15u];
}
static void lp(const void *p) { lx((uint32_t)(uintptr_t)p); }
static void lbytes(const uint8_t *b, long n)
{
    long i;
    for (i = 0; i < n && LN < sizeof LB - 4u; i++) {
        LB[LN++] = ' ';
        LB[LN++] = "0123456789abcdef"[(b[i] >> 4) & 15u];
        LB[LN++] = "0123456789abcdef"[b[i] & 15u];
    }
}
static void le(void)
{
    LB[LN] = '\0';
    os_log(LB);
}
/* a counter-limited line: the first `first` times, then every `every`-th */
static int budget(uint32_t *n, uint32_t first, uint32_t every)
{
    uint32_t k = ++*n;
#ifdef OTM_LOG_ALL                                  /* ROUND 5 (short probe runs): every line, so that a missing message cannot be a budget artefact */
    (void)first; (void)every; (void)k;
    return 1;
#else
    return k <= first || (every != 0u && k % every == 0u);
#endif
}

/* ---------------------------------------------------------------------------------------------------- stack probe */
static uint32_t stack_rem(void)
{
    uint32_t r = os_stack_remaining();
    if (r == 0u || r > OTM_STACK_MAX) {
        if (r != 0u) S.stack_unknown++;
        return 0u;                                  /* 0 = unknown: never a negative or absurd number in a log line */
    }
    return r;
}
static void ldrem(uint32_t r)
{
    if (r == 0u) ls("unknown"); else ld((long)r);
}
static void sample_stack(void)
{
    uint32_t rem = stack_rem();
    if (rem != 0u && (S.stack_min_remaining == 0u || rem < S.stack_min_remaining)) S.stack_min_remaining = rem;
}
static void otm_enter(const char *what)
{
    (void)what;
    if (G.entry_depth++ != 0u) return;
    G.entry_rem = stack_rem();
    if (G.entry_rem != 0u && (S.stack_min_remaining == 0u || G.entry_rem < S.stack_min_remaining)) S.stack_min_remaining = G.entry_rem;
    G.pw = 0;
    if (G.entry_rem >= OTM_PAINT + 2048u) {
        uint32_t w = OTM_PAINT;
        os_stack_paint(&w);
        G.pw = w;
        S.stack_window = w;
    }
}
static void otm_leave(const char *what)
{
    if (G.entry_depth == 0u || --G.entry_depth != 0u) return;
    if (G.pw != 0u) {
        uint32_t used = os_stack_depth();
        if (used > S.stack_max_used) {
            if (used >= S.stack_max_used + 128u || used >= G.pw) {
                lb("stack high-water ");
                ls(what);
                ls(" used>=");
                ld((long)used);
                ls(" of ");
                ld((long)G.pw);
                ls(" painted, remaining at entry=");
                ldrem(G.entry_rem);
                le();
            }
            S.stack_max_used = used;
        }
    }
}

/* ---------------------------------------------------------------------------------------------------- mblk <-> tpi_mblk */
static mblk_t *to_ot(tpi_mblk *t)
{
    mblk_t *head = NULL, *prev = NULL;
    while (t != NULL) {
        tpi_mblk *nx = t->b_cont;
        otm_blk *b = (otm_blk *)(void *)t;
        mblk_t *om = b->om;
        uint32_t sep = b->sep;
        om->b_rptr = t->b_rptr;
        om->b_wptr = t->b_wptr;
        om->b_datap->db_type = t->db_type;
        om->b_cont = NULL;
        om->b_next = NULL;
        if (sep != 0u) { os_free_mem(b); S.mem_frees++; }
        if (prev != NULL) prev->b_cont = om; else head = om;
        prev = om;
        t = nx;
    }
    return head;
}

/* wrap an incoming OT chain; NULL = no memory for a wrapper (G.restore then holds the intact OT chain) */
static tpi_mblk *from_ot(mblk_t *mp)
{
    tpi_mblk *head = NULL, *tail = NULL;
    mblk_t *om = mp;
    while (om != NULL) {
        mblk_t *nx = om->b_cont;
        otm_blk *b = (otm_blk *)os_alloc_mem(sizeof *b);
        if (b != NULL) S.mem_allocs++;
        if (b == NULL) {
            mblk_t *front = (head != NULL) ? to_ot(head) : NULL;
            S.alloc_fail++;
            if (front != NULL) {
                mblk_t *l = front;
                while (l->b_cont != NULL) l = l->b_cont;
                l->b_cont = om;
                G.restore = front;
            } else {
                G.restore = om;
            }
            return NULL;
        }
        memset(b, 0, sizeof *b);
        b->om = om;
        b->sep = 1u;
        b->t.b_rptr = om->b_rptr;
        b->t.b_wptr = om->b_wptr;
        b->t.db_base = om->b_datap->db_base;
        b->t.db_lim = om->b_datap->db_lim;
        b->t.db_type = om->b_datap->db_type;
        om->b_cont = NULL;
        om->b_next = NULL;
        if (tail != NULL) tail->b_cont = &b->t; else head = &b->t;
        tail = &b->t;
        om = nx;
    }
    return head;
}

static tpi_mblk *cb_allocb(void *ctx, size_t size, uint8_t type)
{
    size_t need = size + sizeof(otm_blk) + 8u;
    mblk_t *om;
    otm_blk *b;
    (void)ctx;
    om = os_allocb(need, OS_BPRI_MED);
    if (om == NULL) { S.alloc_fail++; return NULL; }
    S.blk_allocs++;
    if ((size_t)(om->b_datap->db_lim - om->b_datap->db_base) < need) {     /* allocb gave less than asked: cannot happen, but never overrun */
        os_freeb(om);
        S.alloc_fail++;
        return NULL;
    }
    b = (otm_blk *)(void *)(((uintptr_t)om->b_datap->db_base + 7u) & ~(uintptr_t)7u);
    memset(b, 0, sizeof *b);
    b->om = om;
    b->t.db_base = (uint8_t *)(void *)(b + 1);
    b->t.db_lim = b->t.db_base + size;
    b->t.b_rptr = b->t.b_wptr = b->t.db_base;
    b->t.db_type = type;
    om->b_rptr = om->b_wptr = b->t.db_base;
    om->b_datap->db_type = type;
    return &b->t;
}

static void cb_freeb(void *ctx, tpi_mblk *t)
{
    otm_blk *b = (otm_blk *)(void *)t;
    mblk_t *om = b->om;
    uint32_t sep = b->sep;
    (void)ctx;
    om->b_cont = NULL;
    if (sep != 0u) { os_free_mem(b); S.mem_frees++; }
    os_freeb(om);
}

/* ---------------------------------------------------------------------------------------------------- tpi environment */
static otm_stream *stream_of_ep(tpi_ep *ep) { return (otm_stream *)ep->user; }
static void note_last(otm_stream *st, char dir, const char *name)
{
    st->last_dir = dir;
    st->last_name = name;
    st->last_ticks = S.ticks;
}

static int cb_ns_submit(void *ctx, const ns_msg *m, size_t len)
{
    int rc;
    (void)ctx;
    sample_stack();
    rc = ns_submit(&G.ns, m, len);
    S.ns_submits++;
    if (rc != 0) S.ns_submit_err++;
    if (budget(&G.n_ns, 30u, 100u) || rc != 0) {
        lb("ns_submit type=");
        ld(m->h.type);
        ls(" h=");
        ld((long)m->h.handle);
        ls(" a0=");
        ld((long)m->h.a0);
        ls(" a1=");
        ld((long)m->h.a1);
        ls(" len=");
        ld((long)m->h.len);
        ls(" rc=");
        ld(rc);
        le();
    }
    return rc;
}

static int cb_canput(void *ctx, tpi_ep *ep)
{
    (void)ctx;
    return os_canputnext(stream_of_ep(ep)->rq);
}

static void cb_up_put(void *ctx, tpi_ep *ep, tpi_mblk *mp)
{
    otm_stream *st = stream_of_ep(ep);
    mblk_t *om;
    (void)ctx;
    sample_stack();
    if (budget(&G.n_prim, 36u, 100u)) {
        int prim = (mp->db_type == TPI_M_PROTO || mp->db_type == TPI_M_PCPROTO) ? (int)(tpi_ctllen(mp) >= 4u ? rd32n(mp->b_rptr) : 0u) : -1;
        lb("up s=");
        ld((long)st->serial);
        ls(" type=");
        lx(mp->db_type);
        ls(" ");
        ls(prim >= 0 ? tpi_prim_name(prim) : "data/other");
        ls(" len=");
        ld((long)tpi_msglen(mp));
        le();
    }
    if (mp->db_type == TPI_M_FLUSH) {
        S.flush_up++;
        note_last(st, 'f', "M_FLUSH");
        if (budget(&G.n_flush, 40u, 50u)) {                  /* unbudgeted in effect: an abort flush is rare */
            lb("up s=");
            ld((long)st->serial);
            ls(" M_FLUSH flags=");
            lx(mp->b_wptr > mp->b_rptr ? (uint32_t)mp->b_rptr[0] : 0u);
            ls(" (FLUSHR before a T_DISCON_IND after an abort, or the answer to a downstream flush)");
            le();
        }
    } else if (mp->db_type == TPI_M_PROTO || mp->db_type == TPI_M_PCPROTO) {
        note_last(st, 'u', tpi_ctllen(mp) >= 4u ? tpi_prim_name((int)rd32n(mp->b_rptr)) : "short");
    } else {
        note_last(st, 'u', "data");
    }
    om = to_ot(mp);
    os_putnext(st->rq, om);
}

static tpi_ep *cb_resolve(void *ctx, uint32_t id)
{
    otm_stream *s;
    (void)ctx;
    for (s = G.streams; s != NULL; s = s->next) {
        if (s->raw != 0u || s->dnr != 0u) continue;
        if (id == (uint32_t)(uintptr_t)s->rq || id == (uint32_t)(uintptr_t)os_other(s->rq)) {
            lb("T_CONN_RES acceptor id=");
            lx(id);
            ls(id == (uint32_t)(uintptr_t)s->rq ? " = read queue of stream " : " = write queue of stream ");
            ld((long)s->serial);
            le();
            return &s->ep;
        }
    }
    S.conres_unresolved++;
    lb("T_CONN_RES acceptor id=");
    lx(id);
    ls(" matches no stream; known (serial rq wq):");
    le();
    for (s = G.streams; s != NULL; s = s->next) {
        lb("  known serial=");
        ld((long)s->serial);
        ls(" rq=");
        lp(s->rq);
        ls(" wq=");
        lp(os_other(s->rq));
        le();
    }
    return NULL;
}

static void cb_wake(void *ctx, tpi_ep *ep)
{
    (void)ctx;
    os_qenable(os_other(stream_of_ep(ep)->rq));
}

static void cb_flush_write(void *ctx, tpi_ep *ep)
{
    (void)ctx;
    os_flushq(os_other(stream_of_ep(ep)->rq), 1);
}

/* ---------------------------------------------------------------------------------------------------- dnr stream (E5)
 * Design decision, see design note INET_DESIGN section 10.  Protocol and limits: otmod.h.  A dnr stream has NO TPI endpoint (st->ep is never initialised: every site that
 * touches `ep` tests `raw == 0 && dnr == 0`), owns no timer and no deferred task, and opening it sends nothing.  The name of a lookup is never written to the log. */
static int hs_live(uint32_t s) { return s == (uint32_t)DNRC_HS_STARTING || s == (uint32_t)DNRC_HS_RUNNING || s == (uint32_t)DNRC_HS_SLEEPING; }
static void holder_off(otm_stream *c);
static void hs_mark_gone(void)
{
    G.hs_state = (uint32_t)DNRC_HS_NONE; G.hs_error = (uint32_t)DNRC_HE_HELPER_GONE; G.hs_gone = 1u; G.hs_owner = 0u; G.hs_closing = 0u; G.hs_beat_ms = 0u; G.hs_beat_seen = 0u;
    S.holder_forced_off++;
    lb("TCP/IP switched off because the holder program stopped (recorded: helper gone)"); le();
}
static otm_stream *dnr_stream(uint32_t serial)
{
    otm_stream *s;
    for (s = G.streams; s != NULL; s = s->next)
        if (s->dnr != 0u && s->serial == serial) return s;
    return NULL;
}
static unsigned dnr_count(uint32_t serial, uint32_t state)       /* entries of one stream (serial 0 = all streams) in one state */
{
    unsigned i, n = 0;
    for (i = 0; i < DNR_TAB; i++)
        if (G.dnr[i].state == state && (serial == 0u || G.dnr[i].serial == serial)) n++;
    return n;
}
static dnr_ent *dnr_by_seq(uint32_t seq)
{
    unsigned i;
    for (i = 0; i < DNR_TAB; i++)
        if ((G.dnr[i].state == DE_PEND || G.dnr[i].state == DE_ORPHAN) && G.dnr[i].seq == seq) return &G.dnr[i];
    return NULL;
}
static uint32_t dnr_new_seq(void)
{
    unsigned tries;
    for (tries = 0; tries <= DNR_TAB; tries++) {
        if (G.dnr_seq < OTM_DNR_SEQ_BASE || G.dnr_seq >= DNR_SEQ_END) G.dnr_seq = OTM_DNR_SEQ_BASE;
        G.dnr_seq++;
        if (dnr_by_seq(G.dnr_seq) == NULL) return G.dnr_seq;
    }
    return G.dnr_seq;
}
/* put one answer on the stream's read side.  0 = sent, 1 = the reader is full (dropped and counted), 2 = no memory (nothing was consumed; the caller retries) */
static int dnr_reply(otm_stream *st, const uint32_t *w, unsigned nw)
{
    mblk_t *m;
    unsigned i;
    if (!os_canputnext(st->rq)) { S.dnr_dropped_full++; return 1; }
    m = os_allocb(4u * nw, OS_BPRI_MED);
    if (m == NULL) { S.alloc_fail++; return 2; }
    m->b_datap->db_type = OS_M_PROTO;
    for (i = 0; i < nw; i++) { wr32n(m->b_wptr, w[i]); m->b_wptr += 4; }
    note_last(st, 'u', "dnr answer");
    os_putnext(st->rq, m);
    return 0;
}
static int dnr_put_lookup(otm_stream *st, uint32_t cookie, uint32_t status, uint32_t n, const uint8_t *addrs)
{
    uint32_t w[8];
    unsigned i;
    w[0] = OTM_DNR_A_LOOKUP; w[1] = cookie; w[2] = status; w[3] = n;
    for (i = 0; i < 4u; i++) w[4u + i] = (addrs != NULL && i < n) ? rd32n(addrs + 4u * i) : 0u;
    return dnr_reply(st, w, 8u);
}
static void dnr_log_status(otm_stream *st, uint32_t prim, uint32_t status, uint32_t n)
{
    static uint32_t n_dnr;
    if (!budget(&n_dnr, 40u, 50u)) return;
    lb("dnr answer s=");
    ld((long)st->serial);
    ls(" prim=");
    lx(prim);
    ls(" status=");
    ld((long)status);
    ls(" n=");
    ld((long)n);
    le();
}
/* stack error -> module status.  submit path: the error came back from ns_submit (-NS_E_x) or as the ERROR event of that request; result path: NS_EV_DNS_RESULT a0 */
static uint32_t dnr_status_submit(int code)
{
    if (code < 0) code = -code;
    switch (code) {
    case NS_E_NOMEM: case NS_E_AGAIN: return OTM_DNS_BUSY;
    case NS_E_INVAL: case NS_E_MSGSIZE: return OTM_DNS_BADNAME;
    case NS_E_NETDOWN: case NS_E_NETUNREACH: case NS_E_STALE: return OTM_DNS_NETDOWN;
    case NS_E_DNS_NOSERVER: return OTM_DNS_NOSERVER;
    default: return OTM_DNS_FAILED;
    }
}
static uint32_t dnr_status_result(uint32_t a0)
{
    switch ((int)a0) {
    case NS_E_OK: return OTM_DNS_OK;
    case NS_E_DNS_NOSERVER: return OTM_DNS_NOSERVER;
    case NS_E_NETUNREACH: case NS_E_NETDOWN: return OTM_DNS_NETDOWN;
    case NS_E_DNS_FAILED: return OTM_DNS_FAILED;
    case NS_E_NOMEM: return OTM_DNS_NOMEM;
    case NS_E_INVAL: case NS_E_MSGSIZE: return OTM_DNS_BADNAME;
    default: return OTM_DNS_FAILED;
    }
}
/* answer every lookup that is owed a NETDOWN; a block that cannot be allocated stays owed (bufcall + the next pump retry it), a closed stream's entry is freed */
static void dnr_flush_owed(void)
{
    unsigned i;
    for (i = 0; i < DNR_TAB; i++) {
        dnr_ent *e = &G.dnr[i];
        otm_stream *st;
        int rc;
        if (e->state != DE_OWED) continue;
        st = dnr_stream(e->serial);
        if (st == NULL) { memset(e, 0, sizeof *e); continue; }
        rc = dnr_put_lookup(st, e->cookie, OTM_DNS_NETDOWN, 0u, NULL);
        if (rc == 2) { S.bufcalls++; os_bufcall(os_other(st->rq), 64u); continue; }
        if (rc == 0) { S.dnr_down_answers++; dnr_log_status(st, OTM_DNR_A_LOOKUP, OTM_DNS_NETDOWN, 0u); }
        memset(e, 0, sizeof *e);
    }
}
/* TCP/IP went off, or the stack stopped: every pending lookup is answered NETDOWN and the table is cleared BEFORE the stack drops its slots (seq 0 = nothing can match later) */
static void dnr_net_down(void)
{
    unsigned i;
    for (i = 0; i < DNR_TAB; i++) {
        dnr_ent *e = &G.dnr[i];
        if (e->state == DE_PEND) { e->state = DE_OWED; e->seq = 0u; }
        else if (e->state == DE_ORPHAN) memset(e, 0, sizeof *e);
    }
    G.ifc_valid = 0; G.dhcp_state = 0u; G.link_seen = 0; G.cfg_sent = 0;
    dnr_flush_owed();
}
/* a dnr stream closes: its pending lookups become orphans (the stack's slot is freed by its own timeout; the answer is dropped), at most OTM_DNR_ORPHANS are remembered */
static void dnr_stream_closed(otm_stream *st)
{
    unsigned i;
    for (i = 0; i < DNR_TAB; i++) {
        dnr_ent *e = &G.dnr[i];
        if (e->serial != st->serial) continue;
        if (e->state == DE_PEND) { e->state = DE_ORPHAN; S.dnr_orphaned++; }
        else if (e->state != DE_FREE) memset(e, 0, sizeof *e);
    }
    while (dnr_count(0u, DE_ORPHAN) > OTM_DNR_ORPHANS) {       /* forget the oldest: its answer will arrive as an unknown number and be dropped */
        dnr_ent *old = NULL;
        for (i = 0; i < DNR_TAB; i++)
            if (G.dnr[i].state == DE_ORPHAN && (old == NULL || (int32_t)(G.dnr[i].ord - old->ord) < 0)) old = &G.dnr[i];
        if (old == NULL) break;
        memset(old, 0, sizeof *old);
        S.dnr_orphan_evicted++;
    }
}
/* one event from the pump, BEFORE tpi sees it.  0 = not ours (tpi gets it), 1 = consumed, 2 = no memory for the answer: hold the event and retry (the have_held path) */
static int dnr_event(void)
{
    const ns_msg *ev = &G.ev;
    dnr_ent *e;
    otm_stream *st;
    uint32_t status, n = 0;
    int rc;
    if (ev->h.abi != NS_ABI_VERSION || ev->h.epoch != G.epoch) return 0;                    /* tpi_event counts the stale ones */
    if (ev->h.type == NS_EV_IFACE_EVENT) {
        if (ev->h.a0 == NS_IFE_ADDRS && ev->h.len >= sizeof G.ifc) { memcpy(&G.ifc, ev->payload, sizeof G.ifc); G.ifc_valid = 1; }
        if (ev->h.a0 == NS_IFE_DHCP) G.dhcp_state = ev->h.a1;
        if (ev->h.a0 == NS_IFE_LINK) { G.link_seen = 1; G.link = ev->h.a1 != 0u; }
        return 0;
    }
    if (ev->h.type == NS_EV_STOPPED) { dnr_net_down(); return 0; }
    if (ev->h.type != NS_EV_DNS_RESULT && !(ev->h.type == NS_EV_ERROR && ev->h.a1 == NS_REQ_DNS_QUERY)) return 0;
    if (ev->h.seq < OTM_DNR_SEQ_BASE || ev->h.seq > DNR_SEQ_END) return 0;
    e = dnr_by_seq(ev->h.seq);
    if (e == NULL) { S.dnr_unknown_ev++; return 1; }
    if (e->state == DE_ORPHAN) { memset(e, 0, sizeof *e); S.dnr_orphan_dropped++; return 1; }
    st = dnr_stream(e->serial);
    if (st == NULL) { memset(e, 0, sizeof *e); S.dnr_orphan_dropped++; return 1; }
    if (ev->h.type == NS_EV_ERROR) {
        status = dnr_status_submit((int)ev->h.a0);
    } else {
        status = dnr_status_result(ev->h.a0);
        if (status == OTM_DNS_OK) {
            if (ev->h.a1 >= 1u && ev->h.a1 <= 4u && ev->h.len == 4u * ev->h.a1) n = ev->h.a1;
            else status = OTM_DNS_FAILED;
        }
    }
    rc = dnr_put_lookup(st, e->cookie, status, n, ev->payload);
    if (rc == 2) { S.bufcalls++; os_bufcall(os_other(st->rq), 64u); return 2; }
    S.dnr_answers++;
    if (rc == 0) dnr_log_status(st, OTM_DNR_A_LOOKUP, status, n);
    memset(e, 0, sizeof *e);
    return 1;
}
static void otm_pump(void);
static void lower_pump(void);
static int el_submit(void *ctx, uint16_t type, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, const void *pl, uint32_t n);
/* one message of a dnr stream.  1 = no memory, the message is back at the head of the queue and a bufcall is set (nothing was done yet or what was done is harmless to repeat), 0 = consumed */
static int dnr_down(otm_stream *st, queue_t *wq, mblk_t *mp)
{
    unsigned type = mp->b_datap->db_type;
    const uint8_t *p;
    size_t len;
    uint32_t prim, cookie, namelen = 0u, status = OTM_DNS_NOTSUPPORTED;
    uint32_t w[17];
    unsigned nw = 3u;
    int rc = 0;
    if (type == OS_M_FLUSH) {
        if (mp->b_rptr != mp->b_wptr && (mp->b_rptr[0] & TPI_FLUSHW)) os_flushq(wq, 1);
        if (mp->b_rptr != mp->b_wptr && (mp->b_rptr[0] & TPI_FLUSHR)) {
            mp->b_rptr[0] = (uint8_t)(mp->b_rptr[0] & ~TPI_FLUSHW);
            os_qreply(wq, mp);
            return 0;
        }
        os_freemsg(mp);
        return 0;
    }
    if (type != OS_M_PROTO && type != OS_M_PCPROTO) { os_freemsg(mp); return 0; }       /* data on a dnr stream is not part of the protocol */
    if (mp->b_cont != NULL) { os_freemsg(mp->b_cont); mp->b_cont = NULL; }               /* only the first block is read */
    p = mp->b_rptr;
    len = (size_t)(mp->b_wptr - mp->b_rptr);
    note_last(st, 'd', "dnr message");
    if (len < 8u) { S.dnr_short++; os_freemsg(mp); return 0; }
    prim = rd32n(p);
    cookie = rd32n(p + 4);
    memset(w, 0, sizeof w);
    w[0] = prim; w[1] = cookie;
    if (prim == OTM_DNR_IFACE_GET && len == 12u) {
        S.dnr_iface++;
        nw = 11u;
        if (G.ctl != NULL && G.inited && G.ifc_valid && (G.ifc.flags & NS_IFF_UP) != 0u && G.ifc.ip != 0u) {
            status = OTM_DNS_OK;
            w[3] = G.ifc.ip; w[4] = G.ifc.mask; w[5] = G.ifc.gw; w[6] = G.ifc.dns0; w[7] = (uint32_t)G.ifc.mtu; w[8] = 1u;
            w[9] = ((uint32_t)G.ifc.mac[0] << 24) | ((uint32_t)G.ifc.mac[1] << 16) | ((uint32_t)G.ifc.mac[2] << 8) | (uint32_t)G.ifc.mac[3];
            w[10] = ((uint32_t)G.ifc.mac[4] << 24) | ((uint32_t)G.ifc.mac[5] << 16);
        } else {
            status = OTM_DNS_NETDOWN;
        }
    } else if (prim == OTM_DNR_A_LOOKUP && len >= 12u && (namelen = rd32n(p + 8)) <= 255u && len - 12u == (size_t)namelen) {
        S.dnr_lookups++;
        nw = 8u;
        if (namelen == 0u) {
            status = OTM_DNS_BADNAME;
        } else if (G.ctl == NULL || !G.inited) {
            status = OTM_DNS_NETDOWN;                                                   /* TCP/IP is off: nothing is sent */
        } else {
            unsigned i, mine = 0, dup = 0, slot = DNR_TAB;
            for (i = 0; i < DNR_TAB; i++) {
                if (G.dnr[i].state == DE_FREE) { if (slot == DNR_TAB) slot = i; continue; }
                if (G.dnr[i].serial == st->serial && G.dnr[i].state == DE_PEND) { mine++; if (G.dnr[i].cookie == cookie) dup = 1; }
            }
            if (dup || mine >= OTM_DNR_PER_STREAM || slot == DNR_TAB) {
                status = OTM_DNS_BUSY;
                S.dnr_busy++;
            } else {
                ns_msg *m = &G.rq;
                uint32_t seq = dnr_new_seq();
                int sr;
                memset(&m->h, 0, sizeof m->h);
                m->h.abi = NS_ABI_VERSION; m->h.type = NS_REQ_DNS_QUERY; m->h.epoch = G.epoch; m->h.owner = OTM_OWNER; m->h.seq = seq; m->h.len = namelen;
                memcpy(m->payload, p + 12, namelen);
                sr = cb_ns_submit(NULL, m, sizeof(ns_hdr) + namelen);
                if (sr == 0) {
                    G.dnr[slot].serial = st->serial; G.dnr[slot].seq = seq; G.dnr[slot].cookie = cookie; G.dnr[slot].ord = ++G.dnr_ord; G.dnr[slot].state = DE_PEND; G.dnr[slot].kind = 0u;
                    os_freemsg(mp);
                    return 0;                                                            /* the answer comes with NS_EV_DNS_RESULT */
                }
                S.dnr_submit_err++;
                status = dnr_status_submit(sr);                                          /* the ERROR event of this request carries a seq nobody waits for any more */
                if (status == OTM_DNS_BUSY) S.dnr_busy++;
            }
        }
    } else if (prim == OTM_DNR_SET_ADDR && len == (size_t)DNRC_SET_ADDR_REQ) {
        uint32_t mode = rd32n(p + 8), ip = rd32n(p + 12), mask = rd32n(p + 16), gw = rd32n(p + 20), d0 = rd32n(p + 24), d1 = rd32n(p + 28);
        S.dnr_cfg++;
        if (G.ctl != NULL) status = OTM_DNS_BADSTATE;                                 /* only while TCP/IP is off: a change goes through switch-off, then on */
        else if (mode == 0u && ip == 0u && mask == 0u && gw == 0u && d0 == 0u && d1 == 0u) { G.cfg.manual = 0; status = OTM_DNS_OK; }
        else if (mode == 1u && ns_addr_valid(ip, mask, gw, d0, d1)) {
            G.cfg.manual = 1; G.cfg.ip = ip; G.cfg.mask = mask; G.cfg.gw = gw; G.cfg.dns0 = d0; G.cfg.dns1 = d1;
            status = OTM_DNS_OK;
        } else status = OTM_DNS_BADARG;
        if (status != OTM_DNS_OK) S.dnr_cfg_refused++;
    } else if (prim == OTM_DNR_IFACE_DOWN && len == (size_t)DNRC_DOWN_REQ) {
        uint32_t release = rd32n(p + 8);
        S.dnr_ifdown++;
        if (release > 1u) status = OTM_DNS_BADARG;
        else if (G.ctl == NULL || !G.el_live) status = OTM_DNS_NETDOWN;
        else {
            if (ethl_release_now(&G.el, release)) {                                   /* once; the stack's frame (DHCPRELEASE) goes down before the answer */
                otm_pump();
                lower_pump();
                G.dhcp_state = 0u;                                                    /* the stack sends no event for the state it just left: do not show the old lease state */
                G.ifc.flags &= ~(uint32_t)NS_IFF_UP;
                status = OTM_DNS_OK;
            } else status = (uint32_t)DNRC_ST_NOTSENT;                                /* a lower stream is gone: no release could be sent (the lease stays with the server until it expires) */
        }
    } else if (prim == OTM_DNR_DISK_TIMES && len >= (size_t)DNRC_DISK_HDR + DNRC_DISK_PER && (namelen = rd32n(p + 8)) >= 1u && namelen <= OTM_DNR_DISK_MAX && len == (size_t)DNRC_DISK_HDR + (size_t)DNRC_DISK_PER * namelen) {
        uint32_t k, ev_n = 0, cr = 0, rf = 0, cr_before = 0, ev_b = 0, rf_b = 0;
        /* round 56: only the live holder, on the stream that owns the holder state, may hand in times (the same rule as SEED_GET / SEED_PUT): any other program could fill the pool with times it
         * knows. NOT tied to the control stream: the holder sends this BEFORE it opens it (th_start: report STARTING, DISK_TIMES, SEED_GET, SET_ADDR, then ctl_open; test 59 is the real order). */
        int may = hs_live(G.hs_state) && G.hs_owner == st->serial;
        nw = DNRC_DISK_ANS / 4u;
        net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev_b, &cr_before, &rf_b);
        if (!may && G.disk_applied != mp) S.times_refused++;
        for (k = 0; may && k < namelen && G.disk_applied != mp; k++) {                      /* a retry of the same message after a memory wait does not apply its times again */
            const uint8_t *r = p + 12u + 12u * k;
            uint64_t tn = ((uint64_t)rd32n(r) << 32) | rd32n(r + 4);
            if (!G.disk_credited) {
#ifdef OTMOD_DEBUG_LINES   /* test build only: the duration the pool is given (ns), for the host replay of the credit rule */
                lb("DISKEV dur_ns="); ld((long)(uint32_t)(tn >> 32)); ls(":"); ld((long)(uint32_t)((tn >> 16) & 0xFFFFu)); ls(":"); ld((long)(uint32_t)(tn & 0xFFFFu)); le();
#endif
                net_port_entropy_event(NET_PORT_EV_DISK, tn, rd32n(r + 8));       /* the one call per switch-on that may earn credit (the pool's own cap for disk is 24 of the 64 bits) */
            } else {                                                                /* later calls are mixed in and earn nothing: a program that invents times cannot fill the pool */
                uint8_t mb[13];
                unsigned bi;
                uint32_t blocks = rd32n(r + 8);
                mb[0] = (uint8_t)NET_PORT_EV_DISK;
                for (bi = 0; bi < 8u; bi++) mb[1 + bi] = (uint8_t)(tn >> (8u * bi));
                for (bi = 0; bi < 4u; bi++) mb[9 + bi] = (uint8_t)(blocks >> (8u * bi));
                net_port_entropy_mix_credit(mb, sizeof mb, 0u);
                S.dnr_disk_uncredited++;
            }
            S.dnr_disk_events++;
        }
        if (may) { G.disk_credited = 1; G.disk_applied = mp; }
        net_port_entropy_event_stats(NET_PORT_EV_DISK, &ev_n, &cr, &rf);
        status = may ? OTM_DNS_OK : OTM_DNS_BADSTATE;
        w[3] = cr - cr_before;                    /* round 36b: the credit of THIS call (the pool keeps the total, capped at 24 per pool) */
    } else if ((prim == (uint32_t)DNRC_SEED_GET && len == (size_t)DNRC_SEED_GET_REQ) || (prim == (uint32_t)DNRC_SEED_PUT && len == (size_t)DNRC_SEED_PUT_REQ)) {
        /* round 35f: the seed file of the TCP/IP Holder.  Always a FULL-size answer.  Only the live holder (state STARTING/RUNNING/SLEEPING and the owner of this stream) may use them: any other
         * program gets BADSTATE and nothing happens (it could otherwise fill the pool with bytes of its choice).  The module keeps no file and logs nothing; the 32 bytes are never copied anywhere but the pool. */
        int is_get = prim == (uint32_t)DNRC_SEED_GET;
        unsigned alen = is_get ? (unsigned)DNRC_SEED_GET_ANS : (unsigned)DNRC_SEED_PUT_ANS;
        uint32_t bits = 0u;
        mblk_t *r;
        if (!os_canputnext(st->rq)) { S.dnr_dropped_full++; os_freemsg(mp); return 0; }
        r = os_allocb(alen, OS_BPRI_MED);
        if (r == NULL) { S.alloc_fail++; S.retries++; S.bufcalls++; os_bufcall(wq, 64u); os_putbq(wq, mp); return 1; }      /* nothing was done yet: the retry is safe */
        r->b_datap->db_type = OS_M_PROTO;
        if (!(hs_live(G.hs_state) && G.hs_owner == st->serial)) { status = OTM_DNS_BADSTATE; S.seed_refused++; }
        else status = OTM_DNS_OK;
        wr32n(r->b_wptr, prim); r->b_wptr += 4;
        wr32n(r->b_wptr, cookie); r->b_wptr += 4;
        wr32n(r->b_wptr, status); r->b_wptr += 4;
        if (is_get) {
            uint8_t seed[32];
            memset(seed, 0, sizeof seed);
            if (status == OTM_DNS_OK) { net_port_seed_export(seed); S.seed_get++; }
            memcpy(r->b_wptr, seed, sizeof seed); r->b_wptr += sizeof seed;
            memset(seed, 0, sizeof seed);
        } else {
            if (status == OTM_DNS_OK) {
                bits = net_port_seed_import(p + 16, rd32n(p + 8) != 0u, rd32n(p + 12) != 0u);     /* round 36: the POOL decides (credit once per pool = per boot; its own exports earn 0): no per-period flag here, so a control-stream close cannot give a second credit */
                S.seed_put++;
            }
            wr32n(r->b_wptr, bits); r->b_wptr += 4;
        }
        note_last(st, 'u', "dnr answer");
        os_putnext(st->rq, r);
        os_freemsg(mp);
        return 0;
    } else if (prim == (uint32_t)DNRC_ENTROPY_TIMES) {                          /* NO answer: the holder passes the time words of input events it took from its queue */
        uint32_t en = len >= (size_t)DNRC_ENT_HDR ? rd32n(p + 8) : 0u, ek;
        if (!(hs_live(G.hs_state) && G.hs_owner == st->serial)) S.times_refused++;       /* round 56: only the live holder's stream (the same rule as SEED_GET / SEED_PUT); no answer to this call, so nothing is said back */
        else if (en >= 1u && en <= (uint32_t)DNRC_ENT_MAX && len == (size_t)DNRC_ENT_HDR + (size_t)DNRC_ENT_PER * en) {
            uint32_t now_ms = net_port_millis();
            if (now_ms - G.ent_win_t >= 1000u) { G.ent_win_t = now_ms; G.ent_win_n = 0u; }
            for (ek = 0; ek < en; ek++) {
                if (G.ent_win_n >= OTM_ENT_PER_SECOND) { S.input_flooded++; continue; }      /* a flood costs a counter, no pool work */
                G.ent_win_n++;
                otm_input_event(rd32n(p + 12u + 8u * ek), rd32n(p + 16u + 8u * ek));
            }
        } else S.dnr_short++;
        os_freemsg(mp);
        return 0;
    } else if (prim == (uint32_t)DNRC_HOLDER_BEAT) {                              /* NO answer: preemptive heartbeat task refreshes the timer while RUNNING */
        if (len == (size_t)DNRC_BEAT_REQ && rd32n(p + 8) == 0u &&
            G.hs_state == (uint32_t)DNRC_HS_RUNNING && G.hs_owner == st->serial &&
            !(G.ctl == NULL && G.hs_gone != 0u)) {
            G.hs_beat_ms = net_port_millis();
            G.hs_beat_seen = 1u;
        }
        os_freemsg(mp);
        return 0;
    } else if (prim == DNRC_HOLDER_STATE && len == (size_t)DNRC_HOLDER_REQ) {
        if (rd32n(p + 8) > (uint32_t)DNRC_HS_FAILED || rd32n(p + 16) != 0u) status = OTM_DNS_BADARG;
        else if (rd32n(p + 12) == (uint32_t)DNRC_HE_CLOSING) {                 /* "I close the control stream on purpose": only the owner, nothing else changes */
            if (rd32n(p + 8) != 0u) status = OTM_DNS_BADARG;
            else if (hs_live(G.hs_state) && G.hs_owner != 0u && G.hs_owner != st->serial && dnr_stream(G.hs_owner) != NULL) status = OTM_DNS_BADSTATE;
            else { if (hs_live(G.hs_state) && G.hs_owner == st->serial) G.hs_closing = 1u; status = OTM_DNS_OK; }
        } else if (rd32n(p + 12) == (uint32_t)DNRC_HE_ACK_GONE) {             /* "the helper-gone line is written": the sticky record ends */
            if (rd32n(p + 8) != 0u) status = OTM_DNS_BADARG;
            else if (!hs_live(G.hs_state) || G.hs_owner != st->serial) status = OTM_DNS_BADSTATE;      /* only the live holder can say it wrote the line (the next holder writes it after it said STARTING) */
            else { G.hs_gone = 0u; status = OTM_DNS_OK; }
        }
        else if (hs_live(G.hs_state) && G.hs_owner != 0u && G.hs_owner != st->serial && dnr_stream(G.hs_owner) != NULL) status = OTM_DNS_BADSTATE;      /* a second program may not speak for a live holder */
        else {
            uint32_t nstate = rd32n(p + 8);
            if (nstate == (uint32_t)DNRC_HS_RUNNING && G.ctl == NULL && G.hs_gone != 0u) {
                status = OTM_DNS_BADSTATE;               /* timed-out holder resuming after fail-closed may not enter zombie RUNNING without a control stream */
            } else {
                int same_running = (nstate == (uint32_t)DNRC_HS_RUNNING && G.hs_state == (uint32_t)DNRC_HS_RUNNING && G.hs_owner == st->serial);
                if (!hs_live(nstate) && hs_live(G.hs_state) && G.hs_owner == st->serial && G.ctl != NULL && G.ctl->orphan == 0u)
                    holder_off(G.ctl);                   /* the owner says NONE/FAILED but the control stream is still open (its close failed or never arrived): no network without a holder */
                G.hs_state = nstate; G.hs_error = rd32n(p + 12);
                G.hs_owner = hs_live(G.hs_state) ? st->serial : 0u;
                G.hs_closing = 0u;
                if (nstate == (uint32_t)DNRC_HS_RUNNING) {
                    G.hs_beat_ms = net_port_millis();
                    G.hs_beat_seen = same_running ? 1u : 0u;
                } else {
                    G.hs_beat_ms = 0u;
                    G.hs_beat_seen = 0u;
                }
                status = OTM_DNS_OK;
            }
        }
    } else if (prim == OTM_DNR_STATUS_GET && len == (size_t)DNRC_STATUS_REQ) {
        S.dnr_status++;
        nw = DNRC_STATUS_ANS / 4u;
        status = OTM_DNS_OK;
        w[3] = G.ctl != NULL ? 1u : 0u;
        if (G.ctl != NULL && G.inited) {
            if (G.ifc_valid) {
                w[4] = G.ifc.flags; w[6] = G.ifc.lease_s; w[7] = G.ifc.ip; w[8] = G.ifc.mask; w[9] = G.ifc.gw; w[10] = G.ifc.dns0; w[11] = G.ifc.dns1; w[12] = (uint32_t)G.ifc.mtu;
                w[13] = ((uint32_t)G.ifc.mac[0] << 24) | ((uint32_t)G.ifc.mac[1] << 16) | ((uint32_t)G.ifc.mac[2] << 8) | (uint32_t)G.ifc.mac[3];
                w[14] = ((uint32_t)G.ifc.mac[4] << 24) | ((uint32_t)G.ifc.mac[5] << 16);
            }
            if (G.link_seen) w[4] = (w[4] & ~(uint32_t)NS_IFF_LINK) | (G.link ? (uint32_t)NS_IFF_LINK : 0u);
            w[5] = G.dhcp_state;
        }
        w[15] = G.hs_state; w[16] = (G.hs_gone != 0u && G.hs_state == (uint32_t)DNRC_HS_NONE) ? (uint32_t)DNRC_HE_HELPER_GONE : G.hs_error;
    } else {
        S.dnr_notsupp++;
        status = OTM_DNS_NOTSUPPORTED;
        nw = 3u;
    }
    w[2] = status;
    rc = dnr_reply(st, w, nw);
    if (rc == 2) {
        S.retries++;
        S.bufcalls++;
        os_bufcall(wq, 64u);
        os_putbq(wq, mp);
        return 1;
    }
    if (rc == 0) dnr_log_status(st, prim, status, 0u);
    if (G.disk_applied == mp) G.disk_applied = NULL;
    os_freemsg(mp);
    return 0;
}

/* ---------------------------------------------------------------------------------------------------- pump */
static const char *ev_name(unsigned t)
{
    switch (t) {
    case NS_EV_OPENED: return "OPENED";
    case NS_EV_BOUND: return "BOUND";
    case NS_EV_LISTENING: return "LISTENING";
    case NS_EV_CONNECTED: return "CONNECTED";
    case NS_EV_CONN_IND: return "CONN_IND";
    case NS_EV_DATA_IND: return "DATA_IND";
    case NS_EV_DATA_FROM: return "DATA_FROM";
    case NS_EV_ORDREL_IND: return "ORDREL_IND";
    case NS_EV_SEND_CREDIT: return "SEND_CREDIT";
    case NS_EV_DISCONNECTED: return "DISCONNECTED";
    case NS_EV_ERROR: return "ERROR";
    case NS_EV_STOPPED: return "STOPPED";
    case NS_EV_CONN_CANCEL: return "CONN_CANCEL";
    default: return "event";
    }
}

static void lower_pump(void);
static void ctl_closed(otm_stream *st);
static void holder_gone(otm_stream *st);
static void unl_timeouts(void);
static void otm_pump(void)
{
    unsigned rounds;
    if (!G.inited) return;
    if (G.in_pump) { G.pump_again = 1; return; }
    G.in_pump = 1;
    S.pumps++;
    for (rounds = 0; rounds < 32u; rounds++) {
        unsigned n = 0, i;
        otm_stream *st;
        G.pump_again = 0;
        for (i = 0; i < 64u; i++) {
            if (G.have_held) G.have_held = 0;
            else if (ns_poll(&G.ns, &G.ev, 0u) != 0) break;
            S.ev_in++;
            if (G.ev.h.type == NS_EV_FRAME_OUT) {            /* a frame for the wire: through ethlink to the lower stream of its Ethertype; with TCP/IP off it is dropped */
                if (G.el_live) (void)ethl_frame_out(&G.el, G.ev.payload, G.ev.h.len);
                n++;
                continue;
            }
            if (G.ev.h.type == NS_EV_IFACE_EVENT) {          /* round 12: the facts of DHCP and the address, always in the log (few lines) */
                static uint32_t n_ife;
                if (budget(&n_ife, 80u, 0u)) {
                    lb("IFACE kind="); ld((long)G.ev.h.a0);
                    ls(G.ev.h.a0 == NS_IFE_LINK ? " (link) up=" : G.ev.h.a0 == NS_IFE_DHCP ? " (dhcp state) " : G.ev.h.a0 == NS_IFE_ADDRS ? " (addrs) ip=" : " a1=");
                    lx(G.ev.h.a1); ls(" a2="); lx(G.ev.h.a2); ls(" a3="); lx(G.ev.h.a3);
                    le();
                }
            }
            if (budget(&G.n_ev, 30u, 100u)) {
                lb("ns event ");
                ls(ev_name(G.ev.h.type));
                ls(" h=");
                ld((long)G.ev.h.handle);
                ls(" a0=");
                ld((long)G.ev.h.a0);
                ls(" a1=");
                ld((long)G.ev.h.a1);
                ls(" len=");
                ld((long)G.ev.h.len);
                le();
            }
            {
                int dr = dnr_event();                                          /* E5: the events of the dnr streams, and the interface cache */
                if (dr == 2) { G.have_held = 1; S.held_events++; break; }
                if (dr == 1) { n++; continue; }
            }
            if (tpi_event(&G.hub, &G.ev) == TPI_RETRY) { G.have_held = 1; S.held_events++; break; }
            n++;
        }
        tpi_hub_run(&G.hub);
        for (st = G.streams; st != NULL; st = st->next)
            if (st->raw == 0u && st->dnr == 0u) tpi_rsrv(&st->ep);
        dnr_flush_owed();
        if (n == 0u && !G.pump_again && !G.have_held) break;
        if (G.have_held && n == 0u) break;         /* no memory: the next tick retries */
    }
    G.in_pump = 0;
    if (G.el_live) {
        int k;
        if (G.cfg.manual && !G.cfg_sent && ethl_configured(&G.el)) {                  /* the typed address: the interface came up without DHCP, so nothing has been asked of the network */
            G.cfg_sent = (el_submit(NULL, NS_REQ_SET_ADDR, G.cfg.ip, G.cfg.mask, G.cfg.gw, G.cfg.dns0, G.cfg.dns1 != 0u ? (const void *)&G.cfg.dns1 : NULL, G.cfg.dns1 != 0u ? 4u : 0u) == 0);        /* a refused submit leaves cfg_sent 0 and the next pump tries again */
        }
        if (!G.logged_cfg && ethl_configured(&G.el)) {
            const dlpi *d0 = ethl_inst(&G.el, 0), *d1 = ethl_inst(&G.el, 1);
            G.logged_cfg = 1;
            lb("ETH configured: mac"); lbytes(G.el.mac, 6);
            ls(" address came from BIND_ACK: ip="); ld(d0->mac_from_bind); ls(" arp="); ld(d1->mac_from_bind);
            ls(d0->mac_from_bind ? " (reading A: BIND_ACK carries the address)" : " (reading B: DL_PHYS_ADDR_ACK gave it)");
            ls(" style="); lx(d0->style); ls(" max_sdu="); ld((long)d0->max_sdu);
            le();
        }
        for (k = 0; k < 2; k++) {
            const dlpi *dd = ethl_inst(&G.el, k);
            if (!(G.logged_fail & (1u << k)) && dlpi_get_state(dd) == DLS_FAILED) {
                G.logged_fail |= 1u << k;
                lb("ETH FAIL: DLPI instance "); ld(k); ls(k == 0 ? " (IP 0x0800)" : " (ARP 0x0806)"); ls(" refused a step, DL_ error="); lx(dd->fail_code);
                le();
                if (dd->fail_why != DLW_OTHER && dd->fail_why != DLW_NONE) {
                    lb("ETH FAIL: "); ls(dlpi_why_text(dd->fail_why));
                    ls(" (BIND_ACK address "); ls((dd->zero_mac_seen & 2u) ? "all-zero" : "none/other");
                    ls(", PHYS_ADDR_ACK address "); ls((dd->zero_mac_seen & 4u) ? "all-zero" : "none/other"); ls(")");
                    le();
                }
            }
        }
    }
    lower_pump();
}

/* ---------------------------------------------------------------------------------------------------- memory report */
#ifdef NET_LWIP_STATS
#include "lwip/stats.h"
#include "lwip/memp.h"
#endif
/* one line: what the module holds.  OT allocations: allocb blocks handed to OT (total; OT frees them), wrapper blocks from OTAllocMem (live = allocs - frees, must be 0
 * when idle); NetStack handles of the module's owner; lwIP heap and pools when the build has statistics (-DNET_LWIP_STATS, make STATS=1; off by default on the target). */
void otm_mem_report(const char *tag)
{
    S.mem_reports++;
    lb("mem ");
    ls(tag);
    ls(": streams=");
    ld((long)S.streams_now);
    ls(" wrappers_live=");
    ld((long)(S.mem_allocs - S.mem_frees));
    ls(" wrapper_allocs=");
    ld((long)S.mem_allocs);
    ls(" allocb_total=");
    ld((long)S.blk_allocs);
    ls(" alloc_fail=");
    ld((long)S.alloc_fail);
    if (G.inited) {
        ls(" ns_tcp_handles=");
        ld((long)ns_owner_count(&G.ns, OTM_OWNER, NS_KIND_TCP));
        ls(" ns_udp_handles=");
        ld((long)ns_owner_count(&G.ns, OTM_OWNER, NS_KIND_UDP));
    }
#ifdef NET_LWIP_STATS
    ls(" lwip_heap_used=");
    ld((long)lwip_stats.mem.used);
    ls("/");
    ld((long)lwip_stats.mem.avail);
    ls(" max=");
    ld((long)lwip_stats.mem.max);
    ls(" tcp_pcb=");
    ld((long)lwip_stats.memp[MEMP_TCP_PCB]->used);
    ls(" tcp_listen=");
    ld((long)lwip_stats.memp[MEMP_TCP_PCB_LISTEN]->used);
    ls(" tcp_seg=");
    ld((long)lwip_stats.memp[MEMP_TCP_SEG]->used);
    ls(" udp_pcb=");
    ld((long)lwip_stats.memp[MEMP_UDP_PCB]->used);
    ls(" pbuf=");
    ld((long)lwip_stats.memp[MEMP_PBUF]->used);
    ls(" pbuf_pool=");
    ld((long)lwip_stats.memp[MEMP_PBUF_POOL]->used);
#endif
    le();
}

/* ---------------------------------------------------------------------------------------------------- timer and deferred task */
static void ensure_timer(queue_t *rq)
{
    if (G.tmr != NULL) return;
    G.tmr = os_timer_alloc(rq, 8u);
    if (G.tmr == NULL) {
        lb("mi_timer_alloc failed: no tick source, the pump runs after every put/service call only");
        le();
        S.timer_mode = 0;
        return;
    }
    G.tmr_q = rq;
    S.timer_mode = 1;
    G.tmr_last_ms = net_port_millis();
    os_timer_arm(G.tmr, OTM_TIMER_MS);
    lb("tick source: Mentat timer (mi_timer_alloc/mi_timer) on read queue ");
    lp(rq);
    ls(" every ");
    ld(OTM_TIMER_MS);
    ls(" ms");
    le();
}

/* The timer is owned by the read queue `q` and must go to another stream (q is closing, or is an orphan): the control stream first (it is the one that needs ticks while TCP/IP is on),
 * else an endpoint stream.  Returns 1 when a timer runs afterwards. (review of afce5c66, finding 1: the orphan used to keep it and the next holder's session had no ticks) */
static otm_stream *timer_host(queue_t *q)
{
    otm_stream *o;
    if (G.ctl != NULL && G.ctl->rq != q && G.ctl->orphan == 0u) return G.ctl;
    for (o = G.streams; o != NULL; o = o->next)
        if (o->rq != q && o->orphan == 0u && o->raw == 0u && o->dnr == 0u) return o;
    return NULL;
}
static int timer_release(queue_t *q)
{
    otm_stream *h;
    if (G.tmr == NULL || G.tmr_q != q) return G.tmr != NULL;
    (void)os_timer_cancel(G.tmr);
    os_timer_free(G.tmr);
    G.tmr = NULL;
    G.tmr_q = NULL;
    h = timer_host(q);
    if (h != NULL) ensure_timer(h->rq);
    return G.tmr != NULL;
}
static int timer_on_orphan(void)
{
    otm_stream *o;
    if (G.tmr == NULL) return 0;
    for (o = G.streams; o != NULL; o = o->next) if (o->rq == G.tmr_q && o->orphan != 0u) return 1;
    return 0;
}

/* stream dump: what is still open and what each stream could be waiting for */
void otm_dump_streams(const char *why)
{
    otm_stream *o;
    lb("streams (");
    ls(why);
    ls("): open=");
    ld((long)S.streams_now);
    ls(" opens=");
    ld((long)S.opens);
    ls(" closes=");
    ld((long)S.closes);
    ls(" ticks=");
    ld((long)S.ticks);
    ls(" timer_q=");
    lp(G.tmr_q);
#ifdef OTMOD_DEBUG_LINES   /* round 35d: the key-event counters are part of the TEST build only; the shipped module neither formats nor keeps them in a text line */
    {   unsigned ev, cr, rf;
        net_port_entropy_event_stats(NET_PORT_EV_INPUT, &ev, &cr, &rf);
        ls(" INPUT events=");  ld((long)S.input_events);
        ls(" dropped=");       ld((long)S.input_dropped);
        ls(" flooded=");       ld((long)S.input_flooded);
        ls(" pool_events=");   ld((long)ev);
        ls(" pool_credit=");   ld((long)cr);
        ls(" total_credit=");  ld((long)net_port_entropy_credit());
    }
#endif
    le();
    for (o = G.streams; o != NULL; o = o->next) {
        lb("  stream serial=");
        ld((long)o->serial);
        ls(" kind=");
        ls(kname(o->kind));
        ls(" rq=");
        lp(o->rq);
        ls(" rq_msgs=");
        ld((long)os_qsize(o->rq));
        ls(" wq_msgs=");
        ld((long)os_qsize(os_other(o->rq)));
        ls(" age_ticks=");
        ld((long)(S.ticks - o->open_ticks));
        ls(" age_ms=");
        ld((long)(net_port_millis() - o->open_ms));
        ls(" opened_at_tick=");
        ld((long)o->open_ticks);
        ls(" last=");
        { char d[2]; d[0] = o->last_dir; d[1] = '\0'; ls(d); }
        ls(":");
        ls(o->last_name != NULL ? o->last_name : "-");
        ls(" last_age_ticks=");
        ld((long)(S.ticks - o->last_ticks));
        if (o->dnr != 0u) {
            ls(" dnr_pending=");
            ld((long)dnr_count(o->serial, DE_PEND));
        } else if (o->raw == 0u) {
            ls(" tpi_state=");
            ld((long)o->ep.state);
            ls(" nss=");
            ld((long)o->ep.nss);
            ls(" plan=");
            ld((long)o->ep.plan);
            ls(" rx_queued=");
            ld((long)o->ep.rx_n);
            ls(" retry_why=");
            ld((long)o->ep.retry_why);
        }
        ls(o->rq == G.tmr_q ? " OWNS-TIMER" : "");
        le();
    }
}

/* entropy from the clock: the microsecond clock read at the 16 back-to-back OPEN samples (tag 0xE0000000 and up) and then at every tick.  A tick is NOT
 * random (100 ms), but its delivery time jitters (interrupt latency, scheduling).  ONE stream of intervals, ONE feed state (G.ent_tick), ONE block
 * rule and ONE cap of ENT_TICK_CAP (16) bits for open samples and ticks together: ent_tick_rule.h (1 bit per block of 8 intervals, at least 6 of the 7
 * neighbour differences of the intervals shifted right by 4 pairwise different, not a repeat of the previous block; the first block is the baseline).
 * An ASSUMPTION made by a person, its effect on a real Mac UNKNOWN.  The 16 open samples give 15 intervals: one baseline block plus 7 intervals that
 * the first tick intervals complete.  Without a fine clock (or on a deterministic emulator) nothing is credited; the mixing still happens. */
static void entropy_sample(uint32_t us, uint32_t tag)
{
    uint32_t smp[3];
    unsigned bits = ent_tick_feed(&G.ent_tick, us);
    uint32_t d = us - G.ent_last_us;
    S.entropy_bits_tick += bits;
    smp[0] = us; smp[1] = d; smp[2] = tag;
    net_port_entropy_mix_credit(smp, sizeof smp, bits);
    G.ent_last_us = us;
    S.entropy_samples++;
#ifdef OTMOD_DEBUG_LINES   /* TEST build only (step 1 of the tick-data work): the raw tick delta in us, the first 700 tick samples, for analysis of the tick-credit rule. Not in the shipped module. */
    if (tag < 0xE0000000u) {
        static unsigned tickev_n;
        if (tickev_n < 700u) { tickev_n++; lb("TICKEV d_us="); ld((long)d); le(); }
    }
#endif
}

static void on_tick(void)
{
    uint32_t now = net_port_millis();
    S.ticks++;
    if (S.streams_now == 0u) {
        /* no stream is open: nothing may tick.  Cannot happen when close frees the timer; if it does, say so and stop the timer. */
        S.ticks_stray++;
        if (S.ticks_stray <= 3u) {
            lb("STRAY tick n=");
            ld((long)S.ticks);
            ls(" with no stream open (ticks at the last close=");
            ld((long)S.ticks_at_last_close);
            ls("): freeing the timer");
            le();
        }
        if (G.tmr != NULL) { (void)os_timer_cancel(G.tmr); os_timer_free(G.tmr); G.tmr = NULL; G.tmr_q = NULL; }
        return;
    }
    if (S.ticks <= 3u || S.ticks % 100u == 0u) {
        lb("tick n=");
        ld((long)S.ticks);
        ls(" dt_ms=");
        ld((long)(now - G.tmr_last_ms));
        ls(" now_ms=");
        ld((long)now);
        ls(" level=");
        ld((long)os_exec_level());
        ls(" task=");
        ld((long)os_task_id());
        le();
    }
    G.tmr_last_ms = now;
#ifdef OTMOD_DEBUG_LINES
    if (S.ticks % 10u == 0u && (S.input_events != G.prn_ev || S.input_dropped != G.prn_dr || S.input_flooded != G.prn_fl)) {   /* test builds only (lb): counters of the input timing path, a line when they changed */
        unsigned ev, cr, rf;
        G.prn_ev = S.input_events; G.prn_dr = S.input_dropped; G.prn_fl = S.input_flooded;
        net_port_entropy_event_stats(NET_PORT_EV_INPUT, &ev, &cr, &rf);
        lb("INPUTSTAT events=");  ld((long)S.input_events);
        ls(" dropped=");          ld((long)S.input_dropped);
        ls(" flooded=");          ld((long)S.input_flooded);
        ls(" pool_events=");      ld((long)ev);
        ls(" pool_credit=");      ld((long)cr);
        ls(" total_credit=");     ld((long)net_port_entropy_credit());
        le();
    }
#endif
#ifdef OTMOD_DEBUG_LINES   /* test build only (round 35e): is the pool ready, how much is credited, how many values were drawn before ready, how many DNS queries went out marked weak */
    if (S.ticks % 10u == 0u) {
        extern unsigned ns_ports_redrawn(void);
        static uint32_t last_key;
        uint32_t key = (uint32_t)net_port_entropy_ready() | (net_port_entropy_credit() << 1) | (net_port_rand_unready_draws() << 10) | (G.ns.st.dns_weak_seed << 18) | (ns_ports_redrawn() << 26);
        if (key != last_key) {
            last_key = key;
            static int src_done;
            if (!src_done) {   /* first ENTSTATE only: where the credit came from (rx and the seed file are not exposed by a getter; "rest" = total - disk - tick - input, i.e. seed + rx) */
                uint32_t dev, dcr, drf, iev, icr, irf;
                src_done = 1;
                net_port_entropy_event_stats(NET_PORT_EV_DISK, &dev, &dcr, &drf);
                net_port_entropy_event_stats(NET_PORT_EV_INPUT, &iev, &icr, &irf);
                lb("ENTSRC disk="); ld((long)dcr);
                ls(" tick="); ld((long)S.entropy_bits_tick);
                ls(" input="); ld((long)icr);
                ls(" total="); ld((long)net_port_entropy_credit());
                ls(" rest(seed+rx)="); ld((long)((long)net_port_entropy_credit() - (long)dcr - (long)S.entropy_bits_tick - (long)icr));
                le();
            }
            lb("ENTSTATE ready="); ld((long)net_port_entropy_ready());
            ls(" credit="); ld((long)net_port_entropy_credit());
            ls(" unready_draws="); ld((long)net_port_rand_unready_draws());
            ls(" dns_weak="); ld((long)G.ns.st.dns_weak_seed);
            ls(" ports_redrawn="); ld((long)ns_ports_redrawn());
            le();
        }
    }
#endif
    unl_timeouts();
    if (G.hb_drain_ticks > 0u) {
        if (--G.hb_drain_ticks == 0u) {
            otm_stream *dc = G.hb_drain_ctl;
            G.hb_drain_ctl = NULL;
            if (dc != NULL) holder_off(dc);
        }
    } else if (G.hs_beat_seen != 0u && G.hs_state == (uint32_t)DNRC_HS_RUNNING && G.hs_owner != 0u && G.hs_closing == 0u &&
        (uint32_t)(now - G.hs_beat_ms) >= OTM_HOLDER_BEAT_TIMEOUT_MS) {
        if (G.ctl != NULL && G.ctl->orphan == 0u && G.el_live && G.tmr != NULL) {
            lb("holder heartbeat timed out: draining DHCPRELEASE before unlink"); le();
            G.hs_beat_ms = 0u; G.hs_beat_seen = 0u;
            G.ctl->orphan = 1u;
            G.hb_drain_ctl = G.ctl;
            G.hb_drain_ticks = OTM_HOLDER_DRAIN_TICKS;
            ethl_control_closed(&G.el);
            otm_pump();
            lower_pump();
        } else {
            lb("holder heartbeat timed out: switching TCP/IP off"); le();
            if (G.ctl != NULL && G.ctl->orphan == 0u) holder_off(G.ctl);
            else hs_mark_gone();
        }
    }
    entropy_sample(net_port_micros(), S.ticks);
    if (G.act != G.act_seen) { G.act_seen = G.act; G.idle_ticks = 0u; G.idle_dumped = 0; }
    else if (++G.idle_ticks == OTM_IDLE_TICKS && !G.idle_dumped) {         /* idle watchdog: a stream that stays open after the client stopped */
        G.idle_dumped = 1;
        S.idle_dumps++;
        otm_dump_streams("idle watchdog: no open/close/write for 5 s");
    }
    otm_pump();
    if (G.tmr != NULL) os_timer_arm(G.tmr, OTM_TIMER_MS);
}

static void dt_proc(void *arg)
{
    (void)arg;
    G.dt_ran++;
    lb("deferred task ran: task=");
    ld((long)os_task_id());
    ls(" level=");
    ld((long)os_exec_level());
    ls(" remaining_stack=");
    ldrem(stack_rem());
    ls(G.entry_depth != 0u ? " (INSIDE a module procedure)" : " (after the procedure returned)");
    le();
}

/* ROUND 2 (live run loop1, 0x044d at PC 0x9421fff0 = the first word of dt_proc): the pointer that OT calls MUST be a transition vector.
 * In "code_pointers" mode elf2pef makes a function address that code takes (lis/addi) a PLAIN code address; only addresses that sit in
 * DATA (ADDR32 relocations: the streamtab) honour "tvect_pointers".  OT called our plain address through its cross-fragment glue
 * (r0 = word 0 of dt_proc, r2 = word 1, bctr) and jumped to 0x9421fff0.  So every pointer handed to OT goes through a data cell. */
static void (*const volatile dt_entry)(void *) = dt_proc;
/* The time of one physical key or mouse event, as the InputDevices library read it (hi, lo = the kernel's time words; nothing else about the event). Called from the
 * ENTROPY_TIMES request (the TCP/IP Holder owns the queue and the task). Only while TCP/IP is switched on (a control stream is open): otherwise the event is dropped before it touches the pool. The pool
 * gets the stack's OWN clock at the moment the task woke (monotonic, 64 bits, nanoseconds) as the event time and the library's words only as mixed-in data, so no
 * unit of the kernel's time is assumed (UNKNOWN). The pool's rules decide the credit: 1 bit at most per event, 20 ms apart, difference not 0 and not the last one,
 * 32 bits for all input. No event at all (nobody pressed a key): no credit and nothing waits for it. */
void otm_input_event(uint32_t hi, uint32_t lo)
{
    if (G.ctl == NULL || !G.inited) { S.input_dropped++; return; }
    S.input_events++;
    {   uint64_t us = net_port_micros64();
#ifdef OTMOD_DEBUG_LINES   /* TEST build only (round 35d): the time the pool is given, so a host replay of the credit rule can be compared with the pool's own count. Never in the shipped module: key timing says something about what a person types. */
        lb("INPUTEV us=");
        ld((long)(uint32_t)(us >> 32)); ls(":"); ld((long)(uint32_t)((us >> 16) & 0xFFFFu)); ls(":"); ld((long)(uint32_t)(us & 0xFFFFu));
        le();
#endif
        net_port_entropy_event(NET_PORT_EV_INPUT, us * 1000ull, lo ^ (hi * 0x9E3779B1u));
    }
}

void (*otm_ot_dt_entry(void))(void *) { return dt_entry; }

/* ---------------------------------------------------------------------------------------------------- NetStack instance */
static void entropy_sample(uint32_t us, uint32_t tag);
static int ensure_ns(void)
{
    tpi_env env;
    int rc;
    uint8_t mac[6];
    if (G.inited) return 1;
    if (G.init_failed) return 0;
    memset(&env, 0, sizeof env);
    env.mem.allocb = cb_allocb;
    env.mem.freeb = cb_freeb;
    env.ns_submit = cb_ns_submit;
    env.up_canput = cb_canput;
    env.up_put = cb_up_put;
    env.resolve = cb_resolve;
    env.wake = cb_wake;
    env.flush_write = cb_flush_write;
    memset(mac, 0, sizeof mac);
    /* Round 36b: NO pool reset here.  The pool lives exactly as long as the loaded fragment (its zeroed globals at load are the reset): the holder has already handed
     * in the disk times and the seed file before the first raw open, and a reset here wiped them (net50rb: 'credited 32', then ns_create saw 22).  A second ensure_ns in the
     * same fragment (after ns_destroy) mixes fresh values but credits the boot/clock seed and the open samples only ONCE per pool. */
    {
        uint32_t sd[2];
        sd[0] = os_random_seed();
        sd[1] = (uint32_t)(uintptr_t)&G;
        net_port_entropy_mix(sd, sizeof sd);
    }
    if (!G.pool_seeded) {
        G.pool_seeded = 1;
        net_port_copland_seed(mac, os_clock_secs());
        {   /* a few back-to-back readings of the microsecond clock: the low bits jitter with the machine's own timing (credit: see entropy_sample) */
            unsigned k;
            for (k = 0; k < OTM_ENT_OPEN_SAMPLES; k++) entropy_sample(net_port_micros(), 0xE0000000u + k);
        }
    } else {
        uint32_t t[2];
        t[0] = os_clock_secs(); t[1] = net_port_micros();
        net_port_entropy_mix(t, sizeof t);                       /* mixed, credited 0: this pool was seeded already */
    }
    G.epoch = ++gEpochCtr;
    rc = ns_create(&G.ns, G.epoch);
    if (rc == 0) S.ns_creates++;
    lb("ns_create epoch=");
    ld(G.epoch);
    ls(" rc=");
    ld(rc);
    ls(" entropy_credit_bits=");
    ld((long)net_port_entropy_credit());
    ls(" ready=");
    ld(net_port_entropy_ready());
    ls(" sizeof ns_t=");
    ld((long)sizeof(ns_t));
    ls(" hub=");
    ld((long)sizeof(tpi_hub));
    ls(" stream=");
    ld((long)sizeof(otm_stream));
    le();
    if (rc != 0) { G.init_failed = 1; return 0; }
    tpi_hub_init(&G.hub, &env, G.epoch);
    G.inited = 1;
    return 1;
}

/* ---------------------------------------------------------------------------------------------------- open / close */
int otm_open(unsigned kind, queue_t *q, uint32_t *devp, int oflag, int sflag, void *cred)
{
    otm_stream *st;
    int r;
    otm_enter("open");
    S.opens++;
    G.act++;
    r = os_open_comm(&G.head, sizeof(otm_stream), q, devp, oflag, sflag, cred);
    lb("open kind=");
    ls(kname(kind));
    ls(" rq=");
    lp(q);
    ls(" wq=");
    lp(os_other(q));
    ls(" dev=");
    lx(devp != NULL ? *devp : 0u);
    ls(" oflag=");
    lx((uint32_t)oflag);
    ls(" sflag=");
    ld(sflag);
    ls(" mi_open_comm=");
    ld(r);
    ls(" q_ptr(rq)=");
    lp(os_q_ptr(q));
    ls(" q_ptr(wq)=");
    lp(os_q_ptr(os_other(q)));
    ls(" task=");
    ld((long)os_task_id());
    ls(" level=");
    ld((long)os_exec_level());
    ls(" stack_remaining=");
    ldrem(stack_rem());
    le();
    if (r != 0) { otm_leave("open"); return r; }
    st = (otm_stream *)os_q_ptr(q);
    if (st != NULL && kind != OTM_KIND_RAWIP && kind != OTM_KIND_DNR && !G.allow_off && G.ctl == NULL) {      /* TCP/IP is off: refuse at once, with a clear line in the log (a dnr stream is allowed: its answers say NETDOWN) */
        S.off_refused++;
        lb("open refused: TCP/IP is off (no control stream holds it on); error 6");
        le();
        (void)os_close_comm(&G.head, q);
        otm_leave("open");
        return 6;
    }
    if (st == NULL) {
        lb("open: q_ptr is NULL after mi_open_comm: refusing");
        le();
        (void)os_close_comm(&G.head, q);
        otm_leave("open");
        return 6;
    }
    if (kind == OTM_KIND_DNR) {
        otm_stream *o;
        unsigned open_dnr = 0;
        for (o = G.streams; o != NULL; o = o->next) if (o->dnr != 0u) open_dnr++;
        if (open_dnr >= OTM_DNR_MAX_STREAMS) {                 /* the ninth dnr stream: refused (error 12, like no memory) */
            S.dnr_refused_open++;
            lb("open refused: ");
            ld((long)OTM_DNR_MAX_STREAMS);
            ls(" dnr streams are open already; error 12");
            le();
            (void)os_close_comm(&G.head, q);
            otm_leave("open");
            return 12;
        }
    }
    st->rq = q;
    st->kind = kind;
    st->raw = (kind == OTM_KIND_RAWIP) ? 1u : 0u;
    st->dnr = (kind == OTM_KIND_DNR) ? 1u : 0u;
    st->serial = ++G.serial;
    st->open_ticks = S.ticks;
    st->open_ms = net_port_millis();
    note_last(st, 'o', "open");
    st->next = NULL;
    if (st->raw == 0u && st->dnr == 0u) {
        int rc;
        if (!ensure_ns()) {
            (void)os_close_comm(&G.head, q);
            otm_leave("open");
            return 12;
        }
        rc = tpi_ep_open(&G.hub, &st->ep, kind == OTM_KIND_TCP ? NS_KIND_TCP : NS_KIND_UDP, OTM_OWNER, st);
        lb("tpi_ep_open serial=");
        ld((long)st->serial);
        ls(" rc=");
        ld(rc);
        le();
        if (rc != 0) {
            (void)os_close_comm(&G.head, q);
            otm_leave("open");
            return 12;
        }
    }
    st->next = G.streams;
    G.streams = st;
    S.streams_now++;
    if (S.streams_now > S.streams_peak) S.streams_peak = S.streams_now;
    if (st->raw == 0u && st->dnr == 0u) {                  /* a dnr stream starts nothing: no timer, no deferred task, no pump (the control stream holds the timer while TCP/IP is on) */
        ensure_timer(q);
        if (G.dt == 0 && !G.dt_scheduled) {
            G.dt = os_dt_create(otm_ot_dt_entry(), &G);
            G.dt_scheduled = 1;
            lb("deferred task created cookie=");      /* ROUND 2: one line BEFORE the schedule call (OT may run dt_proc inside it) */
            lx((uint32_t)G.dt);
            ls(" entry=");
            { void (*ep)(void *) = otm_ot_dt_entry(); lx((uint32_t)(uintptr_t)ep); }
            ls(" about to schedule");
            le();
            lb("deferred task cookie=");
            lx((uint32_t)G.dt);
            if (G.dt != 0) {
                int sr = os_dt_schedule(G.dt);
                ls(" scheduled rc=");
                ld(sr);
                ls(" (from inside open)");
            }
            le();
        }
        otm_pump();
    }
    otm_leave("open");
    return 0;
}

int otm_close(queue_t *q, int flag, void *cred)
{
    otm_stream *st, **pp;
    int r;
    int tmr_moved = 0;
    uint32_t serial;
    (void)cred;
    otm_enter("close");
    S.closes++;
    G.act++;
    st = (otm_stream *)os_q_ptr(q);
    /* ROUND 3: ONE unconditional line at the very entry (live loop2: OTCloseProvider(L2) returned 0 and no "close serial=" line followed; this line says
     * whether OT calls us at all, with which queue, and the state of everything the close could wait for) */
    lb("close enter q=");
    lp(q);
    ls(" flag=");
    lx((uint32_t)flag);
    ls(" q_ptr=");
    lp(st);
    ls(" serial=");
    ld(st != NULL ? (long)st->serial : -1L);
    ls(" streams_now=");
    ld((long)S.streams_now);
    ls(" rq_msgs=");
    ld((long)os_qsize(q));
    ls(" wq_msgs=");
    ld((long)os_qsize(os_other(q)));
    ls(" timer_q=");
    lp(G.tmr_q);
    ls(" ticks=");
    ld((long)S.ticks);
    ls(" task=");
    ld((long)os_task_id());
    ls(" level=");
    ld((long)os_exec_level());
    le();
    if (st == NULL) {
        S.close_nostream++;
        lb("close: q_ptr is NULL: only mi_close_comm (the stream was never ours or is closed already)");
        le();
        r = os_close_comm(&G.head, q);
        lb("close: mi_close_comm returned ");
        ld(r);
        le();
        otm_leave("close");
        return r;
    }
    serial = st->serial;                               /* st is freed by mi_close_comm */
    lb("close stream serial=");                        /* ROUND 4: how old the stream is and what it did last (compare with the idle watchdog lines) */
    ld((long)serial);
    ls(" age_ticks=");
    ld((long)(S.ticks - st->open_ticks));
    ls(" age_ms=");
    ld((long)(net_port_millis() - st->open_ms));
    ls(" opened_at_tick=");
    ld((long)st->open_ticks);
    ls(" last=");
    { char d[2]; d[0] = st->last_dir; d[1] = '\0'; ls(d); }
    ls(":");
    ls(st->last_name != NULL ? st->last_name : "-");
    ls(" last_age_ticks=");
    ld((long)(S.ticks - st->last_ticks));
    ls(" kind=");
    ls(kname(st->kind));
    le();
    os_flushq(os_other(q), 1);
    if (st->orphan != 0u) {                                              /* an unlink reply still held for this stream has nowhere to go any more */
        unsigned oi;
        for (oi = 0; oi < 2u; oi++) {
            otm_lower *pe[2]; unsigned ok;
            pe[0] = &G.low[oi]; pe[1] = &G.drn[oi];
            for (ok = 0; ok < 2u; ok++) if (pe[ok]->pend_mp != NULL && pe[ok]->pend_wq == os_other(q)) { os_freemsg(pe[ok]->pend_mp); pe[ok]->pend_mp = NULL; pe[ok]->pend_wq = NULL; lb("orphan closes while an unlink waits: no reply"); le(); }
        }
    }
    if (st == G.hb_drain_ctl) { G.hb_drain_ctl = NULL; G.hb_drain_ticks = 0u; ctl_closed(st); }
    else if (st == G.ctl && st->orphan == 0u) ctl_closed(st);
    if (st->dnr != 0u) { dnr_stream_closed(st); holder_gone(st); }
    if (st->raw == 0u && st->dnr == 0u && G.inited) tpi_ep_close(&st->ep);
    for (pp = &G.streams; *pp != NULL; pp = &(*pp)->next)
        if (*pp == st) { *pp = st->next; break; }
    if (S.streams_now > 0u) S.streams_now--;
    if (G.tmr != NULL && G.tmr_q == q) tmr_moved = timer_release(q);
    otm_pump();
    lb("close serial=");
    ld((long)serial);
    ls(" streams_left=");
    ld((long)S.streams_now);
    ls(" ticks=");
    ld((long)S.ticks);
    ls(" timer=");
    ls(G.tmr == NULL ? "none" : (tmr_moved ? "moved" : "kept"));
    le();
    if (S.streams_now == 0u) {
        S.ticks_at_last_close = S.ticks;
        lb("last stream closed: ticks so far=");
        ld((long)S.ticks);
        ls(" timer=");
        ls(G.tmr == NULL ? "freed (no more ticks expected)" : "STILL ALLOCATED");
        le();
        if (G.tmr != NULL) { os_timer_free(G.tmr); G.tmr = NULL; G.tmr_q = NULL; }
    }
    r = os_close_comm(&G.head, q);
    lb("close serial=");
    ld((long)serial);
    ls(" mi_close_comm=");
    ld(r);
    le();
    if (S.streams_now == 0u || S.closes % 10u == 0u) otm_mem_report(S.streams_now == 0u ? "after the last close" : "every 10th close");
    otm_leave("close");
    return r;
}

/* ---------------------------------------------------------------------------------------------------- write side */


static otm_stream *stream_of_q(queue_t *q)
{
    void *p = os_q_ptr(q);
    if (p == NULL) p = os_q_ptr(os_other(q));
    return (otm_stream *)p;
}

/* rawip: opens, answers T_INFO_REQ (connectionless, nothing bound), refuses every other primitive */
static void raw_wput(queue_t *wq, mblk_t *mp)
{
    unsigned type = mp->b_datap->db_type;
    if ((type == OS_M_PROTO || type == OS_M_PCPROTO) && mp->b_wptr - mp->b_rptr >= 4) {
        uint32_t prim = rd32n(mp->b_rptr);
        mblk_t *nm;
        if (prim != T_INFO_REQ) S.raw_refused++;
        if (prim == T_INFO_REQ) {
            nm = os_allocb(44u, OS_BPRI_HI);
            if (nm != NULL) {
                uint8_t *w = nm->b_wptr;
                nm->b_datap->db_type = OS_M_PCPROTO;
                wr32n(w + 0, T_INFO_ACK); wr32n(w + 4, 1460u); wr32n(w + 8, (uint32_t)-2); wr32n(w + 12, (uint32_t)-2);
                wr32n(w + 16, (uint32_t)-2); wr32n(w + 20, 16u); wr32n(w + 24, 0u); wr32n(w + 28, 1460u);
                wr32n(w + 32, 3u); wr32n(w + 36, TS_UNBND); wr32n(w + 40, 0u);
                nm->b_wptr += 44;
                os_freemsg(mp);
                os_qreply(wq, nm);
                return;
            }
        } else {
            nm = os_allocb(16u, OS_BPRI_HI);
            if (nm != NULL) {
                uint8_t *w = nm->b_wptr;
                nm->b_datap->db_type = OS_M_PCPROTO;
                wr32n(w + 0, T_ERROR_ACK); wr32n(w + 4, prim); wr32n(w + 8, TPI_TNOTSUPPORT); wr32n(w + 12, 0u);
                nm->b_wptr += 16;
                os_freemsg(mp);
                os_qreply(wq, nm);
                return;
            }
        }
    }
    if (type == OS_M_FLUSH) {
        if (mp->b_rptr != mp->b_wptr && (mp->b_rptr[0] & TPI_FLUSHW)) os_flushq(wq, 1);
        if (mp->b_rptr != mp->b_wptr && (mp->b_rptr[0] & TPI_FLUSHR)) {
            mp->b_rptr[0] = (uint8_t)(mp->b_rptr[0] & ~TPI_FLUSHW);
            os_qreply(wq, mp);
            return;
        }
    }
    os_freemsg(mp);
}

/* one message into tpi.  1 = TPI_RETRY (message back at the head of the queue), 0 = consumed */
static int process_down(otm_stream *st, queue_t *wq, mblk_t *mp)
{
    tpi_mblk *t;
    int r;
    if (budget(&G.n_prim, 36u, 100u)) {
        lb("down s=");
        ld((long)st->serial);
        ls(" type=");
        lx(mp->b_datap->db_type);
        ls(" ");
        if ((mp->b_datap->db_type == OS_M_PROTO || mp->b_datap->db_type == OS_M_PCPROTO) && mp->b_wptr - mp->b_rptr >= 4)
            ls(tpi_prim_name((int)rd32n(mp->b_rptr)));
        else
            ls("data/other");
        ls(" len=");
        {
            size_t tot = 0;
            mblk_t *b;
            for (b = mp; b != NULL; b = b->b_cont) tot += (size_t)(b->b_wptr - b->b_rptr);
            ld((long)tot);
        }
        le();
    }
    if ((mp->b_datap->db_type == OS_M_PROTO || mp->b_datap->db_type == OS_M_PCPROTO) && mp->b_wptr - mp->b_rptr >= 4)
        note_last(st, 'd', tpi_prim_name((int)rd32n(mp->b_rptr)));
    else
        note_last(st, 'd', mp->b_datap->db_type == OS_M_FLUSH ? "M_FLUSH" : "data");
    t = from_ot(mp);
    if (t == NULL) {                                   /* no wrapper memory */
        os_putbq(wq, G.restore);
        G.restore = NULL;
        S.retries++;
        S.bufcalls++;
        os_bufcall(wq, sizeof(otm_blk));
        return 1;
    }
    r = tpi_wput(&st->ep, t);
    if (r == TPI_DONE) return 0;
    S.retries++;
    if (st->ep.retry_why == TPI_WHY_MEM) {
        S.bufcalls++;
        os_bufcall(wq, 256u);
    }
    os_putbq(wq, to_ot(t));
    return 1;
}


static void lb_(const char *what, long v)
{
    lb(what);
    ld(v);
    le();
}
/* ---------------------------------------------------------------------------------------------------- control stream and lower streams (round 10) */
/* The control stream is the first stream that sends I_LINK (normally a rawip stream; see R1 in ETHERNET_PLAN.md: three fragments = three stacks). Apple's way (OTATalkControllerLib, I_LINK at 0x2fec, 0x30e4, 0x31d0): the controller opens the lower streams to the
 * Ethernet driver, sends I_LINK on the control stream for each and lets go of its own handle. Teardown = closing the control stream.
 * linkblk = the SVR4 one (ASSUMPTION): { l_qtop, l_qbot, l_index }; the iocblk words: cmd, cr, id, count, error, rval (the offsets the module already uses).
 * I_LINK 0x410C is Apple's (VERIFIED in the stream head's command table at 0x8c60 of OTKernelLib and in the controller); 0x410D (I_UNLINK) is the next entry of the
 * same table (STRONGLY SUPPORTED); I_PLINK 0x4116 is refused. What the stream head hands to the module for an I_LINK is UNKNOWN until a live run. */
/* private ioctl: TCP/IP ON without a lower stream (loopback only; the closed loop tests, 127.0.0.1) */
#define OTM_IOC_ON 0x4F01u
/* seed file messages on the control stream (design: ENTROPY_SEED_DESIGN section 3; the programs own the file, the module only moves 32 bytes):
 *   SEED_GET  M_PROTO { 0x4F10 }                                -> M_PROTO { 0x4F10, status 0, 32 bytes of net_port_seed_export }
 *   SEED_PUT  M_PROTO { 0x4F11, rewritten, time_ok, 32 bytes }  -> M_PROTO { 0x4F11, bits credited (0 or 32) }
 * Any other stream, or a message of another length, is NOT answered here (it falls through to the normal path). */
#define OTM_SEED_GET 0x4F10u
#define OTM_SEED_PUT 0x4F11u
#define OTM_E_NETDOWN 50u        /* ASSUMPTION: BSD/MSL value; how the stream head maps an M_ERROR code to a client error is UNKNOWN */
typedef struct otm_linkblk { queue_t *l_qtop; queue_t *l_qbot; int32_t l_index; } otm_linkblk;

static void ioc_reply(queue_t *wq, mblk_t *mp, unsigned err)
{
    uint8_t *p = mp->b_rptr;
    if (mp->b_wptr - mp->b_rptr >= 20) { wr32n(p + 12, 0u); wr32n(p + 16, err); }
    if (mp->b_cont != NULL) { os_freemsg(mp->b_cont); mp->b_cont = NULL; }
    mp->b_datap->db_type = err == 0u ? OS_M_IOCACK : OS_M_IOCNAK;
    if (err != 0u) S.ioctl_nak++;
    os_qreply(wq, mp);
}
static int el_submit(void *ctx, uint16_t type, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, const void *pl, uint32_t n)
{
    ns_msg *m = &G.rq;
    (void)ctx;
    if (n > sizeof m->payload) return -1;
    memset(&m->h, 0, sizeof m->h);
    m->h.abi = NS_ABI_VERSION; m->h.type = type; m->h.epoch = G.epoch; m->h.owner = OTM_OWNER;
    m->h.a0 = a0; m->h.a1 = a1; m->h.a2 = a2; m->h.a3 = a3; m->h.len = n;
    if (n != 0u && pl != NULL) memcpy(m->payload, pl, n);
    return cb_ns_submit(NULL, m, sizeof(ns_hdr) + n);
}
static int lower_slot_of(queue_t *q)
{
    int i;
    for (i = 0; i < 2; i++) if (G.low[i].wq != NULL && (G.low[i].rq == q || G.low[i].wq == q)) return i;
    return -1;
}
/* ---- the end of an unlink (round 16): the driver's upper read queue is our queue; it may be referenced until the driver has handled DL_UNBIND_REQ (+ DETACH) and said so.
 * So the lower slot (wq/rq) stays valid, and the I_UNLINK reply is held, until: every ack arrived ("ack"), a DL_ERROR_ACK ("error"), M_HANGUP/M_ERROR ("hangup"), the bound of
 * OTM_UNL_TICKS ticks ("timeout"), or there was nothing to wait for ("dead" driver, "none" sent). The unlink always completes with 0 (a driver that never answers must not hang the stream head). */
static void wait_end(otm_lower *e, const char *why)
{
    mblk_t *mp = e->pend_mp;
    queue_t *pwq = e->pend_wq;
    lb("lower stream unlink: wait ended by "); ls(why); le();
    memset(e, 0, sizeof *e);                                 /* only now the queue pointers are let go */
    if (mp != NULL) ioc_reply(pwq, mp, 0u);
}
/* the out queue of slot i is empty: let the slot go at once (nothing to wait for), or move it to the drain table (still waiting for acks; the slot is free for a new link) */
static void lower_retire(int i, const char *why)
{
    otm_lower *e = &G.low[i];
    int j;
    if (e->wq == NULL) return;
    if (why == NULL && e->acks_left > 0u && !e->dead) {
        for (j = 0; j < 2; j++) if (G.drn[j].wq == NULL) break;
        if (j == 2) { j = 0; if (G.drn[1].tick0 < G.drn[0].tick0) j = 1; wait_end(&G.drn[j], "timeout (drain table full)"); }
        G.drn[j] = *e;
        memset(e, 0, sizeof *e);
        return;
    }
    wait_end(e, why != NULL ? why : (e->dead ? "dead driver (no wait)" : "nothing sent (no wait)"));
}
static otm_lower *wait_ent_of(queue_t *q)
{
    int i;
    for (i = 0; i < 2; i++) if (G.low[i].wq != NULL && G.low[i].closing && (G.low[i].rq == q || G.low[i].wq == q)) return &G.low[i];
    for (i = 0; i < 2; i++) if (G.drn[i].wq != NULL && (G.drn[i].rq == q || G.drn[i].wq == q)) return &G.drn[i];
    return NULL;
}
static void unl_timeouts(void)
{
    int i;
    for (i = 0; i < 2; i++) {
        otm_lower *e = &G.low[i];
        if (e->wq != NULL && e->closing && S.ticks - e->tick0 >= OTM_UNL_TICKS) {
            if (G.el_live) { dlpi *d = ethl_inst(&G.el, i); while (dlpi_out_next(d) != NULL) dlpi_out_pop(d); }       /* a driver queue that stayed full: what was not sent is dropped */
            wait_end(e, "timeout");
        }
        e = &G.drn[i];
        if (e->wq != NULL && S.ticks - e->tick0 >= OTM_UNL_TICKS) wait_end(e, "timeout");
    }
}
static void unl_force_all(const char *why)
{
    int i;
    for (i = 0; i < 2; i++) {
        if (G.low[i].wq != NULL && G.low[i].closing) {
            if (G.el_live) { dlpi *d = ethl_inst(&G.el, i); while (dlpi_out_next(d) != NULL) dlpi_out_pop(d); }
            wait_end(&G.low[i], why);
        }
        if (G.drn[i].wq != NULL) wait_end(&G.drn[i], why);
    }
}
static int low_index(const otm_lower *e)
{
    int i;
    for (i = 0; i < 2; i++) if (e == &G.low[i]) return i;
    return -1;
}
static void wait_end_slot(otm_lower *e, const char *why)         /* ends a wait for a slot of G.low or G.drn; what the DLPI instance still had queued is dropped */
{
    int k = low_index(e);
    if (k >= 0 && G.el_live) { dlpi *d = ethl_inst(&G.el, k); while (dlpi_out_next(d) != NULL) dlpi_out_pop(d); }
    wait_end(e, why);
}
static int unl_pending(void)
{
    int i;
    for (i = 0; i < 2; i++) if (G.low[i].pend_mp != NULL || G.drn[i].pend_mp != NULL) return 1;
    return 0;
}
/* lower_pump: put what the DLPI instances want to say down to the drivers; a full driver queue holds the rest (the back-enable calls this again) */
static void lower_pump(void)
{
    int i;
    if (!G.el_live) return;
    for (i = 0; i < 2; i++) {
        otm_lower *lw = &G.low[i];
        dlpi *d = ethl_inst(&G.el, i);
        const dlpi_msg *m;
        if (lw->wq == NULL) continue;
        while ((m = dlpi_out_next(d)) != NULL) {
            mblk_t *c, *dm = NULL;
            if (lw->dead) { dlpi_out_pop(d); S.lower_dropped_down++; continue; }
            if (!os_canputnext(lw->wq)) { S.lower_blocked++; break; }
            c = os_allocb(m->ctl_len + 1u, OS_BPRI_MED);
            if (c != NULL && m->data_len != 0u) {
                dm = os_allocb(m->data_len, OS_BPRI_MED);
                if (dm == NULL) { os_freeb(c); c = NULL; }
            }
            if (c == NULL) { os_bufcall(lw->wq, m->ctl_len + m->data_len + 8u); S.alloc_fail++; break; }
            {
                uint32_t prim = m->ctl_len >= 4u ? rd32n(m->ctl) : 0xFFFFu;
                c->b_datap->db_type = prim == DL_INFO_REQ ? OS_M_PCPROTO : OS_M_PROTO;      /* ASSUMPTION: INFO_REQ is high priority (NetDlpi tries RS_HIPRI) */
            }
            memcpy(c->b_wptr, m->ctl, m->ctl_len);
            c->b_wptr += m->ctl_len;
            if (dm != NULL) { memcpy(dm->b_wptr, m->data, m->data_len); dm->b_wptr += m->data_len; c->b_cont = dm; }
            {
                uint32_t prim = m->ctl_len >= 4u ? rd32n(m->ctl) : 0xFFFFu;
                if (lw->closing && (prim == DL_UNBIND_REQ || prim == DL_DETACH_REQ)) lw->acks_left++;      /* its ack is awaited before the slot is let go */
            }
            dlpi_out_pop(d);
            os_putnext(lw->wq, c);
            S.lower_tx++;
        }
        if (lw->closing && dlpi_out_next(d) == NULL) lower_retire(i, NULL);
    }
}
static void ctl_claim(otm_stream *st)
{
    if (G.ctl == st) return;
    G.ctl = st;
    if (timer_on_orphan()) (void)timer_release(G.tmr_q);     /* an orphan still holds the tick source: the new control stream takes it (finding 1) */
    ensure_timer(st->rq);                                  /* the timer lives on the control stream while no endpoint stream owns it */
    lb_("TCP/IP on: control stream serial=", (long)st->serial);
}
static void ctl_ioctl(otm_stream *st, queue_t *wq, mblk_t *mp)
{
    uint32_t cmd = mp->b_wptr - mp->b_rptr >= 4 ? rd32n(mp->b_rptr) : 0u;
    otm_linkblk lk;
    ethl_linkblk el;
    int i, rc;
    if (st->orphan != 0u) {                                                              /* its TCP/IP was switched off because the holder stopped: it changes nothing any more */
        if (cmd == ETHL_I_UNLINK) {                                                      /* the lower stream was released when TCP/IP went off; its UNBIND may still wait for the driver's ack: the same hold as in the normal path (bounded, answered once) */
            long dn = mp->b_cont == NULL ? 0 : (long)(mp->b_cont->b_wptr - mp->b_cont->b_rptr);
            uint32_t idx = 0u; otm_lower *hit = NULL; otm_linkblk olk; int k;
            if (dn >= (long)sizeof olk) { memcpy(&olk, mp->b_cont->b_rptr, sizeof olk); idx = (uint32_t)olk.l_index; }
            else if (dn >= 4) idx = rd32n(mp->b_cont->b_rptr);
            for (k = 0; k < 2 && hit == NULL; k++) {
                if (G.low[k].wq != NULL && G.low[k].muxid == idx && G.low[k].pend_mp == NULL) hit = &G.low[k];
                else if (G.drn[k].wq != NULL && G.drn[k].muxid == idx && G.drn[k].pend_mp == NULL) hit = &G.drn[k];
            }
            if (hit != NULL) { hit->pend_mp = mp; hit->pend_wq = wq; lb_("orphan control stream: I_UNLINK held until the unbind ends, mux id=", (long)idx); }
            else { lb_("orphan control stream: I_UNLINK acknowledged (nothing waits for that lower stream)", (long)idx); ioc_reply(wq, mp, 0u); }
        }
        else { lb_("control stream (orphan): ioctl refused cmd=", (long)cmd); ioc_reply(wq, mp, 22u); }
        return;
    }
    if (st->kind != OTM_KIND_RAWIP) { ioc_reply(wq, mp, 22u); return; }               /* only a rawip stream is ever the control stream (one shared stack serves all three names) */
    if (cmd == OTM_IOC_ON) {
        if (G.ctl != NULL && G.ctl != st) { ioc_reply(wq, mp, 16u); return; }
        if (!ensure_ns()) { ioc_reply(wq, mp, 12u); return; }
        ctl_claim(st);
        ioc_reply(wq, mp, 0u);
        return;
    }
    if (cmd != ETHL_I_LINK && cmd != ETHL_I_UNLINK) {
        lb_("control stream: ioctl refused cmd=", (long)cmd);   /* I_PLINK */
        ioc_reply(wq, mp, 22u);
        return;
    }
    {
        long dn = mp->b_cont == NULL ? 0 : (long)(mp->b_cont->b_wptr - mp->b_cont->b_rptr);
        static uint32_t n_raw;
        if (dn < 4) { lb_("ioctl link/unlink: data part too short, bytes=", dn); ioc_reply(wq, mp, 22u); return; }
        if (budget(&n_raw, 6u, 0u)) {            /* the first bytes of the data part, whatever the layout turns out to be (UNKNOWN until a live run) */
            lb("I_LINK/I_UNLINK data part: bytes="); ld(dn); ls(" raw:"); lbytes(mp->b_cont->b_rptr, dn > 32 ? 32 : dn); le();
        }
        memset(&lk, 0, sizeof lk);
        if (dn >= (long)sizeof lk) {                                     /* reading A: the SVR4 linkblk {l_qtop, l_qbot, l_index} */
            memcpy(&lk, mp->b_cont->b_rptr, sizeof lk);
            if (cmd == ETHL_I_LINK && (lk.l_qbot == NULL || lk.l_index == 0)) { lb_("link data: 12+ bytes but not a linkblk (null lower queue or mux id 0): refused, mux id=", (long)lk.l_index); ioc_reply(wq, mp, 22u); return; }
            lb_("link data: reading A (SVR4 linkblk {qtop, qbot, index}) mux id=", (long)lk.l_index);
        } else {                                                          /* reading B: the data part is the lower stream (a pointer) only, the mux id is ours */
            if (cmd == ETHL_I_LINK) { memcpy(&lk.l_qbot, mp->b_cont->b_rptr, sizeof lk.l_qbot); lk.l_index = (int32_t)(0x1000u + ++G.link_serial); }
            else lk.l_index = (int32_t)rd32n(mp->b_cont->b_rptr);
            lb_("link data: reading B (a pointer / index only), value=", (long)rd32n(mp->b_cont->b_rptr));
        }
    }
    if (G.ctl != NULL && G.ctl != st) { ioc_reply(wq, mp, 16u); return; }          /* ONE control stream */
    if (cmd == ETHL_I_LINK) {
        if (lk.l_qbot == NULL || lk.l_index == 0) { ioc_reply(wq, mp, 22u); return; }
        if (!ensure_ns()) { ioc_reply(wq, mp, 12u); return; }
        ctl_claim(st);
        if (!G.el_live) {
            ethl_env env;
            memset(&G.low, 0, sizeof G.low);
            env.ns_submit = el_submit; env.ctx = NULL;
            ethl_init(&G.el, &env, G.cfg.manual ? 0u : 1u /* DHCP: automatic unless a typed address was chosen with SET_ADDR */, 0u);
            G.cfg_sent = 0;
            G.el_live = 1; G.logged_cfg = 0; G.logged_fail = 0u;
        }
        for (rc = 0; rc < 2; rc++) if (G.low[rc].wq == lk.l_qbot) { ioc_reply(wq, mp, 22u); return; }
        for (rc = 0; rc < 2; rc++) if (G.drn[rc].wq == lk.l_qbot) wait_end(&G.drn[rc], "relinked");      /* the same driver stream comes back: the old wait is over (its late acks must not count for the new link) */
        for (i = 0; i < 2; i++) if (G.low[i].wq == NULL) break;
        if (i == 2) { ioc_reply(wq, mp, 16u); return; }
        el.lower = &G.low[i]; el.index = (uint32_t)lk.l_index;
        rc = ethl_ioctl(&G.el, cmd, &el);
        if (rc != 0) { ioc_reply(wq, mp, (unsigned)rc); return; }
        G.low[i].wq = lk.l_qbot; G.low[i].rq = os_other(lk.l_qbot); G.low[i].muxid = (uint32_t)lk.l_index; G.low[i].dead = 0; G.low[i].closing = 0;
        S.lowers_linked++;
        lb_("I_LINK: lower stream linked, slot=", (long)i);
        ioc_reply(wq, mp, 0u);
        lower_pump();
        otm_pump();
        return;
    }
    if (G.ctl != st || !G.el_live) { ioc_reply(wq, mp, 22u); return; }
    if (unl_pending()) { lb("I_UNLINK while another unlink waits for its acks: refused (16)"); le(); ioc_reply(wq, mp, 16u); return; }
    el.lower = NULL; el.index = (uint32_t)lk.l_index;
    ethl_going_down(&G.el, (uint32_t)lk.l_index);                              /* the lease is released while the lower streams still exist (the stream head unlinks BEFORE it closes the control stream) */
    otm_pump();
    lower_pump();
    rc = ethl_ioctl(&G.el, cmd, &el);
    if (rc != 0) { ioc_reply(wq, mp, (unsigned)rc); return; }
    {
        otm_lower *lw = (otm_lower *)el.lower;
        if (lw != NULL) {
            lw->closing = 1; lw->acks_left = 0u; lw->tick0 = S.ticks; lw->pend_mp = mp; lw->pend_wq = wq;      /* the reply is held until the unbind is acked (or the bound) */
            if (S.lowers_linked > 0u) S.lowers_linked--;
        } else ioc_reply(wq, mp, 0u);
        lb_("I_UNLINK: lower stream unlinked, mux id=", (long)lk.l_index);
        lower_pump();                                  /* UNBIND (+DETACH) go down now; the slot retires when the acks are in */
        otm_pump();
        if (G.tmr == NULL) unl_force_all("timeout (no tick source)");                    /* no tick source: the bound cannot be kept, so do not wait */
    }
}
/* the control stream is closing: TCP/IP goes off. Order: DHCPRELEASE (IFACE_DOWN a0=1, only if a lease is held) -> the stack's last frames down -> unlink
 * (UNBIND to each driver stream) -> the open endpoints get an error -> nothing is sent any more. Frames the driver cannot take any more are dropped. */
static void ctl_closed(otm_stream *st)
{
    otm_stream *o;
    int i;
    lb_("TCP/IP off: control stream closing serial=", (long)st->serial);
    if (st == G.hb_drain_ctl) { G.hb_drain_ctl = NULL; G.hb_drain_ticks = 0u; }
    for (i = 0; i < 2; i++) {                              /* an I_UNLINK that still waits for its ack: the stream it would answer on is closing; its reply is dropped, the unbind wait goes on below */
        otm_lower *pe[2];
        int k;
        pe[0] = &G.low[i]; pe[1] = &G.drn[i];
        for (k = 0; k < 2; k++) if (pe[k]->pend_mp != NULL) {
            if (st->orphan != 0u) continue;       /* an orphan stays open: its unlink is answered when the unbind ends (acked or bounded), as in the normal path */
            os_freemsg(pe[k]->pend_mp); lb("control close while an unlink waits: finished (no reply)"); le();
            pe[k]->pend_mp = NULL; pe[k]->pend_wq = NULL;
        }
    }
    dnr_net_down();                                        /* E5: every pending lookup is answered NETDOWN and forgotten BEFORE the stack drops its slots */
    if (G.el_live) {
        ethl_control_closed(&G.el);
        otm_pump();                                        /* the stack's last frames (DHCPRELEASE) reach ethlink and the lower streams */
        lower_pump();
        ethl_finish(&G.el);                                /* UNBIND for each linked lower stream */
        for (i = 0; i < 2; i++) if (G.low[i].wq != NULL && !G.low[i].closing) { G.low[i].closing = 1; G.low[i].acks_left = 0u; G.low[i].tick0 = S.ticks; }
        lower_pump();                                      /* UNBIND (+DETACH) down; each slot with acks outstanding moves to the drain table and keeps its queue pointers until the ack or the bound */
        for (i = 0; i < 2; i++) if (G.low[i].wq != NULL) {   /* a driver queue that stayed full: what was not sent is dropped */
            dlpi *d = ethl_inst(&G.el, i);
            while (dlpi_out_next(d) != NULL) dlpi_out_pop(d);
            wait_end(&G.low[i], "timeout (driver queue full at close)");
        }
        G.el_live = 0;
    }
    S.lowers_linked = 0u;
    if (hs_live(G.hs_state) && G.hs_owner != 0u && dnr_stream(G.hs_owner) != NULL && G.hs_closing == 0u) hs_mark_gone();     /* the holder is alive but did not say it closes on purpose: it died (finding 2) */
    else if (G.hs_state == (uint32_t)DNRC_HS_RUNNING || G.hs_state == (uint32_t)DNRC_HS_STARTING) { G.hs_state = (uint32_t)DNRC_HS_NONE; G.hs_owner = 0u; }      /* a normal close: do not keep saying it runs (sleeping stays) */
    G.hs_closing = 0u;
    G.disk_credited = 0;
    G.ctl = NULL;
    for (o = G.streams; o != NULL; o = o->next) {
        mblk_t *e;
        if (o == st || o->raw != 0u || o->dnr != 0u || o->dead != 0u) continue;      /* a dnr stream stays usable: it answers NETDOWN */
        o->dead = 1u;
        e = os_allocb(2u, OS_BPRI_HI);
        if (e != NULL) {
            e->b_datap->db_type = 0x8Au;                   /* M_ERROR: read error, write error */
            e->b_wptr[0] = (uint8_t)OTM_E_NETDOWN; e->b_wptr[1] = (uint8_t)OTM_E_NETDOWN;
            e->b_wptr += 2;
            os_putnext(o->rq, e);
        }
        S.off_errors++;
    }
}
/* round 29, fail closed: the dnr stream that told us "the holder runs" has closed (the holder died, or was killed) while its state was starting/running/sleeping.
 * Without a living holder there is no connection log, so TCP/IP goes off by the same path as a control-stream close (refuse, abort, one DHCPRELEASE if a lease is held, unbind),
 * the state becomes "none" with the error code DNRC_HE_HELPER_GONE (the next holder reads it and writes one log line), and the old control stream, which may stay open
 * (the stream head of D11E4 did not close it at program end: net31 hd5), is marked an orphan: it can never claim, switch off or change anything again. */
static void holder_off(otm_stream *c)
{
    c->orphan = 1u;
    G.hs_closing = 0u;                                         /* even an announced close: the holder is gone or has said it is done, and the control stream is still open */
    ctl_closed(c);                                             /* marks "helper gone" (the owner stream is still in the list here) */
    if (G.tmr != NULL && G.tmr_q == c->rq && timer_host(c->rq) != NULL) (void)timer_release(c->rq);     /* to an endpoint stream if there is one; else the orphan keeps it for the unbind bound and the next control stream takes it over */
    lb_("TCP/IP switched off because the holder program stopped, control serial=", (long)c->serial);
}
static void holder_gone(otm_stream *st)
{
    if (G.hs_owner == 0u || G.hs_owner != st->serial) return;
    if (!hs_live(G.hs_state)) { G.hs_owner = 0u; return; }
    lb_("holder stream closed while its state was live: state=", (long)G.hs_state);
    if (G.ctl != NULL) holder_off(G.ctl);
    else { G.hs_state = (uint32_t)DNRC_HS_NONE; G.hs_error = 0u; G.hs_owner = 0u; }
}
/* messages from a driver stream (the lower read queue) */
int otm_lrput(queue_t *q, mblk_t *mp)
{
    int i;
    unsigned type = mp->b_datap->db_type;
    otm_enter("lrput");
    S.lower_rx++;
    {
        otm_lower *w = wait_ent_of(q);                 /* an unlinked lower stream: only the answers to our UNBIND / DETACH matter */
        if (w != NULL) {
            if (type == OS_M_PROTO || type == OS_M_PCPROTO) {
                uint32_t prim = mp->b_wptr - mp->b_rptr >= 8 ? rd32n(mp->b_rptr) : 0xFFFFu;
                uint32_t cp = mp->b_wptr - mp->b_rptr >= 8 ? rd32n(mp->b_rptr + 4) : 0xFFFFu;
                if ((prim == DL_OK_ACK || prim == DL_ERROR_ACK) && (cp == DL_UNBIND_REQ || cp == DL_DETACH_REQ)) {
                    if (prim == DL_ERROR_ACK) wait_end_slot(w, "error");
                    else if (w->acks_left > 0u && --w->acks_left == 0u) {
                        int k = low_index(w);
                        if (k >= 0) { if (dlpi_out_next(ethl_inst(&G.el, k)) == NULL) wait_end(w, "ack"); }     /* a slot in G.low with more still to send waits on */
                        else wait_end(w, "ack");
                    }
                }
            } else if (type == 0x89u || type == 0x8Au) {
                S.lower_hangups++;
                wait_end_slot(w, "hangup");
            }
            os_freemsg(mp);
            otm_pump();
            otm_leave("lrput");
            return 0;
        }
    }
    i = G.el_live ? lower_slot_of(q) : -1;
    if (i < 0) { os_freemsg(mp); otm_leave("lrput"); return 0; }
    if (type == OS_M_PROTO || type == OS_M_PCPROTO) {
        uint32_t dl = 0;
        mblk_t *b;
        for (b = mp->b_cont; b != NULL; b = b->b_cont) {
            uint32_t n = (uint32_t)(b->b_wptr - b->b_rptr);
            if (b->b_datap->db_type != OS_M_DATA) continue;
            if (n > DLPI_MAX_FRAME - dl) n = DLPI_MAX_FRAME - dl;
            memcpy(G.rx + dl, b->b_rptr, n);
            dl += n;
        }
        if (!G.low[i].dead) dlpi_rx(ethl_inst(&G.el, i), mp->b_rptr, (uint32_t)(mp->b_wptr - mp->b_rptr), G.rx, dl);
    } else if (type == 0x89u || type == 0x8Au) {                                   /* M_HANGUP, M_ERROR (SVR4 numbers: HYPOTHESIS) */
        S.lower_hangups++;
        G.low[i].dead = 1;
        dlpi_hangup(ethl_inst(&G.el, i));
        ethl_lower_hangup(&G.el, G.low[i].muxid);
        lb_("lower stream hung up (M_HANGUP/M_ERROR), slot=", (long)i);
    }
    os_freemsg(mp);
    otm_pump();
    otm_leave("lrput");
    return 0;
}
int otm_lrsrv(queue_t *q)
{
    mblk_t *m;
    otm_enter("lrsrv");
    while ((m = os_getq(q)) != NULL) os_freemsg(m);
    lower_pump();
    otm_pump();
    otm_leave("lrsrv");
    return 0;
}
int otm_lwsrv(queue_t *q) { return otm_lrsrv(q); }
void otm_test_set_require_on(int on) { G.allow_off = on ? 0 : 1; }
int otm_is_on(void) { return G.ctl != NULL; }

int otm_wput(queue_t *q, mblk_t *mp)
{
    otm_stream *st;
    unsigned type = mp->b_datap->db_type;
    otm_enter("wput");
    S.wputs++;
    G.act++;
    st = stream_of_q(q);
    if (st == NULL) {
        lb("wput: no stream for queue ");
        lp(q);
        ls(": message freed");
        le();
        os_freemsg(mp);
        otm_leave("wput");
        return 0;
    }
    if (type == OS_M_IOCTL && mp->b_wptr - mp->b_rptr >= 4 &&
        (rd32n(mp->b_rptr) == ETHL_I_LINK || rd32n(mp->b_rptr) == ETHL_I_UNLINK || rd32n(mp->b_rptr) == ETHL_I_PLINK || rd32n(mp->b_rptr) == OTM_IOC_ON)) {
        ctl_ioctl(st, q, mp);               /* any stream of the module may become THE control stream (R1: tcp and udp are separate stacks until the shared core exists) */
        otm_leave("wput");
        return 0;
    }
    if (st->dead != 0u && (type == OS_M_DATA || type == OS_M_PROTO || type == OS_M_PCPROTO)) {     /* after the M_ERROR the stream only waits for its close */
        os_freemsg(mp);
        otm_leave("wput");
        return 0;
    }
    if (type == OS_M_IOCTL) {
        uint8_t *p = mp->b_rptr;
        S.ioctl_nak++;
        if (mp->b_wptr - mp->b_rptr >= 20) {
            lb("wput M_IOCTL cmd=");
            ld((long)rd32n(p));
            ls(" NAKed");
            le();
            wr32n(p + 12, 0u);
            wr32n(p + 16, 22u);
        }
        mp->b_datap->db_type = OS_M_IOCNAK;
        os_qreply(q, mp);
        otm_leave("wput");
        return 0;
    }
    if (st == G.ctl && type == OS_M_PROTO && mp->b_wptr - mp->b_rptr >= 4) {
        uint32_t prim = rd32n(mp->b_rptr);
        size_t len = (size_t)(mp->b_wptr - mp->b_rptr);
        if ((prim == OTM_SEED_GET && len == 4u) || (prim == OTM_SEED_PUT && len == 44u)) {
            mblk_t *r = os_allocb(40u, OS_BPRI_MED);
            if (r == NULL) { S.alloc_fail++; os_freemsg(mp); otm_leave("wput"); return 0; }
            r->b_datap->db_type = OS_M_PROTO;
            wr32n(r->b_wptr, prim); r->b_wptr += 4;
            if (prim == OTM_SEED_GET) {
                wr32n(r->b_wptr, 0u); r->b_wptr += 4;
                net_port_seed_export(r->b_wptr); r->b_wptr += 32;
            } else {
                wr32n(r->b_wptr, net_port_seed_import(mp->b_rptr + 12, rd32n(mp->b_rptr + 4) != 0u, rd32n(mp->b_rptr + 8) != 0u)); r->b_wptr += 4;
            }
            os_freemsg(mp);
            os_qreply(q, r);
            otm_leave("wput");
            return 0;
        }
    }
    if (st->dnr != 0u) {
        if (type != OS_M_PCPROTO && type != OS_M_FLUSH && os_qsize(q) > 0u) (void)os_putq(q, mp);        /* order: the queue is not empty */
        else (void)dnr_down(st, q, mp);
        if (G.inited) otm_pump();
        otm_leave("wput");
        return 0;
    }
    if (st->raw != 0u) {
        raw_wput(q, mp);
        otm_leave("wput");
        return 0;
    }
    if (type != OS_M_PCPROTO && type != OS_M_FLUSH && os_qsize(q) > 0u) {
        (void)os_putq(q, mp);                           /* order: the queue is not empty */
    } else {
        (void)process_down(st, q, mp);
    }
    otm_pump();
    otm_leave("wput");
    return 0;
}

int otm_wsrv(queue_t *q)
{
    otm_stream *st;
    mblk_t *mp;
    otm_enter("wsrv");
    S.wsrvs++;
    st = stream_of_q(q);
    if (st != NULL && st->dnr != 0u) {
        while ((mp = os_getq(q)) != NULL) {
            if (dnr_down(st, q, mp) != 0) break;
        }
        if (G.inited) otm_pump();
    } else if (st != NULL && st->raw == 0u) {
        while ((mp = os_getq(q)) != NULL) {
            if (process_down(st, q, mp) != 0) break;
        }
        otm_pump();
    } else {
        while ((mp = os_getq(q)) != NULL) os_freemsg(mp);
    }
    otm_leave("wsrv");
    return 0;
}

/* ---------------------------------------------------------------------------------------------------- read side */
int otm_rput(queue_t *q, mblk_t *mp)
{
    otm_enter("rput");
    S.rputs++;
    if (mp == G.tmr && G.tmr != NULL) {
        if (os_timer_valid(mp)) on_tick();
    } else {
        os_putnext(q, mp);                             /* nothing arrives from below a driver; pass whatever it is */
    }
    otm_leave("rput");
    return 0;
}

int otm_rsrv(queue_t *q)
{
    otm_stream *st;
    mblk_t *mp;
    otm_enter("rsrv");
    S.rsrvs++;
    while ((mp = os_getq(q)) != NULL) {
        if (mp == G.tmr && G.tmr != NULL) {
            if (os_timer_valid(mp)) on_tick();
        } else {
            os_freemsg(mp);
        }
    }
    st = stream_of_q(q);
    if (st != NULL && st->raw == 0u && st->dnr == 0u && G.inited) {
        tpi_rsrv(&st->ep);                             /* back-enable: deliver queued indications */
        otm_pump();
    }
    otm_leave("rsrv");
    return 0;
}

/* ---------------------------------------------------------------------------------------------------- module life */
static void set_mod_name(const char *name)
{
    size_t i = 0;
    if (name != NULL) {
        while (i < sizeof G.name - 1u && name[i] != '\0') { G.name[i] = name[i]; i++; }
    }
    G.name[i] = '\0';
}
void otm_note_load(const char *name)
{
    set_mod_name(name);
    lb("GetOTInstallInfo: data of this fragment at ");
    lp(&G);
    ls(" size=");
    ld((long)sizeof G);
    ls(" (ns_t ");
    ld((long)sizeof(ns_t));
    ls(" hub ");
    ld((long)sizeof(tpi_hub));
    ls(") end=");
    lp((const uint8_t *)&G + sizeof G);
    le();
}

/* ONE core serves the three names (shared core, round 11): InitStreamModule / TerminateStreamModule come once per name; the stack, the timer and the deferred task go
 * with the LAST terminate (a bit per name: calling a name twice does not count twice). */
__attribute__((optimize("no-tree-switch-conversion"))) static unsigned mod_bit(const char *name)
{
    if (name == NULL) return 8u;
    if (name[0] == 't') return 1u;
    if (name[0] == 'u') return 2u;
    if (name[0] == 'r') return 4u;
    if (name[0] == 'd') return 16u;
    return 8u;
}
int otm_init_module(const char *name)
{
    volatile uint8_t *p = (volatile uint8_t *)(void *)&G;
    size_t i, n = sizeof G, pages = 0;
    set_mod_name(name);
    G.mods |= mod_bit(name);
    lb("InitStreamModule: touching the data pages of the fragment (bss test) ");
    lp(&G);
    ls(" .. ");
    lp((const uint8_t *)&G + n);
    le();
    for (i = 0; i < n; i += 4096u) { p[i] = p[i]; pages++; }
    p[n - 1u] = p[n - 1u];
    lb("InitStreamModule: bss test passed, pages=");
    ld((long)pages);
    ls(" clock=");
    ld((long)net_port_millis());
    ls("ms (Timing UpTime)");
    le();
    return 1;
}

void otm_term_module(const char *name)
{
    set_mod_name(name);
    lb("TerminateStreamModule: stats opens=");
    ld((long)S.opens);
    ls(" closes=");
    ld((long)S.closes);
    ls(" wputs=");
    ld((long)S.wputs);
    ls(" ticks=");
    ld((long)S.ticks);
    ls(" ns_submits=");
    ld((long)S.ns_submits);
    ls(" err=");
    ld((long)S.ns_submit_err);
    ls(" events=");
    ld((long)S.ev_in);
    ls(" retries=");
    ld((long)S.retries);
    ls(" alloc_fail=");
    ld((long)S.alloc_fail);
    le();
    lb("TerminateStreamModule: stack min_remaining=");
    ld((long)S.stack_min_remaining);
    ls(" max_used=");
    ld((long)S.stack_max_used);
    ls(" window=");
    ld((long)S.stack_window);
    ls(" conres_unresolved=");
    ld((long)S.conres_unresolved);
    ls(" hub fatal=");
    ld((long)G.hub.st.fatal);
    ls(" malformed=");
    ld((long)G.hub.st.malformed);
    ls(" entropy_unready_draws=");
    ld((long)net_port_rand_unready_draws());
    le();
    G.mods &= ~mod_bit(name);
    if (G.mods != 0u) {
        lb("TerminateStreamModule: another name is still loaded: the stack stays, mask=");
        ld((long)G.mods);
        le();
        return;
    }
    dnr_net_down();
    if (G.tmr != NULL) { os_timer_free(G.tmr); G.tmr = NULL; G.tmr_q = NULL; }
    if (G.dt != 0) { os_dt_destroy(G.dt); G.dt = 0; G.dt_scheduled = 0; }
    G.el_live = 0; G.ctl = NULL;
    if (G.inited) {
        ns_destroy(&G.ns);
        S.ns_destroys++;
        G.inited = 0;
        lb("TerminateStreamModule: ns_destroy done");
        le();
    }
}

const otm_stats *otm_get_stats(void) { return &S; }

void otm_test_reset(void)
{
    if (G.inited) ns_destroy(&G.ns);
    {
        int i;
        for (i = 0; i < 2; i++) {
            if (G.low[i].pend_mp != NULL) os_freemsg(G.low[i].pend_mp);
            if (G.drn[i].pend_mp != NULL) os_freemsg(G.drn[i].pend_mp);
        }
    }
    memset(&G, 0, sizeof G);
    memset(&S, 0, sizeof S);
}

/* E5: the lookup table is consistent: bounded per stream, every live entry belongs to an open dnr stream, numbers in range, at most OTM_DNR_ORPHANS orphans */
static int dnr_check(void)
{
    unsigned i, j;
    for (i = 0; i < DNR_TAB; i++) {
        const dnr_ent *e = &G.dnr[i];
        if (e->state > DE_OWED) return 1;
        if (e->state == DE_FREE) continue;
        if (e->state == DE_PEND && dnr_stream(e->serial) == NULL) return 2;
        if ((e->state == DE_PEND || e->state == DE_ORPHAN) && (e->seq < OTM_DNR_SEQ_BASE || e->seq > DNR_SEQ_END)) return 3;
        if (e->state == DE_OWED && e->seq != 0u) return 4;
        if (e->state == DE_PEND || e->state == DE_ORPHAN)
            for (j = 0; j < i; j++) if ((G.dnr[j].state == DE_PEND || G.dnr[j].state == DE_ORPHAN) && G.dnr[j].seq == e->seq) return 5;
    }
    for (i = 0; i < DNR_TAB; i++)
        if (G.dnr[i].state == DE_PEND && dnr_count(G.dnr[i].serial, DE_PEND) > OTM_DNR_PER_STREAM) return 6;
    if (dnr_count(0u, DE_ORPHAN) > OTM_DNR_ORPHANS) return 7;
    return 0;
}

int otm_test_check(void)
{
    int r;
    r = dnr_check();
    if (r != 0) return 3000 + r;
    if (!G.inited) return 0;
    r = tpi_hub_check(&G.hub);
    if (r != 0) return 1000 + r;
    r = ns_check(&G.ns);
    return r != 0 ? 2000 + r : 0;
}

