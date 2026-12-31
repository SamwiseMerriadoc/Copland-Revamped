/* dlpi_tests.c - host tests of the DLPI client state machine (source/copland/net/dlpi) against a driver MODEL. No OS, no sockets.
 * The driver model is what a DLPI driver could do; every message the machine sends is parsed by the model with its own bounds checks, so a
 * malformed message from the machine is a test failure. Also built big endian (make be-check) because the control words are native order. */
#include <stdio.h>
#ifdef DLPI_BE
#include <stddef.h>
void *memcpy(void *d, const void *s, size_t n);
void *memset(void *d, int c, size_t n);
int memcmp(const void *x, const void *y, size_t n);
char *strstr(const char *h, const char *n);
#else
#include <string.h>
#endif
#include <stdint.h>

#include "dlpi.h"
#include "real_driver.h"

static int g_pass, g_fail;
#define CK(c, w) do { if (c) g_pass++; else { g_fail++; printf("  FAIL %s (line %d)\n", w, __LINE__); } } while (0)

static void w32(uint8_t *c, unsigned i, uint32_t v) { memcpy(c + 4u * i, &v, 4); }
static uint32_t r32(const uint8_t *c, unsigned i) { uint32_t v; memcpy(&v, c + 4u * i, 4); return v; }

/* ---------------------------------------------------------------- events */
typedef struct { dlpi_evt e; uint32_t arg; int has_mac; uint8_t mac[6]; } evrec;
static evrec g_ev[64]; static unsigned g_nev;
static uint8_t g_fr[16][1600]; static uint32_t g_frlen[16]; static unsigned g_nfr;
static void on_event(void *ctx, dlpi_evt e, uint32_t arg, const uint8_t *mac) { (void)ctx; if (g_nev < 64) { g_ev[g_nev].e = e; g_ev[g_nev].arg = arg; g_ev[g_nev].has_mac = mac != NULL; if (mac) memcpy(g_ev[g_nev].mac, mac, 6); g_nev++; } }
static void on_frame(void *ctx, const uint8_t *f, uint32_t n) { (void)ctx; if (g_nfr < 16 && n <= 1600) { memcpy(g_fr[g_nfr], f, n); g_frlen[g_nfr++] = n; } }
static const dlpi_cb CB = { on_event, on_frame, 0 };
static unsigned count_ev(dlpi_evt e) { unsigned i, n = 0; for (i = 0; i < g_nev; i++) if (g_ev[i].e == e) n++; return n; }
static void clear_logs(void) { g_nev = 0; g_nfr = 0; }

/* ---------------------------------------------------------------- the driver model */
typedef struct {
    int      style;                  /* DL_STYLE1 / DL_STYLE2 */
    int      silent;                 /* never answers */
    uint32_t err_for;                /* answer this request with DL_ERROR_ACK (0xFFFFFFFF = none) */
    int      no_phys;                /* DL_PHYS_ADDR_REQ unsupported: ERROR_ACK */
    int      addr_in_bind;           /* BIND_ACK carries the dlsap address */
    uint32_t sdu, mac_type;
    uint8_t  mac[6];
    uint32_t seen[64]; unsigned nseen;      /* primitives received, in order */
    int      bad_msgs;               /* messages of the machine that the model could not parse */
    unsigned attached, bound;
    uint32_t last_ud_dst_len, last_ud_dst_off; uint8_t last_ud_dst[8]; uint32_t last_ud_data_len; uint8_t last_ud_data[1600];
} drv;
static void drv_init(drv *v, int style) { memset(v, 0, sizeof *v); v->style = style; v->err_for = 0xFFFFFFFFu; v->addr_in_bind = 1; v->sdu = 1500; v->mac_type = DL_ETHER; v->mac[0] = 0x02; v->mac[5] = 0x42; }

static void reply_ok(dlpi *d, uint32_t prim) { uint8_t c[8]; w32(c, 0, DL_OK_ACK); w32(c, 1, prim); dlpi_rx(d, c, 8, NULL, 0); }
static void reply_err(dlpi *d, uint32_t prim, uint32_t code) { uint8_t c[16]; w32(c, 0, DL_ERROR_ACK); w32(c, 1, prim); w32(c, 2, code); w32(c, 3, 0); dlpi_rx(d, c, 16, NULL, 0); }
static void mk_info_ack(uint8_t *c, const drv *v) { memset(c, 0, 76); w32(c, 0, DL_INFO_ACK); w32(c, 1, v->sdu); w32(c, 2, 46); w32(c, 3, 8); w32(c, 4, v->mac_type); w32(c, 7, (uint32_t)-2); w32(c, 8, DL_CLDLS); w32(c, 13, (uint32_t)v->style); w32(c, 14, 0); }
static void mk_bind_ack(uint8_t *c, uint32_t sap, const drv *v, uint32_t *len)
{
    memset(c, 0, 40);
    w32(c, 0, DL_BIND_ACK); w32(c, 1, sap);
    if (v->addr_in_bind) { w32(c, 2, 8); w32(c, 3, 24); memcpy(c + 24, v->mac, 6); c[30] = (uint8_t)(sap >> 8); c[31] = (uint8_t)sap; *len = 32; }
    else { *len = 24; }
}

