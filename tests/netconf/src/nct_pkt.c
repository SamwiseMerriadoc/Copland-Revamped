/* nct_pkt.c -- checksums and frame decoding for expectations (C99). */
#include <string.h>
#include "nct.h"

static unsigned rd16(const uint8_t *p) { return (unsigned)(p[0] << 8 | p[1]); }
static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

/* RFC 1071 one's-complement sum; returns the complemented 16-bit result. */
uint16_t nct_csum(const uint8_t *p, size_t n, uint32_t init) {
    uint32_t s = init;
    while (n > 1) {
        s += (uint32_t)(p[0] << 8 | p[1]);
        p += 2;
        n -= 2;
    }
    if (n) s += (uint32_t)(p[0] << 8);
    while (s >> 16) s = (s & 0xFFFFu) + (s >> 16);
    return (uint16_t)(~s & 0xFFFFu);
}

uint16_t nct_l4csum(uint32_t src, uint32_t dst, unsigned proto, const uint8_t *seg, size_t n) {
    uint32_t s = (src >> 16) + (src & 0xFFFF) + (dst >> 16) + (dst & 0xFFFF) + proto + (uint32_t)n;
    uint32_t t = 0;
    size_t i;
    /* sum segment without complement so pseudo header and data combine */
    for (i = 0; i + 1 < n; i += 2) t += (uint32_t)(seg[i] << 8 | seg[i + 1]);
    if (n & 1) t += (uint32_t)(seg[n - 1] << 8);
    s += t;
    while (s >> 16) s = (s & 0xFFFFu) + (s >> 16);
    return (uint16_t)(~s & 0xFFFFu);
}

/* ---- DNS names ---- */
int nct_dns_name_read(const uint8_t *m, size_t ml, size_t off, char *out, size_t cap, size_t *next) {
    size_t o = 0, hops = 0, pos = off;
    int jumped = 0;
    if (cap) out[0] = 0;
    for (;;) {
        unsigned l;
        if (pos >= ml) return -1;
        l = m[pos];
        if ((l & 0xC0) == 0xC0) {
            size_t ptr;
            if (pos + 1 >= ml) return -1;
            ptr = (size_t)((l & 0x3F) << 8 | m[pos + 1]);
            if (!jumped && next) *next = pos + 2;
            jumped = 1;
            if (++hops > 64 || ptr >= ml) return -1;
            pos = ptr;
            continue;
        }
        if (l & 0xC0) return -1;
        if (l == 0) {
            if (!jumped && next) *next = pos + 1;
            if (o < cap) out[o] = 0;
            return 0;
        }
        if (pos + 1 + l > ml) return -1;
        if (o && o + 1 < cap) out[o++] = '.';
        if (o + l + 1 >= cap) return -1;
        memcpy(out + o, m + pos + 1, l);
        o += l;
        out[o] = 0;
        pos += 1 + l;
    }
}

size_t nct_dns_name_write(uint8_t *out, size_t cap, const char *name) {
    size_t o = 0;
    const char *p = name;
    while (*p) {
        const char *e = strchr(p, '.');
        size_t l = e ? (size_t)(e - p) : strlen(p);
        if (l == 0 || l > 63 || o + l + 2 > cap) return 0;
        out[o++] = (uint8_t)l;
        memcpy(out + o, p, l);
        o += l;
        p += l;
        if (*p == '.') p++;
    }
    if (o + 1 > cap) return 0;
    out[o++] = 0;
    return o;
}

static void decode_dns(const uint8_t *m, size_t n, pkt *p) {
    size_t nx = 0;
    if (n < 12) return;
    p->is_dns = 1;
    p->d_id = rd16(m);
    p->d_flags = rd16(m + 2);
    p->d_qd = rd16(m + 4);
    p->d_an = rd16(m + 6);
    p->d_ns = rd16(m + 8);
    p->d_ar = rd16(m + 10);
    if (p->d_qd >= 1 && nct_dns_name_read(m, n, 12, p->d_qname, sizeof p->d_qname, &nx) == 0 && nx + 4 <= n) {
        p->d_qtype = rd16(m + nx);
        p->d_qclass = rd16(m + nx + 2);
    }
}

