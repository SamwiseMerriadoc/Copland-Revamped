/*
 * join_tests.c -- the JOIN on the host (round 8): module link glue (ethlink) <-> DLPI state machines <-> a DRIVER MODEL <-> the AF_UNIX link <-> tcp_partner.
 *   NetStack (the guest's lwIP) runs here; its frames go out through ethlink -> dlpi -> UNITDATA_REQ -> the driver model -> one datagram on the AF_UNIX
 *   socket; the closed-test peer (tcp_partner: ARP, DHCP, DNS, TCP/UDP echo) answers the same way back. No Open Transport call anywhere.
 * Checks: the address comes by DHCP; the computer's name is NEVER sent (no option 12 / 81 in any frame leaving, IFACE_SET carries the 6-byte address only);
 * DNS answer; UDP echo; TCP echo of 20000 bytes; every message to the driver parsed by the model's own bounds checks; close at the end sends UNBIND.
 * Needs the partner running at PEER (started by the Makefile target, inside `unshare -rn`).
 *   join_tests PEER_SOCKET OWN_SOCKET
 */
#include "../stack/ethdrv.h"
#include "../wire/dhcp_scan.h"
#include "../wire/partner_io.h"
#include "ethlink.h"
#include "../dlpi/real_driver.h"

static int w32(uint8_t *c, unsigned i, uint32_t v) { memcpy(c + 4u * i, &v, 4); return 0; }
static uint32_t r32(const uint8_t *c, unsigned i) { uint32_t v; memcpy(&v, c + 4u * i, 4); return v; }

static const uint8_t DRV_MAC[6] = { 0x02, 0, 0, 0, 0, 0x50 };
static const char *g_peer, *g_own;
static int g_fd;
static ethlink g_el;
static unsigned g_release_seen;
static unsigned g_bad_msgs, g_ud_out, g_ud_in, g_iface_set_len = 999, g_iface_set_n, g_opt_bad, g_dhcp_seen;
static uint32_t g_last_prim[2];
static uint32_t g_prims[2][64]; static unsigned g_nprims[2];
static uint8_t g_attached[2], g_bound[2];
static uint32_t g_bound_sap[2];

/* ---- the NetStack side ---- */
static int ns_submit_env(void *ctx, uint16_t type, uint32_t a0, uint32_t a1, uint32_t a2, uint32_t a3, const void *pl, uint32_t n)
{
    (void)ctx;
    if (type == NS_REQ_FRAME_IN) return eth_frame_in((const uint8_t *)pl, n);
    if (type == NS_REQ_IFACE_SET) { g_iface_set_len = n; g_iface_set_n++; }
    return eth_rq(type, a0, a1, a2, a3, pl, n);
}
static void sink_frame_out(const uint8_t *f, unsigned n) { (void)ethl_frame_out(&g_el, f, n); }

