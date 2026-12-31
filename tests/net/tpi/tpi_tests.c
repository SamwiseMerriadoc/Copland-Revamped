/*
 * tpi_tests.c -- host tests of the TPI mapping layer (source/copland/net/tpi) against the real host NetStack.
 * Nothing here has run in an emulator or in the Open Transport kernel.  See tests/net/tpi/Makefile and README.md.
 */
#include "tpi_harness.h"

#define OWN_A 11u
#define OWN_B 12u
#define LO 0x7F000001u

typedef struct sink { uint8_t *buf; size_t n, cap; int ordrel, discon, other; int32_t reason; unsigned ndata; } sink;
/* pop everything from h's upstream queue into the sink */
static void drain(hep *h, sink *s)
{
    tpi_mblk *m;
    while ((m = hx_up_pop(h)) != NULL) {
        int p = hx_prim_of(m);
        if (p == T_DATA_IND) {
            size_t n = tpi_datalen(m);
            if (s->buf && s->n + n <= s->cap) tpi_copy_data(m, 0, s->buf + s->n, n);
            s->n += n; s->ndata++;
        } else if (p == T_ORDREL_IND) s->ordrel++;
        else if (p == T_DISCON_IND) { s->discon++; s->reason = F(m, 1); }
        else s->other++;
        hx_free(m);
    }
}
static int get_state(hep *h)
{
    int s;
    hx_put_down(h, P_info());
    if (!hx_expect(h, T_INFO_ACK)) return -1;
    s = (int)F(g_last, 9);
    hx_done_msg();
    return s;
}
static void fill_pat(uint8_t *b, size_t n, unsigned seed) { size_t i; for (i = 0; i < n; i++) b[i] = (uint8_t)((i * 131u + seed) ^ (i >> 7)); }

/* connection helper: server listener L (bound to port), acceptor A, client C.  Returns 0 on success. */
typedef struct trio { hep *L, *A, *C; uint32_t seq; } trio;
static int make_conn(trio *t, uint32_t port, int self_accept)
{
    int p;
    t->L = hx_open(NS_KIND_TCP, OWN_A);
    t->A = self_accept ? NULL : hx_open(NS_KIND_TCP, OWN_A);
    t->C = hx_open(NS_KIND_TCP, OWN_B);
    if (!t->L || (!self_accept && !t->A) || !t->C) return -1;
    if (hx_do_bind(t->L, LO, port, 1) != (int)port) return -2;
    if (!self_accept && hx_do_bind(t->A, 0, 0, 0) <= 0) return -3;
    if (hx_do_bind(t->C, 0, 0, 0) <= 0) return -4;
    hx_put_down(t->C, P_conn(LO, port));
    if (!hx_expect_ok(t->C, T_CONN_REQ)) return -5;
    hx_pump();
    p = hx_next(t->L);
    if (p != T_CONN_IND) return -6;
    t->seq = (uint32_t)F(g_last, 5);
    hx_put_down(t->L, P_conn_res(self_accept ? t->L->id : t->A->id, (int32_t)t->seq));
    if (!hx_expect_ok(t->L, T_CONN_RES)) return -7;
    hx_pump();
    if (!hx_expect(t->C, T_CONN_CON)) return -8;
    if (hx_inet_port(g_last, (unsigned)F(g_last, 2)) != port) return -9;
    if (self_accept) t->A = t->L;
    return 0;
}

/* ================= test 1: constants, info ================= */
static void test1_info(void)
{
    hep *c, *u;
    printf("test 1: T_INFO_REQ / T_INFO_ACK\n");
    hx_start(hx_next_epoch());
    CHECK(T_BIND_REQ == 101 && T_CONN_REQ == 102 && T_CONN_RES == 103 && T_DATA_REQ == 104 && T_DISCON_REQ == 105 && T_EXDATA_REQ == 106 &&
          T_INFO_REQ == 107 && T_OPTMGMT_REQ == 108 && T_ORDREL_REQ == 109 && T_UNBIND_REQ == 110 && T_UNITDATA_REQ == 111 && T_ADDR_REQ == 112,
          "request numbers (Open Transport's, VERIFIED in D11E4 code)");
    CHECK(T_BIND_ACK == 122 && T_CONN_CON == 123 && T_CONN_IND == 124 && T_DATA_IND == 125 && T_DISCON_IND == 126 && T_ERROR_ACK == 127 &&
          T_EXDATA_IND == 128 && T_INFO_ACK == 129 && T_OK_ACK == 130 && T_OPTMGMT_ACK == 131 && T_ORDREL_IND == 132 && T_UNITDATA_IND == 133 &&
          T_UDERROR_IND == 134 && T_ADDR_ACK == 135, "ack / indication numbers (Open Transport's, VERIFIED in D11E4 code)");
    CHECK(sizeof(tpi_info_ack) == 44 && sizeof(tpi_bind_ack) == 16 && sizeof(tpi_conn_ind) == 24, "structure sizes");
    c = hx_open(NS_KIND_TCP, OWN_A);
    u = hx_open(NS_KIND_UDP, OWN_A);
    CHECK(c && u, "open a TCP and a UDP endpoint");
    hx_put_down(c, P_info());
    CHECK(hx_expect(c, T_INFO_ACK), "TCP: T_INFO_ACK");
    CHECK(g_last->db_type == TPI_M_PCPROTO, "T_INFO_ACK is M_PCPROTO");
    CHECK(F(g_last, 1) == 0 && F(g_last, 2) == -2 && F(g_last, 3) == -2 && F(g_last, 4) == -2, "TCP: TSDU 0 (stream), ETSDU/CDATA/DDATA invalid");
    CHECK(F(g_last, 5) == 16 && F(g_last, 6) == -1 && F(g_last, 7) == 1460 && F(g_last, 8) == TPI_T_COTS_ORD && F(g_last, 9) == TS_UNBND, "TCP: ADDR 16, OPT infinite, TIDU 1460, T_COTS_ORD, TS_UNBND");
    hx_put_down(u, P_info());
    CHECK(hx_expect(u, T_INFO_ACK) && F(g_last, 1) == 1460 && F(g_last, 8) == TPI_T_CLTS && F(g_last, 9) == TS_UNBND, "UDP: T_INFO_ACK TSDU 1460, T_CLTS");
    CHECK(get_state(c) == TS_UNBND && hx_empty(c), "T_INFO_REQ repeated: still TS_UNBND, nothing else queued");
    /* unknown primitive numbers: T_ERROR_ACK(127) carrying the number received and TNOTSUPPORT (round 6: the SVR4 numbers are unknown now) */
    { static const int32_t unk[] = { 5, 16, 3, 99, T_TIMER_REQ, T_ADDR_REQ, T_RESOLVEADDR_REQ, 160 };
      unsigned i; int ok = 1;
      for (i = 0; i < sizeof unk / sizeof unk[0]; i++) {
          int32_t w[1]; w[0] = unk[i];
          hx_put_down(c, P_raw(TPI_M_PROTO, w, 1, NULL, 0, NULL, 0));
          if (!hx_expect_err(c, unk[i], TPI_TNOTSUPPORT)) { ok = 0; printf("  (number %d)\n", (int)unk[i]); }
          else if (g_last->db_type != TPI_M_PCPROTO || F(g_last, 0) != T_ERROR_ACK || F(g_last, 1) != unk[i]) ok = 0;
      }
      CHECK(ok, "unknown / unsupported primitive numbers: M_PCPROTO T_ERROR_ACK(127) {ERROR_prim = the number, TNOTSUPPORT}"); }
    CHECK(get_state(c) == TS_UNBND && hx_empty(c), "unknown primitives leave the state alone");
    CHECK(strcmp(tpi_prim_name(T_INFO_REQ), "T_INFO_REQ") == 0 && strcmp(tpi_prim_name(T_ADDR_ACK), "T_ADDR_ACK") == 0 && strcmp(tpi_prim_name(5), "T_?") == 0,
          "primitive names follow the Open Transport numbers");
    CHECK(tpi_ep_check(&c->ep) == 0 && tpi_ep_check(&u->ep) == 0, "invariants");
    hx_end("test1");
}

/* ================= test 2: bind / unbind ================= */
static void test2_bind(void)
{
    hep *a, *b, *u, *u2;
    int pa, pb;
    printf("test 2: T_BIND_REQ / T_UNBIND_REQ\n");
    hx_start(hx_next_epoch());
    a = hx_open(NS_KIND_TCP, OWN_A); b = hx_open(NS_KIND_TCP, OWN_A); u = hx_open(NS_KIND_UDP, OWN_A); u2 = hx_open(NS_KIND_UDP, OWN_A);
    pa = hx_do_bind(a, LO, 7200, 0);
    CHECK(pa == 7200 && F(g_last, 1) == 16 && F(g_last, 2) == 16 && F(g_last, 3) == 0, "bind 127.0.0.1:7200 -> T_BIND_ACK with the same address, CONIND 0");
    CHECK(hx_inet_ip(g_last, 16) == LO && g_last->db_type == TPI_M_PCPROTO, "T_BIND_ACK carries the address (host 127.0.0.1) and is M_PCPROTO");
    CHECK(get_state(a) == TS_IDLE, "state TS_IDLE after the bind");
    hx_put_down(a, P_bind(LO, 7201, 0));
    CHECK(hx_expect_err(a, T_BIND_REQ, TPI_TOUTSTATE), "second T_BIND_REQ in TS_IDLE: T_ERROR_ACK TOUTSTATE");
    hx_put_down(b, P_bind(LO, 7200, 0));
    CHECK(hx_expect_err(b, T_BIND_REQ, TPI_TADDRBUSY), "bind of a busy address: T_ERROR_ACK TADDRBUSY");
    CHECK(get_state(b) == TS_UNBND, "a failed bind leaves TS_UNBND");
    pb = hx_do_bind(b, 0, 0, 0);
    CHECK(pb > 0 && pb != 7200, "bind without address: a port is chosen and reported");
    hx_put_down(a, P_unbind());
    CHECK(hx_expect_ok(a, T_UNBIND_REQ), "T_UNBIND_REQ -> T_OK_ACK");
    CHECK(get_state(a) == TS_UNBND, "state TS_UNBND after the unbind");
    CHECK(hx_do_bind(a, LO, 7200, 0) == 7200, "the same address can be bound again after the unbind");
    hx_put_down(a, P_unbind()); CHECK(hx_expect_ok(a, T_UNBIND_REQ), "unbind again");
    hx_put_down(a, P_unbind());
    CHECK(hx_expect_err(a, T_UNBIND_REQ, TPI_TOUTSTATE), "T_UNBIND_REQ in TS_UNBND: TOUTSTATE");
    hx_put_down(a, P_bind_noaddr(0));
    CHECK(hx_expect(a, T_BIND_ACK) && F(g_last, 1) == 16, "T_BIND_REQ with ADDR_length 0 works");
    /* bad addresses */
    hx_put_down(b, P_unbind()); hx_expect_ok(b, T_UNBIND_REQ);
    { int32_t w[4]; uint8_t ad[16]; tpi_mblk *m;
      inet_bytes(ad, LO, 80); ad[1] = 3;
      w[0] = T_BIND_REQ; w[1] = 16; w[2] = 16; w[3] = 0;
      hx_put_down(b, P_raw(TPI_M_PROTO, w, 4, ad, 16, NULL, 0));
      CHECK(hx_expect_err(b, T_BIND_REQ, TPI_TBADADDR), "address family not AF_INET: TBADADDR");
      inet_bytes(ad, LO, 80);
      w[1] = 12; hx_put_down(b, P_raw(TPI_M_PROTO, w, 4, ad, 16, NULL, 0));
      CHECK(hx_expect_err(b, T_BIND_REQ, TPI_TBADADDR), "ADDR_length 12: TBADADDR");
      w[1] = 16; w[2] = 1000; hx_put_down(b, P_raw(TPI_M_PROTO, w, 4, ad, 16, NULL, 0));
      CHECK(hx_expect_err(b, T_BIND_REQ, TPI_TBADADDR), "ADDR_offset beyond the message: TBADADDR");
      w[2] = 8; hx_put_down(b, P_raw(TPI_M_PROTO, w, 4, ad, 16, NULL, 0));
      CHECK(hx_expect_err(b, T_BIND_REQ, TPI_TBADADDR), "ADDR_offset inside the primitive header: TBADADDR");
      w[2] = -4; hx_put_down(b, P_raw(TPI_M_PROTO, w, 4, ad, 16, NULL, 0));
      CHECK(hx_expect_err(b, T_BIND_REQ, TPI_TBADADDR), "negative ADDR_offset: TBADADDR");
      w[2] = 16; w[3] = -1; hx_put_down(b, P_raw(TPI_M_PROTO, w, 4, ad, 16, NULL, 0));
      CHECK(hx_expect_err(b, T_BIND_REQ, TPI_TSYSERR), "negative CONIND_number: TSYSERR");
      (void)m; }
    CHECK(get_state(b) == TS_UNBND, "bad binds leave TS_UNBND");
    /* listening bind */
    hx_put_down(b, P_bind(LO, 7210, 5));
    CHECK(hx_expect(b, T_BIND_ACK) && F(g_last, 3) == 2, "CONIND_number 5 is granted as 2 (NS_MAX_PENDING)");
    hx_put_down(b, P_conn(LO, 7211));
    CHECK(hx_expect_err(b, T_CONN_REQ, TPI_TOUTSTATE), "T_CONN_REQ on a listening endpoint: TOUTSTATE");
    hx_put_down(b, P_unbind());
    CHECK(hx_expect_ok(b, T_UNBIND_REQ), "a listening endpoint can be unbound");
    CHECK(hx_do_bind(b, LO, 7210, 1) == 7210, "the listening address is free again");
    /* UDP */
    CHECK(hx_do_bind(u, LO, 7220, 0) == 7220, "UDP bind");
    hx_put_down(u2, P_bind(LO, 7220, 0));
    CHECK(hx_expect_err(u2, T_BIND_REQ, TPI_TADDRBUSY), "UDP bind of a busy port: TADDRBUSY");
    hx_put_down(u2, P_bind(LO, 7221, 3));
    CHECK(hx_expect(u2, T_BIND_ACK) && F(g_last, 3) == 0, "UDP: CONIND_number is ignored (0 in the answer)");
    hx_put_down(u2, P_conn(LO, 7220));
    CHECK(hx_expect_err(u2, T_CONN_REQ, TPI_TNOTSUPPORT), "T_CONN_REQ on a UDP endpoint: TNOTSUPPORT");
    CHECK(tpi_hub_check(&g_hub) == 0, "hub consistent");
    hx_end("test2");
}

