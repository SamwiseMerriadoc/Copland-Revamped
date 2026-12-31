/* Host tests of the client side of the private panel calls (inetclient.c inet_priv_*, byte layouts from dnrcalls.h, the file the module also includes). */
#include <stdio.h>
#include <string.h>
#include "inetclient.h"

static int passed, failed;
#define CHECK(c, what) do { if (c) passed++; else { failed++; printf("  FAIL %s  (%s:%d)\n", what, __FILE__, __LINE__); } } while (0)

typedef struct { uint8_t msg[8][96]; uint32_t len[8]; unsigned n, i; uint8_t req[DNRC_REQ_CAP]; uint32_t req_len; unsigned puts, opens, closes; int sync_ok, open_rc; uint32_t now; } fk;
static fk F;
static int marker;
static int32_t k_open(void *c, void **h) { (void)c; F.opens++; if (F.open_rc) return F.open_rc; *h = &marker; return 0; }
static int32_t k_put(void *c, void *h, const uint8_t *m, uint32_t n) { (void)c; (void)h; F.puts++; memcpy(F.req, m, n); F.req_len = n; return 0; }
static int32_t k_get(void *c, void *h, uint8_t *b, uint32_t cap, uint32_t *len) { (void)c; (void)h; if (F.i >= F.n) return 1; *len = F.len[F.i]; memcpy(b, F.msg[F.i], *len < cap ? *len : cap); F.i++; return 0; }
static void k_close(void *c, void *h) { (void)c; (void)h; F.closes++; }
static int k_sync(void) { return F.sync_ok; }
static void k_pause(void) { F.now += 1; }
static uint32_t k_ticks(void) { return F.now; }
static inet_transport T = { NULL, k_open, k_put, k_get, k_close, k_sync, k_pause, k_ticks };
static void reset(void) { memset(&F, 0, sizeof F); F.sync_ok = 1; inet_cookie_seed(100); }
static void enq(const uint8_t *m, uint32_t n) { memcpy(F.msg[F.n], m, n); F.len[F.n++] = n; }
static void ans12(uint32_t prim, uint32_t cookie, uint32_t st) { uint8_t m[12]; dnrc_put(m, 0, prim); dnrc_put(m, 1, cookie); dnrc_put(m, 2, st); enq(m, 12); }

