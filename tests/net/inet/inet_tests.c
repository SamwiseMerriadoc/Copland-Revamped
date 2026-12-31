/* inet_tests.c -- host tests of OTInetClientLib's pure logic (source/copland/net/otmod/inetclient.c; design decision, design note INET_DESIGN).
 * A fake module stands in for OTModl$dnr behind the transport interface; it checks every request it receives and answers as scripted.  No OS, no sockets. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "inetclient.h"

static int g_pass, g_fail;
#define CK(c, w) do { if (c) g_pass++; else { g_fail++; printf("  FAIL %s (line %d)\n", w, __LINE__); } } while (0)

static void w32(uint8_t *c, unsigned i, uint32_t v) { memcpy(c + 4u * i, &v, 4); }
static uint32_t r32(const uint8_t *c, unsigned i) { uint32_t v; memcpy(&v, c + 4u * i, 4); return v; }
#define IP(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

/* ------------------------------------------------------------------ the fake module */
enum { M_NONE = 0, M_GOOD, M_WRONG_COOKIE, M_WRONG_PRIM, M_SHORT4, M_SHORT20, M_LONG, M_SILENT, M_STALE_THEN_GOOD, M_GET_ERR, M_RAW };
typedef struct {
    int mode;
    int open_rc, put_rc, sync_ok, req_bad;
    unsigned opens, closes, puts, gets, pauses, syncs, ticks_calls;
    uint32_t now;
    uint8_t last_req[300]; uint32_t last_req_len;
    /* scripted content */
    uint32_t status, flags, ip, mask, gw, dns, mtu, n, addr[4];
    uint8_t mac[8];                         /* mac[6], mac[7] go into the two pad bytes of mac_lo */
    uint8_t raw[64]; uint32_t raw_len;      /* M_RAW: the answer byte for byte (cookie patched in if raw_cookie) */
    int raw_cookie;
    uint8_t q[4][64]; uint32_t qlen[4]; unsigned qn, qi;
    int32_t get_err;
    int open_handle_null;
} fake;
static fake F;
static int marker;                           /* the handle open() returns */

static void fake_reset(void)
{
    memset(&F, 0, sizeof F);
    F.sync_ok = 1; F.mode = M_GOOD; F.status = 0; F.flags = 1; F.ip = IP(10, 0, 0, 5); F.mask = IP(255, 255, 255, 0); F.gw = IP(10, 0, 0, 1); F.dns = IP(10, 0, 0, 53); F.mtu = 1500;
    F.n = 1; F.addr[0] = IP(10, 0, 0, 77);
    F.mac[0] = 0x02; F.mac[1] = 0x00; F.mac[2] = 0x00; F.mac[3] = 0xAA; F.mac[4] = 0xBB; F.mac[5] = 0xCC;
    F.get_err = -3210 - 1;
    inet_cookie_seed(100);
}
static void enq(const uint8_t *m, uint32_t n) { memcpy(F.q[F.qn], m, n); F.qlen[F.qn++] = n; }
static void build_iface_ans(uint8_t *a, uint32_t cookie)
{
    memset(a, 0, 44);
    w32(a, 0, INET_PRIM_IFACE_GET); w32(a, 1, cookie); w32(a, 2, F.status); w32(a, 3, F.ip); w32(a, 4, F.mask); w32(a, 5, F.gw); w32(a, 6, F.dns); w32(a, 7, F.mtu); w32(a, 8, F.flags);
    memcpy(a + 36, F.mac, 4); memcpy(a + 40, F.mac + 4, 4);
}
static void build_lookup_ans(uint8_t *a, uint32_t cookie)
{
    unsigned i;
    memset(a, 0, 32);
    w32(a, 0, INET_PRIM_A_LOOKUP); w32(a, 1, cookie); w32(a, 2, F.status); w32(a, 3, F.n);
    for (i = 0; i < 4; i++) w32(a, 4 + i, F.addr[i]);
}

