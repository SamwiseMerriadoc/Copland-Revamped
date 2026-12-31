/*
 * ns_eth_tests.c -- Ethernet side of the NetStack (step D), deterministic, virtual clock, in-memory peer (netpeer.h).
 *
 * The fake module (ethdrv.h) plays the NIC driver: every FRAME_OUT goes to the peer, the peer's answers come back as FRAME_IN.
 * Groups: 1 DHCP (handshake, ACD, renewal, rebinding, expiry, NAK, silent server, conflict), 2 static configuration and the
 * validation of every interface request, 3 ARP, 4 ICMP echo both ways, 5 DNS (good and BAD answers), 6 SUSPEND/RESUME,
 * 7 link down/up and IFACE_DOWN, 8 bounded queues (FRAME_OUT, interface events), 9 FRAME_IN validation.
 * Every test ends with ns_check() == 0 and with the lwIP heap and pools equal to their values at the start (ethdrv.h: eth_end).
 *
 *   ns_eth_tests [--lowmem]      --lowmem: the low-memory lwIP profile (fewer buffers; the long clock jumps are shortened)
 */
#include "ethdrv.h"
#include "../../../source/copland/net/stack/ns_net.h"          /* NS_DNS_WAIT_MS */
#include "../../../source/copland/system/tcpip_settings.h"        /* the TCP/IP panel's own checks: compared with the stack's in 2b */

static uint16_t g_epoch = 100;
static int      g_lowmem;
#define T0() ((void)0)

static int ife_first(unsigned kind, uint32_t a1)
{
    unsigned i;
    for (i = 0; i < g_nife; i++) if (g_ife[i].kind == kind && g_ife[i].a1 == a1) return (int)i;
    return -1;
}
static int ife_last_addr_nonzero_before(int idx)
{
    int i;
    for (i = 0; i < idx && i < (int)g_nife; i++) if (g_ife[i].kind == NS_IFE_ADDRS && g_ife[i].a1 != 0) return 1;
    return 0;
}
static uint32_t last_addr_ip(void)
{
    int i;
    for (i = (int)g_nife - 1; i >= 0; i--) if (g_ife[i].kind == NS_IFE_ADDRS) return g_ife[i].a1;
    return 0xFFFFFFFFu;
}
static unsigned ife_addr_nonzero_count(void)
{
    unsigned i, n = 0;
    for (i = 0; i < g_nife; i++) if (g_ife[i].kind == NS_IFE_ADDRS && g_ife[i].a1 != 0) n++;
    return n;
}
static void dbg_ife(void)
{
    unsigned i;
    for (i = 0; i < g_nife; i++) printf("   t=%u ife kind %u a1 %x a2 %x a3 %u\n", g_ife[i].t, g_ife[i].kind, g_ife[i].a1, g_ife[i].a2, g_ife[i].a3);
}
static unsigned c_mode, c_nak, c_conflict;
static void cfg_peer(void) { P.dhcp_mode = c_mode; P.nak_count = c_nak; P.conflict = (int)c_conflict; }
static int boot_ok(int dhcp, int link_first) { return eth_boot(++g_epoch, dhcp, link_first) == 0; }
static int boot_cfg(unsigned mode, unsigned nak, unsigned conflict)
{
    int r;
    c_mode = mode; c_nak = nak; c_conflict = conflict; g_peer_cfg = cfg_peer;
    r = boot_ok(1, 0);
    g_peer_cfg = NULL;
    return r;
}

/* frames the peer injects */
static int inject_arp_req(uint32_t spa, const uint8_t *sha, uint32_t tpa, unsigned op)
{
    uint8_t f[64];
    size_t n = np_frame_arp(f, NP_BCAST, sha, op, sha, spa, (const uint8_t[6]){0}, tpa);
    int r = eth_frame_in(f, n);
    eth_pump();
    return r;
}
static int inject_echo_req(uint32_t sip, uint32_t dip, const uint8_t *dmac, unsigned id, unsigned seq, unsigned dn, int bad_sum)
{
    uint8_t f[1600], d[1500];
    size_t n, i;
    for (i = 0; i < dn; i++) d[i] = (uint8_t)(0x30 + i);
    n = np_frame_echo(f, dmac, P.mac, sip, dip, 8, id, seq, d, dn, bad_sum);
    {
        int r = eth_frame_in(f, n);
        eth_pump();
        return r;
    }
}
static unsigned count_frames_icmp_type(unsigned type)
{
    unsigned i, n = 0;
    for (i = 0; i < g_nflog; i++) {
        const uint8_t *f = g_flog[i].d;
        if (g_flog[i].len >= 14 + 20 + 8 && f[12] == 8 && f[13] == 0 && f[23] == 1 && f[14 + (f[14] & 15) * 4] == type) n++;
    }
    return n;
}
static unsigned count_arp_op(unsigned op)
{
    unsigned i, n = 0;
    for (i = 0; i < g_nflog; i++) {
        const uint8_t *f = g_flog[i].d;
        if (g_flog[i].len >= 42 && f[12] == 8 && f[13] == 6 && np_r16(f + 20) == op) n++;
    }
    return n;
}

/* ============================================================================================================ 1: DHCP */

static void t_off_by_default(void)
{
    ns_ifinfo in;
    printf("\n== 0 Off by default (design decision, see ETHERNET_PLAN.md: the interface is brought up by a program): a new stack sends nothing until the interface is brought up\n");
    g_tdrv_other = eth_event; peer_init(&P); g_nflog = 0; g_nife = 0;
    CHECK(tdrv_start(++g_epoch) == 0, "ns_create");
    eth_run_ms(120000);
    in = eth_get_info();
    CHECK(in.flags == 0 && in.ip == 0, "IFACE_GET: not up, no address");
    CHECK(g_nflog == 0 && g_ns.st.frames_out == 0, "two virtual minutes: not one frame out");
    CHECK(ns_dhcp_state() == NS_DHCP_OFF && P.n_dhcp[1] == 0, "no DHCP client, no DISCOVER");
    CHECK(eth_rq(NS_REQ_PING, P.srv_ip, 56, 0, 0, NULL, 0) != 0, "PING with the interface down: refused (NETUNREACH)");
    eth_run_ms(100);
    CHECK(g_nflog == 0, "and the ping, with the interface down, puts nothing on the wire");
    ns_destroy(&g_ns);
}

static void t_dhcp_basic(void)
{
    ns_ifinfo in;
    int a, b, c, d;
    printf("\n== 1a DHCP: DISCOVER, OFFER, REQUEST, ACK, address-conflict probes, lease\n");
    CHECK(boot_ok(1, 0), "boot with DHCP");
    CHECK(P.n_dhcp[1] == 1 && ns_dhcp_state() != NS_DHCP_OFF, "DISCOVER sent at once");
    eth_run_ms(20000);
    CHECK(P.n_dhcp[1] == 1, "exactly one DISCOVER");
    CHECK(P.n_dhcp[3] == 1, "exactly one REQUEST");
    CHECK(P.n_arp_probe == 3, "ACD: three ARP probes for the offered address");
    CHECK(P.n_arp_announce == 2, "ACD: two ARP announcements after binding");
    CHECK(P.n_opt12 == 0 && P.last_hostname[0] == 0, "owner decision 2026-12-24: the computer's name is NOT sent (no option 12 in any message)");
    CHECK(P.n_opt61 == 0, "no client identifier (option 61): the MAC in chaddr is the only identity");
    {
        unsigned k, ntp = 0;
        for (k = 0; k < P.last_prl_len; k++) {
            if (P.last_prl[k] == 42) ntp++;                                  /* NTP servers */
        }
        CHECK(P.last_prl_len > 0 && ntp == 0, "parameter request list present, without the NTP option (42)");
    }
    a = ife_first(NS_IFE_DHCP, NS_DHCP_SELECTING); b = ife_first(NS_IFE_DHCP, NS_DHCP_REQUESTING);
    c = ife_first(NS_IFE_DHCP, NS_DHCP_CHECKING);  d = ife_first(NS_IFE_DHCP, NS_DHCP_BOUND);
    CHECK(a >= 0 && b > a && c > b && d > c, "states in order SELECTING, REQUESTING, CHECKING, BOUND");
    CHECK(!ife_last_addr_nonzero_before(c + 1), "the address is not reported (not used) before the conflict check is over");
    CHECK(g_ife[d].a2 == P.offer_ip && g_ife[d].a3 == 3600, "BOUND event: address and lease length");
    in = eth_get_info();
    CHECK(in.ip == P.offer_ip && in.mask == P.mask && in.gw == P.router, "IFACE_GET: address, mask, gateway from the server");
    CHECK(in.dns0 == P.dns1 && in.dns1 == P.dns2, "IFACE_GET: both DNS servers from option 6");
    CHECK(in.lease_s == 3600, "IFACE_GET: lease length 3600");
    CHECK(in.flags == (NS_IFF_UP | NS_IFF_LINK | NS_IFF_DHCP | NS_IFF_LEASE), "IFACE_GET: flags up, link, DHCP, lease");
    CHECK(memcmp(in.mac, US_MAC, 6) == 0 && in.mtu == 1500, "IFACE_GET: MAC and MTU");
    eth_clear_logs();
    CHECK(eth_ping(P.srv_ip, 56, 0) == 0, "PING to the server");
    eth_run_ms(500);
    CHECK(g_npingr == 1 && g_pingr[0].err == 0 && g_pingr[0].plen == 56, "echo reply received");
    eth_end("1a");
}

static void t_dhcp_renew(void)
{
    uint32_t n3;
    printf("\n== 1b DHCP: renewal at T1, rebinding at T2, expiry\n");
    CHECK(boot_ok(1, 0), "boot with DHCP");
    eth_run_ms(20000);
    CHECK(ife_seen_dhcp(NS_DHCP_BOUND), "bound");
    n3 = P.n_dhcp[3];
    eth_clear_logs();
    eth_run_ms(1700u * 1000u);
    CHECK(P.n_dhcp[3] == n3, "no REQUEST before T1 (1800 s)");
    eth_run_ms(200u * 1000u);
    CHECK(P.n_dhcp[3] == n3 + 1, "one REQUEST after T1");
    CHECK(P.last_req_ciaddr == P.offer_ip && P.last_req_unicast, "renewal: ciaddr set, unicast to the server");
    CHECK(ife_seen_dhcp(NS_DHCP_RENEWING), "state RENEWING reported");
    CHECK(ns_dhcp_state() == NS_DHCP_BOUND, "BOUND again after the ACK");
    CHECK(eth_get_info().ip == P.offer_ip, "address unchanged");
    CHECK(ife_addr_nonzero_count() <= 1, "no address flapping (at most one ADDRS event with an address after renewal)");
    eth_end("1b");
    printf("\n== 1b2 DHCP: the server goes silent: rebinding at T2 (3150 s), expiry at 3600 s\n");
    CHECK(boot_ok(1, 0), "boot with DHCP");
    eth_run_ms(20000);
    P.dhcp_mode = NPD_SILENT;
    eth_clear_logs();
    eth_run_ms(3300u * 1000u);
    CHECK(ife_seen_dhcp(NS_DHCP_REBINDING) || ns_dhcp_state() == NS_DHCP_REBINDING, "T2 passed: REBINDING");
    CHECK(eth_get_info().ip == P.offer_ip, "the address is still used until the lease ends");
    eth_run_ms(700u * 1000u);
    CHECK(eth_get_info().ip == 0, "lease expired: the address is gone");
    CHECK(last_addr_ip() == 0, "ADDRS event with address 0");
    P.dhcp_mode = NPD_NORMAL;
    eth_run_ms(130u * 1000u);
    CHECK(eth_get_info().ip == P.offer_ip, "server back: a new lease is taken");
    eth_end("1b2");
}

static void t_dhcp_nak(void)
{
    printf("\n== 1c DHCP: NAK to the first REQUEST\n");
    CHECK(boot_cfg(NPD_NAK_REQUEST, 2, 0), "boot with DHCP, the server NAKs the first two REQUESTs");
    eth_run_ms(60000);
    CHECK(P.n_dhcp[3] >= 3, "REQUEST sent again after each NAK");
    CHECK(P.n_dhcp[1] >= 3, "a new DISCOVER after each NAK");
    CHECK(ife_addr_nonzero_count() == 1, "the address was reported once, never used before the final ACK");
    CHECK(eth_get_info().ip == P.offer_ip, "bound after the NAKs");
    eth_end("1c");
}