/* ---- the driver model: one per DLPI instance ---- */
static void reply_ok(dlpi *d, uint32_t prim) { uint8_t c[8]; w32(c, 0, DL_OK_ACK); w32(c, 1, prim); dlpi_rx(d, c, 8, NULL, 0); }
static void drv_handle(int which, dlpi *d, const dlpi_msg *m)
{
    uint8_t c[80];
    uint32_t p;
    if (m->ctl_len < 4) { g_bad_msgs++; return; }
    p = r32(m->ctl, 0);
    g_last_prim[which] = p;
    if (g_nprims[which] < 64) g_prims[which][g_nprims[which]++] = p;
    switch (p) {
    case DL_INFO_REQ:
        if (m->ctl_len != DLPI_SZ_INFO_REQ) g_bad_msgs++;
        memset(c, 0, 76); w32(c, 0, DL_INFO_ACK); w32(c, 1, 1500); w32(c, 2, 46); w32(c, 3, 8); w32(c, 4, DL_ETHER); w32(c, 7, (uint32_t)-2); w32(c, 8, DL_CLDLS); w32(c, 13, DL_STYLE1);
        dlpi_rx(d, c, 76, NULL, 0); break;
    case DL_BIND_REQ:
        { unsigned re = real_bind_errno(m->ctl, m->ctl_len); if (re) { g_bad_msgs++; memset(c, 0, 16); w32(c, 0, DL_ERROR_ACK); w32(c, 1, p); w32(c, 2, re); dlpi_rx(d, c, 16, NULL, 0); break; } }
        g_bound[which] = 1; g_bound_sap[which] = r32(m->ctl, 1);
        memset(c, 0, 40); w32(c, 0, DL_BIND_ACK); w32(c, 1, g_bound_sap[which]); w32(c, 2, 8); w32(c, 3, 24);
        memcpy(c + 24, DRV_MAC, 6); c[30] = (uint8_t)(g_bound_sap[which] >> 8); c[31] = (uint8_t)g_bound_sap[which];
        dlpi_rx(d, c, 32, NULL, 0); break;
    case DL_UNBIND_REQ: g_bound[which] = 0; reply_ok(d, p); break;
    case DL_UNITDATA_REQ: {
        uint32_t l, o;
        uint8_t fr[1600];
        if (m->ctl_len < 20) { g_bad_msgs++; break; }
        l = r32(m->ctl, 1); o = r32(m->ctl, 2);
        if (l != 8 || o > m->ctl_len || l > m->ctl_len - o || m->data_len > 1500) { g_bad_msgs++; break; }
        if (!g_bound[which] || (((uint32_t)m->ctl[o + 6] << 8) | m->ctl[o + 7]) != g_bound_sap[which]) { g_bad_msgs++; break; }
        memcpy(fr, m->ctl + o, 6); memcpy(fr + 6, DRV_MAC, 6); fr[12] = m->ctl[o + 6]; fr[13] = m->ctl[o + 7]; memcpy(fr + 14, m->data, m->data_len);
        if (m->data_len + 14u < 60u) { memset(fr + 14 + m->data_len, 0, 60u - 14u - m->data_len); (void)pio_send(g_fd, g_peer, fr, 60u); }
        else (void)pio_send(g_fd, g_peer, fr, 14u + m->data_len);
        g_ud_out++;
        { int o2 = dhcp_scan_opts(fr, 14u + m->data_len); if (o2 >= 0) { g_dhcp_seen++; if (o2 & 3) g_opt_bad++; if (dhcp_scan_type(fr, 14u + m->data_len) == 7) g_release_seen++; } }
        break; }
    default: g_bad_msgs++; break;
    }
}
static void drv_run(void)
{
    int i;
    unsigned g;
    for (g = 0; g < 200; g++) {
        int any = 0;
        for (i = 0; i < 2; i++) {
            dlpi *d = ethl_inst(&g_el, i);
            const dlpi_msg *m = dlpi_out_next(d);
            dlpi_msg copy;
            if (!m) continue;
            copy = *m; dlpi_out_pop(d); any = 1;
            drv_handle(i, d, &copy);
        }
        if (!any) break;
    }
}
static void drv_deliver(const uint8_t *f, unsigned n)       /* a frame from the wire to the instance of its Ethertype (UNITDATA_IND) */
{
    uint8_t c[40];
    int which = (f[12] == 0x08 && f[13] == 0x06) ? ETHL_ARP : (f[12] == 0x08 && f[13] == 0x00) ? ETHL_IP : -1;
    unsigned dl = which == ETHL_ARP ? 0x0806u : 0x0800u;
    if (which < 0 || n < 14 || !g_bound[which]) return;
    if (memcmp(f, DRV_MAC, 6) != 0 && !(f[0] & 1)) return;     /* not for us (the chip's own address filter) */
    memset(c, 0, 40); w32(c, 0, DL_UNITDATA_IND); w32(c, 1, 8); w32(c, 2, 24); w32(c, 3, 8); w32(c, 4, 32); w32(c, 5, 0);
    memcpy(c + 24, f, 6); c[30] = (uint8_t)(dl >> 8); c[31] = (uint8_t)dl;
    memcpy(c + 32, f + 6, 6); c[38] = (uint8_t)(dl >> 8); c[39] = (uint8_t)dl;
    g_ud_in++;
    dlpi_rx(ethl_inst(&g_el, which), c, 40, f + 14, n - 14);
}

