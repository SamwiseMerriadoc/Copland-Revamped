/* nettr.c - "NetR2" / "NetR3" / "NetR5" (round 33; one source, three programs by -DNT_SCEN=2|3|5): TCP behaviours on the guest that the host tests cover only inside the stack
 * (TEST_PLAN_TCP_TRAFFIC.md R2, R3, R5). Closed network only: the peer is tcp_partner (10.0.0.3, echo port 7). Freestanding C99, test program, never shipped.
 *   R2 silence : the peer goes silent after a few frames (tcp_partner --silent-after N). The program sends 200 B every 0.5 s for 25 s into the silence (it must never hang or give up by itself),
 *                then OTSndOrderlyDisconnect + OTCloseProvider; the close must RETURN within 60 s.   Result line: "NETTR R2 RESULT DONE|FAIL".
 *   R3 holder killed : TCP/IP is switched on by the holder (not by this program). The program connects (retrying up to 150 s), echoes 100 B every second, and watches OTLook: when the holder dies
 *                the module switches TCP/IP off (fail closed) and the connection must END (T_DISCONNECT, M_ERROR, or an error from OTSnd/OTRcv) within 60 s; it prints how, then cleans up.
 *   R5 reset   : tcp_partner --mode reset --reset-after 1000. The program sends 100 B every 0.3 s (the peer does not echo in this mode); a T_DISCONNECT with a reason must come within 60 s of the 1000th byte.
 * Every step prints "NETTR: ..." (with the tick count); the end line "NETTR Rn RESULT DONE" or "NETTR Rn RESULT FAIL". */
#include <stddef.h>
#include <stdint.h>

#ifndef NT_SCEN
#define NT_SCEN 2
#endif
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
extern OSStatus OTSndDisconnect(void *ep, void *call);
extern OSStatus OTRcvDisconnect(void *ep, void *discon);
extern void *OTCreateConfiguration(const char *path);
extern void *OTStreamOpen(const char *name, uint32_t flags, OSStatus *err);
extern OSStatus OTStreamClose(void *s);
extern OSStatus OTStreamIoctl(void *s, uint32_t cmd, void *data);

typedef struct { uint32_t maxlen, len; uint8_t *buf; } NetBuf;
typedef struct { NetBuf addr; uint32_t qlen; } BindRec;
typedef struct { NetBuf addr, opt, udata; int32_t sequence; } CallRec;
typedef struct { NetBuf udata; int32_t reason; int32_t sequence; } DisconRec;
enum { EV_CONNECT = 0x0002, EV_DATA = 0x0004, EV_DISCONNECT = 0x0010, EV_ORDREL = 0x0080, kNoData = -3162, kLook = -3158, kFlow = -3161 };
#define I_LINK_ 0x410Cu
#define PEER_IP 0x0A000003u

#ifdef NR_REPORT      /* test-only option: nr_report (netresult.h): ":NetRn Result" file + one window line, PASS/FAIL and counts only */
#include "netresult.h"
#endif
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
static void begin(const char *s) { gLen = 0; put("NETTR: t="); put_signed((long)TickCount()); put(" "); put(s); }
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

#if NT_SCEN != 3
static int link_lower(void *ctl, int which)
{
    static const char *const names[] = { "enet0", "macegrc-", "enet" };
    OSStatus err = 0;
    void *s = 0;
    unsigned i;
    for (i = 0; i < 3u; i++) {
        err = 0;
        s = OTStreamOpen(names[i], 0, &err);
        if (s != 0 && err == 0) break;
        s = 0;
    }
    if (s == 0) { fail("open lower stream", err); return 0; }
    err = OTStreamIoctl(ctl, I_LINK_, s);
    begin("I_LINK lower #"); put_signed(which); put(" -> "); put_signed(err); emit();
    (void)OTStreamClose(s);
    if (err < 0) { fail("I_LINK", err); return 0; }
    return 1;
}
#endif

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
/* connect to the peer, trying again every 3 s (no address yet, ARP, DHCP): up to `ticks`; returns the endpoint or NULL */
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
#if NT_SCEN != 5
static int echo_once(void *ep, uint32_t n, uint32_t *got_out)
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
    *got_out = got;
    return (sent == n && got == n) ? 0 : -9999;
}

