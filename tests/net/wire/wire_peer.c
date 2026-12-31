/*
 * wire_peer.c -- the other end of the closed test network (round 6, slice E0a).  TEST CODE, C99, POSIX.
 *
 * What it is: netpeer.h (ARP, ICMP echo, DHCP, DNS; no sockets) behind ONE datagram socket of the AF_UNIX family. A datagram
 * is one Ethernet frame without CRC (14..1514 bytes), exactly the frame format of NetStack's FRAME_IN / FRAME_OUT.
 * The emulator's Ethernet chip (once it has a frame link) binds EMU_PATH and sends to PEER_PATH; this program binds
 * PEER_PATH and answers to EMU_PATH. Both paths are file-system names inside the run directory.
 *
 * Why nothing can reach a real network (three independent walls, each checked by tests/net/wire/check_closed.sh):
 *   1. this file creates exactly one socket and it is AF_UNIX: the other address families are not named anywhere in it
 *      (the check greps the source), so the code has no way to open an IP socket, a raw socket or a packet socket;
 *   2. the wire to the emulator is a file-system socket: frames never enter the host's network stack at all;
 *   3. every run line starts the emulator AND this peer under `unshare -rn`: a private network namespace that holds only a
 *      loopback interface in state DOWN, so even a programming error cannot send a packet out of the machine.
 *
 * usage: wire_peer --peer PEER_PATH --emu EMU_PATH [--seconds N]      serve (until N seconds without a frame; default 600)
 *        wire_peer --selftest DIR                                     frames in, answers out, in one process
 */
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "../stack/netpeer.h"

static int open_dgram(const char *path)
{
    struct sockaddr_un a;
    int fd;
    if (strlen(path) >= sizeof a.sun_path) { fprintf(stderr, "wire_peer: path too long: %s\n", path); return -1; }
    fd = socket(AF_UNIX, SOCK_DGRAM, 0);
    if (fd < 0) { perror("wire_peer: socket"); return -1; }
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    strcpy(a.sun_path, path);
    (void)unlink(path);
    if (bind(fd, (struct sockaddr *)&a, sizeof a) != 0) { perror("wire_peer: bind"); close(fd); return -1; }
    return fd;
}

static int send_to(int fd, const char *path, const uint8_t *f, size_t n)
{
    struct sockaddr_un a;
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    strncpy(a.sun_path, path, sizeof a.sun_path - 1);
    return sendto(fd, f, n, 0, (struct sockaddr *)&a, sizeof a) == (ssize_t)n ? 0 : -1;
}

/* ---- round 8 (e): AppleTalk observation. --log-only: a SILENT peer (nobody answers, every frame is logged with a decode); --atalk: the same, and the
 * peer owns ONE AppleTalk node (net 0xFF42, node 77, a startup-range address) and answers AARP requests/probes for it, like a small network without a router
 * (no ZIP/NBP/RTMP is answered: only routers answer ZIP; the log shows what the guest asks). ---- */
static int g_log_only, g_atalk;
static const uint8_t AT_PEER_MAC[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0xA7 };
#define AT_PEER_NET  0xFF42u
#define AT_PEER_NODE 77u
/* round 13: --atalk-claim NET.NODE [--once]: the peer owns THAT node instead (e.g. 65280.1, Copland's first pick) and, with --once, answers only the FIRST request/probe for it
 * (a conflict that happens once: AppleTalk must then move to another node and the second probe for the same address stays silent) */
static uint32_t g_at_net = AT_PEER_NET, g_at_node = AT_PEER_NODE;
static int g_once, g_answered;

