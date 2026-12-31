/* netnames.c - "NetNames" (round 19): the live test of OTInetClientLib (name lookup through the stream module "dnr" and the interface-info call).  Design decision;
 * design note INET_DESIGN sections 8, 10, 11.  ONE TCP/IP start per boot, switched on exactly like NetUp (control stream "rawip", two lower streams linked
 * with I_LINK, the seed file work of netseed_prog.h) and switched off at the end.  Every step prints expected and actual OSStatus; lines start with "NETNAMES:"; the last line is
 * "NETNAMES RESULT: PASS n/m" or "NETNAMES RESULT: FAIL n/m" (n checks matched out of m).
 * It sends ONLY the lookups named below ('host.test', 'nx.test', 'a1.test'..'a4.test', 'silent.test' when NN_SILENT=1) to the closed-network peer; it never looks up the name of
 * this Mac.  Literals ('10.0.0.3') and hostile strings are answered by the library without any network traffic.
 * Steps: (a) dnr stream open/close with TCP/IP off + GetInterfaceInfo -> kOTNoAddressErr; (b) ON, wait until GetInterfaceInfo is noErr, log all fields;
 * (c) literal, host.test = 10.0.0.77, nx.test = kENOENTErr, 300-char name = kOTBadNameErr, null ref; (d) OTOpenInternetServices(default path), lookup through it, AddressToName
 * = kOTNotSupportedErr, close; (e) four distinct names one after another (the API is synchronous: the call blocks the task until the answer, so true concurrency from one task
 * is not possible and the "4 streams at once" case is SKIPPED, logged); (f) silent.test only with -DNN_SILENT=1 (takes 30 s); (g) OFF, GetInterfaceInfo -> kOTNoAddressErr.
 * Compile-time: NN_SILENT=0|1 (default 0), NN_WAIT_S (default 60, the wait for the interface). Freestanding C99. */
#include <stddef.h>
#include <stdint.h>

#include "inetclient.h"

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
extern OSStatus OTCloseProvider(void *provider);
extern void *OTStreamOpen(const char *name, uint32_t flags, OSStatus *err);                     /* OTNativeClientLib */
extern OSStatus OTStreamClose(void *s);
extern OSStatus OTStreamIoctl(void *s, uint32_t cmd, void *data);
/* OTInetClientLib */
extern OSStatus OTInetGetInterfaceInfo(InetInterfaceInfo *info, int32_t val);
extern void *OTOpenInternetServices(void *cfig, uint32_t oflag, OSStatus *err);
extern OSStatus OTInetStringToAddress(void *ref, char *name, InetHostInfo *hinfo);
extern OSStatus OTInetAddressToName(void *ref, uint32_t addr, char *name);
extern OSStatus OTInetStringToHost(char *str, uint32_t *host);
extern void OTInetHostToString(uint32_t host, char *str);

#ifndef NN_SILENT
#define NN_SILENT 0
#endif
#ifndef NN_WAIT_S
#define NN_WAIT_S 60u
#endif
#define I_LINK_ 0x410Cu

#ifdef NR_REPORT      /* test-only option: nr_report (netresult.h): ":NetNames Result" file + one window line, PASS/FAIL and counts only */
#include "netresult.h"
#endif
static uint32_t gQD[52];
static char gLine[240];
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
static void put_ip(uint32_t a)
{
    put_signed((long)((a >> 24) & 255u)); put(".");
    put_signed((long)((a >> 16) & 255u)); put(".");
    put_signed((long)((a >> 8) & 255u)); put(".");
    put_signed((long)(a & 255u));
}
static void begin(const char *s) { gLen = 0; put("NETNAMES: "); put(s); }
static void emit(void) { gLine[gLen] = '\0'; dprintf(0, gLine); }
static void say(const char *s) { begin(s); emit(); }

#include "netseed_prog.h"

static uint32_t gChecks, gPassed;

/* one check: label, what was expected, what came back */
static void check_os(const char *label, long expect, long actual)
{
    gChecks++;
    if (expect == actual) gPassed++;
    begin(label); put(": expected "); put_signed(expect); put(" actual "); put_signed(actual); put(expect == actual ? "  OK" : "  MISMATCH"); emit();
}
static void check_u32(const char *label, uint32_t expect, uint32_t actual)
{
    gChecks++;
    if (expect == actual) gPassed++;
    begin(label); put(": expected "); put_signed((long)expect); put(" actual "); put_signed((long)actual); put(expect == actual ? "  OK" : "  MISMATCH"); emit();
}
static void check_true(const char *label, int cond)
{
    gChecks++;
    if (cond) gPassed++;
    begin(label); put(cond ? ": OK" : ": MISMATCH"); emit();
}