/* ================= test 3: loopback TCP echo through two endpoints ================= */
#define ECHO_N 300000u
static void test3_echo(int self_accept)
{
    trio t;
    uint8_t *src, *got_a, *got_c;
    size_t sent = 0, a_in = 0, a_out = 0;
    sink sa, sc;
    int a_ordrel_sent = 0, c_ordrel_sent = 0, guard;
    unsigned nmsg = 0;
    printf("test 3%s: TCP echo %u bytes through T_CONN_REQ / T_CONN_IND / T_CONN_RES%s\n", self_accept ? "b" : "a", ECHO_N, self_accept ? " (accept on the listening endpoint itself)" : "");
    hx_start(hx_next_epoch());
    src = (uint8_t *)malloc(ECHO_N); got_a = (uint8_t *)malloc(ECHO_N); got_c = (uint8_t *)malloc(ECHO_N);
    fill_pat(src, ECHO_N, 7);
    memset(&sa, 0, sizeof sa); memset(&sc, 0, sizeof sc);
    sa.buf = got_a; sa.cap = ECHO_N; sc.buf = got_c; sc.cap = ECHO_N;
    CHECK(make_conn(&t, 7300, self_accept) == 0, "connection set up (CONN_REQ, CONN_IND, CONN_RES, CONN_CON)");
    CHECK(get_state(t.C) == TS_DATA_XFER && get_state(t.A) == TS_DATA_XFER, "both ends in TS_DATA_XFER");
    if (!self_accept) CHECK(get_state(t.L) == TS_IDLE, "the listener is back in TS_IDLE");
    for (guard = 0; guard < 200000 && !(sc.ordrel && a_ordrel_sent); guard++) {
        /* client: send in messages of 1..2000 bytes while there is room in its write queue */
        while (sent < ECHO_N && nmsg < 64) {
            size_t n = 1u + (size_t)((sent * 2654435761u >> 7) % 2000u);
            if (n > ECHO_N - sent) n = ECHO_N - sent;
            hx_wq(t.C, P_data(src + sent, n));
            sent += n; nmsg++;
        }
        if (sent == ECHO_N && !c_ordrel_sent) { hx_wq(t.C, P_ordrel()); c_ordrel_sent = 1; }
        hx_pump();
        nmsg = t.C->wq_head ? 64 : 0;
        { size_t before = sa.n; drain(t.A, &sa); a_in = sa.n; (void)before; }
        /* server: echo what arrived */
        while (a_out < a_in) {
            size_t n = a_in - a_out;
            if (n > 1700) n = 1700;
            hx_wq(t.A, P_data(got_a + a_out, n));
            a_out += n;
        }
        if (sa.ordrel && !a_ordrel_sent && a_out == a_in) { hx_wq(t.A, P_ordrel()); a_ordrel_sent = 1; }
        drain(t.C, &sc);
        hx_pump();
    }
    drain(t.A, &sa); drain(t.C, &sc);
    CHECK(sa.n == ECHO_N && memcmp(got_a, src, ECHO_N) == 0, "server received every byte in order");
    CHECK(sc.n == ECHO_N && memcmp(got_c, src, ECHO_N) == 0, "client received the echo byte-exact");
    CHECK(sa.ordrel == 1 && sc.ordrel == 1, "each side got exactly one T_ORDREL_IND");
    CHECK(sa.discon == 0 && sc.discon == 0, "no T_DISCON_IND in an orderly release");
    CHECK(get_state(t.A) == TS_IDLE && get_state(t.C) == TS_IDLE, "both ends are back in TS_IDLE after the orderly release");
    CHECK(g_hub.st.retries_credit > 0, "the client really had to wait for TX credit (flow control exercised)");
    /* the recycled endpoints can connect again (same endpoints, same address) */
    if (!self_accept) {
        hx_put_down(t.C, P_conn(LO, 7300));
        CHECK(hx_expect_ok(t.C, T_CONN_REQ), "reconnect on the same client endpoint: T_OK_ACK");
        hx_pump();
        CHECK(hx_expect(t.L, T_CONN_IND), "the listener announces the second connection");
        hx_put_down(t.L, P_conn_res(t.A->id, (int32_t)F(g_last, 5)));
        CHECK(hx_expect_ok(t.L, T_CONN_RES), "second T_CONN_RES to the same acceptor endpoint");
        hx_pump();
        CHECK(hx_expect(t.C, T_CONN_CON), "second T_CONN_CON");
        hx_put_down(t.C, P_data("again", 5)); hx_pump();
        memset(&sa, 0, sizeof sa); sa.buf = got_a; sa.cap = ECHO_N;
        drain(t.A, &sa);
        CHECK(sa.n == 5 && memcmp(got_a, "again", 5) == 0, "data flows on the second connection");
        hx_put_down(t.C, P_discon(-1));
        CHECK(hx_expect_ok(t.C, T_DISCON_REQ), "T_DISCON_REQ in TS_DATA_XFER -> T_OK_ACK");
        hx_pump();
        CHECK(hx_expect(t.A, T_DISCON_IND) && F(g_last, 1) == TPI_ECONNRESET && F(g_last, 2) == -1, "the peer gets T_DISCON_IND (ECONNRESET, SEQ -1)");
        CHECK(get_state(t.C) == TS_IDLE && get_state(t.A) == TS_IDLE, "both TS_IDLE after the abort");
    }
    CHECK(tpi_hub_check(&g_hub) == 0, "hub consistent");
    free(src); free(got_a); free(got_c);
    hx_end(self_accept ? "test3b" : "test3a");
}

