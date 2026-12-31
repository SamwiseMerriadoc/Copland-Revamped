/*
 * netpeer.h -- the other end of the wire, as TEST CODE (no sockets, nothing real): a small Ethernet host that answers
 * ARP, ICMP echo, DHCP (DISCOVER/OFFER/REQUEST/ACK/NAK, lease times, renewal, silent, ACD conflict) and DNS (A queries,
 * with good and with bad answers).  Frames in, frames out, all in memory.  Header-only; also provides the frame builders
 * the fuzzers use.  Independent of lwIP (own checksum, own parsing), so a bug in lwIP cannot hide in the test.
 */
#ifndef NETPEER_H
#define NETPEER_H

#include <stdint.h>
#include <string.h>

/* ---------------------------------------------------------------------------------------------- byte helpers */
static void     np_w16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void     np_w32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static unsigned np_r16(const uint8_t *p) { return ((unsigned)p[0] << 8) | p[1]; }
static uint32_t np_r32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }

/* Internet checksum of n bytes, `init` = partial sum to start from; returns the folded sum (not complemented) */
static uint32_t np_sum(const uint8_t *p, size_t n, uint32_t init)
{
    uint32_t s = init;
    size_t i;
    for (i = 0; i + 1 < n; i += 2) s += ((uint32_t)p[i] << 8) | p[i + 1];
    if (n & 1u) s += (uint32_t)p[n - 1] << 8;
    while (s >> 16) s = (s & 0xFFFFu) + (s >> 16);
    return s;
}
static unsigned np_csum(const uint8_t *p, size_t n) { return (unsigned)(~np_sum(p, n, 0) & 0xFFFFu); }

#define NP_ETH_ARP 0x0806u
#define NP_ETH_IP  0x0800u
static const uint8_t NP_BCAST[6] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };

#define NP_IP(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

/* ------------------------------------------------------------------------------------------- frame builders */
static size_t np_eth(uint8_t *f, const uint8_t *dst, const uint8_t *src, unsigned type)
{
    memcpy(f, dst, 6); memcpy(f + 6, src, 6); np_w16(f + 12, type);
    return 14;
}

/* IPv4 header at b (20 + 4*extra_words bytes, options are NOPs), payload copied after it; returns total length */
static size_t np_ip(uint8_t *b, unsigned proto, uint32_t src, uint32_t dst, const uint8_t *pl, size_t n, unsigned id, unsigned fragword, unsigned extra_words)
{
    size_t hl = 20u + 4u * extra_words, i;
    b[0] = (uint8_t)(0x40u | (5u + extra_words)); b[1] = 0;
    np_w16(b + 2, (unsigned)(hl + n)); np_w16(b + 4, id); np_w16(b + 6, fragword);
    b[8] = 64; b[9] = (uint8_t)proto; np_w16(b + 10, 0);
    np_w32(b + 12, src); np_w32(b + 16, dst);
    for (i = 20; i < hl; i++) b[i] = 1;                 /* NOP options */
    np_w16(b + 10, np_csum(b, hl));
    if (n) memcpy(b + hl, pl, n);
    return hl + n;
}

/* UDP segment with checksum (pseudo header from src/dst) */
static size_t np_udp(uint8_t *u, unsigned sport, unsigned dport, const uint8_t *pl, size_t n, uint32_t src, uint32_t dst)
{
    uint8_t ph[12];
    uint32_t s;
    unsigned c;
    np_w16(u, sport); np_w16(u + 2, dport); np_w16(u + 4, (unsigned)(8 + n)); np_w16(u + 6, 0);
    if (n) memcpy(u + 8, pl, n);
    np_w32(ph, src); np_w32(ph + 4, dst); ph[8] = 0; ph[9] = 17; np_w16(ph + 10, (unsigned)(8 + n));
    s = np_sum(ph, 12, 0);
    s = np_sum(u, 8 + n, s);
    c = (unsigned)(~s & 0xFFFFu);
    if (c == 0) c = 0xFFFFu;
    np_w16(u + 6, c);
    return 8 + n;
}

static size_t np_frame_udp(uint8_t *f, const uint8_t *dmac, const uint8_t *smac, uint32_t sip, uint32_t dip,
                           unsigned sport, unsigned dport, const uint8_t *pl, size_t n)
{
    uint8_t u[1500];
    size_t un = np_udp(u, sport, dport, pl, n, sip, dip), o = np_eth(f, dmac, smac, NP_ETH_IP);
    return o + np_ip(f + o, 17, sip, dip, u, un, 0x1234, 0, 0);
}