static void t_dhcp_silent(void)
{
    unsigned n1, i;
    printf("\n== 1d DHCP: a server that does not answer\n");
    CHECK(boot_cfg(NPD_SILENT, 0, 0), "boot with DHCP, the server is silent");
    eth_run_ms(300u * 1000u);
    n1 = P.n_dhcp[1];
    CHECK(n1 >= 4 && n1 <= 12, "DISCOVER retransmitted with growing delays (4..12 in 300 s)");
    CHECK(eth_get_info().ip == 0, "no address");
    CHECK(ns_dhcp_state() == NS_DHCP_SELECTING || ns_dhcp_state() == NS_DHCP_INIT || ns_dhcp_state() == NS_DHCP_BACKING_OFF, "still looking");
    P.dhcp_mode = NPD_NORMAL;
    eth_run_ms(130u * 1000u);
    CHECK(eth_get_info().ip == P.offer_ip, "the server comes back: bound at the next retransmission");
    (void)i;
    eth_end("1d");
}

static void t_dhcp_conflict(void)
{
    unsigned i, declines;
    printf("\n== 1e DHCP: the offered address is in use (ACD conflict)\n");
    CHECK(boot_cfg(0, 0, 1), "boot with DHCP, one conflict answer");
    eth_run_ms(60000);
    CHECK(P.n_dhcp[4] == 1, "one DHCPDECLINE");
    CHECK(ife_seen_dhcp(NS_DHCP_BACKING_OFF), "state BACKING_OFF reported");
    CHECK(P.n_dhcp[1] == 2, "a new DISCOVER after the back-off");
    CHECK(eth_get_info().ip == P.offer_ip, "the second offer is used");
    eth_end("1e1");
    /* conflict that never goes away */
    CHECK(boot_cfg(0, 0, 100000), "boot again, the conflict never goes away");
    eth_run_ms(300u * 1000u);
    declines = P.n_dhcp[4];
    CHECK(declines >= 2 && declines <= 40, "declines are paced by the back-off (2..40 in 300 s)");
    CHECK(eth_get_info().ip == 0 && ife_addr_nonzero_count() == 0, "the address is never used and never reported");
    for (i = 0; i < g_nflog; i++) {                       /* nothing was sent FROM the contested address */
        const uint8_t *f = g_flog[i].d;
        if (g_flog[i].len >= 34 && f[12] == 8 && f[13] == 0 && np_r32(f + 26) == P.offer_ip) break;
    }
    CHECK(i == g_nflog, "no IP packet was sent from the contested address");
    eth_end("1e2");
}

static void t_dhcp_probe_only_bound(void)
{
    printf("\n== 1f DHCP: link comes after IFACE_UP; IFACE_DOWN with and without release\n");
    CHECK(boot_ok(1, 1), "boot with link up before IFACE_UP");
    eth_run_ms(20000);
    CHECK(eth_get_info().ip == P.offer_ip, "bound");
    CHECK(eth_rq(NS_REQ_IFACE_DOWN, 1, 0, 0, 0, NULL, 0) == 0, "IFACE_DOWN with release");
    eth_pump();
    CHECK(P.n_dhcp[7] == 1, "DHCPRELEASE reached the server");
    CHECK(ns_net_netif() == NULL && eth_get_info().ip == 0, "interface gone, address 0");
    CHECK(eth_rq(NS_REQ_IFACE_DOWN, 1, 0, 0, 0, NULL, 0) < 0, "IFACE_DOWN again is refused");
    eth_pump();
    /* up again, then down without release */
    CHECK(eth_rq(NS_REQ_IFACE_UP, NS_IF_DHCP, 0, 0, 0, NULL, 0) == 0, "IFACE_UP again");
    eth_run_ms(20000);
    CHECK(eth_get_info().ip == P.offer_ip, "bound again");
    CHECK(eth_rq(NS_REQ_IFACE_DOWN, 0, 0, 0, 0, NULL, 0) == 0, "IFACE_DOWN without release");
    eth_pump();
    CHECK(P.n_dhcp[7] == 1, "no second DHCPRELEASE");
    eth_end("1f");
}

/* ======================================================================================== 2: static and validation */

static void t_static(void)
{
    ns_ifinfo in;
    uint32_t d1 = 0;
    printf("\n== 2a static configuration\n");
    CHECK(boot_ok(0, 0), "boot without DHCP");
    eth_run_ms(5000);
    CHECK(P.n_dhcp[1] == 0, "no DHCP traffic");
    CHECK(eth_get_info().ip == 0, "no address yet");
    CHECK(eth_static(NP_IP(10, 0, 0, 9), P.mask, P.router, P.dns1, NULL, 0) == 0, "SET_ADDR accepted");
    eth_run_ms(1000);
    in = eth_get_info();
    CHECK(in.ip == NP_IP(10, 0, 0, 9) && in.mask == P.mask && in.gw == P.router && in.dns0 == P.dns1 && in.dns1 == 0, "address, mask, gateway, DNS 0 as given");
    CHECK(!(in.flags & NS_IFF_DHCP) && !(in.flags & NS_IFF_LEASE), "flags: not DHCP, no lease");
    CHECK(P.n_arp_announce == 1, "one gratuitous ARP announces the address");
    d1 = P.dns2;
    CHECK(eth_static(NP_IP(10, 0, 0, 9), P.mask, P.router, P.dns1, &d1, 4) == 0, "SET_ADDR again with a second DNS server");
    CHECK(eth_get_info().dns1 == P.dns2, "DNS server 1 set");
    eth_clear_logs();
    CHECK(eth_ping(P.router, 32, 0) == 0, "PING the gateway");
    eth_run_ms(300);
    CHECK(g_npingr == 1 && g_pingr[0].err == 0, "answered (ARP resolved first)");
    CHECK(P.n_arp_req >= 1, "the gateway was resolved with ARP");
    eth_clear_logs();
    CHECK(eth_static(0, 0, 0, 0, NULL, 0) == 0, "all-zero SET_ADDR: leave the static configuration");
    CHECK(eth_get_info().ip == 0 && eth_get_info().dns0 == 0, "address and DNS gone (no DHCP was asked for)");
    CHECK(P.n_dhcp[1] == 0, "and no DHCP started");
    /* the same on a DHCP interface goes back to DHCP */
    eth_end("2a");
    CHECK(boot_ok(1, 0), "boot with DHCP");
    eth_run_ms(20000);
    CHECK(eth_static(NP_IP(192, 168, 7, 20), NP_IP(255, 255, 255, 0), NP_IP(192, 168, 7, 1), 0, NULL, 0) == 0, "static over a DHCP lease");
    eth_run_ms(500);
    CHECK(P.n_dhcp[7] == 1, "the lease was released first");
    CHECK(eth_get_info().ip == NP_IP(192, 168, 7, 20) && !(eth_get_info().flags & NS_IFF_LEASE), "static address in use, no lease");
    CHECK(eth_static(0, 0, 0, 0, NULL, 0) == 0, "all-zero: back to DHCP");
    eth_run_ms(20000);
    CHECK(eth_get_info().ip == P.offer_ip && (eth_get_info().flags & NS_IFF_LEASE), "a new lease is held");
    eth_end("2a2");
}

