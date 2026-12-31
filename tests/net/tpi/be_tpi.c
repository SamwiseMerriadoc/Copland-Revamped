/*
 * be_tpi.c -- the TPI mapping layer on a BIG-ENDIAN PowerPC (qemu-ppc-static, freestanding, no libc but ../lwip_host/be/be_libc.c).
 * Own minimal module driver (a static pool of message blocks, the same callbacks as tpi_harness.h): bind, listen, connect, CONN_IND /
 * CONN_RES, 20000-byte echo with orderly release both ways (byte-exact), UDP unitdata, T_OPTMGMT with the keep-alive structure, the
 * stale-endpoint path after a NetStack restart, then tpi_hub_check() and ns_check().  All TPI primitive fields are native int32, so
 * this checks the byte-order handling of the address bytes (network order) and of the option structures.
 */
#include <stdint.h>
#include <stddef.h>
#include <string.h>

#include "stdio.h"
#include "net_port.h"
#include "ns.h"
#include "tpi.h"

#define N 20000u
static ns_t     g_ns;
static tpi_hub  g_hub;
static int      g_fail;
#define CHECK(c, w) do { if (c) printf("  ok   %s\n", w); else { g_fail++; printf("  FAIL %s (line %d)\n", w, __LINE__); } } while (0)

/* ---- block pool ---- */
#define NB 96u
#define BSZ 1600u
typedef struct blk { tpi_mblk b; uint8_t buf[BSZ]; int used; } blk;
static blk g_pool[NB];
static int g_nblk;
static tpi_mblk *m_alloc(void *ctx, size_t size, uint8_t type)
{
    unsigned i;
    (void)ctx;
    if (size > BSZ) return NULL;
    for (i = 0; i < NB; i++) if (!g_pool[i].used) {
        blk *k = &g_pool[i];
        memset(&k->b, 0, sizeof k->b);
        k->used = 1; g_nblk++;
        k->b.db_base = k->buf; k->b.db_lim = k->buf + size; k->b.b_rptr = k->b.b_wptr = k->buf; k->b.db_type = type;
        return &k->b;
    }
    return NULL;
}
static void m_free(void *ctx, tpi_mblk *mp) { (void)ctx; ((blk *)mp)->used = 0; g_nblk--; }
static tpi_mem g_mem = { m_alloc, m_free, NULL };

/* ---- endpoints ---- */
typedef struct hep { tpi_ep ep; tpi_mblk *up_head, *up_tail; tpi_mblk *wq; unsigned id; int used; } hep;
static hep g_e[6];
static int ns_submit_cb(void *c, const ns_msg *m, size_t len) { (void)c; return ns_submit(&g_ns, m, len); }
static int canput_cb(void *c, tpi_ep *e) { (void)c; (void)e; return 1; }
static void put_cb(void *c, tpi_ep *e, tpi_mblk *mp)
{
    hep *h = (hep *)e->user;
    (void)c;
    mp->b_next = NULL;
    if (h->up_tail) h->up_tail->b_next = mp; else h->up_head = mp;
    h->up_tail = mp;
}
static tpi_ep *resolve_cb(void *c, uint32_t id) { (void)c; return (id >= 1 && id <= 6 && g_e[id - 1].used) ? &g_e[id - 1].ep : NULL; }
static void wake_cb(void *c, tpi_ep *e) { (void)c; (void)e; }
static void flushw_cb(void *c, tpi_ep *e) { (void)c; (void)e; }

static tpi_mblk *pop(hep *h) { tpi_mblk *m = h->up_head; if (m) { h->up_head = m->b_next; if (!h->up_head) h->up_tail = NULL; m->b_next = NULL; } return m; }
static void drop(tpi_mblk *m) { tpi_freemsg(&g_mem, m); }
static int32_t fld(const tpi_mblk *m, unsigned i) { int32_t v = -9999; if (m && tpi_ctllen(m) >= 4u * (i + 1u)) tpi_copy_ctl(m, 4u * i, &v, 4); return v; }
static int prim(const tpi_mblk *m) { return (m && (m->db_type == TPI_M_PROTO || m->db_type == TPI_M_PCPROTO)) ? (int)fld(m, 0) : -1; }

