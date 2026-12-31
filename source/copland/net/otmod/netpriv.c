#include <stddef.h>
#include <stdint.h>
#include "dnrcalls.h"
/* netpriv.c - "NetPriv" (round 25, net29): drives the five private calls of the dnr stream (dnrcalls.h) through OTInetClientLib's CNet* exports, with a peer on the closed network
 * (a closed-network wrapper: DHCP offers 10.0.0.50.., DNS .53, a peer at 10.0.0.3).  It is the test of the CALLS; the holder program is tested by its own lines.  No traffic leaves the closed network.
 * Lines "NETPRIV: ..."; each check prints "NETPRIV CHECK <n> ok|FAIL <what>"; the last line is "NETPRIV RESULT: PASS|FAIL".
 * Parts: A status while off; B DISK_TIMES (round 56: after HOLDER_STATE STARTING from the same stream) (24 real no-cache reads from the MAIN task, 20+ ms apart; a second call must be credited 0); C typed address (SET_ADDR, no DHCP frame is sent: the harness
 * counts them), STATUS_GET (the connection log call is gone: the product keeps no log); D back to DHCP, wait BOUND, IFACE_DOWN(release)
 * (the peer must have seen exactly one DHCPRELEASE: harness), STATUS_GET after it; E HOLDER_STATE round trip; F refused requests. Freestanding C99. */
typedef int32_t OSStatus;
typedef int16_t OSErr;
#pragma pack(push, 2)
typedef struct { uint16_t what; uint32_t message, when; int16_t v, h; uint16_t modifiers; } EventRecord;
typedef struct { int16_t vRefNum; int32_t parID; uint8_t name[64]; } HSpec;
typedef struct {
    void *qLink; int16_t qType, ioTrap; void *ioCmdAddr, *ioCompletion;
    int16_t ioResult; void *ioNamePtr; int16_t ioVRefNum, ioRefNum; int8_t ioVersNum, ioPermssn;
    void *ioMisc, *ioBuffer; int32_t ioReqCount, ioActCount; int16_t ioPosMode; int32_t ioPosOffset;
} HIOParam;
typedef struct {
    void *qLink; int16_t qType, ioTrap; void *ioCmdAddr, *ioCompletion;
    int16_t ioResult; void *ioNamePtr; int16_t ioVRefNum, ioFRefNum;
    int8_t ioFVersNum, filler1; int16_t ioFDirIndex; int8_t ioFlAttrib, ioACUser;
    uint8_t ioFlFndrInfo[16]; int32_t ioDirID; uint16_t ioFlStBlk; int32_t ioFlLgLen, ioFlPyLen; uint16_t ioFlRStBlk;
    int32_t ioFlRLgLen, ioFlRPyLen; uint32_t ioFlCrDat, ioFlMdDat;
    uint8_t rest[64];
} HCatInfo;
#pragma pack(pop)

#ifndef HOLDER_DISK_PATH
#define HOLDER_DISK_PATH ":Mac OS Folder:System Libraries:QuickDraw3D"    /* a large file the boot never loads (ASSUMPTION: present on every Copland disk; as in NetColdRead) */
#endif
#ifndef HOLDER_DISK_SIZE
#define HOLDER_DISK_SIZE 3410110u
#endif
#define H_BLOCK 512u
#define H_NOCACHE 0x0020
#define H_FROMSTART 1
#define H_FROMLEOF 2
#define kOnSystemDisk (-32768)
#define H_FOUR(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