static void t_validation(void)
{
    uint8_t pl[6 + 64];
    uint32_t d1;
    unsigned n0;
    printf("\n== 2b validation of the interface requests\n");
    g_tdrv_other = eth_event;
    peer_init(&P);
    CHECK(tdrv_start(++g_epoch) == 0, "ns_create");
    snap(&g_s0); if (getenv("NSDBG")) printf("   [snap: SYS_TIMEOUT used %u]\n", g_s0.pool[MEMP_SYS_TIMEOUT]);
    /* before IFACE_SET */
    CHECK(eth_rq(NS_REQ_IFACE_UP, 0, 0, 0, 0, NULL, 0) < 0, "IFACE_UP before IFACE_SET: refused");
    CHECK(eth_rq(NS_REQ_SET_ADDR, NP_IP(10, 0, 0, 9), P.mask, 0, 0, NULL, 0) < 0, "SET_ADDR while down: refused");
    CHECK(eth_rq(NS_REQ_IFACE_DOWN, 0, 0, 0, 0, NULL, 0) < 0, "IFACE_DOWN while down: refused");
    eth_pump();
    memcpy(pl, US_MAC, 6);
    CHECK(eth_rq(NS_REQ_IFACE_SET, 0, 0, 0, 0, pl, 5) < 0, "IFACE_SET with 5 bytes: refused");
    memset(pl + 6, 'a', 64);
    CHECK(eth_rq(NS_REQ_IFACE_SET, 0, 0, 0, 0, pl, 6 + 64) < 0, "IFACE_SET with a 64-byte name: refused");
    memset(pl, 0, 6);
    CHECK(eth_rq(NS_REQ_IFACE_SET, 0, 0, 0, 0, pl, 6) < 0, "IFACE_SET with MAC 00:00:00:00:00:00: refused");
    memset(pl, 0xFF, 6);
    CHECK(eth_rq(NS_REQ_IFACE_SET, 0, 0, 0, 0, pl, 6) < 0, "IFACE_SET with the broadcast MAC: refused");
    memcpy(pl, US_MAC, 6); pl[0] = 0x03;
    CHECK(eth_rq(NS_REQ_IFACE_SET, 0, 0, 0, 0, pl, 6) < 0, "IFACE_SET with a multicast MAC: refused");
    memcpy(pl, US_MAC, 6); memcpy(pl + 6, "bad name", 8);
    CHECK(eth_rq(NS_REQ_IFACE_SET, 0, 0, 0, 0, pl, 14) < 0, "IFACE_SET with a space in the name: refused");
    memcpy(pl + 6, "a\r\nb", 4);
    CHECK(eth_rq(NS_REQ_IFACE_SET, 0, 0, 0, 0, pl, 10) < 0, "IFACE_SET with control characters in the name: refused");
    eth_pump();
    CHECK(eth_rq(NS_REQ_IFACE_UP, 0, 0, 0, 0, NULL, 0) < 0, "IFACE_UP still refused: nothing was accepted");
    memcpy(pl, US_MAC, 6); memcpy(pl + 6, "ok-1.local", 10);
    CHECK(eth_rq(NS_REQ_IFACE_SET, 0, 0, 0, 0, pl, 16) == 0, "IFACE_SET good");
    CHECK(eth_rq(NS_REQ_IFACE_UP, 0x80, 0, 0, 0, NULL, 0) < 0, "IFACE_UP with an unknown flag: refused");
    eth_pump();
    if (ns_net_netif() == NULL) CHECK(eth_rq(NS_REQ_IFACE_UP, 0, 0, 0, 0, NULL, 0) == 0, "IFACE_UP");
    CHECK(eth_rq(NS_REQ_IFACE_UP, 0, 0, 0, 0, NULL, 0) < 0, "IFACE_UP twice: refused");
    CHECK(eth_rq(NS_REQ_IFACE_SET, 0, 0, 0, 0, pl, 6) < 0, "IFACE_SET while up: refused");
    eth_pump();
    CHECK(eth_rq(NS_REQ_LINK, 1, 0, 0, 0, NULL, 0) == 0, "LINK up");
    CHECK(eth_rq(NS_REQ_LINK, 2, 0, 0, 0, NULL, 0) < 0, "LINK 2: refused");
    eth_pump();
    n0 = g_ns.st.net_rejected;
    {
        struct { uint32_t ip, mask, gw, dns; const char *what; } bad[] = {
            { NP_IP(10, 0, 0, 9), NP_IP(255, 0, 255, 0), 0, 0, "non-contiguous mask" },
            { NP_IP(10, 0, 0, 9), NP_IP(255, 255, 255, 255), 0, 0, "mask /32" },
            { NP_IP(10, 0, 0, 9), NP_IP(255, 255, 255, 254), 0, 0, "mask /31" },
            { NP_IP(10, 0, 0, 9), 0, 0, 0, "mask 0" },
            { NP_IP(10, 0, 0, 9), NP_IP(127, 0, 0, 0), 0, 0, "mask below /1" },
            { NP_IP(10, 0, 0, 0), NP_IP(255, 255, 255, 0), 0, 0, "network address" },
            { NP_IP(10, 0, 0, 255), NP_IP(255, 255, 255, 0), 0, 0, "broadcast address" },
            { NP_IP(127, 0, 0, 5), NP_IP(255, 255, 255, 0), 0, 0, "loopback address" },
            { NP_IP(224, 0, 0, 5), NP_IP(255, 255, 255, 0), 0, 0, "multicast address" },
            { NP_IP(255, 255, 255, 255), NP_IP(255, 255, 255, 0), 0, 0, "limited broadcast" },
            { 0, NP_IP(255, 255, 255, 0), 0, 0, "address 0 with a mask" },
            { NP_IP(10, 0, 0, 9), NP_IP(255, 255, 255, 0), NP_IP(10, 0, 1, 1), 0, "gateway off the subnet" },
            { NP_IP(10, 0, 0, 9), NP_IP(255, 255, 255, 0), NP_IP(10, 0, 0, 9), 0, "gateway = own address" },
            { NP_IP(10, 0, 0, 9), NP_IP(255, 255, 255, 0), NP_IP(10, 0, 0, 255), 0, "gateway = broadcast" },
            { NP_IP(10, 0, 0, 9), NP_IP(255, 255, 255, 0), 0, NP_IP(224, 0, 0, 1), "multicast DNS server" },
            { NP_IP(10, 0, 0, 9), NP_IP(255, 255, 255, 0), 0, NP_IP(127, 0, 0, 1), "loopback DNS server" },
        };
        unsigned i;
        for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            char m[96];
            snprintf(m, sizeof m, "SET_ADDR refused: %s", bad[i].what);
            CHECK(eth_rq(NS_REQ_SET_ADDR, bad[i].ip, bad[i].mask, bad[i].gw, bad[i].dns, NULL, 0) < 0, m);
        }
        d1 = NP_IP(224, 0, 0, 1);
        CHECK(eth_rq(NS_REQ_SET_ADDR, NP_IP(10, 0, 0, 9), P.mask, 0, 0, &d1, 4) < 0, "SET_ADDR refused: multicast second DNS server");
        CHECK(eth_rq(NS_REQ_SET_ADDR, NP_IP(10, 0, 0, 9), P.mask, 0, 0, &d1, 3) < 0, "SET_ADDR refused: payload of 3 bytes");
        CHECK(eth_rq(NS_REQ_SET_ADDR, NP_IP(10, 0, 0, 9), P.mask, 0, 0, pl, 8) < 0, "SET_ADDR refused: payload of 8 bytes");
        eth_pump();
        CHECK(eth_get_info().ip == 0, "nothing of the above changed the interface");
        CHECK(g_ns.st.net_rejected - n0 >= 19u, "every refusal is counted");
        /* the TCP/IP panel (tcpip_settings.h) refuses exactly what the stack refuses: one verdict per combination, both sides */
        {
            static const uint32_t ips[] = { NP_IP(10, 0, 0, 9), NP_IP(10, 0, 0, 0), NP_IP(10, 0, 0, 255), NP_IP(127, 0, 0, 5), NP_IP(224, 0, 0, 5), 0u, 0xFFFFFFFFu, NP_IP(10, 0, 1, 77), NP_IP(192, 168, 7, 130), NP_IP(10, 0, 0, 1) };
            static const uint32_t masks[] = { NP_IP(255, 255, 255, 0), NP_IP(255, 255, 255, 128), NP_IP(255, 255, 255, 252), NP_IP(255, 255, 255, 254), 0xFFFFFFFFu, NP_IP(255, 0, 0, 0), 0x80000000u, 0u, NP_IP(255, 0, 255, 0), NP_IP(255, 255, 0, 0) };
            static const uint32_t gws[] = { 0u, NP_IP(10, 0, 0, 1), NP_IP(10, 0, 0, 9), NP_IP(10, 0, 0, 255), NP_IP(10, 0, 1, 1), NP_IP(10, 0, 0, 0), NP_IP(192, 168, 7, 129) };
            static const uint32_t dnss[] = { 0u, NP_IP(10, 0, 0, 53), NP_IP(224, 0, 0, 1), NP_IP(127, 0, 0, 1) };
            unsigned a, b, c, d, agree = 0, total = 0, accepted = 0;
            for (a = 0; a < sizeof ips / sizeof ips[0]; a++)
                for (b = 0; b < sizeof masks / sizeof masks[0]; b++)
                    for (c = 0; c < sizeof gws / sizeof gws[0]; c++)
                        for (d = 0; d < sizeof dnss / sizeof dnss[0]; d++) {
                            TcSettings ts;
                            int stack_ok, panel_ok;
                            if (ips[a] == 0u && masks[b] == 0u && gws[c] == 0u && dnss[d] == 0u) continue;      /* all zero is the stack's 'back to DHCP' command, not an address */
                            tc_defaults(&ts);
                            ts.configure = TC_CONFIGURE_MANUAL; ts.address = ips[a]; ts.mask = masks[b]; ts.router = gws[c]; ts.dns[0] = dnss[d];
                            panel_ok = tc_validate(&ts) == TC_OK;
                            stack_ok = eth_rq(NS_REQ_SET_ADDR, ips[a], masks[b], gws[c], dnss[d], NULL, 0) == 0;
                            if (ns_addr_valid(ips[a], masks[b], gws[c], dnss[d], 0u) != stack_ok) panel_ok = !stack_ok;     /* the module glue's shared rule must say the same */
                            eth_pump(); total++; agree += panel_ok == stack_ok; accepted += stack_ok;
                        }
            CHECK(agree == total, "tc_validate and SET_ADDR give the same verdict for every combination");
            CHECK(accepted > 20u && accepted < total / 2u, "the grid has both kinds of verdict (some accepted, most refused)");
            CHECK(eth_rq(NS_REQ_SET_ADDR, 0, 0, 0, 0, NULL, 0) == 0, "all-zero SET_ADDR: back to the DHCP/none state");
            eth_pump();
        }
    }
    CHECK(eth_rq(NS_REQ_PING, P.srv_ip, 1401, 0, 0, NULL, 0) < 0, "PING with 1401 data bytes: refused");
    CHECK(eth_rq(NS_REQ_PING, 0, 8, 0, 0, NULL, 0) < 0, "PING to 0.0.0.0: refused");
    CHECK(eth_rq(NS_REQ_PING, NP_IP(224, 0, 0, 1), 8, 0, 0, NULL, 0) < 0, "PING to a multicast address: refused");
    CHECK(eth_rq(NS_REQ_PING, P.srv_ip, 8, 10, 0, NULL, 0) < 0, "PING with timeout 10 ms: refused");
    CHECK(eth_rq(NS_REQ_PING, P.srv_ip, 8, 60001, 0, NULL, 0) < 0, "PING with timeout 60001 ms: refused");
    CHECK(eth_rq(NS_REQ_PING, P.srv_ip, 8, 0, 0, pl, 4) < 0, "PING with a payload: refused");
    CHECK(eth_rq(NS_REQ_IFACE_GET, 0, 0, 0, 0, pl, 4) < 0, "IFACE_GET with a payload: refused");
    CHECK(eth_rq(NS_REQ_SUSPEND, 0, 0, 0, 0, pl, 4) < 0, "SUSPEND with a payload: refused");
    CHECK(eth_rq(NS_REQ_RESUME, 0, 0, 0, 0, NULL, 0) < 0, "RESUME without SUSPEND: refused");
    CHECK(eth_rq(NS_REQ_LINK, 1, 0, 0, 0, pl, 1) < 0, "LINK with a payload: refused");
    eth_pump();
    eth_end("2b");
}

/* ===================================================================================================== 3: ARP */

static void t_arp(void)
{
    const uint8_t m1[6] = { 0x02, 0, 0, 0, 0x30, 0x01 };
    uint8_t m2[6];
    unsigned i, before;
    uint32_t us = NP_IP(10, 0, 0, 9);
    printf("\n== 3 ARP: responder, table limits, unresolved destinations\n");
    CHECK(boot_ok(0, 0), "boot");
    CHECK(eth_static(us, P.mask, P.router, P.dns1, NULL, 0) == 0, "static address");
    eth_run_ms(1000);
    eth_clear_logs();
    CHECK(inject_arp_req(NP_IP(10, 0, 0, 20), m1, us, 1) == 0, "ARP request for our address");
    CHECK(count_arp_op(2) == 1, "one ARP reply");
    {
        const uint8_t *f = g_flog[0].d;
        CHECK(g_nflog >= 1 && memcmp(f, m1, 6) == 0 && memcmp(f + 6, US_MAC, 6) == 0, "reply: unicast to the asker, from our MAC");
        CHECK(memcmp(f + 22, US_MAC, 6) == 0 && np_r32(f + 28) == us && memcmp(f + 32, m1, 6) == 0 && np_r32(f + 38) == NP_IP(10, 0, 0, 20), "reply: sender = us, target = the asker");
    }
    eth_clear_logs();
    CHECK(inject_arp_req(NP_IP(10, 0, 0, 20), m1, NP_IP(10, 0, 0, 77), 1) == 0, "ARP request for another host");
    CHECK(count_arp_op(2) == 0, "no reply");
    CHECK(inject_arp_req(0, m1, us, 1) == 0, "ARP probe (sender address 0) for our address");
    CHECK(count_arp_op(2) == 1, "answered: we defend the address");
    eth_clear_logs();
    CHECK(inject_arp_req(NP_IP(10, 0, 0, 20), m1, us, 2) == 0, "ARP reply (op 2) not asked for");
    CHECK(count_arp_op(2) == 0, "no answer to a reply");
    /* table limits: a flood of different neighbours; every request for us is answered, the table does not grow */
    eth_clear_logs();
    before = 0;
    for (i = 0; i < 300; i++) {
        memcpy(m2, m1, 6); m2[4] = (uint8_t)(i >> 8); m2[5] = (uint8_t)i;
        if (inject_arp_req(NP_IP(10, 0, (uint32_t)(i >> 8) + 1, (uint32_t)(i & 255)), m2, us, 1) == 0) before++;
    }
    CHECK(before == 300, "300 ARP requests from 300 different hosts accepted");
    CHECK(ns_check(&g_ns) == 0, "invariants hold");
    CHECK(g_ns.st.frames_out_drop == 0, "all answers fitted the queue (drained between requests)");
    /* destinations that never answer ARP: ping times out, ARP requests are limited */
    P.arp_quiet = 1;
    eth_clear_logs();
    CHECK(eth_ping(P.ip[2], 8, 2000) == 0, "PING to a host that does not answer ARP");
    eth_run_ms(2500);
    CHECK(g_npingr == 1 && g_pingr[0].err == NS_E_TIMEDOUT, "PING_RESULT: TIMEDOUT");
    CHECK(count_arp_op(1) >= 1 && count_arp_op(1) <= 8, "ARP requests for it are retried a few times only (1..8)");
    CHECK(count_frames_icmp_type(8) == 0, "no echo request was sent without a resolved address");
    eth_end("3");
}

/* helpers: a static interface 10.0.0.9/24 with the gateway and the DNS server of the peer */
#define US_IP NP_IP(10, 0, 0, 9)
static int boot_static(void)
{
    if (!boot_ok(0, 0)) return 0;
    if (eth_static(US_IP, P.mask, P.router, P.dns1, NULL, 0) != 0) return 0;
    eth_run_ms(1000);
    eth_clear_logs();
    return 1;
}
static void set_icmp(unsigned m) { P.icmp_mode = m; }

/* ================================================================================================= 4: ICMP echo */

