/* tpi_opt.c -- option management of the TPI mapping layer.  Freestanding C99. See tpi_opt.h. */
#include <string.h>

#include "ns_abi.h"
#include "tpi_prim.h"
#include "tpi_opt.h"

/* the stack's fixed buffer sizes: TCP_WND and TCP_SND_BUF of source/copland/net/port/lwipopts.h (4 x 1460; VERIFIED in that file) */
#define BUF_FIXED 5840u
#define TCP_MSS_V 1460u

#define K_TCP 1u
#define K_UDP 2u
#define K_ANY 3u

typedef struct optdef {
    uint32_t level, name;
    uint8_t  kinds;       /* K_* */
    uint8_t  vsize;       /* natural value size in bytes (1 = byte option, 4, 8) */
    uint8_t  rw;          /* RW_* */
    uint8_t  id;
} optdef;

enum { RW_ANY, RW_ASSOC, RW_NEVER };   /* writable in every state but UNINIT / writable except T_UNBND / read-only */
enum { O_TOS = 1, O_TTL, O_REUSE, O_NODELAY, O_MAXSEG, O_KA, O_CKSUM, O_RXICMP, O_SNDBUF, O_RCVBUF };

static const optdef g_opts[] = {
    { TPI_INET_IP,     TPI_IP_TOS,        K_ANY, 1, RW_ASSOC, O_TOS },
    { TPI_INET_IP,     TPI_IP_TTL,        K_ANY, 1, RW_ASSOC, O_TTL },
    { TPI_INET_IP,     TPI_IP_REUSEADDR,  K_ANY, 4, RW_ANY,   O_REUSE },
    { TPI_INET_TCP,    TPI_TCP_NODELAY,   K_TCP, 4, RW_ASSOC, O_NODELAY },
    { TPI_INET_TCP,    TPI_TCP_MAXSEG,    K_TCP, 4, RW_NEVER, O_MAXSEG },
    { TPI_INET_TCP,    TPI_TCP_KEEPALIVE, K_TCP, 8, RW_ASSOC, O_KA },
    { TPI_INET_UDP,    TPI_UDP_CHECKSUM,  K_UDP, 4, RW_ASSOC, O_CKSUM },
    { TPI_INET_UDP,    TPI_UDP_RX_ICMP,   K_UDP, 4, RW_NEVER, O_RXICMP },
    { TPI_XTI_GENERIC, TPI_XTI_SNDBUF,    K_ANY, 4, RW_ANY,   O_SNDBUF },
    { TPI_XTI_GENERIC, TPI_XTI_RCVBUF,    K_ANY, 4, RW_ANY,   O_RCVBUF },
};
#define NOPTS (sizeof g_opts / sizeof g_opts[0])

void tpi_opt_defaults(tpi_optvals *v, uint8_t kind)
{
    (void)kind;
    memset(v, 0, sizeof *v);
    v->nodelay = TPI_T_NO; v->reuseaddr = TPI_T_NO;
    v->rcvbuf = BUF_FIXED; v->sndbuf = BUF_FIXED;
    v->ka_onoff = TPI_T_NO; v->ka_timeout = TPI_T_UNSPEC;
    v->checksum = TPI_T_YES;
    v->ttl = 255u; v->tos = 0u;
}

static uint32_t rd32(const uint8_t *p) { uint32_t x; memcpy(&x, p, 4); return x; }
static void     wr32(uint8_t *p, uint32_t x) { memcpy(p, &x, 4); }

static const optdef *find(uint8_t kind, uint32_t level, uint32_t name)
{
    size_t i;
    for (i = 0; i < NOPTS; i++)
        if (g_opts[i].level == level && g_opts[i].name == name && (g_opts[i].kinds & (kind == NS_KIND_TCP ? K_TCP : K_UDP))) return &g_opts[i];
    return NULL;
}

