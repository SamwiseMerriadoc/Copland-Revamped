/* ---------------------------------------------------------------------------------------------------
 * netloop.c - "NetLoop", the Open Transport client of the first LIVE slice of the TCP/IP glue (source/copland/net/otmod). Freestanding C99.
 * An ordinary application (APPL, started by name from the Finder, like NetProbe). Everything happens inside Copland over lwIP's LOOPBACK:
 * two endpoints of "tcp" (OTModl$tcp), no network, no Ethernet driver.
 *
 *   1. toolbox start-up, 5 s wait, InitOpenTransport
 *   2. OTCreateConfiguration("tcp") twice, OTOpenEndpoint twice (L = listener, C = client)
 *   3. OTGetEndpointInfo(L), OTIsSynchronous/OTIsBlocking (logged), OTBind(L, 127.0.0.1:4711, qlen 1), OTBind(C, NULL)
 *   4. OTConnect(C, 127.0.0.1:4711); poll OTLook: L sees T_LISTEN -> OTListen -> OTAccept(L, L, call) (the listener accepts onto itself);
 *      C sees T_CONNECT -> OTRcvConnect
 *   5. C: OTSnd 1000 bytes (pattern A); L: OTRcv until 1000 bytes, byte-exact check; L: OTSnd 1000 bytes (pattern B); C: OTRcv, check
 *   6. orderly release: C OTSndOrderlyDisconnect; L sees T_ORDREL -> OTRcvOrderlyDisconnect; L OTSndOrderlyDisconnect; C sees T_ORDREL ->
 *      OTRcvOrderlyDisconnect
 *   7. OTUnbind both (after the data was read: OTUnbind fails with TLOOK -3158 while an event is pending), OTCloseProvider both
 *   8. PHASE 2 (only after PASS of phase 1): the same with a THIRD endpoint W as the worker (OTAccept(L, W, call)): this exercises the
 *      acceptor-id path of T_CONN_RES (the id the stream head inserts into the control part, UNKNOWN: read queue or write queue).
 * The endpoints are in OT's default mode (synchronous, non-blocking: a call that would wait returns kOTNoDataErr -3162, then the program
 * polls OTLook). Every call and result is logged through Debugger:dprintf(0, text) with the prefix "NETPROBE:" (one line is about 0.8 s of
 * emulated time, so the lines are few). Final line: "NETPROBE: LOOP RESULT PASS ..." or "NETPROBE: LOOP RESULT FAIL step=<name> ...".
 *
 * Signatures: OpenTransport.h (VERIFIED field orders): TNetbuf {maxlen,len,buf}, TBind {addr, qlen}, TCall {addr, opt, udata, sequence},
 * InetAddress {fAddressType (AF_INET = 2), fPort, fHost, fUnused[8]} = 16 bytes (OpenTptInternet.h is NOT in the project: layout from
 * tpi_prim.h, HYPOTHESIS for the OT client side).
 * ------------------------------------------------------------------------------------------------- */
#include <stddef.h>
#include <stdint.h>

typedef int32_t OSStatus;
typedef struct {
    uint16_t what;
    uint32_t message;
    uint32_t when;
    int16_t v, h;
    uint16_t modifiers;
} EventRecord;

extern void dprintf(uint32_t unused, const char *format, ...);          /* Debugger */
extern uint8_t WaitNextEvent(uint16_t mask, void *event, uint32_t sleep, void *mouseRgn);   /* InterfaceLib */
extern uint32_t TickCount(void);
extern void InitGraf(void *thePortField);
extern void InitFonts(void);
extern void InitWindows(void);
extern void InitMenus(void);
extern void TEInit(void);
extern void InitDialogs(void *resumeProc);
extern void InitCursor(void);
extern void FlushEvents(uint16_t whichMask, uint16_t stopMask);
extern OSStatus InitOpenTransport(void);                                 /* OTClientLib */
extern void *OTOpenEndpoint(void *config, uint32_t oflag, void *info, OSStatus *err);
extern OSStatus OTCloseProvider(void *provider);
extern OSStatus OTGetEndpointInfo(void *ep, void *info);
extern int32_t OTGetEndpointState(void *ep);
extern OSStatus OTBind(void *ep, void *reqAddr, void *retAddr);
extern OSStatus OTUnbind(void *ep);
extern int32_t OTLook(void *ep);
extern OSStatus OTListen(void *ep, void *call);
extern OSStatus OTAccept(void *listener, void *worker, void *call);
extern OSStatus OTConnect(void *ep, void *sndCall, void *rcvCall);
extern OSStatus OTRcvConnect(void *ep, void *call);
extern int32_t OTSnd(void *ep, void *buf, uint32_t nbytes, uint32_t flags);
extern int32_t OTRcv(void *ep, void *buf, uint32_t nbytes, uint32_t *flags);
extern OSStatus OTSndOrderlyDisconnect(void *ep);
extern OSStatus OTRcvOrderlyDisconnect(void *ep);
extern OSStatus OTSndDisconnect(void *ep, void *call);
extern OSStatus OTRcvDisconnect(void *ep, void *call);
extern uint8_t OTIsSynchronous(void *ref);
extern uint8_t OTIsBlocking(void *ref);
extern void *OTCreateConfiguration(const char *path);                    /* OTClientUtilLib */
extern void OTDestroyConfiguration(void *config);

typedef struct { uint32_t maxlen, len; uint8_t *buf; } NetBuf;
typedef struct { NetBuf addr; uint32_t qlen; } BindRec;
typedef struct { NetBuf addr, opt, udata; int32_t sequence; } CallRec;
typedef struct { int32_t addr, options, tsdu, etsdu, connect, discon; uint32_t servtype, flags; } EndpointInfoRec;

enum {
    EV_LISTEN = 0x0001, EV_CONNECT = 0x0002, EV_DATA = 0x0004, EV_DISCONNECT = 0x0010, EV_ORDREL = 0x0080,
    kNoData = -3162, kLook = -3158, kFlow = -3161,
    kN = 1000, kPort = 4711, kTimeoutTicks = 60 * 25
};

static const uint32_t kWaitSeconds = 5u;
static uint32_t gPort = kPort;           /* the port connection()/bind_one() use (ROUND 3: one per phase/pair) */
static int gAnyFail;                     /* ROUND 3: any phase failed (gFailed is reset per phase) */
static char gLine[200];
static uint32_t gLen;

static void put(const char *s)
{
    while (*s && gLen < sizeof gLine - 1)
        gLine[gLen++] = *s++;
}
static void put_signed(long v)
{
    char d[12];
    int n = 0;
    unsigned long u;
    if (v < 0) { put("-"); u = 0ul - (unsigned long)v; } else { u = (unsigned long)v; }
    do { d[n++] = (char)('0' + u % 10ul); u /= 10ul; } while (u && n < 11);
    while (n && gLen < sizeof gLine - 1)
        gLine[gLen++] = d[--n];
    gLine[gLen] = '\0';
}
static void put_hex(uint32_t v)
{
    int i;
    put("0x");
    for (i = 28; i >= 0; i -= 4) {
        char c[2];
        c[0] = "0123456789abcdef"[(v >> i) & 15u];
        c[1] = '\0';
        put(c);
    }
}
static void begin(const char *s) { gLen = 0; put("NETPROBE: "); put(s); }
static void emit(void) { gLine[gLen] = '\0'; dprintf(0, gLine); }

/* ROUND 11: the module's default is "TCP/IP must be ON" (shared core): this program switches it on for the 127.0.0.1 loop with the private ioctl (no lower stream, nothing leaves
 * the machine) and keeps the control stream open until it ends. */
extern void *OTStreamOpen(const char *name, uint32_t flags, OSStatus *err);                    /* OTNativeClientLib */
extern OSStatus OTStreamIoctl(void *s, uint32_t cmd, void *data);
static void *gTcpipOn;
static void tcpip_on(void)
{
    OSStatus e = 0;
    gTcpipOn = OTStreamOpen("rawip", 0, &e);
    begin("TCP/IP on: control stream rawip="); put_hex((uint32_t)(uintptr_t)gTcpipOn); put(" err="); put_signed(e); emit();
    if (gTcpipOn == 0 || e != 0) return;
    e = OTStreamIoctl(gTcpipOn, 0x4F01u, 0);
    begin("TCP/IP on: ioctl ON -> "); put_signed(e); emit();
}
static void say(const char *s) { begin(s); emit(); }

static void wait_ticks(uint32_t ticks)
{
    EventRecord ev;
    uint32_t t0 = TickCount();
    while (TickCount() - t0 < ticks)
        (void)WaitNextEvent(0, &ev, 6, 0);
}

static int gFailed;
static const char *gFailStep;
static void fail(const char *step, long v)
{
    gAnyFail = 1;
    if (!gFailed) {
        gFailed = 1;
        gFailStep = step;
        begin("FAIL at ");
        put(step);
        put(" value=");
        put_signed(v);
        emit();
    }
}

