/* netecho.c - "NetEcho" (round 12, step e4; derived from netup.c + netloop.c): TCP/IP over the linked driver, ONE program, closed network only.
 *   1. NetUp's way on: control stream "rawip", two lower streams (enet0) linked with I_LINK (DHCP starts by itself in the module; the peer is the DHCP server 10.0.0.50 and the
 *      echo host 10.0.0.3, tcp_partner)
 *   2. UDP echo through OT endpoints: a 16-byte datagram to 10.0.0.3:7 is sent every 4 s until it comes back (that is the "address is set" test: there is no address call yet), up to 120 s; then a
 *      1400-byte datagram, byte-exact
 *   3. TCP echo: OTConnect 10.0.0.3:7, 100 bytes and 4000 bytes (more than one 1460-byte segment) echoed byte-exact, orderly close both ways, unbind, close
 *   4. TCP/IP off (control stream closed: the module sends DHCPRELEASE)
 * Every step prints "NETECHO: ..."; a failing step prints "NETECHO: FAIL step ..."; the end line is "NETECHO RESULT DONE" or "NETECHO RESULT FAIL". Freestanding C99. */
#include <stddef.h>
#include <stdint.h>
/* Test-only build options (default build: none of them is set and this file compiles to the same code as before):
 *   -DNR_REPORT=1  nr_report (netresult.h): a TEXT file ":NetEcho Result" and one window line with PASS/FAIL and counts only (no address, no name, no log).
 *   -DNE_PANEL=1   (implies NR_REPORT) after the TCP echoes the connection stays OPEN for NE_PANEL_TICKS (default 120 s); a result is reported first, so a driver can use the TCP/IP panel meanwhile; then the normal close.
 *   -DNE_SLOW=1    the slow-peer send of round 36c (see tcp_slow_send). */
#if defined(NE_PANEL) && !defined(NR_REPORT)
#define NR_REPORT 1
#endif
#ifndef NE_PANEL_TICKS
#define NE_PANEL_TICKS (60u * 120u)
#endif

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

#ifdef NR_REPORT
#include "netresult.h"
static int gNrUdp, gNrTcp;
#define NR_COUNT(v) (v)++
#else
#define NR_COUNT(v) ((void)0)
#endif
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
static void begin(const char *s) { gLen = 0; put("NETECHO: "); put(s); }
static void emit(void) { gLine[gLen] = '\0'; dprintf(0, gLine); }
static void say(const char *s) { begin(s); emit(); }


extern void *OTStreamOpen(const char *name, uint32_t flags, OSStatus *err);                     /* OTNativeClientLib */
extern OSStatus OTStreamClose(void *s);
extern OSStatus OTStreamIoctl(void *s, uint32_t cmd, void *data);                               /* ASSUMPTION: OSStatus OTStreamIoctl(StreamRef, UInt32 cmd, void *data) */


extern OSStatus OTSndUData(void *ep, void *udata);
extern OSStatus OTRcvUData(void *ep, void *udata, uint32_t *flags);
extern void *OTStreamOpen(const char *name, uint32_t flags, OSStatus *err);
extern OSStatus OTStreamClose(void *s);
extern OSStatus OTStreamIoctl(void *s, uint32_t cmd, void *data);

typedef struct { uint32_t maxlen, len; uint8_t *buf; } NetBuf;
typedef struct { NetBuf addr; uint32_t qlen; } BindRec;
typedef struct { NetBuf addr, opt, udata; int32_t sequence; } CallRec;
typedef struct { NetBuf addr, opt, udata; } UDataRec;
typedef struct { NetBuf addr, opt; int32_t error; } UDErrRec;
extern OSStatus OTRcvUDErr(void *ep, void *uderr);

enum { EV_UDERR = 0x0040, EV_DATA = 0x0004, EV_CONNECT = 0x0002, EV_DISCONNECT = 0x0010, EV_ORDREL = 0x0080, kNoData = -3162, kLook = -3158, kFlow = -3161 };
#define I_LINK_ 0x410Cu
#include "netseed_prog.h"
#define PEER_IP 0x0A000003u            /* 10.0.0.3, tcp_partner */