static int level_known(uint8_t kind, uint32_t level)
{
    size_t i;
    for (i = 0; i < NOPTS; i++)
        if (g_opts[i].level == level && (g_opts[i].kinds & (kind == NS_KIND_TCP ? K_TCP : K_UDP))) return 1;
    return 0;
}

/* write the current / default value of an option into val (vsize bytes); returns bytes written */
static unsigned get_value(const tpi_optvals *v, const optdef *d, unsigned width, uint8_t *val)
{
    uint32_t x = 0, y = 0;
    unsigned two = 0;
    switch (d->id) {
    case O_TOS: x = v->tos; break;
    case O_TTL: x = v->ttl; break;
    case O_REUSE: x = v->reuseaddr; break;
    case O_NODELAY: x = v->nodelay; break;
    case O_MAXSEG: x = TCP_MSS_V; break;
    case O_KA: x = v->ka_onoff; y = v->ka_timeout; two = 1; break;
    case O_CKSUM: x = v->checksum; break;
    case O_RXICMP: x = TPI_T_NO; break;
    case O_SNDBUF: x = v->sndbuf; break;
    default: x = v->rcvbuf; break;
    }
    if (two) { wr32(val, x); wr32(val + 4, y); return 8; }
    if (width == 1) { val[0] = (uint8_t)x; return 1; }
    wr32(val, x);
    return 4;
}

/* validate and (unless check_only) store a value.  Returns the status; *val is rewritten when the stack uses a different value. */
static uint32_t set_value(tpi_optvals *v, const optdef *d, unsigned width, uint8_t *val, int check_only, uint8_t state)
{
    uint32_t x = 0, y = 0, status = TPI_T_SUCCESS;
    if (d->rw == RW_NEVER) return TPI_T_READONLY;
    if (d->rw == RW_ASSOC && state == TS_UNBND) return TPI_T_READONLY;
    if (d->id == O_KA) { x = rd32(val); y = rd32(val + 4); } else if (width == 1) x = val[0]; else x = rd32(val);
    switch (d->id) {
    case O_REUSE: case O_NODELAY:
        if (x > 1u) return TPI_T_FAILURE;
        if (!check_only) { if (d->id == O_REUSE) v->reuseaddr = x; else v->nodelay = x; }
        break;
    case O_CKSUM:
        if (x != 1u) return TPI_T_FAILURE;              /* the stack always checksums: "off" cannot be honoured */
        break;
    case O_TOS:
        if (x > 255u) return TPI_T_FAILURE;
        if (!check_only) v->tos = x;
        break;
    case O_TTL:
        if (x < 1u || x > 255u) return TPI_T_FAILURE;
        if (!check_only) v->ttl = x;
        break;
    case O_SNDBUF: case O_RCVBUF:
        if (x == 0) return TPI_T_FAILURE;
        if (x != BUF_FIXED) { status = TPI_T_PARTSUCCESS; wr32(val, BUF_FIXED); }   /* the stack's buffers have a fixed size: say so */
        break;
    case O_KA:
        if (x != TPI_T_YES && x != TPI_T_NO) return TPI_T_FAILURE;           /* T_YES|T_GARBAGE is not supported (OT text) */
        if (y != TPI_T_UNSPEC) {
            if ((int32_t)y <= 0) return TPI_T_FAILURE;
            if (y < 120u) { y = 120u; status = TPI_T_PARTSUCCESS; wr32(val + 4, y); }   /* OT text: less than 120 minutes is renegotiated to 120 */
        }
        if (!check_only) { v->ka_onoff = x; v->ka_timeout = y; }
        break;
    default: return TPI_T_FAILURE;
    }
    return status;
}