static void wait_ticks(uint32_t ticks)
{
    EventRecord ev;
    uint32_t t0 = TickCount();
    while (TickCount() - t0 < ticks) (void)WaitNextEvent(0, &ev, 30, 0);
}

static InetInterfaceInfo gInfo;
static InetHostInfo gHost;
static char gLong[304];

static void zero(void *p, size_t n) { uint8_t *b = (uint8_t *)p; size_t i; for (i = 0; i < n; i++) b[i] = 0; }

static OSStatus iface(void)
{
    zero(&gInfo, sizeof gInfo);
    return OTInetGetInterfaceInfo(&gInfo, INET_DEFAULT_INTERFACE);
}

/* one name lookup; expect: OSStatus; want_addr: 0 = only "at least one nonzero address" when expect == 0 */
static uint32_t gLastH;                      /* hundredths of a second the last lookup took */
static void lookup(void *ref, const char *label, char *name, OSStatus expect, uint32_t want_addr)
{
    OSStatus r;
    uint32_t t0 = TickCount();
    zero(&gHost, sizeof gHost);
    r = OTInetStringToAddress(ref, name, &gHost);
    gLastH = (TickCount() - t0) * 10u / 6u;
    begin(label); put(" took "); put_signed((long)gLastH); put(" hundredths of a second, addr0="); put_ip(gHost.addrs[0]); emit();
    check_os(label, expect, r);
    if (expect == 0 && r == 0) {
        if (want_addr != 0u) check_u32("  address", want_addr, gHost.addrs[0]);
        else check_true("  has an address", gHost.addrs[0] != 0u);
    }
    if (expect != 0 && r != 0) check_true("  info zeroed on failure", gHost.addrs[0] == 0u);
}

static int gFail;
static void fail(const char *step, long code) { begin("FAIL step "); put(step); put(" result="); put_signed(code); emit(); gFail = 1; gChecks++; }

/* NetUp's link_lower, minimal: open one lower stream under the first name that works, I_LINK it under the control stream, close our handle */
static int link_lower(void *ctl, int which)
{
    static const char *const names[] = { "enet0", "macegrc-", "enet" };
    OSStatus err = 0;
    void *s = 0;
    unsigned i;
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
    err = OTStreamClose(s);
    begin("closed our handle of lower #"); put_signed(which); put(" -> "); put_signed(err); emit();
    return 1;
}

static void log_iface(void)
{
    uint32_t i;
    begin("iface: address "); put_ip(gInfo.fAddress); put(" mask "); put_ip(gInfo.fNetmask); put(" broadcast "); put_ip(gInfo.fBroadcastAddr); emit();
    begin("iface: gateway "); put_ip(gInfo.fDefaultGatewayAddr); put(" dns "); put_ip(gInfo.fDNSAddr); put(" mtu "); put_signed((long)gInfo.fIfMTU);
    put(" version "); put_signed((long)gInfo.fVersion); put(" hwlen "); put_signed((long)gInfo.fHWAddrLen); emit();
    begin("iface: mac ");
    for (i = 0; i < 6u && i < sizeof gInfo.fReserved; i++) {
        const uint8_t *m = (const uint8_t *)gInfo.fHWAddr;
        char c[3];
        uint8_t v = m != 0 ? m[i] : 0;
        c[0] = "0123456789abcdef"[v >> 4]; c[1] = "0123456789abcdef"[v & 15u]; c[2] = '\0';
        put(c); if (i < 5u) put(":");
    }
    put(" domain \""); put(gInfo.fDomainName); put("\""); emit();
}

