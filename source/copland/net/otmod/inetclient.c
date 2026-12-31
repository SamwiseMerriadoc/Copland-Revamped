/* inetclient.c -- pure logic of OTInetClientLib (see inetclient.h and design note INET_DESIGN;).
 * No Open Transport call, no libc (own byte loops; the PowerPC build adds -fno-tree-loop-distribute-patterns so the compiler does not call memset/memcpy).
 * Freestanding C99, MSVC-safe: no VLAs, declarations at the top of blocks. */
#include "inetclient.h"

/* ------------------------------------------------------------------ small helpers */
static void put32(uint8_t *b, unsigned i, uint32_t v)
{
    const uint8_t *p = (const uint8_t *)&v;
    unsigned k;
    for (k = 0; k < 4u; k++) b[4u * i + k] = p[k];
}
static uint32_t get32(const uint8_t *b, unsigned i)
{
    uint32_t v = 0;
    uint8_t *p = (uint8_t *)&v;
    unsigned k;
    for (k = 0; k < 4u; k++) p[k] = b[4u * i + k];
    return v;
}
static void zero_bytes(void *dst, size_t n)
{
    volatile uint8_t *p = (volatile uint8_t *)dst;
    size_t i;
    for (i = 0; i < n; i++) p[i] = 0;
}

/* ------------------------------------------------------------------ messages */
uint32_t inet_encode_iface_req(uint8_t *out12, uint32_t cookie, int32_t index)
{
    put32(out12, 0, (uint32_t)INET_PRIM_IFACE_GET);
    put32(out12, 1, cookie);
    put32(out12, 2, (uint32_t)index);
    return (uint32_t)INET_IFACE_REQ_LEN;
}

uint32_t inet_encode_lookup_req(uint8_t *out, uint32_t cap, uint32_t cookie, const char *name, uint32_t namelen)
{
    uint32_t i;
    if (out == NULL || name == NULL || namelen < 1u || namelen > (uint32_t)INET_NAME_MAX) return 0;
    if (cap < (uint32_t)INET_LOOKUP_REQ_HDR + namelen) return 0;
    put32(out, 0, (uint32_t)INET_PRIM_A_LOOKUP);
    put32(out, 1, cookie);
    put32(out, 2, namelen);
    for (i = 0; i < namelen; i++) out[INET_LOOKUP_REQ_HDR + i] = (uint8_t)name[i];
    return (uint32_t)INET_LOOKUP_REQ_HDR + namelen;
}

/* common first check: too short to carry prim+cookie, other primitive or other cookie = STALE (not an answer to this request) */
static int is_ours(const uint8_t *msg, uint32_t len, uint32_t prim, uint32_t cookie)
{
    if (msg == NULL || len < 8u) return 0;
    return get32(msg, 0) == prim && get32(msg, 1) == cookie;
}

int inet_decode_iface_ans(const uint8_t *msg, uint32_t len, uint32_t cookie, inet_iface_ans *out)
{
    uint32_t status, flags, mtu, ip;
    unsigned k;
    if (out == NULL || !is_ours(msg, len, (uint32_t)INET_PRIM_IFACE_GET, cookie)) return INET_DEC_STALE;
    if (len != (uint32_t)INET_IFACE_ANS_LEN) return INET_DEC_BAD;
    status = get32(msg, 2);
    if (status > (uint32_t)INET_ST_MAX) return INET_DEC_BAD;
    zero_bytes(out, sizeof *out);
    out->status = status;
    if (status != (uint32_t)INET_ST_OK) return INET_DEC_OK;            /* the other words are ignored when the status is an error */
    ip = get32(msg, 3);
    flags = get32(msg, 8);
    mtu = get32(msg, 7);
    if ((flags & ~1u) != 0u || ip == 0u || mtu == 0u || mtu > 0xFFFFu) { out->status = 0; return INET_DEC_BAD; }
    if (msg[42] != 0u || msg[43] != 0u) return INET_DEC_BAD;    /* mac_lo = 2 MAC bytes + 2 zero bytes */
    out->ip = ip;
    out->mask = get32(msg, 4);
    out->gateway = get32(msg, 5);
    out->dns = get32(msg, 6);
    out->mtu = mtu;
    out->flags = flags;
    for (k = 0; k < 4u; k++) out->mac[k] = msg[36u + k];
    out->mac[4] = msg[40];
    out->mac[5] = msg[41];
    return INET_DEC_OK;
}