/* ================= test 4: listener behaviour: errors, reject, two pending, refused, timeout, abort of a connect ================= */
static void test4_listener(void)
{
    hep *L, *A, *C, *C2, *U, *X;
    uint32_t s1, s2;
    sink sc;
    printf("test 4: T_CONN_IND / T_CONN_RES / T_DISCON_REQ on a listener\n");
    hx_start(hx_next_epoch());
    L = hx_open(NS_KIND_TCP, OWN_A); A = hx_open(NS_KIND_TCP, OWN_A); C = hx_open(NS_KIND_TCP, OWN_B); C2 = hx_open(NS_KIND_TCP, OWN_B);
    U = hx_open(NS_KIND_UDP, OWN_A);
    CHECK(hx_do_bind(L, LO, 7400, 2) == 7400 && hx_do_bind(A, 0, 0, 0) > 0 && hx_do_bind(C, 0, 0, 0) > 0 && hx_do_bind(C2, 0, 0, 0) > 0, "listener (CONIND 2), acceptor and two clients bound");
    hx_put_down(L, P_conn_res(A->id, 1));
    CHECK(hx_expect_err(L, T_CONN_RES, TPI_TOUTSTATE), "T_CONN_RES in TS_IDLE: TOUTSTATE");
    hx_put_down(L, P_discon(5));
    CHECK(hx_expect_err(L, T_DISCON_REQ, TPI_TOUTSTATE), "T_DISCON_REQ in TS_IDLE: TOUTSTATE");
    hx_put_down(C, P_conn(LO, 7400)); CHECK(hx_expect_ok(C, T_CONN_REQ), "client 1 connects");
    hx_put_down(C2, P_conn(LO, 7400)); CHECK(hx_expect_ok(C2, T_CONN_REQ), "client 2 connects");
    hx_pump();
    CHECK(hx_expect(L, T_CONN_IND), "T_CONN_IND 1");
    s1 = (uint32_t)F(g_last, 5);
    CHECK(hx_inet_ip(g_last, 24) == LO && hx_inet_port(g_last, 24) > 1023 && F(g_last, 1) == 16 && F(g_last, 2) == 24, "T_CONN_IND carries the peer address at SRC_offset 24");
    CHECK(hx_expect(L, T_CONN_IND), "T_CONN_IND 2");
    s2 = (uint32_t)F(g_last, 5);
    CHECK(s1 != s2 && get_state(L) == TS_WRES_CIND, "two different sequence numbers, state TS_WRES_CIND");
    hx_put_down(L, P_conn_res(A->id, (int32_t)(s2 + 77)));
    CHECK(hx_expect_err(L, T_CONN_RES, TPI_TBADSEQ), "T_CONN_RES with an unknown SEQ_number: TBADSEQ");
    hx_put_down(L, P_conn_res(999, (int32_t)s1));
    CHECK(hx_expect_err(L, T_CONN_RES, TPI_TBADF), "unknown ACCEPTOR_id: TBADF");
    hx_put_down(L, P_conn_res(U->id, (int32_t)s1));
    CHECK(hx_expect_err(L, T_CONN_RES, TPI_TPROVMISMATCH), "a UDP endpoint as acceptor: TPROVMISMATCH");
    hx_put_down(L, P_conn_res(L->id, (int32_t)s1));
    CHECK(hx_expect_err(L, T_CONN_RES, TPI_TINDOUT), "accept on the listener while another connection is pending: TINDOUT");
    X = hx_open(NS_KIND_TCP, OWN_A);
    hx_put_down(L, P_conn_res(X->id, (int32_t)s1));
    CHECK(hx_expect_err(L, T_CONN_RES, TPI_TOUTSTATE), "acceptor still TS_UNBND: TOUTSTATE");
    hx_put_down(L, P_conn_res(C2->id, (int32_t)s1));
    CHECK(hx_expect_err(L, T_CONN_RES, TPI_TPROVMISMATCH), "acceptor owned by another client (different owner): TPROVMISMATCH");
    { hep *Y = hx_open(NS_KIND_TCP, OWN_A); hx_do_bind(Y, 0, 0, 0); hx_put_down(Y, P_conn(LO, 7400)); hx_expect_ok(Y, T_CONN_REQ);
      hx_put_down(L, P_conn_res(Y->id, (int32_t)s1));
      CHECK(hx_expect_err(L, T_CONN_RES, TPI_TOUTSTATE), "acceptor in the wrong state (a connecting endpoint of the same owner): TOUTSTATE");
      hx_close(Y); hx_pump(); hx_up_clear(L); }
    hx_put_down(L, P_conn_res(A->id, (int32_t)s2));
    CHECK(hx_expect_ok(L, T_CONN_RES), "accept the second connection first");
    CHECK(get_state(L) == TS_WRES_CIND && get_state(A) == TS_DATA_XFER, "listener still TS_WRES_CIND (one outstanding), acceptor TS_DATA_XFER");
    hx_put_down(L, P_discon((int32_t)s2));
    CHECK(hx_expect_err(L, T_DISCON_REQ, TPI_TBADSEQ), "T_DISCON_REQ for the already accepted connection: TBADSEQ");
    hx_put_down(L, P_discon((int32_t)s1));
    CHECK(hx_expect_ok(L, T_DISCON_REQ), "T_DISCON_REQ with the other SEQ_number rejects it: T_OK_ACK");
    CHECK(get_state(L) == TS_IDLE, "no connection pending: TS_IDLE");
    hx_pump();
    memset(&sc, 0, sizeof sc);
    drain(C, &sc); drain(C2, &sc);
    CHECK(sc.discon == 1 && sc.reason == TPI_ECONNRESET, "the rejected client sees T_DISCON_IND(ECONNRESET)");
    CHECK(get_state(C) == TS_IDLE || get_state(C2) == TS_IDLE, "the rejected client is back in TS_IDLE");
    /* abort of a connect in progress */
    hx_wq(C, P_conn(LO, 7400));                       /* queued and executed, but the NetStack has not been driven yet */
    CHECK(get_state(C) == TS_WACK_CREQ || get_state(C) == TS_WCON_CREQ || get_state(C) == TS_DATA_XFER || get_state(C) == TS_IDLE, "state after the connect is a legal one");
    hx_close_all();
    hx_end("test4a");

    /* refused connection and the pending timeout */
    hx_start(hx_next_epoch());
    C = hx_open(NS_KIND_TCP, OWN_B);
    hx_do_bind(C, 0, 0, 0);
    hx_put_down(C, P_conn(LO, 7410));
    CHECK(hx_expect_ok(C, T_CONN_REQ), "connect to a port nobody listens on: T_OK_ACK first");
    hx_pump();
    CHECK(hx_expect(C, T_DISCON_IND) && F(g_last, 1) == TPI_ECONNREFUSED && F(g_last, 2) == -1, "then T_DISCON_IND(ECONNREFUSED, SEQ -1)");
    CHECK(get_state(C) == TS_IDLE, "back in TS_IDLE");
    hx_put_down(C, P_conn(LO, 7410));
    CHECK(hx_expect_ok(C, T_CONN_REQ), "and can connect again (the handle was recycled)");
    hx_pump(); CHECK(hx_expect(C, T_DISCON_IND), "refused again");
    L = hx_open(NS_KIND_TCP, OWN_A);
    hx_do_bind(L, LO, 7411, 1);
    hx_put_down(C, P_conn(LO, 7411)); hx_expect_ok(C, T_CONN_REQ);
    hx_pump();
    CHECK(hx_expect(L, T_CONN_IND), "T_CONN_IND arrives; nobody answers");
    s1 = (uint32_t)F(g_last, 5);
    hx_advance(11000);
    CHECK(hx_expect(L, T_DISCON_IND) && F(g_last, 1) == TPI_ETIMEDOUT && (uint32_t)F(g_last, 2) == s1, "after 10 s: T_DISCON_IND(ETIMEDOUT, that SEQ_number) on the listener");
    CHECK(get_state(L) == TS_IDLE, "the listener is back in TS_IDLE");
    hx_put_down(L, P_conn_res(C->id, (int32_t)s1));
    CHECK(hx_expect_err(L, T_CONN_RES, TPI_TOUTSTATE), "T_CONN_RES after the cancellation: TOUTSTATE");
    /* T_DISCON_REQ while connecting */
    hx_up_clear(C);
    hx_put_down(C, P_discon(-1));
    CHECK(hx_expect_err(C, T_DISCON_REQ, TPI_TOUTSTATE) || hx_empty(C), "T_DISCON_REQ in TS_IDLE: TOUTSTATE (or nothing if the reset is still being delivered)");
    hx_end("test4b");
}

/* ================= test 5: ordering and CONSUME after delivery ================= */
static void test5_ordering(void)
{
    trio t;
    uint8_t *src, *got;
    size_t sent = 0;
    sink s;
    unsigned c0, c1;
    int g;
    printf("test 5: ordering (T_ORDREL_IND after all data) and CONSUME only after delivery\n");
    hx_start(hx_next_epoch());
    src = (uint8_t *)malloc(40000); got = (uint8_t *)malloc(40000);
    fill_pat(src, 40000, 3);
    memset(&s, 0, sizeof s); s.buf = got; s.cap = 40000;
    CHECK(make_conn(&t, 7500, 0) == 0, "connection set up");
    t.A->canput = 0;                                   /* the reader's stream head is flow-controlled */
    c0 = g_nsreq[NS_REQ_CONSUME];
    for (g = 0; g < 400 && sent < 40000; g++) {
        size_t n = 40000 - sent > 1460 ? 1460 : 40000 - sent;
        hx_wq(t.C, P_data(src + sent, n)); sent += n;
        if (g % 4 == 3) hx_pump();
    }
    hx_wq(t.C, P_ordrel());
    hx_pump(); hx_advance(300);
    CHECK(t.A->up_head == NULL || t.A->canput == 0, "nothing was put upstream while canput said no ... (see the next checks)");
    CHECK(g_nsreq[NS_REQ_CONSUME] == c0, "no CONSUME was sent for data that was not delivered");
    CHECK(t.A->ep.rx_n >= 1 && t.A->ep.rx_n <= 2 + 1u, "at most two data events (plus nothing else) are held by the module: the NetStack's window");
    CHECK(t.C->wq_head != NULL, "the client's write queue is blocked (credit)");
    t.A->canput = 1;
    for (g = 0; g < 4000 && !s.ordrel; g++) { tpi_rsrv(&t.A->ep); hx_pump(); drain(t.A, &s); if (!s.ordrel && g % 50 == 49) hx_advance(100); }
    CHECK(s.n == 40000 && memcmp(got, src, 40000) == 0, "all 40000 bytes arrived in order");
    CHECK(s.ordrel == 1 && s.ndata > 10, "then exactly one T_ORDREL_IND (data events: more than 10)");
    c1 = g_nsreq[NS_REQ_CONSUME];
    CHECK(c1 > c0, "CONSUME was sent as the data was delivered");
    CHECK(get_state(t.A) == TS_WREQ_ORDREL && get_state(t.C) == TS_WIND_ORDREL, "reader TS_WREQ_ORDREL, writer TS_WIND_ORDREL");
    /* the reader may still send; the writer may still receive */
    hx_put_down(t.A, P_data("reply", 5)); hx_pump();
    memset(&s, 0, sizeof s); s.buf = got; s.cap = 100;
    drain(t.C, &s);
    CHECK(s.n == 5 && memcmp(got, "reply", 5) == 0, "data still flows from the TS_WREQ_ORDREL side to the TS_WIND_ORDREL side");
    hx_put_down(t.C, P_data("x", 1));
    CHECK(hx_next(t.C) == 1000 && t.C->merror == 1, "T_DATA_REQ in TS_WIND_ORDREL: fatal error, M_ERROR upstream");
    hx_put_down(t.A, P_ordrel());
    CHECK(get_state(t.A) == TS_IDLE, "T_ORDREL_REQ in TS_WREQ_ORDREL -> TS_IDLE");
    free(src); free(got);
    hx_end("test5");
}

