/* nct_build.c -- value evaluation and symbolic frame builders (C99). */
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nct.h"

static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}
static void putmac(uint8_t *p, uint64_t m) {
    int i;
    for (i = 5; i >= 0; i--) { p[i] = (uint8_t)m; m >>= 8; }
}
static uint64_t getmac(const uint8_t *p) {
    uint64_t m = 0;
    int i;
    for (i = 0; i < 6; i++) m = m << 8 | p[i];
    return m;
}

void nct_seterr(ctx *c, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(c->lasterr, sizeof c->lasterr, fmt, ap);
    va_end(ap);
}

/* ------------------------------------------------------------ rng */
uint64_t nct_rng(uint64_t *s) {
    uint64_t x = *s;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *s = x;
    return x * 0x2545F4914F6CDD1DULL;
}

/* ------------------------------------------------------------ values */
static const struct { const char *n; uint64_t v; } SYM[] = {
    {"request", 1}, {"reply", 2},
    {"echo", 8}, {"echoreply", 0}, {"unreach", 3}, {"timeex", 11}, {"redirect", 5}, {"paramprob", 12},
    {"icmp", 1}, {"tcp", 6}, {"udp", 17}, {"ip", 0x0800}, {"arp", 0x0806},
    {"A", 1}, {"NS", 2}, {"CNAME", 5}, {"PTR", 12}, {"MX", 15}, {"TXT", 16}, {"AAAA", 28}, {"ANY", 255},
    {"IN", 1},
    {"NOERROR", 0}, {"FORMERR", 1}, {"SERVFAIL", 2}, {"NXDOMAIN", 3}, {"NOTIMP", 4}, {"REFUSED", 5},
    {"DISCOVER", 1}, {"OFFER", 2}, {"REQUEST", 3}, {"DECLINE", 4}, {"ACK", 5}, {"NAK", 6},
    {"RELEASE", 7}, {"INFORM", 8},
    {"true", 1}, {"false", 0}, {"on", 1}, {"off", 0},
};

static var *var_find(ctx *c, const char *name, size_t n) {
    int i;
    for (i = 0; i < c->nvars; i++)
        if (strlen(c->vars[i].name) == n && memcmp(c->vars[i].name, name, n) == 0) return &c->vars[i];
    return NULL;
}

static int term(ctx *c, const char *s, size_t n, uint64_t *out) {
    size_t i;
    char buf[64];
    if (n == 0 || n >= sizeof buf) { nct_seterr(c, "bad value term"); return -1; }
    if (s[0] == '$') {
        var *v = var_find(c, s + 1, n - 1);
        if (!v && n == 4 && memcmp(s + 1, "now", 3) == 0) { *out = c->now; return 0; }
        if (!v) {
            if (c->dry) { *out = 0; return 0; }
            nct_seterr(c, "undefined variable %.*s", (int)n, s);
            return -1;
        }
        if (v->str) { nct_seterr(c, "variable %.*s is a string, number needed", (int)n, s); return -1; }
        *out = v->num;
        return 0;
    }
    memcpy(buf, s, n);
    buf[n] = 0;
    /* MAC */
    {
        unsigned m[6];
        char tail;
        if (sscanf(buf, "%x:%x:%x:%x:%x:%x%c", &m[0], &m[1], &m[2], &m[3], &m[4], &m[5], &tail) == 6) {
            uint64_t v = 0;
            for (i = 0; i < 6; i++) v = v << 8 | (m[i] & 0xFF);
            *out = v;
            return 0;
        }
    }
    /* dotted quad */
    {
        unsigned a, b, d, e;
        char tail;
        if (sscanf(buf, "%u.%u.%u.%u%c", &a, &b, &d, &e, &tail) == 4 && a < 256 && b < 256 && d < 256 && e < 256) {
            *out = (uint64_t)a << 24 | b << 16 | d << 8 | e;
            return 0;
        }
    }
    if (isdigit((unsigned char)buf[0])) {
        char *end;
        unsigned long long v = strtoull(buf, &end, 0);
        if (*end == 0) { *out = v; return 0; }
        nct_seterr(c, "bad number '%s'", buf);
        return -1;
    }
    for (i = 0; i < sizeof SYM / sizeof SYM[0]; i++)
        if (strcmp(SYM[i].n, buf) == 0) { *out = SYM[i].v; return 0; }
    nct_seterr(c, "unknown symbol/number '%s'", buf);
    return -1;
}

/* term (('+'|'-') term)* ; arithmetic is 64-bit, callers mask to field width */
int nct_num(ctx *c, const char *s, uint64_t *out) {
    uint64_t acc = 0, t;
    int sign = 1, first = 1;
    const char *p = s;
    if (*p == 0) { nct_seterr(c, "empty value"); return -1; }
    for (;;) {
        const char *e = p;
        while (*e && *e != '+' && *e != '-') e++;
        if (e == p && first && *e == '-') { sign = -1; p++; first = 0; continue; }
        if (term(c, p, (size_t)(e - p), &t) != 0) return -1;
        acc = sign > 0 ? acc + t : acc - t;
        first = 0;
        if (*e == 0) break;
        sign = (*e == '+') ? 1 : -1;
        p = e + 1;
    }
    *out = acc;
    return 0;
}