static int32_t t_open(void *ctx, void **h) { (void)ctx; F.opens++; if (F.open_rc != 0) return F.open_rc; *h = F.open_handle_null ? NULL : &marker; return 0; }
static int32_t t_put(void *ctx, void *h, const uint8_t *m, uint32_t n)
{
    uint8_t a[64]; uint32_t cookie, prim, alen;
    (void)ctx;
    F.puts++;
    if (h != &marker) F.req_bad++;
    if (F.put_rc != 0) return F.put_rc;
    if (n < 12 || n > sizeof F.last_req) { F.req_bad++; return -1; }
    memcpy(F.last_req, m, n); F.last_req_len = n;
    prim = r32(m, 0); cookie = r32(m, 1);
    if (prim == INET_PRIM_IFACE_GET) { if (n != 12) F.req_bad++; build_iface_ans(a, cookie); alen = 44; }
    else if (prim == INET_PRIM_A_LOOKUP) {
        uint32_t nl = r32(m, 2);
        if (nl < 1 || nl > 255 || n != 12 + nl) F.req_bad++;
        build_lookup_ans(a, cookie); alen = 32;
    } else { F.req_bad++; return -1; }
    switch (F.mode) {
    case M_GOOD: enq(a, alen); break;
    case M_WRONG_COOKIE: w32(a, 1, cookie + 1); enq(a, alen); break;
    case M_WRONG_PRIM: w32(a, 0, prim == INET_PRIM_IFACE_GET ? INET_PRIM_A_LOOKUP : INET_PRIM_IFACE_GET); enq(a, alen); break;
    case M_SHORT4: enq(a, 4); break;
    case M_SHORT20: enq(a, 20); break;
    case M_LONG: memset(a + alen, 0xEE, 8); enq(a, alen + 8); break;
    case M_STALE_THEN_GOOD: { uint8_t b[64]; memcpy(b, a, alen); w32(b, 1, cookie - 1); enq(b, alen); w32(b, 0, 0x1234); w32(b, 1, cookie); enq(b, 12); enq(a, alen); } break;
    case M_RAW: { uint8_t b[64]; memcpy(b, F.raw, F.raw_len); if (F.raw_cookie) w32(b, 1, cookie); enq(b, F.raw_len); } break;
    default: break;                                                          /* M_SILENT, M_GET_ERR: nothing queued */
    }
    return 0;
}
static int32_t t_get(void *ctx, void *h, uint8_t *buf, uint32_t cap, uint32_t *len)
{
    (void)ctx;
    F.gets++;
    if (h != &marker) F.req_bad++;
    if (F.mode == M_GET_ERR) return F.get_err;
    if (F.qi < F.qn) { uint32_t n = F.qlen[F.qi]; if (n > cap) n = cap + 1; memcpy(buf, F.q[F.qi], n > cap ? cap : n); *len = F.qlen[F.qi] > cap ? cap + 1 : n; F.qi++; return 0; }
    return 1;
}
static void t_close(void *ctx, void *h) { (void)ctx; if (h != &marker) F.req_bad++; F.closes++; }
static int t_sync(void) { F.syncs++; return F.sync_ok; }
static void t_pause(void) { F.pauses++; F.now += 1; }
static uint32_t t_ticks(void) { F.ticks_calls++; return F.now; }
static inet_transport T = { NULL, t_open, t_put, t_get, t_close, t_sync, t_pause, t_ticks };

/* ------------------------------------------------------------------ 1. layout and constants */
static void test_layout(void)
{
    InetInterfaceInfo i; InetHostInfo h;
    printf("1 layout\n");
    CK(sizeof(InetInterfaceInfo) == 552, "sizeof InetInterfaceInfo 552");
    CK(offsetof(InetInterfaceInfo, fVersion) == 20 && offsetof(InetInterfaceInfo, fHWAddr) == 24 && offsetof(InetInterfaceInfo, fIfMTU) == 28 && offsetof(InetInterfaceInfo, fDomainName) == 40 && offsetof(InetInterfaceInfo, fReserved) == 296, "offsets");
    CK(sizeof i.fDomainName == 256 && sizeof i.fReserved == 256, "arrays");
    CK(sizeof(InetHostInfo) == 296 && sizeof h.name == 256, "InetHostInfo");
    CK(INET_IFACE_VERSION == 2u, "version constant");
    CK(INET_LOOKUP_MAX_TICKS >= 30u * 60u && INET_LOOKUP_MAX_TICKS <= 31u * 61u, "30 s of ticks");
    CK(kOTNoAddressErr == -3154 && kOTBadSyncErr == -3179 && kENETDOWNErr == -3249 && kEHOSTUNREACHErr == -3264 && kEINPROGRESSErr == -3276, "numbers (header)");
}

/* ------------------------------------------------------------------ 2. conversions */
static void test_conversions(void)
{
    static const char *const good[] = { "0.0.0.0", "10.0.0.77", "255.255.255.255", "1.2.3.4", "192.168.001.010", "010.0.0.1", "000.000.000.000", "0.0.0.255" };
    static const uint32_t goodv[] = { 0, IP(10, 0, 0, 77), 0xFFFFFFFFu, IP(1, 2, 3, 4), IP(192, 168, 1, 10), IP(10, 0, 0, 1), 0, 255 };
    static const char *const bad[] = { "", ".", "...", "1.2.3", "1.2.3.4.5", "1.2.3.", ".1.2.3", "1..2.3", "1.2.3.4 ", " 1.2.3.4", "1.2.3.4\n", "+1.2.3.4", "-1.2.3.4", "0x1.2.3.4", "1.2.3.0x4",
        "256.1.1.1", "1.256.1.1", "1.1.1.256", "1.2.3.1000", "0001.2.3.4", "1.2.3.4a", "a.b.c.d", "1,2,3,4", "1.2.3.4.", "10.1", "4294967295", "1.2.3.-4", "1. 2.3.4", "١.٢.٣.٤", "1.2.3.4\x80" };
    unsigned i; uint32_t v, x; char s[20], t[20]; int32_t e;
    printf("2 conversions\n");
    for (i = 0; i < sizeof good / sizeof good[0]; i++) { v = 0xDEADBEEFu; CK(inet_parse_dotted(good[i], &v) == 1 && v == goodv[i], good[i]); }
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) { v = 0xDEADBEEFu; CK(inet_parse_dotted(bad[i], &v) == 0 && v == 0xDEADBEEFu, bad[i]); }
    CK(inet_parse_dotted(NULL, &v) == 0 && inet_parse_dotted("1.2.3.4", NULL) == 0, "null args");
    {   /* a long digit run and a long non-terminated-looking string stay in bounds (heap copy, no NUL slack) */
        char *p = (char *)malloc(5000); memset(p, '1', 4999); p[4999] = 0; CK(inet_parse_dotted(p, &v) == 0, "long digits"); free(p);
    }
    srand(7);
    for (i = 0; i < 20000; i++) {
        x = ((uint32_t)rand() << 16) ^ (uint32_t)rand() ^ ((uint32_t)rand() << 24);
        inet_format_dotted(x, s);
        CK(strlen(s) >= 7 && strlen(s) <= 15, "format length");
        if (!(inet_parse_dotted(s, &v) == 1 && v == x)) { CK(0, "round trip"); break; }
        e = inet_string_to_host(s, &v);
        if (!(e == 0 && v == x)) { CK(0, "StringToHost round trip"); break; }
    }
    g_pass++;
    inet_format_dotted(0, s); CK(strcmp(s, "0.0.0.0") == 0, "fmt 0");
    inet_format_dotted(0xFFFFFFFFu, s); CK(strcmp(s, "255.255.255.255") == 0, "fmt max");
    inet_format_dotted(IP(10, 0, 100, 9), s); CK(strcmp(s, "10.0.100.9") == 0, "fmt 10.0.100.9");
    {   char exact[16]; memset(exact, 'Z', 16); inet_format_dotted(0xFFFFFFFFu, exact); CK(exact[15] == '\0', "writes at most 16 bytes"); }
    v = 77; e = inet_string_to_host("nonsense", &v); CK(e == kOTBadNameErr && v == 0, "StringToHost refuses and zeroes");
    CK(inet_string_to_host("1.2.3.4", NULL) == kOTBadAddressErr, "StringToHost null out");
    (void)t;
    {   /* names */
        char big[300]; uint32_t len = 0;
        CK(inet_name_ok("a", &len) && len == 1, "name 1");
        CK(!inet_name_ok("", &len), "empty name");
        CK(!inet_name_ok(NULL, &len), "null name");
        CK(!inet_name_ok("a b", &len), "space");
        CK(!inet_name_ok("a\tb", &len) && !inet_name_ok("a\x7F", &len) && !inet_name_ok("caf\xC3\xA9", &len) && !inet_name_ok("a\x01", &len), "control / high bytes");
        memset(big, 'a', 255); big[255] = 0; CK(inet_name_ok(big, &len) && len == 255, "255 ok");
        memset(big, 'a', 256); big[256] = 0; CK(!inet_name_ok(big, &len), "256 refused");
        memset(big, 'a', 256); CK(!inet_name_ok(big, &len), "256 without NUL refused");
    }
}