int main(void)
{
    void *h = NULL;
    uint32_t st = 77, cr = 0;
    DnrcStatus ds;
    printf("== inet_priv tests\n");
    reset();
    CHECK(inet_priv_open(&T, &h) == 0 && h == &marker && F.opens == 1, "open");
    inet_priv_close(&T, h); CHECK(F.closes == 1, "close");
    reset(); F.sync_ok = 0;
    CHECK(inet_priv_open(&T, &h) == kOTBadSyncErr && h == NULL, "not at task level: kOTBadSyncErr");
    reset(); F.open_rc = -5;
    CHECK(inet_priv_open(&T, &h) == kOTNoAddressErr && h == NULL, "no dnr module: kOTNoAddressErr");
    /* SET_ADDR */
    reset(); h = &marker; ans12(DNRC_SET_ADDR, 101, 0);
    CHECK(inet_priv_set_addr(&T, h, 1, 0x0A000009u, 0xFFFFFF00u, 0x0A000001u, 0x0A000035u, 0, &st) == 0 && st == 0u, "set_addr: answered OK");
    CHECK(F.req_len == 32u && dnrc_get(F.req, 0) == DNRC_SET_ADDR && dnrc_get(F.req, 1) == 101u && dnrc_get(F.req, 2) == 1u && dnrc_get(F.req, 3) == 0x0A000009u && dnrc_get(F.req, 6) == 0x0A000035u && dnrc_get(F.req, 7) == 0u, "the request bytes");
    reset(); h = &marker; ans12(DNRC_SET_ADDR, 101, DNRC_ST_BADSTATE);
    CHECK(inet_priv_set_addr(&T, h, 0, 0, 0, 0, 0, 0, &st) == 0 && st == (uint32_t)DNRC_ST_BADSTATE, "set_addr: the module's BADSTATE is passed up, not an OSStatus");
    reset(); h = &marker; ans12(DNRC_SET_ADDR, 99, 0); ans12(DNRC_IFACE_DOWN, 101, 0); ans12(DNRC_SET_ADDR, 101, 0);
    CHECK(inet_priv_set_addr(&T, h, 0, 0, 0, 0, 0, 0, &st) == 0 && st == 0u && F.i == 3u, "an old cookie and another primitive are ignored (stale), the right answer is taken");
    reset(); h = &marker; { uint8_t m[16]; memset(m, 0, 16); dnrc_put(m, 0, DNRC_SET_ADDR); dnrc_put(m, 1, 101); enq(m, 16); }
    CHECK(inet_priv_set_addr(&T, h, 0, 0, 0, 0, 0, 0, &st) == kOTProtocolErr, "a 16-byte answer where 12 are due: kOTProtocolErr");
    reset(); h = &marker; ans12(DNRC_SET_ADDR, 101, 11);
    CHECK(inet_priv_set_addr(&T, h, 0, 0, 0, 0, 0, 0, &st) == kOTProtocolErr, "status 11: kOTProtocolErr");
    reset(); h = &marker;
    CHECK(inet_priv_set_addr(&T, h, 0, 0, 0, 0, 0, 0, &st) == kETIMEDOUTErr && F.now >= INET_IFACE_MAX_TICKS, "no answer: kETIMEDOUTErr after about 5 s");
    reset(); h = &marker; ans12(DNRC_SET_ADDR, 101, 7);
    CHECK(inet_priv_set_addr(&T, h, 0, 0, 0, 0, 0, 0, &st) == 0 && st == (uint32_t)DNRC_ST_NOTSUPPORTED, "the 12-byte NOTSUPPORTED answer is accepted");
    /* IFACE_DOWN */
    reset(); h = &marker; ans12(DNRC_IFACE_DOWN, 101, 0);
    CHECK(inet_priv_iface_down(&T, h, 1, &st) == 0 && F.req_len == 12u && dnrc_get(F.req, 0) == DNRC_IFACE_DOWN && dnrc_get(F.req, 2) == 1u, "iface_down request");
    reset(); h = &marker; ans12(DNRC_IFACE_DOWN, 101, DNRC_ST_NOTSENT);
    CHECK(inet_priv_iface_down(&T, h, 1, &st) == 0 && st == (uint32_t)DNRC_ST_NOTSENT, "iface_down: NOTSENT is passed up");
    /* STATUS */
    reset(); h = &marker;
    { uint8_t m[68]; memset(m, 0, 68); dnrc_put(m, 0, DNRC_STATUS_GET); dnrc_put(m, 1, 101); dnrc_put(m, 3, 1); dnrc_put(m, 4, 0x0B); dnrc_put(m, 5, 10); dnrc_put(m, 6, 3600); dnrc_put(m, 7, 0x0A000032u);
      dnrc_put(m, 8, 0xFFFFFF00u); dnrc_put(m, 9, 0x0A000001u); dnrc_put(m, 10, 0x0A000035u); dnrc_put(m, 12, 1500); dnrc_put(m, 13, 0x02000000u); dnrc_put(m, 14, 0x00530000u); dnrc_put(m, 15, 2); dnrc_put(m, 16, 0); enq(m, 68); }
    CHECK(inet_priv_status(&T, h, &ds) == 0 && ds.status == 0u && ds.on == 1u && ds.flags == 0x0Bu && ds.dhcp_state == 10u && ds.lease_s == 3600u && ds.ip == 0x0A000032u && ds.mtu == 1500u
          && ds.mac[0] == 0x02 && ds.mac[4] == 0x00 && ds.mac[5] == 0x53 && ds.holder_state == 2u && F.req_len == 12u, "status decoded field by field, with the holder's state");
    reset(); h = &marker;
    { uint8_t m[68]; memset(m, 0, 68); dnrc_put(m, 0, DNRC_STATUS_GET); dnrc_put(m, 1, 101); dnrc_put(m, 3, 2); enq(m, 68); }
    CHECK(inet_priv_status(&T, h, &ds) == kOTProtocolErr, "on = 2: kOTProtocolErr");
    reset(); h = &marker;
    { uint8_t m[68]; memset(m, 0, 68); dnrc_put(m, 0, DNRC_STATUS_GET); dnrc_put(m, 1, 101); dnrc_put(m, 14, 1); enq(m, 68); }
    CHECK(inet_priv_status(&T, h, &ds) == kOTProtocolErr, "mac_lo low bits set: kOTProtocolErr");
    /* ENTROPY_TIMES: one message, no answer, never waits */
    reset(); h = &marker;
    { uint32_t hi[3] = { 5, 5, 5 }, lo[3] = { 10, 20, 30 }, now0 = F.now;
      CHECK(inet_priv_entropy(&T, h, 3, hi, lo) == 0 && F.req_len == 12u + 8u * 3u && dnrc_get(F.req, 0) == DNRC_ENTROPY_TIMES && dnrc_get(F.req, 2) == 3u && dnrc_get(F.req, 3) == 5u && dnrc_get(F.req, 4) == 10u && dnrc_get(F.req, 8) == 30u && F.now == now0, "entropy: the request carries n pairs, no wait");
      CHECK(inet_priv_entropy(&T, h, 0, hi, lo) == kOTBadAddressErr && inet_priv_entropy(&T, h, 9, hi, lo) == kOTBadAddressErr && inet_priv_entropy(&T, NULL, 1, hi, lo) == kOTBadAddressErr, "n = 0, n = 9, no handle: kOTBadAddressErr, nothing sent"); }
    /* STATUS in two halves: a window never waits */
    reset(); h = &marker;
    { uint32_t ck = 0, now0; uint8_t m[68];
      CHECK(inet_priv_status_start(&T, h, &ck) == 0 && ck == 101u && F.req_len == 12u && dnrc_get(F.req, 0) == DNRC_STATUS_GET && dnrc_get(F.req, 1) == 101u, "status_start: sends the request, returns its cookie");
      now0 = F.now;
      CHECK(inet_priv_status_poll(&T, h, ck, &ds) == 1 && inet_priv_status_poll(&T, h, ck, &ds) == 1 && F.now == now0, "a module that never answers: poll says 'not yet' every time and never waits (no tick passes)");
      memset(m, 0, 68); dnrc_put(m, 0, DNRC_STATUS_GET); dnrc_put(m, 1, 99); dnrc_put(m, 3, 1); enq(m, 68);          /* an answer to an abandoned request */
      CHECK(inet_priv_status_poll(&T, h, ck, &ds) == 1, "an answer with another cookie is dropped: still 'not yet'");
      memset(m, 0, 68); dnrc_put(m, 0, DNRC_STATUS_GET); dnrc_put(m, 1, 101); dnrc_put(m, 3, 1); dnrc_put(m, 4, 0x0B); enq(m, 68);
      CHECK(inet_priv_status_poll(&T, h, ck, &ds) == 0 && ds.on == 1u && ds.flags == 0x0Bu, "the answer: decoded");
      memset(m, 0, 68); dnrc_put(m, 0, DNRC_STATUS_GET); dnrc_put(m, 1, 101); dnrc_put(m, 3, 2); enq(m, 68);
      CHECK(inet_priv_status_poll(&T, h, ck, &ds) == kOTProtocolErr, "a bad answer: kOTProtocolErr");
      CHECK(inet_priv_status_start(&T, NULL, &ck) == kOTBadAddressErr && inet_priv_status_poll(&T, h, ck, NULL) == kOTBadAddressErr, "no handle / no buffer: kOTBadAddressErr"); }
    reset(); h = &marker; ans12(DNRC_HOLDER_STATE, 101, 0);
    CHECK(inet_priv_holder_state(&T, h, 4, 3, &st) == 0 && st == 0u && F.req_len == 20u && dnrc_get(F.req, 0) == DNRC_HOLDER_STATE && dnrc_get(F.req, 2) == 4u && dnrc_get(F.req, 3) == 3u && dnrc_get(F.req, 4) == 0u, "holder_state request");
    /* DISK_TIMES */
    reset(); h = &marker;
    { uint32_t hi[24], lo[24], bl[24], i; uint8_t m[16];
      for (i = 0; i < 24; i++) { hi[i] = 1; lo[i] = 1000u * i; bl[i] = 8; }
      memset(m, 0, 16); dnrc_put(m, 0, DNRC_DISK_TIMES); dnrc_put(m, 1, 101); dnrc_put(m, 3, 23); enq(m, 16);
      CHECK(inet_priv_disk_times(&T, h, 24, hi, lo, bl, &st, &cr) == 0 && st == 0u && cr == 23u && F.req_len == 300u && dnrc_get(F.req, 2) == 24u && dnrc_get(F.req, 3u + 3u * 23u) == 1u && dnrc_get(F.req, 4u + 3u * 23u) == 23000u, "24 triples: request 300 bytes, answer 23 credited");
      reset(); h = &marker;
      CHECK(inet_priv_disk_times(&T, h, 0, hi, lo, bl, &st, &cr) == kOTBadAddressErr && F.puts == 0, "n = 0: refused before anything is sent");
      CHECK(inet_priv_disk_times(&T, h, 25, hi, lo, bl, &st, &cr) == kOTBadAddressErr && F.puts == 0, "n = 25: refused before anything is sent"); }
    /* SEED_GET / SEED_PUT (round 35f) */
    { uint8_t seed[32], back[32], m[44], put[32]; unsigned k; uint32_t st2 = 77, cr2 = 99;
      for (k = 0; k < 32u; k++) { seed[k] = (uint8_t)(0xA0u + k); put[k] = (uint8_t)(k * 7u + 1u); back[k] = 0xEEu; }
      reset(); h = &marker; memset(m, 0, sizeof m); dnrc_put(m, 0, DNRC_SEED_GET); dnrc_put(m, 1, 101); dnrc_put(m, 2, 0); memcpy(m + 12, seed, 32); enq(m, 44);
      CHECK(inet_priv_seed_get(&T, h, back, &st2) == 0 && st2 == 0u && F.req_len == 12u && dnrc_get(F.req, 0) == DNRC_SEED_GET && dnrc_get(F.req, 1) == 101u && memcmp(back, seed, 32) == 0, "seed_get: 12-byte request, the 32 bytes of the 44-byte answer come back");
      reset(); h = &marker; memset(m, 0, sizeof m); dnrc_put(m, 0, DNRC_SEED_GET); dnrc_put(m, 1, 101); dnrc_put(m, 2, DNRC_ST_BADSTATE); memcpy(m + 12, seed, 32); enq(m, 44);
      for (k = 0; k < 32u; k++) back[k] = 0xEEu;
      CHECK(inet_priv_seed_get(&T, h, back, &st2) == 0 && st2 == (uint32_t)DNRC_ST_BADSTATE && back[0] == 0u && back[31] == 0u, "seed_get refused (BADSTATE): the caller's buffer is zeroed, whatever the answer carried");
      reset(); h = &marker; ans12(DNRC_SEED_GET, 101, 7);
      CHECK(inet_priv_seed_get(&T, h, back, &st2) == 0 && st2 == (uint32_t)DNRC_ST_NOTSUPPORTED && back[5] == 0u, "seed_get: the 12-byte NOTSUPPORTED answer is accepted");
      reset(); h = &marker; memset(m, 0, sizeof m); dnrc_put(m, 0, DNRC_SEED_GET); dnrc_put(m, 1, 101); enq(m, 40);
      CHECK(inet_priv_seed_get(&T, h, back, &st2) == kOTProtocolErr, "seed_get: a 40-byte answer where 44 are due: kOTProtocolErr");
      reset(); h = &marker;
      CHECK(inet_priv_seed_get(&T, h, NULL, &st2) == kOTBadAddressErr && F.puts == 0, "seed_get without a buffer: refused before anything is sent");
      reset(); h = &marker; { uint8_t a[16]; memset(a, 0, 16); dnrc_put(a, 0, DNRC_SEED_PUT); dnrc_put(a, 1, 101); dnrc_put(a, 2, 0); dnrc_put(a, 3, 20); enq(a, 16); }
      CHECK(inet_priv_seed_put(&T, h, put, 1, 1, &st2, &cr2) == 0 && st2 == 0u && cr2 == 20u && F.req_len == 48u && dnrc_get(F.req, 0) == DNRC_SEED_PUT && dnrc_get(F.req, 2) == 1u && dnrc_get(F.req, 3) == 1u && memcmp(F.req + 16, put, 32) == 0, "seed_put: 48-byte request (rewritten, time_ok, the 32 bytes at offset 16), credited 20");
      reset(); h = &marker; { uint8_t a[16]; memset(a, 0, 16); dnrc_put(a, 0, DNRC_SEED_PUT); dnrc_put(a, 1, 101); dnrc_put(a, 2, DNRC_ST_BADSTATE); dnrc_put(a, 3, 20); enq(a, 16); }
      CHECK(inet_priv_seed_put(&T, h, put, 0, 1, &st2, &cr2) == 0 && st2 == (uint32_t)DNRC_ST_BADSTATE && cr2 == 0u && dnrc_get(F.req, 2) == 0u, "seed_put refused: credited reported as 0 whatever the answer carried; rewritten 0 is sent as 0");
      reset(); h = &marker; ans12(DNRC_SEED_PUT, 101, 0);
      CHECK(inet_priv_seed_put(&T, h, put, 1, 1, &st2, &cr2) == kOTProtocolErr, "seed_put: a 12-byte OK answer where 16 are due: kOTProtocolErr");
      reset(); h = &marker;
      CHECK(inet_priv_seed_put(&T, h, put, 1, 1, &st2, &cr2) == kETIMEDOUTErr, "seed_put: no answer: kETIMEDOUTErr, nothing hangs"); }
    printf("%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
