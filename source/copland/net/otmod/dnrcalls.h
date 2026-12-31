/* dnrcalls.h -- the ONE definition of the five private calls on the `dnr` stream that the TCP/IP panel and its holder program use (network plan step 3).
 * Included by the module (otmod.h, which gives the same numbers its OTM_ names), by the client library (inetclient.h) and by the host tests; nothing is written twice.
 * Freestanding C99 (no libc), MSVC-safe.  Words are int32 in NATIVE byte order (like the other dnr messages); an answer other than NOTSUPPORTED always has its full size;
 * a known primitive with another length is answered with 12 bytes [prim, cookie, NOTSUPPORTED].  Status numbers are the OTM_DNS_x of otmod.h (0 ok .. 7 not supported) plus
 * BADARG 8 and BADSTATE 9.  Design decision, 2026-12-25; texts shown to the user are proposals.
 *   SET_ADDR  0x4F22  request 32 B [prim, cookie, mode, ip, mask, gateway, dns0, dns1]            answer 12 B [prim, cookie, status]
 *   IFACE_DOWN 0x4F23 request 12 B [prim, cookie, release]                                         answer 12 B
 *   0x4F24 was a connection-log call, removed 2026-12-25 by owner decision: the product keeps no log. The number stays unused.
 *   STATUS_GET 0x4F25 request 12 B [prim, cookie, 0]         answer 68 B [prim, cookie, status, on, flags, dhcp_state, lease_s, ip, mask, gateway, dns0, dns1, mtu, mac_hi, mac_lo, holder_state, holder_error]
 *   HOLDER_STATE 0x4F27 request 20 B [prim, cookie, state (0 none,1 starting,2 running,3 sleeping,4 failed), error, 0]   answer 12 B: the holder program says what it is doing; the panel reads it in STATUS_GET
 *   ENTROPY_TIMES 0x4F28 request 12+8n B [prim, cookie 0, n (1..8), n x (time_hi, time_lo)]   NO ANSWER (never waits, sent by the TCP/IP Holder for the input events its queue took; time words only, mixed in, never reset the pool)
 *   DISK_TIMES 0x4F26 request 12+12n B [prim, cookie, n (1..24), n x (ns_hi, ns_lo, blocks)]       answer 16 B [prim, cookie, status, disk bits credited so far]
 *   SEED_GET 0x4F29   request 12 B [prim, cookie, 0]                                                answer 44 B [prim, cookie, status, 32 bytes = net_port_seed_export]   (round 35f: the TCP/IP Holder keeps the seed file; ONLY the live holder may ask, else BADSTATE)
 *   SEED_PUT 0x4F2A   request 48 B [prim, cookie, rewritten, time_ok, 32 bytes of the OLD file]       answer 16 B [prim, cookie, status, bits credited]   (credit ONCE PER POOL = per boot, decided by the pool's own state, round 36: every later PUT, and a seed this pool exported itself, is mixed in and earns 0; only the live holder; the bytes are NEVER echoed or logged)
 *   HOLDER_BEAT 0x4F2B request 12 B [prim, cookie 0, 0]   NO ANSWER (sent by the TCP/IP Holder's preemptive heartbeat task every ~1 s while RUNNING; refreshes the heartbeat timer without blocking or calling Delay(1))
 * Meaning of each call: otmod.h. */
#ifndef DNRCALLS_H
#define DNRCALLS_H

#include <stddef.h>
#include <stdint.h>