static size_t np_frame_echo(uint8_t *f, const uint8_t *dmac, const uint8_t *smac, uint32_t sip, uint32_t dip,
                            unsigned type, unsigned id, unsigned seq, const uint8_t *data, size_t n, int bad_sum)
{
    uint8_t ic[1500];
    size_t o = np_eth(f, dmac, smac, NP_ETH_IP);
    ic[0] = (uint8_t)type; ic[1] = 0; np_w16(ic + 2, 0); np_w16(ic + 4, id); np_w16(ic + 6, seq);
    if (n) memcpy(ic + 8, data, n);
    np_w16(ic + 2, np_csum(ic, 8 + n) ^ (bad_sum ? 0x0101u : 0u));
    return o + np_ip(f + o, 1, sip, dip, ic, 8 + n, 0x4321, 0, 0);
}

static size_t np_frame_arp(uint8_t *f, const uint8_t *dmac, const uint8_t *smac, unsigned op,
                           const uint8_t *sha, uint32_t spa, const uint8_t *tha, uint32_t tpa)
{
    size_t o = np_eth(f, dmac, smac, NP_ETH_ARP);
    np_w16(f + o, 1); np_w16(f + o + 2, NP_ETH_IP); f[o + 4] = 6; f[o + 5] = 4; np_w16(f + o + 6, op);
    memcpy(f + o + 8, sha, 6); np_w32(f + o + 14, spa); memcpy(f + o + 18, tha, 6); np_w32(f + o + 24, tpa);
    return o + 28;
}

/* ------------------------------------------------------------------------------------------------ the peer */
enum { NPD_NORMAL = 0, NPD_SILENT, NPD_NAK_REQUEST, NPD_NO_ACK };               /* DHCP behaviour */
enum { NPS_NORMAL = 0, NPS_SILENT, NPS_NXDOMAIN, NPS_BAD_THEN_GOOD, NPS_CNAME, NPS_BAD_ONLY, NPS_SERVFAIL,
       NPS_MALFORMED,   /* ONE malformed answer of the kind dns_bad (NPB_*), then the good one if dns_then_good */
       NPS_FUZZ,        /* 1..3 seeded random mutations of the good answer (dns_fz is the generator state), then the good one if dns_then_good */
       NPS_COUNT };     /* DNS behaviour */
/* the kinds of NPS_MALFORMED (one case each; test code only) */
enum { NPB_WRONG_ID = 0, NPB_WRONG_SPORT, NPB_WRONG_DPORT, NPB_TRUNC_HEADER, NPB_TRUNC_NAME, NPB_TRUNC_RR, NPB_LOOP_SELF, NPB_LOOP_MUTUAL, NPB_PTR_PAST_END,
       NPB_PTR_FORWARD, NPB_OVERSIZE, NPB_LABEL_64, NPB_LABEL_RESERVED, NPB_NAME_256, NPB_RDLEN_PAST, NPB_ANCOUNT_MAX, NPB_COUNT };
enum { NPI_NORMAL = 0, NPI_SILENT, NPI_BAD_SUM, NPI_WRONG_ID, NPI_WRONG_SEQ, NPI_WRONG_DATA, NPI_WRONG_SRC, NPI_DUP, NPI_BAD_THEN_GOOD }; /* ICMP echo behaviour */

#define NP_OUTQ 96
typedef struct npframe { uint16_t len; uint8_t d[1600]; } npframe;

typedef struct peer {
    uint8_t  mac[6];
    uint32_t ip[4]; unsigned nip;              /* addresses this host answers for (ARP, ping) */
    uint32_t srv_ip, offer_ip, mask, router, dns1, dns2;
    uint32_t lease, t1, t2;                    /* seconds; t1/t2 0 = option omitted */
    unsigned dhcp_mode, dns_mode, icmp_mode;
    unsigned dns_bad, dns_then_good;           /* NPS_MALFORMED: the kind (NPB_*) and whether the good answer follows the bad one */
    uint32_t dns_fz;                           /* NPS_FUZZ: xorshift state (set a non-zero seed before the query) */
    unsigned n_dns_bad_sent;                   /* malformed answers sent so far */
    unsigned nak_count;                        /* NPD_NAK_REQUEST: answer this many REQUESTs with NAK, then behave */
    int      conflict;                         /* answer ARP probes for offer_ip as if another host owned it, this many times */
    uint8_t  other_mac[6];
    uint32_t dns_a;                            /* default answer 10.0.0.77 for every name; names "nx.*" are NXDOMAIN */
    int      arp_quiet;                        /* never answer ARP */
    /* what the stack did */
    unsigned n_arp_req, n_arp_probe, n_arp_announce, n_arp_reply, n_arp_other;
    uint32_t last_arp_spa, last_arp_tpa, last_dns_sip;
    unsigned n_dhcp[10];
    unsigned n_dns, n_echo_req, n_unreach, n_other;
    uint32_t last_dns_id, last_dns_sport;
    uint32_t dns_ids[32], dns_sports[32]; unsigned ndns_seen;
    uint32_t last_req_ciaddr, last_req_ip; int last_req_has_server; int last_req_unicast;
    char     last_hostname[64];
    unsigned n_opt12, n_opt61, n_opt_ntp, n_opt_other_priv;       /* DHCP privacy: counts of messages that carry option 12 / 61 / 42 */
    uint8_t  last_prl[64]; unsigned last_prl_len;                  /* parameter request list (option 55) of the last client message */
    unsigned last_icmp_id, last_icmp_seq;
    unsigned n_echo_rep, rep_id, rep_seq, rep_len, rep_ok;   /* echo REPLIES we received (answers to the peer's own requests) */
    uint32_t rep_src;
    uint32_t xid;
    uint8_t  last_frame[1600]; size_t last_len;
    npframe  out[NP_OUTQ]; unsigned nout;
} peer;