static void inet_addr(uint8_t *p, uint32_t ip, uint32_t port)       /* InetAddress: AF_INET 2 (16 bit), port (16), host (32), 8 unused: big endian */
{
    int i;
    for (i = 0; i < 16; i++)
        p[i] = 0;
    p[0] = 0; p[1] = 2; p[2] = (uint8_t)(port >> 8); p[3] = (uint8_t)port;
    p[4] = (uint8_t)(ip >> 24); p[5] = (uint8_t)(ip >> 16); p[6] = (uint8_t)(ip >> 8); p[7] = (uint8_t)ip;
}

/* poll OTLook(ep) until (look & mask) or the timeout; returns the look value (0 on timeout) */
static int32_t wait_look(void *ep, int32_t mask, const char *what)
{
    uint32_t t0 = TickCount();
    int32_t l = 0;
    while (TickCount() - t0 < (uint32_t)kTimeoutTicks) {
        l = OTLook(ep);
        if (l < 0 || (l & mask))
            break;
        wait_ticks(6);
    }
    begin("OTLook ");
    put(what);
    put(" = ");
    put_signed(l);
    put(" after ");
    put_signed((long)(TickCount() - t0));
    put(" ticks");
    emit();
    return l;
}

static void pattern(uint8_t *b, uint32_t n, uint32_t seed)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        b[i] = (uint8_t)(((i * 131u + seed) ^ (i >> 5)) & 0xFFu);
}
static uint32_t sum(const uint8_t *b, uint32_t n)
{
    uint32_t i, s = 0;
    for (i = 0; i < n; i++)
        s = s * 31u + b[i];
    return s;
}

static uint8_t gTxA[kN], gTxB[kN], gRx[kN + 64];

/* read exactly kN bytes with OTRcv (polling OTLook for T_DATA between calls) */
static int recv_all(void *ep, const char *who, uint32_t want_sum)
{
    uint32_t got = 0, fl = 0, t0 = TickCount();
    int tries = 0;
    while (got < (uint32_t)kN && TickCount() - t0 < (uint32_t)kTimeoutTicks) {
        int32_t r = OTRcv(ep, gRx + got, (uint32_t)kN + 64u - got, &fl);
        if (tries < 4 || r > 0) {
            begin(who);
            put(" OTRcv result=");
            put_signed(r);
            put(" got=");
            put_signed((long)got);
            put(" flags=");
            put_hex(fl);
            emit();
        }
        tries++;
        if (r > 0)
            got += (uint32_t)r;
        else if (r == kNoData)
            wait_ticks(6);
        else
            return -1;
    }
    begin(who);
    put(" received ");
    put_signed((long)got);
    put(" bytes, sum ");
    put(sum(gRx, got) == want_sum ? "OK" : "WRONG");
    emit();
    return (got == (uint32_t)kN && sum(gRx, got) == want_sum) ? 0 : -2;
}

static int send_all(void *ep, const char *who, const uint8_t *buf)
{
    uint32_t sent = 0, t0 = TickCount();
    while (sent < (uint32_t)kN && TickCount() - t0 < (uint32_t)kTimeoutTicks) {
        int32_t r = OTSnd(ep, (void *)(buf + sent), (uint32_t)kN - sent, 0);
        begin(who);
        put(" OTSnd result=");
        put_signed(r);
        put(" sent=");
        put_signed((long)sent);
        emit();
        if (r > 0)
            sent += (uint32_t)r;
        else if (r == kFlow || r == kNoData)
            wait_ticks(6);
        else
            return -1;
    }
    return sent == (uint32_t)kN ? 0 : -2;
}

/* one full connection: client C, listener L, worker W (W == L: the listener accepts onto itself). quiet = fewer log lines. */
static void connection(void *L, void *C, void *W, int quiet)
{
    CallRec call, lcall;
    static uint8_t caddr[16], laddr[16], rbuf[16];
    OSStatus r;
    int32_t l;
    uint32_t i, t0;
    int listened = 0, accepted = 0, connected = 0;

    inet_addr(caddr, 0x7F000001u, gPort);
    call.addr.maxlen = 16; call.addr.len = 16; call.addr.buf = caddr;
    call.opt.maxlen = call.opt.len = 0; call.opt.buf = NULL;
    call.udata.maxlen = call.udata.len = 0; call.udata.buf = NULL;
    call.sequence = 0;
    say("calling OTConnect(C, 127.0.0.1:4711)");
    r = OTConnect(C, &call, NULL);
    begin("OTConnect result=");
    put_signed(r);
    put(r == kNoData ? " (kOTNoDataErr: started, poll for T_CONNECT)" : "");
    emit();
    if (r != 0 && r != kNoData) { fail("OTConnect", r); return; }
    if (r == 0)
        connected = 1;                      /* established at once: there is no T_CONNECT to read */

    t0 = TickCount();
    while (TickCount() - t0 < (uint32_t)kTimeoutTicks && !(accepted && connected)) {
        l = OTLook(L);
        if (!listened && l > 0 && (l & EV_LISTEN)) {
            lcall.addr.maxlen = 16; lcall.addr.len = 0; lcall.addr.buf = laddr;
            lcall.opt.maxlen = 0; lcall.opt.len = 0; lcall.opt.buf = NULL;
            lcall.udata.maxlen = 0; lcall.udata.len = 0; lcall.udata.buf = NULL;
            lcall.sequence = 0;
            say("L: T_LISTEN seen, calling OTListen");
            r = OTListen(L, &lcall);
            begin("OTListen result=");
            put_signed(r);
            put(" sequence=");
            put_signed(lcall.sequence);
            put(" addr.len=");
            put_signed((long)lcall.addr.len);
            emit();
            if (r != 0) { fail("OTListen", r); return; }
            listened = 1;
            begin("calling OTAccept(L, ");
            put(W == L ? "L itself" : "worker W");
            put(")");
            emit();
            r = OTAccept(L, W, &lcall);
            begin("OTAccept result=");
            put_signed(r);
            emit();
            if (r != 0 && r != kNoData) { fail("OTAccept", r); return; }
            accepted = 1;
        }
        if (!connected) {
            int32_t lc = OTLook(C);
            if (lc > 0 && (lc & EV_CONNECT)) {
                CallRec rc;
                rc.addr.maxlen = 16; rc.addr.len = 0; rc.addr.buf = rbuf;
                rc.opt.maxlen = rc.opt.len = 0; rc.opt.buf = NULL;
                rc.udata.maxlen = rc.udata.len = 0; rc.udata.buf = NULL;
                rc.sequence = 0;
                begin("C: T_CONNECT seen, OTLook=");
                put_signed(lc);
                put(", calling OTRcvConnect");
                emit();
                r = OTRcvConnect(C, &rc);
                begin("OTRcvConnect result=");
                put_signed(r);
                emit();
                if (r != 0) { fail("OTRcvConnect", r); return; }
                connected = 1;
            } else if (lc < 0) {
                fail("OTLook(C)", lc);
                return;
            }
        }
        if (!(accepted && connected))
            wait_ticks(6);
    }
    if (!(accepted && connected)) { fail("connect/accept timeout", (accepted << 1) | connected); return; }
    begin("connection up: state L=");
    put_signed(OTGetEndpointState(W));
    put(" C=");
    put_signed(OTGetEndpointState(C));
    emit();

    if (quiet)
        return;
    say("C: sending 1000 bytes");
    if (send_all(C, "C", gTxA) != 0) { fail("C OTSnd", 0); return; }
    if (recv_all(W, "W", sum(gTxA, kN)) != 0) { fail("W OTRcv", 0); return; }
    say("W: sending 1000 bytes back");
    if (send_all(W, "W", gTxB) != 0) { fail("W OTSnd", 0); return; }
    if (recv_all(C, "C", sum(gTxB, kN)) != 0) { fail("C OTRcv", 0); return; }

    say("C: calling OTSndOrderlyDisconnect");
    r = OTSndOrderlyDisconnect(C);
    begin("OTSndOrderlyDisconnect(C) result=");
    put_signed(r);
    emit();
    if (r != 0) { fail("C OTSndOrderlyDisconnect", r); return; }
    l = wait_look(W, EV_ORDREL | EV_DISCONNECT, "W after C's release");
    if (l <= 0 || !(l & EV_ORDREL)) { fail("W T_ORDREL", l); return; }
    r = OTRcvOrderlyDisconnect(W);
    begin("OTRcvOrderlyDisconnect(W) result=");
    put_signed(r);
    emit();
    if (r != 0) { fail("W OTRcvOrderlyDisconnect", r); return; }
    r = OTSndOrderlyDisconnect(W);
    begin("OTSndOrderlyDisconnect(W) result=");
    put_signed(r);
    emit();
    if (r != 0) { fail("W OTSndOrderlyDisconnect", r); return; }
    l = wait_look(C, EV_ORDREL | EV_DISCONNECT, "C after W's release");
    if (l <= 0 || !(l & EV_ORDREL)) { fail("C T_ORDREL", l); return; }
    r = OTRcvOrderlyDisconnect(C);
    begin("OTRcvOrderlyDisconnect(C) result=");
    put_signed(r);
    emit();
    if (r != 0) { fail("C OTRcvOrderlyDisconnect", r); return; }
    (void)i;
}

