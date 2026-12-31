/* nettb.c - "NetBackend" (round 34; test program, never shipped): the panel's TcBackend over the REAL guest glue of tcpip_backend.h, with the panel logic of tcpip_settings.h.
 * Settings: Connect via Ethernet, DHCP. Sequence: bind OTInetClientLib, keep ONE dnr handle, tc_connect (saves the settings file, launches ":Mac OS Folder:TCP/IP Holder"),
 * poll every second for up to 60 s until "Connected", hold 10 s, tc_disconnect (quit event), poll until "off", print the views. Result line: "NETBACK RESULT DONE" or "FAIL".
 * Closed network only (the peer is tcp_partner). The program prints the status texts, never an address. */
#include <stddef.h>
#include <stdint.h>

typedef int16_t OSErr;
typedef uint8_t Boolean;
typedef struct { int16_t vRefNum; uint16_t rest[34]; } FSSpec;
enum { noErr = 0, fnfErr = -43, dupFNErr = -48, fsRdPerm = 1, fsRdWrPerm = 3, kOnSystemDisk = -32768 };
#define FOURCC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))
typedef struct { uint16_t what; uint32_t message; uint32_t when; int16_t v, h; uint16_t modifiers; } EventRecord;
extern void dprintf(uint32_t unused, const char *format, ...);
extern void InitGraf(void *thePortField);
extern void InitFonts(void);
extern void InitWindows(void);
extern void InitMenus(void);
extern void TEInit(void);
extern void InitDialogs(void *resumeProc);
extern void InitCursor(void);
extern void FlushEvents(uint16_t whichMask, uint16_t stopMask);
extern int32_t InitOpenTransport(void);
typedef int32_t OSStatus;

#define TB_GUEST_GLUE
#include "../../system/tcpip_backend.h"

#ifndef NETBK_MODE
#define NETBK_MODE 0        /* round 36c: 1 = TWO QUICK CONNECTS (tc_connect three times in a row, then the normal path: one holder only); 2 = CONNECT WHILE THE HOLDER IS QUITTING (after tc_disconnect returns, tc_connect again at once, three times) */
#endif
#ifndef NETBK_ROUNDS
#define NETBK_ROUNDS 1      /* round 35e: -DNETBK_ROUNDS=5 = five times Connect, hold 3 s, Disconnect in one run (the panel's own path, no entropy probe): F-80 before/after runs */
#endif
static uint32_t gQD[52];
static char gLine[240];
static uint32_t gLen;
static void put(const char *s) { while (*s && gLen < sizeof gLine - 1) gLine[gLen++] = *s++; gLine[gLen] = '\0'; }
static void put_num(long v) { char d[14]; int n = 0; unsigned long u = v < 0 ? 0ul - (unsigned long)v : (unsigned long)v; if (v < 0) put("-"); do { d[n++] = (char)('0' + u % 10ul); u /= 10ul; } while (u && n < 12); while (n && gLen < sizeof gLine - 1) gLine[gLen++] = d[--n]; gLine[gLen] = '\0'; }
static void begin(void) { gLen = 0; put("NETBACK: t="); put_num((long)TickCount()); put(" "); }
static void emit(void) { gLine[gLen] = '\0'; dprintf(0, gLine); }
static void say(const char *s) { begin(); put(s); emit(); }

static void view_line(const char *tag, const TcView *v, const TcInfo *i)
{
    char text[100];
    tc_status_text(text, v, i);
    begin(); put(tag); put(" have="); put_num(i->have); put(" on="); put_num(i->on); put(" holder_state="); put_num((long)i->holder_state); put(" view="); put_num(v->state);
    put(" can_connect="); put_num(v->can_connect); put(" can_disconnect="); put_num(v->can_disconnect); put(" TEXT=["); put(text); put("]"); emit();
}