enum {
    DNRC_SET_ADDR = 0x4F22, DNRC_IFACE_DOWN = 0x4F23, DNRC_STATUS_GET = 0x4F25, DNRC_DISK_TIMES = 0x4F26, DNRC_HOLDER_STATE = 0x4F27, DNRC_ENTROPY_TIMES = 0x4F28, DNRC_SEED_GET = 0x4F29, DNRC_SEED_PUT = 0x4F2A, DNRC_HOLDER_BEAT = 0x4F2B,
    DNRC_BEAT_REQ = 12,
    DNRC_SEED_GET_REQ = 12, DNRC_SEED_GET_ANS = 44, DNRC_SEED_PUT_REQ = 48, DNRC_SEED_PUT_ANS = 16, DNRC_SEED_LEN = 32, DNRC_ENT_HDR = 12, DNRC_ENT_PER = 8, DNRC_ENT_MAX = 8,
    DNRC_SET_ADDR_REQ = 32, DNRC_DOWN_REQ = 12, DNRC_STATUS_REQ = 12, DNRC_DISK_HDR = 12, DNRC_DISK_PER = 12, DNRC_DISK_MAX = 24,
    DNRC_SET_ADDR_ANS = 12, DNRC_DOWN_ANS = 12, DNRC_STATUS_ANS = 68, DNRC_HOLDER_REQ = 20, DNRC_HOLDER_ANS = 12, DNRC_DISK_ANS = 16, DNRC_NOTSUPP_ANS = 12,
    DNRC_ST_OK = 0, DNRC_ST_NETDOWN = 2, DNRC_ST_NOMEM = 4, DNRC_ST_BUSY = 6, DNRC_ST_NOTSUPPORTED = 7, DNRC_ST_BADARG = 8, DNRC_ST_BADSTATE = 9, DNRC_ST_NOTSENT = 10,
    DNRC_HS_NONE = 0, DNRC_HS_STARTING = 1, DNRC_HS_RUNNING = 2, DNRC_HS_SLEEPING = 3, DNRC_HS_FAILED = 4,
    DNRC_HE_CLOSING = 0x4F31,       /* HOLDER_STATE with this error (state word 0): 'I am about to close the control stream on purpose' (quit, sleep, failed start); nothing else changes */
    DNRC_HE_ACK_GONE = 0x4F32,      /* HOLDER_STATE with this error (state word 0): 'I have read the helper-gone record'; clears the module's sticky record, nothing else changes */
    DNRC_HE_HELPER_GONE = 0x4F30,   /* holder_error with holder_state 0: TCP/IP was switched off by the module because the holder program stopped (the next holder acknowledges it with ACK_GONE; nothing is written to a file) */
    DNRC_REQ_CAP = 12 + 12 * 24, DNRC_RX_CAP = 80
};
enum { DNRC_DEC_OK = 0, DNRC_DEC_STALE = 1, DNRC_DEC_BAD = 2 };

typedef struct DnrcStatus {
    uint32_t status, on, flags, dhcp_state, lease_s, ip, mask, gateway, dns0, dns1, mtu;
    uint32_t holder_state, holder_error;    /* as last reported by the holder program (HOLDER_STATE); display only, any program can send it */
    uint8_t  mac[6];
} DnrcStatus;

static inline void dnrc_put(uint8_t *b, unsigned i, uint32_t v) { const uint8_t *p = (const uint8_t *)&v; unsigned k; for (k = 0; k < 4u; k++) b[4u * i + k] = p[k]; }
static inline uint32_t dnrc_get(const uint8_t *b, unsigned i) { uint32_t v = 0; uint8_t *p = (uint8_t *)&v; unsigned k; for (k = 0; k < 4u; k++) p[k] = b[4u * i + k]; return v; }