/* ---- ROUND 4: every endpoint a phase opens is REGISTERED (open_tcp / open_udp) and removed when the program closes it (close_ep); whatever is still registered at the
 * end of a phase (also after a failure) is closed by phase_cleanup, so one failing phase does not make the following ones fail for lack of endpoints ---- */
enum { kRegMax = 64 };
static struct { void *ep; const char *tag; } gReg[kRegMax];
static unsigned gRegN, gRegOverflow;
static void reg_add(void *ep, const char *tag)
{
    if (gRegN < (unsigned)kRegMax) { gReg[gRegN].ep = ep; gReg[gRegN].tag = tag; gRegN++; }
    else gRegOverflow++;
}
static void reg_del(void *ep)
{
    unsigned i;
    for (i = 0; i < gRegN; i++)
        if (gReg[i].ep == ep) {
            gRegN--;
            if (i != gRegN) gReg[i] = gReg[gRegN];          /* order is not needed: the cleanup closes in reverse registration order of what is left */
            return;
        }
}
static OSStatus close_ep(void *ep)
{
    reg_del(ep);
    return OTCloseProvider(ep);
}
/* close what the phase left open: OTUnbind (best effort), OTCloseProvider; one line per endpoint and "phase N cleanup: closed k leftover endpoints" (absent when none) */
static void phase_cleanup(int bit)
{
    unsigned k = 0;
    while (gRegN > 0u) {
        void *ep = gReg[gRegN - 1u].ep;
        const char *tag = gReg[gRegN - 1u].tag;
        OSStatus ru, rc;
        gRegN--;
        ru = OTUnbind(ep);
        rc = OTCloseProvider(ep);
        begin("cleanup: leftover endpoint ");
        put_hex((uint32_t)(uintptr_t)ep);
        put(" (");
        put(tag != NULL ? tag : "?");
        put(") OTUnbind=");
        put_signed(ru);
        put(" OTCloseProvider=");
        put_signed(rc);
        emit();
        k++;
    }
    if (k > 0u) {
        begin("phase ");
        put_signed(bit);
        put(" cleanup: closed ");
        put_signed((long)k);
        put(" leftover endpoints");
        emit();
    }
    if (gRegOverflow > 0u) {
        begin("phase ");
        put_signed(bit);
        put(" cleanup: registry overflow, ");
        put_signed((long)gRegOverflow);
        put(" endpoints were not tracked");
        emit();
        gRegOverflow = 0;
    }
}

static void *open_tcp(const char *tag)
{
    OSStatus err = 12345;
    void *cfg = OTCreateConfiguration("tcp"), *ep;

    begin("OTCreateConfiguration tcp (");
    put(tag);
    put(") cfg=");
    put_hex((uint32_t)(uintptr_t)cfg);
    emit();
    if (cfg == NULL) { fail("OTCreateConfiguration", 0); return NULL; }
    ep = OTOpenEndpoint(cfg, 0, NULL, &err);
    begin("OTOpenEndpoint tcp (");
    put(tag);
    put(") ep=");
    put_hex((uint32_t)(uintptr_t)ep);
    put(" err=");
    put_signed(err);
    emit();
    if (ep == NULL) fail("OTOpenEndpoint", err);
    else reg_add(ep, tag);
    return ep;
}

static void bind_one(void *ep, const char *tag, int server)
{
    BindRec req, ret;
    static uint8_t a1[16], a2[16], a3[16];
    OSStatus r;
    uint8_t *ab = server ? a1 : a2;

    ret.addr.maxlen = 16; ret.addr.len = 0; ret.addr.buf = a3; ret.qlen = 0;
    begin("calling OTBind ");
    put(tag);
    emit();
    if (server) {
        inet_addr(ab, 0x7F000001u, gPort);
        req.addr.maxlen = 16; req.addr.len = 16; req.addr.buf = ab; req.qlen = 1;
        r = OTBind(ep, &req, &ret);
    } else {
        r = OTBind(ep, NULL, &ret);
    }
    begin("OTBind ");
    put(tag);
    put(" result=");
    put_signed(r);
    put(" ret.addr.len=");
    put_signed((long)ret.addr.len);
    put(" port=");
    put_signed(ret.addr.len >= 4 ? (long)(((uint32_t)a3[2] << 8) | a3[3]) : -1);
    put(" qlen=");
    put_signed((long)ret.qlen);
    put(" state=");
    put_signed(OTGetEndpointState(ep));
    emit();
    if (r != 0) fail("OTBind", r);
}

static void close_unbind(void *ep, const char *tag)
{
    OSStatus r;
    int32_t l = OTLook(ep);

    if (l > 0 && (l & EV_DATA)) {
        uint8_t junk[64];
        uint32_t fl = 0;
        (void)OTRcv(ep, junk, sizeof junk, &fl);
    }
    r = OTUnbind(ep);
    begin("OTUnbind ");
    put(tag);
    put(" result=");
    put_signed(r);
    put(" look=");
    put_signed(l);
    emit();
    r = close_ep(ep);
    begin("OTCloseProvider ");
    put(tag);
    put(" result=");
    put_signed(r);
    emit();
}

static uint32_t gQD[52];
static void init_toolbox(void)
{
    InitGraf((uint8_t *)gQD + 202);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    FlushEvents(0xFFFFu, 0);
}

/* =====================================================================================================================
 * ROUND 3: more phases. Each has a bit in NETLOOP_PHASES (compile-time mask, default all; otmod.mk NETLOOP_PHASES=<n>), so a failing one can be
 * run alone. A phase starts with gFailed = 0; the overall result is "FAIL" if any phase failed (gAnyFail). PASS lines: "PHASE <n> (<name>) PASS".
 * ===================================================================================================================== */
extern OSStatus OTSetSynchronous(void *ref);                              /* OTClientLib */
extern OSStatus OTSetAsynchronous(void *ref);
extern OSStatus OTSetBlocking(void *ref);
extern OSStatus OTSetNonBlocking(void *ref);
extern OSStatus OTInstallNotifier(void *ref, void *proc, void *ctx);
extern OSStatus OTSndUData(void *ep, void *udata);
extern OSStatus OTRcvUData(void *ep, void *udata, uint32_t *flags);
extern OSStatus OTRcvUDErr(void *ep, void *uderr);

typedef struct { NetBuf addr, opt, udata; } UDataRec;
typedef struct { NetBuf addr, opt; int32_t error; } UDErrRec;
typedef struct { NetBuf udata; int32_t reason; int32_t sequence; } DiscRec;

enum {
    PH_1 = 1, PH_2 = 2, PH_BULK = 4, PH_PAIRS = 8, PH_REFUSED = 16, PH_ABORT = 32, PH_PENDING = 64, PH_SYNC = 128, PH_ASYNC = 256,
    PH_CYCLES = 512, PH_UDP = 1024, PH_CLOSELAB = 2048, PH_ALL = 0xFFFF, PH_DEFAULT = 0xF7FF,       /* the default mask has everything but the close lab */
    EV_UDERR = 0x0040,
    kStUnbnd = 1, kStIdle = 2
};
#ifndef NETLOOP_PHASES
#define NETLOOP_PHASES PH_DEFAULT
#endif
#ifndef NETLOOP_CLOSELAB_VARIANTS
#define NETLOOP_CLOSELAB_VARIANTS 0x7F        /* bit (k-1) = variant Vk of the close lab (V1..V7) */
#endif
#ifndef NETLOOP_CLOSELAB_ROUNDS
#define NETLOOP_CLOSELAB_ROUNDS 3
#endif
#ifndef NETLOOP_BULK
#define NETLOOP_BULK 1048576u               /* bytes each way in the bulk phase */
#endif
#ifndef NETLOOP_PAIR_BYTES
#define NETLOOP_PAIR_BYTES 65536u           /* bytes each way per pair in the pairs phase */
#endif
#ifndef NETLOOP_FINAL_WAIT
#define NETLOOP_FINAL_WAIT 20u              /* seconds of waiting after everything is closed (the module must show NO tick after its last close) */
#endif
#ifndef NETLOOP_CYCLES
#define NETLOOP_CYCLES 50u
#endif
#define kBulkTimeout (60u * 600u)           /* 10 minutes of ticks for the bulk transfers */

static int phase_begin(int bit, const char *name)
{
    if (!(NETLOOP_PHASES & bit)) return 0;
    gFailed = 0;
    begin("PHASE ");
    put_signed(bit);
    put(" (");
    put(name);
    put(") start");
    emit();
    return 1;
}
static void phase_end(int bit, const char *name)
{
    phase_cleanup(bit);                      /* ROUND 4: close what the phase left open (also after a failure) */
    begin("PHASE ");
    put_signed(bit);
    put(" (");
    put(name);
    put(") ");
    put(gFailed ? "FAIL" : "PASS");
    emit();
}

/* the byte at stream position i of a stream with the given seed */
static uint8_t gen(uint32_t i, uint32_t seed) { return (uint8_t)(((i * 131u + seed) ^ (i >> 5) ^ (i >> 13)) & 0xFFu); }

