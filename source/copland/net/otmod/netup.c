/* netup.c - "NetUp" (round 10): switches TCP/IP on and off the way Apple's AppleTalk controller does (OTATalkControllerLib): open the control stream, open each lower stream to
 * the Ethernet driver, send I_LINK (0x410C) on the control stream with the lower stream, close our own handle of the lower stream. The control stream is HELD while TCP/IP is on;
 * closing it is "off" (the module unlinks, sends DHCPRELEASE if it holds a lease, tells open endpoints). Every step prints a line "NETUP: ..."; a failing step prints
 * "NETUP: FAIL step ..." and the program ends with "NETUP RESULT DONE" or "NETUP RESULT FAIL". Freestanding C99. Log prefix "NETUP:" (debugger link).
 * Compile-time settings (make NETUP_DEFS="-DNETUP_HOLD_S=120 ..."): NETUP_CTL control stream name (default "rawip": ONE shared core serves tcp, udp and rawip since round 11; only a rawip stream can be the control stream),
 * NETUP_HOLD_S seconds held (default 60; a click or key ends it earlier), NETUP_CYCLES on/off cycles (default 1), NETUP_GAP_S seconds off between cycles (default 5),
 * NETUP_KEEP_LOWER=1 keeps the user-band handles of the lower streams open until off (default 0 = close at once, as Apple does). */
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
static void begin(const char *s) { gLen = 0; put("NETUP: "); put(s); }
static void emit(void) { gLine[gLen] = '\0'; dprintf(0, gLine); }
static void say(const char *s) { begin(s); emit(); }


extern void *OTStreamOpen(const char *name, uint32_t flags, OSStatus *err);                     /* OTNativeClientLib */
extern OSStatus OTStreamClose(void *s);
extern OSStatus OTStreamIoctl(void *s, uint32_t cmd, void *data);                               /* ASSUMPTION: OSStatus OTStreamIoctl(StreamRef, UInt32 cmd, void *data) */

#ifndef NETUP_CTL
#define NETUP_CTL "rawip"
#endif
#ifndef NETUP_HOLD_S
#define NETUP_HOLD_S 60u
#endif
#ifndef NETUP_CYCLES
#define NETUP_CYCLES 1u
#endif
#ifndef NETUP_GAP_S
#define NETUP_GAP_S 5u
#endif
#ifndef NETUP_KEEP_LOWER
#define NETUP_KEEP_LOWER 0
#endif
#define I_LINK_ 0x410Cu
#include "netseed_prog.h"

static int gFail;
static void fail(const char *step, long code) { begin("FAIL step "); put(step); put(" result="); put_signed(code); emit(); gFail = 1; }

/* open one lower stream (the Ethernet port) under the first name that works and link it under the control stream */
static void *link_lower(void *ctl, int which, int *ok)
{
    static const char *const names[] = { "enet0", "macegrc-", "enet" };
    OSStatus err = 0;
    void *s = 0;
    unsigned i;
    *ok = 0;
    for (i = 0; i < 3u; i++) {
        err = 0;
        begin("open lower stream #"); put_signed(which); put(" name "); put(names[i]); emit();
        s = OTStreamOpen(names[i], 0, &err);
        begin("  -> stream="); put_hex((uint32_t)(uintptr_t)s); put(" err="); put_signed(err); emit();
        if (s != 0 && err == 0) break;
        s = 0;
    }
    if (s == 0) { fail("open lower stream", err); return 0; }
    err = OTStreamIoctl(ctl, I_LINK_, s);
    begin("I_LINK lower #"); put_signed(which); put(" -> "); put_signed(err); emit();
    if (err < 0) { fail("I_LINK", err); (void)OTStreamClose(s); return 0; }
    *ok = 1;
    if (!NETUP_KEEP_LOWER) {
        err = OTStreamClose(s);                                    /* Apple closes its own handle of a lower stream right after I_LINK */
        begin("closed our handle of lower #"); put_signed(which); put(" -> "); put_signed(err); emit();
        return 0;
    }
    return s;
}

static int hold(uint32_t seconds)
{
    EventRecord ev;
    uint32_t t0 = TickCount(), last = 0;
    while (TickCount() - t0 < seconds * 60u) {
        uint32_t el = (TickCount() - t0) / 60u;
        if (el >= last + 10u) { last = el; begin("TCP/IP is on, control stream held for "); put_signed((long)el); put(" s"); emit(); }
        if (WaitNextEvent(0x000Cu /* mouseDown | keyDown */, &ev, 6, 0) && (ev.what == 1u || ev.what == 3u)) { say("told to stop (click or key)"); return 1; }
    }
    return 0;
}

void NetUpMain(void);
void NetUpMain(void)
{
    EventRecord ev;
    uint32_t t0 = TickCount(), cyc;
    OSStatus r;
    InitGraf((uint8_t *)gQD + 202);
    InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(0); InitCursor(); FlushEvents(0xFFFFu, 0);
    say("NetUp started (round 10: control stream + I_LINK for the two lower streams; nothing is sent to any network by this program)");
    while (TickCount() - t0 < 60u * 5u) (void)WaitNextEvent(0, &ev, 60, 0);
    r = InitOpenTransport();
    begin("InitOpenTransport result="); put_signed(r); emit();
    if (r != 0) fail("InitOpenTransport", r);
    for (cyc = 0; cyc < NETUP_CYCLES && !gFail; cyc++) {
        OSStatus err = 0;
        void *ctl, *l1 = 0, *l2 = 0;
        int ok1 = 0, ok2 = 0, told;
        uint32_t g0;
        begin("cycle "); put_signed((long)cyc + 1); put(" of "); put_signed((long)NETUP_CYCLES); put(": ON, control stream "); put(NETUP_CTL); emit();
        ctl = OTStreamOpen(NETUP_CTL, 0, &err);
        begin("  control stream="); put_hex((uint32_t)(uintptr_t)ctl); put(" err="); put_signed(err); emit();
        if (ctl == 0 || err != 0) { fail("open control stream", err); break; }
        l1 = link_lower(ctl, 1, &ok1);
        if (ok1) l2 = link_lower(ctl, 2, &ok2);
        if (ok1 && ok2) { say("TCP/IP ON: both lower streams linked (IP first, ARP second)"); np_seed_start(ctl); told = hold(NETUP_HOLD_S); np_seed_refresh(ctl); (void)told; }
        say("OFF: closing the control stream");
        if (l1) (void)OTStreamClose(l1);
        if (l2) (void)OTStreamClose(l2);
        err = OTStreamClose(ctl);
        begin("  control stream closed -> "); put_signed(err); emit();
        if (err != 0) fail("close control stream", err);
        say("TCP/IP OFF");
        g0 = TickCount();
        if (cyc + 1u < NETUP_CYCLES) while (TickCount() - g0 < NETUP_GAP_S * 60u) (void)WaitNextEvent(0, &ev, 30, 0);
    }
    begin(gFail ? "NETUP RESULT FAIL" : "NETUP RESULT DONE"); emit();
}