static int gFail;
static void fail(const char *step, long code) { begin("FAIL step "); put(step); put(" result="); put_signed(code); emit(); gFail = 1; }
static void wait_ticks(uint32_t ticks) { EventRecord ev; uint32_t t0 = TickCount(); while (TickCount() - t0 < ticks) (void)WaitNextEvent(0, &ev, 6, 0); }
static void inet_addr(uint8_t *p, uint32_t ip, uint32_t port)
{
    int i;
    for (i = 0; i < 16; i++) p[i] = 0;
    p[1] = 2; p[2] = (uint8_t)(port >> 8); p[3] = (uint8_t)port;
    p[4] = (uint8_t)(ip >> 24); p[5] = (uint8_t)(ip >> 16); p[6] = (uint8_t)(ip >> 8); p[7] = (uint8_t)ip;
}
static uint8_t gen(uint32_t i, uint32_t seed) { return (uint8_t)(((i * 131u + seed) ^ (i >> 5) ^ (i >> 13)) & 0xFFu); }

static void *link_lower(void *ctl, int which, int *ok)
{
    static const char *const names[] = { "enet0", "macegrc-", "enet" };
    OSStatus err = 0;
    void *s = 0;
    unsigned i;
    *ok = 0;
    for (i = 0; i < 3u; i++) {
        err = 0;
        s = OTStreamOpen(names[i], 0, &err);
        begin("open lower stream #"); put_signed(which); put(" name "); put(names[i]); put(" -> stream="); put_hex((uint32_t)(uintptr_t)s); put(" err="); put_signed(err); emit();
        if (s != 0 && err == 0) break;
        s = 0;
    }
    if (s == 0) { fail("open lower stream", err); return 0; }
    err = OTStreamIoctl(ctl, I_LINK_, s);
    begin("I_LINK lower #"); put_signed(which); put(" -> "); put_signed(err); emit();
    if (err < 0) { fail("I_LINK", err); (void)OTStreamClose(s); return 0; }
    *ok = 1;
    err = OTStreamClose(s);
    begin("closed our handle of lower #"); put_signed(which); put(" -> "); put_signed(err); emit();
    return 0;
}

static void *open_ep(const char *kind)
{
    OSStatus err = 12345;
    void *cfg = OTCreateConfiguration(kind), *ep;
    if (cfg == NULL) { fail("OTCreateConfiguration", 0); return NULL; }
    ep = OTOpenEndpoint(cfg, 0, NULL, &err);
    begin("OTOpenEndpoint "); put(kind); put(" ep="); put_hex((uint32_t)(uintptr_t)ep); put(" err="); put_signed(err); emit();
    if (ep == NULL) fail("OTOpenEndpoint", err);
    return ep;
}
static int bind_any(void *ep, const char *tag)
{
    BindRec ret;
    static uint8_t a[16];
    OSStatus r;
    ret.addr.maxlen = 16; ret.addr.len = 0; ret.addr.buf = a; ret.qlen = 0;
    r = OTBind(ep, NULL, &ret);
    begin("OTBind "); put(tag); put(" result="); put_signed(r); put(" port="); put_signed(ret.addr.len >= 4 ? (long)(((uint32_t)a[2] << 8) | a[3]) : -1); emit();
    if (r != 0) { fail("OTBind", r); return -1; }
    return 0;
}

/* round 17: a T_UDERROR_IND (here: the stack had no address yet, ns_submit rc=-101) keeps OTSndUData/OTRcvUData returning kLook (-3158) until the program
 * reads the error with OTRcvUDErr. A real program does exactly this, then waits and sends again. There is no OT call in this build that says "the interface is up"
 * (no OTInetGetInterfaceInfo in any D11E4 library), so the program retries with a pause. */
static int g_uderr_cleared;
static void clear_uderr(void *ep)
{
    static uint8_t ea[16];
    UDErrRec ue;
    int32_t l = OTLook(ep);
    OSStatus r = -1;
    ue.addr.maxlen = 16; ue.addr.len = 0; ue.addr.buf = ea; ue.opt.maxlen = ue.opt.len = 0; ue.opt.buf = NULL; ue.error = 0;
    if (l > 0 && (l & EV_UDERR)) r = OTRcvUDErr(ep, &ue);
    g_uderr_cleared++;
    if (g_uderr_cleared <= 3) { begin("UDERR cleared: OTLook="); put_signed(l); put(" OTRcvUDErr="); put_signed(r); put(" error="); put_signed(ue.error); emit(); }
}

