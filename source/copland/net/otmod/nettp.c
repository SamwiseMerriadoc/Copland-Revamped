/* nettp.c - "NetPanelK" / "NetPanelR" (round 33; one source, NT_KEEP=1|0): a stand-in for the TCP/IP panel's polling, closed network only, test program, never shipped.
 * It asks the network module the way the panel will (CNetOpen / CNetStatus, TcInfo, tc_view, tc_status_text from the host-tested tcpip_settings.h) once per second for 150 s and prints
 * a line whenever anything changes. NT_KEEP=1: ONE dnr stream is opened at the start and kept (an open panel window holds the module loaded). NT_KEEP=0: open, ask, close every second
 * (the module may unload between the polls when nothing else keeps it).
 * Question (network plan step b): the holder dies while the panel is open: does the panel still know that TCP/IP was on and show "TCP/IP stopped. It can be started again."? */
#include <stddef.h>
#include <stdint.h>
#include "../../system/tcpip_settings.h"
#include "dnrcalls.h"

#ifndef NT_KEEP
#define NT_KEEP 1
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
extern OSStatus CNetOpen(void **h);
extern void CNetClose(void *h);
extern OSStatus CNetStatus(void *h, DnrcStatus *out);

static uint32_t gQD[52];
static char gLine[240];
static uint32_t gLen;
static void put(const char *s) { while (*s && gLen < sizeof gLine - 1) gLine[gLen++] = *s++; gLine[gLen] = '\0'; }
static void put_num(unsigned long u)
{
    char d[12];
    int n = 0;
    do { d[n++] = (char)('0' + u % 10ul); u /= 10ul; } while (u && n < 11);
    while (n && gLen < sizeof gLine - 1) gLine[gLen++] = d[--n];
    gLine[gLen] = '\0';
}
static void put_hex(uint32_t v)
{
    int i;
    put("0x");
    for (i = 28; i >= 0; i -= 4) { char c[2]; c[0] = "0123456789abcdef"[(v >> i) & 15u]; c[1] = '\0'; put(c); }
}
static void begin(void) { gLen = 0; put("NETPANEL: t="); put_num((unsigned long)TickCount()); put(" "); }
static void emit(void) { gLine[gLen] = '\0'; dprintf(0, gLine); }
static void wait_ticks(uint32_t ticks) { EventRecord ev; uint32_t t0 = TickCount(); while (TickCount() - t0 < ticks) (void)WaitNextEvent(0, &ev, 6, 0); }

void NetPanelMain(void);
void NetPanelMain(void)
{
    EventRecord ev;
    uint32_t t0 = TickCount(), seen_on = 0, last_sig = 0xFFFFFFFFu, n = 0;
    void *h = NULL;
    int wanted_on = 0, opened = 0;
    TcSettings s;
    OSStatus r;
    InitGraf((uint8_t *)gQD + 202);
    InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(0); InitCursor(); FlushEvents(0xFFFFu, 0);
    tc_defaults(&s);
    s.connect = TC_CONNECT_ETHERNET;                 /* the settings say "Connect via Ethernet" (the file the holder read) */
    begin(); put(NT_KEEP ? "NetPanelK started (one dnr stream kept open)" : "NetPanelR started (open, ask, close every second)"); emit();
    while (TickCount() - t0 < 60u * 5u) (void)WaitNextEvent(0, &ev, 60, 0);
    r = InitOpenTransport();
    begin(); put("InitOpenTransport result="); put_num((unsigned long)(r < 0 ? 0 - r : r)); emit();
    while (TickCount() - t0 < 60u * 170u) {
        DnrcStatus ds;
        TcInfo ti;
        TcView v;
        char text[100];
        uint32_t sig;
        OSStatus a = -1;
        n++;
        if (h == NULL) { r = CNetOpen(&h); opened = (r == 0 && h != NULL); if (!opened) h = NULL; }
        ti.have = 0; ti.on = 0; ti.flags = ti.ip = ti.mask = ti.gw = ti.dns0 = ti.dns1 = ti.lease_s = 0; ti.mtu = 0; ti.dhcp_state = 0; ti.holder_state = 0; ti.holder_error = 0;
        if (opened) {
            a = CNetStatus(h, &ds);
            if (a == 0) { ti.have = 1; ti.on = (int)ds.on; ti.flags = ds.flags; ti.ip = ds.ip; ti.mask = ds.mask; ti.gw = ds.gateway; ti.dhcp_state = ds.dhcp_state; ti.holder_state = ds.holder_state; ti.holder_error = ds.holder_error; }
        }
        if (ti.have && (ti.on || ti.holder_state == TC_HS_RUNNING || ti.holder_state == TC_HS_STARTING)) { wanted_on = 1; seen_on = 1; }   /* the panel knows TCP/IP was on: the holder ran at start-up */
        tc_view(&s, &ti, wanted_on, (TickCount() - t0) / 60u, &v);
        tc_status_text(text, &v, &ti);
        sig = (uint32_t)(ti.have * 1u) + (uint32_t)(ti.on * 2u) + ti.holder_state * 4u + ti.holder_error * 32u + (uint32_t)v.state * 7919u + (uint32_t)v.error * 104729u + (ti.ip != 0u ? 13u : 0u);
        if (sig != last_sig || n % 30u == 1u) {
            last_sig = sig;
            begin(); put("poll #"); put_num(n); put(" open="); put_num((unsigned long)opened); put(" status_call="); put_num((unsigned long)(a < 0 ? 0 - a : a));
            put(" have="); put_num((unsigned long)ti.have); put(" on="); put_num((unsigned long)ti.on); put(" holder_state="); put_num(ti.holder_state); put(" holder_error="); put_hex(ti.holder_error);
            put(" ip_set="); put_num(ti.ip != 0u); put(" wanted_on="); put_num((unsigned long)wanted_on); put(" view="); put_num((unsigned long)v.state); put(" err="); put_num((unsigned long)v.error);
            put(" can_connect="); put_num((unsigned long)v.can_connect); put(" TEXT=["); put(text); put("]"); emit();
        }
        if (!NT_KEEP && h != NULL) { CNetClose(h); h = NULL; opened = 0; }
        wait_ticks(60);
    }
    if (h != NULL) CNetClose(h);
    begin(); put("NETPANEL RESULT DONE seen_on="); put_num(seen_on); emit();
}