/* ------------------------------------------------------------------ 3. messages */
static void test_messages(void)
{
    uint8_t m[300], a[44], l[32]; inet_iface_ans ia; inet_lookup_ans la; uint32_t n, i; char name[256];
    printf("3 messages\n");
    n = inet_encode_iface_req(m, 0x11223344u, 0); CK(n == 12 && r32(m, 0) == 0x4F20 && r32(m, 1) == 0x11223344u && r32(m, 2) == 0, "iface req");
    n = inet_encode_iface_req(m, 5, -1); CK(r32(m, 2) == 0xFFFFFFFFu, "index -1 bits");
    n = inet_encode_lookup_req(m, sizeof m, 9, "www.example.test", 16); CK(n == 28 && r32(m, 0) == 0x4F21 && r32(m, 1) == 9 && r32(m, 2) == 16 && memcmp(m + 12, "www.example.test", 16) == 0, "lookup req");
    CK(inet_encode_lookup_req(m, sizeof m, 9, "x", 0) == 0, "namelen 0");
    memset(name, 'a', 256); CK(inet_encode_lookup_req(m, sizeof m, 9, name, 256) == 0, "namelen 256");
    CK(inet_encode_lookup_req(m, sizeof m, 9, name, 255) == 267, "namelen 255");
    CK(inet_encode_lookup_req(m, 266, 9, name, 255) == 0, "cap too small");
    CK(inet_encode_lookup_req(m, sizeof m, 9, NULL, 3) == 0 && inet_encode_lookup_req(NULL, sizeof m, 9, "abc", 3) == 0, "null args");

    fake_reset(); build_iface_ans(a, 42);
    CK(inet_decode_iface_ans(a, 44, 42, &ia) == INET_DEC_OK && ia.ip == IP(10, 0, 0, 5) && ia.mask == IP(255, 255, 255, 0) && ia.gateway == IP(10, 0, 0, 1) && ia.dns == IP(10, 0, 0, 53) && ia.mtu == 1500 && ia.flags == 1, "iface ok");
    CK(ia.mac[0] == 2 && ia.mac[3] == 0xAA && ia.mac[4] == 0xBB && ia.mac[5] == 0xCC, "mac bytes");
    CK(inet_decode_iface_ans(a, 44, 41, &ia) == INET_DEC_STALE, "iface cookie");
    CK(inet_decode_iface_ans(a, 43, 42, &ia) == INET_DEC_BAD && inet_decode_iface_ans(a, 45, 42, &ia) == INET_DEC_BAD && inet_decode_iface_ans(a, 8, 42, &ia) == INET_DEC_BAD, "iface length");
    CK(inet_decode_iface_ans(a, 7, 42, &ia) == INET_DEC_STALE && inet_decode_iface_ans(a, 0, 42, &ia) == INET_DEC_STALE && inet_decode_iface_ans(NULL, 44, 42, &ia) == INET_DEC_STALE, "iface runt / null");
    a[0] ^= 1; CK(inet_decode_iface_ans(a, 44, 42, &ia) == INET_DEC_STALE, "iface prim"); a[0] ^= 1;
    w32(a, 2, 8); CK(inet_decode_iface_ans(a, 44, 42, &ia) == INET_DEC_BAD, "iface status 8"); w32(a, 2, 0xFFFFFFFFu); CK(inet_decode_iface_ans(a, 44, 42, &ia) == INET_DEC_BAD, "iface status -1");
    w32(a, 2, 2); w32(a, 3, 0); CK(inet_decode_iface_ans(a, 44, 42, &ia) == INET_DEC_OK && ia.status == 2, "netdown, other words ignored");
    w32(a, 2, 0); w32(a, 3, IP(10, 0, 0, 5)); w32(a, 8, 2); CK(inet_decode_iface_ans(a, 44, 42, &ia) == INET_DEC_BAD, "flags bit 1");
    w32(a, 8, 1); w32(a, 7, 0); CK(inet_decode_iface_ans(a, 44, 42, &ia) == INET_DEC_BAD, "mtu 0"); w32(a, 7, 70000); CK(inet_decode_iface_ans(a, 44, 42, &ia) == INET_DEC_BAD, "mtu 70000");
    w32(a, 7, 1500); w32(a, 3, 0); CK(inet_decode_iface_ans(a, 44, 42, &ia) == INET_DEC_BAD, "ip 0 with status ok");
    w32(a, 3, IP(10, 0, 0, 5)); a[42] = 1; CK(inet_decode_iface_ans(a, 44, 42, &ia) == INET_DEC_BAD, "mac pad"); a[42] = 0; a[43] = 9; CK(inet_decode_iface_ans(a, 44, 42, &ia) == INET_DEC_BAD, "mac pad 2");

    fake_reset(); build_lookup_ans(l, 77);
    CK(inet_decode_lookup_ans(l, 32, 77, &la) == INET_DEC_OK && la.status == 0 && la.n == 1 && la.addr[0] == IP(10, 0, 0, 77) && la.addr[1] == 0, "lookup ok");
    F.n = 4; F.addr[1] = 2; F.addr[2] = 3; F.addr[3] = 4; build_lookup_ans(l, 77);
    CK(inet_decode_lookup_ans(l, 32, 77, &la) == INET_DEC_OK && la.n == 4 && la.addr[3] == 4, "lookup 4");
    for (i = 5; i < 10; i++) { w32(l, 3, i); CK(inet_decode_lookup_ans(l, 32, 77, &la) == INET_DEC_BAD, "n > 4"); }
    w32(l, 3, 0xFFFFFFFFu); CK(inet_decode_lookup_ans(l, 32, 77, &la) == INET_DEC_BAD, "n = -1");
    w32(l, 3, 0); CK(inet_decode_lookup_ans(l, 32, 77, &la) == INET_DEC_BAD, "ok with n = 0");
    w32(l, 3, 2); w32(l, 5, 0); CK(inet_decode_lookup_ans(l, 32, 77, &la) == INET_DEC_BAD, "0.0.0.0 among the answers");
    w32(l, 5, 9); w32(l, 2, 3); w32(l, 3, 0); CK(inet_decode_lookup_ans(l, 32, 77, &la) == INET_DEC_OK && la.status == 3 && la.n == 0, "FAILED, n 0");
    w32(l, 2, 9); CK(inet_decode_lookup_ans(l, 32, 77, &la) == INET_DEC_BAD, "status 9");
    w32(l, 2, 1); CK(inet_decode_lookup_ans(l, 31, 77, &la) == INET_DEC_BAD && inet_decode_lookup_ans(l, 33, 77, &la) == INET_DEC_BAD, "lookup length");
    CK(inet_decode_lookup_ans(l, 32, 78, &la) == INET_DEC_STALE, "lookup cookie");
    w32(l, 0, INET_PRIM_IFACE_GET); CK(inet_decode_lookup_ans(l, 32, 77, &la) == INET_DEC_STALE, "lookup prim");

    CK(inet_status_to_os(0) == 0 && inet_status_to_os(1) == kEHOSTUNREACHErr && inet_status_to_os(2) == kENETDOWNErr && inet_status_to_os(3) == kENOENTErr && inet_status_to_os(4) == kOTOutOfMemoryErr
       && inet_status_to_os(5) == kOTBadNameErr && inet_status_to_os(6) == kEINPROGRESSErr && inet_status_to_os(7) == kOTNotSupportedErr, "status table");
    CK(inet_status_to_os(8) == kOTProtocolErr && inet_status_to_os(0xFFFFFFFFu) == kOTProtocolErr, "status out of range");
}