/* handle one message the machine sent; answers immediately */
static void drv_handle(drv *v, dlpi *d, const dlpi_msg *m)
{
    uint32_t p;
    uint8_t c[80];
    if (m->ctl_len < 4) { v->bad_msgs++; return; }
    p = r32(m->ctl, 0);
    if (v->nseen < 64) v->seen[v->nseen++] = p;
    if (v->silent) return;
    if (p == v->err_for) { reply_err(d, p, DL_NOTSUPPORTED); return; }
    switch (p) {
    case DL_INFO_REQ: if (m->ctl_len != DLPI_SZ_INFO_REQ) v->bad_msgs++; mk_info_ack(c, v); dlpi_rx(d, c, 76, NULL, 0); break;
    case DL_ATTACH_REQ: if (m->ctl_len != DLPI_SZ_ATTACH_REQ) v->bad_msgs++; v->attached = 1; reply_ok(d, p); break;
    case DL_DETACH_REQ: if (m->ctl_len != DLPI_SZ_DETACH_REQ) v->bad_msgs++; v->attached = 0; reply_ok(d, p); break;
    case DL_BIND_REQ: {
        uint32_t l;
        { unsigned re = real_bind_errno(m->ctl, m->ctl_len); if (re) { v->bad_msgs++; reply_err(d, p, re); break; } }
        if (v->style == DL_STYLE2 && !v->attached) { reply_err(d, p, DL_OUTSTATE); break; }
        v->bound = 1; mk_bind_ack(c, r32(m->ctl, 1), v, &l); dlpi_rx(d, c, l, NULL, 0); break; }
    case DL_UNBIND_REQ: v->bound = 0; reply_ok(d, p); break;
    case DL_PHYS_ADDR_REQ:
        if (m->ctl_len != DLPI_SZ_PHYS_ADDR_REQ || r32(m->ctl, 1) != DL_CURR_PHYS_ADDR) v->bad_msgs++;
        if (v->no_phys) { reply_err(d, p, DL_NOTSUPPORTED); break; }
        memset(c, 0, 24); w32(c, 0, DL_PHYS_ADDR_ACK); w32(c, 1, 6); w32(c, 2, 12); memcpy(c + 12, v->mac, 6); dlpi_rx(d, c, 18, NULL, 0); break;
    case DL_ENABMULTI_REQ: case DL_DISABMULTI_REQ: {
        uint32_t l = m->ctl_len >= 12 ? r32(m->ctl, 1) : 99, o = m->ctl_len >= 12 ? r32(m->ctl, 2) : 99;
        if (l != 6 || o + 6 > m->ctl_len || !(m->ctl[o] & 1)) { v->bad_msgs++; reply_err(d, p, DL_BADADDR); break; }
        reply_ok(d, p); break; }
    case DL_UNITDATA_REQ: {
        uint32_t l, o;
        if (m->ctl_len < 20) { v->bad_msgs++; break; }
        l = r32(m->ctl, 1); o = r32(m->ctl, 2);
        if (l != 8 || o > m->ctl_len || l > m->ctl_len - o) { v->bad_msgs++; break; }
        v->last_ud_dst_len = l; v->last_ud_dst_off = o; memcpy(v->last_ud_dst, m->ctl + o, 8);
        v->last_ud_data_len = m->data_len; memcpy(v->last_ud_data, m->data, m->data_len);
        break; }
    default: v->bad_msgs++; break;
    }
}
/* run the conversation until nothing more is sent */
static void run(drv *v, dlpi *d)
{
    unsigned g;
    for (g = 0; g < 100; g++) {
        const dlpi_msg *m = dlpi_out_next(d);
        dlpi_msg copy;
        if (!m) return;
        copy = *m; dlpi_out_pop(d);
        drv_handle(v, d, &copy);
    }
}
static int saw(const drv *v, uint32_t p) { unsigned i; for (i = 0; i < v->nseen; i++) if (v->seen[i] == p) return 1; return 0; }

static void mk_ud_ind(uint8_t *c, uint32_t sap, const uint8_t *dst, const uint8_t *src, uint32_t *len)
{
    memset(c, 0, 48);
    w32(c, 0, DL_UNITDATA_IND); w32(c, 1, 8); w32(c, 2, 24); w32(c, 3, 8); w32(c, 4, 32); w32(c, 5, 0);
    memcpy(c + 24, dst, 6); c[30] = (uint8_t)(sap >> 8); c[31] = (uint8_t)sap;
    memcpy(c + 32, src, 6); c[38] = (uint8_t)(sap >> 8); c[39] = (uint8_t)sap;
    *len = 40;
}

static void bring_up(dlpi *d, drv *v, uint32_t sap, int style, int force)
{
    clear_logs();
    drv_init(v, style);
    dlpi_init(d, sap, 0, force, &CB);
    CK(dlpi_start(d) == 0, "start");
    run(v, d);
}