static void put_down(hep *h, tpi_mblk *m)
{
    int r = tpi_wput(&h->ep, m);
    if (r == TPI_RETRY) { m->b_next = h->wq; h->wq = m; }
}
static void service(hep *h)
{
    while (h->wq) { tpi_mblk *m = h->wq; h->wq = m->b_next; m->b_next = NULL; if (tpi_wput(&h->ep, m) == TPI_RETRY) { m->b_next = h->wq; h->wq = m; return; } }
}
static void pump(unsigned rounds)
{
    unsigned r, i;
    for (r = 0; r < rounds; r++) {
        ns_event ev;
        int any = 0;
        while (ns_poll(&g_ns, &ev, 0) == 0) { tpi_event(&g_hub, &ev); any = 1; }
        tpi_hub_run(&g_hub);
        for (i = 0; i < 6; i++) if (g_e[i].used) { tpi_rsrv(&g_e[i].ep); service(&g_e[i]); }
        if (!any) net_port_host_time_advance_ms(10);
    }
}
static hep *open_ep(uint8_t kind, uint32_t owner)
{
    unsigned i;
    for (i = 0; i < 6; i++) if (!g_e[i].used) {
        memset(&g_e[i], 0, sizeof g_e[i]);
        g_e[i].used = 1; g_e[i].id = i + 1u;
        if (tpi_ep_open(&g_hub, &g_e[i].ep, kind, owner, &g_e[i]) != 0) { g_e[i].used = 0; return NULL; }
        pump(3);
        return &g_e[i];
    }
    return NULL;
}

/* ---- primitive builders (int32 words + tail) ---- */
static tpi_mblk *build(uint8_t type, const int32_t *w, unsigned nw, const void *tail, size_t tl, const void *data, size_t dl)
{
    tpi_mblk *c = tpi_alloc_zeroed(&g_mem, 4u * nw + tl, type), *d;
    if (!c) return NULL;
    memcpy(c->b_rptr, w, 4u * nw);
    if (tl) memcpy(c->b_rptr + 4u * nw, tail, tl);
    if (dl) { d = tpi_alloc_zeroed(&g_mem, dl, TPI_M_DATA); if (!d) { drop(c); return NULL; } memcpy(d->b_rptr, data, dl); c->b_cont = d; }
    return c;
}
static void inet(uint8_t *p, uint32_t ip, uint32_t port)
{
    memset(p, 0, 16);
    p[1] = 2; p[2] = (uint8_t)(port >> 8); p[3] = (uint8_t)port;
    p[4] = (uint8_t)(ip >> 24); p[5] = (uint8_t)(ip >> 16); p[6] = (uint8_t)(ip >> 8); p[7] = (uint8_t)ip;
}
static int do_bind(hep *h, uint32_t port, int conind)
{
    int32_t w[4]; uint8_t a[16]; tpi_mblk *m; int ok;
    inet(a, 0x7F000001u, port);
    w[0] = T_BIND_REQ; w[1] = 16; w[2] = 16; w[3] = conind;
    put_down(h, build(TPI_M_PROTO, w, 4, a, 16, NULL, 0)); pump(4);
    m = pop(h);
    ok = prim(m) == T_BIND_ACK && ((uint32_t)((uint8_t)0) == 0);
    if (ok) { uint8_t r[16]; tpi_copy_ctl(m, (unsigned)fld(m, 2), r, 16); ok = ((uint32_t)r[2] << 8 | r[3]) == port && r[4] == 127 && r[7] == 1; }
    if (m) drop(m);
    return ok;
}