static void peer_init(peer *P)
{
    memset(P, 0, sizeof *P);
    P->mac[0] = 0x02; P->mac[5] = 0x01;
    P->other_mac[0] = 0x02; P->other_mac[5] = 0xEE;
    P->srv_ip = NP_IP(10, 0, 0, 1); P->ip[0] = P->srv_ip; P->ip[1] = NP_IP(10, 0, 0, 53); P->ip[2] = NP_IP(10, 0, 0, 2); P->nip = 3;
    P->offer_ip = NP_IP(10, 0, 0, 50); P->mask = NP_IP(255, 255, 255, 0); P->router = P->srv_ip;
    P->dns1 = NP_IP(10, 0, 0, 53); P->dns2 = NP_IP(10, 0, 0, 54);
    P->lease = 3600; P->t1 = 1800; P->t2 = 3150;
    P->dns_a = NP_IP(10, 0, 0, 77);
}

static uint8_t *peer_new(peer *P)
{
    npframe *f;
    if (P->nout >= NP_OUTQ) return NULL;
    f = &P->out[P->nout++];
    f->len = 0;
    return f->d;
}
static void peer_done(peer *P, size_t n) { P->out[P->nout - 1].len = (uint16_t)n; }

static int peer_owns(const peer *P, uint32_t ip) { unsigned i; for (i = 0; i < P->nip; i++) if (P->ip[i] == ip) return 1; return 0; }

/* ---- ARP ---- */
static void peer_arp(peer *P, const uint8_t *f, size_t n)
{
    unsigned op;
    uint32_t spa, tpa;
    uint8_t *o;
    if (n < 42) { P->n_arp_other++; return; }
    op = np_r16(f + 20); spa = np_r32(f + 28); tpa = np_r32(f + 38);
    if (op == 2) { P->n_arp_reply++; return; }
    if (op != 1) { P->n_arp_other++; return; }
    P->n_arp_req++;
    P->last_arp_spa = spa; P->last_arp_tpa = tpa;
    if (spa == 0) P->n_arp_probe++;
    else if (spa == tpa) P->n_arp_announce++;
    if (P->conflict > 0 && spa == 0 && tpa == P->offer_ip) {      /* another host owns the address: it answers the probe */
        P->conflict--;
        if ((o = peer_new(P)) != NULL) peer_done(P, np_frame_arp(o, f + 6, P->other_mac, 2, P->other_mac, tpa, f + 22, 0));
        return;
    }
    if (P->arp_quiet || spa == 0 || !peer_owns(P, tpa)) return;
    if ((o = peer_new(P)) != NULL) peer_done(P, np_frame_arp(o, f + 6, P->mac, 2, P->mac, tpa, f + 22, spa));
}

/* ---- DHCP ---- */
static size_t np_dhcp_msg(peer *P, uint8_t *b, unsigned type, const uint8_t *chaddr, uint32_t xid, uint32_t yiaddr, uint32_t ciaddr)
{
    size_t o;
    memset(b, 0, 240);
    b[0] = 2; b[1] = 1; b[2] = 6; np_w32(b + 4, xid); np_w32(b + 12, ciaddr); np_w32(b + 16, yiaddr); np_w32(b + 20, P->srv_ip);
    memcpy(b + 28, chaddr, 6);
    b[236] = 99; b[237] = 130; b[238] = 83; b[239] = 99;
    o = 240;
    b[o++] = 53; b[o++] = 1; b[o++] = (uint8_t)type;
    b[o++] = 54; b[o++] = 4; np_w32(b + o, P->srv_ip); o += 4;
    if (type != 6) {
        b[o++] = 51; b[o++] = 4; np_w32(b + o, P->lease); o += 4;
        if (P->t1) { b[o++] = 58; b[o++] = 4; np_w32(b + o, P->t1); o += 4; }
        if (P->t2) { b[o++] = 59; b[o++] = 4; np_w32(b + o, P->t2); o += 4; }
        b[o++] = 1; b[o++] = 4; np_w32(b + o, P->mask); o += 4;
        b[o++] = 3; b[o++] = 4; np_w32(b + o, P->router); o += 4;
        b[o++] = 6; b[o++] = 8; np_w32(b + o, P->dns1); np_w32(b + o + 4, P->dns2); o += 8;
    }
    b[o++] = 255;
    while (o < 300) b[o++] = 0;
    return o;
}