static void hexline(const uint8_t *f, size_t n)
{
    size_t i;
    printf("      ");
    for (i = 0; i < n && i < 64; i++) printf("%02X", f[i]);
    printf("%s\n", n > 64 ? "..." : "");
}
/* decode: returns 1 and fills what[] for an AARP frame in 802.2 SNAP (AA AA 03 00 00 00 80 F3) */
static int aarp_parse(const uint8_t *f, size_t n, unsigned *func, const uint8_t **shw, uint32_t *spa, const uint8_t **thw, uint32_t *tpa)
{
    if (n < 14 + 8 + 28) return 0;
    if (!(f[14] == 0xAA && f[15] == 0xAA && f[16] == 0x03 && f[17] == 0 && f[18] == 0 && f[19] == 0 && f[20] == 0x80 && f[21] == 0xF3)) return 0;
    if (np_r16(f + 22) != 1 || np_r16(f + 24) != 0x809B || f[26] != 6 || f[27] != 4) return 0;
    *func = np_r16(f + 28); *shw = f + 30; *spa = np_r32(f + 36); *thw = f + 40; *tpa = np_r32(f + 46);
    return 1;
}
static void at_describe(const uint8_t *f, size_t n)
{
    unsigned func; const uint8_t *shw, *thw; uint32_t spa, tpa;
    if (n < 14) { printf("   runt\n"); return; }
    if (aarp_parse(f, n, &func, &shw, &spa, &thw, &tpa))
        printf("   AARP %s sender %02X:%02X:%02X:%02X:%02X:%02X AT %u.%u target AT %u.%u\n", func == 1 ? "request" : func == 2 ? "response" : func == 3 ? "probe" : "?",
               shw[0], shw[1], shw[2], shw[3], shw[4], shw[5], (unsigned)((spa >> 8) & 0xFFFFu), (unsigned)(spa & 255u), (unsigned)((tpa >> 8) & 0xFFFFu), (unsigned)(tpa & 255u));
    else if (n >= 14 + 8 && f[14] == 0xAA && f[15] == 0xAA && f[16] == 0x03 && f[20] == 0x9B && f[19] == 0x80 && f[17] == 8)
        printf("   DDP (SNAP 08 00 07 80 9B), %u bytes\n", (unsigned)n);
    else if (np_r16(f + 12) <= 1500) printf("   802.3 length %u, LLC %02X %02X %02X\n", np_r16(f + 12), n > 14 ? f[14] : 0, n > 15 ? f[15] : 0, n > 16 ? f[16] : 0);
    else printf("   type %04X\n", np_r16(f + 12));
}
static size_t aarp_response(uint8_t *r, const uint8_t *req_shw, uint32_t req_spa)
{
    memcpy(r, req_shw, 6); memcpy(r + 6, AT_PEER_MAC, 6); np_w16(r + 12, 36);
    r[14] = 0xAA; r[15] = 0xAA; r[16] = 3; r[17] = 0; r[18] = 0; r[19] = 0; r[20] = 0x80; r[21] = 0xF3;
    np_w16(r + 22, 1); np_w16(r + 24, 0x809B); r[26] = 6; r[27] = 4; np_w16(r + 28, 2);
    memcpy(r + 30, AT_PEER_MAC, 6); np_w32(r + 36, (g_at_net << 8) | g_at_node);
    memcpy(r + 40, req_shw, 6); np_w32(r + 46, req_spa);
    return 50;
}

/* wait up to timeout_ms for one frame, give it to the peer, send every answer; returns 1 if a frame was handled, 0 on timeout, -1 on error */
static int pump(int fd, const char *emu_path, peer *P, int timeout_ms, unsigned *n_in, unsigned *n_out, unsigned *n_lost)
{
    struct pollfd p;
    uint8_t buf[2048];
    ssize_t n;
    unsigned i;
    p.fd = fd; p.events = POLLIN; p.revents = 0;
    if (poll(&p, 1, timeout_ms) <= 0) return 0;
    n = recv(fd, buf, sizeof buf, 0);
    if (n < 14 || n > 1514) { (*n_lost)++; return 1; }          /* not an Ethernet frame: dropped and counted */
    (*n_in)++;
    if (g_log_only || g_atalk) {
        unsigned func; const uint8_t *shw, *thw; uint32_t spa, tpa;
        printf("FRAME %u: %d bytes to %02X:%02X:%02X:%02X:%02X:%02X from %02X:%02X:%02X:%02X:%02X:%02X\n", *n_in, (int)n, buf[0], buf[1], buf[2], buf[3], buf[4], buf[5], buf[6], buf[7], buf[8], buf[9], buf[10], buf[11]);
        at_describe(buf, (size_t)n);
        hexline(buf, (size_t)n);
        if (g_atalk && aarp_parse(buf, (size_t)n, &func, &shw, &spa, &thw, &tpa) && (func == 1 || func == 3) && tpa == ((g_at_net << 8) | g_at_node) && (!g_once || g_answered == 0)) {
            uint8_t r[64];
            g_answered++;
            size_t rn = aarp_response(r, shw, spa);
            printf("   -> AARP response for AT %u.%u (answer #%d)\n", (unsigned)g_at_net, (unsigned)g_at_node, g_answered);
            if (send_to(fd, emu_path, r, rn) == 0) (*n_out)++; else (*n_lost)++;
        }
        return 1;
    }
    peer_rx(P, buf, (size_t)n);
    for (i = 0; i < P->nout; i++) {
        if (send_to(fd, emu_path, P->out[i].d, P->out[i].len) == 0) (*n_out)++; else (*n_lost)++;   /* nobody bound at emu_path: lost, like a cable without a host */
    }
    P->nout = 0;
    return 1;
}