/* one direction of one connection */
typedef struct { void *from, *to; uint32_t seed, total, sent, rcvd, bad, stalls; } Dir;
typedef struct { void *l, *c, *w; Dir ab, ba; } Pair;
static uint8_t gChunk[2048];

/* returns 1 if progress was made, <0 on error */
static int dir_step(Dir *d)
{
    int progress = 0;
    int32_t r;
    uint32_t fl = 0, n, i;
    if (d->sent < d->total) {
        n = d->total - d->sent;
        if (n > 1460u) n = 1460u;
        for (i = 0; i < n; i++) gChunk[i] = gen(d->sent + i, d->seed);
        r = OTSnd(d->from, gChunk, n, 0);
        if (r > 0) { d->sent += (uint32_t)r; progress = 1; }
        else if (r == kFlow || r == kNoData) d->stalls++;
        else return -1;
    }
    r = OTRcv(d->to, gChunk, 2048u, &fl);
    if (r > 0) {
        for (i = 0; i < (uint32_t)r; i++)
            if (gChunk[i] != gen(d->rcvd + i, d->seed)) d->bad++;
        d->rcvd += (uint32_t)r;
        progress = 1;
    } else if (r != kNoData) {
        return -2;
    }
    return progress;
}
static int dir_done(const Dir *d) { return d->sent >= d->total && d->rcvd >= d->total; }

/* move all directions of np pairs until done or timeout; logs one progress line per 128 KB (of the total) */
static int transfer(Pair *p, unsigned np, const char *what)
{
    uint32_t t0 = TickCount(), moved_log = 0, moved;
    unsigned k;
    for (;;) {
        int all = 1, prog = 0;
        for (k = 0; k < np; k++) {
            Dir *dd[2];
            unsigned j;
            dd[0] = &p[k].ab; dd[1] = &p[k].ba;
            for (j = 0; j < 2; j++) {
                int r;
                if (dir_done(dd[j])) continue;
                r = dir_step(dd[j]);
                if (r < 0) {
                    begin(what);
                    put(" transfer error ");
                    put_signed(r);
                    put(" pair ");
                    put_signed((long)k);
                    put(" dir ");
                    put_signed((long)j);
                    put(" sent=");
                    put_signed((long)dd[j]->sent);
                    put(" rcvd=");
                    put_signed((long)dd[j]->rcvd);
                    emit();
                    fail("transfer", r);
                    return -1;
                }
                if (r > 0) prog = 1;
                if (!dir_done(dd[j])) all = 0;
            }
        }
        moved = 0;
        for (k = 0; k < np; k++) moved += p[k].ab.rcvd + p[k].ba.rcvd;
        if (moved - moved_log >= 131072u) {
            moved_log = moved;
            begin(what);
            put(" progress: ");
            put_signed((long)(moved / 1024u));
            put(" KB received, ");
            put_signed((long)((TickCount() - t0) / 60u));
            put(" s");
            emit();
        }
        if (all) break;
        if (TickCount() - t0 > kBulkTimeout) {
            begin(what);
            put(" TIMEOUT after ");
            put_signed((long)((TickCount() - t0) / 60u));
            put(" s, received ");
            put_signed((long)moved);
            emit();
            fail("transfer timeout", (long)moved);
            return -1;
        }
        if (!prog) wait_ticks(1);
    }
    {
        uint32_t bad = 0, stalls = 0;
        for (k = 0; k < np; k++) { bad += p[k].ab.bad + p[k].ba.bad; stalls += p[k].ab.stalls + p[k].ba.stalls; }
        begin(what);
        put(" done: ");
        put_signed((long)moved);
        put(" bytes in ");
        put_signed((long)(TickCount() - t0));
        put(" ticks, wrong bytes ");
        put_signed((long)bad);
        put(", flow-control stalls ");
        put_signed((long)stalls);
        emit();
        if (bad != 0u) { fail("byte compare", (long)bad); return -1; }
    }
    return 0;
}

/* opens L/C/W on port, connects (quiet: no data). Returns 0 on success. */
static int pair_up(Pair *p, uint32_t port, const char *tag)
{
    p->l = p->c = p->w = NULL;
    gPort = port;
    p->l = open_tcp(tag);
    p->c = gFailed ? NULL : open_tcp(tag);
    p->w = gFailed ? NULL : open_tcp(tag);
    if (!p->l || !p->c || !p->w) return -1;
    bind_one(p->l, tag, 1);
    bind_one(p->c, tag, 0);
    bind_one(p->w, tag, 0);
    if (gFailed) return -1;
    connection(p->l, p->c, p->w, 1);
    return gFailed ? -1 : 0;
}
static void pair_down(Pair *p, const char *tag, int order_lwc)
{
    if (order_lwc) {
        if (p->l) close_unbind(p->l, tag);
        if (p->w) close_unbind(p->w, tag);
        if (p->c) close_unbind(p->c, tag);
    } else {
        if (p->c) close_unbind(p->c, tag);
        if (p->w) close_unbind(p->w, tag);
        if (p->l) close_unbind(p->l, tag);
    }
    p->l = p->c = p->w = NULL;
}
/* orderly release both ways, data all read */
static void pair_release(Pair *p)
{
    OSStatus r;
    int32_t l;
    r = OTSndOrderlyDisconnect(p->c);
    if (r != 0) { fail("pair C OTSndOrderlyDisconnect", r); return; }
    l = wait_look(p->w, EV_ORDREL | EV_DISCONNECT, "W after C's release");
    if (l <= 0 || !(l & EV_ORDREL)) { fail("pair W T_ORDREL", l); return; }
    r = OTRcvOrderlyDisconnect(p->w);
    if (r != 0) { fail("pair W OTRcvOrderlyDisconnect", r); return; }
    r = OTSndOrderlyDisconnect(p->w);
    if (r != 0) { fail("pair W OTSndOrderlyDisconnect", r); return; }
    l = wait_look(p->c, EV_ORDREL | EV_DISCONNECT, "C after W's release");
    if (l <= 0 || !(l & EV_ORDREL)) { fail("pair C T_ORDREL", l); return; }
    r = OTRcvOrderlyDisconnect(p->c);
    if (r != 0) fail("pair C OTRcvOrderlyDisconnect", r);
}
static void dirs_init(Pair *p, uint32_t n, uint32_t seed)
{
    Dir z;
    z.from = z.to = NULL; z.seed = 0; z.total = z.sent = z.rcvd = z.bad = z.stalls = 0;
    p->ab = z; p->ba = z;
    p->ab.from = p->c; p->ab.to = p->w; p->ab.seed = seed; p->ab.total = n;
    p->ba.from = p->w; p->ba.to = p->c; p->ba.seed = seed + 40u; p->ba.total = n;
}

/* ---- phase 3: bulk ---- */
static void phase_bulk(void)
{
    Pair p;
    if (!phase_begin(PH_BULK, "1 MiB each way at once")) return;
    if (pair_up(&p, 4750u, "bulk") == 0) {
        dirs_init(&p, NETLOOP_BULK, 11u);
        if (transfer(&p, 1, "bulk") == 0) pair_release(&p);
    }
    pair_down(&p, "bulk", 0);
    phase_end(PH_BULK, "1 MiB each way at once");
}

/* ---- phase 4: four pairs at once ---- */
static void phase_pairs(void)
{
    Pair p[4];
    unsigned k, up = 0;
    if (!phase_begin(PH_PAIRS, "4 interleaved connection pairs")) return;
    for (k = 0; k < 4u && !gFailed; k++) {
        if (pair_up(&p[k], 4760u + k, "pair") == 0) up++;
    }
    begin("pairs up: ");
    put_signed((long)up);
    put(" of 4");
    emit();
    if (up == 4u) {
        for (k = 0; k < 4u; k++) dirs_init(&p[k], NETLOOP_PAIR_BYTES, 21u + 7u * k);
        if (transfer(p, 4, "pairs") == 0)
            for (k = 0; k < 4u && !gFailed; k++) pair_release(&p[k]);
    }
    for (k = 0; k < up + 1u && k < 4u; k++) pair_down(&p[k], "pair", 1);      /* closed L, W, C: the other order than the bulk phase */
    phase_end(PH_PAIRS, "4 interleaved connection pairs");
}