static void peer_dhcp(peer *P, const uint8_t *eth, uint32_t ipsrc, const uint8_t *m, size_t n)
{
    unsigned type = 0, i;
    uint32_t reqip = 0, ciaddr;
    int has_server = 0;
    size_t o;
    uint8_t buf[320];
    uint8_t *fr;
    if (n < 241 || m[0] != 1 || np_r32(m + 236) != 0x63825363u) return;
    ciaddr = np_r32(m + 12);
    for (i = 240; i + 1 < n && m[i] != 255;) {
        unsigned code = m[i], len;
        if (code == 0) { i++; continue; }
        len = m[i + 1];
        if (i + 2 + len > n) break;
        if (code == 53 && len == 1) type = m[i + 2];
        if (code == 50 && len == 4) reqip = np_r32(m + i + 2);
        if (code == 54) has_server = 1;
        if (code == 12) P->n_opt12++;
        if (code == 61) P->n_opt61++;
        if (code == 55 && len <= sizeof P->last_prl) { memcpy(P->last_prl, m + i + 2, len); P->last_prl_len = len; }
        if (code == 12 && len < sizeof P->last_hostname) { memcpy(P->last_hostname, m + i + 2, len); P->last_hostname[len] = 0; }
        i += 2u + len;
    }
    if (type >= 1 && type < 10) P->n_dhcp[type]++;
    if (type == 1 || type == 3) P->xid = np_r32(m + 4);
    if (P->dhcp_mode == NPD_SILENT) return;
    if (type == 3) {
        P->last_req_ciaddr = ciaddr; P->last_req_ip = reqip ? reqip : ciaddr; P->last_req_has_server = has_server;
        P->last_req_unicast = (memcmp(eth, P->mac, 6) == 0);
    }
    (void)ipsrc;
    if (type == 1) {
        o = np_dhcp_msg(P, buf, 2, m + 28, np_r32(m + 4), P->offer_ip, 0);
    } else if (type == 3) {
        if (P->dhcp_mode == NPD_NO_ACK) return;                     /* offers, never answers the REQUEST */
        if (P->dhcp_mode == NPD_NAK_REQUEST && P->nak_count > 0) {
            P->nak_count--;
            o = np_dhcp_msg(P, buf, 6, m + 28, np_r32(m + 4), 0, 0);
        } else {
            o = np_dhcp_msg(P, buf, 5, m + 28, np_r32(m + 4), reqip ? reqip : ciaddr, ciaddr);
        }
    } else return;
    if ((fr = peer_new(P)) == NULL) return;
    if (ciaddr != 0 && type == 3 && buf[240 + 2] == 5)   /* renewal: unicast reply */
        peer_done(P, np_frame_udp(fr, m + 28, P->mac, P->srv_ip, ciaddr, 67, 68, buf, o));
    else
        peer_done(P, np_frame_udp(fr, NP_BCAST, P->mac, P->srv_ip, 0xFFFFFFFFu, 67, 68, buf, o));
}

/* ---- DNS ---- */
static size_t np_dns_resp(peer *P, uint8_t *b, const uint8_t *q, size_t qn, unsigned rcode, int cname, uint32_t addr, int flip_id, int qr)
{
    size_t o, qend = 12;
    while (qend < qn && q[qend] != 0) qend += 1u + q[qend];
    qend += 5;                                          /* zero byte + type + class */
    if (qend > qn) return 0;
    memcpy(b, q, qend);
    if (flip_id) b[0] ^= 1u;
    b[2] = (uint8_t)(qr ? 0x81 : 0x01); b[3] = (uint8_t)(0x80 | rcode);
    np_w16(b + 4, 1); np_w16(b + 6, rcode ? 0 : (cname ? 2 : 1)); np_w16(b + 8, 0); np_w16(b + 10, 0);
    o = qend;
    if (rcode) return o;
    if (cname) {                                        /* www -> alias: CNAME record with an uncompressed target, then the A record for the target */
        static const uint8_t tgt[] = { 5, 'a', 'l', 'i', 'a', 's', 4, 't', 'e', 's', 't', 0 };
        np_w16(b + o, 0xC00Cu); np_w16(b + o + 2, 5); np_w16(b + o + 4, 1); np_w32(b + o + 6, 60); np_w16(b + o + 10, sizeof tgt);
        memcpy(b + o + 12, tgt, sizeof tgt); o += 12 + sizeof tgt;
        memcpy(b + o, tgt, sizeof tgt); o += sizeof tgt;
    } else { np_w16(b + o, 0xC00Cu); o += 2; }
    np_w16(b + o, 1); np_w16(b + o + 2, 1); np_w32(b + o + 4, 300); np_w16(b + o + 8, 4); np_w32(b + o + 10, addr);
    (void)P;
    return o + 14;
}

