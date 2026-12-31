/* netbye.c - "NetBye" (net54, 2026-12-26): TEST PROGRAM ONLY, closed network only, never shipped, never installed by a goldenpatch operation.
 * It SENDS DATA TO THE NETWORK WHILE IT QUITS. TCP/IP is switched on by the TCP/IP Holder (not by this program, as in NetR3): NetBye connects to the peer (10.0.0.3:7,
 * tcp_partner --mode echo), sends NB_TOTAL bytes of a known pattern in NB_CHUNK pieces with a delay between them, and reads the echo.
 * It installs an 'aevt' 'quit' handler like NetStay. When the quit event comes (Shut Down asks ordinary programs first, the Holder last) it does NOT leave at once: it sends the
 * rest of the stream without delay, waits until the peer has given back every byte, prints its result and leaves. While it finishes it does not read high-level events (event
 * mask 0), so the Shut Down Helper's ping stays unanswered and the helper keeps waiting for it (shutdown_decide: no time limit while no dialog and no reply).
 * Debugger lines (test build only): "NETBYE: started", "NETBYE: connected", "NETBYE: progress sent=S echoed=E", "NETBYE: quit event received at sent=S of T",
 * "NETBYE: sent N bytes, all acked" (or "NETBYE: FAIL ..."), "NETBYE: quit finished", and the end line "NETBYE RESULT: DONE" or "NETBYE RESULT: FAIL".
 * The logic (when to send, when it is complete) is in netbye_logic.h with a host test. Freestanding C99. */
#include <stddef.h>
#include <stdint.h>

#include "netbye_logic.h"

typedef int32_t OSStatus;
typedef int16_t OSErr;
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
extern OSErr AEInstallEventHandler(uint32_t eventClass, uint32_t eventID, void *handler, int32_t refcon, uint8_t isSysHandler);
extern OSErr AEProcessAppleEvent(const EventRecord *event);
typedef OSErr (*HAEProc)(const void *event, void *reply, int32_t refcon);
extern void *NewRoutineDescriptor(HAEProc proc, uint32_t procInfo, int8_t isa);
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
enum { EV_CONNECT = 0x0002, EV_DATA = 0x0004, EV_DISCONNECT = 0x0010, EV_ORDREL = 0x0080, kNoData = -3162, kLook = -3158, kFlow = -3161 };
#define FOUR(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))
#define PEER_IP 0x0A000003u

static uint32_t gQD[52];
static char gLine[200];
static uint32_t gLen;
static int gFail;
static volatile int gQuit;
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
static void begin(const char *s) { gLen = 0; put("NETBYE: "); put(s); }
static void emit(void) { gLine[gLen] = '\0'; dprintf(0, gLine); }
static void say(const char *s) { begin(s); emit(); }
static void fail(const char *step, long code) { begin("FAIL step "); put(step); put(" result="); put_signed(code); emit(); gFail = 1; }
/* mask 0: no event is read, so a high-level event (the helper's ping) stays queued */
static void wait_ticks(uint32_t ticks) { EventRecord ev; uint32_t t0 = TickCount(); while (TickCount() - t0 < ticks) (void)WaitNextEvent(0, &ev, 6, 0); }
static void inet_addr(uint8_t *p, uint32_t ip, uint32_t port)
{
    int i;
    for (i = 0; i < 16; i++) p[i] = 0;
    p[1] = 2; p[2] = (uint8_t)(port >> 8); p[3] = (uint8_t)port;
    p[4] = (uint8_t)(ip >> 24); p[5] = (uint8_t)(ip >> 16); p[6] = (uint8_t)(ip >> 8); p[7] = (uint8_t)ip;
}

static OSErr quit_handler(const void *event, void *reply, int32_t refcon) { (void)event; (void)reply; (void)refcon; gQuit = 1; return 0; }
static HAEProc const volatile gProc = quit_handler;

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
/* connect to the peer, trying again every 3 s (the holder may still be getting its address): up to `ticks` */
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
            if (r == 0) { begin("connected to 10.0.0.3:7 after try #"); put_signed(n); emit(); return ep; }
            if (n <= 3 || n % 10 == 0) { begin("connect try #"); put_signed(n); put(" failed, result="); put_signed(r); emit(); }
            (void)OTCloseProvider(ep);
        }
        wait_ticks(60u * 3u);
    }
    return NULL;
}

static NbState gS;
static uint8_t gTx[NB_CHUNK], gRx[4096];

/* send what the rules allow, read what came back; returns <0 on a connection error */
static int pump(void *ep)
{
    uint32_t now = TickCount(), n = nb_next(&gS, now), fl = 0, i;
    int32_t r, l;
    if (n > 0) {
        for (i = 0; i < n; i++) gTx[i] = nb_byte(gS.sent + i);
        r = OTSnd(ep, gTx, n, 0);
        if (r > 0) nb_sent(&gS, (uint32_t)r, now);
        else if (r != kFlow && r != kNoData) { begin("OTSnd result="); put_signed(r); emit(); return -1; }
    }
    for (i = 0; i < 4; i++) {
        r = OTRcv(ep, gRx, sizeof gRx, &fl);
        if (r > 0) nb_echo(&gS, gRx, (uint32_t)r);
        else if (r == kNoData) break;
        else { begin("OTRcv result="); put_signed(r); emit(); return -2; }
    }
    l = OTLook(ep);
    if (l < 0 || (l & (EV_DISCONNECT | EV_ORDREL))) { begin("the connection ended by itself, look="); put_signed(l); emit(); return -3; }
    return 0;
}