int nct_hex(const char *s, size_t n, uint8_t *out, size_t cap, size_t *outlen) {
    size_t o = 0, i;
    int hi = -1;
    for (i = 0; i < n; i++) {
        int d;
        char ch = s[i];
        if (ch >= '0' && ch <= '9') d = ch - '0';
        else if (ch >= 'a' && ch <= 'f') d = ch - 'a' + 10;
        else if (ch >= 'A' && ch <= 'F') d = ch - 'A' + 10;
        else if (ch == ' ' || ch == ':' || ch == '_' || ch == '.') continue;
        else return -1;
        if (hi < 0) hi = d;
        else {
            if (o >= cap) return -1;
            out[o++] = (uint8_t)(hi << 4 | d);
            hi = -1;
        }
    }
    if (hi >= 0) return -1;
    *outlen = o;
    return 0;
}

const char *nct_kv(cmd *k, const char *key, size_t *len) {
    int i;
    for (i = 0; i < k->nkv; i++)
        if (k->a[i].op == 0 && strcmp(k->a[i].key, key) == 0) {
            k->a[i].used = 1;
            if (len) *len = k->a[i].vlen;
            return k->a[i].val;
        }
    return NULL;
}
int nct_has(cmd *k, const char *key) { return nct_kv(k, key, NULL) != NULL; }

int nct_kvnum(ctx *c, cmd *k, const char *key, uint64_t def, uint64_t *out) {
    const char *v = nct_kv(k, key, NULL);
    if (!v) { *out = def; return 0; }
    if (nct_num(c, v, out) != 0) {
        char m[NCT_ERRLEN];
        snprintf(m, sizeof m, "key %.60s: %.400s", key, c->lasterr);
        nct_seterr(c, "%s", m);
        return -1;
    }
    return 0;
}

#define NUM(var, key, def, bits) \
    do { uint64_t t_; if (nct_kvnum(c, k, key, (def), &t_) != 0) return -1; var = (t_) & (((uint64_t)1 << (bits)) - 1); } while (0)

#define NUM32(var, key, def) \
    do { uint64_t t_; if (nct_kvnum(c, k, key, (def), &t_) != 0) return -1; var = (uint32_t)t_; } while (0)

static int kvmac(ctx *c, cmd *k, const char *key, const uint8_t *def, uint8_t *out) {
    uint64_t v;
    if (!nct_has(k, key)) { memcpy(out, def, 6); return 0; }
    if (nct_kvnum(c, k, key, 0, &v) != 0) return -1;
    putmac(out, v);
    return 0;
}

/* payload from data= | hex= | fill= n= */
static int payload(ctx *c, cmd *k, uint8_t *buf, size_t cap, size_t *len) {
    size_t vl;
    const char *v;
    *len = 0;
    if ((v = nct_kv(k, "data", &vl)) != NULL) {
        if (vl > cap) { nct_seterr(c, "data too long"); return -1; }
        memcpy(buf, v, vl);
        *len = vl;
    } else if ((v = nct_kv(k, "hex", &vl)) != NULL) {
        if (nct_hex(v, vl, buf, cap, len) != 0) { nct_seterr(c, "bad hex"); return -1; }
    } else if (nct_has(k, "fill")) {
        const char *f = nct_kv(k, "fill", &vl);
        uint64_t n;
        if (nct_kvnum(c, k, "n", 0, &n) != 0) return -1;
        if (n > cap) { nct_seterr(c, "fill n too large"); return -1; }
        memset(buf, vl ? f[0] : 'x', (size_t)n);
        *len = (size_t)n;
    } else if (nct_has(k, "n")) {
        uint64_t n;
        if (nct_kvnum(c, k, "n", 0, &n) != 0) return -1;
        if (n > cap) { nct_seterr(c, "n too large"); return -1; }
        memset(buf, 'x', (size_t)n);
        *len = (size_t)n;
    }
    return 0;
}

/* ------------------------------------------------------------ wrapping */
typedef struct l4 {
    uint8_t b[NCT_FRAME_MAX];
    size_t len;
    int csum_off;   /* offset of checksum field, -1 none */
    int csum_udp;   /* 0 -> 0xFFFF substitution for UDP */
    int is_pseudo;
    unsigned proto;
    uint32_t def_src, def_dst;
    int have_def_src, have_def_dst;
    int udp_sport_default;
} l4;

static int finish_csum(ctx *c, cmd *k, l4 *l, uint32_t src, uint32_t dst) {
    size_t vl;
    const char *cs = nct_kv(k, "csum", &vl);
    uint16_t good;
    if (l->csum_off < 0) return 0;
    if (cs && strcmp(cs, "0") == 0 && l->proto == 17) { put16(l->b + l->csum_off, 0); return 0; }
    put16(l->b + l->csum_off, 0);
    if (l->is_pseudo) good = nct_l4csum(src, dst, l->proto, l->b, l->len);
    else good = nct_csum(l->b, l->len, 0);
    if (l->proto == 17 && good == 0) good = 0xFFFF;
    if (!cs || strcmp(cs, "ok") == 0) put16(l->b + l->csum_off, good);
    else if (strcmp(cs, "bad") == 0) put16(l->b + l->csum_off, (unsigned)(good ^ 0x5A5Au));
    else {
        uint64_t v;
        if (nct_num(c, cs, &v) != 0) return -1;
        put16(l->b + l->csum_off, (unsigned)v);
    }
    return 0;
}