void NetBackendMain(void);
void NetBackendMain(void)
{
    static TbGuest g;
    TbOs os;
    TcBackend b;
    TcSession ses;
    TcSettings s;
    TcInfo i;
    TcView v;
    uint32_t t0, last = 0xFFFFFFFFu;
    int e, ok = 1, connected = 0, rnd;
    InitGraf((uint8_t *)gQD + 202);
    InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(0); InitCursor(); FlushEvents(0xFFFFu, 0);
    say("NetBackend started");
    { EventRecord ev; uint32_t t = TickCount(); while (TickCount() - t < 60u * 5u) (void)WaitNextEvent(0, &ev, 60, 0); }
    (void)InitOpenTransport();
    tb_guest_os(&os, &g);
    tb_make(&b, &os);
    tc_defaults(&s); s.connect = TC_CONNECT_ETHERNET;
    for (e = 0; e < (int)sizeof ses; e++) ((char *)&ses)[e] = 0;
    e = tb_guest_open(&g);
    begin(); put("tb_guest_open -> "); put_num(e); put(" ports() -> "); put_num(b.ports(b.ctx)); emit();
    begin(); put("async: bound="); put_num(g.bound); put(" up_start="); put_num(g.up_start != 0); put(" up_poll="); put_num(g.up_poll != 0); put(" err="); put_num(g.status_state.err); put(" begins="); put_num((long)g.status_state.begins); put(" transient="); put_num((long)g.status_state.transient); put(" pending="); put_num(g.status_state.pending); emit();
    if (e != 0) { say("FAIL no network module"); ok = 0; }
    for (rnd = 0; ok && rnd < NETBK_ROUNDS; rnd++) {
    connected = 0; last = 0xFFFFFFFFu;
    if (ok) {
        t0 = TickCount();
        e = tc_connect(&b, &ses, &s, 0);
        begin(); put("tc_connect -> "); put_num(e); put(" (0 = ok, else TC_E_x) after ticks "); put_num((long)(TickCount() - t0)); emit();
        if (e != 0) { ok = 0; say("FAIL tc_connect"); }
#if NETBK_MODE == 1
        { int q; for (q = 2; ok && q <= 3; q++) { e = tc_connect(&b, &ses, &s, 0); begin(); put("quick tc_connect #"); put_num(q); put(" -> "); put_num(e); emit(); if (e != 0) { ok = 0; say("FAIL quick tc_connect"); } } }
#endif
    }
    if (ok) {
        t0 = TickCount();
        while (TickCount() - t0 < 60u * 75u) {
            uint32_t sec = (TickCount() - t0) / 60u;
            tc_poll(&b, &ses, &s, sec, &i, &v);
            if (v.state != (int)last) { view_line("poll", &v, &i); last = (uint32_t)v.state; }
            if (v.state == TC_STATE_CONNECTED) { connected = 1; break; }
            tbg_wait(0, 60);
        }
        if (!connected) { say("FAIL never connected"); ok = 0; }
    }
    if (ok) {
        begin(); put("round "); put_num(rnd + 1); put(" of "); put_num(NETBK_ROUNDS); put(": connected, holding"); emit();
        tbg_wait(0, 60u * (NETBK_ROUNDS > 1 ? 3u : 10u));
        t0 = TickCount();
        e = tc_disconnect(&b, &ses);
        begin(); put("tc_disconnect -> "); put_num(e); put(" after ticks "); put_num((long)(TickCount() - t0)); emit();
        if (e != 0) { ok = 0; say("FAIL tc_disconnect"); }
#if NETBK_MODE == 2
        if (ok && rnd + 1 < NETBK_ROUNDS) { say("next Connect at once (the stack may still be switching off)"); continue; }
#endif
        tbg_wait(0, 60u * 3u);
        tc_poll(&b, &ses, &s, 0, &i, &v);
        view_line("after disconnect", &v, &i);
        if (v.state != TC_STATE_OFF) { ok = 0; say("FAIL not off after disconnect"); }
        begin(); put("holder process still there: "); put_num(tbg_holder_running(0)); emit();
        if (tbg_holder_running(0)) { ok = 0; say("FAIL holder still running"); }
    }
    }
    tb_guest_close(&g);
    say(ok ? "NETBACK RESULT DONE" : "NETBACK RESULT FAIL");
}
