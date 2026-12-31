/* ---------------------------------------------------------------------------------------------------
 * nettest_client.c - "NetProbe", the tiny Open Transport client of the "do-nothing test" (step 6b).
 * Freestanding C99. A faceless background program ('appe', SIZE flags 0x1480) kept in "Mac OS Folder:
 * Extensions": SystemProcess's LaunchBackgroundApps starts every 'appe' there at boot (templates/
 * background-helper; verified in the project's own run 20261219_162243_tmpl_panel_pm7500).
 *
 * What it does (all calls and results are logged through Debugger:dprintf(0, text) with the prefix
 * "NETPROBE:", results as signed decimals, pointers as hex), then returns, which ends the program:
 *   1. logs "started" at once, then waits kWaitSeconds (5 s, tick count);
 *   2. InitOpenTransport()                       OTClientLib   (the stub returns 0, VERIFIED in the code)
 *   3. cfgA = OTCreateConfiguration("nettest")   OTClientUtilLib
 *      cfgB = OTCreateConfiguration("tcp")
 *      cfgC = OTCreateConfiguration("nettest")   (only to be destroyed unopened)
 *   4. ep = OTOpenEndpoint(cfgA, 0, NULL, &err)  OTClientLib; the same for cfgB. The open consumes the
 *      configuration (Open Transport rule), so cfgA/cfgB are NOT destroyed afterwards.
 *   5. OTCloseProvider(ep) for each endpoint that was opened;
 *   6. OTDestroyConfiguration(cfgC)              OTClientUtilLib
 * It touches no network device: both names are unknown to every configurator on the disk except what
 * OTConfigScan's list answers; the expected outcome is an OT error from the open ("match name=nettest").
 *
 * Signatures follow Apple's OpenTransport.h and are checked against the D11E4 code where cheap:
 * OTOpenEndpoint(cfg, oflag, info*, OSStatus*) takes four register arguments (OTClientLib 0x1BC stores
 * r3..r6 and writes -3211 through r6 when the configuration is NULL); OTCloseProvider(ref) returns -3208
 * for NULL/misaligned (0x9DC); InitOpenTransport is "li r3,0; blr". OTCreateConfiguration(const char *)
 * and OTDestroyConfiguration(cfg) are Apple's prototypes: UNVERIFIED in D11E4's code (HYPOTHESIS).
 * OTAsyncOpenEndpoint needs a notifier UPP (mixed-mode descriptor); the synchronous open is used instead.
 * Risk: a synchronous open may block; this program is faceless, so the Finder stays usable, but a hang
 * would leave "NETPROBE: calling OTOpenEndpoint" as the last line.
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

/* ---- imports (library names are the CFM names in OpenTransportLib's container) -------------------- */
extern void dprintf(uint32_t unused, const char *format, ...);          /* Debugger */
extern uint8_t WaitNextEvent(uint16_t mask, void *event, uint32_t sleep, void *mouseRgn);   /* InterfaceLib */
extern uint32_t TickCount(void);                                         /* InterfaceLib */
extern void InitGraf(void *thePortField);                                /* InterfaceLib (Toolbox start-up) */
extern void InitFonts(void);
extern void InitWindows(void);
extern void InitMenus(void);
extern void TEInit(void);
extern void InitDialogs(void *resumeProc);
extern void InitCursor(void);
extern void FlushEvents(uint16_t whichMask, uint16_t stopMask);
extern OSStatus InitOpenTransport(void);                                 /* OTClientLib */
extern void *OTOpenEndpoint(void *config, uint32_t oflag, void *info, OSStatus *err);   /* OTClientLib */
extern OSStatus OTCloseProvider(void *provider);                         /* OTClientLib */
extern OSStatus OTPutMessage(void *provider, const void *ctlbuf, const void *databuf, uint32_t flags);   /* OTClientLib (round 5) */
extern int32_t OTGetMessage(void *provider, void *ctlbuf, void *databuf, uint32_t *flags);               /* OTClientLib (round 5) */
extern OSStatus OTGetEndpointInfo(void *ep, void *info);                 /* OTClientLib (round 6; prototype VERIFIED in OpenTransport.h) */
extern int32_t OTGetEndpointState(void *ep);                             /* OTClientLib (round 6) */
extern OSStatus OTBind(void *ep, void *reqAddr, void *retAddr);          /* OTClientLib (round 6) */
extern OSStatus OTUnbind(void *ep);                                      /* OTClientLib (round 6) */
extern int32_t OTLook(void *ep);                                         /* OTClientLib (round 7; prototype VERIFIED in OpenTransport.h) */
extern OSStatus OTSndUData(void *ep, void *udata);                       /* OTClientLib (round 7) */
extern OSStatus OTRcvUData(void *ep, void *udata, uint32_t *flags);      /* OTClientLib (round 7) */
extern OSStatus OTOptionManagement(void *ep, void *req, void *ret);      /* OTClientLib (round 6) */
extern void *OTCreateConfiguration(const char *path);                    /* OTClientUtilLib */
extern void OTDestroyConfiguration(void *config);                        /* OTClientUtilLib */