static int emit(uint8_t *out, size_t *outlen, size_t cap, uint32_t level, uint32_t name, uint32_t status, const uint8_t *val, unsigned vlen)
{
    size_t need = TPI_OPT_HDR + vlen, padded = TPI_T_ALIGN(need);
    if (*outlen + padded > cap) return -1;
    memset(out + *outlen, 0, padded);
    wr32(out + *outlen, (uint32_t)need); wr32(out + *outlen + 4, level); wr32(out + *outlen + 8, name); wr32(out + *outlen + 12, status);
    if (vlen) memcpy(out + *outlen + TPI_OPT_HDR, val, vlen);
    *outlen += padded;
    return 0;
}

/* process the options of one request.  `fn` per option is done in order; nothing partial is stored when the buffer is malformed
 * because the whole buffer is parsed and measured first. */
static int walk(tpi_optvals *v, uint8_t kind, uint8_t state, uint32_t flags, const uint8_t *in, size_t inlen,
                uint8_t *out, size_t *outlen, uint32_t *overall, int check_only)
{
    size_t off = 0, cap = TPI_OPT_MAX_OUT;
    unsigned nsucc = 0, npart = 0, nfail = 0;
    uint32_t firstfail = 0;
    int same = 1;
    *outlen = 0;
    /* pass 1: framing */
    while (off < inlen) {
        uint32_t len;
        if (inlen - off < TPI_OPT_HDR) return -1;
        len = rd32(in + off);
        if (len < TPI_OPT_HDR || len > inlen - off) return -1;
        { size_t adv = TPI_T_ALIGN(len); off += (adv > inlen - off) ? inlen - off : adv; }
    }
    /* pass 2: options */
    off = 0;
    while (off < inlen) {
        size_t start = off;
        uint32_t len = rd32(in + off), level = rd32(in + off + 4), name = rd32(in + off + 8);
        unsigned vlen = len - TPI_OPT_HDR;
        uint32_t status = TPI_T_NOTSUPPORT;
        uint8_t  val[8];
        const optdef *d;
        { size_t adv = TPI_T_ALIGN(len); off += (adv > inlen - off) ? inlen - off : adv; }
        if (name == TPI_T_ALLOPT) {
            size_t i;
            if (flags != TPI_T_CURRENT && flags != TPI_T_DEFAULT) {
                if (emit(out, outlen, cap, level, name, TPI_T_NOTSUPPORT, NULL, 0)) return -1;
                nfail++; if (!firstfail) firstfail = TPI_T_NOTSUPPORT; else if (firstfail != TPI_T_NOTSUPPORT) same = 0;
                continue;
            }
            if (level != TPI_XTI_GENERIC && !level_known(kind, level)) {
                if (emit(out, outlen, cap, level, name, TPI_T_NOTSUPPORT, NULL, 0)) return -1;
                nfail++; if (!firstfail) firstfail = TPI_T_NOTSUPPORT; else if (firstfail != TPI_T_NOTSUPPORT) same = 0;
                continue;
            }
            for (i = 0; i < NOPTS; i++) {
                tpi_optvals dv;
                const tpi_optvals *src = v;
                unsigned n;
                if (!(g_opts[i].kinds & (kind == NS_KIND_TCP ? K_TCP : K_UDP))) continue;
                if (level != TPI_XTI_GENERIC && g_opts[i].level != level) continue;
                if (flags == TPI_T_DEFAULT) { tpi_opt_defaults(&dv, kind); src = &dv; }
                n = get_value(src, &g_opts[i], g_opts[i].vsize, val);
                if (emit(out, outlen, cap, g_opts[i].level, g_opts[i].name, TPI_T_SUCCESS, val, n)) return -1;
                nsucc++;
            }
            continue;
        }
        d = find(kind, level, name);
        if (d == NULL) {
            /* unsupported option: the request's own bytes are echoed with the status */
            if (emit(out, outlen, cap, level, name, TPI_T_NOTSUPPORT, in + start + TPI_OPT_HDR, vlen > 8 ? 8 : vlen)) return -1;
            nfail++; if (!firstfail) firstfail = TPI_T_NOTSUPPORT; else if (firstfail != TPI_T_NOTSUPPORT) same = 0;
            continue;
        }
        if (flags == TPI_T_CURRENT || flags == TPI_T_DEFAULT) {
            tpi_optvals dv;
            const tpi_optvals *src = v;
            unsigned width = vlen == 1 ? 1u : d->vsize;
            unsigned n;
            if (flags == TPI_T_DEFAULT) { tpi_opt_defaults(&dv, kind); src = &dv; }
            if (d->id != O_KA && d->vsize == 4 && vlen != 0 && vlen != 4) { status = TPI_T_FAILURE; n = 0; }
            else { n = get_value(src, d, width, val); status = TPI_T_SUCCESS; }
            if (emit(out, outlen, cap, level, name, status, val, n)) return -1;
            if (status == TPI_T_SUCCESS) nsucc++; else { nfail++; if (!firstfail) firstfail = status; else if (firstfail != status) same = 0; }
            continue;
        }
        /* T_NEGOTIATE / T_CHECK: the value must have a legal width */
        {
            unsigned want = d->vsize;
            int ok = (d->vsize == 1) ? (vlen == 1 || vlen == 4) : (vlen == want);
            if (!ok) return -1;                                 /* malformed value: TBADOPT for the whole request */
            memset(val, 0, sizeof val);
            memcpy(val, in + start + TPI_OPT_HDR, vlen);
            status = set_value(v, d, vlen, val, check_only, state);
            if (emit(out, outlen, cap, level, name, status, val, vlen)) return -1;
            if (status == TPI_T_SUCCESS) nsucc++;
            else if (status == TPI_T_PARTSUCCESS) npart++;
            else { nfail++; if (!firstfail) firstfail = status; else if (firstfail != status) same = 0; }
        }
    }
    if (nfail == 0 && npart == 0) *overall = TPI_T_SUCCESS;
    else if (nsucc > 0 || npart > 0) *overall = TPI_T_PARTSUCCESS;
    else *overall = same ? firstfail : TPI_T_FAILURE;
    return 0;
}