#endif

#if NT_SCEN == 2
static void scenario(void *ep)
{
    static uint8_t tx[200], rx[256];
    uint32_t got = 0, sent_total = 0, t0, fl = 0, tc;
    int32_t r, l;
    int i;
    if (echo_once(ep, 100, &got) != 0) { fail("first echo (silence started too early or no connection)", (long)got); return; }
    say("R2: the first 100 bytes were echoed: the connection works; the peer goes silent from now on");
    for (i = 0; i < 200; i++) tx[i] = (uint8_t)i;
    t0 = TickCount();
    while (TickCount() - t0 < 60u * 25u) {
        r = OTSnd(ep, tx, 200, 0);
        if (r > 0) sent_total += (uint32_t)r;
        else if (r != kFlow && r != kNoData) { begin("R2: OTSnd result="); put_signed(r); put(" (the connection ended by itself)"); emit(); break; }
        r = OTRcv(ep, rx, sizeof rx, &fl);
        l = OTLook(ep);
        if (l > 0 && (l & (EV_DISCONNECT | EV_ORDREL))) { begin("R2: the connection ended by itself, look="); put_signed(l); emit(); break; }
        wait_ticks(30);
    }
    begin("R2: sent into the silence: "); put_signed((long)sent_total); put(" bytes in 25 s"); emit();
    r = OTSndOrderlyDisconnect(ep);
    begin("R2: OTSndOrderlyDisconnect result="); put_signed(r); emit();
    tc = TickCount();
    r = OTCloseProvider(ep);
    begin("R2: OTCloseProvider returned "); put_signed(r); put(" after ticks="); put_signed((long)(TickCount() - tc)); emit();
    if (TickCount() - tc > 60u * 60u) fail("close took longer than 60 s", (long)(TickCount() - tc));
}
#elif NT_SCEN == 3
static void scenario(void *ep)
{
    uint32_t got = 0, round = 0, t0 = TickCount();
    int r = 0;
    say("R3: connected; echoing 100 bytes every second; waiting for the holder to die (TCP/IP is then switched off)");
    for (;;) {
        int32_t l = OTLook(ep);
        if (l < 0 || (l & (EV_DISCONNECT | EV_ORDREL))) { begin("R3: CONNECTION ENDED by look="); put_signed(l); put(" after echo rounds="); put_signed((long)round); emit(); break; }
        r = echo_once(ep, 100, &got);
        if (r != 0) { begin("R3: CONNECTION ENDED by an error from OTSnd/OTRcv: "); put_signed(r); put(" after echo rounds="); put_signed((long)round); emit(); break; }
        round++;
        if (round % 5 == 1) { begin("R3: round "); put_signed((long)round); put(" echoed"); emit(); }
        wait_ticks(60);
        if (TickCount() - t0 > 60u * 200u) { fail("the connection is still alive 200 s after it began (the holder should have died)", (long)round); break; }
    }
    {
        DisconRec d;
        static uint8_t u[8];
        OSStatus rr;
        d.udata.maxlen = 8; d.udata.len = 0; d.udata.buf = u; d.reason = 0; d.sequence = 0;
        if (OTLook(ep) > 0 && (OTLook(ep) & EV_DISCONNECT)) { rr = OTRcvDisconnect(ep, &d); begin("R3: OTRcvDisconnect result="); put_signed(rr); put(" reason="); put_signed(d.reason); emit(); }
    }
    begin("R3: OTUnbind -> "); put_signed(OTUnbind(ep)); emit();
    begin("R3: OTCloseProvider -> "); put_signed(OTCloseProvider(ep)); emit();
}
#else
static void scenario(void *ep)
{
    static uint8_t tx[100];
    uint32_t sent_total = 0, t0 = TickCount();
    int i;
    for (i = 0; i < 100; i++) tx[i] = (uint8_t)(i + 1);
    say("R5: sending 100 bytes every 0.3 s; the peer resets the connection after 1000 bytes");
    for (;;) {
        int32_t l = OTLook(ep), r;
        if (l < 0 || (l & EV_DISCONNECT)) {
            DisconRec d;
            static uint8_t u[8];
            OSStatus rr = 0;
            d.udata.maxlen = 8; d.udata.len = 0; d.udata.buf = u; d.reason = 0; d.sequence = 0;
            if (l > 0) rr = OTRcvDisconnect(ep, &d);
            begin("R5: T_DISCONNECT look="); put_signed(l); put(" OTRcvDisconnect="); put_signed(rr); put(" reason="); put_signed(d.reason);
            put(" bytes sent so far="); put_signed((long)sent_total); emit();
            if (l < 0 || rr != 0 || d.reason == 0) fail("no disconnect with a reason", d.reason);
            if (sent_total < 1000u) fail("disconnect came before 1000 bytes were sent", (long)sent_total);
            break;
        }
        if (l > 0 && (l & EV_ORDREL)) { fail("an orderly release instead of a reset", l); break; }
        r = OTSnd(ep, tx, 100, 0);
        if (r > 0) sent_total += (uint32_t)r;
        else if (r != kFlow && r != kNoData && r != kLook) { begin("R5: OTSnd result="); put_signed(r); emit(); }
        wait_ticks(18);
        if (TickCount() - t0 > 60u * 90u) { fail("no reset within 90 s", (long)sent_total); break; }
    }
    begin("R5: OTUnbind -> "); put_signed(OTUnbind(ep)); emit();
    begin("R5: OTCloseProvider -> "); put_signed(OTCloseProvider(ep)); emit();
}
#endif

