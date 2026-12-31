/* inetclient.h -- the pure logic of OTInetClientLib (design decision, see design note INET_DESIGN, sections 3, 4 and 10).
 * No Open Transport call, no libc: the PowerPC glue (otinetclient.c) and the host tests (tests/net/inet) share this file.  Freestanding C99, MSVC-safe.
 *
 * The library talks to the stream module OTModl$dnr with two private M_PROTO messages, words in NATIVE byte order (like SEED and TPI; design 10.6):
 *   0x4F20 IFACE_GET : request [prim, cookie, index(i32)] = 12 bytes;  answer [prim, cookie, status, ip, mask, gateway, dns0, mtu, flags, mac_hi, mac_lo] = 44 bytes
 *   0x4F21 A_LOOKUP  : request [prim, cookie, namelen] + name bytes = 12 + namelen;  answer [prim, cookie, status, n, addr0..addr3] = 32 bytes
 * Address words (ip, mask, gateway, dns0, addr0..3) are HOST numeric values, a.b.c.d = a<<24 | b<<16 | c<<8 | d (on the big-endian PowerPC that is also lwIP's u32).
 * MAC words: the six MAC bytes in MEMORY order, bytes 0..3 = the memory of word mac_hi, bytes 4..5 = the first two memory bytes of word mac_lo; the other two bytes of mac_lo
 * must be zero.  flags bit 0 = interface up; other bits must be zero.  status: 0 ok, 1 NOSERVER, 2 NETDOWN, 3 FAILED, 4 NOMEM, 5 BADNAME, 6 BUSY, 7 NOTSUPPORTED.
 * When the status is not 0 the remaining words of an IFACE_GET answer are ignored; a lookup answer with status != 0 ignores the addresses (n must still be <= 4).
 */
#ifndef INETCLIENT_H
#define INETCLIENT_H

#include <stddef.h>
#include <stdint.h>

#include "dnrcalls.h"   /* the five private panel calls: the one shared definition (also read by the module through otmod.h) */

/* ---- OSStatus values of OpenTransport.h (DDK disc, CIncludes/OpenTransport.h: XTI2OSStatus(x) = -3149 - x, E2OSStatus(x) = -3199 - x); numbers checked by _Static_assert below ---- */
#define INET_XTI2OS(x) (-3149 - (x))
#define INET_E2OS(x)   (-3199 - (x))
#ifndef kOTBadAddressErr
#define kOTBadAddressErr   INET_XTI2OS(1)      /* TBADADDR */
#define kOTBadReferenceErr INET_XTI2OS(4)      /* TBADF */
#define kOTNoAddressErr    INET_XTI2OS(5)      /* TNOADDR */
#define kOTNoDataErr       INET_XTI2OS(13)     /* TNODATA */
#define kOTNotSupportedErr INET_XTI2OS(18)     /* TNOTSUPPORT */
#define kOTBadNameErr      INET_XTI2OS(21)     /* TBADNAME */
#define kOTProtocolErr     INET_XTI2OS(29)     /* TPROTO */
#define kOTBadSyncErr      INET_XTI2OS(30)     /* TBADSYNC */
#define kENOENTErr         INET_E2OS(2)
#define kOTOutOfMemoryErr  INET_E2OS(12)
#define kENETDOWNErr       INET_E2OS(50)
#define kETIMEDOUTErr      INET_E2OS(60)
#define kEHOSTUNREACHErr   INET_E2OS(65)
#define kEINPROGRESSErr    INET_E2OS(77)
#endif
#define kInetNoErr 0
_Static_assert(kOTNoAddressErr == -3154 && kOTBadReferenceErr == -3153 && kOTNotSupportedErr == -3167 && kOTBadNameErr == -3170 && kOTBadSyncErr == -3179, "XTI OSStatus numbers");
_Static_assert(kOTNoDataErr == -3162 && kOTProtocolErr == -3178 && kOTBadAddressErr == -3150, "XTI OSStatus numbers (2)");
_Static_assert(kENOENTErr == -3201 && kOTOutOfMemoryErr == -3211 && kENETDOWNErr == -3249 && kETIMEDOUTErr == -3259 && kEHOSTUNREACHErr == -3264 && kEINPROGRESSErr == -3276, "E OSStatus numbers");

