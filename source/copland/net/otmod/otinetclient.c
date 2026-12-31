/* otinetclient.c -- OTInetClientLib, the PowerPC glue (design decision: design note INET_DESIGN sections 3, 4, 10).
 * A user-band CFM library with Apple's names for the Open Transport Internet calls this project supports.  The logic is inetclient.c (host-tested, tests/net/inet);
 * this file only supplies the transport: the stream module "dnr" opened with OTStreamOpen, turned into a provider with OTOpenProviderOnStream, and ALL later traffic as
 * OTPutMessage / OTGetMessage on the PROVIDER reference (OpenTransport.h:2278-2282 forbids STREAMS calls once the stream is a provider; design 10.1).
 * The calls are task-level only: OTCanMakeSyncCall() is asked first (kOTBadSyncErr otherwise).  Waiting = OTGetMessage in non-blocking mode + Delay(1) of InterfaceLib (NEVER OTDelay: it takes seconds).
 * Freestanding C99.
 *
 * UNKNOWN / ASSUMPTION:
 *  - OTOpenProviderOnStream is not exported by name; OTNativeClientLib exports OTOpenProviderOnStreamPriv.  VERIFIED by disassembly (design note INET_DESIGN section 11):
 *    it takes exactly two arguments, (StreamRef, OSStatus *), and returns a ProviderRef (a 4-byte shared cell holding a TNativeProvider); it ignores any third argument, and
 *    has the same shape as OTOpenEndpointOnStream.  The name is one macro, INET_ON_STREAM, and one json line.
 *  - OTCanMakeSyncCall comes from OTUtilityLib (ot_exports.txt); OTGetMessage, OTPutMessage, OTSetNonBlocking, OTSetSynchronous, OTCloseProvider from OTClientLib; OTStreamOpen, OTStreamClose from OTNativeClientLib.
 *  - the answer words are native order (design 10.6). */
#include <stddef.h>
#include <stdint.h>

#include "inetclient.h"

typedef int32_t OSStatus;
typedef struct { int32_t maxlen; int32_t len; uint8_t *buf; } OTStrBuf;

extern void *OTStreamOpen(const char *name, uint32_t flags, OSStatus *err);                  /* OTNativeClientLib */
extern OSStatus OTStreamClose(void *stream);                                                  /* OTNativeClientLib */
#define INET_ON_STREAM OTOpenProviderOnStreamPriv
extern void *INET_ON_STREAM(void *stream, OSStatus *err);                                    /* OTNativeClientLib: signature VERIFIED by disassembly, see above */
extern OSStatus OTCloseProvider(void *ref);                                                   /* OTClientLib */
extern OSStatus OTPutMessage(void *ref, const OTStrBuf *ctl, const OTStrBuf *data, uint32_t flags);
extern int32_t OTGetMessage(void *ref, OTStrBuf *ctl, OTStrBuf *data, uint32_t *flags);
extern OSStatus OTSetNonBlocking(void *ref);
extern OSStatus OTSetSynchronous(void *ref);
extern uint32_t OTCanMakeSyncCall(void);                                                      /* OTUtilityLib: Boolean in the low byte */
extern void Delay(int32_t numTicks, int32_t *finalTicks);                                     /* InterfaceLib */
extern uint32_t TickCount(void);                                                              /* InterfaceLib */

#define INET_DNR_NAME "dnr"
#define INET_CFG_NAME_OFFSET 52          /* protocol name inside an OTConfiguration (VERIFIED in Apple's, see net_cfg_names.h) */