/* ------------------------------------------------------------------ 4. GetInterfaceInfo through the fake */
static void test_iface(void)
{
    InetInterfaceInfo info; int32_t e; uint8_t first[12]; uint32_t c1;
    printf("4 GetInterfaceInfo\n");
    fake_reset(); memset(&info, 0xAA, sizeof info);
    e = inet_get_interface_info(&T, &info, 0);
    CK(e == 0 && F.opens == 1 && F.closes == 1 && F.puts == 1 && F.req_bad == 0, "ok, opened and closed once");
    CK(info.fAddress == IP(10, 0, 0, 5) && info.fNetmask == IP(255, 255, 255, 0) && info.fBroadcastAddr == IP(10, 0, 0, 255) && info.fDefaultGatewayAddr == IP(10, 0, 0, 1) && info.fDNSAddr == IP(10, 0, 0, 53), "addresses");
    CK(info.fVersion == 2 && info.fHWAddrLen == 6 && info.fIfMTU == 1500 && info.fDomainName[0] == 0 && info.fReservedPtrs[0] == 0 && info.fReservedPtrs[1] == 0, "scalars");
    CK(info.fReserved[0] == 2 && info.fReserved[3] == 0xAA && info.fReserved[5] == 0xCC && info.fReserved[6] == 0 && info.fReserved[255] == 0, "mac in fReserved");
#if INET_PTR32_IS_PTR
    CK(info.fHWAddr == info.fReserved, "fHWAddr points into the struct");
#else
    CK(info.fHWAddr == 0, "fHWAddr stays 0 off the 32-bit target");
#endif
    CK(r32(F.last_req, 0) == 0x4F20 && r32(F.last_req, 2) == 0 && F.last_req_len == 12, "request on the wire");
    memcpy(first, F.last_req, 12); c1 = r32(first, 1);
    fake_reset(); inet_cookie_seed(100); memset(&info, 0, sizeof info);
    e = inet_get_interface_info(&T, &info, -1); CK(e == 0 && r32(F.last_req, 2) == 0xFFFFFFFFu, "index -1 accepted");
    e = inet_get_interface_info(&T, &info, 0); CK(e == 0 && r32(F.last_req, 1) != c1 - 0 + 0 && F.opens == 2 && F.closes == 2, "second call: new cookie, opened and closed again");
    {   int32_t idx[] = { 1, 2, -2, 100, (int32_t)0x80000000, 0x7FFFFFFF };
        unsigned i;
        for (i = 0; i < sizeof idx / sizeof idx[0]; i++) {
            fake_reset(); memset(&info, 0xAA, sizeof info);
            e = inet_get_interface_info(&T, &info, idx[i]);
            CK(e == kOTNoAddressErr && F.opens == 0 && F.puts == 0, "other index: no address, transport untouched");
            CK(info.fAddress == 0 && info.fVersion == 0 && info.fReserved[255] == 0, "other index: struct zeroed");
        }
    }
    fake_reset(); e = inet_get_interface_info(&T, NULL, 0); CK(e == kOTBadAddressErr && F.opens == 0, "null struct");
    fake_reset(); F.sync_ok = 0; memset(&info, 0xAA, sizeof info); e = inet_get_interface_info(&T, &info, 0); CK(e == kOTBadSyncErr && F.opens == 0 && info.fAddress == 0, "sync not allowed");
    fake_reset(); F.status = 2; memset(&info, 0xAA, sizeof info); e = inet_get_interface_info(&T, &info, 0); CK(e == kOTNoAddressErr && F.closes == 1 && info.fAddress == 0 && info.fReserved[0] == 0, "NETDOWN");
    fake_reset(); F.flags = 0; e = inet_get_interface_info(&T, &info, 0); CK(e == kOTNoAddressErr && info.fAddress == 0, "interface not up");
    fake_reset(); F.status = 7; e = inet_get_interface_info(&T, &info, 0); CK(e == kOTNotSupportedErr, "status 7");
    { unsigned s; for (s = 1; s <= 6; s++) { if (s == 2) continue; fake_reset(); F.status = s; e = inet_get_interface_info(&T, &info, 0); CK(e == kOTProtocolErr && F.closes == 1, "other status"); } }
    fake_reset(); F.open_rc = -3191; e = inet_get_interface_info(&T, &info, 0); CK(e == kOTNoAddressErr && F.puts == 0 && F.closes == 0, "open fails (no dnr module)");
    fake_reset(); F.open_handle_null = 1; e = inet_get_interface_info(&T, &info, 0); CK(e == kOTNoAddressErr && F.puts == 0, "open gives a null handle");
    fake_reset(); F.put_rc = -3177; e = inet_get_interface_info(&T, &info, 0); CK(e == -3177 && F.closes == 1, "put fails: error passed on, closed");
    fake_reset(); F.mode = M_GET_ERR; F.get_err = -3150; e = inet_get_interface_info(&T, &info, 0); CK(e == -3150 && F.closes == 1, "get fails");
    fake_reset(); F.mode = M_SILENT; F.now = 0xFFFFFF00u; e = inet_get_interface_info(&T, &info, 0);
    CK(e == kETIMEDOUTErr && F.closes == 1 && F.pauses >= INET_IFACE_MAX_TICKS - 1 && F.pauses <= INET_IFACE_MAX_TICKS + 1, "silent: timeout after about 5 s of ticks (wrapping counter)");
    fake_reset(); F.mode = M_WRONG_COOKIE; e = inet_get_interface_info(&T, &info, 0); CK(e == kETIMEDOUTErr && F.closes == 1, "wrong cookie is ignored until the timeout");
    fake_reset(); F.mode = M_WRONG_PRIM; e = inet_get_interface_info(&T, &info, 0); CK(e == kETIMEDOUTErr, "wrong primitive ignored");
    fake_reset(); F.mode = M_SHORT4; e = inet_get_interface_info(&T, &info, 0); CK(e == kETIMEDOUTErr, "4-byte message ignored");
    fake_reset(); F.mode = M_SHORT20; e = inet_get_interface_info(&T, &info, 0); CK(e == kOTProtocolErr, "20-byte message with our header = malformed answer");
    fake_reset(); F.mode = M_LONG; e = inet_get_interface_info(&T, &info, 0); CK(e == kOTProtocolErr, "over-long answer");
    fake_reset(); F.mode = M_STALE_THEN_GOOD; e = inet_get_interface_info(&T, &info, 0); CK(e == 0 && info.fAddress == IP(10, 0, 0, 5), "stale answers first, then the good one");
    fake_reset(); F.mtu = 0; e = inet_get_interface_info(&T, &info, 0); CK(e == kOTProtocolErr, "malformed ok answer");
}