static void decode_dhcp(const uint8_t *m, size_t n, pkt *p) {
    size_t o;
    if (n < 240) return;
    p->is_dhcp = 1;
    p->h_op = m[0];
    p->h_htype = m[1];
    p->h_hlen = m[2];
    p->h_xid = rd32(m + 4);
    p->h_secs = rd16(m + 8);
    p->h_flags = rd16(m + 10);
    p->h_ciaddr = rd32(m + 12);
    p->h_yiaddr = rd32(m + 16);
    p->h_siaddr = rd32(m + 20);
    p->h_giaddr = rd32(m + 24);
    memcpy(p->h_chaddr, m + 28, 6);
    p->h_msgtype = -1;
    p->h_cookie_ok = (m[236] == 99 && m[237] == 130 && m[238] == 83 && m[239] == 99);
    if (!p->h_cookie_ok) return;
    o = 240;
    while (o < n) {
        unsigned code = m[o], l;
        if (code == 0) { o++; continue; }
        if (code == 255) break;
        if (o + 1 >= n) break;
        l = m[o + 1];
        if (o + 2 + l > n) break;
        p->h_optseen[code] = 1;
        if (code == 53 && l == 1) p->h_msgtype = m[o + 2];
        else if (code == 50 && l == 4) { p->h_reqip = rd32(m + o + 2); p->h_has_reqip = 1; }
        else if (code == 54 && l == 4) { p->h_server = rd32(m + o + 2); p->h_has_server = 1; }
        else if (code == 51 && l == 4) { p->h_lease = rd32(m + o + 2); p->h_has_lease = 1; }
        else if (code == 12) {
            size_t c = l < sizeof p->h_hostname - 1 ? l : sizeof p->h_hostname - 1;
            memcpy(p->h_hostname, m + o + 2, c);
            p->h_hostname[c] = 0;
        }
        o += 2 + l;
    }
}

static void decode_tcp(const uint8_t *s, size_t n, pkt *p) {
    size_t o, end;
    p->is_tcp = 1;
    p->t_mss = p->t_wscale = p->t_sackok = -1;
    p->t_sport = rd16(s);
    p->t_dport = rd16(s + 2);
    p->t_seq = rd32(s + 4);
    p->t_ack = rd32(s + 8);
    p->t_doff = s[12] >> 4;
    p->t_flags = s[13];
    p->t_win = rd16(s + 14);
    p->t_urg = rd16(s + 18);
    if (p->t_doff < 5 || (size_t)p->t_doff * 4 > n) { p->bad_l4 = 1; return; }
    end = (size_t)p->t_doff * 4;
    p->t_data = s + end;
    p->t_dlen = n - end;
    o = 20;
    while (o < end) {
        unsigned k = s[o], l;
        if (k == 0) break;
        if (k == 1) { o++; continue; }
        if (o + 1 >= end) { p->bad_l4 = 1; break; }
        l = s[o + 1];
        if (l < 2 || o + l > end) { p->bad_l4 = 1; break; }
        if (k == 2 && l == 4) p->t_mss = (int)rd16(s + o + 2);
        else if (k == 3 && l == 3) p->t_wscale = s[o + 2];
        else if (k == 4 && l == 2) p->t_sackok = 1;
        o += l;
    }
}