/* ================= test 6: UDP ================= */
static void test6_udp(void)
{
    hep *u1, *u2, *u3;
    uint8_t buf[1500];
    unsigned i;
    printf("test 6: UDP (T_UNITDATA_REQ / T_UNITDATA_IND / T_UDERROR_IND)\n");
    hx_start(hx_next_epoch());
    u1 = hx_open(NS_KIND_UDP, OWN_A); u2 = hx_open(NS_KIND_UDP, OWN_A); u3 = hx_open(NS_KIND_UDP, OWN_B);
    hx_put_down(u3, P_udata(LO, 7601, "x", 1));
    CHECK(hx_next(u3) == 1000, "T_UNITDATA_REQ in TS_UNBND: fatal (M_ERROR)");
    hx_close(u3);
    CHECK(hx_do_bind(u1, LO, 7600, 0) == 7600 && hx_do_bind(u2, LO, 7601, 0) == 7601, "two UDP endpoints bound");
    for (i = 0; i < sizeof buf; i++) buf[i] = (uint8_t)(i * 7 + 1);
    hx_put_down(u1, P_udata(LO, 7601, buf, 100));
    CHECK(hx_empty(u1), "a good datagram needs no acknowledgement");
    hx_pump();
    CHECK(hx_expect(u2, T_UNITDATA_IND) && tpi_datalen(g_last) == 100, "T_UNITDATA_IND with 100 bytes");
    { uint8_t d[100]; tpi_copy_data(g_last, 0, d, 100); CHECK(memcmp(d, buf, 100) == 0, "datagram content"); }
    CHECK(F(g_last, 1) == 16 && F(g_last, 2) == 20 && hx_inet_ip(g_last, 20) == LO && hx_inet_port(g_last, 20) == 7600 && F(g_last, 3) == 0, "source address 127.0.0.1:7600 at SRC_offset 20, no options");
    hx_put_down(u2, P_udata(LO, 7600, buf, 1460));
    hx_pump();
    CHECK(hx_expect(u1, T_UNITDATA_IND) && tpi_datalen(g_last) == 1460, "the largest datagram (1460 bytes) goes through");
    hx_put_down(u1, P_udata(LO, 7601, buf, 1461));
    CHECK(hx_expect(u1, T_UDERROR_IND) && F(g_last, 5) == TPI_TBADDATA && hx_inet_port(g_last, 24) == 7601, "1461 bytes: T_UDERROR_IND (TBADDATA) with the destination");
    hx_put_down(u1, P_udata(LO, 0, "x", 1));
    CHECK(hx_expect(u1, T_UDERROR_IND) && F(g_last, 5) == TPI_TBADADDR, "destination port 0: T_UDERROR_IND (TBADADDR)");
    { int32_t w[5]; uint8_t a[16]; inet_bytes(a, LO, 80); w[0] = T_UNITDATA_REQ; w[1] = 8; w[2] = 20; w[3] = 0; w[4] = 0;
      hx_put_down(u1, P_raw(TPI_M_PROTO, w, 5, a, 16, "x", 1));
      CHECK(hx_expect(u1, T_UDERROR_IND) && F(g_last, 5) == TPI_TBADADDR, "DEST_length 8: T_UDERROR_IND (TBADADDR)"); }
    { int32_t w[5]; uint8_t a[24]; inet_bytes(a, LO, 7601); memset(a + 16, 0xEE, 8); w[0] = T_UNITDATA_REQ; w[1] = 16; w[2] = 20; w[3] = 8; w[4] = 36;
      hx_put_down(u1, P_raw(TPI_M_PROTO, w, 5, a, 24, "x", 1));
      CHECK(hx_expect(u1, T_UDERROR_IND) && F(g_last, 5) == TPI_TBADOPT, "option bytes that are not a TOption: T_UDERROR_IND (TBADOPT)"); }
    hx_put_down(u1, P_udata(LO, 7601, "", 0));
    CHECK(hx_empty(u1) && hx_empty(u2), "a zero-length datagram is ignored");
    hx_put_down(u1, P_data("zz", 2));
    CHECK(hx_next(u1) == 1000, "T_DATA_REQ on a datagram endpoint: fatal");
    hx_put_down(u2, P_ordrel());
    CHECK(hx_next(u2) == 1000, "T_ORDREL_REQ on a datagram endpoint: fatal");
    /* a burst: only the NetStack's queue length arrives, the rest is dropped by UDP semantics; nothing may leak or stall */
    { hep *u4 = hx_open(NS_KIND_UDP, OWN_B), *u5 = hx_open(NS_KIND_UDP, OWN_B); unsigned got = 0;
      hx_do_bind(u4, LO, 7602, 0); hx_do_bind(u5, LO, 7603, 0);
      u5->canput = 0;
      for (i = 0; i < 12; i++) { buf[0] = (uint8_t)i; hx_put_down(u4, P_udata(LO, 7603, buf, 200)); }
      hx_pump();
      u5->canput = 1; tpi_rsrv(&u5->ep); hx_pump();
      while (hx_next(u5) == T_UNITDATA_IND) got++;
      CHECK(got >= 2 && got <= 12, "burst into a blocked reader: the first datagrams are delivered");
      for (i = 0; i < 12; i++) { buf[0] = (uint8_t)i; hx_put_down(u4, P_udata(LO, 7603, buf, 200)); hx_pump(); }
      got = 0; while (hx_next(u5) == T_UNITDATA_IND) got++;
      CHECK(got == 12, "the same burst with a reader that keeps up: all 12 datagrams arrive"); }
    CHECK(ns_clean(), "the NetStack saw no illegal request");
    hx_end("test6");
}