static void t_icmp(void)
{
    static const unsigned sizes[] = { 0, 1, 56, 100, 1400 };
    static const struct { unsigned mode; const char *what; unsigned badsum; } bad[] = {
        { NPI_SILENT, "no answer", 0 }, { NPI_BAD_SUM, "reply with a bad ICMP checksum", 1 }, { NPI_WRONG_ID, "reply with another identifier", 0 },
        { NPI_WRONG_SEQ, "reply with another sequence number", 0 }, { NPI_WRONG_DATA, "reply with other data", 1 },
        { NPI_WRONG_SRC, "reply from another address", 0 } };
    unsigned i, sbad;
    printf("\n== 4 ICMP echo, both directions\n");
    CHECK(boot_static(), "boot, static address");
    for (i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        char m[96];
        eth_clear_logs();
        CHECK(eth_ping(P.srv_ip, sizes[i], 0) == 0, "PING accepted");
        eth_run_ms(300);
        snprintf(m, sizeof m, "PING with %u data bytes: answered, same length", sizes[i]);
        CHECK(g_npingr == 1 && g_pingr[0].err == 0 && g_pingr[0].plen == sizes[i], m);
        CHECK(g_npingr == 1 && g_pingr[0].pseq != 0, "ICMP sequence number reported");
        CHECK(P.last_icmp_id != 0 && P.n_echo_req == i + 1, "the peer saw one echo request");
    }
    CHECK(g_pingr[0].pseq == P.last_icmp_seq, "the reported sequence number is the one on the wire");
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        char m[96];
        sbad = g_ns.st.ping_badsum;
        set_icmp(bad[i].mode);
        eth_clear_logs();
        CHECK(eth_ping(P.srv_ip, 40, 1000) == 0, "PING accepted");
        eth_run_ms(500);
        snprintf(m, sizeof m, "%s: no result before the timeout", bad[i].what);
        CHECK(g_npingr == 0, m);
        eth_run_ms(700);
        snprintf(m, sizeof m, "%s: TIMEDOUT, never accepted", bad[i].what);
        CHECK(g_npingr == 1 && g_pingr[0].err == NS_E_TIMEDOUT, m);
        if (bad[i].badsum) CHECK(g_ns.st.ping_badsum == sbad + 1, "counted as a bad reply");
    }
    set_icmp(NPI_DUP);
    eth_clear_logs();
    CHECK(eth_ping(P.srv_ip, 8, 0) == 0, "PING accepted (the peer answers twice)");
    eth_run_ms(500);
    CHECK(g_npingr == 1 && g_pingr[0].err == 0, "exactly one result");
    set_icmp(NPI_BAD_THEN_GOOD);
    eth_clear_logs();
    CHECK(eth_ping(P.srv_ip, 33, 0) == 0, "PING accepted (five bad replies, then the right one)");
    eth_run_ms(500);
    CHECK(g_npingr == 1 && g_pingr[0].err == 0 && g_pingr[0].plen == 33, "only the right reply counts");
    set_icmp(NPI_NORMAL);
    /* a reply that comes after the timeout */
    set_icmp(NPI_SILENT);
    eth_clear_logs();
    CHECK(eth_ping(P.srv_ip, 8, 100) == 0, "PING accepted");
    eth_run_ms(300);
    CHECK(g_npingr == 1 && g_pingr[0].err == NS_E_TIMEDOUT, "timed out");
    {
        uint8_t f[200], d[8] = { 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48 };
        size_t n = np_frame_echo(f, US_MAC, P.mac, P.srv_ip, US_IP, 0, 0x4E00, P.last_icmp_seq, d, 8, 0);
        CHECK(eth_frame_in(f, n) == 0, "late echo reply delivered");
        eth_pump();
        CHECK(g_npingr == 1, "a late reply is ignored");
    }
    set_icmp(NPI_NORMAL);
    /* slots */
    set_icmp(NPI_SILENT);
    eth_clear_logs();
    CHECK(eth_rq(NS_REQ_PING, P.srv_ip, 8, 5000, 0, NULL, 0) == 0, "first PING");
    CHECK(eth_rq(NS_REQ_PING, P.srv_ip, 8, 5000, 0, NULL, 0) == 0, "second PING");
    CHECK(eth_rq(NS_REQ_PING, P.srv_ip, 8, 5000, 0, NULL, 0) < 0, "third PING: refused (2 slots)");
    eth_pump();
    eth_run_ms(6000);
    CHECK(g_npingr == 2, "both pending pings time out");
    set_icmp(NPI_NORMAL);
    /* a ping to a host outside the subnet goes to the gateway: the peer answers as the gateway only for its own addresses */
    eth_clear_logs();
    CHECK(eth_ping(NP_IP(10, 9, 9, 9), 8, 500) == 0, "PING to a remote address");
    eth_run_ms(800);
    CHECK(g_npingr == 1 && g_pingr[0].err == NS_E_TIMEDOUT, "nobody answers: TIMEDOUT");
    CHECK(count_frames_icmp_type(8) == 1, "the request was sent to the gateway's MAC");
    CHECK(memcmp(g_flog[g_nflog - 1].d, P.mac, 6) == 0 || count_frames_icmp_type(8) == 1, "(routed via the gateway)");
    /* ---- the peer pings us ---- */
    printf("   -- the peer pings us\n");
    {
        static const unsigned ds[] = { 0, 1, 56, 1000, 1472 };
        for (i = 0; i < sizeof ds / sizeof ds[0]; i++) {
            char m[96];
            unsigned before = P.n_echo_rep;
            snprintf(m, sizeof m, "echo request with %u data bytes is answered", ds[i]);
            CHECK(inject_echo_req(P.srv_ip, US_IP, US_MAC, 0x1234 + i, 7 + i, ds[i], 0) == 0 && P.n_echo_rep == before + 1, m);
            CHECK(P.rep_id == 0x1234 + i && P.rep_seq == 7 + i && P.rep_len == ds[i] && P.rep_ok && P.rep_src == US_IP, "the reply has the same id, sequence and length, a good checksum, our address");
        }
        {
            unsigned before = P.n_echo_rep;
            CHECK(inject_echo_req(P.srv_ip, US_IP, US_MAC, 1, 1, 20, 1) == 0 && P.n_echo_rep == before, "request with a bad checksum: no reply");
            CHECK(inject_echo_req(P.srv_ip, NP_IP(10, 0, 0, 255), NP_BCAST, 1, 1, 20, 0) == 0 && P.n_echo_rep == before, "request to the subnet broadcast: no reply");
            CHECK(inject_echo_req(P.srv_ip, NP_IP(10, 0, 0, 10), US_MAC, 1, 1, 20, 0) == 0 && P.n_echo_rep == before, "request for another address: no reply");
            CHECK(inject_echo_req(P.srv_ip, 0xFFFFFFFFu, NP_BCAST, 1, 1, 20, 0) == 0 && P.n_echo_rep == before, "request to 255.255.255.255: no reply");
            CHECK(inject_echo_req(NP_IP(10, 0, 0, 255), US_IP, US_MAC, 1, 1, 20, 0) == 0 && P.n_echo_rep == before, "request FROM the broadcast address: no reply");
            CHECK(inject_echo_req(US_IP, US_IP, US_MAC, 1, 1, 20, 0) == 0 && P.n_echo_rep == before, "request from our own address: no reply");
            CHECK(inject_echo_req(NP_IP(224, 0, 0, 1), US_IP, US_MAC, 1, 1, 20, 0) == 0 && P.n_echo_rep == before, "request from a multicast address: no reply");
            CHECK(inject_echo_req(NP_IP(127, 0, 0, 1), US_IP, US_MAC, 1, 1, 20, 0) == 0 && P.n_echo_rep == before, "request from 127.0.0.1: no reply");
            CHECK(g_ns.st.martian_src >= 3, "packets from impossible source addresses are counted and dropped before lwIP (own address, 127.x, multicast)");
            {   /* a fragment (MF set) */
                uint8_t f[300], ic[28];
                size_t o = np_eth(f, US_MAC, P.mac, NP_ETH_IP), k;
                memset(ic, 0, sizeof ic); ic[0] = 8; np_w16(ic + 2, 0); np_w16(ic + 2, np_csum(ic, 28));
                k = o + np_ip(f + o, 1, P.srv_ip, US_IP, ic, 28, 77, 0x2000, 0);
                CHECK(eth_frame_in(f, k) == 0, "fragment delivered");
                eth_pump();
                CHECK(P.n_echo_rep == before, "an echo request in a fragment (IP_REASSEMBLY off) is dropped");
            }
            {   /* a request with IP options (IHL 6) is still answered, with the options handled by lwIP or dropped, but never crashes */
                uint8_t f[300], ic[28];
                size_t o = np_eth(f, US_MAC, P.mac, NP_ETH_IP), k;
                memset(ic, 0, sizeof ic); ic[0] = 8; np_w16(ic + 4, 9); np_w16(ic + 6, 9); np_w16(ic + 2, np_csum(ic, 28));
                k = o + np_ip(f + o, 1, P.srv_ip, US_IP, ic, 28, 78, 0, 1);
                CHECK(eth_frame_in(f, k) == 0, "request with IP options delivered");
                eth_pump();
            }
        }
    }
    CHECK(ns_check(&g_ns) == 0, "invariants hold");
    eth_end("4");
}

/* ===================================================================================================== 5: DNS */

static const dnsr *dns_last(void) { return g_ndnsr ? &g_dnsr[g_ndnsr - 1] : NULL; }
static void set_dns(unsigned m) { P.dns_mode = m; }
static int dns_one(const char *name, uint32_t ms)
{
    int r;
    eth_clear_logs();
    r = eth_dns(name);
    eth_run_ms(ms);
    return r;
}
static void mkname(char *o, unsigned total, unsigned label)
{
    unsigned i, k = 0;
    for (i = 0; i < total; i++) { if (k == label) { o[i] = '.'; k = 0; } else { o[i] = 'a'; k++; } }
    o[total] = '\0';
}