/* ---- UDP ---- */
static int udp_once(void *ep, const uint8_t *tx, uint32_t n, uint8_t *rx, uint32_t ticks, long *serr)
{
    static uint8_t a[16], b[16];
    UDataRec u;
    uint32_t fl = 0, t0 = TickCount();
    OSStatus r;
    inet_addr(a, PEER_IP, 7);
    u.addr.maxlen = 16; u.addr.len = 16; u.addr.buf = a;
    u.opt.maxlen = u.opt.len = 0; u.opt.buf = NULL;
    u.udata.maxlen = n; u.udata.len = n; u.udata.buf = (uint8_t *)tx;
    r = OTSndUData(ep, &u);
    *serr = r;
    if (r == kLook) clear_uderr(ep);
    if (r != 0) return -1;
    for (;;) {
        u.addr.maxlen = 16; u.addr.len = 0; u.addr.buf = b;
        u.opt.maxlen = u.opt.len = 0; u.opt.buf = NULL;
        u.udata.maxlen = 1600; u.udata.len = 0; u.udata.buf = rx;
        r = OTRcvUData(ep, &u, &fl);
        if (r == 0) return (int)u.udata.len;
        if (r == kLook) { *serr = r; clear_uderr(ep); return -1; }          /* an error indication came back: read it, the caller waits and sends again */
        if (r != kNoData) { *serr = r; return -2; }
        if (TickCount() - t0 >= ticks) return -3;
        wait_ticks(1);
    }
}
static void udp_phase(void)
{
    static uint8_t tx[1600], rx[1600];
    void *ep;
    uint32_t i, t0 = TickCount();
    int got = 0, n = 0;
    ep = open_ep("udp");
    if (ep == NULL || bind_any(ep, "udp") != 0) { fail("udp open/bind", 0); return; }
    for (i = 0; i < 16; i++) tx[i] = gen(i, 5);
    while (!got && TickCount() - t0 < 60u * 120u) {
        long serr = 0;
        int r;
        n++;
        r = udp_once(ep, tx, 16, rx, 60u * 4u, &serr);
        begin("UDP small try #"); put_signed(n); put(" send_result="); put_signed(serr); put(" answer="); put_signed(r); emit();
        if (r == 16) {
            int ok = 1;
            for (i = 0; i < 16; i++) if (rx[i] != tx[i]) ok = 0;
            begin("UDP echo 16 bytes: "); put(ok ? "PASS byte-exact (the address is set and the path works)" : "FAIL bytes differ"); emit();
            if (!ok) { fail("udp small bytes", 0); break; }
            got = 1; NR_COUNT(gNrUdp);
        } else if (r == -1) wait_ticks(60u * 3u);
    }
    if (!got) fail("udp small: no echo within 120 s (no address, ARP or route)", 0);
    else {
        long serr = 0;
        int r, ok = 1;
        for (i = 0; i < 1400; i++) tx[i] = gen(i, 9);
        r = udp_once(ep, tx, 1400, rx, 60u * 10u, &serr);
        for (i = 0; r == 1400 && i < 1400; i++) if (rx[i] != tx[i]) ok = 0;
        begin("UDP echo 1400 bytes: answer="); put_signed(r); put(" send_result="); put_signed(serr); put(r == 1400 && ok ? " PASS byte-exact" : " FAIL"); emit();
        if (!(r == 1400 && ok)) fail("udp 1400", r); else NR_COUNT(gNrUdp);
    }
    (void)OTUnbind(ep);
    begin("udp closed -> "); put_signed(OTCloseProvider(ep)); emit();
}

