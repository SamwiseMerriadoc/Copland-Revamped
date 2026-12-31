/* dlpi.c - see dlpi.h. Pure state machine; freestanding C99. */
#include "dlpi.h"

#define NOPEND 0xFFFFFFFFu
#define QN (DLPI_OUTQ + 2u)

static void cp(void *dst, const void *src, size_t n)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    while (n--) *d++ = *s++;
}
static void zero(void *p, size_t n) { uint8_t *b = (uint8_t *)p; while (n--) *b++ = 0; }

/* control words are 32 bit in NATIVE order (A1) */
static int get32(const uint8_t *c, uint32_t len, unsigned idx, uint32_t *v)
{
    if ((uint32_t)idx * 4u + 4u > len) return 0;
    cp(v, c + idx * 4u, 4);
    return 1;
}
static void put32(uint8_t *c, unsigned idx, uint32_t v) { cp(c + idx * 4u, &v, 4); }
static int in_range(uint32_t off, uint32_t n, uint32_t len) { return off <= len && n <= len - off; }

void dlpi_init(dlpi *d, uint32_t sap, uint32_t ppa, int force_style, const dlpi_cb *cb)
{
    zero(d, sizeof *d);
    d->st = DLS_CLOSED;
    d->sap = sap;
    d->ppa = ppa;
    d->force_style = force_style;
    d->pend = NOPEND;
    d->link_up = 1;
    d->max_sdu = 1500u;
    if (cb) d->cb = *cb;
}

const char *dlpi_why_text(dlpi_why w)
{
    switch (w) {
    case DLW_NO_STATION_ADDR:      return "no usable station address (the driver gave only an all-zero or invalid one): the interface is NOT brought up";
    case DLW_PHYS_ADDR_REFUSED:    return "the driver refused DL_PHYS_ADDR_REQ and no address came with INFO_ACK or BIND_ACK: the interface is NOT brought up";
    case DLW_OTHER:                return "the driver refused a required step";
    default:                       return "";
    }
}

const char *dlpi_state_name(dlpi_state s)
{
    switch (s) {
    case DLS_CLOSED: return "CLOSED";
    case DLS_INFO_PENDING: return "INFO_PENDING";
    case DLS_UNATTACHED: return "UNATTACHED";
    case DLS_ATTACH_PENDING: return "ATTACH_PENDING";
    case DLS_UNBOUND: return "UNBOUND";
    case DLS_BIND_PENDING: return "BIND_PENDING";
    case DLS_IDLE: return "IDLE";
    case DLS_UNBIND_PENDING: return "UNBIND_PENDING";
    case DLS_DETACH_PENDING: return "DETACH_PENDING";
    case DLS_FAILED: return "FAILED";
    case DLS_GONE: return "GONE";
    }
    return "?";
}
dlpi_state dlpi_get_state(const dlpi *d) { return d->st; }

static void event(dlpi *d, dlpi_evt e, uint32_t arg)
{
    if (d->cb.on_event) d->cb.on_event(d->cb.ctx, e, arg, d->have_mac ? d->mac : NULL);
}

/* ---- the outgoing ring ---- */
static dlpi_msg *enq(dlpi *d, uint32_t ctl_len, int reserved_ok)
{
    dlpi_msg *m;
    unsigned lim = reserved_ok ? QN : DLPI_OUTQ;
    if (d->qn >= lim) return NULL;
    m = &d->q[(d->qh + d->qn) % QN];
    d->qn++;
    zero(m->ctl, sizeof m->ctl);
    m->ctl_len = ctl_len;
    m->data_len = 0;
    return m;
}
const dlpi_msg *dlpi_out_next(dlpi *d) { return d->qn ? &d->q[d->qh] : NULL; }
void dlpi_out_pop(dlpi *d)
{
    if (d->qn) { d->qh = (d->qh + 1u) % QN; d->qn--; }
}

static int send_simple(dlpi *d, uint32_t prim, uint32_t size, uint32_t arg1, int has_arg, int reserved_ok)
{
    dlpi_msg *m = enq(d, size, reserved_ok);
    if (!m) return -1;
    put32(m->ctl, 0, prim);
    if (has_arg) put32(m->ctl, 1, arg1);
    return 0;
}
static void set_pend(dlpi *d, uint32_t prim) { d->pend = prim; d->pend_age_ms = 0; }