int inet_decode_lookup_ans(const uint8_t *msg, uint32_t len, uint32_t cookie, inet_lookup_ans *out)
{
    uint32_t status, n, i;
    if (out == NULL || !is_ours(msg, len, (uint32_t)INET_PRIM_A_LOOKUP, cookie)) return INET_DEC_STALE;
    if (len != (uint32_t)INET_LOOKUP_ANS_LEN) return INET_DEC_BAD;
    status = get32(msg, 2);
    n = get32(msg, 3);
    if (status > (uint32_t)INET_ST_MAX || n > (uint32_t)INET_MAX_ANSWER_ADDRS) return INET_DEC_BAD;
    if (status == (uint32_t)INET_ST_OK) {
        if (n < 1u) return INET_DEC_BAD;                                /* "ok" without an address is malformed */
        for (i = 0; i < n; i++)
            if (get32(msg, 4u + i) == 0u) return INET_DEC_BAD;          /* 0.0.0.0 is not an answer */
    }
    zero_bytes(out, sizeof *out);
    out->status = status;
    if (status == (uint32_t)INET_ST_OK) {
        out->n = n;
        for (i = 0; i < n; i++) out->addr[i] = get32(msg, 4u + i);
    }
    return INET_DEC_OK;
}

int32_t inet_status_to_os(uint32_t status)
{
    if (status == INET_ST_OK) return kInetNoErr;
    if (status == INET_ST_NOSERVER) return kEHOSTUNREACHErr;
    if (status == INET_ST_NETDOWN) return kENETDOWNErr;
    if (status == INET_ST_FAILED) return kENOENTErr;
    if (status == INET_ST_NOMEM) return kOTOutOfMemoryErr;
    if (status == INET_ST_BADNAME) return kOTBadNameErr;
    if (status == INET_ST_BUSY) return kEINPROGRESSErr;
    if (status == INET_ST_NOTSUPPORTED) return kOTNotSupportedErr;
    return kOTProtocolErr;     /* if-chain, not a switch: no constant table in the PEF (elf2pef lays out no .rodata.cst) */
}

/* ------------------------------------------------------------------ conversions */
int inet_parse_dotted(const char *s, uint32_t *out)
{
    uint32_t acc = 0;
    int f;
    const char *p = s;
    if (s == NULL || out == NULL) return 0;
    for (f = 0; f < 4; f++) {
        unsigned digits = 0, v = 0;
        while (*p >= '0' && *p <= '9') {
            if (digits == 3u) return 0;
            v = v * 10u + (unsigned)(*p - '0');
            digits++;
            p++;
        }
        if (digits == 0u || v > 255u) return 0;
        acc = (acc << 8) | v;
        if (f < 3) {
            if (*p != '.') return 0;
            p++;
        }
    }
    if (*p != '\0') return 0;
    *out = acc;
    return 1;
}

void inet_format_dotted(uint32_t host, char *out16)
{
    unsigned i, pos = 0;
    for (i = 0; i < 4u; i++) {
        unsigned v = (unsigned)((host >> (24u - 8u * i)) & 0xFFu);
        if (v >= 100u) out16[pos++] = (char)('0' + v / 100u);
        if (v >= 10u) out16[pos++] = (char)('0' + (v / 10u) % 10u);
        out16[pos++] = (char)('0' + v % 10u);
        if (i < 3u) out16[pos++] = '.';
    }
    out16[pos] = '\0';
}

int32_t inet_string_to_host(const char *str, uint32_t *host)
{
    uint32_t v = 0;
    if (host == NULL) return kOTBadAddressErr;
    if (!inet_parse_dotted(str, &v)) { *host = 0; return kOTBadNameErr; }
    *host = v;
    return kInetNoErr;
}

int inet_name_ok(const char *name, uint32_t *len)
{
    uint32_t i;
    if (name == NULL) return 0;
    for (i = 0; i <= (uint32_t)INET_NAME_MAX; i++) {
        unsigned char c = (unsigned char)name[i];
        if (c == 0u) {
            if (i == 0u) return 0;
            if (len != NULL) *len = i;
            return 1;
        }
        if (c < 0x21u || c > 0x7Eu) return 0;
    }
    return 0;                                                           /* 256 bytes without a NUL: too long */
}