/* ---- phase 5: connection refused ---- */
static void phase_refused(void)
{
    void *c;
    DiscRec dr;
    int k;
    if (!phase_begin(PH_REFUSED, "connection refused")) return;
    gPort = 4799u;
    c = open_tcp("refused C");
    if (c) {
        bind_one(c, "refused C (any)", 0);
        for (k = 0; k < 3 && !gFailed; k++) {
            CallRec call;
            static uint8_t addr[16];
            OSStatus r;
            int32_t l;
            inet_addr(addr, 0x7F000001u, 4799u);
            call.addr.maxlen = 16; call.addr.len = 16; call.addr.buf = addr;
            call.opt.maxlen = call.opt.len = 0; call.opt.buf = NULL;
            call.udata.maxlen = call.udata.len = 0; call.udata.buf = NULL;
            call.sequence = 0;
            r = OTConnect(c, &call, NULL);
            begin("refused: OTConnect result=");
            put_signed(r);
            emit();
            if (r != kNoData && r != kLook) { fail("refused OTConnect", r); break; }
            l = wait_look(c, EV_DISCONNECT | EV_CONNECT, "C after connect to a closed port");
            if (l <= 0 || !(l & EV_DISCONNECT)) { fail("refused T_DISCONNECT", l); break; }
            dr.udata.maxlen = dr.udata.len = 0; dr.udata.buf = NULL; dr.reason = 12345; dr.sequence = 12345;
            r = OTRcvDisconnect(c, &dr);
            begin("refused: OTRcvDisconnect result=");
            put_signed(r);
            put(" reason=");
            put_signed(dr.reason);
            put(" (expected -3260 kECONNREFUSEDErr, HYPOTHESIS: OT error = -3199 - errno 61) state=");
            put_signed(OTGetEndpointState(c));
            emit();
            if (r != 0) { fail("refused OTRcvDisconnect", r); break; }
            if (OTGetEndpointState(c) != kStIdle) { fail("refused state", OTGetEndpointState(c)); break; }
        }
        close_unbind(c, "refused C");
    }
    phase_end(PH_REFUSED, "connection refused");
}

/* ---- phase 6: abortive disconnect, both ways ---- */
static void phase_abort(void)
{
    int dir;
    if (!phase_begin(PH_ABORT, "abortive disconnect both ways")) return;
    for (dir = 0; dir < 2 && !gFailed; dir++) {
        Pair p;
        void *x, *y;
        Dir d;
        DiscRec dr;
        OSStatus r;
        int32_t l;
        begin("abort: the ");
        put(dir == 0 ? "client" : "worker");
        put(" aborts, data unread on both sides");
        emit();
        if (pair_up(&p, 4770u + (uint32_t)dir, "abort") == 0) {
            x = dir == 0 ? p.c : p.w; y = dir == 0 ? p.w : p.c;
            dirs_init(&p, 400u, 5u);
            d = p.ab;
            (void)d;
            { uint32_t i; for (i = 0; i < 400u; i++) gChunk[i] = gen(i, 9u);
              (void)OTSnd(p.c, gChunk, 400u, 0); (void)OTSnd(p.w, gChunk, 400u, 0); }
            wait_ticks(30);
            r = OTSndDisconnect(x, NULL);
            begin("abort: OTSndDisconnect result=");
            put_signed(r);
            put(" state=");
            put_signed(OTGetEndpointState(x));
            emit();
            if (r != 0) { fail("OTSndDisconnect", r); }
            else {
                l = wait_look(y, EV_DISCONNECT, "peer after the abort");
                if (l <= 0 || !(l & EV_DISCONNECT)) { fail("peer T_DISCONNECT", l); }
                else {
                    dr.udata.maxlen = dr.udata.len = 0; dr.udata.buf = NULL; dr.reason = 12345; dr.sequence = 0;
                    r = OTRcvDisconnect(y, &dr);
                    begin("abort: peer OTRcvDisconnect result=");
                    put_signed(r);
                    put(" reason=");
                    put_signed(dr.reason);
                    put(" state x=");
                    put_signed(OTGetEndpointState(x));
                    put(" y=");
                    put_signed(OTGetEndpointState(y));
                    emit();
                    if (r != 0) fail("peer OTRcvDisconnect", r);
                    else if (OTGetEndpointState(x) != kStIdle || OTGetEndpointState(y) != kStIdle) fail("abort states", OTGetEndpointState(y));
                }
            }
        }
        pair_down(&p, "abort", 0);
    }
    phase_end(PH_ABORT, "abortive disconnect both ways");
}

/* ---- ROUND 4: wait until a TCP port can be bound again (the old listener's close may take OT a while; kOTAddressBusyErr -3172 in the meantime). One probe endpoint,
 * OTBind retried once per second for at most 40 s (the clock is TickCount, 60 per second); one log line per 5 s; a final line says how long it took since `t_closed`
 * (the tick when the old listener's OTCloseProvider returned).  Returns 0 = free, -1 = still busy after 40 s or the probe could not be opened (fail() is called). ---- */
enum { kAddrBusy = -3172, kPortWaitTicks = 40 * 60 };
static OSStatus try_bind_port(void *ep, uint32_t port)
{
    BindRec req, ret;
    static uint8_t qa[16], qr[16];
    inet_addr(qa, 0x7F000001u, port);
    req.addr.maxlen = 16; req.addr.len = 16; req.addr.buf = qa; req.qlen = 1;
    ret.addr.maxlen = 16; ret.addr.len = 0; ret.addr.buf = qr; ret.qlen = 0;
    return OTBind(ep, &req, &ret);
}
static int wait_port_free(uint32_t port, uint32_t t_closed, const char *tag)
{
    void *probe = open_tcp("port probe");
    uint32_t t0 = TickCount(), next_log = 5u * 60u;
    OSStatus r = 0;
    int ok = 0;
    if (probe == NULL) return -1;
    for (;;) {
        uint32_t el = TickCount() - t0;
        r = try_bind_port(probe, port);
        if (r == 0) { ok = 1; break; }
        if (r != kAddrBusy) break;                                   /* another error: not a matter of waiting */
        if (el >= (uint32_t)kPortWaitTicks) break;
        if (el >= next_log) {
            begin(tag);
            put(": port ");
            put_signed((long)port);
            put(" still busy (OTBind -3172) ");
            put_signed((long)(el / 60u));
            put(" s after the first try, ");
            put_signed((long)((TickCount() - t_closed) / 60u));
            put(" s after the old listener's OTCloseProvider");
            emit();
            next_log += 5u * 60u;
        }
        wait_ticks(60);
    }
    {
        uint32_t since = TickCount() - t_closed;
        begin(tag);
        if (ok) {
            put(": port ");
            put_signed((long)port);
            put(" free again after ");
            put_signed((long)(since / 60u));
            put(".");
            put_signed((long)((since % 60u) * 10u / 60u));
            put(" s (");
            put_signed((long)since);
            put(" ticks) since the old listener's OTCloseProvider returned");
        } else {
            put(": port ");
            put_signed((long)port);
            put(" NOT free after ");
            put_signed((long)(since / 60u));
            put(" s since the old listener's OTCloseProvider (last OTBind result ");
            put_signed(r);
            put(")");
        }
        emit();
    }
    if (ok) (void)OTUnbind(probe);
    { OSStatus rc = close_ep(probe); begin(tag); put(": probe closed result="); put_signed(rc); emit(); }
    if (!ok) fail("port busy", r);
    return ok ? 0 : -1;
}

/* ---- phase 7: close while data is pending, then the module must still work ---- */
static void phase_pending(void)
{
    Pair p;
    unsigned i;
    uint32_t pushed = 0, t_closed = 0;
    if (!phase_begin(PH_PENDING, "close with pending data")) return;
    if (pair_up(&p, 4780u, "pending") == 0) {
        for (i = 0; i < 16u; i++) {                       /* C sends until flow control; W reads nothing */
            int32_t r;
            uint32_t k;
            for (k = 0; k < 1460u; k++) gChunk[k] = gen(pushed + k, 3u);
            r = OTSnd(p.c, gChunk, 1460u, 0);
            if (r > 0) pushed += (uint32_t)r; else { wait_ticks(3); }
        }
        (void)OTSnd(p.w, gChunk, 1000u, 0);               /* and W has data C never reads */
        begin("pending: C pushed ");
        put_signed((long)pushed);
        put(" bytes, nobody reads; closing all three WITHOUT unbind/disconnect");
        emit();
        wait_ticks(30);
        { OSStatus r = close_ep(p.c); begin("pending: OTCloseProvider C result="); put_signed(r); emit(); }
        { OSStatus r = close_ep(p.w); begin("pending: OTCloseProvider W result="); put_signed(r); emit(); }
        { OSStatus r = close_ep(p.l); begin("pending: OTCloseProvider L result="); put_signed(r); emit(); }
        t_closed = TickCount();
        p.l = p.c = p.w = NULL;
    }
    if (!gFailed) {
        wait_ticks(60);
        if (wait_port_free(4780u, t_closed, "pending") == 0 && pair_up(&p, 4780u, "pending again") == 0) {       /* the same port again */
            dirs_init(&p, 3000u, 5u);
            if (transfer(&p, 1, "pending again") == 0) pair_release(&p);
        }
        pair_down(&p, "pending again", 0);
    }
    phase_end(PH_PENDING, "close with pending data");
}