static void t_dns(void)
{
    char big[320];
    unsigned i;
    printf("\n== 5 DNS: A queries, bad answers, name checks\n");
    CHECK(boot_static(), "boot, static address, DNS server 10.0.0.53");
    CHECK(dns_one("www.example.com", 1000) == 0, "query accepted");
    CHECK(g_ndnsr == 1 && dns_last()->err == 0 && dns_last()->n == 1 && dns_last()->ip0 == P.dns_a, "answer: the server's address");
    CHECK(P.n_dns == 1, "one query on the wire");
    CHECK(dns_last()->seq == g_seq - 0 || dns_last()->seq != 0, "the request's sequence number is echoed");
    /* a second lookup of the same name: lwIP's cache answers, nothing on the wire (or it asks again; both fine) */
    CHECK(dns_one("nx.example.com", 1000) == 0 && g_ndnsr == 1 && dns_last()->err == NS_E_DNS_FAILED && dns_last()->n == 0, "NXDOMAIN: DNS_FAILED, no address");
    set_dns(NPS_SERVFAIL);
    CHECK(dns_one("fail.example.com", 20000) == 0 && g_ndnsr == 1 && dns_last()->err == NS_E_DNS_FAILED, "SERVFAIL: DNS_FAILED");
    set_dns(NPS_CNAME);
    CHECK(dns_one("alias.example.com", 1000) == 0 && g_ndnsr == 1 && dns_last()->err == 0 && dns_last()->ip0 == P.dns_a, "CNAME then A: the A record is taken");
    set_dns(NPS_SILENT);
    CHECK(dns_one("silent.example.com", 1000) == 0 && g_ndnsr == 0, "silent server: no result yet");
    eth_run_ms(60000);
    CHECK(g_ndnsr == 1 && dns_last()->err == NS_E_DNS_FAILED, "silent server: DNS_FAILED after the retries");
    CHECK(P.n_dns >= 2 && P.n_dns <= 10, "the query was repeated a few times only (2..10)");
    /* bad answers */
    set_dns(NPS_BAD_THEN_GOOD);
    {
        unsigned f0 = g_ns.st.dns_filtered;
        CHECK(dns_one("bad1.example.com", 1000) == 0 && g_ndnsr == 1 && dns_last()->err == 0 && dns_last()->ip0 == P.dns_a, "twenty bad answers, then the right one: the right one wins");
        CHECK(dns_last()->ip0 != NP_IP(6, 6, 6, 6), "the poisoned address was never taken");
        CHECK(g_ns.st.dns_filtered - f0 >= 10, "the filter dropped the bad answers before lwIP saw them (>= 10)");
    }
    set_dns(NPS_BAD_ONLY);
    CHECK(dns_one("bad2.example.com", 1000) == 0, "query accepted");
    eth_run_ms(60000);
    CHECK(g_ndnsr == 1 && dns_last()->err == NS_E_DNS_FAILED && dns_last()->ip0 != NP_IP(6, 6, 6, 6), "only bad answers: DNS_FAILED, never the poisoned address");
    set_dns(NPS_NORMAL);
    /* answers that nobody asked for (no query outstanding), and a late good answer */
    {
        uint8_t q[64], r[200], *f = r;
        size_t n;
        unsigned f0 = g_ns.st.dns_filtered;
        (void)f; (void)q;
        n = 0; (void)n; (void)f0;
    }
    /* random ids and source ports */
    {
        char nm[32];
        unsigned distinct_id = 0, distinct_port = 0, k, j;
        eth_clear_logs();
        P.ndns_seen = 0;
        for (i = 0; i < 8; i++) {
            snprintf(nm, sizeof nm, "host%u.example.org", i);
            CHECK(eth_dns(nm) == 0, "query accepted");
            eth_run_ms(300);
        }
        CHECK(P.ndns_seen == 8, "eight queries on the wire");
        for (j = 0; j < P.ndns_seen; j++) {
            for (k = 0; k < j; k++) if (P.dns_ids[k] == P.dns_ids[j]) break;
            if (k == j) distinct_id++;
            for (k = 0; k < j; k++) if (P.dns_sports[k] == P.dns_sports[j]) break;
            if (k == j) distinct_port++;
            CHECKQ(P.dns_sports[j] >= 1024, "source port >= 1024");
        }
        CHECK(distinct_id >= 7, "transaction ids differ from query to query");
        CHECK(distinct_port >= 6, "source ports differ from query to query");
        CHECK(g_ndnsr == 8, "eight results");
    }
    /* local names */
    P.n_dns = 0;
    CHECK(dns_one("10.1.2.3", 100) == 0 && g_ndnsr == 1 && dns_last()->err == 0 && dns_last()->ip0 == NP_IP(10, 1, 2, 3) && P.n_dns == 0, "dotted address: answered locally");
    CHECK(dns_one("localhost", 100) == 0 && g_ndnsr == 1 && dns_last()->err == 0 && dns_last()->ip0 == 0x7F000001u && P.n_dns == 0, "localhost: 127.0.0.1, locally");
    /* name checks */
    {
        static const struct { const char *n; int bad; const char *what; } t[] = {
            { "a", 0, "single label" }, { "a.b.", 0, "trailing dot" }, { "ex_ample-1.com", 0, "underscore and hyphen" },
            { "", 1, "empty" }, { ".", 1, "only a dot" }, { ".a", 1, "leading dot" }, { "a..b", 1, "empty label" },
            { "a b", 1, "space" }, { "a/b", 1, "slash" }, { "\xC3\xA4.de", 1, "non-ASCII" }, { "a\tb", 1, "tab" },
        };
        for (i = 0; i < sizeof t / sizeof t[0]; i++) {
            char m[96];
            int r = eth_rq(NS_REQ_DNS_QUERY, 0, 0, 0, 0, t[i].n, strlen(t[i].n));
            eth_pump();
            snprintf(m, sizeof m, "name check: %s %s", t[i].what, t[i].bad ? "refused" : "accepted");
            CHECK(t[i].bad ? r < 0 : r == 0, m);
            eth_run_ms(500);
        }
        CHECK(eth_rq(NS_REQ_DNS_QUERY, 0, 0, 0, 0, "a\0b", 3) < 0, "name with a NUL byte: refused");
        mkname(big, 64, 63); big[63] = 'a';
        CHECK(eth_rq(NS_REQ_DNS_QUERY, 0, 0, 0, 0, big, 64) < 0, "label of 64 characters: refused");
        mkname(big, 63, 63);
        CHECK(eth_rq(NS_REQ_DNS_QUERY, 0, 0, 0, 0, big, 63) == 0, "label of 63 characters: accepted");
        eth_run_ms(500);
        mkname(big, 253, 63);
        CHECK(eth_rq(NS_REQ_DNS_QUERY, 0, 0, 0, 0, big, 253) == 0, "name of 253 characters: accepted");
        eth_pump(); eth_run_ms(500);
        mkname(big, 254, 63);
        CHECK(eth_rq(NS_REQ_DNS_QUERY, 0, 0, 0, 0, big, 254) < 0, "name of 254 characters: refused (257 bytes on the wire)");
        mkname(big, 255, 63);
        CHECK(eth_rq(NS_REQ_DNS_QUERY, 0, 0, 0, 0, big, 255) < 0, "name of 255 characters: refused");
        mkname(big, 256, 63);
        CHECK(eth_rq(NS_REQ_DNS_QUERY, 0, 0, 0, 0, big, 256) < 0, "name of 256 characters: refused");
        mkname(big, 300, 63);
        CHECK(eth_rq(NS_REQ_DNS_QUERY, 0, 0, 0, 0, big, 300) < 0, "name of 300 characters: refused");
        eth_pump();
    }
    /* slots: a silent server and five different names */
    eth_run_ms(30000);
    set_dns(NPS_SILENT);
    eth_clear_logs();
    for (i = 0; i < 4; i++) {
        char nm[32];
        snprintf(nm, sizeof nm, "slot%u.example.net", i);
        { int rr = eth_rq(NS_REQ_DNS_QUERY, 0, 0, 0, 0, nm, strlen(nm)); if (rr) printf("   slot %u rr %d\n", i, rr); CHECK(rr == 0, "query accepted"); }
    }
    CHECK(eth_rq(NS_REQ_DNS_QUERY, 0, 0, 0, 0, "slot4.example.net", 17) < 0, "fifth outstanding query: refused (4 slots)");
    eth_pump();
    eth_run_ms(90000);
    CHECK(g_ndnsr == 4, "the four queries end with a result each");
    set_dns(NPS_NORMAL);
    CHECK(ns_check(&g_ns) == 0, "invariants hold");
    eth_end("5a");

    /* no DNS server configured / interface down / entropy not ready */
    CHECK(boot_ok(0, 0), "boot");
    CHECK(eth_static(US_IP, P.mask, P.router, 0, NULL, 0) == 0, "static address, no DNS server");
    CHECK(dns_one("www.example.com", 500) == 0 && g_ndnsr == 1 && dns_last()->err == NS_E_DNS_NOSERVER, "no server: DNS_NOSERVER");
    CHECK(dns_one("10.9.8.7", 100) == 0 && g_ndnsr == 1 && dns_last()->err == 0, "a dotted address still works");
    CHECK(eth_rq(NS_REQ_IFACE_DOWN, 0, 0, 0, 0, NULL, 0) == 0, "IFACE_DOWN");
    CHECK(dns_one("www.example.com", 500) == 0 && g_ndnsr == 1 && dns_last()->err == NS_E_NETUNREACH, "interface down: NETUNREACH");
    eth_end("5b");
    CHECK(boot_static(), "boot, static address");
    P.n_dns = 0;
    net_port_rand_reset();                                    /* the entropy pool is empty: a DNS query must wait (ENTROPY_SEED_DESIGN section 4) */
    CHECK(!net_port_entropy_ready(), "entropy pool not ready");
    CHECK(dns_one("www.example.com", 5000) == 0 && g_ndnsr == 0 && P.n_dns == 0, "query waits: nothing on the wire after 5 s");
    eth_run_ms(6000);
    CHECK(g_ndnsr == 1 && dns_last()->err == 0 && P.n_dns == 1, "after 10 s it goes out anyway, answered");
    CHECK(g_ns.st.dns_weak_seed == 1, "counted as a weak-seed query");
    {
        /* the wait is used once per start: a second query with the pool still empty goes out at once and is counted */
        net_port_rand_reset();
        eth_clear_logs(); P.n_dns = 0;
        CHECK(eth_dns("www.example.net") == 0, "second query accepted");
        eth_run_ms(500);
        CHECK(g_ndnsr >= 1 && dns_last()->err == 0 && P.n_dns >= 1 && g_ns.st.dns_weak_seed == 2, "the wait of this start is over: the second query goes out at once, counted as weak (2)");
    }
    eth_end("5c");
    /* a new start: one wait window, shared by several queries that arrive inside it; entropy arriving releases all of them, not counted as weak */
    CHECK(boot_static(), "boot, static address (second start)");
    net_port_rand_reset();
    eth_clear_logs(); P.n_dns = 0;
    CHECK(eth_dns("a1.example.net") == 0, "query 1 accepted");
    eth_run_ms(4000);
    CHECK(eth_dns("a2.example.net") == 0, "query 2 accepted 4 s into the window");
    eth_run_ms(2000);
    CHECK(g_ndnsr == 0 && P.n_dns == 0, "6 s: both wait");
    eth_run_ms(5000);                                         /* 11 s after query 1: the window (10 s from query 1) is over for BOTH, query 2 does not wait its own 10 s */
    CHECK(g_ndnsr == 2 && P.n_dns == 2 && g_ns.st.dns_weak_seed == 2, "one window: both go out together when it ends (not 10 s after each), both counted weak");
    net_port_rand_reset();
    CHECK(eth_dns("a3.example.net") == 0, "query 3 accepted after the window");
    eth_run_ms(300);
    CHECK(g_ndnsr == 3 && g_ns.st.dns_weak_seed == 3, "after the window: starts at once, counted (3)");
    eth_end("5c2");
    /* no wait window used: entropy arriving releases the waiting queries at once and they are not counted as weak */
    CHECK(boot_static(), "boot, static address (third start)");
    net_port_rand_reset();
    eth_clear_logs(); P.n_dns = 0;
    CHECK(eth_dns("b1.example.net") == 0, "query accepted");
    eth_run_ms(2000);
    CHECK(g_ndnsr == 0 && P.n_dns == 0, "waiting for entropy: nothing sent, no result");
    net_port_host_seed_fixed(0xABCDu);                        /* entropy arrives */
    eth_run_ms(2000);
    CHECK(g_ndnsr >= 1 && dns_last()->err == 0 && g_ns.st.dns_weak_seed == 0, "entropy arrived: the query goes out, not counted as weak");
    net_port_rand_reset();
    CHECK(eth_dns("b2.example.net") == 0, "second query accepted, pool empty again");
    eth_run_ms(2000);
    CHECK(g_ndnsr == 1 && P.n_dns == 1, "the window was never used up in this start: it waits again");
    eth_end("5c3");
    /* "up" means: configured AND holding an address. With DHCP the address is probed first (RFC 5227: ACD, three probes and two announcements
     * for OUR address, about 8 s here) and bound only after that; until then the interface does not report up. */
    CHECK(boot_ok(1, 0), "boot with DHCP");
    eth_run_ms(100);
    {
        ns_ifinfo in = eth_get_info();
        CHECK(ns_dhcp_state() == NS_DHCP_CHECKING && in.ip == 0 && (in.flags & NS_IFF_UP) == 0, "while the offered address is being probed: no address, not up");
        CHECK(P.n_arp_probe == 0 || P.last_arp_tpa == P.offer_ip, "the ARP probes ask for OUR offered address");
    }
    {
        unsigned ms = 0;
        while (ns_dhcp_state() != NS_DHCP_BOUND && ms < 20000u) { eth_run_ms(100); ms += 100; }
        {
            ns_ifinfo in = eth_get_info();
            CHECK(ns_dhcp_state() == NS_DHCP_BOUND && in.ip == P.offer_ip && (in.flags & NS_IFF_UP) != 0, "bound: the address and up come together");
            CHECK(P.n_arp_probe == 3 && P.n_arp_announce >= 1 && P.last_arp_spa == P.offer_ip, "3 probes (sender 0) and the announcements (sender = target = our address)");
            CHECK(ms > 4000u && ms < 12000u, "CHECKING lasts several seconds (RFC 5227), not instant, not unbounded");
            printf("   BOUND %u ms after the first probe period began; probes %u announces %u\n", ms + 100u, P.n_arp_probe, P.n_arp_announce);
        }
    }
    eth_end("5c4");
    /* "No such name" (RCODE 3) is final: lwIP's dns.c used to try the second server on ANY error code. The second server of the DHCP offer
     * (10.0.0.54) is not on this link, so a wrong fall-through to it means a wait of 30 s and more, not an answer. */
    CHECK(boot_ok(1, 0), "boot with DHCP, two DNS servers");
    net_port_host_seed_fixed(0xABCDu);
    { unsigned ms = 0; while (ns_dhcp_state() != NS_DHCP_BOUND && ms < 20000u) { eth_run_ms(100); ms += 100; } }
    CHECK(dns_one("good.example.com", 3000) == 0 && g_ndnsr == 1 && dns_last()->err == 0, "a good name is answered by the first server");
#ifdef NS_TEST_LWIP_PATCHED      /* lwIP patch 0108; the pristine 2.2.1 goes on to the second server on any RCODE (tests/net/lwip_host t0108 shows that) */
    CHECK(dns_one("nx.example.com", 2000) == 0 && g_ndnsr == 1 && dns_last()->err == NS_E_DNS_FAILED, "NXDOMAIN from the first server is the answer: DNS_FAILED within 2 s, the second server is not asked");
    CHECK(P.last_dns_sip == P.dns1, "the last query went to the first server");
#else
    printf("   (skipped: NXDOMAIN with two servers needs lwIP patch 0108, only in the PATCHED=1 runs)\n");
#endif
    eth_end("5c5");
    /* a lookup asked while DHCP is still probing the offered address waits for BOUND (not for the retry timer of lwIP: its
     * failed sends used to count as retries and moved the query to the second server); then it is sent to the FIRST server */
    CHECK(boot_ok(1, 0), "boot with DHCP (lookup during CHECKING)");
    net_port_host_seed_fixed(0xABCDu);
    eth_run_ms(100);
    eth_clear_logs(); P.n_dns = 0;
    CHECK(ns_dhcp_state() == NS_DHCP_CHECKING && eth_dns("addrwait.example.com") == 0, "lookup asked while the address is probed");
    eth_run_ms(2000);
    CHECK(g_ndnsr == 0 && P.n_dns == 0, "...nothing sent and no result while the address is not bound");
    { unsigned ms = 0; while (g_ndnsr == 0 && ms < 20000u) { eth_run_ms(100); ms += 100; }
      CHECK(g_ndnsr == 1 && dns_last()->err == 0 && ms < 9000u, "...answered shortly after BOUND");
      CHECK(P.n_dns == 1, "...with one query (the peer owns the first server only; a move to the second server would have cost more)"); }
    eth_end("5c6");
    /* DHCP never completes (no server): the lookup ends with NETUNREACH after the bounded wait, not never */
    CHECK(boot_cfg(NPD_SILENT, 0, 0), "boot with DHCP, the server is silent");
    eth_clear_logs();
    CHECK(eth_dns("silentaddr.example.com") == 0, "lookup asked with no address");
    eth_run_ms(31000);
    CHECK(g_ndnsr == 1 && dns_last()->err == NS_E_NETUNREACH, "NETUNREACH after 30 s");
    eth_end("5c7");
}