int tpi_opt_process(tpi_optvals *v, uint8_t kind, uint8_t state, uint32_t flags,
                    const uint8_t *in, size_t inlen, uint8_t *out, size_t *outlen, uint32_t *overall)
{
    tpi_optvals work = *v;
    int r;
    if (flags != TPI_T_NEGOTIATE && flags != TPI_T_CHECK && flags != TPI_T_DEFAULT && flags != TPI_T_CURRENT) return -1;
    r = walk(&work, kind, state, flags, in, inlen, out, outlen, overall, flags != TPI_T_NEGOTIATE);
    if (r == 0 && flags == TPI_T_NEGOTIATE) *v = work;       /* a malformed buffer leaves everything untouched */
    return r;
}

int tpi_opt_apply_strict(tpi_optvals *v, uint8_t kind, uint8_t state, const uint8_t *in, size_t inlen)
{
    uint8_t out[TPI_OPT_MAX_OUT];
    size_t olen;
    uint32_t overall;
    tpi_optvals work = *v;
    if (inlen == 0) return 0;
    if (walk(&work, kind, state, TPI_T_CHECK, in, inlen, out, &olen, &overall, 1) != 0 || overall != TPI_T_SUCCESS) return -1;
    if (walk(&work, kind, state, TPI_T_NEGOTIATE, in, inlen, out, &olen, &overall, 0) != 0 || overall != TPI_T_SUCCESS) return -1;
    *v = work;
    return 0;
}

int tpi_opt_check_strict(const tpi_optvals *v, uint8_t kind, uint8_t state, const uint8_t *in, size_t inlen)
{
    uint8_t out[TPI_OPT_MAX_OUT];
    size_t olen;
    uint32_t overall;
    tpi_optvals work = *v;
    if (inlen == 0) return 0;
    if (walk(&work, kind, state, TPI_T_CHECK, in, inlen, out, &olen, &overall, 1) != 0 || overall != TPI_T_SUCCESS) return -1;
    return 0;
}