/* ---- the loop ---- */
static uint64_t g_last_ms;
static void step(int wait)
{
    uint8_t buf[2048];
    ns_event ev;
    int r = pio_recv(g_fd, buf, sizeof buf, wait);
    uint64_t now = pio_now_ms();
    unsigned i, guard;
    if (now > g_last_ms) { uint64_t d = now - g_last_ms; net_port_host_time_advance_ms((uint32_t)(d > 1000u ? 1000u : d)); }
    g_last_ms = now;
    if (r >= 14 && r <= 1514) drv_deliver(buf, (unsigned)r);
    for (guard = 0; guard < 1000; guard++) {
        unsigned n = 0;
        while (ns_poll(&g_ns, &ev, 0) == 0) { eth_event(&ev); n++; }
        for (i = 1; i <= NS_MAX_HANDLES; i++) if (g_ep[i].used && tdrv_flush_tx(&g_ep[i])) n++;
        drv_run();
        if (!n) break;
    }
    if (ns_poll(&g_ns, &ev, 1) == 0) eth_event(&ev);
}
static int wait_ms(int ms, tdrv_cond cond, void *ctx)
{
    uint64_t t0 = pio_now_ms();
    while (pio_now_ms() - t0 < (uint64_t)ms) { step(5); if (cond && cond(ctx)) return 1; }
    return cond ? cond(ctx) : 0;
}
static int c_ip(void *p) { (void)p; return eth_get_info().ip != 0u; }