extern void dprintf(uint32_t unused, const char *format, ...);                                   /* Debugger */
extern uint8_t WaitNextEvent(uint16_t mask, void *event, uint32_t sleep, void *mouseRgn);        /* InterfaceLib */
extern uint32_t TickCount(void);
extern void InitGraf(void *thePortField);
extern void InitFonts(void);
extern void InitWindows(void);
extern void InitMenus(void);
extern void TEInit(void);
extern void InitDialogs(void *resumeProc);
extern void InitCursor(void);
extern void FlushEvents(uint16_t whichMask, uint16_t stopMask);
extern OSErr FindFolder(int16_t vRefNum, uint32_t folderType, uint8_t createFolder, int16_t *foundVRefNum, int32_t *foundDirID);
extern OSErr FSMakeFSSpec(int16_t vRefNum, int32_t dirID, const uint8_t *fileName, void *spec);
extern OSErr FSpCreate(const void *spec, uint32_t creator, uint32_t fileType, int16_t scriptTag);
extern OSErr FSpOpenDF(const void *spec, int8_t permission, int16_t *refNum);
extern OSErr FSpDelete(const void *spec);
extern OSErr FSpRename(const void *spec, const uint8_t *newName);
extern OSErr FSRead(int16_t refNum, int32_t *count, void *buffer);
extern OSErr FSWrite(int16_t refNum, int32_t *count, const void *buffer);
extern OSErr SetFPos(int16_t refNum, int16_t posMode, int32_t posOff);
extern OSErr FSClose(int16_t refNum);
extern OSErr FlushVol(const uint8_t *volName, int16_t vRefNum);
extern OSErr PBReadSync(void *paramBlock);
extern OSErr PBGetCatInfoSync(void *paramBlock);
extern void GetDateTime(uint32_t *secs);
extern OSErr AEInstallEventHandler(uint32_t eventClass, uint32_t eventID, void *handler, int32_t refcon, uint8_t isSysHandler);
extern OSErr AERemoveEventHandler(uint32_t eventClass, uint32_t eventID, void *handler, uint8_t isSysHandler);
extern OSErr AEProcessAppleEvent(const EventRecord *event);
typedef OSErr (*HAEProc)(const void *event, void *reply, int32_t refcon);
extern void *NewRoutineDescriptor(HAEProc proc, uint32_t procInfo, int8_t isa);
extern void UpTime(uint32_t *now);                                                               /* Timing */
extern void AddDurationToAbsolute(uint32_t *result, int32_t duration, uint32_t hi, uint32_t lo);
extern OSStatus InitOpenTransport(void);                                                         /* OTClientLib */
extern void *OTStreamOpen(const char *name, uint32_t flags, OSStatus *err);                      /* OTNativeClientLib */
extern OSStatus OTStreamClose(void *s);
extern OSStatus OTStreamIoctl(void *s, uint32_t cmd, void *data);
/* OTInetClientLib: our own private names (otinetclient.c) */
extern OSStatus CNetOpen(void **h);
extern void CNetClose(void *h);
extern OSStatus CNetSetAddr(void *h, uint32_t mode, uint32_t ip, uint32_t mask, uint32_t gw, uint32_t d0, uint32_t d1, uint32_t *status);
extern OSStatus CNetIfaceDown(void *h, uint32_t release, uint32_t *status);
extern OSStatus CNetStatus(void *h, DnrcStatus *out);
extern OSStatus CNetHolderState(void *h, uint32_t state, uint32_t error, uint32_t *status);
extern OSStatus CNetDiskTimes(void *h, uint32_t n, const uint32_t *t_hi, const uint32_t *t_lo, const uint32_t *blocks, uint32_t *status, uint32_t *credited);