/* OTOpenFlags (OpenTransport.h:131) */
#define INET_O_ASYNC 0x01u
#define INET_O_NDELAY 0x04u
/* the default path of OTOpenInternetServices: (OTConfiguration *)-3 (ASSUMPTION, from the book only, design 10.16) and the default interface index (kDefaultInetInterface = -1) */
#define INET_DEFAULT_SERVICES_PATH_VALUE (-3)
#define INET_DEFAULT_INTERFACE (-1)

/* ---- the structures of the book ---- */
#if UINTPTR_MAX == 0xFFFFFFFFu
typedef uint8_t *inet_ptr32;          /* the PowerPC: a real pointer, 4 bytes */
#define INET_PTR32_IS_PTR 1
#else
typedef uint32_t inet_ptr32;          /* host tests on a 64-bit machine: keeps the 552-byte layout; the pointer fields stay 0 */
#define INET_PTR32_IS_PTR 0
#endif

/* The book's InetInterfaceInfo (552 bytes, no padding; U11 in the design: STRONGLY SUPPORTED by StuffIt Expander's 0x260-byte frame). */
typedef struct InetInterfaceInfo {
    uint32_t   fAddress;
    uint32_t   fNetmask;
    uint32_t   fBroadcastAddr;
    uint32_t   fDefaultGatewayAddr;
    uint32_t   fDNSAddr;
    uint16_t   fVersion;              /* INET_IFACE_VERSION */
    uint16_t   fHWAddrLen;
    inet_ptr32 fHWAddr;               /* points into this struct's own fReserved area (design 10.16) */
    uint32_t   fIfMTU;
    inet_ptr32 fReservedPtrs[2];
    char       fDomainName[256];
    uint8_t    fReserved[256];
} InetInterfaceInfo;
/* I1 (design 2): UNKNOWN whether the book means 1 or 2 (it contradicts itself; OpenTptInternet.h is not in the tree).  Decision I1: write 2, this one constant. */
#define INET_IFACE_VERSION 2u
_Static_assert(sizeof(InetInterfaceInfo) == 552, "InetInterfaceInfo is 552 bytes");
_Static_assert(offsetof(InetInterfaceInfo, fAddress) == 0 && offsetof(InetInterfaceInfo, fNetmask) == 4 && offsetof(InetInterfaceInfo, fBroadcastAddr) == 8
               && offsetof(InetInterfaceInfo, fDefaultGatewayAddr) == 12 && offsetof(InetInterfaceInfo, fDNSAddr) == 16 && offsetof(InetInterfaceInfo, fVersion) == 20
               && offsetof(InetInterfaceInfo, fHWAddrLen) == 22 && offsetof(InetInterfaceInfo, fHWAddr) == 24 && offsetof(InetInterfaceInfo, fIfMTU) == 28
               && offsetof(InetInterfaceInfo, fReservedPtrs) == 32 && offsetof(InetInterfaceInfo, fDomainName) == 40 && offsetof(InetInterfaceInfo, fReserved) == 296,
               "InetInterfaceInfo offsets");

/* ASSUMPTION (OT Internet book from memory, not in the tree): InetHostInfo = InetDomainName name (char[256]) + InetHost addrs[kMaxHostAddrs], kMaxHostAddrs = 10; 296 bytes.
 * The stack hands back at most 4 addresses (design 3); the rest are zeroed. */
#define INET_MAX_HOST_ADDRS 10
#define INET_MAX_ANSWER_ADDRS 4
typedef struct InetHostInfo {
    char     name[256];
    uint32_t addrs[INET_MAX_HOST_ADDRS];
} InetHostInfo;
_Static_assert(sizeof(InetHostInfo) == 296 && offsetof(InetHostInfo, addrs) == 256, "InetHostInfo layout (ASSUMPTION)");