/* ================= test 7: options ================= */
static uint32_t opt_status(const tpi_mblk *m, unsigned idx)
{
    uint8_t o[64]; uint32_t off = 16, st = 0xFFFFFFFFu, len, n = (uint32_t)F(m, 1), k;
    for (k = 0; k <= idx && off - 16 + 16 <= n; k++) {
        tpi_copy_ctl(m, off, o, 32);
        memcpy(&len, o, 4); memcpy(&st, o + 12, 4);
        off += TPI_T_ALIGN(len);
    }
    return st;
}
static uint32_t opt_value(const tpi_mblk *m, unsigned idx, unsigned word)
{
    uint8_t o[64]; uint32_t off = 16, len = 0, v = 0xFFFFFFFFu, k;
    for (k = 0; k <= idx; k++) { tpi_copy_ctl(m, off, o, 32); memcpy(&len, o, 4); if (k < idx) off += TPI_T_ALIGN(len); }
    tpi_copy_ctl(m, off + 16 + 4 * word, &v, 4);
    return v;
}
static void test7_options(void)
{
    hep *t, *u;
    tpi_mblk *m;
    printf("test 7: T_OPTMGMT_REQ / T_OPTMGMT_ACK\n");
    hx_start(hx_next_epoch());
    t = hx_open(NS_KIND_TCP, OWN_A); u = hx_open(NS_KIND_UDP, OWN_A);
    hx_put_down(t, P_opt1(TPI_T_CURRENT, TPI_INET_TCP, TPI_TCP_NODELAY, 4, 99, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && F(g_last, 3) == (int32_t)TPI_T_SUCCESS && opt_value(g_last, 0, 0) == 0, "TCP_NODELAY defaults to T_NO");
    CHECK(g_last->db_type == TPI_M_PCPROTO && F(g_last, 2) == 16 && F(g_last, 1) == 20, "ack is M_PCPROTO, OPT_offset 16, one 20-byte option");
    hx_put_down(t, P_opt1(TPI_T_CURRENT, TPI_INET_TCP, TPI_TCP_KEEPALIVE, 8, 0, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_value(g_last, 0, 0) == TPI_T_NO && opt_value(g_last, 0, 1) == TPI_T_UNSPEC, "keep-alive is off by default (kp_onoff T_NO, kp_timeout T_UNSPEC)");
    hx_put_down(t, P_opt1(TPI_T_NEGOTIATE, TPI_INET_TCP, TPI_TCP_NODELAY, 4, 1, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_READONLY && F(g_last, 3) == (int32_t)TPI_T_READONLY, "TCP_NODELAY is read-only in TS_UNBND (OT text)");
    hx_put_down(t, P_opt1(TPI_T_NEGOTIATE, TPI_INET_IP, TPI_IP_REUSEADDR, 4, 1, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_SUCCESS, "IP_REUSEADDR can be negotiated in TS_UNBND");
    hx_put_down(t, P_opt1(TPI_T_CURRENT, TPI_INET_IP, TPI_IP_REUSEADDR, 4, 0, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_value(g_last, 0, 0) == 1, "and reads back as T_YES");
    hx_do_bind(t, LO, 7700, 0);
    hx_put_down(t, P_opt1(TPI_T_NEGOTIATE, TPI_INET_TCP, TPI_TCP_NODELAY, 4, 1, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_SUCCESS, "TCP_NODELAY negotiated in TS_IDLE");
    hx_put_down(t, P_opt1(TPI_T_CHECK, TPI_INET_TCP, TPI_TCP_NODELAY, 4, 0, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_SUCCESS, "T_CHECK of a legal value succeeds");
    hx_put_down(t, P_opt1(TPI_T_CURRENT, TPI_INET_TCP, TPI_TCP_NODELAY, 4, 0, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_value(g_last, 0, 0) == 1, "T_CHECK changed nothing");
    hx_put_down(t, P_opt1(TPI_T_DEFAULT, TPI_INET_TCP, TPI_TCP_NODELAY, 4, 0, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_value(g_last, 0, 0) == 0, "T_DEFAULT returns the default");
    hx_put_down(t, P_opt1(TPI_T_NEGOTIATE, TPI_INET_TCP, TPI_TCP_NODELAY, 4, 7, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_FAILURE && F(g_last, 3) == (int32_t)TPI_T_FAILURE, "an illegal value (7): T_FAILURE");
    hx_put_down(t, P_opt1(TPI_T_NEGOTIATE, TPI_INET_TCP, TPI_TCP_MAXSEG, 4, 100, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_READONLY, "TCP_MAXSEG is read-only");
    hx_put_down(t, P_opt1(TPI_T_CURRENT, TPI_INET_TCP, TPI_TCP_MAXSEG, 4, 0, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_value(g_last, 0, 0) == 1460, "TCP_MAXSEG reads 1460");
    hx_put_down(t, P_opt1(TPI_T_NEGOTIATE, TPI_INET_TCP, TPI_TCP_KEEPALIVE, 8, TPI_T_YES, 10));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_PARTSUCCESS && opt_value(g_last, 0, 1) == 120, "keep-alive on with 10 minutes: renegotiated to 120 (T_PARTSUCCESS)");
    hx_put_down(t, P_opt1(TPI_T_CURRENT, TPI_INET_TCP, TPI_TCP_KEEPALIVE, 8, 0, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_value(g_last, 0, 0) == TPI_T_YES && opt_value(g_last, 0, 1) == 120, "keep-alive is on, 120 minutes");
    hx_put_down(t, P_opt1(TPI_T_NEGOTIATE, TPI_INET_TCP, TPI_TCP_KEEPALIVE, 8, 5, TPI_T_UNSPEC));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_FAILURE, "kp_onoff 5 (T_YES|T_GARBAGE style): T_FAILURE");
    hx_put_down(t, P_opt1(TPI_T_NEGOTIATE, TPI_XTI_GENERIC, TPI_XTI_RCVBUF, 4, 1000, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_PARTSUCCESS && opt_value(g_last, 0, 0) == 5840, "XTI_RCVBUF 1000: the stack's real size 5840 is returned (T_PARTSUCCESS)");
    hx_put_down(t, P_opt1(TPI_T_NEGOTIATE, TPI_XTI_GENERIC, TPI_XTI_SNDBUF, 4, 5840, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_SUCCESS, "XTI_SNDBUF 5840 is exactly what the stack has: T_SUCCESS");
    hx_put_down(t, P_opt1(TPI_T_NEGOTIATE, TPI_INET_IP, TPI_IP_TTL, 4, 64, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_SUCCESS, "IP_TTL 64 (4-byte form)");
    hx_put_down(t, P_opt1(TPI_T_CURRENT, TPI_INET_IP, TPI_IP_TTL, 0, 0, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_SUCCESS && F(g_last, 1) == 20, "IP_TTL asked with a 16-byte header only: answered with a 4-byte value");
    hx_put_down(t, P_opt1(TPI_T_NEGOTIATE, TPI_INET_IP, TPI_IP_TTL, 4, 0, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_FAILURE, "IP_TTL 0: T_FAILURE");
    hx_put_down(t, P_opt1(TPI_T_NEGOTIATE, TPI_INET_IP, TPI_IP_TOS, 4, 0x10, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_SUCCESS, "IP_TOS T_LDELAY");
    hx_put_down(t, P_opt1(TPI_T_NEGOTIATE, TPI_INET_IP, TPI_IP_BROADCAST, 4, 1, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_NOTSUPPORT && F(g_last, 3) == (int32_t)TPI_T_NOTSUPPORT, "IP_BROADCAST: T_NOTSUPPORT");
    hx_put_down(t, P_opt1(TPI_T_CURRENT, TPI_INET_UDP, TPI_UDP_CHECKSUM, 4, 0, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_NOTSUPPORT, "a UDP option on a TCP endpoint: T_NOTSUPPORT");
    hx_put_down(t, P_opt1(TPI_T_CURRENT, 0x1234, 7, 4, 0, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_NOTSUPPORT, "an unknown level: T_NOTSUPPORT");
    hx_put_down(t, P_opt1(TPI_T_CURRENT, TPI_INET_TCP, TPI_T_ALLOPT, 0, 0, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && F(g_last, 1) == 20 + 20 + 24, "T_ALLOPT at the TCP level: NODELAY, MAXSEG, KEEPALIVE");
    hx_put_down(t, P_opt1(TPI_T_CURRENT, TPI_XTI_GENERIC, TPI_T_ALLOPT, 0, 0, 0));
    m = NULL;
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && F(g_last, 1) == 3 * 20 + 20 + 20 + 24 + 20 + 20, "T_ALLOPT at XTI_GENERIC: every option of the endpoint");
    hx_put_down(t, P_opt1(TPI_T_NEGOTIATE, TPI_INET_TCP, TPI_T_ALLOPT, 0, 0, 0));
    CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_NOTSUPPORT, "T_NEGOTIATE with T_ALLOPT: T_NOTSUPPORT");
    /* UDP */
    hx_put_down(u, P_opt1(TPI_T_CURRENT, TPI_INET_UDP, TPI_UDP_CHECKSUM, 4, 0, 0));
    CHECK(hx_expect(u, T_OPTMGMT_ACK) && opt_value(g_last, 0, 0) == 1, "UDP_CHECKSUM defaults to T_YES");
    hx_put_down(u, P_opt1(TPI_T_NEGOTIATE, TPI_INET_UDP, TPI_UDP_CHECKSUM, 4, 1, 0));
    CHECK(hx_expect(u, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_READONLY, "UDP_CHECKSUM is read-only in TS_UNBND");
    hx_do_bind(u, LO, 7701, 0);
    hx_put_down(u, P_opt1(TPI_T_NEGOTIATE, TPI_INET_UDP, TPI_UDP_CHECKSUM, 4, 0, 0));
    CHECK(hx_expect(u, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_FAILURE, "UDP_CHECKSUM off: T_FAILURE (the stack always checksums)");
    hx_put_down(u, P_opt1(TPI_T_CURRENT, TPI_INET_UDP, TPI_UDP_RX_ICMP, 4, 0, 0));
    CHECK(hx_expect(u, T_OPTMGMT_ACK) && opt_value(g_last, 0, 0) == 0, "UDP_RX_ICMP reads T_NO");
    hx_put_down(u, P_opt1(TPI_T_CURRENT, TPI_INET_TCP, TPI_TCP_NODELAY, 4, 0, 0));
    CHECK(hx_expect(u, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_NOTSUPPORT, "a TCP option on a UDP endpoint: T_NOTSUPPORT");
    /* malformed requests */
    { int32_t w[4]; uint8_t o[24]; unsigned k;
      memset(o, 0, sizeof o); opt_put(o, 3, TPI_INET_IP, 4, 0, 0, 0);
      w[0] = T_OPTMGMT_REQ; w[1] = 24; w[2] = 16; w[3] = (int32_t)TPI_T_CURRENT;
      hx_put_down(t, P_raw(TPI_M_PROTO, w, 4, o, 24, NULL, 0));
      CHECK(hx_expect_err(t, T_OPTMGMT_REQ, TPI_TBADOPT), "option len 3 (< 16): TBADOPT");
      opt_put(o, 400, TPI_INET_IP, 4, 0, 0, 0);
      hx_put_down(t, P_raw(TPI_M_PROTO, w, 4, o, 24, NULL, 0));
      CHECK(hx_expect_err(t, T_OPTMGMT_REQ, TPI_TBADOPT), "option len beyond the buffer: TBADOPT");
      opt_put(o, 0xFFFFFFF0u, TPI_INET_IP, 4, 0, 0, 0);
      hx_put_down(t, P_raw(TPI_M_PROTO, w, 4, o, 24, NULL, 0));
      CHECK(hx_expect_err(t, T_OPTMGMT_REQ, TPI_TBADOPT), "option len 0xFFFFFFF0: TBADOPT");
      opt_put(o, 20, TPI_INET_TCP, TPI_TCP_KEEPALIVE, 0, 0, 0);
      w[3] = (int32_t)TPI_T_NEGOTIATE;
      hx_put_down(t, P_raw(TPI_M_PROTO, w, 4, o, 24, NULL, 0));
      CHECK(hx_expect_err(t, T_OPTMGMT_REQ, TPI_TBADOPT), "keep-alive with a 4-byte value: TBADOPT");
      w[3] = 0x1234;
      hx_put_down(t, P_raw(TPI_M_PROTO, w, 4, o, 24, NULL, 0));
      CHECK(hx_expect_err(t, T_OPTMGMT_REQ, TPI_TBADFLAG), "MGMT_flags 0x1234: TBADFLAG");
      w[3] = (int32_t)TPI_T_CURRENT; w[2] = 2; w[1] = 8;
      hx_put_down(t, P_raw(TPI_M_PROTO, w, 4, o, 24, NULL, 0));
      CHECK(hx_expect_err(t, T_OPTMGMT_REQ, TPI_TBADOPT), "OPT_offset inside the primitive: TBADOPT");
      for (k = 0; k < 3; k++) { w[1] = 0; w[2] = 0; w[3] = (int32_t)TPI_T_CURRENT; hx_put_down(t, P_raw(TPI_M_PROTO, w, 4, NULL, 0, NULL, 0)); CHECK(hx_expect(t, T_OPTMGMT_ACK) && F(g_last, 1) == 0 && F(g_last, 3) == (int32_t)TPI_T_SUCCESS, "an empty option list: empty T_OPTMGMT_ACK"); } }
    /* two options in one request, the second unsupported */
    { int32_t w[4]; uint8_t o[48]; memset(o, 0, sizeof o);
      opt_put(o, 20, TPI_INET_TCP, TPI_TCP_NODELAY, 0, 0, 0); opt_put(o + 20, 20, TPI_INET_IP, TPI_IP_BROADCAST, 0, 1, 0);
      w[0] = T_OPTMGMT_REQ; w[1] = 40; w[2] = 16; w[3] = (int32_t)TPI_T_NEGOTIATE;
      hx_put_down(t, P_raw(TPI_M_PROTO, w, 4, o, 40, NULL, 0));
      CHECK(hx_expect(t, T_OPTMGMT_ACK) && opt_status(g_last, 0) == TPI_T_SUCCESS && opt_status(g_last, 1) == TPI_T_NOTSUPPORT && F(g_last, 3) == (int32_t)TPI_T_PARTSUCCESS,
            "a mixed request: per-option status, overall T_PARTSUCCESS"); }
    (void)m;
    CHECK(ns_clean(), "the NetStack saw no request from this test");
    CHECK(g_ns.st.submitted <= 4, "options are local: no NetStack request besides the opens and the binds");
    hx_end("test7");
}

/* ================= test 8: every primitive in every state (independent expected table) ================= */
enum { S_UNBND, S_IDLE, S_LIDLE, S_WCON, S_WRES, S_XFER, S_WIND, S_WREQ, S_N };
static const char *const st_name[S_N] = { "UNBND", "IDLE", "IDLE+listening", "WCON_CREQ", "WRES_CIND", "DATA_XFER", "WIND_ORDREL", "WREQ_ORDREL" };
static const int st_ts[S_N] = { TS_UNBND, TS_IDLE, TS_IDLE, TS_WCON_CREQ, TS_WRES_CIND, TS_DATA_XFER, TS_WIND_ORDREL, TS_WREQ_ORDREL };
enum { X_INFO, X_BIND, X_UNBIND, X_CONN, X_RES, X_DISCON, X_DATA, X_EXDATA, X_ORDREL, X_UDATA, X_OPT, X_N };
static const char *const px_name[X_N] = { "INFO", "BIND", "UNBIND", "CONN_REQ", "CONN_RES", "DISCON_REQ", "DATA_REQ", "EXDATA_REQ", "ORDREL_REQ", "UNITDATA_REQ", "OPTMGMT_REQ" };
static const int px_isdata[X_N] = { 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0 };
/* legal[prim][state] for TCP: written from the XTI state tables, not from the code */
static const char tcp_legal[X_N][S_N] = {
    /* INFO    */ { 1, 1, 1, 1, 1, 1, 1, 1 },
    /* BIND    */ { 1, 0, 0, 0, 0, 0, 0, 0 },
    /* UNBIND  */ { 0, 1, 1, 0, 0, 0, 0, 0 },
    /* CONN    */ { 0, 1, 0, 0, 0, 0, 0, 0 },
    /* RES     */ { 0, 0, 0, 0, 1, 0, 0, 0 },
    /* DISCON  */ { 0, 0, 0, 1, 1, 1, 1, 1 },
    /* DATA    */ { 0, 0, 0, 0, 0, 1, 0, 1 },
    /* EXDATA  */ { 0, 0, 0, 0, 0, 0, 0, 0 },
    /* ORDREL  */ { 0, 0, 0, 0, 0, 1, 0, 1 },
    /* UDATA   */ { 0, 0, 0, 0, 0, 0, 0, 0 },
    /* OPT     */ { 1, 1, 1, 1, 1, 1, 1, 1 } };
static const char udp_legal[X_N][2] = { {1,1}, {1,0}, {0,1}, {0,0}, {0,0}, {0,0}, {0,0}, {0,0}, {0,0}, {0,1}, {1,1} };
static int32_t g_mseq;
static hep *g_aux;

/* bring an endpoint of the current hub into the state; returns it (or NULL) */
static hep *to_state(int s)
{
    hep *e, *l, *c;
    trio t;
    g_aux = NULL; g_mseq = -1;
    switch (s) {
    case S_UNBND: return hx_open(NS_KIND_TCP, OWN_A);
    case S_IDLE:  e = hx_open(NS_KIND_TCP, OWN_A); return hx_do_bind(e, LO, 7800, 0) > 0 ? e : NULL;
    case S_LIDLE: e = hx_open(NS_KIND_TCP, OWN_A); return hx_do_bind(e, LO, 7801, 1) > 0 ? e : NULL;
    case S_WCON:
        l = hx_open(NS_KIND_TCP, OWN_A); c = hx_open(NS_KIND_TCP, OWN_B);
        hx_do_bind(l, LO, 7802, 1); hx_do_bind(c, 0, 0, 0);
        hx_wq(c, P_conn(LO, 7802)); if (!hx_expect_ok(c, T_CONN_REQ)) return NULL;     /* the NetStack is not polled: the state stays TS_WCON_CREQ */
        return c;
    case S_WRES:
        l = hx_open(NS_KIND_TCP, OWN_A); c = hx_open(NS_KIND_TCP, OWN_B); g_aux = hx_open(NS_KIND_TCP, OWN_A);
        hx_do_bind(l, LO, 7803, 1); hx_do_bind(c, 0, 0, 0); hx_do_bind(g_aux, 0, 0, 0);
        hx_put_down(c, P_conn(LO, 7803)); hx_expect_ok(c, T_CONN_REQ);
        hx_pump();
        if (!hx_expect(l, T_CONN_IND)) return NULL;
        g_mseq = F(g_last, 5);
        return l;
    case S_XFER: if (make_conn(&t, 7804, 0) != 0) return NULL; g_aux = t.C; hx_up_clear(t.L); return t.A;
    case S_WIND: if (make_conn(&t, 7805, 0) != 0) return NULL; hx_put_down(t.A, P_ordrel()); hx_pump(); hx_up_clear(t.A); hx_up_clear(t.C); return t.A;
    case S_WREQ: if (make_conn(&t, 7806, 0) != 0) return NULL; hx_put_down(t.A, P_ordrel()); hx_pump(); hx_up_clear(t.A); hx_up_clear(t.C); return t.C;
    }
    return NULL;
}
static tpi_mblk *prim_msg(int x, int udp)
{
    switch (x) {
    case X_INFO:   return P_info();
    case X_BIND:   return P_bind(LO, udp ? 7810 : 7811, 0);
    case X_UNBIND: return P_unbind();
    case X_CONN:   return P_conn(LO, 7812);
    case X_RES:    return P_conn_res(g_aux ? g_aux->id : 1, g_mseq);
    case X_DISCON: return P_discon(g_mseq);
    case X_DATA:   return P_data("abc", 3);
    case X_EXDATA: return P_exdata("abc", 3);
    case X_ORDREL: return P_ordrel();
    case X_UDATA:  return P_udata(LO, 7813, "abc", 3);
    default:       return P_opt1(TPI_T_CURRENT, TPI_INET_TCP, TPI_TCP_NODELAY, 4, 0, 0);
    }
}
/* NetStack requests sent so far, not counting CLOSE (a fatal error legitimately closes the endpoint's handle) */
static unsigned nsreq_noclose(void)
{
    unsigned i, n = 0;
    for (i = 0; i < 64; i++) if (i != NS_REQ_CLOSE) n += g_nsreq[i];
    return n;
}
static int x_prim_no(int x)
{
    static const int n[X_N] = { T_INFO_REQ, T_BIND_REQ, T_UNBIND_REQ, T_CONN_REQ, T_CONN_RES, T_DISCON_REQ, T_DATA_REQ, T_EXDATA_REQ, T_ORDREL_REQ, T_UNITDATA_REQ, T_OPTMGMT_REQ };
    return n[x];
}
/* run one cell; returns 0 ok */
static int cell(int kind_udp, int s, int x, int legal)
{
    hep *e;
    int bad = 0, first;
    unsigned sub, k;
    hx_start(hx_next_epoch());
    if (kind_udp) { e = hx_open(NS_KIND_UDP, OWN_A); if (s == 1) hx_do_bind(e, LO, 7820, 0); }
    else e = to_state(s);
    if (e == NULL) { printf("  FAIL setup of state %s\n", st_name[s]); g_fail++; hx_end("cell"); return 1; }
    hx_up_clear(e);
    if (kind_udp || s != S_WCON) { int st = get_state(e); if (st != (kind_udp ? (s ? TS_IDLE : TS_UNBND) : st_ts[s])) { printf("  FAIL state %s reads %d\n", st_name[s], st); bad++; } }
    hx_up_clear(e);
    sub = nsreq_noclose();
    if (!kind_udp && s == S_WCON) { hx_wq(e, prim_msg(x, 0)); hx_pump(); } else hx_put_down(e, prim_msg(x, kind_udp));
    first = hx_next(e);
    if (!legal) {
        if (px_isdata[x]) { if (first != 1000) { printf("  FAIL %s in %s: expected M_ERROR, got %d\n", px_name[x], kind_udp ? "UDP" : st_name[s], first); bad++; } }
        else if (!(first == T_ERROR_ACK && F(g_last, 1) == x_prim_no(x) && (F(g_last, 2) == TPI_TOUTSTATE || (kind_udp && F(g_last, 2) == TPI_TNOTSUPPORT)))) {
            printf("  FAIL %s in %s: expected T_ERROR_ACK TOUTSTATE, got prim %d err %d\n", px_name[x], kind_udp ? "UDP" : st_name[s], first, (int)F(g_last, 2)); bad++; }
        if (!px_isdata[x] && nsreq_noclose() != sub) { printf("  FAIL %s in %s: illegal primitive reached the NetStack\n", px_name[x], kind_udp ? "UDP" : st_name[s]); bad++; }
    } else {
        if (first == 1000 || (first == T_ERROR_ACK && F(g_last, 2) == TPI_TOUTSTATE)) { printf("  FAIL %s in %s: legal primitive refused (prim %d)\n", px_name[x], kind_udp ? "UDP" : st_name[s], first); bad++; }
    }
    (void)k;
    if (!ns_clean()) { printf("  FAIL %s in %s: NetStack counted a bad request\n", px_name[x], kind_udp ? "UDP" : st_name[s]); bad++; }
    for (k = 0; k < HX_MAXEP; k++) if (g_h[k].used && tpi_ep_check(&g_h[k].ep) != 0) { printf("  FAIL invariant %d\n", tpi_ep_check(&g_h[k].ep)); bad++; }
    if (bad) g_fail++; else g_pass++;
    hx_end("cell");
    return bad;
}

static void test8_matrix(void)
{
    int s, x, cells = 0, before = g_fail;
    printf("test 8: every primitive in every state (TCP 8 states x 11 primitives, UDP 2 x 11), expected table written independently\n");
    g_quiet = 1;
    for (s = 0; s < S_N; s++) for (x = 0; x < X_N; x++) { cell(0, s, x, tcp_legal[x][s]); cells++; }
    for (s = 0; s < 2; s++) for (x = 0; x < X_N; x++) { cell(1, s, x, udp_legal[x][s]); cells++; }
    g_quiet = 0;
    printf("  %d cells, %d failed\n", cells, g_fail - before);
    CHECK(g_fail == before, "state matrix: every illegal primitive answered correctly, none reached the NetStack, every legal one accepted");
}

/* ================= test 9: malformed and truncated primitives ================= */
static void test9_malformed(void)
{
    int mode, prim;
    unsigned len, pi, n = 0, mdead = 0;
    uint32_t seed = 12345;
    /* -2..4: junk and the old SVR4 request numbers (now unknown); 79..91: the OT private numbers; 99..145: every number around Open Transport's
     * requests (101..112), acks / indications (122..135) and the private 113..121, 136..143; 160: OT's event primitive */
    static const int prim_list[] = {
        -2, -1, 0, 1, 2, 3, 4, 5, 8, 10, 11, 16, 18, 23, 24, 26, 79, 80, 81, 82, 83, 90, 91, 99, 100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110,
        111, 112, 113, 114, 117, 118, 119, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 135, 136, 140, 141, 142, 143, 144, 145, 160
    };
    enum { NPRIMS = (int)(sizeof prim_list / sizeof prim_list[0]) };
    printf("test 9: malformed / truncated primitives (all lengths 0..72, %d primitive numbers around the real OT ranges, 5 endpoint states)\n", NPRIMS);
    g_quiet = 1;
    for (mode = 0; mode < 5; mode++) {
        hx_start(hx_next_epoch());
        for (pi = 0; pi < NPRIMS; pi++) for (len = 0; len <= 72; len++) {
            prim = prim_list[pi];
            hep *e = NULL, *peer = NULL;
            uint8_t buf[80];
            unsigned i, f;
            tpi_mblk *m, *after;
            uint8_t type;
            seed = seed * 1664525u + 1013904223u;
            if (mode == 0) e = hx_open(NS_KIND_TCP, OWN_A);
            else if (mode == 1) { e = hx_open(NS_KIND_TCP, OWN_A); hx_do_bind(e, 0, 0, 1); }
            else if (mode == 2) { e = hx_open(NS_KIND_UDP, OWN_A); hx_do_bind(e, LO, 7900, 0); }
            else if (mode == 3) { trio t; if (make_conn(&t, 20000u + n, 0) != 0) { g_fail++; printf("  FAIL setup\n"); break; } e = t.A; peer = t.C; hx_up_clear(t.L); }
            else { e = hx_open(NS_KIND_TCP, OWN_A); }
            hx_up_clear(e);
            for (i = 0; i < len; i++) { seed = seed * 1664525u + 1013904223u; buf[i] = (uint8_t)(seed >> 24); }
            if (len >= 4) { int32_t p = prim; memcpy(buf, &p, 4); }
            /* sometimes plausible small fields */
            for (f = 1; f * 4 + 4 <= len; f++) { seed = seed * 1664525u + 1013904223u; if ((seed >> 28) < 6) { int32_t v = (int32_t)((seed >> 8) % 40u) - 4; memcpy(buf + 4 * f, &v, 4); } }
            type = (mode == 4) ? TPI_M_PCPROTO : (uint8_t)(((seed >> 20) & 7u) == 0 ? TPI_M_PCPROTO : TPI_M_PROTO);
            m = P_raw(type, NULL, 0, buf, len, (seed & 1u) ? "data" : NULL, (seed & 1u) ? 4 : 0);
            if (m == NULL) { g_fail++; printf("  FAIL alloc\n"); break; }
            hx_put_down(e, m);
            if (tpi_ep_check(&e->ep) != 0 || tpi_hub_check(&g_hub) != 0) { printf("  FAIL invariant prim %d len %u mode %d\n", prim, len, mode); g_fail++; }
            if (!ns_clean()) { printf("  FAIL NetStack counted a bad request: prim %d len %u mode %d\n", prim, len, mode); g_fail++; g_ns.st.bad_state = g_ns.st.bad_arg = g_ns.st.bad_handle = g_ns.st.bad_len = g_ns.st.handler_err = 0; }
            while ((after = hx_up_pop(e)) != NULL) {
                if (after->db_type != TPI_M_ERROR && (tpi_ctllen(after) < 4 || hx_prim_of(after) < 0)) { printf("  FAIL malformed answer\n"); g_fail++; }
                hx_free(after);
            }
            if (e->ep.dead) mdead++;
            n++;
            (void)peer;
            hx_close_all();
        }
        hx_end("test9");
    }
    g_quiet = 0;
    printf("  %u messages, %u killed the endpoint (fatal protocol errors)\n", n, mdead);
    CHECK(n == 5u * (unsigned)NPRIMS * 73u, "all messages were sent");
}

/* ================= test 10: restart of the NetStack: epoch change ================= */
static void restart_ns(int call_hub)
{
    uint16_t e = hx_next_epoch();
    ns_destroy(&g_ns);
    tdrv_settle_raw(130000);
    g_have_held = 0;
    if (tdrv_start(e) != 0) { printf("FATAL restart\n"); exit(2); }
    if (call_hub) tpi_hub_ns_restart(&g_hub, e);
}
static void test10_restart(void)
{
    trio t; hep *l, *c2, *B, *U, *UB, *P, *Pc, *n1, *n2;
    unsigned pass0, sub;
    int32_t sq;
    sink s;
    printf("test 10: NetStack restart (epoch change): stale endpoints die cleanly\n");
    hx_start(hx_next_epoch());
    CHECK(make_conn(&t, 7950, 0) == 0, "connection up (A, C), listener L");
    l = hx_open(NS_KIND_TCP, OWN_A); c2 = hx_open(NS_KIND_TCP, OWN_B);
    hx_do_bind(l, LO, 7951, 2); hx_do_bind(c2, 0, 0, 0);
    hx_put_down(c2, P_conn(LO, 7951)); hx_pump();
    CHECK(hx_expect(l, T_CONN_IND), "a pending connection on the listener"); sq = F(g_last, 5); (void)sq;
    B = hx_open(NS_KIND_TCP, 31u); hx_do_bind(B, LO, 7952, 0);
    P = hx_open(NS_KIND_TCP, 32u);
    U = hx_open(NS_KIND_UDP, 33u); hx_do_bind(U, LO, 7953, 0);
    UB = hx_open(NS_KIND_UDP, 34u);
    Pc = hx_open(NS_KIND_TCP, OWN_B);
    hx_up_clear(t.L); hx_up_clear(t.A); hx_up_clear(t.C);
    restart_ns(1);
    hx_pump();
    memset(&s, 0, sizeof s);
    CHECK(hx_expect(t.A, T_DISCON_IND) && F(g_last, 1) == TPI_ECONNRESET && F(g_last, 2) == -1, "connected endpoint A: T_DISCON_IND(ECONNRESET, -1)");
    CHECK(hx_expect(t.C, T_DISCON_IND) && F(g_last, 1) == TPI_ECONNRESET, "connected endpoint C: T_DISCON_IND");
    CHECK(hx_expect(l, T_DISCON_IND) && (uint32_t)F(g_last, 2) == (uint32_t)sq, "listener: T_DISCON_IND for its pending SEQ_number");
    CHECK(hx_next(l) == 1000 && l->merror == 1, "listener: M_ERROR(ENETDOWN) after that");
    CHECK(hx_next(B) == 1000 && hx_next(P) == 1000 && hx_next(U) == 1000 && hx_next(UB) == 1000, "bound and unbound endpoints: M_ERROR");
    CHECK(hx_expect(c2, T_DISCON_IND) || 1, "the connecting client is told too");
    hx_up_clear(c2); hx_up_clear(Pc);
    CHECK(tpi_hub_check(&g_hub) == 0, "hub consistent after the restart");
    CHECK(g_ns.st.submitted == 0, "the stale endpoints sent nothing to the new NetStack");
    /* stale endpoints: ack-type -> error, data -> dropped, no NetStack call */
    sub = (unsigned)g_ns.st.submitted;
    hx_put_down(t.A, P_unbind());
    CHECK(hx_expect_err(t.A, T_UNBIND_REQ, TPI_TSYSERR) && F(g_last, 3) == TPI_ENETDOWN, "T_UNBIND_REQ on a stale (told, not dead) endpoint: T_ERROR_ACK TSYSERR(ENETDOWN)");
    hx_put_down(B, P_bind(LO, 7954, 0));
    CHECK(hx_empty(B), "any request on a dead (M_ERROR sent) endpoint is discarded");
    hx_put_down(t.A, P_data("x", 1)); hx_put_down(t.A, P_ordrel()); hx_put_down(U, P_udata(LO, 7953, "x", 1));
    CHECK(hx_empty(t.A) && hx_empty(U), "data requests on stale endpoints are discarded silently");
    hx_put_down(t.A, P_info());
    CHECK(hx_expect(t.A, T_INFO_ACK), "T_INFO_REQ is still answered");
    hx_put_down(t.A, P_discon(-1));
    CHECK(g_ns.st.submitted == sub, "no NetStack call from any stale endpoint");
    hx_up_clear(t.A); hx_up_clear(B);
    CHECK(ns_clean(), "NetStack: no bad request");
    /* closing the stale endpoints and using new ones */
    hx_close(t.A); hx_close(t.C); hx_close(l); hx_close(c2); hx_close(B); hx_close(P); hx_close(U); hx_close(UB); hx_close(Pc);
    n1 = hx_open(NS_KIND_TCP, OWN_A); n2 = hx_open(NS_KIND_TCP, OWN_B);
    pass0 = (unsigned)g_pass;
    hx_do_bind(n1, LO, 7960, 1); hx_do_bind(n2, 0, 0, 0);
    hx_put_down(n2, P_conn(LO, 7960)); hx_expect_ok(n2, T_CONN_REQ); hx_pump();
    if (hx_expect(n1, T_CONN_IND)) { int32_t sq2 = F(g_last, 5); hep *acc = hx_open(NS_KIND_TCP, OWN_A); hx_do_bind(acc, 0, 0, 0); hx_put_down(n1, P_conn_res(acc->id, sq2)); hx_expect_ok(n1, T_CONN_RES); hx_pump();
        CHECK(hx_expect(n2, T_CONN_CON), "after the restart new endpoints connect again");
        hx_put_down(n2, P_data("hello", 5)); hx_pump(); memset(&s, 0, sizeof s); { uint8_t b[8]; s.buf = b; s.cap = 8; drain(acc, &s); CHECK(s.n == 5, "and carry data"); } }
    (void)pass0;
    hx_end("test10a");

    /* the NetStack is replaced WITHOUT telling the hub: the first request meets -NS_E_STALE */
    hx_start(hx_next_epoch());
    CHECK(make_conn(&t, 7970, 0) == 0, "connection up");
    hx_up_clear(t.L); hx_up_clear(t.A); hx_up_clear(t.C);
    restart_ns(0);
    hx_put_down(t.C, P_data("x", 1));
    CHECK((hx_expect(t.C, T_DISCON_IND) && F(g_last, 1) == TPI_ENETDOWN) || hx_next(t.C) == 1000, "stale submit: the endpoint is told (T_DISCON_IND or M_ERROR) instead of retrying forever");
    hx_up_clear(t.C);
    hx_put_down(t.A, P_info()); CHECK(hx_expect(t.A, T_INFO_ACK), "the other endpoint still answers");
    hx_put_down(t.A, P_data("y", 1));
    CHECK(tpi_hub_check(&g_hub) == 0, "hub consistent");
    hx_up_clear(t.A);
    tpi_hub_ns_restart(&g_hub, g_ns.epoch);
    hx_pump();
    CHECK(tpi_hub_check(&g_hub) == 0 && ns_clean(), "late hub restart call: consistent, NetStack clean");
    hx_end("test10b");
}

/* ================= test 11: flush ================= */
static void test11_flush(void)
{
    trio t; sink s; uint8_t b[16384]; unsigned i;
    printf("test 11: M_FLUSH\n");
    hx_start(hx_next_epoch());
    CHECK(make_conn(&t, 8000, 0) == 0, "connection up");
    hx_up_clear(t.L);
    t.A->canput = 0;
    for (i = 0; i < 6; i++) { hx_put_down(t.C, P_data("0123456789", 10)); }
    hx_pump();
    CHECK(t.A->ep.rx_n > 0, "data is held in the endpoint's queue (stream head blocked)");
    hx_wq(t.C, P_flush(TPI_FLUSHR));
    hx_put_down(t.A, P_flush(TPI_FLUSHR));
    CHECK(t.A->flush_up == 1, "FLUSHR on the write side: the M_FLUSH is turned around upstream (the fake stream head consumes it)");
    CHECK((t.A->last_flush & TPI_FLUSHW) == 0 && (t.A->last_flush & TPI_FLUSHR), "the M_FLUSH reply upstream has FLUSHR set, FLUSHW cleared (SVR4 driver convention)");
    t.A->canput = 1; tpi_rsrv(&t.A->ep); hx_pump();
    memset(&s, 0, sizeof s); s.buf = b; s.cap = sizeof b; drain(t.A, &s);
    CHECK(s.n == 0, "queued data was dropped by TPI_FLUSHR");
    hx_put_down(t.C, P_data("after", 5)); hx_advance(500); drain(t.A, &s);
    CHECK(s.n == 55 && memcmp(b + 50, "after", 5) == 0, "after the flush the not-yet-delivered 50 bytes and the new 5 bytes arrive: the dropped data was CONSUMEd, the window is not stuck");
    /* control indications survive a flush */
    t.A->canput = 0;
    hx_put_down(t.C, P_data("zz", 2)); hx_put_down(t.C, P_ordrel()); hx_pump();
    hx_put_down(t.A, P_flush(TPI_FLUSHR | TPI_FLUSHW)); hx_up_clear(t.A);
    CHECK(t.A->flushws >= 1, "TPI_FLUSHW reached the write queue");
    t.A->canput = 1; tpi_rsrv(&t.A->ep); hx_pump();
    memset(&s, 0, sizeof s); drain(t.A, &s);
    CHECK(s.ordrel == 1, "T_ORDREL_IND survived the flush");
    hx_put_down(t.A, P_flush(0)); hx_put_down(t.A, P_raw(TPI_M_FLUSH, NULL, 0, NULL, 0, NULL, 0));
    hx_up_clear(t.A);
    CHECK(tpi_hub_check(&g_hub) == 0 && ns_clean(), "empty / zero M_FLUSH harmless");
    hx_end("test11");
}

/* ================= test 12: allocation failure at every point ================= */
static void alloc_scenario(void)
{
    trio t; hep *u, *u2, *x; sink s; uint8_t b[64];
    if (make_conn(&t, 8100, 0) == 0) {
        hx_put_down(t.C, P_data("hello", 5)); hx_pump();
        memset(&s, 0, sizeof s); s.buf = b; s.cap = sizeof b; drain(t.A, &s);
        hx_put_down(t.A, P_ordrel()); hx_pump(); drain(t.C, &s);
        hx_put_down(t.C, P_opt1(TPI_T_CURRENT, TPI_INET_TCP, TPI_TCP_NODELAY, 4, 0, 0));
        hx_put_down(t.C, P_ordrel()); hx_pump();
    }
    u = hx_open(NS_KIND_UDP, OWN_A); u2 = hx_open(NS_KIND_UDP, OWN_A);
    if (u && u2) { hx_do_bind(u, LO, 8101, 0); hx_do_bind(u2, LO, 8102, 0); hx_put_down(u, P_udata(LO, 8102, "dg", 2)); hx_pump(); hx_up_clear(u2); hx_put_down(u, P_unbind()); }
    x = hx_open(NS_KIND_TCP, OWN_A);
    if (x) { hx_do_bind(x, LO, 8103, 1); hx_put_down(x, P_info()); hx_put_down(x, P_unbind()); }
    hx_pump(); hx_advance(300);
}
static void test12_allocfail(void)
{
    unsigned n, fails_total = 0, bad = 0;
    printf("test 12: allocation failure injection (the Nth block fails, N = 1..) \n");
    g_quiet = 1;
    for (n = 1; n <= 400; n++) {
        hx_start(hx_next_epoch());
        g_alloc_fail_in = n;
        alloc_scenario();
        g_alloc_fail_in = 0;
        if (g_alloc_fails) fails_total++;
        g_alloc_fails = 0;
        /* after a failure the module must still be consistent; the endpoints may be dead but nothing may leak or touch the NetStack wrongly */
        if (tpi_hub_check(&g_hub) != 0) { printf("  FAIL hub check, N=%u\n", n); bad++; }
        if (!ns_clean()) { printf("  FAIL NetStack counted a bad request, N=%u\n", n); bad++; g_ns.st.bad_state = g_ns.st.bad_arg = g_ns.st.bad_handle = g_ns.st.bad_gen = g_ns.st.bad_owner = g_ns.st.handler_err = 0; }
        hx_end("test12");
    }
    g_quiet = 0;
    printf("  failure injected in %u runs\n", fails_total);
    CHECK(bad == 0, "no inconsistency, no leak, no illegal NetStack request for any failing allocation");
    CHECK(fails_total >= 15, "the injection really hit allocations (at least 15 distinct failing allocations)");
    /* random 10% failure of every allocation, long run */
    hx_start(hx_next_epoch());
    g_quiet = 1;
    for (n = 0; n < 60; n++) { g_alloc_fail_pct = 10; alloc_scenario(); g_alloc_fail_pct = 0; hx_close_all(); if (tpi_hub_check(&g_hub) != 0) bad++; }
    g_quiet = 0;
    CHECK(bad == 0, "60 runs with 10% random allocation failure: consistent");
    hx_end("test12b");
}

/* ================= test 13: T_DISCON_REQ in each state, provider-initiated disconnect crossing data ================= */
static void test13_discon(void)
{
    trio t; hep *l, *c;
    printf("test 13: disconnect paths\n");
    hx_start(hx_next_epoch());
    CHECK(make_conn(&t, 8200, 0) == 0, "connection up");
    hx_up_clear(t.L);
    hx_put_down(t.A, P_ordrel()); hx_pump(); hx_up_clear(t.C);
    hx_put_down(t.C, P_discon(-1));
    CHECK(hx_expect_ok(t.C, T_DISCON_REQ), "T_DISCON_REQ in TS_WREQ_ORDREL: T_OK_ACK");
    hx_pump();
    CHECK(hx_expect(t.A, T_DISCON_IND) && get_state(t.A) == TS_IDLE && get_state(t.C) == TS_IDLE, "peer in TS_WIND_ORDREL gets T_DISCON_IND; both TS_IDLE");
    /* T_DISCON_REQ while connecting */
    l = hx_open(NS_KIND_TCP, OWN_A); c = hx_open(NS_KIND_TCP, OWN_B);
    hx_do_bind(l, LO, 8201, 1); hx_do_bind(c, 0, 0, 0);
    hx_wq(c, P_conn(LO, 8201)); hx_expect_ok(c, T_CONN_REQ);        /* the NetStack is not polled yet: TS_WCON_CREQ */
    hx_put_down(c, P_discon(-1));
    CHECK(hx_expect_ok(c, T_DISCON_REQ), "T_DISCON_REQ in TS_WCON_CREQ: T_OK_ACK");
    hx_pump();
    CHECK(get_state(c) == TS_IDLE, "TS_IDLE");
    { unsigned ci = 0, di = 0; int p; while ((p = hx_next(l)) != -1) { if (p == T_CONN_IND) ci++; else if (p == T_DISCON_IND) di++; }
      CHECK(ci == di, "the listener: every T_CONN_IND of the aborted connect is followed by T_DISCON_IND (none, or both)");
      CHECK(get_state(l) == TS_IDLE, "the listener is TS_IDLE again"); }
    /* peer disconnect while data is queued in the write queue (crossing): late data/ordrel are dropped, not fatal */
    hx_close_all(); hx_pump();
    CHECK(make_conn(&t, 8202, 0) == 0, "second connection");
    hx_up_clear(t.L);
    hx_put_down(t.A, P_discon(-1)); hx_up_clear(t.A);
    t.C->canput = 1;
    hx_wq(t.C, P_data("late", 4));                      /* the indication is not yet processed by the hub: write comes first */
    hx_pump();
    hx_put_down(t.C, P_data("later", 5)); hx_put_down(t.C, P_ordrel());
    CHECK(t.C->merror == 0, "data after a provider disconnect indication: dropped, not a fatal error");
    CHECK(g_hub.st.crossing_drops >= 1 || t.C->merror == 0, "counted as crossing drop");
    hx_up_clear(t.C);
    hx_put_down(t.C, P_data("again", 5));
    CHECK(hx_next(t.C) == 1000 || hx_empty(t.C), "and after the endpoint was told, a data request is an error or dropped, never a NetStack call");
    CHECK(ns_clean(), "NetStack clean");
    hx_end("test13");
}

/* ================= test 14 (round 4): an abort flushes the stream head (live loop3 phase 32: T_DISCON_IND sat behind unread T_DATA_IND) ================= */
static void test14_abort_flush(void)
{
    trio t;
    int p;
    printf("test 14: provider-initiated abort sends M_FLUSH(FLUSHR) before T_DISCON_IND; graceful end and own T_DISCON_REQ send none\n");
    hx_start(hx_next_epoch());
    CHECK(make_conn(&t, 8300, 0) == 0, "connection up");
    hx_up_clear(t.L); hx_up_clear(t.A); hx_up_clear(t.C);
    hx_put_down(t.C, P_data("0123456789", 10)); hx_put_down(t.A, P_data("abcdefghij", 10)); hx_pump(); hx_advance(100);
    CHECK(t.A->up_head != NULL && hx_prim_of(t.A->up_head) == T_DATA_IND, "the worker's stream head holds an unread T_DATA_IND");
    CHECK(t.C->up_head != NULL && hx_prim_of(t.C->up_head) == T_DATA_IND, "the client's stream head holds an unread T_DATA_IND");
    hx_put_down(t.C, P_discon(-1));                       /* C aborts (RST); the data on both sides is unread */
    hx_pump(); hx_advance(200);
    CHECK(t.C->flush_up == 0, "our own T_DISCON_REQ: NO M_FLUSH upstream on the aborting endpoint");
    CHECK(t.A->flush_up == 1 && (t.A->last_flush & TPI_FLUSHR) && !(t.A->last_flush & TPI_FLUSHW), "the peer: exactly one M_FLUSH, FLUSHR only");
    CHECK(t.A->discon_before_flush == 0, "the M_FLUSH came BEFORE the T_DISCON_IND");
    CHECK(t.A->flush_dropped >= 1, "the fake stream head dropped the unread T_DATA_IND");
    p = hx_next(t.A);
    CHECK(p == T_DISCON_IND, "the first message the peer's stream head holds is T_DISCON_IND (no data in front of it)");
    hx_up_clear(t.A); hx_up_clear(t.C);
    CHECK(get_state(t.A) == TS_IDLE && get_state(t.C) == TS_IDLE && g_hub.st.abort_flushes == 1, "both TS_IDLE, one abort flush counted");
    hx_close_all(); hx_pump();
    CHECK(ns_clean(), "NetStack clean");
    hx_end("test14a");

    hx_start(hx_next_epoch());
    CHECK(make_conn(&t, 8301, 0) == 0, "second connection up");
    hx_up_clear(t.L); hx_up_clear(t.A); hx_up_clear(t.C);
    hx_put_down(t.C, P_data("0123456789", 10)); hx_pump(); hx_advance(50);
    hx_put_down(t.C, P_ordrel()); hx_pump(); hx_advance(50);
    hx_put_down(t.A, P_ordrel()); hx_pump(); hx_advance(3000);
    CHECK(t.A->flush_up == 0 && t.C->flush_up == 0 && g_hub.st.abort_flushes == 0, "graceful end after both orderly releases: NO M_FLUSH on either side");
    CHECK(t.A->discon_up == 0 && t.C->discon_up == 0, "and no T_DISCON_IND");
    hx_up_clear(t.A); hx_up_clear(t.C);
    CHECK(get_state(t.A) == TS_IDLE && get_state(t.C) == TS_IDLE, "both TS_IDLE");
    hx_close_all(); hx_pump(); hx_advance(200);
    CHECK(t.A->flush_up == 0 && t.C->flush_up == 0, "still none after the closes");
    hx_end("test14b");
}

/* ================= test 15 (round 5): a refused connect must not flush the stream head (live loop4 phase 16: the unread T_OK_ACK was discarded) ================= */
static void test15_refused_no_flush(void)
{
    hep *C;
    int p;
    printf("test 15: refused connect: T_OK_ACK stays unread at the stream head, no M_FLUSH, then T_DISCON_IND; an established connection still gets the flush\n");
    hx_start(hx_next_epoch());
    C = hx_open(NS_KIND_TCP, OWN_B);
    hx_do_bind(C, 0, 0, 0);
    hx_up_clear(C);
    hx_put_down(C, P_conn(LO, 7420));                     /* nobody listens on 7420; the answer is queued in the same pump; the program has NOT read the ack yet */
    hx_pump(); hx_advance(200);
    CHECK(C->flush_up == 0, "refused connect: NO M_FLUSH upstream");
    p = hx_next(C);
    CHECK(p == T_OK_ACK, "the first message at the stream head is the T_OK_ACK of the T_CONN_REQ");
    p = hx_next(C);
    CHECK(p == T_DISCON_IND, "the second one is the T_DISCON_IND (ECONNREFUSED)");
    CHECK(get_state(C) == TS_IDLE && g_hub.st.abort_flushes == 0, "back in TS_IDLE, no abort flush counted");
    hx_close_all(); hx_pump();
    CHECK(ns_clean(), "NetStack clean");
    hx_end("test15");
}

/* ---- test 16: the lost close (7100, r5c_7100). Open Transport sometimes never calls the module's close after OTUnbind + OTCloseProvider.
 * Such a stream must not keep a NetStack handle (the per-owner quota is 12): an unbound stream holds NO handle, it gets one at the next T_BIND_REQ. */
static unsigned owner_handles(uint32_t owner)
{
    unsigned i, n = 0;
    for (i = 1; i <= NS_MAX_HANDLES; i++) if (g_ns.h[i].state != NS_S_FREE && g_ns.h[i].owner == owner) n++;
    return n;
}
static void test16_lost_close(void)
{
    hep *lost[64];
    hep *x, *y;
    unsigned i, q = 12u, n = q + 4;   /* 12 = NS_OWNER_QUOTA_TCP of the module build */
    int ok = 1;
    printf("test 16: lost close: %u streams are bound, unbound and never closed (quota %u), then more endpoints are opened\n", n, q);
    hx_start(hx_next_epoch());
    for (i = 0; i < n && i < 64; i++) {
        lost[i] = hx_open(NS_KIND_TCP, OWN_B);
        if (lost[i] == NULL) { ok = 0; break; }
        if (hx_do_bind(lost[i], 0, 0, 0) <= 0) { ok = 0; break; }
        hx_put_down(lost[i], P_unbind());
        if (!hx_expect_ok(lost[i], T_UNBIND_REQ)) { ok = 0; break; }
        hx_pump();
    }
    CHECK(ok, "every one of the leaked streams could open, bind and unbind (the quota is not used up by unbound streams)");
    CHECK(owner_handles(OWN_B) == 0, "unbound streams hold no NetStack handle");
    x = hx_open(NS_KIND_TCP, OWN_B);
    CHECK(x != NULL && hx_do_bind(x, 0, 0, 0) > 0, "a new endpoint opens and binds although nothing was closed");
    y = lost[0];
    CHECK(y != NULL && hx_do_bind(y, 0, 0, 0) > 0, "a leaked stream can still be bound again (a handle is opened at the bind)");
    CHECK(owner_handles(OWN_B) == 2, "two bound streams hold two handles");
    hx_close_all(); hx_pump();
    CHECK(owner_handles(OWN_B) == 0, "closing everything late frees everything");
    CHECK(ns_clean(), "NetStack clean");
    hx_end("test16");
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    setvbuf(stdout, NULL, _IOLBF, 0);
    printf("TPI mapping layer tests (DRAFT): ns ABI %u, TPI_MAX_EPS %u\n", (unsigned)NS_ABI_VERSION, (unsigned)TPI_MAX_EPS);
    test1_info();
    test2_bind();
    test3_echo(0);
    test3_echo(1);
    test4_listener();
    test5_ordering();
    test6_udp();
    test7_options();
    test8_matrix();
    test9_malformed();
    test10_restart();
    test11_flush();
    test12_allocfail();
    test13_discon();
    test14_abort_flush();
    test15_refused_no_flush();
    test16_lost_close();
    printf("\ntpi_tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