static void fail_why(dlpi *d, uint32_t code, dlpi_why why);
static void fail(dlpi *d, uint32_t code) { fail_why(d, code, DLW_OTHER); }
static void fail_why(dlpi *d, uint32_t code, dlpi_why why)
{
    d->st = DLS_FAILED;
    d->fail_code = code;
    d->fail_why = why;
    d->pend = NOPEND;
    event(d, DLE_FAILED, code);
}

static int send_bind(dlpi *d)
{
    dlpi_msg *m = enq(d, DLPI_SZ_BIND_REQ, 0);
    if (!m) return -1;
    put32(m->ctl, 0, DL_BIND_REQ);
    put32(m->ctl, 1, d->sap);
    put32(m->ctl, 2, 0);                   /* max_conind */
    /* bytes 12..15: dl_service_mode and dl_conn_mgmt are 16-bit fields in this DLPI (VERIFIED: the 7500 driver reads a halfword at offset 12 and wants 2) */
    m->ctl[12] = 0; m->ctl[13] = 0; m->ctl[14] = 0; m->ctl[15] = 0;
    {
        uint16_t mode = (uint16_t)DL_CLDLS;            /* connectionless; native byte order, big endian on the PowerPC */
        cp(m->ctl + 12, &mode, 2);
    }
    put32(m->ctl, 4, 0);                   /* xidtest_flg at offset 16 (Apple sends 3 = auto XID + auto TEST; we want neither) */
    set_pend(d, DL_BIND_REQ);
    d->st = DLS_BIND_PENDING;
    return 0;
}

static void start_multi(dlpi *d)
{
    dlpi_msg *m;
    unsigned i;
    if (d->pend != NOPEND || d->st != DLS_IDLE || d->nreq == 0 || !d->ready_sent) return;
    m = enq(d, DLPI_SZ_MULTI_REQ + 6u, 0);
    if (!m) return;
    put32(m->ctl, 0, d->reqq[0].on ? DL_ENABMULTI_REQ : DL_DISABMULTI_REQ);
    put32(m->ctl, 1, 6);
    put32(m->ctl, 2, DLPI_SZ_MULTI_REQ);
    cp(m->ctl + DLPI_SZ_MULTI_REQ, d->reqq[0].mac, 6);
    set_pend(d, d->reqq[0].on ? DL_ENABMULTI_REQ : DL_DISABMULTI_REQ);
    for (i = 1; i < d->nreq; i++) d->reqq[i - 1] = d->reqq[i];
    d->nreq--;
}

/* what to do next when no request is pending */
static void advance(dlpi *d)
{
    if (d->pend != NOPEND) return;
    switch (d->st) {
    case DLS_UNATTACHED:
        if (send_simple(d, DL_ATTACH_REQ, DLPI_SZ_ATTACH_REQ, d->ppa, 1, 0) == 0) { set_pend(d, DL_ATTACH_REQ); d->st = DLS_ATTACH_PENDING; }
        break;
    case DLS_UNBOUND:
        (void)send_bind(d);
        break;
    case DLS_IDLE:
        if (!d->have_mac) {
            if (send_simple(d, DL_PHYS_ADDR_REQ, DLPI_SZ_PHYS_ADDR_REQ, DL_CURR_PHYS_ADDR, 1, 0) == 0) set_pend(d, DL_PHYS_ADDR_REQ);
        } else if (!d->ready_sent) {
            d->ready_sent = 1;
            event(d, DLE_READY, 0);
        }
        if (d->pend == NOPEND) start_multi(d);
        break;
    default:
        break;
    }
}

int dlpi_start(dlpi *d)
{
    if (d->st != DLS_CLOSED) return -1;
    if (send_simple(d, DL_INFO_REQ, DLPI_SZ_INFO_REQ, 0, 0, 0) != 0) return -1;
    set_pend(d, DL_INFO_REQ);
    d->st = DLS_INFO_PENDING;
    return 0;
}

static int valid_station(const uint8_t *m)
{
    unsigned i, z = 1;
    for (i = 0; i < 6; i++) if (m[i]) z = 0;
    return !z && !(m[0] & 1u);
}

