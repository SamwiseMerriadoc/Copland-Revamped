/* netquit.c - "NetQuit": opens three Open Transport endpoints (tcp listener, tcp client, udp), connects, then QUITS WITHOUT CLOSING anything.
 * Run it BEFORE NetLoop (run order: second program in the same boot): the module must survive the abandoned streams (OT closes them at program exit)
 * and NetLoop must then still PASS. Freestanding C99. Log prefix "NETPROBE:" (QUIT lines). */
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


static void *open_ep(const char *path, const char *tag)
{
    OSStatus err = 12345;
    void *cfg = OTCreateConfiguration(path), *ep;
    if (cfg == NULL) { fail("OTCreateConfiguration", 0); return NULL; }
    ep = OTOpenEndpoint(cfg, 0, NULL, &err);
    begin("OTOpenEndpoint ");
    put(path);
    put(" (");
    put(tag);
    put(") ep=");
    put_hex((uint32_t)(uintptr_t)ep);
    put(" err=");
    put_signed(err);
    emit();
    if (ep == NULL) fail("OTOpenEndpoint", err);
    return ep;
}

static uint32_t gQD[52];
void NetQuitMain(void);
void NetQuitMain(void)
{
    EventRecord ev;
    uint32_t t0 = TickCount();
    OSStatus r;
    void *L, *C, *U;
    BindRec req, ret;
    static uint8_t a1[16], a2[16], a3[16];
    CallRec call;

    InitGraf((uint8_t *)gQD + 202);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    FlushEvents(0xFFFFu, 0);
    say("QUIT program started");
    while (TickCount() - t0 < 60u * kWaitSeconds)
        (void)WaitNextEvent(0, &ev, 60, 0);
    r = InitOpenTransport();
    tcpip_on();
    begin("QUIT InitOpenTransport result=");
    put_signed(r);
    emit();
    L = open_ep("tcp", "QUIT L");
    C = gFailed ? NULL : open_ep("tcp", "QUIT C");
    U = gFailed ? NULL : open_ep("udp", "QUIT U");
    if (L && C && U) {
        inet_addr(a1, 0x7F000001u, 4711u);
        req.addr.maxlen = 16; req.addr.len = 16; req.addr.buf = a1; req.qlen = 1;
        ret.addr.maxlen = 16; ret.addr.len = 0; ret.addr.buf = a3; ret.qlen = 0;
        r = OTBind(L, &req, &ret);
        begin("QUIT OTBind L result=");
        put_signed(r);
        emit();
        ret.addr.len = 0;
        r = OTBind(C, NULL, &ret);
        begin("QUIT OTBind C result=");
        put_signed(r);
        emit();
        inet_addr(a2, 0x7F000001u, 5102u);
        req.addr.buf = a2; req.qlen = 0; ret.addr.len = 0;
        r = OTBind(U, &req, &ret);
        begin("QUIT OTBind U result=");
        put_signed(r);
        emit();
        inet_addr(a1, 0x7F000001u, 4711u);
        call.addr.maxlen = 16; call.addr.len = 16; call.addr.buf = a1;
        call.opt.maxlen = call.opt.len = 0; call.opt.buf = NULL;
        call.udata.maxlen = call.udata.len = 0; call.udata.buf = NULL;
        call.sequence = 0;
        r = OTConnect(C, &call, NULL);                    /* a connection that nobody accepts (L never listens): pending inside the module */
        begin("QUIT OTConnect C result=");
        put_signed(r);
        emit();
        wait_ticks(120);
    }
    begin("QUIT RESULT ");
    put(gFailed ? "FAIL step=" : "DONE: leaving the program with 3 endpoints still open (no OTCloseProvider, no OTUnbind)");
    if (gFailed) put(gFailStep);
    emit();
    /* returns without closing anything: the module must survive (NetLoop runs next and must still PASS) */
}