/* ------------------------------------------------------------------ the flow */
static uint32_t g_cookie = 0x1A2B0000u;
void inet_cookie_seed(uint32_t seed) { g_cookie = seed; }
uint32_t inet_cookie_next(void) { g_cookie += 1u; if (g_cookie == 0u) g_cookie = 1u; return g_cookie; }

/* wait for the answer with this cookie.  kind 0 = IFACE_GET (ia), 1 = lookup (la).  Returns 0 with the answer filled, else an OSStatus. */
static int32_t wait_answer(const inet_transport *t, void *h, uint32_t cookie, int kind, uint32_t max_ticks, inet_iface_ans *ia, inet_lookup_ans *la)
{
    uint8_t buf[INET_RX_CAP];
    uint32_t t0 = t->ticks(), polls = 0;
    for (;;) {
        uint32_t len = 0;
        int32_t r;
        if ((uint32_t)(t->ticks() - t0) >= max_ticks || ++polls > (uint32_t)INET_MAX_POLLS) return kETIMEDOUTErr;
        r = t->get(t->ctx, h, buf, (uint32_t)sizeof buf, &len);
        if (r < 0) return r;
        if (r == 0) {
            int d;
            d = (kind == 0) ? inet_decode_iface_ans(buf, len, cookie, ia) : inet_decode_lookup_ans(buf, len, cookie, la);
            if (d == INET_DEC_OK) return 0;
            if (d == INET_DEC_BAD) return kOTProtocolErr;
            continue;                                                          /* STALE: an old answer, ignored */
        }
        t->pause();
    }
}

int32_t inet_get_interface_info(const inet_transport *t, InetInterfaceInfo *info, int32_t index)
{
    void *h = NULL;
    uint8_t req[INET_IFACE_REQ_LEN];
    inet_iface_ans ans;
    uint32_t cookie, n;
    int32_t e;
    zero_bytes(&ans, sizeof ans);
    if (t == NULL || info == NULL) return kOTBadAddressErr;
    zero_bytes(info, sizeof *info);
    if (t->sync_ok == NULL || !t->sync_ok()) return kOTBadSyncErr;
    if (index != 0 && index != INET_DEFAULT_INTERFACE) return kOTNoAddressErr;
    if (t->open(t->ctx, &h) != 0 || h == NULL) return kOTNoAddressErr;       /* no dnr module = no TCP/IP */
    cookie = inet_cookie_next();
    n = inet_encode_iface_req(req, cookie, index);
    e = t->put(t->ctx, h, req, n);
    if (e == 0) e = wait_answer(t, h, cookie, 0, (uint32_t)INET_IFACE_MAX_TICKS, &ans, NULL);
    t->close(t->ctx, h);
    if (e != 0) return e;
    if (ans.status == (uint32_t)INET_ST_NOTSUPPORTED) return kOTNotSupportedErr;
    if (ans.status != (uint32_t)INET_ST_OK) return ans.status == (uint32_t)INET_ST_NETDOWN ? kOTNoAddressErr : kOTProtocolErr;
    if ((ans.flags & 1u) == 0u) return kOTNoAddressErr;                         /* interface not up */
    info->fAddress = ans.ip;
    info->fNetmask = ans.mask;
    info->fBroadcastAddr = ans.ip | ~ans.mask;
    info->fDefaultGatewayAddr = ans.gateway;
    info->fDNSAddr = ans.dns;
    info->fVersion = (uint16_t)INET_IFACE_VERSION;
    info->fHWAddrLen = 6;
    {
        unsigned k;
        for (k = 0; k < 6u; k++) info->fReserved[k] = ans.mac[k];
    }
#if INET_PTR32_IS_PTR
    info->fHWAddr = info->fReserved;
#endif
    info->fIfMTU = ans.mtu;
    return kInetNoErr;                                                          /* fDomainName stays "": the stack keeps none (design 3, UNKNOWN source) */
}

int32_t inet_open_services(const inet_transport *t, int cfg_kind, uint32_t oflag, void **ref)
{
    void *h = NULL;
    int32_t e;
    if (ref == NULL) return kOTBadAddressErr;
    *ref = NULL;
    if (t == NULL) return kOTBadAddressErr;
    if (cfg_kind != INET_CFG_DEFAULT && cfg_kind != INET_CFG_DNR) return kOTNotSupportedErr;
    if ((oflag & (uint32_t)INET_O_ASYNC) != 0u) return kOTNotSupportedErr;      /* I6: no asynchronous mode, no notifiers */
    if (t->sync_ok == NULL || !t->sync_ok()) return kOTBadSyncErr;
    e = t->open(t->ctx, &h);
    if (e != 0) return e < 0 ? e : kOTNoAddressErr;
    if (h == NULL) return kOTNoAddressErr;
    *ref = h;
    return kInetNoErr;
}