/* strbuf of <stropts.h> (maxlen, len, buf) */
typedef struct { int32_t maxlen, len; char *buf; } StrBuf;
/* TNetbuf / TBind / TOptMgmt / TEndpointInfo of OpenTransport.h (VERIFIED field order; all 32-bit on PowerPC) */
typedef struct { uint32_t maxlen, len; uint8_t *buf; } NetBuf;
typedef struct { NetBuf addr; uint32_t qlen; } BindRec;
typedef struct { NetBuf opt; uint32_t flags; } OptMgmtRec;
typedef struct { int32_t addr, options, tsdu, etsdu, connect, discon; uint32_t servtype, flags; } EndpointInfoRec;

/* wait before the first call: 5 s (enough when started by name from the Finder after the boot) */
static const uint32_t kWaitSeconds = 5u;

static char gLine[120];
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
    if (v < 0) {
        put("-");
        u = 0ul - (unsigned long)v;
    } else {
        u = (unsigned long)v;
    }
    do {
        d[n++] = (char)('0' + u % 10ul);
        u /= 10ul;
    } while (u && n < 11);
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

static void begin(const char *s)
{
    gLen = 0;
    put("NETPROBE: ");
    put(s);
}

static void emit(void)
{
    gLine[gLen] = '\0';
    dprintf(0, gLine);
}

static void say(const char *s)
{
    begin(s);
    emit();
}

static void wait_ticks(uint32_t ticks)
{
    EventRecord ev;
    uint32_t t0 = TickCount();
    while (TickCount() - t0 < ticks)
        (void)WaitNextEvent(0, &ev, 6, 0);
}

/* round 5: the stream is ours (OTModl$nettest, a loopback echo module). Send one M_DATA message with OTPutMessage
 * (no control part = plain data), then poll OTGetMessage for the echo; every result is logged. */
static void echo_test(void *ep)
{
    static const char kMsg[] = "NETPROBE-ECHO-0123";   /* 18 bytes + NUL */
    static char rbuf[64];
    StrBuf out, in;
    OSStatus r;
    int32_t g;
    uint32_t fl;
    int i;

    out.maxlen = (int32_t)sizeof kMsg;
    out.len = (int32_t)sizeof kMsg;
    out.buf = (char *)kMsg;
    begin("echo: calling OTPutMessage ep=");
    put_hex((uint32_t)(uintptr_t)ep);
    put(" len=");
    put_signed(out.len);
    emit();
    r = OTPutMessage(ep, NULL, &out, 0);
    begin("echo: OTPutMessage result=");
    put_signed(r);
    emit();
    for (i = 0; i < 3; i++) {
        wait_ticks(60);
        in.maxlen = (int32_t)sizeof rbuf;
        in.len = 0;
        in.buf = rbuf;
        fl = 0;
        begin("echo: calling OTGetMessage try=");
        put_signed(i);
        emit();
        g = OTGetMessage(ep, NULL, &in, &fl);
        begin("echo: OTGetMessage result=");
        put_signed(g);
        put(" len=");
        put_signed(in.len);
        put(" flags=");
        put_hex(fl);
        put(" text=");
        if (in.len > 0 && in.len < (int32_t)sizeof rbuf) {
            rbuf[in.len] = '\0';
            put(rbuf);
        } else {
            put("-");
        }
        emit();
        if (g >= 0 || in.len > 0)
            break;
    }
}