/* ---- the messages ---- */
enum {
    INET_PRIM_IFACE_GET = 0x4F20,
    INET_PRIM_A_LOOKUP = 0x4F21,
    INET_IFACE_REQ_LEN = 12,
    INET_IFACE_ANS_LEN = 44,
    INET_LOOKUP_REQ_HDR = 12,
    INET_LOOKUP_ANS_LEN = 32,
    INET_NAME_MAX = 255,
    INET_REQ_CAP = 12 + 255,
    INET_RX_CAP = 64                   /* receive buffer: bigger than any valid answer, so an over-long message is seen as over-long */
};
enum { INET_ST_OK = 0, INET_ST_NOSERVER = 1, INET_ST_NETDOWN = 2, INET_ST_FAILED = 3, INET_ST_NOMEM = 4, INET_ST_BADNAME = 5, INET_ST_BUSY = 6, INET_ST_NOTSUPPORTED = 7, INET_ST_MAX = 7 };
/* decoder verdicts: OK = accepted; STALE = not an answer to this request (short, other primitive or other cookie: ignored by the flow); BAD = ours but malformed (length, status, n, flags ...) */
enum { INET_DEC_OK = 0, INET_DEC_STALE = 1, INET_DEC_BAD = 2 };

typedef struct inet_iface_ans {
    uint32_t status, ip, mask, gateway, dns, mtu, flags;
    uint8_t  mac[6];
} inet_iface_ans;
typedef struct inet_lookup_ans {
    uint32_t status, n;
    uint32_t addr[INET_MAX_ANSWER_ADDRS];
} inet_lookup_ans;

uint32_t inet_encode_iface_req(uint8_t *out12, uint32_t cookie, int32_t index);                                    /* returns 12 */
uint32_t inet_encode_lookup_req(uint8_t *out, uint32_t cap, uint32_t cookie, const char *name, uint32_t namelen);   /* total length, 0 if name/cap invalid */
int inet_decode_iface_ans(const uint8_t *msg, uint32_t len, uint32_t cookie, inet_iface_ans *out);
int inet_decode_lookup_ans(const uint8_t *msg, uint32_t len, uint32_t cookie, inet_lookup_ans *out);

/* module status of a lookup -> OSStatus (design 10.10; out of range -> kOTProtocolErr) */
int32_t inet_status_to_os(uint32_t status);

/* ---- pure conversions ---- */
int inet_parse_dotted(const char *s, uint32_t *out);               /* exactly four decimal fields 0..255 of 1-3 digits; no sign, space, hex, octal or trailing junk (leading zeros are decimal) */
void inet_format_dotted(uint32_t host, char *out16);              /* "a.b.c.d" + NUL, at most 16 bytes */
int32_t inet_string_to_host(const char *str, uint32_t *host);     /* OTInetStringToHost: noErr, or kOTBadNameErr with *host = 0 */
int inet_name_ok(const char *name, uint32_t *len);                /* 1..255 printable ASCII (0x21..0x7E) bytes before the NUL; the NUL must come within 256 bytes */

/* ---- the flow logic against a transport ---- */
#define INET_TICKS_PER_SEC 61u                                    /* the Mac tick is 1/60.15 s: rounded up so that the limit is never shorter than stated */
#define INET_LOOKUP_MAX_TICKS (30u * INET_TICKS_PER_SEC)          /* 30 s: covers the lwIP worst case (~24 s, design 10.7) */
#define INET_IFACE_MAX_TICKS  (5u * INET_TICKS_PER_SEC)           /* the module answers IFACE_GET from its cache at once */
#define INET_MAX_POLLS 8192u                                      /* safety bound on loop turns if ticks() does not advance */

/* All callbacks get the same `ctx`; `h` is what open() produced (on the PowerPC the provider reference).
 *  open  : 0 = ok and *h set, else an OSStatus (< 0)
 *  put   : 0 = sent, else OSStatus
 *  get   : 0 = a message (bytes in buf, length in *len; a message longer than cap reports len > cap), 1 = nothing yet, < 0 = OSStatus
 *  close : closes h
 *  sync_ok : nonzero when synchronous calls are allowed (PPC glue: OTCanMakeSyncCall)
 *  pause : waits about one tick (PPC glue: Delay(1, &f) of InterfaceLib; NEVER OTDelay, it takes seconds)
 *  ticks : a free-running 32-bit tick counter */