/* ---------------------------------------------------------------- tests */
static void t_style1(void)
{
    dlpi d; drv v;
    printf("test 1: style 1: INFO, BIND (SAP 0x0800), PHYS_ADDR, READY with the driver's address; no ATTACH\n");
    bring_up(&d, &v, 0x0800, DL_STYLE1, 0);
    CK(dlpi_get_state(&d) == DLS_IDLE, "state IDLE");
    CK(v.bad_msgs == 0, "the model parsed every message of the machine");
    CK(v.nseen == 2 && v.seen[0] == DL_INFO_REQ && v.seen[1] == DL_BIND_REQ, "order INFO, BIND (the address came with the BIND_ACK: no PHYS_ADDR request)");
    clear_logs(); drv_init(&v, DL_STYLE1); v.addr_in_bind = 0; dlpi_init(&d, 0x0800, 0, 0, &CB); (void)dlpi_start(&d); run(&v, &d);
    CK(v.nseen == 3 && v.seen[2] == DL_PHYS_ADDR_REQ && v.bad_msgs == 0 && count_ev(DLE_READY) == 1 && memcmp(g_ev[0].mac, v.mac, 6) == 0, "no address in the BIND_ACK: PHYS_ADDR_REQ(current) asks for it");
    CK(!saw(&v, DL_ATTACH_REQ), "style 1: no attach");
    CK(count_ev(DLE_READY) == 1 && g_ev[0].has_mac && memcmp(g_ev[0].mac, v.mac, 6) == 0, "READY once with the MAC");
}
/* The real answer of the pm7500 driver to DL_INFO_REQ (net14r b1, 2026-12-25): 88 bytes, header 76 + station address + broadcast address. */
static void t_live_info_ack(void)
{
    static const uint32_t w[19] = { 3, 1500, 1, 6, 4, 0, 0, 0, 2, 0, 0xFFFFFFFFu, 0, 0xFFFFFFFFu, 0x500, 76, 2, 6, 82, 0 };
    uint8_t c[88]; unsigned i; dlpi d; drv v;
    static const uint8_t mac[6] = { 0x08, 0x00, 0x07, 0x44, 0x55, 0x66 };
    printf("test 1b: the live DL_INFO_ACK of the 7500 driver (provider_style 0x500 = DL_STYLE1, sap_length 0, address in the ack): style 1, no attach, BIND next\n");
    memset(c, 0, sizeof c);
    for (i = 0; i < 19; i++) w32(c, i, w[i]);
    memcpy(c + 76, mac, 6); memset(c + 82, 0xFF, 6);
    clear_logs(); drv_init(&v, DL_STYLE1);
    dlpi_init(&d, 0x0800, 0, 0, &CB); CK(dlpi_start(&d) == 0, "start");
    dlpi_rx(&d, c, 88, NULL, 0);
    CK(d.style == DL_STYLE1, "provider_style 0x500 = DL_STYLE1 (our enum): style 1, no attach");
    CK(dlpi_get_state(&d) == DLS_BIND_PENDING, "next: DL_BIND_REQ (no attach)");
    CK(d.max_sdu == 1500, "max_sdu 1500");
    { const dlpi_msg *m = dlpi_out_next(&d); CK(m != NULL && m->ctl_len == DLPI_SZ_INFO_REQ, "INFO_REQ went out first"); dlpi_out_pop(&d); m = dlpi_out_next(&d); CK(m != NULL && r32(m->ctl, 0) == DL_BIND_REQ, "second message is DL_BIND_REQ, not ATTACH"); }
}
/* The live answer of the pm7100 driver (net14 b3): min_sdu 0, qos offsets 0, station address all ZERO in the ack (the 7500 driver gives the real one). */
static void t_live_info_ack_7100(void)
{
    static const uint32_t w7[19] = { 3, 1500, 0, 6, 4, 0, 0, 0, 2, 0, 0, 0, 0, 0x500, 76, 2, 6, 82, 0 };
    uint8_t c[88]; unsigned i; dlpi d; drv v;
    printf("test 1c: the live DL_INFO_ACK of the 7100 driver (zero station address in the ack, min_sdu 0): style 1, BIND next; the address must come from the BIND_ACK or PHYS_ADDR_ACK\n");
    memset(c, 0, sizeof c);
    for (i = 0; i < 19; i++) w32(c, i, w7[i]);
    memset(c + 82, 0xFF, 6);
    clear_logs(); drv_init(&v, DL_STYLE1);
    dlpi_init(&d, 0x0800, 0, 0, &CB); CK(dlpi_start(&d) == 0, "start");
    dlpi_rx(&d, c, 88, NULL, 0);
    CK(d.style == DL_STYLE1 && dlpi_get_state(&d) == DLS_BIND_PENDING && !d.have_mac, "style 1, no attach, a zero address in the ack is not taken as ours");
}
static void t_style2(void)
{
    dlpi d; drv v;
    printf("test 2: style 2: ATTACH(ppa) before BIND; bind before attach is refused by the model, so the order matters\n");
    bring_up(&d, &v, 0x0806, DL_STYLE2, 0);
    CK(dlpi_get_state(&d) == DLS_IDLE && count_ev(DLE_READY) == 1, "ready");
    CK(v.seen[1] == DL_ATTACH_REQ && v.seen[2] == DL_BIND_REQ, "INFO, ATTACH, BIND");
    CK(v.bad_msgs == 0, "messages parsed");
    /* forced style over an INFO_ACK that says style 1 */
    bring_up(&d, &v, 0x0800, DL_STYLE1, DL_STYLE2);
    CK(saw(&v, DL_ATTACH_REQ), "forced style 2 attaches although the driver says style 1");
}
static void t_two_saps(void)
{
    dlpi a, b; drv va, vb;
    printf("test 3: two instances: 0x0800 and 0x0806, each with its own bind; the machine routes by SAP\n");
    clear_logs();
    drv_init(&va, DL_STYLE1); drv_init(&vb, DL_STYLE1);
    dlpi_init(&a, 0x0800, 0, 0, &CB); dlpi_init(&b, 0x0806, 0, 0, &CB);
    (void)dlpi_start(&a); (void)dlpi_start(&b); run(&va, &a); run(&vb, &b);
    CK(count_ev(DLE_READY) == 2, "both ready");
    { uint8_t arp[60], ip[60]; memset(arp, 0, 60); memset(ip, 0, 60); arp[12] = 0x08; arp[13] = 0x06; ip[12] = 0x08; ip[13] = 0x00;
      CK(dlpi_send_frame(&a, arp, 60) == -2, "an ARP frame on the IP instance is refused");
      CK(dlpi_send_frame(&b, arp, 60) == 0 && dlpi_send_frame(&a, ip, 60) == 0, "each instance takes its own type"); }
}
static void t_send(void)
{
    dlpi d; drv v; uint8_t f[200]; unsigned i;
    printf("test 4: unitdata out: DL_UNITDATA_REQ layout, length limits, queue limit\n");
    bring_up(&d, &v, 0x0800, DL_STYLE1, 0);
    memset(f, 0, sizeof f);
    for (i = 0; i < 6; i++) f[i] = (uint8_t)(0xA0 + i);
    f[12] = 0x08; f[13] = 0x00; for (i = 14; i < 100; i++) f[i] = (uint8_t)i;
    CK(dlpi_send_frame(&d, f, 100) == 0, "frame queued");
    run(&v, &d);
    CK(v.bad_msgs == 0 && v.last_ud_dst_len == 8 && v.last_ud_dst_off == 20, "dest address length 8 at offset 20");
    CK(memcmp(v.last_ud_dst, f, 6) == 0 && v.last_ud_dst[6] == 0x08 && v.last_ud_dst[7] == 0x00, "dest = MAC + SAP");
    CK(v.last_ud_data_len == 86 && memcmp(v.last_ud_data, f + 14, 86) == 0, "payload without the Ethernet header");
    CK(dlpi_send_frame(&d, f, 13) == -2, "13 bytes refused");
    { static uint8_t big[1600]; memset(big, 0, sizeof big); big[12] = 8; CK(dlpi_send_frame(&d, big, 1515) == -2, "1515 bytes refused"); CK(dlpi_send_frame(&d, big, 1514) == 0, "1514 accepted"); run(&v, &d); }
    for (i = 0; i < DLPI_OUTQ; i++) (void)dlpi_send_frame(&d, f, 100);
    CK(dlpi_send_frame(&d, f, 100) == -3, "queue full: -3, nothing blocks");
    CK(d.s.tx_dropped >= 1, "counted");
    { dlpi e; dlpi_init(&e, 0x0800, 0, 0, &CB); CK(dlpi_send_frame(&e, f, 100) == -1, "before start: refused"); }
}
static void t_recv(void)
{
    dlpi d; drv v; uint8_t c[64], pay[100]; uint32_t l; const uint8_t dst[6] = { 2, 0, 0, 0, 0, 0x42 }, src[6] = { 0xAA, 1, 2, 3, 4, 5 };
    printf("test 5: unitdata in: frame rebuilt as dst, src, type, payload; wrong SAP, short or inconsistent messages dropped\n");
    bring_up(&d, &v, 0x0800, DL_STYLE1, 0);
    memset(pay, 0x5A, sizeof pay);
    mk_ud_ind(c, 0x0800, dst, src, &l);
    dlpi_rx(&d, c, l, pay, 100);
    CK(g_nfr == 1 && g_frlen[0] == 114, "one frame of 114 bytes");
    CK(memcmp(g_fr[0], dst, 6) == 0 && memcmp(g_fr[0] + 6, src, 6) == 0 && g_fr[0][12] == 8 && g_fr[0][13] == 0 && g_fr[0][14] == 0x5A, "header and payload");
    mk_ud_ind(c, 0x0806, dst, src, &l); dlpi_rx(&d, c, l, pay, 100);
    CK(g_nfr == 1 && d.s.rx_wrong_sap == 1, "SAP 0x0806 on the 0x0800 instance: dropped");
    /* the real driver (drv_gc BuildUnitDataIndication/62a8): for address length 8 or 13 the two SAP bytes are a BYTE of the payload / 802.2 SAP, not an ethertype:
     * a value below 1501 there must NOT make us drop the frame (it is not an Ethernet II type) */
    { uint8_t c[40], dt[20]; unsigned before = g_nfr;
      memset(c, 0, sizeof c); memset(dt, 0x55, sizeof dt);
      w32(c, 0, DL_UNITDATA_IND); w32(c, 1, 8); w32(c, 2, 24); w32(c, 3, 8); w32(c, 4, 32); w32(c, 5, 0);
      c[24 + 6] = 0x00; c[24 + 7] = 0x45; c[32 + 6] = 0x00; c[32 + 7] = 0x45;
      dlpi_rx(&d, c, 40, dt, 20);
      CK(g_nfr == before + 1, "address length 8 with a payload byte (0x0045) in the SAP field: accepted"); g_nfr = before; }
    mk_ud_ind(c, 0x0800, dst, src, &l); dlpi_rx(&d, c, l, pay, 0);   CK(g_nfr == 1, "no data: dropped");
    mk_ud_ind(c, 0x0800, dst, src, &l); dlpi_rx(&d, c, l, pay, 1501); CK(g_nfr == 1, "1501 bytes of payload: dropped");
    mk_ud_ind(c, 0x0800, dst, src, &l); dlpi_rx(&d, c, 20, pay, 100); CK(g_nfr == 1, "control part shorter than the structure: dropped");
    mk_ud_ind(c, 0x0800, dst, src, &l); w32(c, 2, 0xFFFFFFFFu); dlpi_rx(&d, c, l, pay, 100); CK(g_nfr == 1, "dest offset 0xFFFFFFFF: dropped, no overflow");
    mk_ud_ind(c, 0x0800, dst, src, &l); w32(c, 3, 0xFFFFFFFAu); dlpi_rx(&d, c, l, pay, 100); CK(g_nfr == 1, "src length huge: dropped");
    mk_ud_ind(c, 0x0800, dst, src, &l); w32(c, 4, 36); dlpi_rx(&d, c, l, pay, 100);          CK(g_nfr == 1, "src address runs past the control part: dropped");
    mk_ud_ind(c, 0x0800, dst, src, &l); w32(c, 1, 5); dlpi_rx(&d, c, l, pay, 100);           CK(g_nfr == 1, "dest address shorter than 6: dropped");
    mk_ud_ind(c, 0x0800, dst, src, &l); dlpi_rx(&d, c, l, NULL, 100);                        CK(g_nfr == 1, "data pointer NULL: dropped");
    CK(dlpi_get_state(&d) == DLS_IDLE, "still IDLE after all of that");
}
static void t_multi(void)
{
    dlpi d; drv v; const uint8_t mc[6] = { 1, 0, 0x5E, 0, 0, 1 }, uni[6] = { 2, 0, 0, 0, 0, 1 };
    printf("test 6: multicast on/off: queued while another request is pending, error ack, group bit check\n");
    bring_up(&d, &v, 0x0800, DL_STYLE1, 0);
    CK(dlpi_multi(&d, uni, 1) == -2, "a unicast address is refused locally");
    CK(dlpi_multi(&d, mc, 1) == 0 && dlpi_multi(&d, mc, 0) == 0, "two requests accepted back to back");
    run(&v, &d);
    CK(v.seen[v.nseen - 2] == DL_ENABMULTI_REQ && v.seen[v.nseen - 1] == DL_DISABMULTI_REQ && v.bad_msgs == 0, "ENABMULTI then DISABMULTI, one at a time");
    CK(count_ev(DLE_MULTI_DONE) == 2 && g_ev[g_nev - 1].arg == 1, "two MULTI_DONE ok");
    v.err_for = DL_ENABMULTI_REQ; clear_logs();
    (void)dlpi_multi(&d, mc, 1); run(&v, &d);
    CK(count_ev(DLE_MULTI_DONE) == 1 && g_ev[0].arg == 0 && dlpi_get_state(&d) == DLS_IDLE, "driver refuses: MULTI_DONE 0, the machine stays IDLE");
    { unsigned i, ok = 0; v.silent = 1; for (i = 0; i < 10; i++) if (dlpi_multi(&d, mc, 1) == 0) ok++; CK(ok == 1 + DLPI_REQQ, "pending one + queue of 4, then -3"); }
}
static void t_errors(void)
{
    dlpi d; drv v;
    printf("test 7: driver errors at each step end in FAILED with the code; PHYS_ADDR error is survivable when the bind ack carried the address\n");
    clear_logs(); drv_init(&v, DL_STYLE2); v.err_for = DL_ATTACH_REQ; dlpi_init(&d, 0x0800, 0, 0, &CB); (void)dlpi_start(&d); run(&v, &d);
    CK(dlpi_get_state(&d) == DLS_FAILED && count_ev(DLE_FAILED) == 1 && g_ev[0].arg == DL_NOTSUPPORTED, "attach refused: FAILED(DL_NOTSUPPORTED)");
    clear_logs(); drv_init(&v, DL_STYLE1); v.err_for = DL_BIND_REQ; dlpi_init(&d, 0x0800, 0, 0, &CB); (void)dlpi_start(&d); run(&v, &d);
    CK(dlpi_get_state(&d) == DLS_FAILED, "bind refused: FAILED");
    /* FIXTURE: the live answer of the 7500 driver to the old 24-byte request (net18 c1, 2026-12-25): 00000005 00000001 00000007 00000000 */
    clear_logs(); dlpi_init(&d, 0x0800, 0, 0, &CB); (void)dlpi_start(&d);
    { const dlpi_msg *m = dlpi_out_next(&d); CK(m != NULL && r32(m->ctl, 0) == DL_INFO_REQ, "fixture: INFO_REQ first"); dlpi_out_pop(&d); }
    { uint8_t c[76]; memset(c, 0, 76); w32(c, 0, DL_INFO_ACK); w32(c, 1, 1500); w32(c, 2, 1); w32(c, 3, 8); w32(c, 4, DL_ETHER); w32(c, 8, 2); w32(c, 13, DL_STYLE1); w32(c, 15, 2); dlpi_rx(&d, c, 76, NULL, 0); }
    { const dlpi_msg *m = dlpi_out_next(&d); CK(m != NULL && r32(m->ctl, 0) == DL_BIND_REQ && m->ctl_len == 20, "fixture: BIND_REQ is the 20-byte layout");
      CK(m != NULL && real_bind_errno(m->ctl, m->ctl_len) == 0, "fixture: the real driver would accept this BIND_REQ (halfword service mode 2 at offset 12)"); dlpi_out_pop(&d); }
    { uint8_t c[16]; memset(c, 0, 16); w32(c, 0, DL_ERROR_ACK); w32(c, 1, DL_BIND_REQ); w32(c, 2, 7); w32(c, 3, 0); dlpi_rx(&d, c, 16, NULL, 0); }
    CK(dlpi_get_state(&d) == DLS_FAILED && count_ev(DLE_FAILED) == 1 && g_ev[0].arg == DL_UNSUPPORTED, "fixture: the live ERROR_ACK (BIND, errno 7) ends in FAILED(DL_UNSUPPORTED)");
    clear_logs(); drv_init(&v, DL_STYLE1); v.no_phys = 1; dlpi_init(&d, 0x0800, 0, 0, &CB); (void)dlpi_start(&d); run(&v, &d);
    CK(dlpi_get_state(&d) == DLS_IDLE && count_ev(DLE_READY) == 1, "no PHYS_ADDR support but the address came with the bind: ready");
    clear_logs(); drv_init(&v, DL_STYLE1); v.no_phys = 1; v.addr_in_bind = 0; dlpi_init(&d, 0x0800, 0, 0, &CB); (void)dlpi_start(&d); run(&v, &d);
    CK(dlpi_get_state(&d) == DLS_FAILED, "no address from anywhere: FAILED");
    clear_logs(); drv_init(&v, DL_STYLE1); v.mac_type = 0x08; dlpi_init(&d, 0x0800, 0, 0, &CB); (void)dlpi_start(&d); run(&v, &d);
    CK(dlpi_get_state(&d) == DLS_FAILED, "mac type not Ethernet: FAILED");
    clear_logs(); drv_init(&v, DL_STYLE1); v.sdu = 20; dlpi_init(&d, 0x0800, 0, 0, &CB); (void)dlpi_start(&d); run(&v, &d);
    CK(dlpi_get_state(&d) == DLS_FAILED, "max_sdu 20: FAILED");
    clear_logs(); drv_init(&v, DL_STYLE1); v.sdu = 9000; dlpi_init(&d, 0x0800, 0, 0, &CB); (void)dlpi_start(&d); run(&v, &d);
    CK(dlpi_get_state(&d) == DLS_IDLE && d.max_sdu == 1500, "max_sdu 9000 is capped to 1500");
}
static void t_link_gone(void)
{
    dlpi d; drv v; uint8_t f[100];
    printf("test 8: link lost and back; driver closed\n");
    bring_up(&d, &v, 0x0800, DL_STYLE1, 0);
    memset(f, 0, 100); f[12] = 8;
    dlpi_link_event(&d, 0);
    CK(count_ev(DLE_LINK) == 1 && dlpi_send_frame(&d, f, 100) == -1, "link down: sends refused");
    dlpi_link_event(&d, 1);
    CK(dlpi_send_frame(&d, f, 100) == 0, "link up: sends flow again");
    (void)dlpi_send_frame(&d, f, 100);
    dlpi_hangup(&d);
    CK(dlpi_get_state(&d) == DLS_GONE && count_ev(DLE_DRIVER_CLOSED) == 1 && dlpi_out_next(&d) == NULL, "hangup: GONE, queued frames dropped, nothing for the dead stream");
    CK(dlpi_send_frame(&d, f, 100) == -1 && dlpi_multi(&d, (const uint8_t *)"\x01\0\0\0\0\0", 1) == -1, "refused after the driver closed");
    { uint8_t c[8]; w32(c, 0, DL_OK_ACK); w32(c, 1, 0); dlpi_rx(&d, c, 8, NULL, 0); CK(d.s.rx_while_closed == 1, "late messages ignored"); }
    dlpi_close(&d);
    CK(dlpi_get_state(&d) == DLS_CLOSED && dlpi_out_next(&d) == NULL && count_ev(DLE_CLOSED) == 1, "close after hangup: CLOSED, sends nothing");
    dlpi_close(&d);
    CK(count_ev(DLE_CLOSED) == 1, "a second close is a no-op");
}
static void t_uderror(void)
{
    dlpi d; drv v; uint8_t c[24];
    printf("test 9: DL_UDERROR_IND becomes an event, state unchanged; short one is counted\n");
    bring_up(&d, &v, 0x0800, DL_STYLE1, 0);
    memset(c, 0, 24); w32(c, 0, DL_UDERROR_IND); w32(c, 3, 55);
    clear_logs(); dlpi_rx(&d, c, 20, NULL, 0);
    CK(count_ev(DLE_UDERROR) == 1 && g_ev[0].arg == 55 && dlpi_get_state(&d) == DLS_IDLE, "event with errno 55");
    dlpi_rx(&d, c, 12, NULL, 0); CK(count_ev(DLE_UDERROR) == 1 && d.s.rx_bad_len >= 1, "12-byte one: counted, no event");
}
static void t_close_everywhere(void)
{
    /* drive the conversation one driver answer at a time and close at every point */
    unsigned stop;
    printf("test 10: close at every state of the conversation, style 1 and 2, with and without a pending request: always CLOSED at once, teardown sent best effort\n");
    for (stop = 0; stop < 9; stop++) {
        int style;
        for (style = 0; style < 2; style++) {
            dlpi d; drv v; unsigned step = 0, g; const dlpi_msg *m; dlpi_msg cp;
            clear_logs();
            drv_init(&v, style ? DL_STYLE2 : DL_STYLE1);
            dlpi_init(&d, 0x0800, 0, 0, &CB);
            (void)dlpi_start(&d);
            for (g = 0; g < 100 && step < stop; g++) { m = dlpi_out_next(&d); if (!m) break; cp = *m; dlpi_out_pop(&d); drv_handle(&v, &d, &cp); step++; }
            { dlpi_state before = dlpi_get_state(&d); int bound_like = before == DLS_IDLE || before == DLS_BIND_PENDING; unsigned n = 0, unb = 0, det = 0;
              dlpi_close(&d);
              CK(dlpi_get_state(&d) == DLS_CLOSED, "CLOSED immediately");
              while ((m = dlpi_out_next(&d)) != NULL) { uint32_t p = r32(m->ctl, 0); if (p == DL_UNBIND_REQ) unb++; if (p == DL_DETACH_REQ) det++; n++; dlpi_out_pop(&d); }
              if (bound_like) CK(unb == 1, "bound: one UNBIND sent");
              if (before == DLS_INFO_PENDING || before == DLS_UNATTACHED) CK(unb == 0 && det == 0, "nothing to tear down before attach/bind");
              if (style && (before == DLS_IDLE)) CK(det == 1, "style 2 bound: DETACH sent as well");
              if (!style) CK(det == 0, "style 1: never a DETACH");
              CK(n <= 2u + DLPI_OUTQ, "teardown fits the ring");
            }
            /* a driver answer after close changes nothing */
            { uint8_t c[8]; w32(c, 0, DL_OK_ACK); w32(c, 1, DL_BIND_REQ); dlpi_rx(&d, c, 8, NULL, 0); CK(dlpi_get_state(&d) == DLS_CLOSED, "late answer ignored"); }
        }
    }
    /* close with the ring full of frames and a pending multicast request */
    { dlpi d; drv v; uint8_t f[100]; unsigned i, unb = 0; const dlpi_msg *m;
      bring_up(&d, &v, 0x0800, DL_STYLE1, 0); memset(f, 0, 100); f[12] = 8;
      v.silent = 1; (void)dlpi_multi(&d, (const uint8_t *)"\x01\0\x5e\0\0\1", 1);
      for (i = 0; i < 20; i++) (void)dlpi_send_frame(&d, f, 100);
      dlpi_close(&d);
      while ((m = dlpi_out_next(&d)) != NULL) { if (r32(m->ctl, 0) == DL_UNBIND_REQ) unb++; dlpi_out_pop(&d); }
      CK(dlpi_get_state(&d) == DLS_CLOSED && unb == 1, "full ring + pending request: close still gets its UNBIND through"); }
}
static void t_silence(void)
{
    dlpi d; drv v; unsigned i;
    printf("test 11: a silent driver: no timeout gives up; only the age grows; close works\n");
    bring_up(&d, &v, 0x0800, DL_STYLE1, 0); /* conversation completed; restart with silence */
    clear_logs(); drv_init(&v, DL_STYLE1); v.silent = 1; dlpi_init(&d, 0x0800, 0, 0, &CB); (void)dlpi_start(&d); run(&v, &d);
    for (i = 0; i < 1000; i++) dlpi_age(&d, 3600000u);
    CK(dlpi_get_state(&d) == DLS_INFO_PENDING && d.pend_age_ms > 0 && count_ev(DLE_FAILED) == 0, "still INFO_PENDING after 1000 hours, no FAILED");
    /* the answer arrives at last */
    { drv ok; drv_init(&ok, DL_STYLE1); { uint8_t c[76]; mk_info_ack(c, &ok); dlpi_rx(&d, c, 76, NULL, 0); } run(&ok, &d);
      CK(dlpi_get_state(&d) == DLS_IDLE && count_ev(DLE_READY) == 1, "a very late answer is still taken"); }
    dlpi_close(&d);
    CK(dlpi_get_state(&d) == DLS_CLOSED, "close");
}
static void t_order(void)
{
    dlpi d; drv v; uint8_t c[80]; uint32_t l;
    printf("test 12: answers out of order, duplicated, for requests never made\n");
    clear_logs(); drv_init(&v, DL_STYLE1); dlpi_init(&d, 0x0800, 0, 0, &CB);
    mk_bind_ack(c, 0x0800, &v, &l); dlpi_rx(&d, c, l, NULL, 0);
    CK(dlpi_get_state(&d) == DLS_CLOSED && d.s.rx_while_closed == 1, "before start: ignored");
    (void)dlpi_start(&d);
    mk_bind_ack(c, 0x0800, &v, &l); dlpi_rx(&d, c, l, NULL, 0);
    CK(dlpi_get_state(&d) == DLS_INFO_PENDING && d.s.rx_stray_ack == 1, "a BIND_ACK while waiting for the INFO_ACK: stray, state unchanged");
    reply_ok(&d, DL_BIND_REQ); CK(d.s.rx_stray_ack == 2, "OK_ACK for another primitive: stray");
    reply_err(&d, DL_BIND_REQ, 3); CK(d.s.rx_stray_ack == 3 && dlpi_get_state(&d) == DLS_INFO_PENDING, "ERROR_ACK for another primitive: stray");
    mk_info_ack(c, &v); dlpi_rx(&d, c, 76, NULL, 0);
    mk_info_ack(c, &v); dlpi_rx(&d, c, 76, NULL, 0);
    CK(d.s.rx_stray_ack == 4 && dlpi_get_state(&d) == DLS_BIND_PENDING, "a duplicated INFO_ACK: second one stray");
    mk_bind_ack(c, 0x0806, &v, &l); dlpi_rx(&d, c, l, NULL, 0);
    CK(dlpi_get_state(&d) == DLS_FAILED && d.fail_code == DL_BADSAP, "BIND_ACK for another SAP: FAILED(DL_BADSAP)");
}
static void t_truncated(void)
{
    /* every answer cut at every length: never a crash, never an out-of-bounds read (SAN), the state stays a valid one, and a short answer never advances */
    unsigned prim_i, cut;
    static const uint32_t prims[] = { DL_INFO_ACK, DL_BIND_ACK, DL_OK_ACK, DL_ERROR_ACK, DL_PHYS_ADDR_ACK, DL_UNITDATA_IND, DL_UDERROR_IND, 0x7777u };
    printf("test 13: hostile: every primitive cut at every length, huge offsets and lengths\n");
    for (prim_i = 0; prim_i < sizeof prims / sizeof prims[0]; prim_i++) {
        for (cut = 0; cut <= 80; cut++) {
            dlpi d; drv v; uint8_t c[80], pay[64]; unsigned phase;
            for (phase = 0; phase < 3; phase++) {
                clear_logs(); drv_init(&v, DL_STYLE1); dlpi_init(&d, 0x0800, 0, 0, &CB);
                (void)dlpi_start(&d);
                if (phase >= 1) { dlpi_msg m = *dlpi_out_next(&d); dlpi_out_pop(&d); drv_handle(&v, &d, &m); }          /* INFO answered: BIND pending */
                if (phase >= 2) { dlpi_msg m = *dlpi_out_next(&d); dlpi_out_pop(&d); drv_handle(&v, &d, &m); }          /* BIND answered: PHYS pending (or idle) */
                memset(c, 0xFF, sizeof c); memset(pay, 1, sizeof pay);
                w32(c, 0, prims[prim_i]);
                if (prims[prim_i] == DL_INFO_ACK) { mk_info_ack(c, &v); }
                if (prims[prim_i] == DL_OK_ACK) { w32(c, 1, DL_BIND_REQ); }
                dlpi_rx(&d, c, cut, pay, 64);
                CK((int)dlpi_get_state(&d) >= 0 && (int)dlpi_get_state(&d) <= (int)DLS_GONE, "state is a valid one");
                { unsigned guard; for (guard = 0; guard < 20 && dlpi_out_next(&d); guard++) dlpi_out_pop(&d); }
                dlpi_close(&d);
                CK(dlpi_get_state(&d) == DLS_CLOSED, "closes after hostile input");
            }
        }
    }
    { dlpi d; drv v; uint8_t c[80]; uint32_t l;
      bring_up(&d, &v, 0x0800, DL_STYLE1, 0);
      mk_ud_ind(c, 0x0800, v.mac, v.mac, &l); w32(c, 2, 0xFFFFFFF0u); w32(c, 1, 0x20u); dlpi_rx(&d, c, l, c, 40);       /* offset + length wraps in 32 bit */
      mk_ud_ind(c, 0x0800, v.mac, v.mac, &l); w32(c, 4, 0xFFFFFFFFu); dlpi_rx(&d, c, l, c, 40);
      CK(g_nfr == 0 && d.s.rx_bad_off >= 2, "wrapping offset + length: dropped and counted");
      memset(c, 0, 80); w32(c, 0, 0xFFFFFFFFu); dlpi_rx(&d, c, 80, NULL, 0); w32(c, 0, 0x100u); dlpi_rx(&d, c, 80, NULL, 0);
      CK(d.s.rx_unknown_prim == 2, "unknown primitives counted, ignored"); }
}
static uint32_t rng_state = 12345u;
static uint32_t rnd(void) { rng_state = rng_state * 1664525u + 1013904223u; return rng_state >> 8; }
static void t_fuzz(void)
{
    unsigned it;
    printf("test 14: seeded random messages (valid prefix + garbage) against every state; invariants: valid state, ring bounded, close always works\n");
    for (it = 0; it < 3000; it++) {
        dlpi d; drv v; unsigned k, n;
        clear_logs(); drv_init(&v, (rnd() & 1) ? DL_STYLE1 : DL_STYLE2); dlpi_init(&d, (rnd() & 1) ? 0x0800 : 0x0806, 0, 0, &CB);
        (void)dlpi_start(&d);
        n = rnd() % 30;
        for (k = 0; k < n; k++) {
            uint8_t c[96], pay[1600]; uint32_t len = rnd() % 97, dl = rnd() % 1700, i, sel = rnd() % 10;
            for (i = 0; i < 96; i++) c[i] = (uint8_t)rnd();
            for (i = 0; i < 1600; i++) pay[i] = (uint8_t)i;
            if (sel < 6) { static const uint32_t p[] = { DL_INFO_ACK, DL_BIND_ACK, DL_OK_ACK, DL_ERROR_ACK, DL_PHYS_ADDR_ACK, DL_UNITDATA_IND }; w32(c, 0, p[rnd() % 6]); if (rnd() & 1) w32(c, 1, DL_BIND_REQ + (rnd() % 4)); }
            if (sel == 6) { const dlpi_msg *m = dlpi_out_next(&d); if (m) { dlpi_msg cp = *m; dlpi_out_pop(&d); drv_handle(&v, &d, &cp); } continue; }
            if (sel == 7) { (void)dlpi_send_frame(&d, pay, 14 + rnd() % 1600); continue; }
            if (sel == 8) { uint8_t mc[6] = { 1, 2, 3, 4, 5, 6 }; (void)dlpi_multi(&d, mc, (int)(rnd() & 1)); continue; }
            if (sel == 9 && (rnd() % 8) == 0) dlpi_link_event(&d, (int)(rnd() & 1));
            dlpi_rx(&d, c, len, pay, dl);
            CK((int)dlpi_get_state(&d) <= (int)DLS_GONE, "valid state");
            if (d.qn > DLPI_OUTQ + 2) { CK(0, "ring overflow"); break; }
        }
        dlpi_close(&d);
        if (dlpi_get_state(&d) != DLS_CLOSED) CK(0, "close failed");
    }
    CK(1, "fuzz done");
}