static void on_info_ack(dlpi *d, const uint8_t *c, uint32_t n)
{
    uint32_t mtype, style, sdu;
    if (d->pend != DL_INFO_REQ || d->st != DLS_INFO_PENDING) { d->s.rx_stray_ack++; return; }
    if (n < DLPI_SZ_INFO_ACK) { d->s.rx_bad_len++; return; }          /* keep waiting for a proper answer */
    (void)get32(c, n, 4, &mtype);
    (void)get32(c, n, 13, &style);
    (void)get32(c, n, 1, &sdu);
    if (mtype != DL_ETHER) { fail(d, DL_NOTSUPPORTED); return; }
    if (sdu != 0u && sdu < 46u) { fail(d, DL_NOTSUPPORTED); return; }
    d->max_sdu = (sdu == 0u || sdu > 1500u) ? 1500u : sdu;
    if (d->force_style) style = (uint32_t)d->force_style;
    if (style != DL_STYLE1 && style != DL_STYLE2) { fail(d, DL_NOTSUPPORTED); return; }
    d->style = style;
    d->pend = NOPEND;
    d->st = style == DL_STYLE2 ? DLS_UNATTACHED : DLS_UNBOUND;
    advance(d);
}

static void on_ok_ack(dlpi *d, const uint8_t *c, uint32_t n)
{
    uint32_t cor;
    if (!get32(c, n, 1, &cor) || n < DLPI_SZ_OK_ACK) { d->s.rx_bad_len++; return; }
    if (cor != d->pend) { d->s.rx_stray_ack++; return; }
    d->pend = NOPEND;
    if (cor == DL_ATTACH_REQ) { d->attached = 1; d->st = DLS_UNBOUND; }
    else if (cor == DL_ENABMULTI_REQ || cor == DL_DISABMULTI_REQ) event(d, DLE_MULTI_DONE, 1);
    else if (cor == DL_UNBIND_REQ) { d->bound = 0; d->st = DLS_UNBOUND; }
    else if (cor == DL_DETACH_REQ) { d->attached = 0; d->st = DLS_UNATTACHED; }
    advance(d);
}

static void on_error_ack(dlpi *d, const uint8_t *c, uint32_t n)
{
    uint32_t ep, code, unx;
    if (n < DLPI_SZ_ERROR_ACK || !get32(c, n, 1, &ep) || !get32(c, n, 2, &code) || !get32(c, n, 3, &unx)) { d->s.rx_bad_len++; return; }
    if (ep != d->pend) { d->s.rx_stray_ack++; return; }
    d->s.errors_acked++;
    d->pend = NOPEND;
    if (ep == DL_ENABMULTI_REQ || ep == DL_DISABMULTI_REQ) { event(d, DLE_MULTI_DONE, 0); advance(d); return; }
    if (ep == DL_PHYS_ADDR_REQ && d->have_mac) { advance(d); return; }
    if (ep == DL_PHYS_ADDR_REQ) fail_why(d, DL_BADADDR, DLW_PHYS_ADDR_REFUSED);
    else fail(d, code);
}

static void on_bind_ack(dlpi *d, const uint8_t *c, uint32_t n)
{
    uint32_t sap, alen, aoff;
    if (d->pend != DL_BIND_REQ || d->st != DLS_BIND_PENDING) { d->s.rx_stray_ack++; return; }
    if (n < DLPI_SZ_BIND_ACK) { d->s.rx_bad_len++; return; }
    (void)get32(c, n, 1, &sap); (void)get32(c, n, 2, &alen); (void)get32(c, n, 3, &aoff);
    if (sap != d->sap) { d->s.rx_wrong_sap++; fail(d, DL_BADSAP); return; }
    if (alen >= 6u) {
        if (!in_range(aoff, alen, n)) d->s.rx_bad_off++;
        else if (valid_station(c + aoff)) { cp(d->mac, c + aoff, 6); d->have_mac = 1; d->mac_from_bind = 1; }
        else d->zero_mac_seen |= 2u;
    }
    d->pend = NOPEND;
    d->bound = 1;
    d->st = DLS_IDLE;
    advance(d);
}

