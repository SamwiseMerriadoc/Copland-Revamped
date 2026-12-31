/* nettep.c - "NetEntropyProbe" (round 35; test program, never shipped): drives the TCP/IP Holder through the REAL guest glue (as NetBackend) while the host harness types, holds a key and moves the
 * mouse through the emulator (run_net44.py). The probe prints "NETEP PHASE n GO kind=K secs=S" and "NETEP PHASE n END"; the harness reacts to GO (K: T = type + mouse, H = hold one key down
 * for 6 s, N = nothing). The credited counts come from the module's own test-build line INPUTSTAT (otmod_core.c); the holder prints "entropy:" lines. Nothing is written, no address printed.
 * Variant NETEP_KILLED=0 (round 35c: the held key comes FIRST, while the input pool is still far below its cap of 32, so a credit for the repeats would show): phases 1 hold a key (on), 2 type (on), 3 quit the holder and type (off), 4 start again and type, end.
 * Variant NETEP_KILLED=1 (the holder is built with HOLDER_SELFTEST_S so it ends WITHOUT closing anything): 1 type (on), 2 type across the holder's death, 3 start again and type, end. */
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

#ifndef NETEP_KILLED
#define NETEP_KILLED 0
#endif

static uint32_t gQD[52];
static char gLine[200];
static uint32_t gLen;
static void put(const char *s) { while (*s && gLen < sizeof gLine - 1) gLine[gLen++] = *s++; gLine[gLen] = '\0'; }
static void put_num(long v) { char d[14]; int n = 0; unsigned long u = v < 0 ? 0ul - (unsigned long)v : (unsigned long)v; if (v < 0) put("-"); do { d[n++] = (char)('0' + u % 10ul); u /= 10ul; } while (u && n < 12); while (n && gLen < sizeof gLine - 1) gLine[gLen++] = d[--n]; gLine[gLen] = '\0'; }
static void begin(void) { gLen = 0; put("NETEP: t="); put_num((long)TickCount()); put(" "); }
static void emit(void) { gLine[gLen] = '\0'; dprintf(0, gLine); }
static void say(const char *s) { begin(); put(s); emit(); }

static int gN;
static void phase_go(char kind, int secs)
{
    gN++;
    begin(); put("NETEP PHASE "); put_num(gN); put(" GO kind="); gLine[gLen++] = kind; gLine[gLen] = '\0'; put(" secs="); put_num(secs); emit();
    tbg_wait(0, 60u * (uint32_t)secs);
    begin(); put("NETEP PHASE "); put_num(gN); put(" END"); emit();
}

void NetEntropyProbeMain(void);
void NetEntropyProbeMain(void)
{
    static TbGuest g;
    TbOs os; TcBackend b; TcSession ses; TcSettings s; TcInfo i; TcView v;
    uint32_t t0; int e, ok = 1, connected = 0, k;
    InitGraf((uint8_t *)gQD + 202);
    InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(0); InitCursor(); FlushEvents(0xFFFFu, 0);
    say("NetEntropyProbe started");
    { EventRecord ev; uint32_t t = TickCount(); while (TickCount() - t < 60u * 5u) (void)WaitNextEvent(0, &ev, 60, 0); }
    (void)InitOpenTransport();
    tb_guest_os(&os, &g); tb_make(&b, &os);
    tc_defaults(&s); s.connect = TC_CONNECT_ETHERNET;
    for (k = 0; k < (int)sizeof ses; k++) ((char *)&ses)[k] = 0;
    e = tb_guest_open(&g);
    if (e != 0) { say("FAIL no network module"); ok = 0; }
    for (k = 0; ok && k < 2; k++) {                                   /* round 0: the first start; round 1 (killed variant, or after the quit): start again */
        if (k == 1 && !NETEP_KILLED) break;
        if (k == 1) { tc_poll(&b, &ses, &s, 0, &i, &v); tc_mark_stopped(&ses); }
        if (k == 0 || NETEP_KILLED) {
            e = tc_connect(&b, &ses, &s, 0); begin(); put("tc_connect -> "); put_num(e); emit();
            if (e != 0) { ok = 0; say("FAIL tc_connect"); break; }
            connected = 0; t0 = TickCount();
            while (TickCount() - t0 < 60u * 75u) {
                tc_poll(&b, &ses, &s, (TickCount() - t0) / 60u, &i, &v);
                if (v.state == TC_STATE_CONNECTED) { connected = 1; break; }
                tbg_wait(0, 60);
            }
            if (!connected) { say("FAIL never connected"); ok = 0; break; }
            say("connected");
        }
        if (k == 0) {
            if (NETEP_KILLED) { phase_go('T', 22); phase_go('T', 30); }      /* the holder ends in the middle of the second one (HOLDER_SELFTEST_S) */
            else { phase_go('H', 14); phase_go('T', 22); }
        } else {
            phase_go('T', 22);
        }
    }
    if (ok && !NETEP_KILLED) {
        t0 = TickCount(); e = tc_disconnect(&b, &ses); begin(); put("tc_disconnect -> "); put_num(e); put(" after ticks "); put_num((long)(TickCount() - t0)); emit();
        tbg_wait(0, 60u * 3u);
        phase_go('T', 16);                                             /* TCP/IP is off: nothing may be sent */
        e = tc_connect(&b, &ses, &s, 0); begin(); put("tc_connect (again) -> "); put_num(e); emit();
        t0 = TickCount(); connected = 0;
        while (TickCount() - t0 < 60u * 75u) { tc_poll(&b, &ses, &s, (TickCount() - t0) / 60u, &i, &v); if (v.state == TC_STATE_CONNECTED) { connected = 1; break; } tbg_wait(0, 60); }
        if (!connected) { say("FAIL never connected again"); ok = 0; } else { say("connected again"); phase_go('T', 22); }
    }
    if (ok) { e = tc_disconnect(&b, &ses); begin(); put("tc_disconnect (end) -> "); put_num(e); emit(); tbg_wait(0, 60u * 3u); }
    tb_guest_close(&g);
    say(ok ? "NETEP RESULT DONE" : "NETEP RESULT FAIL");
}