/* ---- TCP ---- */
static int32_t wait_look(void *ep, int32_t mask, uint32_t ticks)
{
    uint32_t t0 = TickCount();
    int32_t l = 0;
    while (TickCount() - t0 < ticks) { l = OTLook(ep); if (l < 0 || (l & mask)) break; wait_ticks(6); }
    return l;
}
#ifndef NE_SLOW
static int tcp_echo(void *ep, uint32_t n, uint32_t seed, const char *what)
{
    static uint8_t tx[4200], rx[4200];
    uint32_t sent = 0, got = 0, fl = 0, t0 = TickCount(), i, stall = 0;
    for (i = 0; i < n; i++) tx[i] = gen(i, seed);
    while ((sent < n || got < n) && TickCount() - t0 < 60u * 90u) {
        int progress = 0;
        if (sent < n) {
            int32_t r = OTSnd(ep, tx + sent, n - sent, 0);
            if (r > 0) { sent += (uint32_t)r; progress = 1; }
            else if (r != kFlow && r != kNoData) { begin("OTSnd result="); put_signed(r); emit(); fail(what, r); return -1; }
        }
        {
            int32_t r = OTRcv(ep, rx + got, 4200u - got, &fl);
            if (r > 0) { got += (uint32_t)r; progress = 1; }
            else if (r != kNoData) { begin("OTRcv result="); put_signed(r); emit(); fail(what, r); return -2; }
        }
        if (!progress) { stall++; wait_ticks(3); }
    }
    {
        int ok = (sent == n && got == n);
        for (i = 0; ok && i < n; i++) if (rx[i] != tx[i]) ok = 0;
        begin("TCP echo "); put(what); put(": sent="); put_signed((long)sent); put(" got="); put_signed((long)got); put(" stalls="); put_signed((long)stall); put(ok ? " PASS byte-exact" : " FAIL"); emit();
        if (!ok) { fail(what, (long)got); return -3; }
    }
    NR_COUNT(gNrTcp);
    return 0;
}
#endif
#ifdef NE_SLOW
/* round 36c (R4 slow reader): the peer (tcp_partner --mode slow) consumes a few bytes per tick and never echoes, so the receive window closes.  Send NE_SLOW_BYTES, count how often the stack said
 * 'flow control' (kFlow), do not read, then close orderly.  PASS = every byte accepted by OTSnd within the time limit; the peer log must show CONN closed rx=NE_SLOW_BYTES. */
#ifndef NE_SLOW_BYTES
#define NE_SLOW_BYTES 12000u
#endif
static int tcp_slow_send(void *ep)
{
    static uint8_t tx[1000];
    uint32_t sent = 0, flow = 0, t0 = TickCount(), i;
    while (sent < NE_SLOW_BYTES && TickCount() - t0 < 60u * 150u) {
        uint32_t n = NE_SLOW_BYTES - sent; int32_t r;
        if (n > sizeof tx) n = sizeof tx;
        for (i = 0; i < n; i++) tx[i] = gen(sent + i, 31);
        r = OTSnd(ep, tx, n, 0);
        if (r > 0) sent += (uint32_t)r;
        else if (r == kFlow) { flow++; wait_ticks(6); }
        else { begin("OTSnd result="); put_signed(r); emit(); fail("slow send", r); return -1; }
    }
    begin("TCP slow send: sent="); put_signed((long)sent); put(" flow_stalls="); put_signed((long)flow); put(" ticks="); put_signed((long)(TickCount() - t0)); put(sent == NE_SLOW_BYTES ? " PASS" : " FAIL"); emit();
    if (sent != NE_SLOW_BYTES) { fail("slow send incomplete", (long)sent); return -2; }
    return 0;
}
#endif
static void tcp_phase(void)
{
    void *ep;
    CallRec call;
    static uint8_t a[16];
    OSStatus r;
    int32_t l;
    int connected = 0;
    ep = open_ep("tcp");
    if (ep == NULL || bind_any(ep, "tcp") != 0) { fail("tcp open/bind", 0); return; }
    inet_addr(a, PEER_IP, 7);
    call.addr.maxlen = 16; call.addr.len = 16; call.addr.buf = a;
    call.opt.maxlen = call.opt.len = 0; call.opt.buf = NULL;
    call.udata.maxlen = call.udata.len = 0; call.udata.buf = NULL;
    call.sequence = 0;
    r = OTConnect(ep, &call, NULL);
    begin("OTConnect 10.0.0.3:7 result="); put_signed(r); emit();
    if (r == 0) connected = 1;
    else if (r != kNoData) { fail("OTConnect", r); goto done; }
    if (!connected) {
        l = wait_look(ep, EV_CONNECT | EV_DISCONNECT, 60u * 30u);
        begin("OTLook after connect = "); put_signed(l); emit();
        if (l < 0 || !(l & EV_CONNECT)) { fail("tcp connect (no T_CONNECT)", l); goto done; }
        r = OTRcvConnect(ep, NULL);
        begin("OTRcvConnect result="); put_signed(r); emit();
        if (r != 0) { fail("OTRcvConnect", r); goto done; }
    }
    say("TCP connected to the peer");
#ifdef NE_SLOW
    if (tcp_slow_send(ep) != 0) goto done;
    NR_COUNT(gNrTcp);
#else
    if (tcp_echo(ep, 100, 21, "100 bytes") != 0) goto done;
    if (tcp_echo(ep, 4000, 22, "4000 bytes (more than one segment)") != 0) goto done;
#endif
#ifdef NE_PANEL
    {   /* the connection is open and byte-exact so far: report, then hold it open while a driver looks at the TCP/IP panel */
        char dt[40]; EventRecord pev; uint32_t ph = TickCount();
        dt[0] = '\0'; nr_kv(dt, sizeof dt, "udp", gNrUdp); nr_kv(dt, sizeof dt, "tcp", gNrTcp); nr_kv(dt, sizeof dt, "open", 1);
        nr_report("NetEcho", !gFail, dt);
        say("NE_PANEL: connection held open");
        while (TickCount() - ph < NE_PANEL_TICKS) (void)WaitNextEvent(0, &pev, 30, 0);
    }
#endif
    r = OTSndOrderlyDisconnect(ep);
    begin("OTSndOrderlyDisconnect result="); put_signed(r); emit();
    if (r != 0) { fail("OTSndOrderlyDisconnect", r); goto done; }
    l = wait_look(ep, EV_ORDREL | EV_DISCONNECT, 60u * 30u);
    begin("OTLook after our close = "); put_signed(l); emit();
    if (l > 0 && (l & EV_ORDREL)) {
        r = OTRcvOrderlyDisconnect(ep);
        begin("OTRcvOrderlyDisconnect result="); put_signed(r); put(r == 0 ? " clean close both ways PASS" : " FAIL"); emit();
        if (r != 0) fail("OTRcvOrderlyDisconnect", r);
    } else fail("no orderly release from the peer", l);
done:
    (void)OTUnbind(ep);
    begin("tcp closed -> "); put_signed(OTCloseProvider(ep)); emit();
}