static void pad_and_trunc(ctx *c, cmd *k, frame *f, int pad_default) {
    uint64_t t = 0, pad;
    nct_kvnum(c, k, "pad", (uint64_t)pad_default, &pad);
    if (pad && f->len < 60) {
        memset(f->b + f->len, 0, 60 - f->len);
        f->len = 60;
    }
    if (nct_has(k, "trunc")) {
        nct_kvnum(c, k, "trunc", 0, &t);
        if (t < f->len) f->len = (size_t)t;
    }
}

static int wrap_ip(ctx *c, cmd *k, l4 *l, frame *f) {
    uint8_t ethd[6], ethb[6], ethsrc[6];
    uint32_t src, dst, ttl, tos, ipid, ver, ihl, ipo, bcast_ip;
    uint64_t df, mf, frag, totlen_ov, v;
    uint8_t opts[60];
    size_t optlen = 0, hl, total;
    uint8_t *ip;
    unsigned proto = l->proto;
    uint64_t pv;
    size_t vl;
    const char *ics;

    memset(ethb, 0xFF, 6);
    NUM32(src, "src", l->have_def_src ? l->def_src : c->peer_ip);
    NUM32(dst, "dst", l->have_def_dst ? l->def_dst : c->cfg.ip);
    bcast_ip = c->cfg.mask ? (c->cfg.ip | ~c->cfg.mask) : 0xFFFFFFFFu;
    if (kvmac(c, k, "eth_dst", (dst == 0xFFFFFFFFu || dst == bcast_ip) ? ethb : c->cfg.mac, ethd) != 0) return -1;
    if (kvmac(c, k, "eth_src", c->peer_mac, ethsrc) != 0) return -1;
    NUM32(ttl, "ttl", 64);
    NUM32(tos, "tos", 0);
    if (nct_kvnum(c, k, "ipid", 0, &v) != 0) return -1;
    ipid = nct_has(k, "ipid") ? (uint32_t)v : ++c->ipid;
    NUM32(ver, "ver", 4);
    NUM(df, "df", 0, 1);
    NUM(mf, "mf", 0, 1);
    NUM(frag, "frag", 0, 13);
    if (nct_has(k, "ipproto")) { if (nct_kvnum(c, k, "ipproto", 0, &pv) != 0) return -1; proto = (unsigned)pv; }
    if ((ics = nct_kv(k, "ipopts", &vl)) != NULL) {
        if (nct_hex(ics, vl, opts, sizeof opts, &optlen) != 0) { nct_seterr(c, "bad ipopts"); return -1; }
        while (optlen & 3) opts[optlen++] = 0;
        if (optlen > 40) { nct_seterr(c, "ipopts too long"); return -1; }
    }
    hl = 20 + optlen;
    NUM32(ihl, "ihl", (uint32_t)(hl / 4));
    total = hl + l->len;
    if (total + 14 > NCT_FRAME_MAX) { nct_seterr(c, "frame too large"); return -1; }
    NUM(totlen_ov, "totlen", total, 16);

    memcpy(f->b, ethd, 6);
    memcpy(f->b + 6, ethsrc, 6);
    put16(f->b + 12, 0x0800);
    ip = f->b + 14;
    memset(ip, 0, hl);
    ip[0] = (uint8_t)(ver << 4 | (ihl & 15));
    ip[1] = (uint8_t)tos;
    put16(ip + 2, (unsigned)totlen_ov);
    put16(ip + 4, ipid);
    put16(ip + 6, (unsigned)(df << 14 | mf << 13 | frag));
    ip[8] = (uint8_t)ttl;
    ip[9] = (uint8_t)proto;
    put32(ip + 12, src);
    put32(ip + 16, dst);
    if (optlen) memcpy(ip + 20, opts, optlen);
    ipo = 0;
    {
        uint16_t cs = nct_csum(ip, hl, 0);
        const char *ic = nct_kv(k, "ipcsum", &vl);
        ipo = cs;
        if (ic && strcmp(ic, "bad") == 0) ipo = (uint32_t)(cs ^ 0x1234u);
        else if (ic && strcmp(ic, "ok") != 0) {
            if (nct_num(c, ic, &v) != 0) return -1;
            ipo = (uint32_t)v;
        }
        put16(ip + 10, ipo);
    }
    if (finish_csum(c, k, l, src, dst) != 0) return -1;
    memcpy(ip + hl, l->b, l->len);
    f->len = 14 + total;
    pad_and_trunc(c, k, f, 1);
    return 0;
}