/* ---- phase 8: blocking (synchronous) mode ---- */
static void phase_sync(void)
{
    Pair p;
    if (!phase_begin(PH_SYNC, "synchronous blocking mode")) return;
    if (pair_up(&p, 4790u, "sync") == 0) {
        OSStatus r1, r2;
        uint32_t i, got, fl = 0;
        int32_t r;
        r1 = OTSetSynchronous(p.c); r2 = OTSetBlocking(p.c);
        begin("sync: C OTSetSynchronous=");
        put_signed(r1);
        put(" OTSetBlocking=");
        put_signed(r2);
        put(" OTIsSynchronous=");
        put_signed(OTIsSynchronous(p.c));
        put(" OTIsBlocking=");
        put_signed(OTIsBlocking(p.c));
        emit();
        r1 = OTSetSynchronous(p.w); r2 = OTSetBlocking(p.w);
        if (r1 != 0 || r2 != 0) fail("OTSetBlocking W", r1 ? r1 : r2);
        else {
            for (i = 0; i < 3000u; i++) gChunk[i % 2048u] = 0;
            say("sync: C OTSnd 1500 bytes (blocking)");
            for (i = 0; i < 1500u; i++) gChunk[i] = gen(i, 61u);
            r = OTSnd(p.c, gChunk, 1500u, 0);
            begin("sync: C OTSnd result=");
            put_signed(r);
            emit();
            if (r != 1500) fail("sync OTSnd", r);
            else {
                say("sync: W OTRcv (blocking)");
                got = 0;
                while (got < 1500u && !gFailed) {
                    r = OTRcv(p.w, gChunk + got, 1500u - got, &fl);
                    begin("sync: W OTRcv result=");
                    put_signed(r);
                    emit();
                    if (r <= 0) { fail("sync OTRcv", r); break; }
                    got += (uint32_t)r;
                }
                for (i = 0; i < got && !gFailed; i++) if (gChunk[i] != gen(i, 61u)) { fail("sync byte compare", (long)i); break; }
                if (!gFailed) {
                    for (i = 0; i < 1000u; i++) gChunk[i] = gen(i, 62u);
                    r = OTSnd(p.w, gChunk, 1000u, 0);
                    if (r != 1000) fail("sync W OTSnd", r);
                    else {
                        got = 0;
                        while (got < 1000u && !gFailed) {
                            r = OTRcv(p.c, gChunk + got, 1000u - got, &fl);
                            if (r <= 0) { fail("sync C OTRcv", r); break; }
                            got += (uint32_t)r;
                        }
                        for (i = 0; i < got && !gFailed; i++) if (gChunk[i] != gen(i, 62u)) { fail("sync C byte compare", (long)i); break; }
                    }
                }
            }
        }
        (void)OTSetNonBlocking(p.c); (void)OTSetNonBlocking(p.w);
        if (!gFailed) pair_release(&p);
    }
    pair_down(&p, "sync", 0);
    phase_end(PH_SYNC, "synchronous blocking mode");
}

/* ---- phase 9: asynchronous mode with a notifier ---- */
static volatile uint32_t gNoteCount, gNoteMask, gNoteFirst[8][2];
void notifier(void *ctx, uint32_t code, int32_t result, void *cookie);
void notifier(void *ctx, uint32_t code, int32_t result, void *cookie)
{
    uint32_t n = gNoteCount;
    (void)ctx; (void)cookie;
    if (n < 8u) { gNoteFirst[n][0] = code; gNoteFirst[n][1] = (uint32_t)result; }
    if (code < 0x10000u) gNoteMask |= code;
    gNoteCount = n + 1u;
}
/* the function pointer lives in a DATA cell: elf2pef (code_pointers mode, tvect_pointers in netloop.json) turns a data pointer to `notifier` into the
 * address of a transition vector, which is what Open Transport calls through. A pointer made by code (lis/addi) would be the raw code address. */
static void *volatile gNotifierPtr = (void *)notifier;
static void phase_async(void)
{
    Pair p;
    if (!phase_begin(PH_ASYNC, "asynchronous mode with notifier")) return;
    gNoteCount = 0; gNoteMask = 0;
    gPort = 4795u;
    p.l = open_tcp("async");
    p.c = gFailed ? NULL : open_tcp("async");
    p.w = gFailed ? NULL : open_tcp("async");
    if (p.l && p.c && p.w) {
        OSStatus r;
        void *e[3];
        int k;
        e[0] = p.l; e[1] = p.c; e[2] = p.w;
        for (k = 0; k < 3; k++) {
            r = OTSetAsynchronous(e[k]);
            if (r == 0) r = OTInstallNotifier(e[k], gNotifierPtr, 0);
            if (r != 0) { fail("OTSetAsynchronous/OTInstallNotifier", r); break; }
        }
        begin("async: OTIsSynchronous(C)=");
        put_signed(OTIsSynchronous(p.c));
        put(" notifier installed on L, C, W");
        emit();
        if (!gFailed) {
            bind_one(p.l, "async L", 1);
            bind_one(p.c, "async C", 0);
            bind_one(p.w, "async W", 0);
        }
        if (!gFailed) connection(p.l, p.c, p.w, 1);
        if (!gFailed) {
            dirs_init(&p, 1000u, 71u);
            if (transfer(&p, 1, "async") == 0) pair_release(&p);
        }
        wait_ticks(30);
        begin("async: notifier calls=");
        put_signed((long)gNoteCount);
        put(" event mask=");
        put_hex(gNoteMask);
        put(" first codes:");
        for (k = 0; k < 8 && (uint32_t)k < gNoteCount; k++) { put(" "); put_hex(gNoteFirst[k][0]); put("/"); put_signed((long)(int32_t)gNoteFirst[k][1]); }
        emit();
        if (!gFailed && gNoteCount == 0u) fail("notifier never called", 0);
    }
    pair_down(&p, "async", 0);
    phase_end(PH_ASYNC, "asynchronous mode with notifier");
}

/* ---- phase 10: N open/bind/close cycles, every 5th with a small connection ---- */
static void phase_cycles(void)
{
    unsigned i;
    if (!phase_begin(PH_CYCLES, "open/close cycles")) return;
    for (i = 0; i < NETLOOP_CYCLES && !gFailed; i++) {
        if (i % 5u == 0u) {
            Pair p;
            if (pair_up(&p, 4800u + i, "cycle") == 0) {
                dirs_init(&p, 700u, 3u + i);
                if (transfer(&p, 1, "cycle") == 0) pair_release(&p);
            }
            pair_down(&p, "cycle", 0);
        } else {
            void *e = open_tcp("cycle");
            if (e) {
                OSStatus r;
                BindRec ret;
                static uint8_t a[16];
                ret.addr.maxlen = 16; ret.addr.len = 0; ret.addr.buf = a; ret.qlen = 0;
                r = OTBind(e, NULL, &ret);
                if (r != 0) fail("cycle OTBind", r);
                r = OTUnbind(e);
                if (r != 0) fail("cycle OTUnbind", r);
                r = close_ep(e);
                if (r != 0) fail("cycle OTCloseProvider", r);
            }
        }
        if (i % 10u == 9u) { begin("cycles done: "); put_signed((long)(i + 1u)); emit(); }
    }
    phase_end(PH_CYCLES, "open/close cycles");
}