typedef struct inet_transport {
    void *ctx;
    int32_t (*open)(void *ctx, void **h);
    int32_t (*put)(void *ctx, void *h, const uint8_t *msg, uint32_t len);
    int32_t (*get)(void *ctx, void *h, uint8_t *buf, uint32_t cap, uint32_t *len);
    void (*close)(void *ctx, void *h);
    int (*sync_ok)(void);
    void (*pause)(void);
    uint32_t (*ticks)(void);
} inet_transport;

void inet_cookie_seed(uint32_t seed);                             /* the request cookie is a counter; tests (and the glue, from TickCount) seed it */
uint32_t inet_cookie_next(void);

int32_t inet_get_interface_info(const inet_transport *t, InetInterfaceInfo *info, int32_t index);
/* cfg_kind: what the glue made of the OTConfiguration* argument */
enum { INET_CFG_DEFAULT = 0, INET_CFG_DNR = 1, INET_CFG_OTHER = 2 };
int32_t inet_open_services(const inet_transport *t, int cfg_kind, uint32_t oflag, void **ref);   /* returns OSStatus, *ref = provider reference or NULL */
int32_t inet_string_to_address(const inet_transport *t, void *ref, const char *name, InetHostInfo *info);
/* ---- the private calls of the TCP/IP panel and its holder (dnrcalls.h).  `h` comes from inet_priv_open and stays open between calls (the holder keeps one).
 * Return: 0 = the module answered (look at *status: 0 ok, else its DNRC_ST_x), else an OSStatus (kOTBadSyncErr, kOTNoAddressErr = no dnr module, kETIMEDOUTErr, kOTProtocolErr = a malformed answer). */
int32_t inet_priv_open(const inet_transport *t, void **h);
void    inet_priv_close(const inet_transport *t, void *h);
int32_t inet_priv_set_addr(const inet_transport *t, void *h, uint32_t mode, uint32_t ip, uint32_t mask, uint32_t gw, uint32_t d0, uint32_t d1, uint32_t *status);
int32_t inet_priv_iface_down(const inet_transport *t, void *h, uint32_t release, uint32_t *status);
int32_t inet_priv_status(const inet_transport *t, void *h, DnrcStatus *out);
int32_t inet_priv_seed_get(const inet_transport *t, void *h, uint8_t *seed, uint32_t *status);                  /* SEED_GET: 32 bytes of the pool's export; only the live holder may ask */
int32_t inet_priv_seed_put(const inet_transport *t, void *h, const uint8_t *seed, uint32_t rewritten, uint32_t time_ok, uint32_t *status, uint32_t *credited);   /* SEED_PUT: the OLD file's bytes; credit once per switch-on */
int32_t inet_priv_entropy(const inet_transport *t, void *h, uint32_t n, const uint32_t *hi, const uint32_t *lo);   /* ENTROPY_TIMES: no answer, never waits */
int32_t inet_priv_status_start(const inet_transport *t, void *h, uint32_t *cookie);                   /* sends the request, never waits */
int32_t inet_priv_status_poll(const inet_transport *t, void *h, uint32_t cookie, DnrcStatus *out);   /* looks once: 0 answer in *out, 1 not yet, <0 error */
int32_t inet_priv_holder_state(const inet_transport *t, void *h, uint32_t state, uint32_t error, uint32_t *status);
int32_t inet_priv_holder_beat(const inet_transport *t, void *h);
int32_t inet_priv_disk_times(const inet_transport *t, void *h, uint32_t n, const uint32_t *t_hi, const uint32_t *t_lo, const uint32_t *blocks, uint32_t *status, uint32_t *credited);
/* AddressToName, MailExchange, Query, SysInfo */
int32_t inet_unsupported(void);

#endif /* INETCLIENT_H */