/* ------------------------------------------------------------ protocols */
static int b_arp(ctx *c, cmd *k, frame *f) {
    uint64_t op, hw, pro, hlen, plen;
    uint8_t sha[6], tha[6], ethd[6], ethb[6], zero[6];
    uint32_t spa, tpa;
    uint8_t *a;
    memset(ethb, 0xFF, 6);
    memset(zero, 0, 6);
    NUM(op, "op", 1, 16);
    NUM(hw, "hw", 1, 16);
    NUM(pro, "pro", 0x0800, 16);
    NUM(hlen, "hlen", 6, 8);
    NUM(plen, "plen", 4, 8);
    NUM32(spa, "spa", c->peer_ip);
    NUM32(tpa, "tpa", c->cfg.ip);
    if (kvmac(c, k, "sha", c->peer_mac, sha) != 0) return -1;
    if (kvmac(c, k, "tha", op == 2 ? c->cfg.mac : zero, tha) != 0) return -1;
    if (kvmac(c, k, "eth_dst", op == 2 ? c->cfg.mac : ethb, ethd) != 0) return -1;
    memcpy(f->b, ethd, 6);
    if (kvmac(c, k, "eth_src", sha, f->b + 6) != 0) return -1;
    put16(f->b + 12, 0x0806);
    a = f->b + 14;
    put16(a, (unsigned)hw);
    put16(a + 2, (unsigned)pro);
    a[4] = (uint8_t)hlen;
    a[5] = (uint8_t)plen;
    put16(a + 6, (unsigned)op);
    memcpy(a + 8, sha, 6);
    put32(a + 14, spa);
    memcpy(a + 18, tha, 6);
    put32(a + 24, tpa);
    f->len = 14 + 28;
    pad_and_trunc(c, k, f, 1);
    return 0;
}

static int b_icmp(ctx *c, cmd *k, frame *f) {
    static l4 l;
    uint64_t type, code, id, seq, rest;
    size_t n;
    memset(&l, 0, sizeof l);
    NUM(type, "type", 8, 8);
    NUM(code, "code", 0, 8);
    NUM(id, "id", 1, 16);
    NUM(seq, "seq", 1, 16);
    NUM(rest, "rest", (id << 16 | seq), 32);
    if (payload(c, k, l.b + 8, sizeof l.b - 8, &n) != 0) return -1;
    l.b[0] = (uint8_t)type;
    l.b[1] = (uint8_t)code;
    put32(l.b + 4, (uint32_t)rest);
    l.len = 8 + n;
    l.csum_off = 2;
    l.proto = 1;
    return wrap_ip(c, k, &l, f);
}

static int b_udp(ctx *c, cmd *k, frame *f) {
    static l4 l;
    uint64_t sport, dport, ulen;
    size_t n;
    memset(&l, 0, sizeof l);
    NUM(sport, "sport", 40000, 16);
    NUM(dport, "dport", 0, 16);
    if (!nct_has(k, "dport")) { nct_seterr(c, "udp needs dport"); return -1; }
    if (payload(c, k, l.b + 8, sizeof l.b - 8, &n) != 0) return -1;
    NUM(ulen, "ulen", 8 + n, 16);
    put16(l.b, (unsigned)sport);
    put16(l.b + 2, (unsigned)dport);
    put16(l.b + 4, (unsigned)ulen);
    l.len = 8 + n;
    l.csum_off = 6;
    l.is_pseudo = 1;
    l.proto = 17;
    return wrap_ip(c, k, &l, f);
}

static int parse_flags(ctx *c, const char *s, unsigned *out) {
    unsigned v = 0;
    for (; *s; s++) {
        switch (*s) {
        case 'F': v |= 1; break;
        case 'S': v |= 2; break;
        case 'R': v |= 4; break;
        case 'P': v |= 8; break;
        case 'A': v |= 16; break;
        case 'U': v |= 32; break;
        case 'E': v |= 64; break;
        case 'C': v |= 128; break;
        case '.': break;
        default: nct_seterr(c, "bad flag letter '%c'", *s); return -1;
        }
    }
    *out = v;
    return 0;
}