/* ---- round 7: events (OTLook) and the clean connectionless echo --------------------------------------------------------------------------------
 * Round 6 result: OTUnbind returned -3158 = kOTLookErr (TLOOK 9: -3149 - 9), NOT an out-of-state error (-3155), and nothing reached our wput.
 * OTNativeClientLib 0xc2dc (unbind), in state TS_IDLE: for the connectionless service types (service byte +54 & 9: T_CLTS = 1, T_TRANS_CLTS = 8; COTS = 4, COTS_ORD = 2) it takes the event word
 * (0x1264c, first event in priority order), and a pending T_DATA (0x4) gives TLOOK before any message is sent. T_DATA is set when ANY M_DATA block or a
 * T_DATA_IND/T_UNITDATA_IND arrives (HandleMessageEvent 0xfcac..0xfd28); OTGetMessage is a raw stream read (TNativeProvider::GetMessage 0x94c0) and does NOT
 * clear it. So the round-6 raw echo consumed the data and left T_DATA pending. NetProbe now logs OTLook after every step, does a clean T_UNITDATA echo
 * (OTSndUData/OTRcvUData, the calls this T_CLTS endpoint is meant for) and drains with OTRcvUData while OTLook says T_DATA, and only then unbinds. */
#define EV_T_DATA 0x0004

static int32_t log_look(const char *when, void *ep)
{
    int32_t v = OTLook(ep);
    begin("OTLook ");
    put(when);
    put(" = ");
    put_signed(v);
    put(" (");
    put_hex((uint32_t)v);
    put(v == EV_T_DATA ? ") T_DATA pending" : (v == 0 ? ") no event" : ") event"));
    emit();
    return v;
}

typedef struct { NetBuf addr, opt, udata; } UnitDataRec;

/* receive one datagram with OTRcvUData (only called when OTLook reported T_DATA, so it cannot block); logs result, lengths and text */
static OSStatus rcv_udata(void *ep, const char *tag)
{
    static uint8_t ra[32], ro[16];
    static char rd[64];
    UnitDataRec ud;
    uint32_t fl = 0;
    OSStatus r;

    ud.addr.maxlen = (uint32_t)sizeof ra; ud.addr.len = 0; ud.addr.buf = ra;
    ud.opt.maxlen = (uint32_t)sizeof ro;  ud.opt.len = 0;  ud.opt.buf = ro;
    ud.udata.maxlen = (uint32_t)sizeof rd - 1u; ud.udata.len = 0; ud.udata.buf = (uint8_t *)rd;
    begin(tag);
    put("calling OTRcvUData");
    emit();
    r = OTRcvUData(ep, &ud, &fl);
    begin(tag);
    put("OTRcvUData result=");
    put_signed(r);
    put(" addr.len=");
    put_signed((long)ud.addr.len);
    put(" opt.len=");
    put_signed((long)ud.opt.len);
    put(" udata.len=");
    put_signed((long)ud.udata.len);
    put(" flags=");
    put_hex(fl);
    put(" text=");
    if (ud.udata.len > 0 && ud.udata.len < (uint32_t)sizeof rd) {
        rd[ud.udata.len] = '\0';
        put(rd);
    } else {
        put("-");
    }
    emit();
    return r;
}