int32_t inet_string_to_address(const inet_transport *t, void *ref, const char *name, InetHostInfo *info)
{
    uint32_t len = 0, lit = 0, cookie, n, i;
    uint8_t req[INET_REQ_CAP];
    inet_lookup_ans ans;
    int32_t e;
    if (ref == NULL) return kOTBadReferenceErr;
    zero_bytes(&ans, sizeof ans);
    if (info == NULL || t == NULL) return kOTBadAddressErr;
    if (!inet_name_ok(name, &len)) return kOTBadNameErr;
    zero_bytes(info, sizeof *info);
    for (i = 0; i < len; i++) info->name[i] = name[i];
    if (inet_parse_dotted(name, &lit)) {                                       /* a literal never touches the network (design 10.14) */
        info->addrs[0] = lit;
        return kInetNoErr;
    }
    if (t->sync_ok == NULL || !t->sync_ok()) { zero_bytes(info, sizeof *info); return kOTBadSyncErr; }
    cookie = inet_cookie_next();
    n = inet_encode_lookup_req(req, (uint32_t)sizeof req, cookie, name, len);
    if (n == 0u) { zero_bytes(info, sizeof *info); return kOTBadNameErr; }
    e = t->put(t->ctx, ref, req, n);
    if (e == 0) e = wait_answer(t, ref, cookie, 1, (uint32_t)INET_LOOKUP_MAX_TICKS, NULL, &ans);
    if (e != 0) { zero_bytes(info, sizeof *info); return e; }
    if (ans.status != (uint32_t)INET_ST_OK) { zero_bytes(info, sizeof *info); return inet_status_to_os(ans.status); }
    for (i = 0; i < ans.n; i++) info->addrs[i] = ans.addr[i];
    return kInetNoErr;
}

int32_t inet_unsupported(void) { return kOTNotSupportedErr; }