#define NS_IFF_DHCP_BIT 4u
#define NS_IFF_UP_BIT 1u
#define NS_DHCP_BOUND_V 10u
static uint32_t gQD[52];
static char gLine[200];
static uint32_t gLen;
static void put(const char *s) { while (*s && gLen < sizeof gLine - 1) gLine[gLen++] = *s++; gLine[gLen] = '\0'; }
static void put_signed(long v)
{
    char d[12]; int n = 0; unsigned long u;
    if (v < 0) { put("-"); u = 0ul - (unsigned long)v; } else { u = (unsigned long)v; }
    do { d[n++] = (char)('0' + u % 10ul); u /= 10ul; } while (u && n < 11);
    while (n && gLen < sizeof gLine - 1) gLine[gLen++] = d[--n];
    gLine[gLen] = '\0';
}
static void put_u(uint32_t v)
{
    char d[11]; int n = 0;
    do { d[n++] = (char)('0' + v % 10u); v /= 10u; } while (v && n < 10);
    while (n && gLen < sizeof gLine - 1) gLine[gLen++] = d[--n];
    gLine[gLen] = '\0';
}
static void begin(const char *s) { gLen = 0; put("NETPRIV: "); put(s); }
static void emit(void) { gLine[gLen] = '\0'; dprintf(0, gLine); }
static void say(const char *s) { begin(s); emit(); }
static int gN, gBad;
static void check(int ok, const char *what) { gN++; if (!ok) gBad++; begin("CHECK "); put_signed(gN); put(ok ? " ok " : " FAIL "); put(what); emit(); }
static void wait_ticks(uint32_t ticks) { EventRecord ev; (void)WaitNextEvent(0, &ev, ticks, 0); }

static void *gDnr, *gCtl;
static uint64_t div64_32(uint64_t n, uint32_t d)
{
    uint64_t q = 0, r = 0; int i;
    for (i = 63; i >= 0; i--) { r = (r << 1) | ((n >> i) & 1u); if (r >= d) { r -= d; q |= (uint64_t)1 << i; } }
    return q;
}
static uint32_t gUnitsPerMs;
static uint64_t abs_now(void) { uint32_t t[2] = { 0, 0 }; UpTime(t); return ((uint64_t)t[0] << 32) | t[1]; }
static void clock_start(void)
{
    uint32_t one[2] = { 0, 0 };
    AddDurationToAbsolute(one, 1000, 0, 0);
    gUnitsPerMs = (uint32_t)div64_32(((uint64_t)one[0] << 32) | one[1], 1000u);
    if (gUnitsPerMs == 0) gUnitsPerMs = 1;
}
static uint64_t to_ns(uint64_t a) { uint64_t q = div64_32(a, gUnitsPerMs); uint64_t r = a - q * gUnitsPerMs; return q * 1000000u + div64_32(r * 1000000u, gUnitsPerMs); }
static size_t pstr_from_c(uint8_t *out, size_t cap, const char *s) { size_t n = 0; while (s[n] && n + 1 < cap && n < 63u) { out[n + 1] = (uint8_t)s[n]; n++; } out[0] = (uint8_t)n; return n; }