/* ---- requests: each returns the length ---- */
static inline uint32_t dnrc_enc_set_addr(uint8_t *out, uint32_t cookie, uint32_t mode, uint32_t ip, uint32_t mask, uint32_t gw, uint32_t d0, uint32_t d1)
{
    dnrc_put(out, 0, DNRC_SET_ADDR); dnrc_put(out, 1, cookie); dnrc_put(out, 2, mode); dnrc_put(out, 3, ip); dnrc_put(out, 4, mask); dnrc_put(out, 5, gw); dnrc_put(out, 6, d0); dnrc_put(out, 7, d1);
    return DNRC_SET_ADDR_REQ;
}
static inline uint32_t dnrc_enc_word(uint8_t *out, uint32_t prim, uint32_t cookie, uint32_t arg) { dnrc_put(out, 0, prim); dnrc_put(out, 1, cookie); dnrc_put(out, 2, arg); return 12u; }
/* t_hi/t_lo: UpTime in nanoseconds; returns 0 when n is not 1..24 */
static inline uint32_t dnrc_enc_disk(uint8_t *out, uint32_t cookie, uint32_t n, const uint32_t *t_hi, const uint32_t *t_lo, const uint32_t *blocks)
{
    uint32_t i;
    if (n < 1u || n > (uint32_t)DNRC_DISK_MAX) return 0;
    dnrc_put(out, 0, DNRC_DISK_TIMES); dnrc_put(out, 1, cookie); dnrc_put(out, 2, n);
    for (i = 0; i < n; i++) { dnrc_put(out, 3u + 3u * i, t_hi[i]); dnrc_put(out, 4u + 3u * i, t_lo[i]); dnrc_put(out, 5u + 3u * i, blocks[i]); }
    return (uint32_t)DNRC_DISK_HDR + (uint32_t)DNRC_DISK_PER * n;
}

static inline uint32_t dnrc_enc_seed_get(uint8_t *out, uint32_t cookie) { dnrc_put(out, 0, DNRC_SEED_GET); dnrc_put(out, 1, cookie); dnrc_put(out, 2, 0u); return DNRC_SEED_GET_REQ; }
static inline uint32_t dnrc_enc_seed_put(uint8_t *out, uint32_t cookie, uint32_t rewritten, uint32_t time_ok, const uint8_t *seed)
{
    uint32_t k;
    dnrc_put(out, 0, DNRC_SEED_PUT); dnrc_put(out, 1, cookie); dnrc_put(out, 2, rewritten); dnrc_put(out, 3, time_ok);
    for (k = 0; k < (uint32_t)DNRC_SEED_LEN; k++) out[16u + k] = seed[k];
    return DNRC_SEED_PUT_REQ;
}