static int b_tcp(ctx *c, cmd *k, frame *f) {
    static l4 l;
    uint64_t sport, dport, win, urg, mss, ws, sack, doff;
    uint32_t seq, ack;
    unsigned fl = 0;
    uint8_t opt[44];
    size_t optn = 0, n, vl;
    const char *fv;
    memset(&l, 0, sizeof l);
    if (!nct_has(k, "sport") || !nct_has(k, "dport")) { nct_seterr(c, "tcp needs sport and dport"); return -1; }
    NUM(sport, "sport", 0, 16);
    NUM(dport, "dport", 0, 16);
    NUM32(seq, "seq", 0);
    NUM32(ack, "ack", 0);
    NUM(win, "win", 8192, 16);
    NUM(urg, "urg", 0, 16);
    fv = nct_kv(k, "flags", &vl);
    if (fv && parse_flags(c, fv, &fl) != 0) return -1;
    if (nct_has(k, "mss")) { NUM(mss, "mss", 0, 16); opt[optn++] = 2; opt[optn++] = 4; put16(opt + optn, (unsigned)mss); optn += 2; }
    if (nct_has(k, "sackok")) { (void)nct_kv(k, "sackok", NULL); opt[optn++] = 4; opt[optn++] = 2; }
    if (nct_has(k, "wscale")) { NUM(ws, "wscale", 0, 8); opt[optn++] = 1; opt[optn++] = 3; opt[optn++] = 3; opt[optn++] = (uint8_t)ws; }
    (void)sack;
    if (nct_has(k, "tcpopts")) {
        const char *ov = nct_kv(k, "tcpopts", &vl);
        size_t m = 0;
        if (nct_hex(ov, vl, opt + optn, sizeof opt - optn, &m) != 0) { nct_seterr(c, "bad tcpopts"); return -1; }
        optn += m;
    }
    while (optn & 3) opt[optn++] = 0;
    if (optn > 40) { nct_seterr(c, "tcp options too long"); return -1; }
    if (payload(c, k, l.b + 20 + optn, sizeof l.b - 20 - optn, &n) != 0) return -1;
    NUM(doff, "doff", (20 + optn) / 4, 4);
    put16(l.b, (unsigned)sport);
    put16(l.b + 2, (unsigned)dport);
    put32(l.b + 4, seq);
    put32(l.b + 8, ack);
    l.b[12] = (uint8_t)(doff << 4);
    l.b[13] = (uint8_t)fl;
    put16(l.b + 14, (unsigned)win);
    put16(l.b + 18, (unsigned)urg);
    memcpy(l.b + 20, opt, optn);
    l.len = 20 + optn + n;
    l.csum_off = 16;
    l.is_pseudo = 1;
    l.proto = 6;
    return wrap_ip(c, k, &l, f);
}

/* raw IP: ipproto/proto + payload */
static int b_ip(ctx *c, cmd *k, frame *f) {
    static l4 l;
    uint64_t proto;
    size_t n;
    memset(&l, 0, sizeof l);
    NUM(proto, "proto", 253, 8);
    if (payload(c, k, l.b, sizeof l.b, &n) != 0) return -1;
    l.len = n;
    l.csum_off = -1;
    l.proto = (unsigned)proto;
    return wrap_ip(c, k, &l, f);
}

static int b_eth(ctx *c, cmd *k, frame *f) {
    size_t n;
    uint64_t t;
    uint8_t ethd[6], ethsrc[6];
    if (nct_has(k, "frame")) {
        /* whole frame as hex, nothing computed */
        const char *v;
        size_t vl;
        v = nct_kv(k, "frame", &vl);
        if (nct_hex(v, vl, f->b, sizeof f->b, &f->len) != 0) { nct_seterr(c, "bad frame hex"); return -1; }
        pad_and_trunc(c, k, f, 0);
        return 0;
    }
    if (kvmac(c, k, "eth_dst", c->cfg.mac, ethd) != 0) return -1;
    if (kvmac(c, k, "eth_src", c->peer_mac, ethsrc) != 0) return -1;
    NUM(t, "type", 0x0800, 16);
    if (payload(c, k, f->b + 14, sizeof f->b - 14, &n) != 0) return -1;
    memcpy(f->b, ethd, 6);
    memcpy(f->b + 6, ethsrc, 6);
    put16(f->b + 12, (unsigned)t);
    f->len = 14 + n;
    pad_and_trunc(c, k, f, 0);
    return 0;
}

/* ---- DNS ---- */
static int dns_name_tok(ctx *c, const char *s, size_t n, uint8_t *msg, size_t *o, size_t cap) {
    char buf[300];
    if (n >= sizeof buf) { nct_seterr(c, "dns name too long"); return -1; }
    memcpy(buf, s, n);
    buf[n] = 0;
    if (strcmp(buf, "@") == 0) {
        if (*o + 2 > cap) return -1;
        put16(msg + *o, 0xC00C);
        *o += 2;
        return 0;
    }
    if (strncmp(buf, "ptr:", 4) == 0) {
        unsigned v;
        if (strcmp(buf + 4, "here") == 0) v = (unsigned)*o;
        else v = (unsigned)strtoul(buf + 4, NULL, 0);
        if (*o + 2 > cap) return -1;
        put16(msg + *o, 0xC000u | v);
        *o += 2;
        return 0;
    }
    {
        size_t w = nct_dns_name_write(msg + *o, cap - *o, buf);
        if (w == 0) { nct_seterr(c, "bad dns name '%s'", buf); return -1; }
        *o += w;
    }
    return 0;
}