/* the clean echo of a T_CLTS endpoint: T_UNITDATA_REQ (our module turns it into T_UNITDATA_IND), received with OTRcvUData */
static void udata_echo_test(void *ep)
{
    static const char kMsg[] = "NETPROBE-UDATA-0456";
    static uint8_t addr[16];
    UnitDataRec ud;
    OSStatus r;
    int i;

    for (i = 0; i < 16; i++)
        addr[i] = (uint8_t)(0xA0 + i);
    ud.addr.maxlen = 16u; ud.addr.len = 16u; ud.addr.buf = addr;
    ud.opt.maxlen = 0; ud.opt.len = 0; ud.opt.buf = NULL;
    ud.udata.maxlen = (uint32_t)sizeof kMsg; ud.udata.len = (uint32_t)sizeof kMsg; ud.udata.buf = (uint8_t *)kMsg;
    begin("udata: calling OTSndUData addr.len=16 udata.len=");
    put_signed((long)sizeof kMsg);
    emit();
    r = OTSndUData(ep, &ud);
    begin("udata: OTSndUData result=");
    put_signed(r);
    emit();
    for (i = 0; i < 3; i++) {
        int32_t l;
        wait_ticks(60);
        l = log_look("udata: after wait", ep);
        if (l == EV_T_DATA) {
            r = rcv_udata(ep, "udata: ");
            break;
        }
    }
}

/* drain: while OTLook reports T_DATA read it with OTRcvUData (at most 4 tries); returns the last look value */
static int32_t drain_events(void *ep)
{
    int32_t l = log_look("before drain", ep);
    int n;

    for (n = 0; n < 4 && l == EV_T_DATA; n++) {
        (void)rcv_udata(ep, "drain: ");
        l = log_look("after drain step", ep);
    }
    if (l == EV_T_DATA)
        say("drain: T_DATA is still pending after 4 OTRcvUData calls");
    return l;
}

/* round 6: the calls that make Open Transport send TPI primitives to our module, each one logged BEFORE the call (a hang leaves the
 * last "calling" line) and after it with its result: info (local after the open), state, bind (T_BIND_REQ), state, the echo test,
 * option management (T_OPTMGMT_REQ: "all options, default" like OTGetOption), unbind (T_UNBIND_REQ), state. */
static void log_state(const char *when, void *ep)
{
    begin("OTGetEndpointState ");
    put(when);
    put(" = ");
    put_signed(OTGetEndpointState(ep));
    emit();
}

static void probe_endpoint(void *ep)
{
    EndpointInfoRec info;
    BindRec ret;
    static uint8_t abuf[40];
    static uint8_t obuf[16], rbuf[256];
    OptMgmtRec req, rsp;
    OSStatus r;
    uint32_t i;

    info.addr = info.options = info.tsdu = info.etsdu = info.connect = info.discon = 12345;
    info.servtype = info.flags = 12345u;
    begin("calling OTGetEndpointInfo");
    emit();
    r = OTGetEndpointInfo(ep, &info);
    begin("OTGetEndpointInfo result=");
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
    put(" flags=");
    put_hex(info.flags);
    emit();
    log_state("after open", ep);

    ret.addr.maxlen = (uint32_t)sizeof abuf;
    ret.addr.len = 0;
    ret.addr.buf = abuf;
    ret.qlen = 0;
    begin("calling OTBind(ep, NULL, &ret)");
    emit();
    r = OTBind(ep, NULL, &ret);
    begin("OTBind result=");
    put_signed(r);
    put(" ret.addr.len=");
    put_signed((long)ret.addr.len);
    put(" qlen=");
    put_signed((long)ret.qlen);
    emit();
    log_state("after bind", ep);

    echo_test(ep);
    (void)log_look("after raw echo (OTGetMessage consumed it)", ep);
    udata_echo_test(ep);
    (void)log_look("after udata echo", ep);
    (void)drain_events(ep);

    for (i = 0; i < sizeof obuf; i++)
        obuf[i] = 0;
    obuf[3] = 16;                       /* TOption.len = 16 (no value) */
    obuf[4] = 0xFF; obuf[5] = 0xFF;     /* level = XTI_GENERIC (0xFFFF), bytes 4..7 big endian */
    obuf[6] = 0xFF; obuf[7] = 0xFF;
    req.opt.maxlen = (uint32_t)sizeof obuf;
    req.opt.len = (uint32_t)sizeof obuf;
    req.opt.buf = obuf;
    req.flags = 0x10u;                  /* T_DEFAULT */
    rsp.opt.maxlen = (uint32_t)sizeof rbuf;
    rsp.opt.len = 0;
    rsp.opt.buf = rbuf;
    rsp.flags = 0;
    begin("calling OTOptionManagement(T_DEFAULT, 1 option name 0 = T_ALLOPT)");
    emit();
    r = OTOptionManagement(ep, &req, &rsp);
    begin("OTOptionManagement result=");
    put_signed(r);
    put(" rsp.len=");
    put_signed((long)rsp.opt.len);
    put(" rsp.flags=");
    put_hex(rsp.flags);
    emit();

    (void)log_look("before unbind", ep);
    begin("calling OTUnbind");
    emit();
    r = OTUnbind(ep);
    begin("OTUnbind result=");
    put_signed(r);
    emit();
    (void)log_look("after unbind", ep);
    log_state("after unbind", ep);
}