/* ---- answers.  Verdict: STALE = too short, other primitive or other cookie; BAD = ours but malformed (length, status > 9); OK. A NOTSUPPORTED answer is 12 bytes. ---- */
static inline int dnrc_dec_head(const uint8_t *msg, uint32_t len, uint32_t prim, uint32_t cookie, uint32_t full_len, uint32_t *status)
{
    if (msg == NULL || len < 8u || dnrc_get(msg, 0) != prim || dnrc_get(msg, 1) != cookie) return DNRC_DEC_STALE;
    if (len < 12u) return DNRC_DEC_BAD;
    *status = dnrc_get(msg, 2);
    if (*status > (uint32_t)DNRC_ST_NOTSENT) return DNRC_DEC_BAD;
    if (*status == (uint32_t)DNRC_ST_NOTSUPPORTED) return len == (uint32_t)DNRC_NOTSUPP_ANS ? DNRC_DEC_OK : DNRC_DEC_BAD;
    return len == full_len ? DNRC_DEC_OK : DNRC_DEC_BAD;
}
static inline int dnrc_dec_status(const uint8_t *msg, uint32_t len, uint32_t cookie, DnrcStatus *o)
{
    uint32_t st = 0, k, w;
    int d = dnrc_dec_head(msg, len, DNRC_STATUS_GET, cookie, DNRC_STATUS_ANS, &st);
    if (d != DNRC_DEC_OK) return d;
    for (k = 0; k < sizeof *o; k++) ((uint8_t *)o)[k] = 0;
    o->status = st;
    if (st != 0u) return DNRC_DEC_OK;
    if (dnrc_get(msg, 3) > 1u || (dnrc_get(msg, 14) & 0xFFFFu) != 0u) return DNRC_DEC_BAD;           /* mac_lo: bits 15..0 are 0 */
    o->on = dnrc_get(msg, 3); o->flags = dnrc_get(msg, 4); o->dhcp_state = dnrc_get(msg, 5); o->lease_s = dnrc_get(msg, 6);
    o->holder_state = dnrc_get(msg, 15); o->holder_error = dnrc_get(msg, 16);
    if (o->holder_state > (uint32_t)DNRC_HS_FAILED) return DNRC_DEC_BAD;
    o->ip = dnrc_get(msg, 7); o->mask = dnrc_get(msg, 8); o->gateway = dnrc_get(msg, 9); o->dns0 = dnrc_get(msg, 10); o->dns1 = dnrc_get(msg, 11); o->mtu = dnrc_get(msg, 12);
    w = dnrc_get(msg, 13);                                                 /* the MAC as numbers, the same on every machine: mac0 in bits 31..24 of mac_hi, mac4 in bits 31..24 of mac_lo */
    o->mac[0] = (uint8_t)(w >> 24); o->mac[1] = (uint8_t)(w >> 16); o->mac[2] = (uint8_t)(w >> 8); o->mac[3] = (uint8_t)w;
    w = dnrc_get(msg, 14);
    o->mac[4] = (uint8_t)(w >> 24); o->mac[5] = (uint8_t)(w >> 16);
    return DNRC_DEC_OK;
}
static inline uint32_t dnrc_enc_holder(uint8_t *out, uint32_t cookie, uint32_t state, uint32_t error)
{ dnrc_put(out, 0, DNRC_HOLDER_STATE); dnrc_put(out, 1, cookie); dnrc_put(out, 2, state); dnrc_put(out, 3, error); dnrc_put(out, 4, 0); return DNRC_HOLDER_REQ; }
static inline uint32_t dnrc_enc_holder_beat(uint8_t *out)
{ dnrc_put(out, 0, DNRC_HOLDER_BEAT); dnrc_put(out, 1, 0u); dnrc_put(out, 2, 0u); return DNRC_BEAT_REQ; }
static inline uint32_t dnrc_enc_entropy(uint8_t *out, uint32_t n, const uint32_t *hi, const uint32_t *lo)
{
    uint32_t k;
    dnrc_put(out, 0, DNRC_ENTROPY_TIMES); dnrc_put(out, 1, 0u); dnrc_put(out, 2, n);
    for (k = 0; k < n; k++) { dnrc_put(out, 3u + 2u * k, hi[k]); dnrc_put(out, 4u + 2u * k, lo[k]); }
    return (uint32_t)DNRC_ENT_HDR + (uint32_t)DNRC_ENT_PER * n;
}
/* SET_ADDR, IFACE_DOWN: 12-byte answers; DISK_TIMES: 16 bytes, *credited = disk bits credited so far */
static inline int dnrc_dec_simple(const uint8_t *msg, uint32_t len, uint32_t prim, uint32_t cookie, uint32_t *status) { return dnrc_dec_head(msg, len, prim, cookie, DNRC_SET_ADDR_ANS, status); }
static inline int dnrc_dec_disk(const uint8_t *msg, uint32_t len, uint32_t cookie, uint32_t *status, uint32_t *credited)
{
    int d = dnrc_dec_head(msg, len, DNRC_DISK_TIMES, cookie, DNRC_DISK_ANS, status);
    *credited = (d == DNRC_DEC_OK && *status == 0u) ? dnrc_get(msg, 3) : 0u;
    return d;
}
static inline int dnrc_dec_seed_get(const uint8_t *msg, uint32_t len, uint32_t cookie, uint32_t *status, uint8_t *seed)
{
    uint32_t k;
    int d = dnrc_dec_head(msg, len, DNRC_SEED_GET, cookie, DNRC_SEED_GET_ANS, status);
    if (d == DNRC_DEC_OK && *status == 0u) for (k = 0; k < (uint32_t)DNRC_SEED_LEN; k++) seed[k] = msg[12u + k];
    return d;
}
static inline int dnrc_dec_seed_put(const uint8_t *msg, uint32_t len, uint32_t cookie, uint32_t *status, uint32_t *credited)
{
    int d = dnrc_dec_head(msg, len, DNRC_SEED_PUT, cookie, DNRC_SEED_PUT_ANS, status);
    *credited = (d == DNRC_DEC_OK && *status == 0u) ? dnrc_get(msg, 3) : 0u;
    return d;
}
#endif