/* ------------------------------------------------------------------ the private calls (dnrcalls.h) */
static void copy_bytes(void *dst, const void *src, size_t n) { volatile uint8_t *d = (volatile uint8_t *)dst; const uint8_t *s = (const uint8_t *)src; size_t i; for (i = 0; i < n; i++) d[i] = s[i]; }
enum { PK_SIMPLE = 0, PK_STATUS, PK_DISK, PK_SEEDGET, PK_SEEDPUT };
typedef struct priv_ans { DnrcStatus st; uint32_t status, credited; uint8_t seed[32]; } priv_ans;
static int32_t priv_wait(const inet_transport *t, void *h, uint32_t cookie, uint32_t prim, int kind, priv_ans *a)
{
    uint8_t buf[DNRC_RX_CAP];
    uint32_t t0 = t->ticks(), polls = 0;
    for (;;) {
        uint32_t len = 0;
        int32_t r;
        if ((uint32_t)(t->ticks() - t0) >= (uint32_t)INET_IFACE_MAX_TICKS || ++polls > (uint32_t)INET_MAX_POLLS) return kETIMEDOUTErr;
        r = t->get(t->ctx, h, buf, (uint32_t)sizeof buf, &len);
        if (r < 0) return r;
        if (r == 0) {
            int d;
            if (kind == PK_STATUS) { d = dnrc_dec_status(buf, len, cookie, &a->st); a->status = a->st.status; }
            else if (kind == PK_DISK) d = dnrc_dec_disk(buf, len, cookie, &a->status, &a->credited);
            else if (kind == PK_SEEDGET) d = dnrc_dec_seed_get(buf, len, cookie, &a->status, a->seed);
            else if (kind == PK_SEEDPUT) d = dnrc_dec_seed_put(buf, len, cookie, &a->status, &a->credited);
            else d = dnrc_dec_simple(buf, len, prim, cookie, &a->status);
            if (d == DNRC_DEC_OK) return 0;
            if (d == DNRC_DEC_BAD) return kOTProtocolErr;
            continue;                                                          /* STALE: an old answer, ignored */
        }
        t->pause();
    }
}
static int32_t priv_call(const inet_transport *t, void *h, const uint8_t *req, uint32_t n, uint32_t cookie, uint32_t prim, int kind, priv_ans *a)
{
    int32_t e;
    zero_bytes(a, sizeof *a);
    if (t == NULL || h == NULL || n == 0u) return kOTBadAddressErr;
    if (t->sync_ok == NULL || !t->sync_ok()) return kOTBadSyncErr;
    e = t->put(t->ctx, h, req, n);
    if (e != 0) return e;
    return priv_wait(t, h, cookie, prim, kind, a);
}
int32_t inet_priv_open(const inet_transport *t, void **h)
{
    if (t == NULL || h == NULL) return kOTBadAddressErr;
    *h = NULL;
    if (t->sync_ok == NULL || !t->sync_ok()) return kOTBadSyncErr;
    if (t->open(t->ctx, h) != 0 || *h == NULL) { *h = NULL; return kOTNoAddressErr; }
    return 0;
}
void inet_priv_close(const inet_transport *t, void *h) { if (t != NULL && h != NULL) t->close(t->ctx, h); }
int32_t inet_priv_set_addr(const inet_transport *t, void *h, uint32_t mode, uint32_t ip, uint32_t mask, uint32_t gw, uint32_t d0, uint32_t d1, uint32_t *status)
{
    uint8_t req[DNRC_SET_ADDR_REQ];
    priv_ans a;
    uint32_t c = inet_cookie_next(), n = dnrc_enc_set_addr(req, c, mode, ip, mask, gw, d0, d1);
    int32_t e = priv_call(t, h, req, n, c, DNRC_SET_ADDR, PK_SIMPLE, &a);
    if (status != NULL) *status = a.status;
    return e;
}
int32_t inet_priv_iface_down(const inet_transport *t, void *h, uint32_t release, uint32_t *status)
{
    uint8_t req[DNRC_DOWN_REQ];
    priv_ans a;
    uint32_t c = inet_cookie_next(), n = dnrc_enc_word(req, DNRC_IFACE_DOWN, c, release);
    int32_t e = priv_call(t, h, req, n, c, DNRC_IFACE_DOWN, PK_SIMPLE, &a);
    if (status != NULL) *status = a.status;
    return e;
}
int32_t inet_priv_status(const inet_transport *t, void *h, DnrcStatus *out)
{
    uint8_t req[DNRC_STATUS_REQ];
    priv_ans a;
    uint32_t c = inet_cookie_next(), n = dnrc_enc_word(req, DNRC_STATUS_GET, c, 0u);
    int32_t e;
    if (out == NULL) return kOTBadAddressErr;
    e = priv_call(t, h, req, n, c, DNRC_STATUS_GET, PK_STATUS, &a);
    copy_bytes(out, &a.st, sizeof *out);
    out->status = a.status;
    return e;
}
/* The status request in two halves, so that a caller with a window never waits for the module: start sends the request (its cookie is returned),
 * poll looks ONCE (a few stale answers are skipped): 0 = the answer is in *out, 1 = not yet, negative = an error. An answer to an abandoned request is stale
 * (its cookie differs) and is dropped by a later poll. */