static void peer_dns_send(peer *P, const uint8_t *dmac, uint32_t dip, uint32_t sip, unsigned sport, unsigned dport, const uint8_t *m, size_t n)
{
    uint8_t *fr = peer_new(P);
    if (fr) peer_done(P, np_frame_udp(fr, dmac, P->mac, sip, dip, sport, dport, m, n));
}

/* ---- DNS: malformed answers (test code).  Every case starts from the good answer (np_dns_resp) and breaks one thing. ---- */
static uint32_t np_fz_next(peer *P) { uint32_t x = P->dns_fz ? P->dns_fz : 0x9E3779B9u; x ^= x << 13; x ^= x >> 17; x ^= x << 5; P->dns_fz = x; return x; }
static size_t np_dns_qend(const uint8_t *q, size_t qn)          /* offset just behind the question (the answer name starts here), 0 = bad question */
{
    size_t e = 12;
    while (e < qn && q[e] != 0) e += 1u + q[e];
    e += 5;
    return e <= qn ? e : 0;
}
static void peer_dns_malformed(peer *P, const uint8_t *eth, uint32_t cip, uint32_t sip, unsigned cport, const uint8_t *q, size_t qn, unsigned kind)
{
    static uint8_t r[1700];
    size_t n = np_dns_resp(P, r, q, qn, 0, 0, P->dns_a, 0, 1), an = np_dns_qend(q, qn), k, o;
    unsigned sport = 53, dport = cport;
    if (n == 0 || an == 0) return;
    switch (kind) {
    case NPB_WRONG_ID:    r[0] ^= 1u; break;
    case NPB_WRONG_SPORT: sport = 5353; break;
    case NPB_WRONG_DPORT: dport = cport + 1u; break;
    case NPB_TRUNC_HEADER: n = 12; break;                                       /* the header and nothing else */
    case NPB_TRUNC_NAME:  n = an > 14 ? an - 7 : 13; break;                     /* cut inside the question name */
    case NPB_TRUNC_RR:    n = n - 7; break;                                     /* cut inside the answer record */
    case NPB_LOOP_SELF:   np_w16(r + an, 0xC000u | (unsigned)an); break;       /* the answer name points at itself */
    case NPB_LOOP_MUTUAL:                                                       /* two pointers that point at each other: name at `an` -> an+2, whose two bytes (the type field) point back */
        np_w16(r + an, 0xC000u | (unsigned)(an + 2u));
        np_w16(r + an + 2, 0xC000u | (unsigned)an);
        break;
    case NPB_PTR_PAST_END: np_w16(r + an, 0xC000u | 0x3FF0u); break;           /* far beyond the message */
    case NPB_PTR_FORWARD:  np_w16(r + an, 0xC000u | (unsigned)(an + 6u)); break;
    case NPB_OVERSIZE:                                                          /* a VALID answer of more than 512 bytes: the good A record, then 40 additional records of 20 bytes */
        np_w16(r + 10, 40);
        for (k = 0; k < 40; k++) { o = n + k * 20u; np_w16(r + o, 0xC00Cu); np_w16(r + o + 2, 16); np_w16(r + o + 4, 1); np_w32(r + o + 6, 60); np_w16(r + o + 10, 8); memset(r + o + 12, 'x', 8); }
        n += 40u * 20u;
        break;
    case NPB_LABEL_64:                                                          /* a label of 64 bytes in the answer name (0x40 is the reserved label type) */
        r[an] = 64; memset(r + an + 1, 'a', 64); r[an + 65] = 0;
        np_w16(r + an + 66, 1); np_w16(r + an + 68, 1); np_w32(r + an + 70, 300); np_w16(r + an + 74, 4); np_w32(r + an + 76, P->dns_a);
        n = an + 80;
        break;
    case NPB_LABEL_RESERVED: r[an] = 0x80; break;                               /* reserved label type 10xxxxxx */
    case NPB_NAME_256:                                                          /* answer name of 5 labels of 63 bytes: 320 bytes with the length bytes */
        o = an;
        for (k = 0; k < 5; k++) { r[o++] = 63; memset(r + o, 'a', 63); o += 63; }
        r[o++] = 0;
        np_w16(r + o, 1); np_w16(r + o + 2, 1); np_w32(r + o + 4, 300); np_w16(r + o + 8, 4); np_w32(r + o + 10, P->dns_a);
        n = o + 14;
        break;
    case NPB_RDLEN_PAST: np_w16(r + n - 6, 0xFFFFu); break;                     /* RDLENGTH reaches far beyond the datagram */
    case NPB_ANCOUNT_MAX: np_w16(r + 6, 0xFFFFu); break;
    default: break;
    }
    P->n_dns_bad_sent++;
    peer_dns_send(P, eth + 6, cip, sip, sport, dport, r, n);
}
/* NPS_FUZZ: a few seeded mutations of the good answer */
static void peer_dns_fuzz(peer *P, const uint8_t *eth, uint32_t cip, uint32_t sip, unsigned cport, const uint8_t *q, size_t qn)
{
    static uint8_t r[1700];
    int cn = (int)(np_fz_next(P) & 1u);
    size_t n0 = np_dns_resp(P, r, q, qn, 0, cn, P->dns_a, 0, 1), n;
    unsigned copies = 1u + np_fz_next(P) % 3u, c;
    if (n0 == 0) return;
    for (c = 0; c < copies; c++) {
        static uint8_t m[1700];
        unsigned ops = 1u + np_fz_next(P) % 4u, i;
        n = n0;
        memcpy(m, r, n);
        for (i = 0; i < ops; i++) {
            uint32_t x = np_fz_next(P);
            switch (x % 7u) {
            case 0: m[np_fz_next(P) % n] ^= (uint8_t)(1u << ((x >> 8) % 8u)); break;                      /* bit flip */
            case 1: { static const uint8_t sp[] = { 0x00, 0x01, 0x3F, 0x40, 0x7F, 0x80, 0xBF, 0xC0, 0xFF }; m[np_fz_next(P) % n] = sp[(x >> 8) % sizeof sp]; } break;
            case 2: n = 1u + np_fz_next(P) % n; break;                                                    /* truncate */
            case 3: { size_t add = 1u + np_fz_next(P) % 500u, k; if (n + add < 1400u) { for (k = 0; k < add; k++) m[n + k] = (uint8_t)np_fz_next(P); n += add; } } break;   /* extend */
            case 4: { size_t from = np_fz_next(P) % n, to = np_fz_next(P) % n, len = 1u + np_fz_next(P) % 16u; if (from + len <= n && to + len <= n) memmove(m + to, m + from, len); } break;   /* splice */
            case 5: if (n >= 12) { static const unsigned sv[] = { 0, 1, 0x7FFF, 0xFFFF }; unsigned f = (x >> 8) % 4u; np_w16(m + 4 + 2u * f, sv[(x >> 12) % 4u]); } break;   /* a count to a special value */
            default: if (n > 20) { size_t at = 12u + np_fz_next(P) % (n - 12u); if (at + 1 < n) np_w16(m + at, 0xC000u | (np_fz_next(P) & 0x3FFFu)); } break;   /* a compression pointer anywhere */
            }
        }
        P->n_dns_bad_sent++;
        peer_dns_send(P, eth + 6, cip, sip, 53, cport, m, n);
    }
}