static int g_pass, g_fail;
#define CHECK(c, m) do { if (c) { g_pass++; printf("  ok   %s\n", m); } else { g_fail++; printf("  FAIL %s  (%s:%d)\n", m, __FILE__, __LINE__); } } while (0)

static int selftest(const char *dir)
{
    char pp[256], ep[256];
    int fp, fe;
    peer P;
    unsigned in = 0, out = 0, lost = 0;
    uint8_t f[1600], r[2048];
    const uint8_t us[6] = {0x02, 0, 0, 0, 0, 0x77};
    ssize_t n;
    printf("wire_peer self-test (AF_UNIX datagrams, one frame per datagram)\n");
    snprintf(pp, sizeof pp, "%s/peer.sock", dir);
    snprintf(ep, sizeof ep, "%s/emu.sock", dir);
    fp = open_dgram(pp); fe = open_dgram(ep);
    CHECK(fp >= 0 && fe >= 0, "both sockets bound in the run directory");
    if (fp < 0 || fe < 0) return 1;
    peer_init(&P);
    /* ARP who-has 10.0.0.1 -> is-at */
    n = (ssize_t)np_frame_arp(f, (const uint8_t[6]){0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}, us, 1, us, NP_IP(10, 0, 0, 50), (const uint8_t[6]){0}, NP_IP(10, 0, 0, 1));
    CHECK(send_to(fe, pp, f, (size_t)n) == 0, "ARP request sent to the peer's socket");
    CHECK(pump(fp, ep, &P, 1000, &in, &out, &lost) == 1, "peer received one frame");
    n = recv(fe, r, sizeof r, MSG_DONTWAIT);
    CHECK(n == 42 && r[12] == 0x08 && r[13] == 0x06 && np_r16(r + 20) == 2 && memcmp(r + 22, P.mac, 6) == 0 && np_r32(r + 28) == NP_IP(10, 0, 0, 1),
          "ARP reply: 42 bytes, is-at 10.0.0.1 with the peer's MAC, byte for byte");
    /* ICMP echo to 10.0.0.1 */
    {
        uint8_t data[40];
        unsigned i;
        for (i = 0; i < sizeof data; i++) data[i] = (uint8_t)(i * 7 + 1);
        n = (ssize_t)np_frame_echo(f, P.mac, us, NP_IP(10, 0, 0, 50), NP_IP(10, 0, 0, 1), 8, 0x1234, 9, data, sizeof data, 0);
        CHECK(send_to(fe, pp, f, (size_t)n) == 0 && pump(fp, ep, &P, 1000, &in, &out, &lost) == 1, "echo request delivered");
        n = recv(fe, r, sizeof r, MSG_DONTWAIT);
        CHECK(n == 14 + 20 + 8 + (ssize_t)sizeof data && r[34] == 0 && np_r16(r + 38) == 0x1234 && np_r16(r + 40) == 9 && memcmp(r + 42, data, sizeof data) == 0,
              "echo reply: type 0, same id, sequence and data");
        CHECK(np_csum(r + 34, 8 + sizeof data) == 0, "echo reply: ICMP checksum good");
    }
    /* garbage and runts are dropped and counted, never answered */
    {
        uint8_t runt[5] = {1, 2, 3, 4, 5};
        CHECK(send_to(fe, pp, runt, sizeof runt) == 0 && pump(fp, ep, &P, 1000, &in, &out, &lost) == 1 && lost == 1, "a 5-byte datagram is dropped and counted");
        CHECK(recv(fe, r, sizeof r, MSG_DONTWAIT) < 0, "and nothing is answered");
    }
    /* nobody bound on the emulator side: the answer is lost, as on a cable with no host */
    close(fe); (void)unlink(ep);
    {
        unsigned lost0 = lost;
        n = (ssize_t)np_frame_arp(f, (const uint8_t[6]){0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}, us, 1, us, NP_IP(10, 0, 0, 50), (const uint8_t[6]){0}, NP_IP(10, 0, 0, 1));
        {
            int c = socket(AF_UNIX, SOCK_DGRAM, 0);
            CHECK(send_to(c, pp, f, (size_t)n) == 0 && pump(fp, ep, &P, 1000, &in, &out, &lost) == 1 && lost == lost0 + 1, "answer to an absent emulator is lost and counted");
            close(c);
        }
    }
    CHECK(in == 3 && out == 2, "counters: 3 frames in, 2 answers out");
    /* round 8 (e): AppleTalk modes */
    {
        uint8_t probe[64], resp[64];
        const uint8_t at_mac[6] = { 0x08, 0, 0x07, 0x11, 0x22, 0x33 };
        int fe2 = open_dgram(ep);
        size_t k;
        memset(probe, 0, sizeof probe);
        memcpy(probe, (const uint8_t[6]){ 0x09, 0, 0x07, 0xFF, 0xFF, 0xFF }, 6); memcpy(probe + 6, at_mac, 6); np_w16(probe + 12, 36);
        probe[14] = 0xAA; probe[15] = 0xAA; probe[16] = 3; probe[20] = 0x80; probe[21] = 0xF3;
        np_w16(probe + 22, 1); np_w16(probe + 24, 0x809B); probe[26] = 6; probe[27] = 4; np_w16(probe + 28, 3);
        memcpy(probe + 30, at_mac, 6); np_w32(probe + 36, 0x00FF1005u); np_w32(probe + 46, ((uint32_t)AT_PEER_NET << 8) | AT_PEER_NODE);
        g_log_only = 1; g_atalk = 0;
        CHECK(send_to(fe2, pp, probe, 50) == 0 && pump(fp, ep, &P, 1000, &in, &out, &lost) == 1 && recv(fe2, resp, sizeof resp, MSG_DONTWAIT) < 0, "--log-only: an AARP probe is logged and NOT answered");
        g_log_only = 0; g_atalk = 1;
        CHECK(send_to(fe2, pp, probe, 50) == 0 && pump(fp, ep, &P, 1000, &in, &out, &lost) == 1, "--atalk: probe for the peer's own node delivered");
        k = (size_t)recv(fe2, resp, sizeof resp, MSG_DONTWAIT);
        CHECK(k == 50 && np_r16(resp + 28) == 2 && memcmp(resp, at_mac, 6) == 0 && memcmp(resp + 30, AT_PEER_MAC, 6) == 0 && np_r32(resp + 36) == (((uint32_t)AT_PEER_NET << 8) | AT_PEER_NODE) && np_r16(resp + 12) == 36,
              "AARP response: 802.3 length 36, function 2, the peer's MAC and AT address, addressed to the asker");
        np_w32(probe + 46, 0x00FF4201u);
        CHECK(send_to(fe2, pp, probe, 50) == 0 && pump(fp, ep, &P, 1000, &in, &out, &lost) == 1 && recv(fe2, resp, sizeof resp, MSG_DONTWAIT) < 0, "a probe for another node address: no answer");
        /* round 13: --atalk-claim 65280.1 --once: the first probe for that node is answered, the second is not, a probe for the old node 65346.77 is not */
        g_at_net = 0xFF00u; g_at_node = 1u; g_once = 1; g_answered = 0;
        np_w32(probe + 46, 0x00FF0001u);
        CHECK(send_to(fe2, pp, probe, 50) == 0 && pump(fp, ep, &P, 1000, &in, &out, &lost) == 1, "--atalk-claim 65280.1: probe delivered");
        k = (size_t)recv(fe2, resp, sizeof resp, MSG_DONTWAIT);
        CHECK(k == 50 && np_r16(resp + 28) == 2 && np_r32(resp + 36) == 0x00FF0001u, "the claimed node answers the first probe with its own address 65280.1");
        CHECK(send_to(fe2, pp, probe, 50) == 0 && pump(fp, ep, &P, 1000, &in, &out, &lost) == 1 && recv(fe2, resp, sizeof resp, MSG_DONTWAIT) < 0, "--once: the second probe for 65280.1 is NOT answered");
        np_w32(probe + 46, ((uint32_t)AT_PEER_NET << 8) | AT_PEER_NODE);
        CHECK(send_to(fe2, pp, probe, 50) == 0 && pump(fp, ep, &P, 1000, &in, &out, &lost) == 1 && recv(fe2, resp, sizeof resp, MSG_DONTWAIT) < 0, "the default node is no longer owned once a claim is set");
        g_at_net = AT_PEER_NET; g_at_node = AT_PEER_NODE; g_once = 0;
        g_atalk = 0;
        close(fe2); (void)unlink(ep);
    }
    close(fp); (void)unlink(pp);
    printf("wire_peer selftest: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail != 0;
}

int main(int argc, char **argv)
{
    const char *pp = NULL, *ep = NULL;
    int secs = 600, i, fd;
    peer P;
    unsigned n_in = 0, n_out = 0, n_lost = 0;
    setvbuf(stdout, NULL, _IOLBF, 0);
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--selftest") == 0 && i + 1 < argc) return selftest(argv[i + 1]);
        if (strcmp(argv[i], "--peer") == 0 && i + 1 < argc) pp = argv[++i];
        else if (strcmp(argv[i], "--emu") == 0 && i + 1 < argc) ep = argv[++i];
        else if (strcmp(argv[i], "--seconds") == 0 && i + 1 < argc) secs = atoi(argv[++i]);
        else if (strcmp(argv[i], "--log-only") == 0) g_log_only = 1;
        else if (strcmp(argv[i], "--atalk") == 0) g_atalk = 1;
        else if (strcmp(argv[i], "--atalk-claim") == 0 && i + 1 < argc) { unsigned a, b; if (sscanf(argv[++i], "%u.%u", &a, &b) != 2 || a > 0xFFFFu || b < 1u || b > 253u) { fprintf(stderr, "bad NET.NODE\n"); return 2; } g_at_net = a; g_at_node = b; g_atalk = 1; }
        else if (strcmp(argv[i], "--once") == 0) g_once = 1;
        else { fprintf(stderr, "usage: wire_peer --peer PATH --emu PATH [--seconds N] [--log-only | --atalk | --atalk-claim NET.NODE [--once]] | --selftest DIR\n"); return 2; }
    }
    if (pp == NULL || ep == NULL) { fprintf(stderr, "usage: wire_peer --peer PATH --emu PATH [--seconds N] [--log-only | --atalk | --atalk-claim NET.NODE [--once]] | --selftest DIR\n"); return 2; }
    fd = open_dgram(pp);
    if (fd < 0) return 1;
    peer_init(&P);
    printf("WIRE: peer ready at %s, answers to %s\n", pp, ep);
    for (;;) {
        int r = pump(fd, ep, &P, secs * 1000, &n_in, &n_out, &n_lost);
        if (r == 0) break;
        if (r < 0) return 1;
    }
    printf("WIRE: done, frames in %u, answers out %u, lost %u\n", n_in, n_out, n_lost);
    close(fd);
    (void)unlink(pp);
    return 0;
}