static int b_dns(ctx *c, cmd *k, frame *f) {
    static l4 l;
    uint64_t id, qr, opcode, aa, tc, rd, ra, rcode, qtype, qclass, sport, dport, flags;
    uint64_t qd, an, nsn, ar;
    size_t o = 12, vl, bodyn = 0, i;
    const char *qn;
    uint8_t body[1500];
    int nan = 0;
    memset(&l, 0, sizeof l);
    NUM(id, "id", 0, 16);
    NUM(qr, "qr", 1, 1);
    NUM(opcode, "opcode", 0, 4);
    NUM(aa, "aa", 0, 1);
    NUM(tc, "tc", 0, 1);
    NUM(rd, "rd", 1, 1);
    NUM(ra, "ra", 1, 1);
    NUM(rcode, "rcode", 0, 4);
    NUM(qtype, "qtype", 1, 16);
    NUM(qclass, "qclass", 1, 16);
    NUM(sport, "sport", qr ? 53 : 40000, 16);
    NUM(dport, "dport", qr ? 0 : 53, 16);
    if (qr && !nct_has(k, "dport")) { nct_seterr(c, "dns reply needs dport"); return -1; }
    NUM(flags, "flags", (qr << 15 | opcode << 11 | aa << 10 | tc << 9 | rd << 8 | ra << 7 | rcode), 16);
    qn = nct_kv(k, "qname", &vl);
    NUM(qd, "qd", qn ? 1 : 0, 16);
    if (qn) {
        if (dns_name_tok(c, qn, vl, l.b, &o, sizeof l.b) != 0) return -1;
        put16(l.b + o, (unsigned)qtype);
        put16(l.b + o + 2, (unsigned)qclass);
        o += 4;
    }
    for (i = 0; i < (size_t)k->nkv; i++) {
        char t[1500], *f1, *f2, *f3, *f4;
        uint8_t rd_[600];
        size_t rn = 0, rlen_pos;
        uint64_t ttl, ty;
        if (k->a[i].op != 0 || strcmp(k->a[i].key, "an") != 0) continue;
        k->a[i].used = 1;
        if (k->a[i].vlen >= sizeof t) { nct_seterr(c, "an= too long"); return -1; }
        memcpy(t, k->a[i].val, k->a[i].vlen);
        t[k->a[i].vlen] = 0;
        f1 = t;
        f2 = strchr(f1, ',');
        if (!f2) { nct_seterr(c, "an= needs TYPE,NAME,TTL,RDATA"); return -1; }
        *f2++ = 0;
        f3 = strchr(f2, ',');
        if (!f3) { nct_seterr(c, "an= needs TYPE,NAME,TTL,RDATA"); return -1; }
        *f3++ = 0;
        f4 = strchr(f3, ',');
        if (!f4) { nct_seterr(c, "an= needs TYPE,NAME,TTL,RDATA"); return -1; }
        *f4++ = 0;
        if (nct_num(c, f1, &ty) != 0 || nct_num(c, f3, &ttl) != 0) return -1;
        if (dns_name_tok(c, f2, strlen(f2), l.b, &o, sizeof l.b) != 0) return -1;
        if (o + 10 > sizeof l.b) { nct_seterr(c, "dns too large"); return -1; }
        put16(l.b + o, (unsigned)ty);
        put16(l.b + o + 2, 1);
        put32(l.b + o + 4, (uint32_t)ttl);
        rlen_pos = o + 8;
        o += 10;
        if (strncmp(f4, "hex:", 4) == 0) {
            if (nct_hex(f4 + 4, strlen(f4 + 4), rd_, sizeof rd_, &rn) != 0) { nct_seterr(c, "bad rdata hex"); return -1; }
            memcpy(l.b + o, rd_, rn);
        } else if (ty == 1) {
            uint64_t a4;
            if (nct_num(c, f4, &a4) != 0) return -1;
            put32(l.b + o, (uint32_t)a4);
            rn = 4;
        } else if (ty == 2 || ty == 5 || ty == 12) {
            size_t oo = o;
            if (dns_name_tok(c, f4, strlen(f4), l.b, &oo, sizeof l.b) != 0) return -1;
            rn = oo - o;
        } else {
            if (nct_hex(f4, strlen(f4), rd_, sizeof rd_, &rn) != 0) { nct_seterr(c, "bad rdata hex"); return -1; }
            memcpy(l.b + o, rd_, rn);
        }
        {
            uint64_t rl;
            NUM(rl, "rdlen", rn, 16);
            put16(l.b + rlen_pos, nct_has(k, "rdlen") ? (unsigned)rl : (unsigned)rn);
        }
        o += rn;
        nan++;
    }
    if (nct_has(k, "body")) {
        const char *bv = nct_kv(k, "body", &vl);
        if (nct_hex(bv, vl, body, sizeof body, &bodyn) != 0) { nct_seterr(c, "bad body hex"); return -1; }
        if (o + bodyn > sizeof l.b) { nct_seterr(c, "dns too large"); return -1; }
        memcpy(l.b + o, body, bodyn);
        o += bodyn;
    }
    NUM(an, "ancount", (uint64_t)nan, 16);
    NUM(nsn, "nscount", 0, 16);
    NUM(ar, "arcount", 0, 16);
    NUM(qd, "qdcount", qd, 16);
    put16(l.b, (unsigned)id);
    put16(l.b + 2, (unsigned)flags);
    put16(l.b + 4, (unsigned)qd);
    put16(l.b + 6, (unsigned)an);
    put16(l.b + 8, (unsigned)nsn);
    put16(l.b + 10, (unsigned)ar);
    /* wrap into UDP */
    {
        static l4 u;
        uint64_t ulen;
        memset(&u, 0, sizeof u);
        memcpy(u.b + 8, l.b, o);
        NUM(ulen, "ulen", 8 + o, 16);
        put16(u.b, (unsigned)sport);
        put16(u.b + 2, (unsigned)dport);
        put16(u.b + 4, (unsigned)ulen);
        u.len = 8 + o;
        u.csum_off = 6;
        u.is_pseudo = 1;
        u.proto = 17;
        if (qr) { u.def_src = c->cfg.dns; u.have_def_src = 1; }
        else { u.def_dst = c->cfg.dns; u.have_def_dst = 1; }
        return wrap_ip(c, k, &u, f);
    }
}