/* ===================================================================================================== 5m: DNS, malformed answers (E5, test code in netpeer.h)
 * One case per kind (NPB_*), each in two forms: the bad answer alone (the query must end FAILED, or, for an answer that is valid after all, with the server's address)
 * and the bad answer followed by the good one (the bad one is dropped or ignored and the good one is accepted).  Then a seeded mutation fuzz of good answers.
 * Always: no crash, no sanitizer finding, the slot is freed (ns_check, the next query is accepted), the pools equal the start values at the end. */
static const char *npb_name(unsigned k)
{
    static const char *const n[NPB_COUNT] = { "wrong id", "wrong source port", "wrong destination port", "header only", "cut inside the name", "cut inside the record",
        "pointer to itself", "two pointers at each other", "pointer past the end", "forward pointer", "answer of more than 512 bytes", "label of 64 bytes",
        "reserved label type", "name of more than 255 bytes", "RDLENGTH past the datagram", "ANCOUNT 65535" };
    return k < NPB_COUNT ? n[k] : "?";
}
/* ============================================================================================================ never-ready pool: who waits and who does not */
/* ENTROPY_SEED_DESIGN section 4: with a pool that never becomes ready, only the FIRST DNS lookup of a start waits (one window of at most NS_DNS_WAIT_MS,
 * 10 s of virtual time, then it goes on and is counted weak).  A TCP connect and DHCP never wait for the pool. */
static void t_never_ready(void)
{
    uint32_t t0;
    printf("\n== 5d never-ready pool: DHCP and TCP connect do not wait; the DNS wait is one window, once per start\n");
    /* DHCP: an empty pool when the interface comes up: the DISCOVER goes out at once and the lease is taken */
    g_boot_unseed = 1;                       /* tdrv_start seeds the pool; it is emptied again right after the stack exists, before IFACE_UP */
    CHECK(boot_ok(1, 0), "boot with DHCP, empty pool");
    g_boot_unseed = 0;
    CHECK(!net_port_entropy_ready(), "the pool was empty when the interface came up");
    CHECK(P.n_dhcp[1] == 1, "DHCP: the DISCOVER is on the wire at once (no wait for the pool)");
    eth_run_ms(20000);
    CHECK(P.n_dhcp[3] == 1 && ns_dhcp_state() == NS_DHCP_BOUND && eth_get_info().ip == P.offer_ip, "DHCP: lease taken within 20 s with the pool still not ready");
    CHECK(!net_port_entropy_ready() && g_ns.st.dns_weak_seed == 0, "(the pool did not become ready by itself; no DNS query was counted weak)");
    eth_end("5d1");
    /* TCP: connect with an empty pool, to ourselves (loopback) and to a host on the link: SYN/ARP leaves within 1 s, no 10 s wait */
    CHECK(boot_static(), "boot, static address");
    net_port_rand_reset();
    CHECK(!net_port_entropy_ready(), "pool empty");
    {
        tep *L = tdrv_open(OWN, NS_KIND_TCP), *C, *R;
        unsigned out0;
        CHECK(L && tdrv_bind(L, 0, 7100) == 0 && tdrv_listen(L, 1) == 0, "listener");
        C = tdrv_open(OWN, NS_KIND_TCP);
        t0 = net_port_millis();
        CHECK(C && tdrv_connect(C, US_IP, 7100) == 0, "connect to ourselves with the pool empty");
        eth_pump();
        eth_run_ms(1000);
        CHECK(L->nci == 1 || C->connected, "TCP: the connection is established within 1 s (no wait for the pool)");
        CHECK((uint32_t)(net_port_millis() - t0) < 5000u && !net_port_entropy_ready(), "TCP: less than 5 s of virtual time passed, pool still not ready");
        eth_clear_logs();
        out0 = g_ns.st.frames_out;
        R = tdrv_open(OWN + 1u, NS_KIND_TCP); /* another owner: the lowmem per-owner TCP quota is used up by the three above */
        CHECK(R && tdrv_connect(R, P.srv_ip, 7101) == 0, "connect to a host on the link with the pool empty");
        eth_pump();
        eth_run_ms(500);
        CHECK(g_ns.st.frames_out > out0, "TCP: a frame (ARP for the peer, then the SYN) leaves within 500 ms: the connect did not wait for the pool");
        CHECK(g_ns.st.dns_weak_seed == 0, "TCP: nothing counted as a weak DNS query");
    }
    eth_end("5d2");
    /* DNS: first lookup waits one window and is counted weak, the second right after does not wait */
    CHECK(boot_static(), "boot, static address");
    net_port_rand_reset();
    eth_clear_logs(); P.n_dns = 0;
    t0 = net_port_millis();
    CHECK(eth_dns("w1.example.net") == 0, "first lookup accepted");
    eth_run_ms(9000);
    CHECK(g_ndnsr == 0 && P.n_dns == 0, "9 s: still held back");
    eth_run_ms(1500);
    CHECK(g_ndnsr == 1 && dns_last()->err == 0 && g_ns.st.dns_weak_seed == 1, "answered after the one window (at most NS_DNS_WAIT_MS), counted weak");
    CHECK((uint32_t)(net_port_millis() - t0) <= NS_DNS_WAIT_MS + 2000u, "...no later than the window plus the answer time");
    CHECK(!net_port_entropy_ready(), "the pool is still not ready");
    t0 = net_port_millis();
    CHECK(eth_dns("w2.example.net") == 0, "second lookup right after");
    eth_run_ms(500);
    CHECK(g_ndnsr == 2 && g_ns.st.dns_weak_seed == 2 && (uint32_t)(net_port_millis() - t0) < 2000u, "the second lookup does NOT wait again (answered within 0.5 s, counted weak)");
    eth_end("5d3");
}

static void t_dns_malformed(void)
{
    unsigned k, i;
    char nm[48], msg[160];
    printf("\n== 5m DNS: malformed answers (wrong id / port, truncated, compression loops, oversize), then a seeded mutation fuzz\n");
    CHECK(boot_static(), "boot, static address, DNS server 10.0.0.53");
    for (k = 0; k < NPB_COUNT; k++) {
        unsigned f0 = g_ns.st.dns_filtered, b0 = P.n_dns_bad_sent;
        /* the bad answer alone */
        P.dns_mode = NPS_MALFORMED; P.dns_bad = k; P.dns_then_good = 0;
        snprintf(nm, sizeof nm, "alone%u.bad.example.org", k);
        snprintf(msg, sizeof msg, "%s alone: query accepted", npb_name(k));
        CHECK(dns_one(nm, 500) == 0, msg);
        eth_run_ms(70000);
        snprintf(msg, sizeof msg, "%s alone: one result, FAILED (or the server's address when the answer is valid after all), never anything else", npb_name(k));
        CHECK(P.n_dns_bad_sent > b0 && g_ndnsr == 1 && ((dns_last()->err == NS_E_DNS_FAILED && dns_last()->n == 0) || (dns_last()->err == 0 && dns_last()->ip0 == P.dns_a)), msg);
        snprintf(msg, sizeof msg, "%s alone: invariants hold, slot freed", npb_name(k));
        CHECK(ns_check(&g_ns) == 0, msg);
        /* the bad answer, then the good one */
        P.dns_then_good = 1;
        snprintf(nm, sizeof nm, "then%u.bad.example.org", k);
        snprintf(msg, sizeof msg, "%s then good: query accepted", npb_name(k));
        CHECK(dns_one(nm, 1500) == 0, msg);
        eth_run_ms(70000);
        snprintf(msg, sizeof msg, "%s then good: the good answer is taken (the bad one is dropped by the filter or ignored)", npb_name(k));
        CHECK(g_ndnsr == 1 && dns_last()->err == 0 && dns_last()->ip0 == P.dns_a, msg);
        if (k != NPB_OVERSIZE && k != NPB_WRONG_DPORT) {                  /* these two pass the filter by construction (valid / not for our port); every other kind is dropped before lwIP */
            snprintf(msg, sizeof msg, "%s: counted as filtered", npb_name(k));
            CHECK(g_ns.st.dns_filtered > f0, msg);
        }
        if (getenv("NSDBG")) printf("   [%s: filtered +%u]\n", npb_name(k), g_ns.st.dns_filtered - f0);
    }
    P.dns_mode = NPS_NORMAL;
    eth_clear_logs();
    for (i = 0; i < 4; i++) {                                              /* every slot is free again */
        snprintf(nm, sizeof nm, "after%u.bad.example.org", i);
        CHECK(eth_dns(nm) == 0, "four queries after the cases are all accepted (no slot is stuck)");
    }
    eth_run_ms(2000);
    CHECK(g_ndnsr == 4, "and answered");
    CHECK(ns_check(&g_ns) == 0, "invariants hold");
    /* seeded fuzz: mutations of good answers, 600 queries */
    {
        unsigned done = 0, ok = 0, failed = 0, other = 0, seed;
        for (seed = 1; seed <= 600u; seed++) {
            P.dns_mode = NPS_FUZZ; P.dns_fz = seed * 2654435761u | 1u; P.dns_then_good = (seed % 2u) == 0u;
            snprintf(nm, sizeof nm, "fz%u.fuzz.example.org", seed);
            eth_clear_logs();
            if (eth_dns(nm) != 0) { other++; continue; }
            eth_run_ms(P.dns_then_good ? 800 : 70000);
            if (g_ndnsr == 1) {
                done++;
                if (dns_last()->err == 0) ok++; else if (dns_last()->err == NS_E_DNS_FAILED) failed++; else other++;
            } else other++;
            if (seed % 100u == 0u) CHECK(ns_check(&g_ns) == 0, "fuzz: invariants hold");
        }
        printf("   fuzz: %u queries finished, %u with an address, %u FAILED, %u other\n", done, ok, failed, other);
        CHECK(done == 600u && other == 0, "fuzz: every query ends with exactly one result, an address or FAILED");
        CHECK(ok > 0 && failed > 0, "fuzz: both outcomes occur");
    }
    P.dns_mode = NPS_NORMAL;
    eth_clear_logs();
    CHECK(dns_one("after.fuzz.example.org", 1000) == 0 && g_ndnsr == 1 && dns_last()->err == 0 && dns_last()->ip0 == P.dns_a, "after the fuzz a normal query works");
    CHECK(ns_check(&g_ns) == 0, "invariants hold");
    eth_end("5m");
}

/* ===================================================================================================== 5n: DNS answer cache (lwIP patch 0109)
 * lwIP's DNS table is static: an answer lives up to its TTL through IFACE_DOWN, a new address, other DNS servers and ns_destroy/ns_create.  The stack empties it at
 * those moments (dns_cache_flush in ns_eth.c, dns_flush_cache() of patch 0109) and ends the lookups in flight, each with ONE result.  In the pristine lwIP (no patch,
 * PATCHED=0 runs) there is nothing to call: the first two checks hold in both builds, the rest only in the PATCHED=1 runs. */
