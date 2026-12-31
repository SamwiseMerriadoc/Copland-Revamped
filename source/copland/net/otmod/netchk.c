/* netchk.c - "NetChk" (net54, 2026-12-26): TEST PROGRAM ONLY, closed network only, never shipped, never installed by a goldenpatch operation.
 * "Does the network still work?": TCP/IP is switched on by the TCP/IP Holder (not by this program, as in NetR3). NetChk connects to the peer (10.0.0.3:7, tcp_partner --mode echo,
 * retrying up to 60 s), echoes 100 bytes byte-exact, closes orderly and LEAVES. It is started from the desktop twice in the net54cancel line: once after the Shut Down was
 * cancelled, once after the document was closed and the Mac had stayed on for a while. The peer log shows one connection (rx=100 tx=100) per run.
 * Debugger lines: "NETCHK: started", "NETCHK: connected after try #n", "NETCHK: echo 100 bytes PASS byte-exact", and the end line "NETCHK RESULT: DONE" or "NETCHK RESULT: FAIL".
 * Freestanding C99. */
#include <stddef.h>
#include <stdint.h>

typedef int32_t OSStatus;
typedef struct { uint16_t what; uint32_t message; uint32_t when; int16_t v, h; uint16_t modifiers; } EventRecord;
extern void dprintf(uint32_t unused, const char *format, ...);
extern uint8_t WaitNextEvent(uint16_t mask, void *event, uint32_t sleep, void *mouseRgn);
extern uint32_t TickCount(void);
extern void InitGraf(void *thePortField);
extern void InitFonts(void);
extern void InitWindows(void);
extern void InitMenus(void);
extern void TEInit(void);
extern void InitDialogs(void *resumeProc);
extern void InitCursor(void);
extern void FlushEvents(uint16_t whichMask, uint16_t stopMask);
extern OSStatus InitOpenTransport(void);
extern void *OTOpenEndpoint(void *config, uint32_t oflag, void *info, OSStatus *err);
extern OSStatus OTCloseProvider(void *provider);
extern OSStatus OTBind(void *ep, void *reqAddr, void *retAddr);
extern OSStatus OTUnbind(void *ep);
extern int32_t OTLook(void *ep);
extern OSStatus OTConnect(void *ep, void *sndCall, void *rcvCall);
extern OSStatus OTRcvConnect(void *ep, void *call);
extern int32_t OTSnd(void *ep, void *buf, uint32_t nbytes, uint32_t flags);
extern int32_t OTRcv(void *ep, void *buf, uint32_t nbytes, uint32_t *flags);
extern OSStatus OTSndOrderlyDisconnect(void *ep);
extern OSStatus OTRcvOrderlyDisconnect(void *ep);
extern void *OTCreateConfiguration(const char *path);

typedef struct { uint32_t maxlen, len; uint8_t *buf; } NetBuf;
typedef struct { NetBuf addr; uint32_t qlen; } BindRec;
typedef struct { NetBuf addr, opt, udata; int32_t sequence; } CallRec;
enum { EV_CONNECT = 0x0002, EV_DISCONNECT = 0x0010, EV_ORDREL = 0x0080, kNoData = -3162, kFlow = -3161 };
#define PEER_IP 0x0A000003u