static uint32_t gHi[24], gLo[24], gBl[24];
static uint32_t read_times(void)
{
    uint32_t i, got = 0, nblocks, slice; static uint8_t name[80], buf[H_BLOCK]; HSpec spec; int16_t ref = 0; OSErr e;
    pstr_from_c(name, sizeof name, HOLDER_DISK_PATH);
    e = FSMakeFSSpec(0, 0, name, &spec);
    if (e == 0) e = FSpOpenDF(&spec, 1, &ref);
    if (e != 0) return 0;
    nblocks = HOLDER_DISK_SIZE / H_BLOCK; slice = nblocks / 24u;
    for (i = 0; i < 24u; i++) {
        HIOParam pb; uint8_t *p = (uint8_t *)&pb; size_t z; uint32_t block = i * slice + (i * i * 131u + 17u * i) % (slice / 2u); uint64_t t;
        for (z = 0; z < sizeof pb; z++) p[z] = 0;
        pb.ioRefNum = ref; pb.ioBuffer = buf; pb.ioReqCount = (int32_t)H_BLOCK; pb.ioPosMode = (int16_t)(H_FROMSTART | H_NOCACHE); pb.ioPosOffset = (int32_t)(block * H_BLOCK);
        e = PBReadSync(&pb); t = to_ns(abs_now());
        if (e == 0 && pb.ioActCount == (int32_t)H_BLOCK) { gHi[got] = (uint32_t)(t >> 32); gLo[got] = (uint32_t)t; gBl[got] = block; got++; }
        wait_ticks(2u);
    }
    (void)FSClose(ref);
    return got;
}
static void *link_lower(void *ctl)
{
    static const char *const names[] = { "enet0", "macegrc-", "enet" };
    unsigned i;
    for (i = 0; i < 3u; i++) {
        OSStatus err = 0; void *s = OTStreamOpen(names[i], 0, &err);
        if (s != 0 && err == 0) { if (OTStreamIoctl(ctl, 0x410Cu, s) >= 0) { (void)OTStreamClose(s); return s; } (void)OTStreamClose(s); }
    }
    return 0;
}
static int ctl_on(void)
{
    OSStatus err = 0; void *l1;
    gCtl = OTStreamOpen("rawip", 0, &err);
    if (gCtl == 0 || err != 0) { gCtl = 0; return -1; }
    l1 = link_lower(gCtl);
    if (!l1 || !link_lower(gCtl)) return -2;
    return 0;
}
static void ctl_off(void) { if (gCtl) { (void)OTStreamClose(gCtl); gCtl = 0; } wait_ticks(60u); }
static uint32_t wall(void) { uint32_t s = 0; GetDateTime(&s); return s; }
static int wait_state(uint32_t want_dhcp, uint32_t secs, DnrcStatus *ds)
{
    uint32_t t0 = wall();
    for (;;) {
        if (CNetStatus(gDnr, ds) == 0 && ds->on && ds->dhcp_state == want_dhcp && ds->ip != 0u) return 1;
        if (wall() - t0 >= secs) return 0;
        wait_ticks(30u);
    }
}