static void peer_dns(peer *P, const uint8_t *eth, uint32_t cip, uint32_t sip, unsigned cport, const uint8_t *q, size_t qn)
{
    uint8_t r[600];
    size_t n, qend = 12;
    unsigned i;
    if (qn < 17 || (q[2] & 0x80)) return;
    P->n_dns++; P->last_dns_sip = sip;
    P->last_dns_id = np_r16(q); P->last_dns_sport = cport;
    if (P->ndns_seen < 32) { P->dns_ids[P->ndns_seen] = P->last_dns_id; P->dns_sports[P->ndns_seen] = cport; P->ndns_seen++; }
    while (qend < qn && q[qend] != 0) qend += 1u + q[qend];
    if (P->dns_mode == NPS_SILENT) return;
    if (P->dns_mode == NPS_MALFORMED || P->dns_mode == NPS_FUZZ) {
        if (P->dns_mode == NPS_MALFORMED) peer_dns_malformed(P, eth, cip, sip, cport, q, qn, P->dns_bad);
        else peer_dns_fuzz(P, eth, cip, sip, cport, q, qn);
        if (!P->dns_then_good) return;
        n = np_dns_resp(P, r, q, qn, 0, 0, P->dns_a, 0, 1);
        if (n) peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, n);
        return;
    }
    {   /* "nx..." names do not exist */
        int nx = (qn > 13 && q[12] == 2 && (q[13] == 'n' || q[13] == 'N') && (q[14] == 'x' || q[14] == 'X'));
        if (P->dns_mode == NPS_NXDOMAIN || nx) {
            n = np_dns_resp(P, r, q, qn, 3, 0, 0, 0, 1);
            if (n) peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, n);
            return;
        }
        if (P->dns_mode == NPS_SERVFAIL) {
            n = np_dns_resp(P, r, q, qn, 2, 0, 0, 0, 1);
            if (n) peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, n);
            return;
        }
    }
    if (P->dns_mode == NPS_BAD_THEN_GOOD || P->dns_mode == NPS_BAD_ONLY) {
        uint32_t evil = NP_IP(6, 6, 6, 6);
        /* 0 wrong id */
        n = np_dns_resp(P, r, q, qn, 0, 0, evil, 1, 1);
        if (n) peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, n);
        /* 1 wrong destination port */
        n = np_dns_resp(P, r, q, qn, 0, 0, evil, 0, 1);
        if (n) peer_dns_send(P, eth + 6, cip, sip, 53, cport + 1, r, n);
        /* 2 wrong source port (not 53) */
        if (n) peer_dns_send(P, eth + 6, cip, sip, 5353, cport, r, n);
        /* 3 wrong source address */
        if (n) peer_dns_send(P, eth + 6, cip, NP_IP(10, 0, 0, 99), 53, cport, r, n);
        /* 4 not a response (QR clear) */
        n = np_dns_resp(P, r, q, qn, 0, 0, evil, 0, 0);
        if (n) peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, n);
        /* 5 truncated inside the question; 6 truncated inside the answer */
        n = np_dns_resp(P, r, q, qn, 0, 0, evil, 0, 1);
        if (n) { peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, qend > 14 ? qend - 2 : 14);
                 peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, n - 7); }
        /* 7 compression pointer to itself in the answer name; 8 pointer forward; 9 pointer into the header */
        if (n) {
            size_t an = qend + 5;                     /* start of the answer name */
            np_w16(r + an, 0xC000u | (unsigned)an); peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, n);
            np_w16(r + an, 0xC000u | (unsigned)(an + 6)); peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, n);
            np_w16(r + an, 0xC000u | 5u); peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, n);
            np_w16(r + an, 0xC00Cu);
        }
        /* 10 huge counts: ancount / nscount / arcount 65535 */
        if (n) {
            np_w16(r + 6, 0xFFFFu); np_w16(r + 8, 0xFFFFu); np_w16(r + 10, 0xFFFFu);
            peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, n);
            np_w16(r + 6, 1); np_w16(r + 8, 0); np_w16(r + 10, 0);
        }
        /* 11 question that does not match (other name) ; 12 other type ; 13 TC bit */
        if (n) {
            uint8_t save = r[13];
            r[13] ^= 0x20; if (r[13] == save) r[13] = 'z';
            r[13] = (uint8_t)(save == 'q' ? 'r' : 'q');
            peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, n);
            r[13] = save;
            np_w16(r + qend - 4, 28); peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, n);
            np_w16(r + qend - 4, 1);
            r[2] |= 0x02; peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, n);
            r[2] &= (uint8_t)~0x02;
            /* 14 two questions */
            np_w16(r + 4, 2); peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, n); np_w16(r + 4, 1);
            /* 15 A record with rdlength 3 */
            np_w16(r + n - 6, 3); peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, n - 1);
        }
        /* 16 answer name of 5 x 63 bytes (> 255); 17 reserved label type 0x40 in the answer name; 18 label that runs past the end of the message */
        n = np_dns_resp(P, r, q, qn, 0, 0, evil, 0, 1);
        if (n) {
            size_t an = qend + 5, o2 = an, k;
            for (k = 0; k < 5; k++) { r[o2++] = 63; memset(r + o2, 'a', 63); o2 += 63; }
            r[o2++] = 0;
            np_w16(r + o2, 1); np_w16(r + o2 + 2, 1); np_w32(r + o2 + 4, 300); np_w16(r + o2 + 8, 4); np_w32(r + o2 + 10, evil);
            peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, o2 + 14);
            n = np_dns_resp(P, r, q, qn, 0, 0, evil, 0, 1);
            r[an] = 0x40; peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, n);
            r[an] = 0x80; peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, n);
            r[an] = 60; peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, n);
        }
        if (P->dns_mode == NPS_BAD_ONLY) return;
        (void)i;
    }
    n = np_dns_resp(P, r, q, qn, 0, P->dns_mode == NPS_CNAME, P->dns_a, 0, 1);
    if (n) peer_dns_send(P, eth + 6, cip, sip, 53, cport, r, n);
}