/* 7100 driver as met live (net21 c2/d2): INFO_ACK, BIND_ACK and PHYS_ADDR_ACK all carry the station address 00:00:00:00:00:00 (the emulator's AMIC address ROM read 0).
 * The interface must NOT come up, the reason must be named, and no frame may leave. An optional ENABMULTI refusal must not stop an instance that has a real address. */
static void t_zero_mac_7100(void)
{
    dlpi d; drv v; uint8_t f[60];
    printf("test 15: zero station address everywhere: instance FAILED with the reason 'no usable station address', never READY, no frame sent; refused ENABMULTI is harmless\n");
    clear_logs(); drv_init(&v, DL_STYLE1); memset(v.mac, 0, 6);
    dlpi_init(&d, 0x0800, 0, 0, &CB); CK(dlpi_start(&d) == 0, "start"); run(&v, &d);
    CK(dlpi_get_state(&d) == DLS_FAILED && d.fail_code == DL_BADADDR, "FAILED with DL_BADADDR");
    CK(d.fail_why == DLW_NO_STATION_ADDR, "the reason is 'no station address' (not a generic refusal)");
    CK((d.zero_mac_seen & 2u) && (d.zero_mac_seen & 4u), "both the BIND_ACK and the PHYS_ADDR_ACK address were seen as all-zero");
    CK(count_ev(DLE_READY) == 0 && count_ev(DLE_FAILED) == 1, "no READY event, one FAILED event");
    memset(f, 0, sizeof f); f[12] = 0x08;
    CK(dlpi_send_frame(&d, f, 60) < 0, "no frame is accepted");
    CK(strstr(dlpi_why_text(d.fail_why), "NOT brought up") != NULL, "the log text says the interface is not brought up");
    /* the driver answers PHYS_ADDR_REQ with an error and no address before: named differently */
    clear_logs(); drv_init(&v, DL_STYLE1); v.addr_in_bind = 0; v.no_phys = 1;
    dlpi_init(&d, 0x0800, 0, 0, &CB); (void)dlpi_start(&d); run(&v, &d);
    CK(dlpi_get_state(&d) == DLS_FAILED && d.fail_why == DLW_PHYS_ADDR_REFUSED, "PHYS_ADDR_REQ refused without any address: named");
    /* a real address, ENABMULTI refused: still READY */
    clear_logs(); drv_init(&v, DL_STYLE1); v.err_for = DL_ENABMULTI_REQ;
    dlpi_init(&d, 0x0800, 0, 0, &CB); (void)dlpi_start(&d); run(&v, &d);
    { static const uint8_t mc[6] = { 0x01, 0x00, 0x5E, 0x00, 0x00, 0x01 }; CK(dlpi_multi(&d, mc, 1) == 0, "multicast request accepted"); run(&v, &d); }
    CK(dlpi_get_state(&d) == DLS_IDLE && count_ev(DLE_READY) == 1 && d.fail_why == DLW_NONE, "an optional step refused: instance stays up");
}
int main(void)
{
    t_style1(); t_live_info_ack(); t_live_info_ack_7100(); t_style2(); t_two_saps(); t_send(); t_recv(); t_multi(); t_errors(); t_link_gone(); t_uderror(); t_close_everywhere(); t_silence(); t_order(); t_truncated(); t_fuzz(); t_zero_mac_7100();
    printf("\n%d checks, %d failed\n", g_pass + g_fail, g_fail);
    return g_fail ? 1 : 0;
}