/* ------------------------------------------------------------------ 5. OpenInternetServices, StringToAddress, the rest */
static void test_lookup(void)
{
    InetHostInfo h; int32_t e; void *ref = NULL; unsigned i; char big[300]; uint32_t t0;
    printf("5 OpenInternetServices / StringToAddress\n");
    fake_reset(); e = inet_open_services(&T, INET_CFG_DEFAULT, 0, &ref); CK(e == 0 && ref == &marker && F.opens == 1 && F.puts == 0, "open default");
    fake_reset(); ref = &h; e = inet_open_services(&T, INET_CFG_DNR, INET_O_NDELAY, &ref); CK(e == 0 && ref == &marker, "open dnr config, non-blocking flag tolerated");
    fake_reset(); e = inet_open_services(&T, INET_CFG_DEFAULT, INET_O_ASYNC, &ref); CK(e == kOTNotSupportedErr && ref == NULL && F.opens == 0, "async refused");
    fake_reset(); e = inet_open_services(&T, INET_CFG_DEFAULT, INET_O_ASYNC | INET_O_NDELAY | 0x100u, &ref); CK(e == kOTNotSupportedErr, "async with more bits refused");
    fake_reset(); e = inet_open_services(&T, INET_CFG_OTHER, 0, &ref); CK(e == kOTNotSupportedErr && F.opens == 0, "other configuration refused");
    fake_reset(); F.sync_ok = 0; e = inet_open_services(&T, INET_CFG_DEFAULT, 0, &ref); CK(e == kOTBadSyncErr && ref == NULL && F.opens == 0, "open at interrupt time");
    fake_reset(); F.open_rc = -3199 - 2; e = inet_open_services(&T, INET_CFG_DEFAULT, 0, &ref); CK(e == -3201 && ref == NULL, "open error passed on");
    fake_reset(); F.open_handle_null = 1; e = inet_open_services(&T, INET_CFG_DEFAULT, 0, &ref); CK(e != 0 && ref == NULL, "null handle");
    CK(inet_open_services(&T, INET_CFG_DEFAULT, 0, NULL) == kOTBadAddressErr, "null result pointer");

    fake_reset(); memset(&h, 0xAA, sizeof h);
    e = inet_string_to_address(&T, &marker, "www.example.test", &h);
    CK(e == 0 && F.puts == 1 && F.opens == 0 && F.closes == 0 && F.req_bad == 0, "lookup ok, the ref is not opened or closed by the call");
    CK(strcmp(h.name, "www.example.test") == 0 && h.addrs[0] == IP(10, 0, 0, 77) && h.addrs[1] == 0 && h.addrs[9] == 0 && h.name[17] == 0 && h.name[255] == 0, "result fields");
    CK(F.last_req_len == 12 + 16 && memcmp(F.last_req + 12, "www.example.test", 16) == 0, "name on the wire, without NUL");
    fake_reset(); F.n = 4; F.addr[1] = IP(10, 0, 0, 78); F.addr[2] = IP(10, 0, 0, 79); F.addr[3] = IP(10, 0, 0, 80);
    e = inet_string_to_address(&T, &marker, "multi.test", &h); CK(e == 0 && h.addrs[3] == IP(10, 0, 0, 80) && h.addrs[4] == 0, "four answers");

    /* every status */
    { static const struct { uint32_t st; int32_t os; } tab[] = { { 1, kEHOSTUNREACHErr }, { 2, kENETDOWNErr }, { 3, kENOENTErr }, { 4, kOTOutOfMemoryErr }, { 5, kOTBadNameErr }, { 6, kEINPROGRESSErr }, { 7, kOTNotSupportedErr } };
      for (i = 0; i < 7; i++) {
          fake_reset(); F.status = tab[i].st; F.n = 0; memset(&h, 0xAA, sizeof h);
          e = inet_string_to_address(&T, &marker, "x.test", &h);
          CK(e == tab[i].os && h.name[0] == 0 && h.addrs[0] == 0, "status -> OSStatus, result zeroed");
      } }
    fake_reset(); F.status = 9; e = inet_string_to_address(&T, &marker, "x.test", &h); CK(e == kOTProtocolErr, "status 9");
    fake_reset(); F.n = 5; e = inet_string_to_address(&T, &marker, "x.test", &h); CK(e == kOTProtocolErr, "n = 5");
    fake_reset(); F.mode = M_WRONG_COOKIE; F.now = 5; t0 = F.now; e = inet_string_to_address(&T, &marker, "x.test", &h);
    CK(e == kETIMEDOUTErr && F.now - t0 >= INET_LOOKUP_MAX_TICKS - 1 && F.now - t0 <= INET_LOOKUP_MAX_TICKS + 1 && F.gets < 4000, "wrong cookie: ignored, then timeout bounded by INET_LOOKUP_MAX_TICKS");
    fake_reset(); F.mode = M_WRONG_PRIM; e = inet_string_to_address(&T, &marker, "x.test", &h); CK(e == kETIMEDOUTErr, "wrong primitive");
    fake_reset(); F.mode = M_SHORT4; e = inet_string_to_address(&T, &marker, "x.test", &h); CK(e == kETIMEDOUTErr, "4-byte message");
    fake_reset(); F.mode = M_SHORT20; e = inet_string_to_address(&T, &marker, "x.test", &h);   CK(e == kOTProtocolErr, "20-byte message with our header = malformed answer");
    fake_reset(); F.mode = M_LONG; e = inet_string_to_address(&T, &marker, "x.test", &h); CK(e == kOTProtocolErr, "over-long answer");
    fake_reset(); F.mode = M_STALE_THEN_GOOD; e = inet_string_to_address(&T, &marker, "x.test", &h); CK(e == 0 && h.addrs[0] == IP(10, 0, 0, 77), "stale then good");
    fake_reset(); F.mode = M_SILENT; t0 = F.now = 0xFFFFFF80u; e = inet_string_to_address(&T, &marker, "x.test", &h);
    CK(e == kETIMEDOUTErr && (uint32_t)(F.now - t0) >= INET_LOOKUP_MAX_TICKS - 1 && (uint32_t)(F.now - t0) <= INET_LOOKUP_MAX_TICKS + 1 && h.addrs[0] == 0 && F.pauses == F.now - t0, "silent stream: timeout in 30 s of ticks, only pause() advanced time");
    fake_reset(); F.mode = M_SILENT; e = inet_string_to_address(&T, &marker, "x.test", &h); CK(F.gets <= INET_MAX_POLLS && F.pauses <= INET_MAX_POLLS, "poll bound");
    fake_reset(); F.mode = M_GET_ERR; F.get_err = -3201; e = inet_string_to_address(&T, &marker, "x.test", &h); CK(e == -3201, "get error");
    fake_reset(); F.put_rc = -3177; e = inet_string_to_address(&T, &marker, "x.test", &h); CK(e == -3177 && F.gets == 0, "put error");
    fake_reset(); F.sync_ok = 0; e = inet_string_to_address(&T, &marker, "x.test", &h); CK(e == kOTBadSyncErr && F.puts == 0 && F.gets == 0, "interrupt time");

    /* literal: no transport use at all */
    fake_reset(); memset(&h, 0xAA, sizeof h);
    e = inet_string_to_address(&T, &marker, "10.0.0.3", &h);
    CK(e == 0 && h.addrs[0] == IP(10, 0, 0, 3) && h.addrs[1] == 0 && strcmp(h.name, "10.0.0.3") == 0 && F.opens + F.puts + F.gets + F.closes + F.pauses + F.syncs + F.ticks_calls == 0, "literal answered with zero transport use");
    fake_reset(); F.sync_ok = 0; e = inet_string_to_address(&T, &marker, "1.2.3.4", &h); CK(e == 0, "literal works even where sync calls are refused");
    fake_reset(); e = inet_string_to_address(&T, &marker, "10.1", &h); CK(F.puts == 1, "\"10.1\" goes to the stack (design 10.14)");
    fake_reset(); e = inet_string_to_address(&T, &marker, "300.1.1.1", &h); CK(F.puts == 1, "\"300.1.1.1\" is a name for the stack");
    /* hostile names */
    fake_reset(); CK(inet_string_to_address(&T, NULL, "a.test", &h) == kOTBadReferenceErr && F.puts == 0, "null ref");
    CK(inet_string_to_address(&T, &marker, "a.test", NULL) == kOTBadAddressErr, "null result");
    CK(inet_string_to_address(&T, &marker, NULL, &h) == kOTBadNameErr && inet_string_to_address(&T, &marker, "", &h) == kOTBadNameErr && inet_string_to_address(&T, &marker, "a b", &h) == kOTBadNameErr, "null / empty / space");
    memset(big, 'a', 256); big[256] = 0; CK(inet_string_to_address(&T, &marker, big, &h) == kOTBadNameErr, "256 chars");
    memset(big, 'a', 255); big[255] = 0; fake_reset(); e = inet_string_to_address(&T, &marker, big, &h); CK(e == 0 && strlen(h.name) == 255 && F.last_req_len == 267, "255 chars go through");
    CK(F.puts == 1, "one put");
    fake_reset(); CK(inet_string_to_address(&T, &marker, "caf\xC3\xA9.test", &h) == kOTBadNameErr && F.puts == 0, "non-ASCII name");

    /* the unsupported calls and the version of logic that glue exports */
    CK(inet_unsupported() == kOTNotSupportedErr, "AddressToName / MailExchange / Query / SysInfo");
}