/* ---- the transport ---------------------------------------------------------------------------------- */
static int32_t tr_open(void *ctx, void **h)
{
    OSStatus err = 0;
    void *stream, *ref;
    (void)ctx;
    stream = OTStreamOpen(INET_DNR_NAME, 0, &err);
    if (stream == NULL || err < 0) return err < 0 ? err : kOTNoAddressErr;
    err = 0;
    ref = INET_ON_STREAM(stream, &err);
    if (ref == NULL || err < 0) {
        (void)OTStreamClose(stream);
        return err < 0 ? err : kOTNoAddressErr;
    }
    err = OTSetSynchronous(ref);
    if (err >= 0) err = OTSetNonBlocking(ref);
    if (err < 0) { (void)OTCloseProvider(ref); return err; }
    *h = ref;
    return 0;
}
static int32_t tr_put(void *ctx, void *h, const uint8_t *msg, uint32_t len)
{
    OTStrBuf c;
    (void)ctx;
    c.maxlen = (int32_t)len; c.len = (int32_t)len; c.buf = (uint8_t *)msg;
    return OTPutMessage(h, &c, NULL, 0);
}
static int32_t tr_get(void *ctx, void *h, uint8_t *buf, uint32_t cap, uint32_t *len)
{
    OTStrBuf in, dd;
    uint8_t scratch[8];
    uint32_t flags = 0;
    int32_t r;
    (void)ctx;
    in.maxlen = (int32_t)cap; in.len = 0; in.buf = buf;
    dd.maxlen = 8; dd.len = 0; dd.buf = scratch;
    r = OTGetMessage(h, &in, &dd, &flags);
    if (r >= 0 || in.len > 0) {
        *len = in.len > 0 ? (uint32_t)in.len : 0u;
        if (r > 0) *len = cap + 1u;                                       /* more control bytes than the buffer holds: over-long */
        return 0;
    }
    if (r == kOTNoDataErr || r == INET_E2OS(11)) return 1;                /* nothing there yet (kOTNoDataErr; EAGAIN just in case) */
    return r;
}
static void tr_close(void *ctx, void *h) { (void)ctx; (void)OTCloseProvider(h); }
static int tr_sync_ok(void) { return (OTCanMakeSyncCall() & 0xFFu) != 0u; }
static void tr_pause(void) { int32_t fin = 0; Delay(1, &fin); }
static uint32_t tr_ticks(void) { return TickCount(); }

static int gSeeded;
static void make_transport(inet_transport *t)
{
    t->ctx = NULL;
    t->open = tr_open; t->put = tr_put; t->get = tr_get; t->close = tr_close;
    t->sync_ok = tr_sync_ok; t->pause = tr_pause; t->ticks = tr_ticks;
    if (!gSeeded) { gSeeded = 1; inet_cookie_seed(TickCount() * 2654435761u); }
}

/* ---- the exports (Apple's names and argument lists, as the book gives them) ---------------------------- */
OSStatus OTInetGetInterfaceInfo(InetInterfaceInfo *info, int32_t val);
OSStatus OTInetGetInterfaceInfo(InetInterfaceInfo *info, int32_t val)
{
    inet_transport t;
    make_transport(&t);
    return inet_get_interface_info(&t, info, val);
}

void *OTOpenInternetServices(void *cfig, uint32_t oflag, OSStatus *err);
void *OTOpenInternetServices(void *cfig, uint32_t oflag, OSStatus *err)
{
    inet_transport t;
    void *ref = NULL;
    OSStatus e;
    int kind;
    if ((intptr_t)cfig == (intptr_t)INET_DEFAULT_SERVICES_PATH_VALUE) kind = INET_CFG_DEFAULT;
    else if (cfig != NULL && (intptr_t)cfig > 0xFFFF) {                   /* a real configuration: is it for "dnr"? */
        const char *p = (const char *)cfig + INET_CFG_NAME_OFFSET;
        kind = (p[0] == 'd' && p[1] == 'n' && p[2] == 'r' && p[3] == '\0') ? INET_CFG_DNR : INET_CFG_OTHER;
    } else kind = INET_CFG_OTHER;
    make_transport(&t);
    e = inet_open_services(&t, kind, oflag, &ref);
    if (err != NULL) *err = e;
    return e == 0 ? ref : NULL;
}

OSStatus OTInetStringToAddress(void *ref, char *name, InetHostInfo *hinfo);
OSStatus OTInetStringToAddress(void *ref, char *name, InetHostInfo *hinfo)
{
    inet_transport t;
    make_transport(&t);
    return inet_string_to_address(&t, ref, name, hinfo);
}

OSStatus OTInetAddressToName(void *ref, uint32_t addr, char *name);
OSStatus OTInetAddressToName(void *ref, uint32_t addr, char *name) { (void)ref; (void)addr; (void)name; return inet_unsupported(); }

OSStatus OTInetMailExchange(void *ref, char *domain, uint16_t *count, void *result);
OSStatus OTInetMailExchange(void *ref, char *domain, uint16_t *count, void *result) { (void)ref; (void)domain; (void)count; (void)result; return inet_unsupported(); }

OSStatus OTInetQuery(void *ref, char *name, uint16_t qClass, uint16_t qType, char *buf, uint32_t buflen, void **response, uint32_t *responseSize);
OSStatus OTInetQuery(void *ref, char *name, uint16_t qClass, uint16_t qType, char *buf, uint32_t buflen, void **response, uint32_t *responseSize)
{
    (void)ref; (void)name; (void)qClass; (void)qType; (void)buf; (void)buflen; (void)response; (void)responseSize;
    return inet_unsupported();
}