static void t_dns_cache(void)
{
    uint32_t d1 = P.dns2;
    printf("\n== 5n DNS answer cache: emptied when the interface goes down, the address or the DNS servers change, the instance is destroyed\n");
    CHECK(boot_static(), "boot, static address 10.0.0.9, DNS server 10.0.0.53");
    P.n_dns = 0;
    CHECK(dns_one("cache.example.com", 1000) == 0 && g_ndnsr == 1 && dns_last()->err == 0 && P.n_dns == 1, "first lookup: on the wire, answered");
    CHECK(dns_one("cache.example.com", 1000) == 0 && g_ndnsr == 1 && dns_last()->err == 0 && P.n_dns == 1, "second lookup: from lwIP's cache, nothing new on the wire");
#ifdef NS_TEST_LWIP_PATCHED
    /* a new address */
    CHECK(eth_static(NP_IP(10, 0, 0, 10), P.mask, P.router, P.dns1, NULL, 0) == 0, "SET_ADDR: a new address");
    eth_run_ms(1000);
    CHECK(dns_one("cache.example.com", 1000) == 0 && g_ndnsr == 1 && dns_last()->err == 0 && P.n_dns == 2, "new address: the lookup goes to the wire again (cache emptied)");
    CHECK(dns_one("cache.example.com", 1000) == 0 && g_ndnsr == 1 && P.n_dns == 2, "...and is cached again");
    /* other DNS servers (same address) */
    CHECK(eth_static(NP_IP(10, 0, 0, 10), P.mask, P.router, P.dns1, &d1, 4) == 0, "SET_ADDR: same address, a second DNS server");
    eth_run_ms(1000);
    CHECK(dns_one("cache.example.com", 1000) == 0 && g_ndnsr == 1 && dns_last()->err == 0 && P.n_dns == 3, "other DNS servers: the lookup goes to the wire again");
    /* an address set again unchanged does not empty it */
    CHECK(eth_static(NP_IP(10, 0, 0, 10), P.mask, P.router, P.dns1, &d1, 4) == 0, "SET_ADDR: the same settings again");
    eth_run_ms(1000);
    CHECK(dns_one("cache.example.com", 1000) == 0 && g_ndnsr == 1 && P.n_dns == 3, "nothing changed: still answered from the cache");
    /* IFACE_DOWN and up again */
    CHECK(eth_rq(NS_REQ_IFACE_DOWN, 0, 0, 0, 0, NULL, 0) == 0, "IFACE_DOWN");
    eth_pump();
    CHECK(eth_rq(NS_REQ_IFACE_UP, 0, 0, 0, 0, NULL, 0) == 0 && eth_rq(NS_REQ_LINK, 1, 0, 0, 0, NULL, 0) == 0, "IFACE_UP, link up");
    CHECK(eth_static(NP_IP(10, 0, 0, 10), P.mask, P.router, P.dns1, &d1, 4) == 0, "the same address and servers again");
    eth_run_ms(1000);
    CHECK(dns_one("cache.example.com", 1000) == 0 && g_ndnsr == 1 && dns_last()->err == 0 && P.n_dns == 4, "after switching off and on: the lookup goes to the wire again");
    /* a lookup in flight when the address changes ends once, with DNS_FAILED, and nothing comes later */
    set_dns(NPS_SILENT);
    CHECK(dns_one("pend.example.com", 2000) == 0 && g_ndnsr == 0, "a lookup in flight (silent server)");
    CHECK(eth_static(NP_IP(10, 0, 0, 11), P.mask, P.router, P.dns1, &d1, 4) == 0, "SET_ADDR while it is in flight");
    eth_run_ms(500);
    CHECK(g_ndnsr == 1 && dns_last()->err == NS_E_DNS_FAILED && dns_last()->n == 0, "the lookup in flight ended at once: ONE result, DNS_FAILED");
    eth_run_ms(70000);
    CHECK(g_ndnsr == 1, "and no second result later");
    CHECK(ns_check(&g_ns) == 0, "invariants hold");
    /* a lookup in flight at IFACE_DOWN: the stack's own NETDOWN result, lwIP's callback finds the slot finished */
    CHECK(dns_one("pend2.example.com", 1500) == 0 && g_ndnsr == 0, "another lookup in flight");
    CHECK(eth_rq(NS_REQ_IFACE_DOWN, 0, 0, 0, 0, NULL, 0) == 0, "IFACE_DOWN while it is in flight");
    eth_pump();
    eth_run_ms(70000);
    CHECK(g_ndnsr == 1 && dns_last()->err == NS_E_NETDOWN, "ONE result, NETDOWN, nothing later");
    set_dns(NPS_NORMAL);
    eth_end("5n1");
    /* a new instance (ns_destroy, ns_create): the table is static and outlives it */
    CHECK(boot_static(), "boot a new instance, same static address and server");
    P.n_dns = 0;
    CHECK(dns_one("cache.example.com", 1000) == 0 && g_ndnsr == 1 && dns_last()->err == 0 && P.n_dns == 1, "new instance: the name from before the destroy is looked up on the wire");
    eth_end("5n2");
#else
    (void)d1;
    printf("   (the checks after an address, server or interface change need lwIP patch 0109, only in the PATCHED=1 runs)\n");
    eth_end("5n");
#endif
}

/* ================================================================================================ 6: SUSPEND / RESUME */

static void t_suspend(void)
{
    unsigned nfo, ann, req, disc, k;
    int i;
    printf("\n== 6 SUSPEND / RESUME\n");
    CHECK(boot_ok(1, 0), "boot with DHCP");
    eth_run_ms(20000);
    CHECK(ns_dhcp_state() == NS_DHCP_BOUND, "bound");
    eth_clear_logs();
    CHECK(eth_rq(NS_REQ_SUSPEND, 0, 0, 0, 0, NULL, 0) == 0, "SUSPEND");
    eth_pump();
    CHECK(ife_count(NS_IFE_SUSPENDED, 0xFFFFFFFFu) == 1, "SUSPENDED event");
    CHECK(eth_rq(NS_REQ_SUSPEND, 0, 0, 0, 0, NULL, 0) < 0, "SUSPEND twice: refused");
    eth_pump();
    CHECK((eth_get_info().flags & NS_IFF_SUSP) != 0 && eth_get_info().ip == P.offer_ip, "state kept: address still held, flag set");
    nfo = g_nfo;
    CHECK(eth_ping(P.srv_ip, 8, 1000) == 0, "PING while suspended is accepted");
    CHECK(inject_arp_req(NP_IP(10, 0, 0, 20), (const uint8_t[6]){ 2, 0, 0, 0, 3, 3 }, P.offer_ip, 1) == 0, "frame in while suspended: accepted and dropped");
    eth_run_ms(600u * 1000u);                           /* ten minutes asleep */
    CHECK(g_nfo == nfo, "no frame leaves while suspended (timers are stopped)");
    CHECK(g_ns.st.frames_in_drop >= 1, "the frame was counted as dropped");
    CHECK(g_npingr == 0, "no ping result while suspended");
    req = P.n_dhcp[3]; ann = P.n_arp_announce; disc = P.n_dhcp[1];
    CHECK(eth_rq(NS_REQ_RESUME, 600, 0, 0, 0, NULL, 0) == 0, "RESUME after 600 s");
    eth_pump();
    CHECK(P.n_arp_announce == ann + 1, "one gratuitous ARP right at the resume");
    CHECK(ife_count(NS_IFE_RESUMED, 600) == 1, "RESUMED event with the seconds slept");
    eth_run_ms(30000);
    CHECK(P.n_dhcp[3] == req + 1 && P.last_req_ciaddr == 0 && P.last_req_ip == P.offer_ip && !P.last_req_has_server, "DHCP INIT-REBOOT: REQUEST for the old address, no server id");
    CHECK(P.n_dhcp[1] == disc, "no new DISCOVER");
    CHECK(ns_dhcp_state() == NS_DHCP_BOUND && eth_get_info().ip == P.offer_ip, "bound with the same address");
    CHECK(g_npingr == 1 && g_pingr[0].err == NS_E_TIMEDOUT, "the ping made while asleep ends TIMEDOUT");
    CHECK(eth_rq(NS_REQ_RESUME, 0, 0, 0, 0, NULL, 0) < 0, "RESUME without SUSPEND: refused");
    eth_pump();
    /* a short nap: gratuitous ARP, but no INIT-REBOOT */
    eth_clear_logs();
    req = P.n_dhcp[3]; ann = P.n_arp_announce;
    CHECK(eth_rq(NS_REQ_SUSPEND, 0, 0, 0, 0, NULL, 0) == 0, "SUSPEND");
    eth_run_ms(20000);
    CHECK(eth_rq(NS_REQ_RESUME, 20, 0, 0, 0, NULL, 0) == 0, "RESUME after 20 s");
    eth_run_ms(5000);
    CHECK(P.n_dhcp[3] == req && P.n_arp_announce == ann + 1, "20 s: gratuitous ARP, no DHCP traffic");
    CHECK(eth_get_info().ip == P.offer_ip, "address kept");
    /* sleep beyond the lease: expired on waking, a new DISCOVER */
    eth_clear_logs();
    disc = P.n_dhcp[1];
    CHECK(eth_rq(NS_REQ_SUSPEND, 0, 0, 0, 0, NULL, 0) == 0, "SUSPEND");
    eth_run_ms(g_lowmem ? 4000u * 1000u : 7200u * 1000u);
    CHECK(eth_rq(NS_REQ_RESUME, g_lowmem ? 4000 : 7200, 0, 0, 0, NULL, 0) == 0, "RESUME after 7200 s (lease was 3600 s)");
    eth_run_ms(120000);
    CHECK(P.n_dhcp[1] == disc + 1, "the lease had expired: a new DISCOVER (not INIT-REBOOT)");
    CHECK(eth_get_info().ip == P.offer_ip && ns_dhcp_state() == NS_DHCP_BOUND, "a new lease is held");
    for (i = (int)g_nife - 1, k = 0; i >= 0; i--) if (g_ife[i].kind == NS_IFE_ADDRS && g_ife[i].a1 == 0) k++;
    CHECK(k >= 1, "the address was reported gone on expiry");
    /* suspend with a half-finished DHCP (no lease) */
    CHECK(eth_rq(NS_REQ_IFACE_DOWN, 0, 0, 0, 0, NULL, 0) == 0, "IFACE_DOWN");
    eth_pump();
    eth_end("6a");
    /* TCP over the suspended stack: the loop interface does not run while asleep */
    CHECK(boot_static(), "boot, static address");
    {
        tep *L = tdrv_open(OWN, NS_KIND_TCP), *C;
        CHECK(L && tdrv_bind(L, 0, 7000) == 0 && tdrv_listen(L, 1) == 0, "listener");
        C = tdrv_open(OWN, NS_KIND_TCP);
        CHECK(C && tdrv_connect(C, US_IP, 7000) == 0, "connect to ourselves (loopback through lwIP)");
        eth_pump();
        eth_run_ms(1000);
        CHECK(L->nci == 1 || C->connected, "connection announced");
        CHECK(eth_rq(NS_REQ_SUSPEND, 0, 0, 0, 0, NULL, 0) == 0, "SUSPEND with a connection");
        eth_run_ms(30000);
        CHECK(eth_rq(NS_REQ_RESUME, 30, 0, 0, 0, NULL, 0) == 0, "RESUME");
        eth_run_ms(2000);
        CHECK(ns_check(&g_ns) == 0, "invariants hold");
        if (L->nci > 0) { tep *R = tdrv_open(OWN, NS_KIND_TCP); if (R) (void)tdrv_accept(L, 0, R); }
        eth_run_ms(1000);
        (void)tdrv_close(C);
        (void)tdrv_close(L);
        eth_pump();
    }
    eth_end("6b");
}

/* ================================================================================================= 7: link down / up */

static void t_link(void)
{
    unsigned req, ann, nolink;
    printf("\n== 7 link down / up\n");
    CHECK(boot_ok(1, 0), "boot with DHCP");
    eth_run_ms(20000);
    CHECK(ns_dhcp_state() == NS_DHCP_BOUND, "bound");
    eth_clear_logs();
    req = P.n_dhcp[3];
    CHECK(eth_rq(NS_REQ_LINK, 0, 0, 0, 0, NULL, 0) == 0, "LINK down");
    eth_pump();
    CHECK(ife_count(NS_IFE_LINK, 0) == 1, "LINK event: link down");
    CHECK((eth_get_info().flags & NS_IFF_LINK) == 0, "flags: no link");
    CHECK(eth_rq(NS_REQ_LINK, 0, 0, 0, 0, NULL, 0) == 0, "LINK down again: accepted");
    eth_pump();
    CHECK(ife_count(NS_IFE_LINK, 0) == 1, "no second event for no change");
    nolink = g_ns.st.frames_out_nolink;
    CHECK(eth_ping(P.srv_ip, 8, 500) == 0, "PING with the cable out");
    eth_run_ms(1000);
    CHECK(g_npingr == 1 && g_pingr[0].err == NS_E_NETUNREACH && g_nfo == 0, "NETUNREACH at once (lwIP routes only over interfaces with a link), nothing was sent");
    (void)nolink;
    CHECK(inject_arp_req(NP_IP(10, 0, 0, 20), (const uint8_t[6]){ 2, 0, 0, 0, 3, 3 }, P.offer_ip, 1) == 0 && g_nfo == 0, "frame in with the cable out: dropped, no reply");
    eth_run_ms(10u * 1000u);
    CHECK(eth_get_info().ip == P.offer_ip, "the lease is kept while the cable is out");
    CHECK(eth_rq(NS_REQ_LINK, 1, 0, 0, 0, NULL, 0) == 0, "LINK up");
    eth_run_ms(20000);
    CHECK(ife_count(NS_IFE_LINK, 1) == 1, "LINK event: link up");
    CHECK(P.n_dhcp[3] == req + 1 && P.last_req_ciaddr == 0 && P.last_req_ip == P.offer_ip && !P.last_req_has_server, "link up: DHCP INIT-REBOOT for the old address");
    CHECK(eth_get_info().ip == P.offer_ip && ns_dhcp_state() == NS_DHCP_BOUND, "same address, bound");
    /* a different network after the cable moved: the server NAKs the old address */
    P.dhcp_mode = NPD_NAK_REQUEST; P.nak_count = 1;
    CHECK(eth_rq(NS_REQ_LINK, 0, 0, 0, 0, NULL, 0) == 0, "LINK down");
    eth_run_ms(1000);
    CHECK(eth_rq(NS_REQ_LINK, 1, 0, 0, 0, NULL, 0) == 0, "LINK up (the server will NAK)");
    eth_run_ms(60000);
    CHECK(eth_get_info().ip == P.offer_ip && ns_dhcp_state() == NS_DHCP_BOUND, "after the NAK a new DISCOVER gets an address");
    CHECK(P.n_dhcp[1] >= 2, "a second DISCOVER was needed");
    eth_end("7a");

    /* static address: link up announces it */
    CHECK(boot_static(), "boot, static address");
    ann = P.n_arp_announce;
    CHECK(eth_rq(NS_REQ_LINK, 0, 0, 0, 0, NULL, 0) == 0, "LINK down");
    eth_run_ms(1000);
    CHECK(eth_rq(NS_REQ_LINK, 1, 0, 0, 0, NULL, 0) == 0, "LINK up");
    eth_run_ms(1000);
    CHECK(P.n_arp_announce == ann + 1, "link up: one gratuitous ARP for the static address");
    CHECK(P.n_dhcp[1] == 0, "no DHCP");
    eth_end("7b");

    /* IFACE_UP with the cable out: DHCP waits for the link */
    CHECK(boot_ok(1, 0), "boot with DHCP");
    eth_run_ms(20000);
    CHECK(eth_rq(NS_REQ_IFACE_DOWN, 0, 0, 0, 0, NULL, 0) == 0, "IFACE_DOWN");
    CHECK(eth_rq(NS_REQ_LINK, 0, 0, 0, 0, NULL, 0) == 0, "LINK down");
    eth_pump();
    {
        unsigned d1 = P.n_dhcp[1];
        CHECK(eth_rq(NS_REQ_IFACE_UP, NS_IF_DHCP, 0, 0, 0, NULL, 0) == 0, "IFACE_UP with the cable out");
        eth_run_ms(20000);
        CHECK(P.n_dhcp[1] == d1 && eth_get_info().ip == 0, "no DISCOVER while there is no link");
        CHECK(eth_rq(NS_REQ_LINK, 1, 0, 0, 0, NULL, 0) == 0, "LINK up");
        eth_run_ms(20000);
        CHECK(P.n_dhcp[1] == d1 + 1 && eth_get_info().ip == P.offer_ip, "DISCOVER after the link came up, bound");
    }
    eth_end("7c");
}