/* ------------------------------------------------------------------ 6. seeded fuzz of the answer decoders */
static uint64_t rs = 0x9E3779B97F4A7C15ull;
static uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17; return (uint32_t)(rs >> 16); }

/* the oracle: the rules of inetclient.h restated field by field */
static int oracle_iface(const uint8_t *m, uint32_t len, uint32_t cookie)
{
    if (len < 8 || r32(m, 0) != INET_PRIM_IFACE_GET || r32(m, 1) != cookie) return INET_DEC_STALE;
    if (len != 44) return INET_DEC_BAD;
    if (r32(m, 2) > 7) return INET_DEC_BAD;
    if (r32(m, 2) != 0) return INET_DEC_OK;
    if ((r32(m, 8) & 0xFFFFFFFEu) != 0 || r32(m, 3) == 0 || r32(m, 7) == 0 || r32(m, 7) > 65535 || m[42] != 0 || m[43] != 0) return INET_DEC_BAD;
    return INET_DEC_OK;
}
static int oracle_lookup(const uint8_t *m, uint32_t len, uint32_t cookie)
{
    uint32_t n, i;
    if (len < 8 || r32(m, 0) != INET_PRIM_A_LOOKUP || r32(m, 1) != cookie) return INET_DEC_STALE;
    if (len != 32) return INET_DEC_BAD;
    n = r32(m, 3);
    if (r32(m, 2) > 7 || n > 4) return INET_DEC_BAD;
    if (r32(m, 2) == 0) { if (n == 0) return INET_DEC_BAD; for (i = 0; i < n; i++) if (r32(m, 4 + i) == 0) return INET_DEC_BAD; }
    return INET_DEC_OK;
}