static void on_phys_ack(dlpi *d, const uint8_t *c, uint32_t n)
{
    uint32_t alen, aoff;
    if (d->pend != DL_PHYS_ADDR_REQ) { d->s.rx_stray_ack++; return; }
    if (n < DLPI_SZ_PHYS_ADDR_ACK) { d->s.rx_bad_len++; return; }
    (void)get32(c, n, 1, &alen); (void)get32(c, n, 2, &aoff);
    d->pend = NOPEND;
    if (alen != 6u || !in_range(aoff, 6, n)) { d->s.rx_bad_off++; if (!d->have_mac) { fail_why(d, DL_BADADDR, DLW_NO_STATION_ADDR); return; } }
    else if (valid_station(c + aoff)) { cp(d->mac, c + aoff, 6); d->have_mac = 1; }
    else if (!d->have_mac) { d->zero_mac_seen |= 4u; fail_why(d, DL_BADADDR, DLW_NO_STATION_ADDR); return; }
    advance(d);
}

static void on_unitdata_ind(dlpi *d, const uint8_t *c, uint32_t n, const uint8_t *data, uint32_t dn)
{
    uint32_t dl, doff, sl, soff;
    uint8_t f[DLPI_MAX_FRAME];
    if (d->st != DLS_IDLE || !d->ready_sent) { d->s.rx_dropped++; return; }
    if (n < DLPI_SZ_UNITDATA_IND) { d->s.rx_bad_len++; return; }
    (void)get32(c, n, 1, &dl); (void)get32(c, n, 2, &doff); (void)get32(c, n, 3, &sl); (void)get32(c, n, 4, &soff);
    if (dl < 6u || sl < 6u || !in_range(doff, dl, n) || !in_range(soff, sl, n)) { d->s.rx_bad_off++; return; }
    /* the driver files the frame by the stream's bound SAP itself. In an address of length 8 or 13 it writes a payload BYTE / an 802.2 SAP into the two SAP bytes (drv_gc 62a8),
     * not an ethertype: only a value that IS an ethertype (>= 1501) and differs from ours counts as a wrong SAP */
    if (dl >= 8u) {
        uint32_t as = ((uint32_t)c[doff + 6] << 8) | c[doff + 7];
        if (as >= 1501u && as != d->sap) { d->s.rx_wrong_sap++; return; }
    }
    if (data == NULL || dn == 0u || dn > d->max_sdu) { d->s.rx_bad_len++; return; }
    cp(f, c + doff, 6);                                /* destination */
    cp(f + 6, c + soff, 6);                            /* source */
    f[12] = (uint8_t)(d->sap >> 8); f[13] = (uint8_t)d->sap;
    cp(f + 14, data, dn);
    d->s.rx_frames++;
    if (d->cb.on_frame) d->cb.on_frame(d->cb.ctx, f, 14u + dn);
}

void dlpi_rx(dlpi *d, const uint8_t *ctl, uint32_t ctl_len, const uint8_t *data, uint32_t data_len)
{
    uint32_t prim;
    if (d->st == DLS_CLOSED || d->st == DLS_GONE) { d->s.rx_while_closed++; return; }
    if (ctl == NULL || !get32(ctl, ctl_len, 0, &prim)) { d->s.rx_bad_len++; return; }
    switch (prim) {
    case DL_INFO_ACK: on_info_ack(d, ctl, ctl_len); break;
    case DL_OK_ACK: on_ok_ack(d, ctl, ctl_len); break;
    case DL_ERROR_ACK: on_error_ack(d, ctl, ctl_len); break;
    case DL_BIND_ACK: on_bind_ack(d, ctl, ctl_len); break;
    case DL_PHYS_ADDR_ACK: on_phys_ack(d, ctl, ctl_len); break;
    case DL_UNITDATA_IND: on_unitdata_ind(d, ctl, ctl_len, data, data_len); break;
    case DL_UDERROR_IND: {
        uint32_t unx;
        if (ctl_len < DLPI_SZ_UDERROR_IND || !get32(ctl, ctl_len, 3, &unx)) { d->s.rx_bad_len++; break; }
        event(d, DLE_UDERROR, unx);
        break; }
    default: d->s.rx_unknown_prim++; break;
    }
}