/* ---- DHCP ---- */
static int b_dhcp(ctx *c, cmd *k, frame *f) {
    static l4 u;
    uint8_t *m;
    uint64_t type, op, xid, secs, flags, sport, dport, lease, v, htype, hlen;
    uint32_t ciaddr, yiaddr, siaddr, giaddr, server;
    uint8_t chaddr[6];
    size_t o = 240, i, vl, hn;
    uint8_t hb[2048];
    int server_side;
    const char *hv;
    memset(&u, 0, sizeof u);
    m = u.b + 8;
    NUM(type, "type", 2, 8);
    server_side = (type == 2 || type == 5 || type == 6);
    NUM(op, "op", server_side ? 2 : 1, 8);
    NUM(htype, "htype", 1, 8);
    NUM(hlen, "hlen", 6, 8);
    NUM(xid, "xid", 0, 32);
    NUM(secs, "secs", 0, 16);
    NUM(flags, "flags", 0, 16);
    NUM32(ciaddr, "ciaddr", 0);
    NUM32(yiaddr, "yiaddr", 0);
    NUM32(siaddr, "siaddr", 0);
    NUM32(giaddr, "giaddr", 0);
    NUM32(server, "server", c->dhcp_server);
    if (kvmac(c, k, "chaddr", c->cfg.mac, chaddr) != 0) return -1;
    NUM(sport, "sport", server_side ? 67 : 68, 16);
    NUM(dport, "dport", server_side ? 68 : 67, 16);
    m[0] = (uint8_t)op;
    m[1] = (uint8_t)htype;
    m[2] = (uint8_t)hlen;
    put32(m + 4, (uint32_t)xid);
    put16(m + 8, (unsigned)secs);
    put16(m + 10, (unsigned)flags);
    put32(m + 12, ciaddr);
    put32(m + 16, yiaddr);
    put32(m + 20, siaddr);
    put32(m + 24, giaddr);
    memcpy(m + 28, chaddr, 6);
    if (nct_has(k, "cookie")) { (void)nct_kv(k, "cookie", NULL); m[236] = 0; m[237] = 0; m[238] = 0; m[239] = 0; }
    else { m[236] = 99; m[237] = 130; m[238] = 83; m[239] = 99; }
    if (nct_has(k, "rawopts")) {
        hv = nct_kv(k, "rawopts", &vl);
        if (nct_hex(hv, vl, hb, sizeof hb, &hn) != 0) { nct_seterr(c, "bad rawopts hex"); return -1; }
        memcpy(m + o, hb, hn);
        o += hn;
    } else {
        m[o++] = 53; m[o++] = 1; m[o++] = (uint8_t)type;
        if (server_side && !nct_has(k, "noserver")) { m[o++] = 54; m[o++] = 4; put32(m + o, server); o += 4; }
        if (type == 2 || type == 5) {
            NUM(lease, "lease", 3600, 32);
            m[o++] = 51; m[o++] = 4; put32(m + o, (uint32_t)lease); o += 4;
            if (nct_has(k, "t1")) { NUM(v, "t1", 0, 32); m[o++] = 58; m[o++] = 4; put32(m + o, (uint32_t)v); o += 4; }
            if (nct_has(k, "t2")) { NUM(v, "t2", 0, 32); m[o++] = 59; m[o++] = 4; put32(m + o, (uint32_t)v); o += 4; }
            if (nct_has(k, "mask")) { NUM(v, "mask", 0, 32); m[o++] = 1; m[o++] = 4; put32(m + o, (uint32_t)v); o += 4; }
            if (nct_has(k, "router")) { NUM(v, "router", 0, 32); m[o++] = 3; m[o++] = 4; put32(m + o, (uint32_t)v); o += 4; }
            if (nct_has(k, "dnssrv")) { NUM(v, "dnssrv", 0, 32); m[o++] = 6; m[o++] = 4; put32(m + o, (uint32_t)v); o += 4; }
        }
        if (!server_side) {
            if (nct_has(k, "reqip")) { NUM(v, "reqip", 0, 32); m[o++] = 50; m[o++] = 4; put32(m + o, (uint32_t)v); o += 4; }
            if (nct_has(k, "serverid")) { NUM(v, "serverid", 0, 32); m[o++] = 54; m[o++] = 4; put32(m + o, (uint32_t)v); o += 4; }
        }
        for (i = 0; i < (size_t)k->nkv; i++) {
            char t[600];
            char *colon;
            uint64_t code;
            size_t n;
            if (k->a[i].op != 0 || strcmp(k->a[i].key, "opt") != 0) continue;
            k->a[i].used = 1;
            if (k->a[i].vlen >= sizeof t) { nct_seterr(c, "opt= too long"); return -1; }
            memcpy(t, k->a[i].val, k->a[i].vlen);
            t[k->a[i].vlen] = 0;
            colon = strchr(t, ':');
            if (colon) *colon++ = 0;
            if (nct_num(c, t, &code) != 0) return -1;
            m[o++] = (uint8_t)code;
            if (colon) {
                if (nct_hex(colon, strlen(colon), m + o + 1, 255, &n) != 0) { nct_seterr(c, "bad opt hex"); return -1; }
                m[o++] = (uint8_t)n;
                o += n;
            }
            /* opt=N without ':' writes just the code byte (0 = pad, 255 = end) */
        }
        if (nct_has(k, "optlen")) {
            /* 'optlen=CODE:LEN' : option whose length byte lies about the data (malformed case) */
            const char *ol = nct_kv(k, "optlen", &vl);
            unsigned cd, ln;
            if (sscanf(ol, "%u:%u", &cd, &ln) != 2) { nct_seterr(c, "optlen=CODE:LEN"); return -1; }
            m[o++] = (uint8_t)cd;
            m[o++] = (uint8_t)ln;
        }
    }
    if (!nct_has(k, "noend")) m[o++] = 255;
    else (void)nct_kv(k, "noend", NULL);
    if (o < 300) o = 300; /* BOOTP minimum */
    if (nct_has(k, "dlen")) { NUM(v, "dlen", o, 16); if (v < o) o = (size_t)v; }
    u.len = 8 + o;
    put16(u.b, (unsigned)sport);
    put16(u.b + 2, (unsigned)dport);
    put16(u.b + 4, (unsigned)(8 + o));
    u.csum_off = 6;
    u.is_pseudo = 1;
    u.proto = 17;
    if (server_side) {
        u.def_src = server;
        u.have_def_src = 1;
        u.def_dst = 0xFFFFFFFFu;
        u.have_def_dst = 1;
    } else {
        u.def_src = 0;
        u.have_def_src = 1;
        u.def_dst = 0xFFFFFFFFu;
        u.have_def_dst = 1;
    }
    return wrap_ip(c, k, &u, f);
}