/* ---- ICMP ---- */
static void np_echo_reply(peer *P, const uint8_t *f, uint32_t sip, uint32_t rsrc, unsigned rid, unsigned rseq,
                          const uint8_t *data, size_t dn, int bsum)
{
    uint8_t *o = peer_new(P);
    if (o) peer_done(P, np_frame_echo(o, f + 6, P->mac, rsrc, sip, 0, rid, rseq, data, dn, bsum));
}

static void peer_icmp(peer *P, const uint8_t *f, size_t n, uint32_t sip, uint32_t dip, const uint8_t *ic, size_t icn)
{
    unsigned id, seq;
    uint8_t other[1500];
    size_t dn;
    (void)n;
    if (icn >= 8 && ic[0] == 0) {
        P->n_echo_rep++; P->rep_id = np_r16(ic + 4); P->rep_seq = np_r16(ic + 6); P->rep_len = (unsigned)icn - 8u; P->rep_src = sip;
        P->rep_ok = (np_csum(ic, icn) == 0);
        return;
    }
    if (icn < 8 || ic[0] != 8 || !peer_owns(P, dip)) return;
    P->n_echo_req++;
    id = np_r16(ic + 4); seq = np_r16(ic + 6); dn = icn - 8;
    P->last_icmp_id = id; P->last_icmp_seq = seq;
    memcpy(other, ic + 8, dn);
    if (dn) other[dn - 1] ^= 0x55;
    switch (P->icmp_mode) {
    case NPI_SILENT: break;
    case NPI_BAD_SUM:    np_echo_reply(P, f, sip, dip, id, seq, ic + 8, dn, 1); break;
    case NPI_WRONG_ID:   np_echo_reply(P, f, sip, dip, id ^ 0x0100u, seq, ic + 8, dn, 0); break;
    case NPI_WRONG_SEQ:  np_echo_reply(P, f, sip, dip, id, seq ^ 1u, ic + 8, dn, 0); break;
    case NPI_WRONG_DATA: np_echo_reply(P, f, sip, dip, id, seq, other, dn, 0); break;
    case NPI_WRONG_SRC:  np_echo_reply(P, f, sip, NP_IP(10, 0, 0, 99), id, seq, ic + 8, dn, 0); break;
    case NPI_DUP:        np_echo_reply(P, f, sip, dip, id, seq, ic + 8, dn, 0); np_echo_reply(P, f, sip, dip, id, seq, ic + 8, dn, 0); break;
    case NPI_BAD_THEN_GOOD:
        np_echo_reply(P, f, sip, dip, id, seq, ic + 8, dn, 1);
        np_echo_reply(P, f, sip, dip, id ^ 0x0100u, seq, ic + 8, dn, 0);
        np_echo_reply(P, f, sip, dip, id, seq ^ 1u, ic + 8, dn, 0);
        np_echo_reply(P, f, sip, dip, id, seq, other, dn, 0);
        np_echo_reply(P, f, sip, NP_IP(10, 0, 0, 99), id, seq, ic + 8, dn, 0);
        np_echo_reply(P, f, sip, dip, id, seq, ic + 8, dn, 0);
        break;
    default:             np_echo_reply(P, f, sip, dip, id, seq, ic + 8, dn, 0); break;
    }
}