void dlpi_hangup(dlpi *d)
{
    if (d->st == DLS_CLOSED || d->st == DLS_GONE) return;
    d->st = DLS_GONE;
    d->pend = NOPEND;
    d->nreq = 0;
    d->qn = 0;
    event(d, DLE_DRIVER_CLOSED, 0);
}

void dlpi_link_event(dlpi *d, int up)
{
    if (d->st == DLS_CLOSED || d->st == DLS_GONE) return;
    d->link_up = up != 0;
    event(d, DLE_LINK, (uint32_t)(up != 0));
}

int dlpi_send_frame(dlpi *d, const uint8_t *f, uint32_t len)
{
    dlpi_msg *m;
    if (d->st != DLS_IDLE || !d->ready_sent || !d->link_up) { d->s.tx_refused++; return -1; }
    if (f == NULL || len < 14u || len > DLPI_MAX_FRAME || len - 14u > d->max_sdu || (((uint32_t)f[12] << 8) | f[13]) != d->sap) { d->s.tx_refused++; return -2; }
    m = enq(d, 28u, 0);
    if (!m) { d->s.tx_dropped++; return -3; }
    put32(m->ctl, 0, DL_UNITDATA_REQ);
    put32(m->ctl, 1, 8);                      /* dest_addr_length: MAC + SAP (A2) */
    put32(m->ctl, 2, DLPI_SZ_UNITDATA_REQ);   /* dest_addr_offset */
    put32(m->ctl, 3, 0); put32(m->ctl, 4, 0);  /* priority min/max */
    cp(m->ctl + DLPI_SZ_UNITDATA_REQ, f, 6);
    m->ctl[DLPI_SZ_UNITDATA_REQ + 6] = f[12]; m->ctl[DLPI_SZ_UNITDATA_REQ + 7] = f[13];
    cp(m->data, f + 14, len - 14u);
    m->data_len = len - 14u;
    d->s.tx_frames++;
    return 0;
}

int dlpi_multi(dlpi *d, const uint8_t mac6[6], int on)
{
    if (d->st == DLS_CLOSED || d->st == DLS_GONE || d->st == DLS_FAILED) return -1;
    if (!(mac6[0] & 1u)) return -2;
    if (d->nreq >= DLPI_REQQ) return -3;
    cp(d->reqq[d->nreq].mac, mac6, 6);
    d->reqq[d->nreq].on = on != 0;
    d->nreq++;
    start_multi(d);
    return 0;
}

void dlpi_close(dlpi *d)
{
    unsigned i, keep = 0;
    int was_gone = d->st == DLS_GONE, was_closed = d->st == DLS_CLOSED;
    int need_unbind, need_detach;
    if (was_closed) return;
    need_unbind = !was_gone && (d->st == DLS_BIND_PENDING || d->st == DLS_IDLE || d->st == DLS_UNBIND_PENDING || d->bound);
    need_detach = !was_gone && d->style == DL_STYLE2 && (d->attached || d->st == DLS_ATTACH_PENDING || d->st == DLS_UNBIND_PENDING || d->st == DLS_DETACH_PENDING);
    /* unsent frames are of no use any more; control messages stay in their order */
    for (i = 0; i < d->qn; i++) {
        dlpi_msg *m = &d->q[(d->qh + i) % QN];
        uint32_t p;
        if (get32(m->ctl, m->ctl_len, 0, &p) && p != DL_UNITDATA_REQ) {
            if (keep != i) d->q[(d->qh + keep) % QN] = *m;
            keep++;
        }
    }
    d->qn = was_gone ? 0u : keep;
    if (!was_gone) {
        while (d->qn + (unsigned)need_unbind + (unsigned)need_detach > QN) { d->qh = (d->qh + 1u) % QN; d->qn--; }
        if (need_unbind) (void)send_simple(d, DL_UNBIND_REQ, DLPI_SZ_UNBIND_REQ, 0, 0, 1);
        if (need_detach) (void)send_simple(d, DL_DETACH_REQ, DLPI_SZ_DETACH_REQ, 0, 0, 1);
    }
    d->pend = NOPEND;
    d->nreq = 0;
    d->st = DLS_CLOSED;
    d->bound = d->attached = 0;
    event(d, DLE_CLOSED, 0);
}

void dlpi_age(dlpi *d, uint32_t ms) { if (d->pend != NOPEND) d->pend_age_ms += ms; }