void NetEchoMain(void);
void NetEchoMain(void)
{
    EventRecord ev;
    uint32_t t0 = TickCount();
    OSStatus err = 0, r;
    void *ctl;
    int ok1 = 0, ok2 = 0;
    InitGraf((uint8_t *)gQD + 202);
    InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(0); InitCursor(); FlushEvents(0xFFFFu, 0);
    say("NetEcho started (step e4: TCP/IP over the linked driver, UDP and TCP echo with the closed-network peer)");
    while (TickCount() - t0 < 60u * 5u) (void)WaitNextEvent(0, &ev, 60, 0);
    r = InitOpenTransport();
    begin("InitOpenTransport result="); put_signed(r); emit();
    ctl = OTStreamOpen("rawip", 0, &err);
    begin("control stream rawip="); put_hex((uint32_t)(uintptr_t)ctl); put(" err="); put_signed(err); emit();
    if (ctl == 0 || err != 0) { fail("open control stream", err); say("NETECHO RESULT FAIL");
#ifdef NR_REPORT
        nr_report("NetEcho", 0, "udp=0 tcp=0 fail=1"); wait_ticks(60u * 10u);
#endif
        return; }
    (void)link_lower(ctl, 1, &ok1);
    if (ok1) (void)link_lower(ctl, 2, &ok2);
    if (ok1 && ok2) {
        say("TCP/IP ON: both lower streams linked");
        np_seed_start(ctl);
        udp_phase();
        if (!gFail) tcp_phase();
        wait_ticks(60u * 3u);
        np_seed_refresh(ctl);
    }
    say("OFF: closing the control stream (DHCPRELEASE expected)");
    err = OTStreamClose(ctl);
    begin("control stream closed -> "); put_signed(err); emit();
    if (err != 0) fail("close control stream", err);
    wait_ticks(60u * 5u);
    say("TCP/IP OFF");
    begin(gFail ? "NETECHO RESULT FAIL" : "NETECHO RESULT DONE"); emit();
#ifdef NR_REPORT
    {   char dt[48]; dt[0] = '\0';
        nr_kv(dt, sizeof dt, "udp", gNrUdp); nr_kv(dt, sizeof dt, "tcp", gNrTcp); nr_kv(dt, sizeof dt, "fail", gFail);
        nr_report("NetEcho", !gFail, dt);
        wait_ticks(60u * 10u);      /* the window stays up for 10 s */
    }
#endif
}
