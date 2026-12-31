/* netports.c - "NetPorts" (round 8, probe P0 of design note ETHERNET_PLAN): lists every Open Transport port with OTGetIndexedPort and looks a
 * few names up with OTFindPort / OTFindPortByRef. Opens and changes nothing. Freestanding C99. Log prefix "NETPORTS:" (lines go to the debugger link). */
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
extern uint32_t OTGetIndexedPort(void *record, uint32_t index);          /* OTClientUtilLib: Boolean in the low byte */
extern uint32_t OTFindPort(void *record, const char *portName);
extern uint32_t OTFindPortByRef(void *record, uint32_t ref);

typedef struct { uint32_t maxlen, len; uint8_t *buf; } NetBuf;
typedef struct { NetBuf addr; uint32_t qlen; } BindRec;
typedef struct { NetBuf addr, opt, udata; int32_t sequence; } CallRec;
typedef struct { int32_t addr, options, tsdu, etsdu, connect, discon; uint32_t servtype, flags; } EndpointInfoRec;

enum {
    EV_LISTEN = 0x0001, EV_CONNECT = 0x0002, EV_DATA = 0x0004, EV_DISCONNECT = 0x0010, EV_ORDREL = 0x0080,
    kNoData = -3162, kLook = -3158, kFlow = -3161,
    kN = 1000, kPort = 4711, kTimeoutTicks = 60 * 25
};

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
static void begin(const char *s) { gLen = 0; put("NETPORTS: "); put(s); }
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

static void put_str(const char *s, uint32_t max)
{
    uint32_t i;
    put("\"");
    for (i = 0; i < max && s[i]; i++) {
        char c[2];
        c[0] = (s[i] >= 32 && s[i] < 127) ? s[i] : '?';
        c[1] = '\0';
        put(c);
    }
    put("\"");
}

/* struct OTPortRecord (OpenTransport.h in the SDK): fRef, fPortFlags, fInfoFlags, fCapabilities, fNumChildPorts, fChildPorts, then the strings */
typedef struct {
    uint32_t fRef, fPortFlags, fInfoFlags, fCapabilities, fNumChildPorts;
    uint32_t *fChildPorts;
    char fPortName[36], fModuleName[32], fSlotID[8], fResourceInfo[32], fReserved[164];
} PortRec;

static PortRec gRec;

static void show(const char *how, uint32_t idx, uint32_t found)
{
    begin(how);
    put(" ");
    put_signed((long)idx);
    put(found ? " name=" : " (not found)");
    if (found) {
        put_str(gRec.fPortName, 36);
        put(" module=");
        put_str(gRec.fModuleName, 32);
        put(" slot=");
        put_str(gRec.fSlotID, 8);
        put(" res=");
        put_str(gRec.fResourceInfo, 32);
        put(" ref=");
        put_hex(gRec.fRef);
        put(" portFlags=");
        put_hex(gRec.fPortFlags);
        put(" infoFlags=");
        put_hex(gRec.fInfoFlags);
        put(" caps=");
        put_hex(gRec.fCapabilities);
        put(" children=");
        put_signed((long)gRec.fNumChildPorts);
    }
    emit();
}

static uint32_t gQD[52];
void NetPortsMain(void);
void NetPortsMain(void)
{
    EventRecord ev;
    uint32_t t0 = TickCount(), i, n = 0, ok;
    OSStatus r;
    static const char *const names[] = { "enet", "enet1", "ltlk", "ltlk1", "ltlk2", "tokn", "modem", "printer", "slip", "ppp" };
    uint32_t refs[16];

    InitGraf((uint8_t *)gQD + 202);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    FlushEvents(0xFFFFu, 0);
    say("PORTS program started");
    while (TickCount() - t0 < 60u * 5u)                   /* the same 5 s as the other probes: the debugger link is up by then */
        (void)WaitNextEvent(0, &ev, 60, 0);
    r = InitOpenTransport();
    tcpip_on();
    begin("PORTS InitOpenTransport result=");
    put_signed(r);
    emit();
    for (i = 0; i < 64; i++) {
        uint32_t k;
        for (k = 0; k < sizeof gRec; k++)
            ((uint8_t *)&gRec)[k] = 0;
        ok = OTGetIndexedPort(&gRec, i) & 0xFFu;
        if (!ok)
            break;
        show("PORTS index", i, 1);
        if (n < 16)
            refs[n++] = gRec.fRef;
    }
    begin("PORTS count=");
    put_signed((long)i);
    emit();
    for (i = 0; i < sizeof names / sizeof names[0]; i++) {
        uint32_t k;
        for (k = 0; k < sizeof gRec; k++)
            ((uint8_t *)&gRec)[k] = 0;
        ok = OTFindPort(&gRec, names[i]) & 0xFFu;
        begin("PORTS OTFindPort(");
        put(names[i]);
        put(") -> ");
        put(ok ? "found" : "no");
        emit();
        if (ok)
            show("PORTS found", i, 1);
    }
    for (i = 0; i < n; i++) {
        uint32_t k;
        for (k = 0; k < sizeof gRec; k++)
            ((uint8_t *)&gRec)[k] = 0;
        ok = OTFindPortByRef(&gRec, refs[i]) & 0xFFu;
        show("PORTS byRef", i, ok);
    }
    begin("PORTS RESULT DONE ports=");
    put_signed((long)n);
    emit();
}