void NetTrMain(void);
void NetTrMain(void)
{
    EventRecord ev;
    uint32_t t0 = TickCount();
    OSStatus r;
#if NT_SCEN != 3
    OSStatus err = 0;
#endif
    void *ctl = NULL, *ep;
    int up = 1;
    InitGraf((uint8_t *)gQD + 202);
    InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(0); InitCursor(); FlushEvents(0xFFFFu, 0);
    say("NetTr started (NT_SCEN " 
#if NT_SCEN == 2
        "2"
#elif NT_SCEN == 3
        "3"
#else
        "5"
#endif
        ")");
    while (TickCount() - t0 < 60u * 5u) (void)WaitNextEvent(0, &ev, 60, 0);
    r = InitOpenTransport();
    begin("InitOpenTransport result="); put_signed(r); emit();
#if NT_SCEN != 3
    ctl = OTStreamOpen("rawip", 0, &err);
    if (ctl == 0 || err != 0) { fail("open control stream", err); up = 0; }
    else if (!link_lower(ctl, 1) || !link_lower(ctl, 2)) up = 0;
    if (up) say("TCP/IP ON: both lower streams linked");
#else
    (void)ctl;
    say("R3: TCP/IP is switched on by the holder program, not here");
#endif
    if (up) {
        ep = connect_retry(60u * 150u);
        if (ep == NULL) fail("no TCP connection to the peer within 150 s (INVALID: nothing to judge)", 0);
        else scenario(ep);
    }
#if NT_SCEN != 3
    if (ctl != 0) { begin("OFF: closing the control stream -> "); put_signed(OTStreamClose(ctl)); emit(); }
#endif
    wait_ticks(60u * 3u);
    begin("NETTR R");
#if NT_SCEN == 2
    put("2");
#elif NT_SCEN == 3
    put("3");
#else
    put("5");
#endif
    put(gFail ? " RESULT FAIL" : " RESULT DONE"); emit();
#ifdef NR_REPORT
    {   char dt[48]; dt[0] = '\0';
        nr_kv(dt, sizeof dt, "scen", NT_SCEN); nr_kv(dt, sizeof dt, "up", up); nr_kv(dt, sizeof dt, "fail", gFail);
#if NT_SCEN == 2
        nr_report("NetR2", !gFail, dt);
#elif NT_SCEN == 3
        nr_report("NetR3", !gFail, dt);
#else
        nr_report("NetR5", !gFail, dt);
#endif
        wait_ticks(60u * 10u);      /* the window stays up for 10 s */
    }
#endif
}