static void test_fuzz(void)
{
    unsigned long it, ok_i = 0, ok_l = 0, bad_i = 0, bad_l = 0, st_i = 0, st_l = 0, mism = 0;
    uint8_t base_i[44], base_l[32];
    printf("6 fuzz of the answer decoders\n");
    fake_reset(); build_iface_ans(base_i, 0xC0FFEEu); build_lookup_ans(base_l, 0xC0FFEEu);
    for (it = 0; it < 240000; it++) {
        int which = (int)(it & 1u);
        const uint8_t *base = which ? base_l : base_i;
        uint32_t blen = which ? 32 : 44, len = blen, nm, k;
        uint8_t *buf; int d, want; uint32_t cookie = 0xC0FFEEu;
        nm = rnd() % 5u;                                                    /* 0..4 mutations; 0 = the valid answer, sometimes with a changed length */
        if ((rnd() & 7u) == 0) len = rnd() % 80u;                           /* any length */
        else if ((rnd() & 7u) == 0) len = (blen + 1u + rnd() % 3u) - 2u;    /* around the exact one */
        buf = (uint8_t *)malloc(len ? len : 1);                             /* exact-size heap block: ASan sees every over-read */
        for (k = 0; k < len; k++) buf[k] = k < blen ? base[k] : (uint8_t)rnd();
        for (k = 0; k < nm && len > 0; k++) {
            uint32_t pos = rnd() % len;
            switch (rnd() % 5u) {
            case 0: buf[pos] ^= (uint8_t)(1u << (rnd() & 7u)); break;
            case 1: buf[pos] = (uint8_t)rnd(); break;
            case 2: buf[pos] = 0; break;
            case 3: buf[pos] = 0xFF; break;
            default: if (len >= 4) { uint32_t w = (rnd() & 1u) ? rnd() % 10u : rnd(); uint32_t p4 = pos & ~3u; if (p4 > len - 4u) p4 = len - 4u; memcpy(buf + p4, &w, 4); } break;
            }
        }
        if (which == 0) {
            inet_iface_ans out; d = inet_decode_iface_ans(buf, len, cookie, &out); want = oracle_iface(buf, len, cookie);
            if (d == INET_DEC_OK) ok_i++; else if (d == INET_DEC_BAD) bad_i++; else st_i++;
            if (d == INET_DEC_OK && (out.flags & ~1u) != 0u) mism++;
            if (d == INET_DEC_OK && out.status == 0 && (out.ip == 0 || out.mtu == 0 || out.mtu > 65535u)) mism++;
        } else {
            inet_lookup_ans out; d = inet_decode_lookup_ans(buf, len, cookie, &out); want = oracle_lookup(buf, len, cookie);
            if (d == INET_DEC_OK) ok_l++; else if (d == INET_DEC_BAD) bad_l++; else st_l++;
            if (d == INET_DEC_OK && (out.n > 4u || out.status > 7u || (out.status == 0 && out.n == 0))) mism++;
        }
        if (d != want) mism++;
        free(buf);
    }
    printf("   iface ok/bad/stale %lu/%lu/%lu   lookup ok/bad/stale %lu/%lu/%lu\n", ok_i, bad_i, st_i, ok_l, bad_l, st_l);
    CK(mism == 0, "decoder agrees with the oracle on every mutation; accepted answers satisfy the invariants");
    CK(ok_i > 1000 && bad_i > 1000 && st_i > 1000 && ok_l > 1000 && bad_l > 1000 && st_l > 1000, "all three verdicts are exercised");

    /* the whole flow with mutated answers: never a crash, only sane results */
    {   unsigned long n_ok = 0, n_err = 0, insane = 0;
        for (it = 0; it < 20000; it++) {
            InetHostInfo h; InetInterfaceInfo ii; int32_t e; uint32_t k;
            fake_reset(); F.mode = M_RAW; F.raw_cookie = 0;
            if (it & 1u) { build_lookup_ans(F.raw, 0); F.raw_len = 32; } else { build_iface_ans(F.raw, 0); F.raw_len = 44; }
            F.raw_cookie = 1;
            for (k = 0; k < 1 + rnd() % 4u; k++) F.raw[rnd() % F.raw_len] = (uint8_t)rnd();
            if ((rnd() & 7u) == 0) F.raw_len = rnd() % 60u;
            if (it & 1u) { e = inet_string_to_address(&T, &marker, "fz.test", &h); if (e == 0) { n_ok++; if (h.addrs[0] == 0) insane++; } else n_err++; }
            else { e = inet_get_interface_info(&T, &ii, 0); if (e == 0) { n_ok++; if (ii.fAddress == 0 || ii.fVersion != 2) insane++; } else n_err++; }
            if (F.req_bad != 0 || (it & 1u ? 0u : F.closes != F.opens)) insane++;
        }
        printf("   flow: ok %lu, errors %lu\n", n_ok, n_err);
        CK(insane == 0 && n_ok > 100 && n_err > 100, "flow fuzz: sane results, requests well formed, handles closed");
    }
}

int main(void)
{
    test_layout();
    test_conversions();
    test_messages();
    test_iface();
    test_lookup();
    test_fuzz();
    printf("inet_tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