int32_t inet_priv_status_start(const inet_transport *t, void *h, uint32_t *cookie)
{
    uint8_t req[DNRC_STATUS_REQ];
    uint32_t c, n;
    if (t == NULL || h == NULL || cookie == NULL) return kOTBadAddressErr;
    if (t->sync_ok == NULL || !t->sync_ok()) return kOTBadSyncErr;
    c = inet_cookie_next();
    n = dnrc_enc_word(req, DNRC_STATUS_GET, c, 0u);
    *cookie = c;
    return t->put(t->ctx, h, req, n);
}
int32_t inet_priv_status_poll(const inet_transport *t, void *h, uint32_t cookie, DnrcStatus *out)
{
    uint8_t buf[DNRC_RX_CAP];
    uint32_t polls;
    if (t == NULL || h == NULL || out == NULL) return kOTBadAddressErr;
    for (polls = 0; polls < 8u; polls++) {
        uint32_t len = 0;
        int32_t r = t->get(t->ctx, h, buf, (uint32_t)sizeof buf, &len);
        if (r < 0) return r;
        if (r != 0) return 1;
        {
            DnrcStatus st;
            int d = dnrc_dec_status(buf, len, cookie, &st);
            if (d == DNRC_DEC_OK) { copy_bytes(out, &st, sizeof *out); return 0; }
            if (d == DNRC_DEC_BAD) return kOTProtocolErr;
        }
    }
    return 1;
}
/* ENTROPY_TIMES: one message, no answer, never waits. n = 1..8 pairs of time words. */
int32_t inet_priv_entropy(const inet_transport *t, void *h, uint32_t n, const uint32_t *hi, const uint32_t *lo)
{
    uint8_t req[DNRC_ENT_HDR + DNRC_ENT_PER * DNRC_ENT_MAX];
    uint32_t len;
    if (t == NULL || h == NULL || hi == NULL || lo == NULL || n < 1u || n > (uint32_t)DNRC_ENT_MAX) return kOTBadAddressErr;
    if (t->sync_ok == NULL || !t->sync_ok()) return kOTBadSyncErr;
    len = dnrc_enc_entropy(req, n, hi, lo);
    return t->put(t->ctx, h, req, len);
}
int32_t inet_priv_holder_state(const inet_transport *t, void *h, uint32_t state, uint32_t error, uint32_t *status)
{
    uint8_t req[DNRC_HOLDER_REQ];
    priv_ans a;
    uint32_t c = inet_cookie_next(), n = dnrc_enc_holder(req, c, state, error);
    int32_t e = priv_call(t, h, req, n, c, DNRC_HOLDER_STATE, PK_SIMPLE, &a);
    if (status != NULL) *status = a.status;
    return e;
}
/* HOLDER_BEAT: one-way, no answer, never calls Delay(1) or OTGetMessage; safe from a preemptive kernel task */
int32_t inet_priv_holder_beat(const inet_transport *t, void *h)
{
    uint8_t req[DNRC_BEAT_REQ];
    uint32_t len;
    if (t == NULL || h == NULL || t->put == NULL) return kOTBadAddressErr;
    len = dnrc_enc_holder_beat(req);
    return t->put(t->ctx, h, req, len);
}
int32_t inet_priv_disk_times(const inet_transport *t, void *h, uint32_t n, const uint32_t *t_hi, const uint32_t *t_lo, const uint32_t *blocks, uint32_t *status, uint32_t *credited)
{
    uint8_t req[DNRC_REQ_CAP];
    priv_ans a;
    uint32_t c = inet_cookie_next(), len = dnrc_enc_disk(req, c, n, t_hi, t_lo, blocks);
    int32_t e;
    if (len == 0u) return kOTBadAddressErr;
    e = priv_call(t, h, req, len, c, DNRC_DISK_TIMES, PK_DISK, &a);
    if (status != NULL) *status = a.status;
    if (credited != NULL) *credited = a.credited;
    return e;
}
/* SEED_GET / SEED_PUT (round 35f): the seed file of the TCP/IP Holder.  The 32 bytes are copied to the caller (zeros unless the answer was OK) and wiped from the local answer. */
int32_t inet_priv_seed_get(const inet_transport *t, void *h, uint8_t *seed, uint32_t *status)
{
    uint8_t req[DNRC_SEED_GET_REQ];
    priv_ans a;
    uint32_t c = inet_cookie_next(), n = dnrc_enc_seed_get(req, c), k;
    int32_t e;
    if (seed == NULL) return kOTBadAddressErr;
    e = priv_call(t, h, req, n, c, DNRC_SEED_GET, PK_SEEDGET, &a);
    if (status != NULL) *status = a.status;
    for (k = 0; k < (uint32_t)DNRC_SEED_LEN; k++) seed[k] = (e == 0 && a.status == 0u) ? a.seed[k] : 0u;
    zero_bytes(&a, sizeof a);
    return e;
}
int32_t inet_priv_seed_put(const inet_transport *t, void *h, const uint8_t *seed, uint32_t rewritten, uint32_t time_ok, uint32_t *status, uint32_t *credited)
{
    uint8_t req[DNRC_SEED_PUT_REQ];
    priv_ans a;
    uint32_t c = inet_cookie_next(), n;
    int32_t e;
    if (seed == NULL) return kOTBadAddressErr;
    n = dnrc_enc_seed_put(req, c, rewritten, time_ok, seed);
    e = priv_call(t, h, req, n, c, DNRC_SEED_PUT, PK_SEEDPUT, &a);
    if (status != NULL) *status = a.status;
    if (credited != NULL) *credited = a.credited;
    zero_bytes(req, sizeof req);
    return e;
}