/* ---- phase 11: UDP ---- */
static void *open_udp(const char *tag)
{
    OSStatus err = 12345;
    void *cfg = OTCreateConfiguration("udp"), *ep;
    if (cfg == NULL) { fail("OTCreateConfiguration udp", 0); return NULL; }
    ep = OTOpenEndpoint(cfg, 0, NULL, &err);
    begin("OTOpenEndpoint udp (");
    put(tag);
    put(") ep=");
    put_hex((uint32_t)(uintptr_t)ep);
    put(" err=");
    put_signed(err);
    emit();
    if (ep == NULL) fail("OTOpenEndpoint udp", err);
    else reg_add(ep, tag);
    return ep;
}
static int udp_send(void *ep, uint32_t port, const uint8_t *buf, uint32_t n)
{
    static uint8_t a[16];
    UDataRec u;
    inet_addr(a, 0x7F000001u, port);
    u.addr.maxlen = 16; u.addr.len = 16; u.addr.buf = a;
    u.opt.maxlen = u.opt.len = 0; u.opt.buf = NULL;
    u.udata.maxlen = n; u.udata.len = n; u.udata.buf = (uint8_t *)buf;
    return (int)OTSndUData(ep, &u);
}
/* receive one datagram (waits up to ticks); returns its length, -1 nothing, <-1 error */
static int udp_recv(void *ep, uint8_t *buf, uint32_t max, uint32_t ticks, uint32_t *from_port)
{
    static uint8_t a[16];
    UDataRec u;
    uint32_t fl = 0, t0 = TickCount();
    for (;;) {
        OSStatus r;
        u.addr.maxlen = 16; u.addr.len = 0; u.addr.buf = a;
        u.opt.maxlen = u.opt.len = 0; u.opt.buf = NULL;
        u.udata.maxlen = max; u.udata.len = 0; u.udata.buf = buf;
        r = OTRcvUData(ep, &u, &fl);
        if (r == 0) { if (from_port) *from_port = ((uint32_t)a[2] << 8) | a[3]; return (int)u.udata.len; }
        if (r != kNoData) return (r == kLook) ? -3 : -2;
        if (TickCount() - t0 >= ticks) return -1;
        wait_ticks(1);
    }
}
static uint8_t gUbuf[1600], gUrx[1600];
static void phase_udp(void)
{
    static const uint32_t sizes[] = { 1, 2, 3, 7, 8, 63, 64, 65, 127, 128, 255, 256, 511, 512, 513, 1000, 1023, 1024, 1400, 1459, 1460 };
    void *a, *b;
    unsigned i, ok = 0, k, got300 = 0;
    if (!phase_begin(PH_UDP, "udp")) return;
    a = open_udp("U1");
    b = gFailed ? NULL : open_udp("U2");
    if (a && b) {
        OSStatus r;
        BindRec req, ret;
        static uint8_t ab[16], bb[16], rb[16];
        inet_addr(ab, 0x7F000001u, 5101u);
        req.addr.maxlen = 16; req.addr.len = 16; req.addr.buf = ab; req.qlen = 0;
        ret.addr.maxlen = 16; ret.addr.len = 0; ret.addr.buf = rb; ret.qlen = 0;
        r = OTBind(a, &req, &ret);
        if (r != 0) fail("udp bind U1", r);
        ret.addr.maxlen = 16; ret.addr.len = 0; ret.addr.buf = bb; ret.qlen = 0;
        r = OTBind(b, NULL, &ret);
        if (r != 0) fail("udp bind U2", r);
        if (!gFailed) {
            uint32_t bport = ((uint32_t)bb[2] << 8) | bb[3];
            begin("udp: U2 bound to port ");
            put_signed((long)bport);
            emit();
            for (i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
                uint32_t n = sizes[i], j, from = 0;
                int g;
                for (j = 0; j < n; j++) gUbuf[j] = gen(j, 100u + n);
                if (udp_send(b, 5101u, gUbuf, n) != 0) { begin("udp: send failed size "); put_signed((long)n); emit(); continue; }
                g = udp_recv(a, gUrx, sizeof gUrx, 120u, &from);
                if (g != (int)n || from != bport) { begin("udp: size "); put_signed((long)n); put(" got "); put_signed(g); put(" from port "); put_signed((long)from); emit(); continue; }
                for (j = 0; j < n; j++) if (gUrx[j] != gUbuf[j]) break;
                if (j == n) ok++; else { begin("udp: size "); put_signed((long)n); put(" content differs at "); put_signed((long)j); emit(); }
            }
            begin("udp: sizes intact ");
            put_signed((long)ok);
            put(" of ");
            put_signed((long)(sizeof sizes / sizeof sizes[0]));
            put(" (1..1460; the limit is NS_MAX_PAYLOAD 1460, not the Ethernet 1472)");
            emit();
            if (ok != sizeof sizes / sizeof sizes[0]) fail("udp sizes", (long)ok);
            if (!gFailed) {                                    /* many datagrams, drained every 20 */
                for (k = 0; k < 300u; k++) {
                    for (i = 0; i < 100u; i++) gUbuf[i] = (uint8_t)k;
                    gUbuf[0] = (uint8_t)(k >> 8); gUbuf[1] = (uint8_t)k;
                    if (udp_send(b, 5101u, gUbuf, 100u) != 0) fail("udp send 300", (long)k);
                    if (k % 20u == 19u) {
                        int g;
                        while ((g = udp_recv(a, gUrx, sizeof gUrx, 6u, 0)) == 100) got300++;
                    }
                }
                { int g; while ((g = udp_recv(a, gUrx, sizeof gUrx, 30u, 0)) == 100) got300++; }
                begin("udp: 300 datagrams sent, ");
                put_signed((long)got300);
                put(" received");
                emit();
                if (got300 != 300u) fail("udp 300", (long)got300);
            }
            if (!gFailed) {                                    /* closed port: no error comes back (lwIP has no ICMP error path) */
                int32_t l;
                int g;
                if (udp_send(b, 5999u, gUbuf, 100u) != 0) fail("udp send to closed port", 0);
                wait_ticks(60);
                l = OTLook(b);
                begin("udp: after a datagram to a closed port OTLook(U2)=");
                put_signed(l);
                put(" (0 = nothing came back; documented: no port-unreachable)");
                emit();
                if (l != 0) fail("udp closed port", l);
                else if (udp_send(b, 5101u, gUbuf, 100u) != 0 || (g = udp_recv(a, gUrx, sizeof gUrx, 120u, 0)) != 100) fail("udp after closed port", 0);
            }
            if (!gFailed) {                                    /* oversize: T_UDERR to the sender, nothing delivered */
                static const uint32_t big[] = { 1461, 1472, 2000 };
                for (i = 0; i < 3u && !gFailed; i++) {
                    int32_t l;
                    UDErrRec ue;
                    static uint8_t ea[16];
                    int g, sr;
                    sr = udp_send(b, 5101u, gUbuf, big[i] > sizeof gUbuf ? (uint32_t)sizeof gUbuf : big[i]);
                    wait_ticks(60);
                    l = OTLook(b);
                    ue.addr.maxlen = 16; ue.addr.len = 0; ue.addr.buf = ea; ue.opt.maxlen = ue.opt.len = 0; ue.opt.buf = NULL; ue.error = 0;
                    r = (l > 0 && (l & EV_UDERR)) ? OTRcvUDErr(b, &ue) : -1;
                    g = udp_recv(a, gUrx, sizeof gUrx, 6u, 0);
                    begin("udp: ");
                    put_signed((long)big[i]);
                    put(" bytes: OTSndUData=");
                    put_signed((long)sr);
                    put(" OTLook=");
                    put_signed(l);
                    put(" OTRcvUDErr=");
                    put_signed(r);
                    put(" error=");
                    put_signed(ue.error);
                    put(" delivered=");
                    put_signed(g == -1 ? 0 : 1);
                    emit();
                    /* ROUND 7 (net7a, all three machines: OTSndUData of 1461 bytes left OTLook = 0 and nothing delivered): Open Transport checks a datagram
                     * against TSDU_size of T_INFO_ACK (1460) BEFORE it reaches the module, and OTSndUData itself fails with kOTBadDataErr (-3159, STRONGLY SUPPORTED
                     * by the OT documentation; the log of net7a shows no module line for the datagram).  The old expectation (only T_UDERROR_IND) was a guess.
                     * Both are accepted now; whichever happens is printed (OTSndUData=...).  Not accepted: the send succeeding without an UDERR, or a datagram arriving. */
                    if (g != -1) fail("udp oversize delivered", (long)big[i]);
                    else if (sr == -3159) { /* refused by Open Transport itself */ }
                    else if (!(l > 0 && (l & EV_UDERR)) || r != 0) fail("udp oversize", (long)big[i]);
                }
            }
        }
        (void)OTUnbind(a); (void)OTUnbind(b);
    }
    if (a) { OSStatus r = close_ep(a); begin("OTCloseProvider U1 result="); put_signed(r); emit(); }
    if (b) { OSStatus r = close_ep(b); begin("OTCloseProvider U2 result="); put_signed(r); emit(); }
    phase_end(PH_UDP, "udp");
}

/* ---- phase 12 (bit 2048): the CLOSE LAB. OFF in the default mask (dedicated disks, NETLOOP_PHASES=2048).  Question: why does OTCloseProvider return 0 for some endpoints
 * without OT ever calling the module's close (live loop3: L2 of phase 2, C of phase 4, NetQuit's U; 7100: everything after phase 64)?  Each variant Vk runs the phase-2
 * sequence NETLOOP_CLOSELAB_ROUNDS times (default 3): L listens on its own port, C connects, OTAccept(L, W), 100 bytes each way, orderly release both ways, then the
 * closes below, 3 s of waiting after EACH OTCloseProvider.  The module logs "close enter" for every close that reaches it: compare the number of "close enter" lines
 * with the number of "OTCloseProvider X returned" lines of the variant (RUNLIST, ROUND 4).
 *   V1 close order C, W, L (as phase 2)            V2 order L, W, C            V3 order W, C, L
 *   V4 = V1 with OTSetNonBlocking(ep) before each close        V5 = V1 with a 2 s wait between OTUnbind and OTCloseProvider
 *   V6 = V1 WITHOUT OTUnbind                       V7 = a UDP endpoint (after fix C): open, bind, [unbind,] close; rounds 1-2 with OTUnbind, round 3 without
 * NETLOOP_CLOSELAB_VARIANTS selects variants (bit k-1 = Vk), so a disk can be built for one variant if the leaks of earlier variants exhaust the owner quota. ---- */