/* open a configuration and close what was opened; the open consumes the configuration */
static void open_and_close(const char *name, void *cfg)
{
    OSStatus err = 12345;               /* a marker: shows whether OT wrote the result */
    void *ep;

    if (cfg == NULL) {
        begin("skip OTOpenEndpoint for ");
        put(name);
        put(": configuration is NULL");
        emit();
        return;
    }
    begin("calling OTOpenEndpoint cfg=");
    put_hex((uint32_t)(uintptr_t)cfg);
    put(" name=");
    put(name);
    emit();
    ep = OTOpenEndpoint(cfg, 0, NULL, &err);
    begin("OTOpenEndpoint name=");
    put(name);
    put(" ep=");
    put_hex((uint32_t)(uintptr_t)ep);
    put(" err=");
    put_signed(err);
    emit();
    if (name[0] == 'n') {               /* v2: the 'nettest' result on its own line (round 1: -3205 = kENXIOErr) */
        begin("RESULT nettest: OTOpenEndpoint err=");
        put_signed(err);
        put(ep != NULL ? " (endpoint opened)" : " (no endpoint)");
        emit();
    }
    if (ep != NULL && name[0] == 'n')
        probe_endpoint(ep);
    if (ep != NULL) {
        OSStatus r = OTCloseProvider(ep);
        begin("OTCloseProvider name=");
        put(name);
        put(" result=");
        put_signed(r);
        emit();
    }
}

/* the usual Toolbox start-up of an application, exactly as templates/control-panel-program and the SDK samples */
static uint32_t gQD[52];                                                 /* QDGlobals (206 bytes, thePort at offset 202) */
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

void NetProbeMain(void);
void NetProbeMain(void)
{
    EventRecord ev;
    uint32_t t0 = TickCount();
    OSStatus r;
    void *cA, *cB, *cC;

    init_toolbox();
    say("started");
    while (TickCount() - t0 < 60u * kWaitSeconds)
        (void)WaitNextEvent(0, &ev, 60, 0);

    say("calling InitOpenTransport");
    r = InitOpenTransport();
    begin("InitOpenTransport result=");
    put_signed(r);
    emit();

    cA = OTCreateConfiguration("nettest");
    begin("OTCreateConfiguration nettest cfg=");
    put_hex((uint32_t)(uintptr_t)cA);
    emit();
    cB = OTCreateConfiguration("tcp");
    begin("OTCreateConfiguration tcp cfg=");
    put_hex((uint32_t)(uintptr_t)cB);
    emit();
    cC = OTCreateConfiguration("nettest");
    begin("OTCreateConfiguration nettest(unopened) cfg=");
    put_hex((uint32_t)(uintptr_t)cC);
    emit();

    open_and_close("nettest", cA);
    open_and_close("tcp", cB);

    if (cC != NULL) {
        OTDestroyConfiguration(cC);
        say("OTDestroyConfiguration nettest(unopened) returned");
    }
    say("done");
}