void NetNamesMain(void);
void NetNamesMain(void)
{
    OSStatus err = 0, r;
    void *ctl = 0, *s, *ref;
    uint32_t t0, host = 0;
    int ok1, ok2, up = 0, ready = 0;
    uint32_t t_bound = 0;
    char n_lit[] = "10.0.0.3", n_good[] = "host.test", n_nx[] = "nx.test", n_bad[] = "1.2.3", n_a1[] = "a1.test", n_a2[] = "a2.test", n_a3[] = "a3.test", n_a4[] = "a4.test";
    InitGraf((uint8_t *)gQD + 202);
    InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(0); InitCursor(); FlushEvents(0xFFFFu, 0);
    say("NetNames started (round 19: name lookups through OTInetClientLib and the dnr stream; only the lookups named in the source are sent, to the closed-network peer)");
    wait_ticks(60u * 5u);
    r = InitOpenTransport();
    begin("InitOpenTransport result="); put_signed(r); emit();
    if (r != 0) fail("InitOpenTransport", r);

    /* (a) TCP/IP still off */
    say("step a: dnr stream with TCP/IP off");
    err = 0;
    s = OTStreamOpen("dnr", 0, &err);
    begin("  OTStreamOpen dnr -> stream="); put_hex((uint32_t)(uintptr_t)s); put(" err="); put_signed(err); put(" (opening sends nothing; the module allows it while off)"); emit();
    check_true("  dnr stream opened", s != 0 && err == 0);
    wait_ticks(60u);
    if (s != 0) { err = OTStreamClose(s); check_os("  dnr stream closed", 0, err); }
    check_u32("struct size InetInterfaceInfo", 552u, (uint32_t)sizeof(InetInterfaceInfo));
    check_os("a: GetInterfaceInfo while TCP/IP is off", kOTNoAddressErr, iface());

    /* (b) switch on, wait for the interface */
    say("step b: TCP/IP ON (control stream rawip + two lower streams, as NetUp)");
    err = 0;
    ctl = OTStreamOpen("rawip", 0, &err);
    begin("  control stream="); put_hex((uint32_t)(uintptr_t)ctl); put(" err="); put_signed(err); emit();
    if (ctl == 0 || err != 0) { fail("open control stream", err); ctl = 0; }
    else {
        ok1 = link_lower(ctl, 1);
        ok2 = ok1 ? link_lower(ctl, 2) : 0;
        up = ok1 && ok2;
    }
    if (up) {
        np_seed_start(ctl);
        say("TCP/IP ON: both lower streams linked");
        t0 = TickCount();
        r = iface();
        while (r != 0 && TickCount() - t0 < NN_WAIT_S * 60u) {
            begin("  GetInterfaceInfo -> "); put_signed(r); put(", retry in 3 s"); emit();
            wait_ticks(60u * 3u);
            r = iface();
        }
        check_os("b: GetInterfaceInfo after ON (waited)", 0, r);
        if (r == 0) {
            t_bound = TickCount();            /* GetInterfaceInfo is noErr only once the DHCP address is BOUND (after the address-conflict probes) */
            ready = gInfo.fAddress != 0u;
            log_iface();
            check_u32("  fHWAddrLen", 6u, gInfo.fHWAddrLen);
            check_true("  address nonzero", gInfo.fAddress != 0u);
            check_true("  fHWAddr points into the caller's struct", (const uint8_t *)gInfo.fHWAddr >= (const uint8_t *)&gInfo && (const uint8_t *)gInfo.fHWAddr < (const uint8_t *)(&gInfo + 1));
        }
    } else {
        fail("b: TCP/IP could not be switched on (the remaining steps are not run)", 0);
    }

    if (up && ready) {
        /* (c) */
        say("step c: OTInetStringToAddress");
        err = 0;
        ref = OTOpenInternetServices((void *)(intptr_t)INET_DEFAULT_SERVICES_PATH_VALUE, 0, &err);
        begin("  OTOpenInternetServices -> ref="); put_hex((uint32_t)(uintptr_t)ref); put(" err="); put_signed(err); emit();
        check_true("  ref is not NULL", ref != 0);
        if (ref != 0) {
            check_os("c: null ref", kOTBadReferenceErr, OTInetStringToAddress(0, n_lit, &gHost));
            lookup(ref, "c: literal 10.0.0.3 (no network)", n_lit, 0, 0x0A000003u);
            lookup(ref, "c: host.test (the FIRST lookup after DHCP)", n_good, 0, 0x0A00004Du);
            /* round 22: right after BOUND the lookup waits only for the entropy pool (at most 10 s, the weak-seed window on the emulator) and goes to the FIRST DNS server;
             * before round 22 the failed sends while the address was still being probed moved it to the second (silent) server: 6 to 13 s more */
            begin("  first lookup: since BOUND "); put_signed((long)((TickCount() - t_bound) * 10u / 6u)); put(" hundredths of a second (expected: under 1400 = the 10 s wait, the 3 s polling of the interface, 1 s)"); emit();
            check_true("  first lookup after DHCP answered shortly after BOUND", (TickCount() - t_bound) * 10u / 6u < 1400u);
            lookup(ref, "c: nx.test (DHCP offered a second DNS server that is silent)", n_nx, kENOENTErr, 0);
            check_true("  nx.test answered at once: the 'no such name' of the first server is final (under 3 s; a try at the silent second server takes longer)", gLastH < 300u);
            { uint32_t i; for (i = 0; i < 300u; i++) gLong[i] = (char)('a' + (char)(i % 26u)); gLong[300] = '\0'; }
            lookup(ref, "c: 300-character name", gLong, kOTBadNameErr, 0);
            check_os("c: StringToHost 10.0.0.3", 0, OTInetStringToHost(n_lit, &host));
            check_u32("  host value", 0x0A000003u, host);
            check_os("c: StringToHost 1.2.3", kOTBadNameErr, OTInetStringToHost(n_bad, &host));
            { char out[20]; OTInetHostToString(0x0A00004Du, out); check_true("c: HostToString 10.0.0.77", out[0] == '1' && out[1] == '0' && out[2] == '.' && out[7] == '7' && out[8] == '7' && out[9] == '\0'); }

            /* (e) four distinct names one after another on this ref */
            say("step e: four lookups one after another (distinct names)");
            lookup(ref, "e: a1.test", n_a1, 0, 0);
            lookup(ref, "e: a2.test", n_a2, 0, 0);
            lookup(ref, "e: a3.test", n_a3, 0, 0);
            lookup(ref, "e: a4.test", n_a4, 0, 0);
            say("e: four lookups from four streams at once: SKIPPED (OTInetStringToAddress is synchronous and blocks the task until its answer; one task cannot have two in flight)");
#if NN_SILENT
            { static char n_sil[] = "silent.test"; say("step f: silent server (takes about 30 s)"); lookup(ref, "f: silent.test", n_sil, kETIMEDOUTErr, 0); }
#else
            say("step f: silent.test NOT run (NN_SILENT=0)");
#endif
            r = OTCloseProvider(ref);
            check_os("  close the services reference", 0, r);
        }
        /* (d) */
        say("step d: OTOpenInternetServices(default path) again, one lookup, AddressToName");
        err = 0;
        ref = OTOpenInternetServices((void *)(intptr_t)INET_DEFAULT_SERVICES_PATH_VALUE, 0, &err);
        begin("  -> ref="); put_hex((uint32_t)(uintptr_t)ref); put(" err="); put_signed(err); emit();
        check_true("  ref is not NULL", ref != 0);
        if (ref != 0) {
            lookup(ref, "d: host.test through the second reference", n_good, 0, 0x0A00004Du);
            check_os("d: AddressToName", kOTNotSupportedErr, OTInetAddressToName(ref, 0x0A00004Du, gLong));
            check_os("d: close", 0, OTCloseProvider(ref));
        }
    }

    /* (g) OFF */
    say("step g: OFF: closing the control stream");
    if (ctl != 0) {
        if (up) np_seed_refresh(ctl);
        err = OTStreamClose(ctl);
        begin("  control stream closed -> "); put_signed(err); emit();
        if (err != 0) fail("close control stream", err);
        wait_ticks(60u * 5u);
    }
    check_os("g: GetInterfaceInfo after OFF", kOTNoAddressErr, iface());
    say("TCP/IP OFF");
    begin(gPassed == gChecks && !gFail ? "NETNAMES RESULT: PASS " : "NETNAMES RESULT: FAIL "); put_signed((long)gPassed); put("/"); put_signed((long)gChecks); emit();
#ifdef NR_REPORT
    {   char dt[48]; dt[0] = '\0';
        nr_kv(dt, sizeof dt, "passed", (long)gPassed); nr_kv(dt, sizeof dt, "checks", (long)gChecks); nr_kv(dt, sizeof dt, "fail", gFail);
        nr_report("NetNames", gPassed == gChecks && !gFail, dt);
        wait_ticks(60u * 10u);      /* the window stays up for 10 s */
    }
#endif
}