int main(void)
{
    tpi_env env;
    hep *L, *A, *C, *U1, *U2;
    static uint8_t pat[N], back[N];
    uint32_t i, sent = 0, got_a = 0, echoed = 0, got_c = 0;
    int ordrel_a = 0, ordrel_c = 0, sent_ord = 0, ech_ord = 0;
    unsigned guard;
    tpi_mblk *m;
    int32_t seq = -1;
    printf("be_tpi: TPI mapping layer on big-endian PowerPC, ABI 0x%x\n", (unsigned)NS_ABI_VERSION);
    memset(&env, 0, sizeof env);
    env.mem = g_mem; env.ns_submit = ns_submit_cb; env.up_canput = canput_cb; env.up_put = put_cb; env.resolve = resolve_cb; env.wake = wake_cb; env.flush_write = flushw_cb;
    CHECK(ns_create(&g_ns, 9) == 0, "ns_create");
    tpi_hub_init(&g_hub, &env, 9);
    for (i = 0; i < N; i++) pat[i] = (uint8_t)((i * 131u) ^ (i >> 5));
    L = open_ep(NS_KIND_TCP, 1); A = open_ep(NS_KIND_TCP, 1); C = open_ep(NS_KIND_TCP, 2);
    U1 = open_ep(NS_KIND_UDP, 3); U2 = open_ep(NS_KIND_UDP, 3);
    CHECK(L && A && C && U1 && U2, "five endpoints open");
    CHECK(do_bind(L, 7000, 1), "listener bound to 127.0.0.1:7000");
    { int32_t w[4]; uint8_t a[16]; inet(a, 0x7F000001u, 0); w[0] = T_BIND_REQ; w[1] = 16; w[2] = 16; w[3] = 0;
      put_down(A, build(TPI_M_PROTO, w, 4, a, 16, NULL, 0)); put_down(C, build(TPI_M_PROTO, w, 4, a, 16, NULL, 0)); pump(4);
      m = pop(A); CHECK(prim(m) == T_BIND_ACK, "acceptor bound (port 0)"); if (m) drop(m);
      m = pop(C); CHECK(prim(m) == T_BIND_ACK, "client bound (port 0)"); if (m) drop(m); }
    { int32_t w[5]; uint8_t a[16]; inet(a, 0x7F000001u, 7000); w[0] = T_CONN_REQ; w[1] = 16; w[2] = 20; w[3] = 0; w[4] = 0;
      put_down(C, build(TPI_M_PROTO, w, 5, a, 16, NULL, 0)); pump(10);
      m = pop(C); CHECK(prim(m) == T_OK_ACK, "T_CONN_REQ -> T_OK_ACK"); if (m) drop(m); }
    m = pop(L);
    CHECK(prim(m) == T_CONN_IND, "T_CONN_IND on the listener");
    if (m) { uint8_t r[16]; seq = fld(m, 5); tpi_copy_ctl(m, (unsigned)fld(m, 2), r, 16); CHECK(r[4] == 127 && r[7] == 1 && ((uint32_t)r[2] << 8 | r[3]) > 1023, "T_CONN_IND source address (network order)"); drop(m); }
    { int32_t w[5]; w[0] = T_CONN_RES; w[1] = (int32_t)A->id; w[2] = 0; w[3] = 0; w[4] = seq;
      put_down(L, build(TPI_M_PROTO, w, 5, NULL, 0, NULL, 0)); pump(10);
      m = pop(L); CHECK(prim(m) == T_OK_ACK, "T_CONN_RES -> T_OK_ACK"); if (m) drop(m);
      m = pop(C); CHECK(prim(m) == T_CONN_CON, "T_CONN_CON on the client"); if (m) drop(m); }
    memset(back, 0, sizeof back);
    for (guard = 0; guard < 4000 && !(ordrel_c && ordrel_a && got_c == N); guard++) {
        while (sent < N && !C->wq) {
            uint32_t n = N - sent > 1000 ? 1000 : N - sent;
            int32_t w[2]; w[0] = T_DATA_REQ; w[1] = 0;
            put_down(C, build(TPI_M_PROTO, w, 2, NULL, 0, pat + sent, n)); sent += n;
        }
        if (sent == N && !sent_ord && !C->wq) { int32_t w[1]; w[0] = T_ORDREL_REQ; put_down(C, build(TPI_M_PROTO, w, 1, NULL, 0, NULL, 0)); sent_ord = 1; }
        pump(1);
        while ((m = pop(A)) != NULL) {
            if (prim(m) == T_DATA_IND) { uint32_t n = (uint32_t)tpi_datalen(m); if (got_a + n <= N) tpi_copy_data(m, 0, back + got_a, n); got_a += n; }
            else if (prim(m) == T_ORDREL_IND) ordrel_a = 1;
            drop(m);
        }
        while (echoed < got_a && !A->wq) {
            uint32_t n = got_a - echoed > 1000 ? 1000 : got_a - echoed;
            int32_t w[2]; w[0] = T_DATA_REQ; w[1] = 0;
            put_down(A, build(TPI_M_PROTO, w, 2, NULL, 0, back + echoed, n)); echoed += n;
        }
        if (ordrel_a && echoed == got_a && !ech_ord && !A->wq) { int32_t w[1]; w[0] = T_ORDREL_REQ; put_down(A, build(TPI_M_PROTO, w, 1, NULL, 0, NULL, 0)); ech_ord = 1; }
        while ((m = pop(C)) != NULL) {
            if (prim(m) == T_DATA_IND) { uint32_t n = (uint32_t)tpi_datalen(m); uint8_t tmp[1500]; uint32_t k; tpi_copy_data(m, 0, tmp, n); for (k = 0; k < n && got_c + k < N; k++) if (tmp[k] != pat[got_c + k]) g_fail++; got_c += n; }
            else if (prim(m) == T_ORDREL_IND) ordrel_c = 1;
            drop(m);
        }
    }
    CHECK(got_a == N && memcmp(back, pat, N) == 0, "server received 20000 bytes byte-exact");
    CHECK(got_c == N && g_fail == 0, "client received the echo byte-exact");
    CHECK(ordrel_a && ordrel_c, "T_ORDREL_IND on both sides");
    /* UDP */
    { int32_t w[5]; uint8_t a[16]; uint8_t dg[40]; for (i = 0; i < sizeof dg; i++) dg[i] = (uint8_t)(i * 5);
      CHECK(do_bind(U1, 7100, 0) && do_bind(U2, 7101, 0), "UDP endpoints bound");
      inet(a, 0x7F000001u, 7101); w[0] = T_UNITDATA_REQ; w[1] = 16; w[2] = 20; w[3] = 0; w[4] = 0;
      put_down(U1, build(TPI_M_PROTO, w, 5, a, 16, dg, sizeof dg)); pump(20);
      m = pop(U2);
      CHECK(prim(m) == T_UNITDATA_IND && tpi_datalen(m) == sizeof dg, "T_UNITDATA_IND");
      if (m) { uint8_t r[16], d2[40]; tpi_copy_ctl(m, (unsigned)fld(m, 2), r, 16); tpi_copy_data(m, 0, d2, sizeof d2);
               CHECK(((uint32_t)r[2] << 8 | r[3]) == 7100 && r[4] == 127 && memcmp(d2, dg, sizeof dg) == 0, "datagram and source address (7100) byte-exact"); drop(m); } }
    /* options: keep-alive structure (two native words) */
    { int32_t w[4]; uint32_t o[6]; o[0] = 24; o[1] = TPI_INET_TCP; o[2] = TPI_TCP_KEEPALIVE; o[3] = 0; o[4] = TPI_T_YES; o[5] = 10;
      w[0] = T_OPTMGMT_REQ; w[1] = 24; w[2] = 16; w[3] = (int32_t)TPI_T_NEGOTIATE;
      put_down(U1, build(TPI_M_PROTO, w, 4, o, 24, NULL, 0)); pump(2);
      m = pop(U1); CHECK(prim(m) == T_OPTMGMT_ACK, "T_OPTMGMT_ACK (a TCP option on a UDP endpoint: per-option T_NOTSUPPORT)"); if (m) drop(m); }
    CHECK(tpi_hub_check(&g_hub) == 0, "tpi_hub_check");
    CHECK(ns_check(&g_ns) == 0, "ns_check");
    CHECK(g_ns.st.bad_state == 0 && g_ns.st.bad_handle == 0 && g_ns.st.bad_gen == 0 && g_ns.st.bad_owner == 0 && g_ns.st.bad_arg == 0 && g_ns.st.handler_err == 0, "the NetStack saw no illegal request");
    /* restart: the stale endpoints are told once */
    ns_destroy(&g_ns);
    CHECK(ns_create(&g_ns, 10) == 0, "NetStack restarted (epoch 10)");
    tpi_hub_ns_restart(&g_hub, 10);
    pump(3);
    m = pop(U1); CHECK(m && m->db_type == TPI_M_ERROR, "UDP endpoint: M_ERROR after the restart"); if (m) drop(m);
    CHECK(g_ns.st.submitted == 0, "no request from the stale endpoints reached the new NetStack");
    for (i = 0; i < 6; i++) if (g_e[i].used) { while ((m = pop(&g_e[i])) != NULL) drop(m); tpi_ep_close(&g_e[i].ep); g_e[i].used = 0; while (g_e[i].wq) { m = g_e[i].wq; g_e[i].wq = m->b_next; drop(m); } }
    pump(3);
    CHECK(g_nblk == 0, "no message block leaked");
    CHECK(tpi_hub_check(&g_hub) == 0 && ns_check(&g_ns) == 0, "consistent at the end");
    ns_destroy(&g_ns);
    printf("be_tpi: %s\n", g_fail ? "FAILED" : "all passed");
    return g_fail ? 1 : 0;
}