/* ---- the peer receives one frame from the stack ---- */
static void peer_rx(peer *P, const uint8_t *f, size_t n)
{
    unsigned et;
    memcpy(P->last_frame, f, n < sizeof P->last_frame ? n : sizeof P->last_frame); P->last_len = n;
    if (n < 14) { P->n_other++; return; }
    et = np_r16(f + 12);
    if (et == NP_ETH_ARP) { peer_arp(P, f, n); return; }
    if (et == NP_ETH_IP && n >= 34) {
        unsigned hl = (unsigned)(f[14] & 15) * 4, proto = f[23];
        uint32_t sip = np_r32(f + 26), dip = np_r32(f + 30);
        const uint8_t *t = f + 14 + hl;
        size_t tn = n - 14 - hl;
        if (hl < 20 || n < 14 + hl) { P->n_other++; return; }
        if (proto == 17 && tn >= 8) {
            unsigned sp = np_r16(t), dp = np_r16(t + 2);
            if (dp == 67 && sp == 68) { peer_dhcp(P, f, sip, t + 8, tn - 8); return; }
            if (dp == 53 && peer_owns(P, dip)) { peer_dns(P, f, sip, dip, sp, t + 8, tn - 8); return; }
            if (peer_owns(P, dip) || dip == 0xFFFFFFFFu) {
                /* UDP to a port nobody listens on: the stack should not have sent it */
            }
            P->n_other++; return;
        }
        if (proto == 1) { peer_icmp(P, f, n, sip, dip, t, tn); return; }
        if (proto == 1 || proto == 6) { P->n_other++; return; }
    }
    P->n_other++;
}

#endif