void nct_decode(const uint8_t *f, size_t len, pkt *p) {
    size_t hl, tl;
    memset(p, 0, sizeof *p);
    p->raw = f;
    p->len = len;
    if (len < 14) return;
    memcpy(p->eth_dst, f, 6);
    memcpy(p->eth_src, f + 6, 6);
    p->eth_type = rd16(f + 12);
    if (p->eth_type == 0x0806) {
        if (len < 14 + 28) return;
        p->is_arp = 1;
        p->a_hw = rd16(f + 14);
        p->a_pro = rd16(f + 16);
        p->a_hlen = f[18];
        p->a_plen = f[19];
        p->a_op = rd16(f + 20);
        memcpy(p->a_sha, f + 22, 6);
        p->a_spa = rd32(f + 28);
        memcpy(p->a_tha, f + 32, 6);
        p->a_tpa = rd32(f + 38);
        return;
    }
    if (p->eth_type != 0x0800 || len < 14 + 20) return;
    {
        const uint8_t *ip = f + 14;
        size_t avail = len - 14;
        p->is_ip = 1;
        p->ip_ver = ip[0] >> 4;
        p->ip_ihl = ip[0] & 15;
        p->ip_tos = ip[1];
        p->ip_totlen = rd16(ip + 2);
        p->ip_id = rd16(ip + 4);
        p->ip_df = (ip[6] >> 6) & 1;
        p->ip_mf = (ip[6] >> 5) & 1;
        p->ip_frag = (unsigned)(rd16(ip + 6) & 0x1FFF);
        p->ip_ttl = ip[8];
        p->ip_proto = ip[9];
        p->ip_src = rd32(ip + 12);
        p->ip_dst = rd32(ip + 16);
        hl = (size_t)p->ip_ihl * 4;
        if (p->ip_ver != 4 || hl < 20 || hl > avail || p->ip_totlen < hl || p->ip_totlen > avail ||
            nct_csum(ip, hl, 0) != 0) {
            p->bad_ip = 1;
            return;
        }
        tl = p->ip_totlen - hl;
        p->l4 = ip + hl;
        p->l4len = tl;
        if (p->ip_frag != 0 || p->ip_mf) return; /* fragment: no L4 parse */
        switch (p->ip_proto) {
        case 1:
            if (tl < 8) { p->bad_l4 = 1; return; }
            p->is_icmp = 1;
            p->ic_type = p->l4[0];
            p->ic_code = p->l4[1];
            p->ic_rest = rd32(p->l4 + 4);
            p->ic_id = rd16(p->l4 + 4);
            p->ic_seq = rd16(p->l4 + 6);
            p->ic_data = p->l4 + 8;
            p->ic_dlen = tl - 8;
            if (nct_csum(p->l4, tl, 0) != 0) p->bad_l4 = 1;
            if ((p->ic_type == 3 || p->ic_type == 4 || p->ic_type == 5 || p->ic_type == 11 || p->ic_type == 12) &&
                p->ic_dlen >= 20 && (p->ic_data[0] >> 4) == 4) {
                size_t oh = (size_t)(p->ic_data[0] & 15) * 4;
                p->ic_has_orig = 1;
                p->o_proto = p->ic_data[9];
                p->o_src = rd32(p->ic_data + 12);
                p->o_dst = rd32(p->ic_data + 16);
                if (oh >= 20 && p->ic_dlen >= oh + 4) {
                    p->o_sport = rd16(p->ic_data + oh);
                    p->o_dport = rd16(p->ic_data + oh + 2);
                }
            }
            break;
        case 17:
            if (tl < 8) { p->bad_l4 = 1; return; }
            p->is_udp = 1;
            p->u_sport = rd16(p->l4);
            p->u_dport = rd16(p->l4 + 2);
            p->u_len = rd16(p->l4 + 4);
            p->u_sum = rd16(p->l4 + 6);
            if (p->u_len < 8 || p->u_len > tl) { p->bad_l4 = 1; return; }
            p->u_data = p->l4 + 8;
            p->u_dlen = p->u_len - 8;
            if (p->u_sum != 0) {
                uint16_t c = nct_l4csum(p->ip_src, p->ip_dst, 17, p->l4, p->u_len);
                if (c != 0) p->bad_l4 = 1;
            }
            if (p->u_sport == 53 || p->u_dport == 53) decode_dns(p->u_data, p->u_dlen, p);
            if ((p->u_sport == 67 || p->u_sport == 68) && (p->u_dport == 67 || p->u_dport == 68))
                decode_dhcp(p->u_data, p->u_dlen, p);
            break;
        case 6:
            if (tl < 20) { p->bad_l4 = 1; return; }
            decode_tcp(p->l4, tl, p);
            if (nct_l4csum(p->ip_src, p->ip_dst, 6, p->l4, tl) != 0) p->bad_l4 = 1;
            break;
        default:
            break;
        }
    }
}