void NetPrivMain(void);
void NetPrivMain(void)
{
    DnrcStatus ds; uint32_t st = 0, cr = 0, cr_first = 0, got; OSStatus e; int rc;
    InitGraf((uint8_t *)gQD + 202);
    InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(0); InitCursor(); FlushEvents(0xFFFFu, 0);
    say("NetPriv started (round 25: the five private calls + HOLDER_STATE; closed network only)");
    wait_ticks(60u * 15u);                                           /* start-up is over */
    e = InitOpenTransport();
    check(e == 0, "InitOpenTransport");
    check(CNetOpen(&gDnr) == 0 && gDnr != 0, "CNetOpen (the dnr stream)");
    /* A: off */
    e = CNetStatus(gDnr, &ds);
    check(e == 0 && ds.status == 0u && ds.on == 0u && ds.holder_state == 0u && ds.ip == 0u, "A: STATUS_GET while off: on 0, no holder, no address");
    /* B: DISK_TIMES (round 56: honoured only from the stream that owns a live holder state, so this stream says STARTING first, as the real holder does, and NONE again before C) */
    e = CNetHolderState(gDnr, 1u, 0u, &st);
    check(e == 0 && st == 0u, "B: this stream says it is the holder (STARTING): the module honours DISK_TIMES only from it");
    clock_start();
    got = read_times();
    begin("B: reads done: "); put_u((uint32_t)got); emit();
    check(got == 24u, "B: 24 no-cache reads from the main task");
    e = CNetDiskTimes(gDnr, got, gHi, gLo, gBl, &st, &cr);
    begin("B: DISK_TIMES -> "); put_signed(e); put(" status "); put_u((uint32_t)st); put(" credited "); put_u((uint32_t)cr); emit();
    cr_first = cr;
    check(e == 0 && st == 0u && cr <= 23u, "B: DISK_TIMES accepted, credited at most 23 (the first read has no earlier one)");
    e = CNetDiskTimes(gDnr, got, gHi, gLo, gBl, &st, &cr);
    check(e == 0 && st == 0u && cr == cr_first, "B: the second call in the same switch-on period adds no credit (the answer is the pool's total so far, dnrcalls.h: it must stay the same)");
    e = CNetDiskTimes(gDnr, 0, gHi, gLo, gBl, &st, &cr);
    check(e != 0, "B: n = 0 is refused by the client before it is sent");
    e = CNetHolderState(gDnr, 0u, 0u, &st);
    check(e == 0 && st == 0u, "B: HOLDER_STATE back to none (a live holder state would make the control stream's close look like a death)");
    /* C: typed address */
    e = CNetSetAddr(gDnr, 1u, 0x0A000009u, 0xFFFFFF00u, 0x0A000001u, 0x0A000035u, 0u, &st);
    check(e == 0 && st == 0u, "C: SET_ADDR typed 10.0.0.9/24 gw 10.0.0.1 dns 10.0.0.53");
    e = CNetSetAddr(gDnr, 1u, 0xE0000001u, 0xFFFFFF00u, 0u, 0u, 0u, &st);
    check(e == 0 && st == (uint32_t)DNRC_ST_BADARG, "C: SET_ADDR with a multicast address: BADARG");
    rc = ctl_on();
    check(rc == 0, "C: control stream open + both lower streams linked");
    check(wait_state(0u, 40u, &ds) && ds.ip == 0x0A000009u && !(ds.flags & NS_IFF_DHCP_BIT), "C: STATUS_GET: on, the typed address, no DHCP");
    e = CNetSetAddr(gDnr, 0u, 0, 0, 0, 0, 0, &st);
    check(e == 0 && st == (uint32_t)DNRC_ST_BADSTATE, "C: SET_ADDR while on: BADSTATE");
    ctl_off();
    e = CNetStatus(gDnr, &ds);
    check(e == 0 && ds.on == 0u && ds.ip == 0u, "C: control stream closed: off again");
    /* D: DHCP, IFACE_DOWN */
    e = CNetSetAddr(gDnr, 0u, 0, 0, 0, 0, 0, &st);
    check(e == 0 && st == 0u, "D: SET_ADDR back to automatic");
    rc = ctl_on();
    check(rc == 0, "D: control stream open + lower streams linked");
    check(wait_state((uint32_t)NS_DHCP_BOUND_V, 60u, &ds), "D: STATUS_GET: DHCP BOUND with an address");
    begin("D: address "); put_u((uint32_t)ds.ip); put(" lease_s "); put_u((uint32_t)ds.lease_s); emit();
    e = CNetIfaceDown(gDnr, 1u, &st);
    check(e == 0 && st == 0u, "D: IFACE_DOWN(release) answered OK (the peer must see exactly ONE DHCPRELEASE: harness)");
    e = CNetStatus(gDnr, &ds);
    check(e == 0 && ds.on == 1u && ds.dhcp_state == 0u && ds.ip == 0u && !(ds.flags & NS_IFF_UP_BIT), "D: after IFACE_DOWN: still on (stream open) but no DHCP state, no address, not up");
    ctl_off();
    /* E: HOLDER_STATE */
    e = CNetHolderState(gDnr, 4u, 3u, &st);
    check(e == 0 && st == 0u, "E: HOLDER_STATE failed/3");
    e = CNetStatus(gDnr, &ds);
    check(e == 0 && ds.holder_state == 4u && ds.holder_error == 3u, "E: STATUS_GET shows the holder's state and error");
    e = CNetHolderState(gDnr, 9u, 0u, &st);
    check(e == 0 && st == (uint32_t)DNRC_ST_BADARG, "E: state 9 refused");
    e = CNetHolderState(gDnr, 0u, 0u, &st);
    check(e == 0 && st == 0u, "E: HOLDER_STATE back to none");
    CNetClose(gDnr);
    begin(gBad ? "NETPRIV RESULT: FAIL, checks failed: " : "NETPRIV RESULT: PASS, checks: "); put_signed(gBad ? gBad : gN); emit();
}