static void lab_say(int v, int round, const char *what)
{
    begin("closelab V");
    put_signed(v);
    put(" round ");
    put_signed(round);
    put(": ");
    put(what);
    emit();
}
static void lab_close(void *ep, const char *role, int v, int round, int do_unbind, int nonblock, uint32_t wait_after_unbind)
{
    OSStatus r;
    begin("closelab V");
    put_signed(v);
    put(" round ");
    put_signed(round);
    put(": closing ");
    put(role);
    put(" ep=");
    put_hex((uint32_t)(uintptr_t)ep);
    emit();
    if (do_unbind) {
        int32_t l = OTLook(ep);
        if (l > 0 && (l & EV_DATA)) { uint8_t junk[64]; uint32_t fl = 0; (void)OTRcv(ep, junk, sizeof junk, &fl); }
        r = OTUnbind(ep);
        begin("closelab V");
        put_signed(v);
        put(" round ");
        put_signed(round);
        put(": OTUnbind ");
        put(role);
        put(" result=");
        put_signed(r);
        emit();
    }
    if (wait_after_unbind) wait_ticks(wait_after_unbind);
    if (nonblock) {
        r = OTSetNonBlocking(ep);
        begin("closelab V");
        put_signed(v);
        put(" round ");
        put_signed(round);
        put(": OTSetNonBlocking ");
        put(role);
        put(" result=");
        put_signed(r);
        emit();
    }
    r = close_ep(ep);
    wait_ticks(3u * 60u);
    begin("closelab V");
    put_signed(v);
    put(" round ");
    put_signed(round);
    put(": OTCloseProvider ");
    put(role);
    put(" returned ");
    put_signed(r);
    put(", waited 3 s");
    emit();
}
static void lab_round(int v, int round)
{
    Pair p;
    static const char *const order[3][3] = { { "C", "W", "L" }, { "L", "W", "C" }, { "W", "C", "L" } };
    const char *const *o = order[v == 2 ? 1 : (v == 3 ? 2 : 0)];
    int k;
    gFailed = 0;
    lab_say(v, round, "start (L listens, C connects, OTAccept onto W, 100 bytes each way, orderly release)");
    if (pair_up(&p, 4900u + 10u * (uint32_t)v + (uint32_t)round, "closelab") == 0) {
        dirs_init(&p, 100u, 31u + (uint32_t)v);
        if (transfer(&p, 1, "closelab") == 0) pair_release(&p);
    }
    for (k = 0; k < 3; k++) {
        void *ep = o[k][0] == 'C' ? p.c : (o[k][0] == 'W' ? p.w : p.l);
        if (ep == NULL) continue;
        lab_close(ep, o[k], v, round, v != 6, v == 4, v == 5 ? 2u * 60u : 0u);
    }
    p.l = p.c = p.w = NULL;
    phase_cleanup(2048);
}
static void lab_udp_round(int round)
{
    void *u = open_udp("closelab U");
    lab_say(7, round, round < 3 ? "start (udp: open, bind, unbind, close)" : "start (udp: open, bind, close WITHOUT unbind)");
    if (u != NULL) {
        BindRec ret;
        static uint8_t a[16];
        OSStatus r;
        ret.addr.maxlen = 16; ret.addr.len = 0; ret.addr.buf = a; ret.qlen = 0;
        r = OTBind(u, NULL, &ret);
        begin("closelab V7 round ");
        put_signed(round);
        put(": OTBind U result=");
        put_signed(r);
        put(" port=");
        put_signed(ret.addr.len >= 4 ? (long)(((uint32_t)a[2] << 8) | a[3]) : -1);
        emit();
        lab_close(u, "U", 7, round, round < 3, 0, 0u);
    }
    phase_cleanup(2048);
}
static void phase_closelab(void)
{
    int v, r;
    if (!phase_begin(PH_CLOSELAB, "close lab")) return;
    begin("closelab: variants mask ");
    put_hex(NETLOOP_CLOSELAB_VARIANTS);
    put(", rounds ");
    put_signed(NETLOOP_CLOSELAB_ROUNDS);
    emit();
    for (v = 1; v <= 7; v++) {
        if (!(NETLOOP_CLOSELAB_VARIANTS & (1 << (v - 1)))) continue;
        for (r = 1; r <= NETLOOP_CLOSELAB_ROUNDS; r++) {
            if (v == 7) lab_udp_round(r); else lab_round(v, r);
        }
        begin("closelab V");
        put_signed(v);
        put(" finished");
        emit();
    }
    begin("closelab done");
    emit();
    phase_end(PH_CLOSELAB, "close lab");
}

void NetLoopMain(void);
void NetLoopMain(void)
{
    EventRecord ev;
    uint32_t t0 = TickCount();
    OSStatus r;
    void *L, *C, *W;
    EndpointInfoRec info;
    int phase1_ok = 1;

    init_toolbox();
    begin("loop started, phases mask ");
    put_hex(NETLOOP_PHASES);
    emit();
    while (TickCount() - t0 < 60u * kWaitSeconds)
        (void)WaitNextEvent(0, &ev, 60, 0);
    pattern(gTxA, kN, 3);
    pattern(gTxB, kN, 77);

    r = InitOpenTransport();
    tcpip_on();
    begin("InitOpenTransport result=");
    put_signed(r);
    emit();

    if (NETLOOP_PHASES & PH_1) {
        gFailed = 0;
        L = open_tcp("L listener");
        C = gFailed ? NULL : open_tcp("C client");
        if (L == NULL || C == NULL) goto phase2;
        begin("OTIsSynchronous(L)=");
        put_signed(OTIsSynchronous(L));
        put(" OTIsBlocking(L)=");
        put_signed(OTIsBlocking(L));
        emit();
        info.addr = info.options = info.tsdu = info.etsdu = info.connect = info.discon = 12345;
        info.servtype = info.flags = 12345u;
        r = OTGetEndpointInfo(L, &info);
        begin("OTGetEndpointInfo(L) result=");
        put_signed(r);
        put(" addr=");
        put_signed(info.addr);
        put(" options=");
        put_signed(info.options);
        put(" tsdu=");
        put_signed(info.tsdu);
        put(" etsdu=");
        put_signed(info.etsdu);
        put(" connect=");
        put_signed(info.connect);
        put(" discon=");
        put_signed(info.discon);
        put(" servtype=");
        put_signed((long)info.servtype);
        put(" state=");
        put_signed(OTGetEndpointState(L));
        emit();
        bind_one(L, "L (127.0.0.1:4711, qlen 1)", 1);
        bind_one(C, "C (any)", 0);
        if (!gFailed) connection(L, C, L, 0);
        phase1_ok = !gFailed;
        close_unbind(C, "C");
        close_unbind(L, "L");
        phase_cleanup(1);
        begin("PHASE 1 (listener accepts onto itself) ");
        put(phase1_ok ? "PASS" : "FAIL");
        emit();
    }
phase2:
    phase_cleanup(1);                                                   /* phase 1 left endpoints open (it jumped here after a failed open) */
    if ((NETLOOP_PHASES & PH_2) && phase1_ok) {                         /* phase 2: separate worker endpoint */
        void *L2, *C2;
        gFailed = 0;
        L2 = open_tcp("L2 listener");
        C2 = open_tcp("C2 client");
        W = open_tcp("W worker");
        if (L2 && C2 && W) {
            bind_one(L2, "L2 (127.0.0.1:4711, qlen 1)", 1);
            bind_one(C2, "C2 (any)", 0);
            bind_one(W, "W (any)", 0);
            if (!gFailed)
                connection(L2, C2, W, 0);
        }
        if (C2) close_unbind(C2, "C2");
        if (W) close_unbind(W, "W");
        if (L2) close_unbind(L2, "L2");
        phase_cleanup(2);
        begin("PHASE 2 (separate worker endpoint) ");
        put(gFailed ? "FAIL" : "PASS");
        emit();
    }
    if (!gAnyFail || 1) {                                               /* the round-3 phases run even after a failure: each is independent */
        if (NETLOOP_PHASES & PH_BULK) phase_bulk();
        if (NETLOOP_PHASES & PH_PAIRS) phase_pairs();
        if (NETLOOP_PHASES & PH_REFUSED) phase_refused();
        if (NETLOOP_PHASES & PH_ABORT) phase_abort();
        if (NETLOOP_PHASES & PH_PENDING) phase_pending();
        if (NETLOOP_PHASES & PH_CYCLES) phase_cycles();
        if (NETLOOP_PHASES & PH_UDP) phase_udp();
        if (NETLOOP_PHASES & PH_ASYNC) phase_async();
        if (NETLOOP_PHASES & PH_SYNC) phase_sync();                       /* last of the risky ones: a blocking call may wait for ever */
        if (NETLOOP_PHASES & PH_CLOSELAB) phase_closelab();              /* ROUND 4: off in the default mask */
    }
    {   /* the final wait: every endpoint is closed; the module must log NO tick after "last stream closed" */
        uint32_t t1 = TickCount(), w;
        begin("FINAL WAIT ");
        put_signed((long)NETLOOP_FINAL_WAIT);
        put(" s: all endpoints are closed; any 'tick n=' line from the module after this is the close defect");
        emit();
        for (w = 0; w < NETLOOP_FINAL_WAIT; w += 5u) {
            while (TickCount() - t1 < 60u * (w + 5u > NETLOOP_FINAL_WAIT ? NETLOOP_FINAL_WAIT : w + 5u))
                (void)WaitNextEvent(0, &ev, 60, 0);
            begin("final wait ");
            put_signed((long)(w + 5u > NETLOOP_FINAL_WAIT ? NETLOOP_FINAL_WAIT : w + 5u));
            put(" s");
            emit();
        }
    }
    begin("LOOP RESULT ");
    put(gAnyFail ? "FAIL step=" : "PASS");
    if (gAnyFail)
        put(gFailStep);
    emit();
    say("done");
}