OSStatus OTInetSysInfo(void *ref, char *name, void *sysinfo);
OSStatus OTInetSysInfo(void *ref, char *name, void *sysinfo) { (void)ref; (void)name; (void)sysinfo; return inet_unsupported(); }

OSStatus OTInetStringToHost(char *str, uint32_t *host);
OSStatus OTInetStringToHost(char *str, uint32_t *host) { return inet_string_to_host(str, host); }

void OTInetHostToString(uint32_t host, char *str);
void OTInetHostToString(uint32_t host, char *str) { if (str != NULL) inet_format_dotted(host, str); }

/* ---- the private calls of the TCP/IP panel and its holder program (dnrcalls.h; our names, not Apple's).  `h` is a provider reference from CNetOpen, kept open between calls. */
OSStatus CNetOpen(void **h);
OSStatus CNetOpen(void **h) { inet_transport t; make_transport(&t); return inet_priv_open(&t, h); }
void CNetClose(void *h);
void CNetClose(void *h) { inet_transport t; make_transport(&t); inet_priv_close(&t, h); }
OSStatus CNetSetAddr(void *h, uint32_t mode, uint32_t ip, uint32_t mask, uint32_t gw, uint32_t d0, uint32_t d1, uint32_t *status);
OSStatus CNetSetAddr(void *h, uint32_t mode, uint32_t ip, uint32_t mask, uint32_t gw, uint32_t d0, uint32_t d1, uint32_t *status)
{ inet_transport t; make_transport(&t); return inet_priv_set_addr(&t, h, mode, ip, mask, gw, d0, d1, status); }
OSStatus CNetIfaceDown(void *h, uint32_t release, uint32_t *status);
OSStatus CNetIfaceDown(void *h, uint32_t release, uint32_t *status) { inet_transport t; make_transport(&t); return inet_priv_iface_down(&t, h, release, status); }
OSStatus CNetEntropy(void *h, uint32_t n, const uint32_t *hi, const uint32_t *lo);
OSStatus CNetEntropy(void *h, uint32_t n, const uint32_t *hi, const uint32_t *lo) { inet_transport t; make_transport(&t); return inet_priv_entropy(&t, h, n, hi, lo); }
OSStatus CNetStatusStart(void *h, uint32_t *cookie);
OSStatus CNetStatusStart(void *h, uint32_t *cookie) { inet_transport t; make_transport(&t); return inet_priv_status_start(&t, h, cookie); }
OSStatus CNetStatusPoll(void *h, uint32_t cookie, DnrcStatus *out);
OSStatus CNetStatusPoll(void *h, uint32_t cookie, DnrcStatus *out) { inet_transport t; make_transport(&t); return inet_priv_status_poll(&t, h, cookie, out); }
OSStatus CNetStatus(void *h, DnrcStatus *out);
OSStatus CNetStatus(void *h, DnrcStatus *out) { inet_transport t; make_transport(&t); return inet_priv_status(&t, h, out); }
OSStatus CNetDiskTimes(void *h, uint32_t n, const uint32_t *t_hi, const uint32_t *t_lo, const uint32_t *blocks, uint32_t *status, uint32_t *credited);
OSStatus CNetDiskTimes(void *h, uint32_t n, const uint32_t *t_hi, const uint32_t *t_lo, const uint32_t *blocks, uint32_t *status, uint32_t *credited)
{ inet_transport t; make_transport(&t); return inet_priv_disk_times(&t, h, n, t_hi, t_lo, blocks, status, credited); }
OSStatus CNetSeedGet(void *h, uint8_t *seed, uint32_t *status);
OSStatus CNetSeedGet(void *h, uint8_t *seed, uint32_t *status) { inet_transport t; make_transport(&t); return inet_priv_seed_get(&t, h, seed, status); }
OSStatus CNetSeedPut(void *h, const uint8_t *seed, uint32_t rewritten, uint32_t time_ok, uint32_t *status, uint32_t *credited);
OSStatus CNetSeedPut(void *h, const uint8_t *seed, uint32_t rewritten, uint32_t time_ok, uint32_t *status, uint32_t *credited) { inet_transport t; make_transport(&t); return inet_priv_seed_put(&t, h, seed, rewritten, time_ok, status, credited); }
OSStatus CNetHolderState(void *h, uint32_t state, uint32_t error, uint32_t *status);
OSStatus CNetHolderState(void *h, uint32_t state, uint32_t error, uint32_t *status) { inet_transport t; make_transport(&t); return inet_priv_holder_state(&t, h, state, error, status); }
OSStatus CNetHolderBeat(void *h);
OSStatus CNetHolderBeat(void *h) { inet_transport t; make_transport(&t); return inet_priv_holder_beat(&t, h); }