int nct_build(ctx *c, cmd *k, const char *proto, frame *f) {
    int r, i;
    memset(f->b, 0, 64);
    f->len = 0;
    if (strcmp(proto, "arp") == 0) r = b_arp(c, k, f);
    else if (strcmp(proto, "icmp") == 0) r = b_icmp(c, k, f);
    else if (strcmp(proto, "udp") == 0) r = b_udp(c, k, f);
    else if (strcmp(proto, "tcp") == 0) r = b_tcp(c, k, f);
    else if (strcmp(proto, "ip") == 0) r = b_ip(c, k, f);
    else if (strcmp(proto, "eth") == 0 || strcmp(proto, "raw") == 0) r = b_eth(c, k, f);
    else if (strcmp(proto, "dns") == 0) r = b_dns(c, k, f);
    else if (strcmp(proto, "dhcp") == 0) r = b_dhcp(c, k, f);
    else { nct_seterr(c, "unknown protocol '%s' for send", proto); return -1; }
    if (r != 0) return -1;
    (void)getmac;
    for (i = 0; i < k->nkv; i++)
        if (!k->a[i].used && k->a[i].op == 0) {
            nct_seterr(c, "unknown key '%s' for send %s", k->a[i].key, proto);
            return -1;
        }
    return 0;
}

/* ------------------------------------------------------------ fuzz support */
static unsigned r16(const uint8_t *p) { return (unsigned)(p[0] << 8 | p[1]); }

void nct_fix_checksums(uint8_t *f, size_t len) {
    uint8_t *ip;
    size_t hl, tot, tl;
    if (len < 34 || r16(f + 12) != 0x0800) return;
    ip = f + 14;
    if ((ip[0] >> 4) != 4) return;
    hl = (size_t)(ip[0] & 15) * 4;
    tot = r16(ip + 2);
    if (hl < 20 || hl > len - 14 || tot < hl || tot > len - 14) return;
    ip[10] = ip[11] = 0;
    put16(ip + 10, nct_csum(ip, hl, 0));
    if ((r16(ip + 6) & 0x3FFF) != 0) return; /* fragment */
    tl = tot - hl;
    {
        uint8_t *s = ip + hl;
        uint32_t src = (uint32_t)ip[12] << 24 | (uint32_t)ip[13] << 16 | (uint32_t)ip[14] << 8 | ip[15];
        uint32_t dst = (uint32_t)ip[16] << 24 | (uint32_t)ip[17] << 16 | (uint32_t)ip[18] << 8 | ip[19];
        uint16_t cs;
        if (ip[9] == 17 && tl >= 8) {
            unsigned ul = r16(s + 4);
            if (ul < 8 || ul > tl) return;
            s[6] = s[7] = 0;
            cs = nct_l4csum(src, dst, 17, s, ul);
            put16(s + 6, cs ? cs : 0xFFFF);
        } else if (ip[9] == 6 && tl >= 20) {
            s[16] = s[17] = 0;
            put16(s + 16, nct_l4csum(src, dst, 6, s, tl));
        } else if (ip[9] == 1 && tl >= 8) {
            s[2] = s[3] = 0;
            put16(s + 2, nct_csum(s, tl, 0));
        }
    }
}
