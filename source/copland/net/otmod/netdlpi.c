/* netdlpi.c - "NetDlpi" (round 9, probe E1a; derived from netports.c): opens the Ethernet port as a stream, sends DL_INFO_REQ, prints every field of DL_INFO_ACK,
 * closes. Changes nothing else. Freestanding C99. Log prefix "NETDLPI:" (debugger link). */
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

static uint32_t gQD[52];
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
static void begin(const char *s) { gLen = 0; put("NETDLPI: "); put(s); }
static void emit(void) { gLine[gLen] = '\0'; dprintf(0, gLine); }
static void say(const char *s) { begin(s); emit(); }


typedef struct { int32_t maxlen, len; uint8_t *buf; } StrBuf;
extern void *OTStreamOpen(const char *name, uint32_t flags, OSStatus *err);                     /* OTNativeClientLib */
extern OSStatus OTStreamClose(void *s);
extern void OTStreamSetNonBlocking(void *s);
extern int32_t OTStreamGetMessage(void *s, StrBuf *ctl, StrBuf *data, uint32_t *flags);
extern OSStatus OTStreamPutMessage(void *s, const StrBuf *ctl, const StrBuf *data, uint32_t flags);

static uint32_t w(const uint8_t *b, uint32_t i) { return ((uint32_t)b[4 * i] << 24) | ((uint32_t)b[4 * i + 1] << 16) | ((uint32_t)b[4 * i + 2] << 8) | b[4 * i + 3]; }
static void dumpf(const char *name, uint32_t v) { begin("FIELD "); put(name); put(" = "); put_signed((long)(int32_t)v); put(" ("); put_hex(v); put(")"); emit(); }

static uint8_t gCtl[512], gDat[2048];

/* DL_INFO_REQ on one stream; prints every field of the answer. returns 1 when an answer came */
static int info_on(const char *name)
{
    OSStatus err = 0;
    void *s;
    StrBuf c, d;
    uint32_t flags, t0, k;
    uint8_t req[4] = { 0, 0, 0, 0 };                      /* DL_INFO_REQ = 0 (assumption A1, standard DLPI) */
    int32_t r;
    int got = 0;
    begin("OPEN "); put(name); emit();
    s = OTStreamOpen(name, 0, &err);
    begin("OPEN "); put(name); put(" -> stream="); put_hex((uint32_t)(uintptr_t)s); put(" err="); put_signed(err); emit();
    if (s == 0 || err != 0) return 0;
    OTStreamSetNonBlocking(s);
    c.maxlen = 4; c.len = 4; c.buf = req;
    d.maxlen = 0; d.len = 0; d.buf = 0;
    err = OTStreamPutMessage(s, &c, 0, 1u);                           /* flags 1 = RS_HIPRI in the SVR4 definition (ASSUMPTION; the SDK copy has no name for it): M_PCPROTO */
    begin("PUT DL_INFO_REQ (RS_HIPRI=1) -> "); put_signed(err); emit();
    if (err != 0) {
        err = OTStreamPutMessage(s, &c, 0, 0);
        begin("PUT DL_INFO_REQ (plain) -> "); put_signed(err); emit();
    }
    t0 = TickCount();
    while (TickCount() - t0 < 60u * 10u && !got) {
        EventRecord ev;
        for (k = 0; k < sizeof gCtl; k++) gCtl[k] = 0;
        c.maxlen = (int32_t)sizeof gCtl; c.len = 0; c.buf = gCtl;
        d.maxlen = (int32_t)sizeof gDat; d.len = 0; d.buf = gDat;
        flags = 0;
        r = OTStreamGetMessage(s, &c, &d, &flags);
        if (r >= 0 || c.len > 0) {
            uint32_t p = w(gCtl, 0);
            begin("GOT ctl_len="); put_signed(c.len); put(" data_len="); put_signed(d.len); put(" flags="); put_hex(flags); put(" result="); put_signed(r); put(" primitive="); put_hex(p); emit();
            if (c.len >= 76 && p == 3) {
                static const char *const nm[] = { "dl_primitive", "dl_max_sdu", "dl_min_sdu", "dl_addr_length", "dl_mac_type", "dl_reserved", "dl_current_state",
                    "dl_sap_length", "dl_service_mode", "dl_qos_length", "dl_qos_offset", "dl_qos_range_length", "dl_qos_range_offset", "dl_provider_style",
                    "dl_addr_offset", "dl_version", "dl_brdcst_addr_length", "dl_brdcst_addr_offset", "dl_growth" };
                for (k = 0; k < 19; k++) dumpf(nm[k], w(gCtl, k));
                if (w(gCtl, 3) > 0 && w(gCtl, 14) + w(gCtl, 3) <= (uint32_t)c.len) {
                    begin("FIELD address bytes:");
                    for (k = 0; k < w(gCtl, 3); k++) { put(" "); put_hex(gCtl[w(gCtl, 14) + k] & 0xFFu); }
                    emit();
                }
            } else {
                begin("RAW:"); for (k = 0; k < (uint32_t)c.len && k < 24; k++) { put(" "); put_hex(gCtl[k]); } emit();
            }
            got = 1;
        } else if (r != -3162) {                                      /* not kOTNoDataErr */
            begin("GET result="); put_signed(r); emit();
            break;
        }
        (void)WaitNextEvent(0, &ev, 3, 0);
    }
    if (!got) say("FAIL no answer to DL_INFO_REQ within 10 s");
    err = OTStreamClose(s);
    begin("CLOSE "); put(name); put(" -> "); put_signed(err); emit();
    return got;
}

void NetDlpiMain(void);
void NetDlpiMain(void)
{
    EventRecord ev;
    uint32_t t0 = TickCount();
    OSStatus r;
    int any = 0;
    InitGraf((uint8_t *)gQD + 202);
    InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(0); InitCursor(); FlushEvents(0xFFFFu, 0);
    say("DLPI program started (E1a: one stream to the Ethernet port, DL_INFO_REQ, nothing else)");
    while (TickCount() - t0 < 60u * 5u) (void)WaitNextEvent(0, &ev, 60, 0);
    r = InitOpenTransport();
    begin("InitOpenTransport result="); put_signed(r); emit();
    any |= info_on("enet0");
    if (!any) any |= info_on("macegrc-");
    if (!any) any |= info_on("enet");
    begin(any ? "DLPI RESULT DONE answered=1" : "DLPI RESULT FAIL answered=0"); emit();
}