void NetByeMain(void);
void NetByeMain(void)
{
    EventRecord ev;
    void *h, *ep;
    uint32_t t0, last_report = 0, drain0 = 0;
    OSStatus r;
    int32_t l;
    InitGraf((uint8_t *)gQD + 202);
    InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(0); InitCursor(); FlushEvents(0xFFFFu, 0);
    say("started");
    h = NewRoutineDescriptor(gProc, 0x0FE0u, 1);
    if (h) (void)AEInstallEventHandler(FOUR('a', 'e', 'v', 't'), FOUR('q', 'u', 'i', 't'), h, 0, 0);
    r = InitOpenTransport();
    begin("InitOpenTransport result="); put_signed(r); emit();
    nb_init(&gS, NB_TOTAL, NB_CHUNK, NB_DELAY_TICKS);
    ep = connect_retry(60u * 150u);
    if (ep == NULL) { fail("no TCP connection to the peer within 150 s (INVALID: nothing to judge)", 0); goto result; }
    begin("stream: total="); put_signed((long)gS.total); put(" chunk="); put_signed((long)gS.chunk); put(" delay_ticks="); put_signed((long)gS.delay); emit();
    t0 = TickCount();
    while (nb_phase(&gS) == NB_SENDING || nb_phase(&gS) == NB_DRAINING) {
        if (!gS.quit) {
            if (WaitNextEvent(0xFFFFu, &ev, 1, 0) && ev.what == 23) (void)AEProcessAppleEvent(&ev);
            if (gQuit) {                                   /* the quit event: from here on NO event is read (the ping of the Shut Down Helper stays queued) and nothing is delayed */
                nb_quit(&gS);
                begin("quit event received at sent="); put_signed((long)gS.sent); put(" of "); put_signed((long)gS.total); put(" echoed="); put_signed((long)gS.echoed); emit();
            }
        } else {
            (void)WaitNextEvent(0, &ev, 0, 0);
        }
        if (pump(ep) < 0) { fail("stream", (long)gS.sent); break; }
        if (gS.sent / 16384u != last_report) {
            last_report = gS.sent / 16384u;
            begin("progress sent="); put_signed((long)gS.sent); put(" echoed="); put_signed((long)gS.echoed); emit();
        }
        if (nb_phase(&gS) == NB_DRAINING) {
            if (drain0 == 0) { drain0 = TickCount(); begin("all sent, waiting for the echo: sent="); put_signed((long)gS.sent); put(" echoed="); put_signed((long)gS.echoed); emit(); }
            if (TickCount() - drain0 > 60u * 120u) { fail("echo did not come back within 120 s", (long)gS.echoed); break; }
        }
        if (TickCount() - t0 > 60u * 1200u) { fail("stream took longer than 1200 s", (long)gS.sent); break; }
    }
    if (nb_phase(&gS) == NB_BAD) { begin("FAIL echo differs from the pattern: bad bytes="); put_signed((long)gS.bad); emit(); gFail = 1; }
    else if (nb_phase(&gS) == NB_COMPLETE) { begin("sent "); put_signed((long)gS.sent); put(" bytes, all acked (echoed back byte-exact)"); emit(); }
    else if (!gFail) { fail("stream not complete", (long)gS.echoed); }
    /* orderly close (the peer's echo mode releases too) */
    r = OTSndOrderlyDisconnect(ep);
    begin("OTSndOrderlyDisconnect result="); put_signed(r); emit();
    l = wait_look(ep, EV_ORDREL | EV_DISCONNECT, 60u * 20u);
    if (l > 0 && (l & EV_ORDREL)) { r = OTRcvOrderlyDisconnect(ep); begin("OTRcvOrderlyDisconnect result="); put_signed(r); emit(); }
    (void)OTUnbind(ep);
    begin("tcp closed -> "); put_signed(OTCloseProvider(ep)); emit();
    if (!gS.quit && !gFail) {                              /* the stream was over before any quit event: wait for it (the run is then INVALID: the quit was not mid-stream) */
        say("the stream is complete and no quit event has come: waiting for it");
        t0 = TickCount();
        while (!gQuit && TickCount() - t0 < 60u * 600u)
            if (WaitNextEvent(0xFFFFu, &ev, 30, 0) && ev.what == 23) (void)AEProcessAppleEvent(&ev);
        if (gQuit) {
            nb_quit(&gS);
            begin("quit event received at sent="); put_signed((long)gS.sent); put(" of "); put_signed((long)gS.total); put(" (the stream was already over)"); emit();
        }
    }
result:
    say("quit finished");
    gLen = 0; put(gFail ? "NETBYE RESULT: FAIL" : "NETBYE RESULT: DONE"); emit();
}