static uint8_t g_tx[20000], g_back[65536];
int main(int argc, char **argv)
{
    ethl_env env;
    tep *c;
    ns_ifinfo inf;
    unsigned i;
    if (argc < 3) { fprintf(stderr, "usage: join_tests PEER_SOCKET OWN_SOCKET\n"); return 2; }
    g_peer = argv[1]; g_own = argv[2];
    setvbuf(stdout, NULL, _IOLBF, 0);
    g_fd = pio_open(g_own);
    if (g_fd < 0) { printf("cannot open the socket\n"); return 2; }
    printf("join test: ethlink + DLPI + driver model + AF_UNIX link + tcp_partner (no Open Transport)\n");
    g_tdrv_other = eth_event;
    g_frame_sink = sink_frame_out;
    peer_init(&P);
    CHECK(tdrv_start(31) == 0, "NetStack created");
    net_port_host_time_advance_ms(1000);
    g_last_ms = pio_now_ms();
    env.ns_submit = ns_submit_env; env.ctx = NULL;
    ethl_init(&g_el, &env, 1u /* DHCP */, 0);
    CHECK(ethl_start(&g_el) == 0, "both DLPI instances started (0x0800 and 0x0806)");
    wait_ms(1500, NULL, NULL);
    CHECK(g_nprims[0] >= 3 && g_prims[0][0] == DL_INFO_REQ && g_prims[0][1] == DL_BIND_REQ, "IP instance: INFO_REQ then BIND_REQ");
    CHECK(g_nprims[1] >= 2 && g_prims[1][0] == DL_INFO_REQ && g_prims[1][1] == DL_BIND_REQ, "ARP instance: INFO_REQ then BIND_REQ");
    CHECK(g_bound_sap[0] == 0x0800u && g_bound_sap[1] == 0x0806u, "bound to the SAPs 0x0800 and 0x0806");
    CHECK(ethl_configured(&g_el) && g_iface_set_n == 1 && g_iface_set_len == 6u, "NetStack was configured once with the 6-byte address ONLY (no host name in IFACE_SET)");
    wait_ms(9000, NULL, NULL);
    inf = eth_get_info();
    CHECK(inf.ip == NP_IP(10, 0, 0, 50), "an address came by DHCP over the whole path: 10.0.0.50");
    CHECK(memcmp(inf.mac, DRV_MAC, 6) == 0, "the stack uses the driver's address");
    CHECK(g_dhcp_seen >= 2 && g_opt_bad == 0, "every DHCP message that left carries neither option 12 (host name) nor 81 (FQDN)");
    (void)eth_dns("partner.test");
    wait_ms(4000, NULL, NULL);
    CHECK(g_ndnsr >= 1 && g_dnsr[0].err == 0 && g_dnsr[0].ip0 == NP_IP(10, 0, 0, 3), "DNS: partner.test -> 10.0.0.3");
    /* UDP echo */
    c = tdrv_open(OWN, NS_KIND_UDP);
    c->rx = g_back; c->rxcap = sizeof g_back;
    CHECK(tdrv_bind(c, 0, 4001) == 0, "udp bound");
    for (i = 0; i < sizeof g_tx; i++) g_tx[i] = (uint8_t)((i * 31u) ^ (i >> 8));
    (void)tdrv_rq(c, NS_REQ_SEND_TO, NP_IP(10, 0, 0, 3), 7, 0, 0, g_tx, 700);
    wait_ms(1500, NULL, NULL);
    CHECK(c->rx_total == 700u && memcmp(g_back, g_tx, 700) == 0, "UDP echo: 700 bytes back and equal");
    (void)tdrv_close(c);
    /* TCP echo */
    c = tdrv_open(OWN, NS_KIND_TCP);
    c->rx = g_back; c->rxcap = sizeof g_back; c->tx = g_tx; c->txlen = sizeof g_tx; c->shut_when_done = 1;
    CHECK(tdrv_connect(c, NP_IP(10, 0, 0, 3), 7) == 0, "connect");
    { uint64_t t0 = pio_now_ms(); while (pio_now_ms() - t0 < 40000 && !(c->got_ordrel || c->ndisc)) step(5); }
    CHECK(c->got_ordrel && c->rx_total == sizeof g_tx && memcmp(g_back, g_tx, sizeof g_tx) == 0, "TCP echo: 20000 bytes back and equal, then the end of the data");
    /* switching TCP/IP off and on (the control stream keeps the module and the stack alive): DHCPRELEASE leaves, a new lease comes, no port is reused */
    {
        uint32_t ports[8]; unsigned np = 0, k2, j2, reused = 0;
        ports[np++] = c->local_port;
        (void)tdrv_close(c);
        for (k2 = 0; k2 < 3; k2++) {
            tep *x = tdrv_open(OWN, NS_KIND_TCP);
            x->rx = g_back; x->rxcap = sizeof g_back; x->tx = g_tx; x->txlen = 300; x->shut_when_done = 1;
            (void)tdrv_connect(x, NP_IP(10, 0, 0, 3), 7);
            { uint64_t t1 = pio_now_ms(); while (pio_now_ms() - t1 < 15000 && !(x->got_ordrel || x->ndisc)) step(5); }
            ports[np++] = x->local_port;
            (void)tdrv_close(x);
        }
        CHECK(g_release_seen == 0u, "before switching off: no DHCPRELEASE has left");
        (void)eth_rq(NS_REQ_IFACE_DOWN, 1u, 0, 0, 0, NULL, 0);
        wait_ms(1000, NULL, NULL);
        CHECK(g_release_seen == 1u, "switching off sends exactly one DHCPRELEASE");
        (void)eth_rq(NS_REQ_IFACE_UP, NS_IF_DHCP, 0, 0, 0, NULL, 0);
        wait_ms(9000, NULL, NULL);
        inf = eth_get_info();
        CHECK(inf.ip == NP_IP(10, 0, 0, 50), "switching on again: a new DHCP lease (10.0.0.50)");
        CHECK(g_opt_bad == 0, "still no option 12 or 81 in any DHCP message, also after off/on");
        for (k2 = 0; k2 < 3; k2++) {
            tep *x = tdrv_open(OWN, NS_KIND_TCP);
            x->rx = g_back; x->rxcap = sizeof g_back; x->tx = g_tx; x->txlen = 300; x->shut_when_done = 1;
            (void)tdrv_connect(x, NP_IP(10, 0, 0, 3), 7);
            { uint64_t t1 = pio_now_ms(); while (pio_now_ms() - t1 < 15000 && !(x->got_ordrel || x->ndisc)) step(5); }
            CHECK(x->got_ordrel && x->rx_total == 300u, "after off/on: TCP echo works again");
            for (j2 = 0; j2 < np; j2++) if (ports[j2] == x->local_port) reused++;
            if (np < 8) ports[np++] = x->local_port;
            (void)tdrv_close(x);
        }
        CHECK(reused == 0u, "no local port of the first session was used again after off/on");
    }
    CHECK(g_bad_msgs == 0, "the driver model parsed every message of the module with its own bounds checks");
    printf("   frames: to the driver %u (UNITDATA_REQ), from the driver %u (UNITDATA_IND); ethlink dropped out %d in %d\n", g_ud_out, g_ud_in, g_el.dropped_out, g_el.dropped_in);
    CHECK(g_el.dropped_out == 0 && g_el.dropped_in == 0, "ethlink dropped nothing");
    ethl_close(&g_el);
    drv_run();
    CHECK(g_nprims[0] >= 3 && g_last_prim[0] == DL_UNBIND_REQ && g_last_prim[1] == DL_UNBIND_REQ, "close: both instances send UNBIND_REQ");
    printf("join: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail != 0;
}