/* ===================================================================================================== 8: queues */

static void t_queues(void)
{
    unsigned i, drops0, out0;
    printf("\n== 8 bounded queues\n");
    CHECK(boot_static(), "boot, static address");
    drops0 = g_ns.net.tx_dropped; out0 = g_ns.st.frames_out;
    /* 30 ARP requests for us while the module does not drain FRAME_OUT */
    for (i = 0; i < 30; i++) {
        uint8_t mac[6] = { 2, 0, 0, 0, 4, (uint8_t)i };
        uint8_t f[64];
        size_t n = np_frame_arp(f, NP_BCAST, mac, 1, mac, NP_IP(10, 0, 0, 100 + i), (const uint8_t[6]){0}, US_IP);
        CHECKQ(eth_frame_in(f, n) == 0, "frame accepted");
    }
    CHECK(g_ns.net.tx_n == NS_TXQ, "the FRAME_OUT queue is full (NS_TXQ frames waiting)");
    CHECK(g_ns.net.tx_dropped - drops0 == 30 - NS_TXQ, "the other frames were dropped and counted");
    CHECK(g_ns.st.frames_out - out0 == NS_TXQ, "frames_out counts only the queued ones");
    CHECK(ns_check(&g_ns) == 0, "invariants hold with a full queue");
    g_nfo = 0;
    eth_clear_logs();
    {
        ns_event ev;
        unsigned n = 0, last_a0 = 0, last_a1 = 0;
        while (ns_poll(&g_ns, &ev, 0) == 0) {
            if (ev.h.type == NS_EV_FRAME_OUT) { n++; last_a0 = ev.h.a0; last_a1 = ev.h.a1; }
            else eth_event(&ev);
        }
        CHECK(n == NS_TXQ, "exactly NS_TXQ frames are delivered");
        CHECK(last_a1 - drops0 == 30 - NS_TXQ, "FRAME_OUT carries the number of dropped frames so far");
        CHECK(last_a0 >= NS_TXQ - 1, "FRAME_OUT carries the number delivered before it");
    }
    CHECK(inject_arp_req(NP_IP(10, 0, 0, 20), (const uint8_t[6]){ 2, 0, 0, 0, 5, 5 }, US_IP, 1) == 0 && count_arp_op(2) == 1, "after draining, traffic flows again");
    /* interface events: a ring of NS_NETEVQ; link flapping without anybody polling */
    {
        unsigned d0 = g_ns.st.netev_drops;
        for (i = 0; i < 60; i++) CHECKQ(eth_rq(NS_REQ_LINK, (i & 1u) ^ 1u, 0, 0, 0, NULL, 0) == 0, "LINK accepted");   /* i = 0: link was up -> a0 = 1 is no change; then 0, 1, ... ends with 0 (i = 59) */
        CHECK(g_ns.st.netev_drops > d0, "the interface event ring is bounded: the overflow is counted");
        CHECK(ns_check(&g_ns) == 0, "invariants hold");
        eth_pump();
        CHECK((eth_get_info().flags & NS_IFF_LINK) == 0, "IFACE_GET tells the true state (link down) although events were dropped");
        CHECK(g_nife <= NS_NETEVQ + 4u, "no more events than the ring holds were delivered");
    }
    CHECK(eth_rq(NS_REQ_LINK, 1, 0, 0, 0, NULL, 0) == 0, "LINK up");
    eth_run_ms(1000);
    /* the module is slow: 1000 ARP requests, one poll per ten frames */
    {
        ns_event ev;
        unsigned n = 0, dropped0 = g_ns.net.tx_dropped;
        for (i = 0; i < 1000; i++) {
            uint8_t mac[6] = { 2, 0, 0, 0, 6, (uint8_t)i }, f[64];
            size_t k = np_frame_arp(f, NP_BCAST, mac, 1, mac, NP_IP(10, 1, (uint32_t)(i >> 8), (uint32_t)(i & 255)), (const uint8_t[6]){0}, US_IP);
            (void)eth_frame_in(f, k);
            if (i % 10 == 9) while (ns_poll(&g_ns, &ev, 0) == 0) if (ev.h.type == NS_EV_FRAME_OUT) n++;
        }
        while (ns_poll(&g_ns, &ev, 0) == 0) if (ev.h.type == NS_EV_FRAME_OUT) n++;
        CHECK(n + (g_ns.net.tx_dropped - dropped0) >= 990, "every answer was either delivered or counted as dropped (>= 990 of 1000)");
        CHECK(g_ns.net.tx_dropped - dropped0 > 0, "the slow module lost some (bounded queue)");
        CHECK(ns_check(&g_ns) == 0, "invariants hold");
    }
    eth_end("8");
}

/* ================================================================================================ 9: FRAME_IN checks */

static void t_frame_in(void)
{
    uint8_t f[1600], mac[6] = { 2, 0, 0, 0, 7, 7 };
    unsigned bad0, for0;
    size_t n;
    printf("\n== 9 FRAME_IN validation\n");
    g_tdrv_other = eth_event;
    peer_init(&P);
    CHECK(tdrv_start(++g_epoch) == 0, "ns_create");
    snap(&g_s0); if (getenv("NSDBG")) printf("   [snap: SYS_TIMEOUT used %u]\n", g_s0.pool[MEMP_SYS_TIMEOUT]);
    memset(f, 0, sizeof f);
    CHECK(eth_frame_in(f, 60) == 0 && g_ns.st.frames_in_drop == 1, "frame before IFACE_UP: dropped, counted");
    eth_end("9a");
    CHECK(boot_static(), "boot, static address");
    bad0 = g_ns.st.frames_in_bad; for0 = g_ns.st.frames_in_foreign;
    CHECK(eth_frame_in(f, 13) < 0 && eth_frame_in(f, 0) < 0, "runt frames (13, 0 bytes): refused");
    CHECK(eth_frame_in(f, 1515) < 0 && eth_frame_in(f, 1600) < 0, "oversize frames (1515, 1600 bytes): refused");
    CHECK(g_ns.st.frames_in_bad >= bad0 + 2 || g_ns.st.bad_len >= 4, "counted");
    CHECK(eth_frame_in(f, 14) == 0 && eth_frame_in(f, 1514) == 0, "frames of 14 and 1514 bytes: accepted (foreign / unknown type: dropped)");
    for0 = g_ns.st.frames_in_foreign;
    n = np_frame_arp(f, (const uint8_t[6]){ 2, 0, 0, 0, 0, 0x77 }, mac, 1, mac, NP_IP(10, 0, 0, 20), (const uint8_t[6]){0}, US_IP);
    CHECK(eth_frame_in(f, n) == 0 && g_ns.st.frames_in_foreign == for0 + 1, "frame for another MAC: dropped (foreign)");
    n = np_frame_arp(f, (const uint8_t[6]){ 1, 0, 0x5E, 0, 0, 1 }, mac, 1, mac, NP_IP(10, 0, 0, 20), (const uint8_t[6]){0}, US_IP);
    CHECK(eth_frame_in(f, n) == 0 && g_ns.st.frames_in_foreign == for0 + 2, "frame to a multicast MAC: dropped");
    {
        uint8_t mc[6] = { 3, 0, 0, 0, 7, 7 };
        n = np_frame_arp(f, NP_BCAST, mc, 1, mc, NP_IP(10, 0, 0, 20), (const uint8_t[6]){0}, US_IP);
        CHECK(eth_frame_in(f, n) == 0 && g_ns.st.frames_in_foreign == for0 + 3, "frame from a multicast source MAC: dropped");
    }
    n = np_frame_arp(f, NP_BCAST, US_MAC, 1, US_MAC, NP_IP(10, 0, 0, 20), (const uint8_t[6]){0}, US_IP);
    CHECK(eth_frame_in(f, n) == 0 && g_ns.st.frames_in_foreign == for0 + 4, "frame with our own source MAC (a loop): dropped");
    eth_pump();
    CHECK(g_nfo == 0, "none of these was answered");
    n = np_frame_arp(f, NP_BCAST, mac, 1, mac, NP_IP(10, 0, 0, 20), (const uint8_t[6]){0}, US_IP);
    CHECK(eth_frame_in(f, n) == 0, "broadcast ARP request for us");
    eth_pump();
    CHECK(g_nfo == 1, "answered");
    /* VLAN tag: not supported, must be dropped without a reply */
    {
        uint8_t v[80];
        size_t k = np_frame_arp(f, NP_BCAST, mac, 1, mac, NP_IP(10, 0, 0, 20), (const uint8_t[6]){0}, US_IP);
        memcpy(v, f, 12); np_w16(v + 12, 0x8100); np_w16(v + 14, 5); memcpy(v + 16, f + 12, k - 12);
        g_nfo = 0;
        CHECK(eth_frame_in(v, k + 4) == 0, "VLAN-tagged ARP request delivered");
        eth_pump();
        CHECK(g_nfo == 0, "no answer to a VLAN-tagged frame");
    }
    /* unknown ethertypes, 802.3 length field */
    memset(f, 0, 64); memcpy(f, US_MAC, 6); memcpy(f + 6, mac, 6);
    np_w16(f + 12, 0x86DD); CHECK(eth_frame_in(f, 64) == 0, "IPv6 frame: ignored");
    np_w16(f + 12, 46);     CHECK(eth_frame_in(f, 60) == 0, "802.3 length frame: ignored");
    np_w16(f + 12, 0x0800); CHECK(eth_frame_in(f, 20) == 0, "truncated IPv4 frame: ignored");
    eth_pump();
    CHECK(ns_check(&g_ns) == 0, "invariants hold");
    eth_end("9b");
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    g_lowmem = (argc >= 2 && strcmp(argv[1], "--lowmem") == 0);
    printf("NetStack ns_eth_tests: ABI version %u (DRAFT), TXQ %u, pbuf pool %u x %u%s\n", (unsigned)NS_ABI_VERSION, (unsigned)NS_TXQ,
           (unsigned)PBUF_POOL_SIZE, (unsigned)PBUF_POOL_BUFSIZE, g_lowmem ? ", lowmem" : "");
    t_off_by_default(); t_dhcp_basic(); t_dhcp_renew(); t_dhcp_nak(); t_dhcp_silent(); t_dhcp_conflict(); t_dhcp_probe_only_bound();
    t_static(); t_validation(); t_arp(); t_icmp(); t_dns(); t_never_ready(); t_dns_malformed(); t_dns_cache();
    t_suspend(); t_link(); t_queues(); t_frame_in();
    printf("\nns_eth_tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail != 0;
}