static uint32_t gQD[52];
static char gLine[200];
static uint32_t gLen;
static int gFail;
static void put(const char *s) { while (*s && gLen < sizeof gLine - 1) gLine[gLen++] = *s++; }
static void put_signed(long v)
{
    char d[12];
    int n = 0;
    unsigned long u;
    if (v < 0) { put("-"); u = 0ul - (unsigned long)v; } else { u = (unsigned long)v; }
    do { d[n++] = (char)('0' + u % 10ul); u /= 10ul; } while (u && n < 11);
    while (n && gLen < sizeof gLine - 1) gLine[gLen++] = d[--n];
    gLine[gLen] = '\0';
}
static void begin(const char *s) { gLen = 0; put("NETCHK: "); put(s); }
static void emit(void) { gLine[gLen] = '\0'; dprintf(0, gLine); }
static void say(const char *s) { begin(s); emit(); }
static void fail(const char *step, long code) { begin("FAIL step "); put(step); put(" result="); put_signed(code); emit(); gFail = 1; }
static void wait_ticks(uint32_t ticks) { EventRecord ev; uint32_t t0 = TickCount(); while (TickCount() - t0 < ticks) (void)WaitNextEvent(0, &ev, 6, 0); }
static void inet_addr(uint8_t *p, uint32_t ip, uint32_t port)
{
    int i;
    for (i = 0; i < 16; i++) p[i] = 0;
    p[1] = 2; p[2] = (uint8_t)(port >> 8); p[3] = (uint8_t)port;
    p[4] = (uint8_t)(ip >> 24); p[5] = (uint8_t)(ip >> 16); p[6] = (uint8_t)(ip >> 8); p[7] = (uint8_t)ip;
}
static int32_t wait_look(void *ep, int32_t mask, uint32_t ticks)
{
    uint32_t t0 = TickCount();
    int32_t l = 0;
    while (TickCount() - t0 < ticks) { l = OTLook(ep); if (l < 0 || (l & mask)) break; wait_ticks(6); }
    return l;
}
static void *open_tcp(void)
{
    OSStatus err = 12345;
    void *cfg = OTCreateConfiguration("tcp"), *ep;
    static uint8_t a[16];
    BindRec ret;
    if (cfg == NULL) return NULL;
    ep = OTOpenEndpoint(cfg, 0, NULL, &err);
    if (ep == NULL) return NULL;
    ret.addr.maxlen = 16; ret.addr.len = 0; ret.addr.buf = a; ret.qlen = 0;
    if (OTBind(ep, NULL, &ret) != 0) { (void)OTCloseProvider(ep); return NULL; }
    return ep;
}
static void *connect_retry(uint32_t ticks)
{
    uint32_t t0 = TickCount();
    int n = 0;
    while (TickCount() - t0 < ticks) {
        static uint8_t a[16];
        CallRec call;
        void *ep = open_tcp();
        OSStatus r;
        n++;
        if (ep != NULL) {
            inet_addr(a, PEER_IP, 7);
            call.addr.maxlen = 16; call.addr.len = 16; call.addr.buf = a;
            call.opt.maxlen = call.opt.len = 0; call.opt.buf = NULL;
            call.udata.maxlen = call.udata.len = 0; call.udata.buf = NULL; call.sequence = 0;
            r = OTConnect(ep, &call, NULL);
            if (r == kNoData) {
                int32_t l = wait_look(ep, EV_CONNECT | EV_DISCONNECT, 60u * 8u);
                if (l > 0 && (l & EV_CONNECT)) r = OTRcvConnect(ep, NULL); else r = -1;
            }
            if (r == 0) { begin("connected after try #"); put_signed(n); emit(); return ep; }
            if (n <= 3 || n % 10 == 0) { begin("connect try #"); put_signed(n); put(" failed, result="); put_signed(r); emit(); }
            (void)OTCloseProvider(ep);
        }
        wait_ticks(60u * 3u);
    }
    return NULL;
}
static int echo_once(void *ep, uint32_t n)
{
    static uint8_t tx[256], rx[256];
    uint32_t sent = 0, got = 0, fl = 0, t0 = TickCount(), i;
    for (i = 0; i < n; i++) tx[i] = (uint8_t)(i * 7u + 3u);
    while ((sent < n || got < n) && TickCount() - t0 < 60u * 20u) {
        int progress = 0;
        if (sent < n) { int32_t r = OTSnd(ep, tx + sent, n - sent, 0); if (r > 0) { sent += (uint32_t)r; progress = 1; } else if (r != kFlow && r != kNoData) return (int)r; }
        { int32_t r = OTRcv(ep, rx + got, 256u - got, &fl); if (r > 0) { got += (uint32_t)r; progress = 1; } else if (r != kNoData) return (int)r; }
        if (!progress) wait_ticks(3);
    }
    for (i = 0; i < n && i < got; i++) if (rx[i] != tx[i]) return -9998;
    return (sent == n && got == n) ? 0 : -9999;
}

void NetChkMain(void);
void NetChkMain(void)
{
    void *ep;
    int r;
    InitGraf((uint8_t *)gQD + 202);
    InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(0); InitCursor(); FlushEvents(0xFFFFu, 0);
    say("started");
    begin("InitOpenTransport result="); put_signed(InitOpenTransport()); emit();
    ep = connect_retry(60u * 60u);
    if (ep == NULL) {
        fail("no TCP connection to the peer within 60 s", 0);
    } else {
        r = echo_once(ep, 100);
        if (r == 0) say("echo 100 bytes PASS byte-exact");
        else fail("echo 100 bytes", r);
        r = OTSndOrderlyDisconnect(ep);
        begin("OTSndOrderlyDisconnect result="); put_signed(r); emit();
        r = (int)wait_look(ep, EV_ORDREL | EV_DISCONNECT, 60u * 10u);
        if (r > 0 && (r & EV_ORDREL)) { begin("OTRcvOrderlyDisconnect result="); put_signed(OTRcvOrderlyDisconnect(ep)); emit(); }
        (void)OTUnbind(ep);
        begin("tcp closed -> "); put_signed(OTCloseProvider(ep)); emit();
    }
    wait_ticks(60u);
    gLen = 0; put(gFail ? "NETCHK RESULT: FAIL" : "NETCHK RESULT: DONE"); emit();
}
