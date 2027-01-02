/* tcpip_holder.c - "TCP/IP Holder": the small background-only program that keeps TCP/IP switched on (design decision, 2026-12-25; the network plan
 * step 4, HOLDER_DESIGN in tcpip_holder_logic.h).  A thin shell: all decisions are in ../../system/tcpip_holder_logic.h (host-tested, tests/net/panel); this file is the Toolbox loop, the
 * Open Transport streams and the disk reads.  Started by the start-up program (control_panels_startup.c)
 * only when the settings say TCP/IP is on (that part waits for batch 20); it refuses to run twice (STATUS_GET says a holder is already there).
 *
 * Disk reads: 24 reads of 512 bytes, no-cache bit, 20+ ms apart, from THIS (the main) task, before the first connection; the completion times (UpTime, in nanoseconds) go to the stack in ONE private
 * call (DISK_TIMES).  No task of its own (a task started with a plain code address ended with exception 0x044d in the net28 run).  The program writes NO log and no marker file (owner decision 2026-12-25); the ONE file it writes is the 32-byte seed file (holder_seedfile.h, round 35f: no address, name or time in it); it otherwise only reads its settings file and one large system file.
 * Quit: the 'aevt' 'quit' handler only sets a flag (F-79) and returns; the loop does the work (lease released, streams closed).  Sleep: NOT USED (round 30, VERIFIED in power_server.c: B4's "sleep" is light sleep = displays and disks only, no processor or bus state changes, so the
 * network goes on and nothing needs to be switched off); th_sleep / th_wake stay in the logic, tested, for a real sleep later.  Shut Down / Restart: the shut down helper sends this
 * program 'quit' LAST (only if its SIZE flags say background-only: HOLDER_FLAGS 0x14C0), after every program has agreed.
 * Debugger output (dprintf) exists ONLY in test builds (OTMOD_DEBUG_LINES): the shipped program prints nothing, so no address or name can leave through the debugger either.  Freestanding C99. */
#include <stddef.h>
#include <stdint.h>
#include "../../system/tcpip_holder_logic.h"
#include "../../system/tcpip_entropy_logic.h"
#include "dnrcalls.h"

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
#pragma pack(pop)

#ifndef HOLDER_DISK_PATH
#define HOLDER_DISK_PATH ":Mac OS Folder:System Libraries:QuickDraw3D"    /* a large file the boot never loads, WITH the leading colon (a name with a colon inside and none in front is a FULL path whose first part is a volume name: net48 got -35 without it), taken from the volume root (directory 2) of the volume FindFolder(pref) names (VERIFIED present, 3,410,110 bytes, on the staged and end-user disks of all three machines, 2026-12-26). tests/net/wire/check_path_colon.sh refuses a constant without the colon. */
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
extern OSErr FSpOpenDF(const void *spec, int8_t permission, int16_t *refNum);
extern OSErr FSRead(int16_t refNum, int32_t *count, void *buffer);
extern OSErr FSClose(int16_t refNum);
extern OSErr PBReadSync(void *paramBlock);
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
extern void *OTOpenProviderOnStreamPriv(void *stream, OSStatus *err);                            /* OTNativeClientLib: the call that makes a stream a PROVIDER (what OTInetClientLib does for the dnr stream) */
extern OSStatus OTCloseProvider(void *ref);                                                      /* OTClientLib */
/* HOLDER_CTL_WRAP (round 29): 1 = the control stream is wrapped as a provider like the dnr stream, in the hope that D11E4 then closes it at program end (net31 hd5: the dnr stream, which is
 * wrapped, was closed at program end, the bare OTStreamOpen control stream never was: HYPOTHESIS until net33 hd5w). 0 = the bare stream as before (net33 hd5a tests the module's own repair with it). */
#ifndef HOLDER_CTL_WRAP
#define HOLDER_CTL_WRAP 1
#endif
static void *gCtlProv;
static int gSawGone;                 /* test variant: a holder that was told the network was switched off because its predecessor stopped quits normally  */
extern OSStatus OTStreamClose(void *s);
extern OSStatus OTStreamIoctl(void *s, uint32_t cmd, void *data);
/* OTInetClientLib: our own private names (otinetclient.c) */
extern OSStatus CNetOpen(void **h);
extern void CNetClose(void *h);
extern OSStatus CNetSetAddr(void *h, uint32_t mode, uint32_t ip, uint32_t mask, uint32_t gw, uint32_t d0, uint32_t d1, uint32_t *status);
extern OSStatus CNetIfaceDown(void *h, uint32_t release, uint32_t *status);
extern OSStatus CNetStatus(void *h, DnrcStatus *out);
extern OSStatus CNetHolderState(void *h, uint32_t state, uint32_t error, uint32_t *status);
extern OSStatus CNetHolderBeat(void *h);
extern OSStatus CNetEntropy(void *h, uint32_t n, const uint32_t *hi, const uint32_t *lo);
extern OSStatus CNetDiskTimes(void *h, uint32_t n, const uint32_t *t_hi, const uint32_t *t_lo, const uint32_t *blocks, uint32_t *status, uint32_t *credited);

/* TEST VARIANTS (net29,; the product has none of this): HOLDER_SELFTEST_S = after this many seconds the program behaves as if the quit event had come (the same flag, the same
 * th_tick path; the AppleEvent itself is NOT exercised: still open); HOLDER_SELFTEST_DIE = after that time it just returns from main WITHOUT closing anything (the holder "was killed": the
 * module must notice, a second start must see on=0 / no holder). Either variant prints STATUS_GET at start and at the end (test builds). */
#ifndef HOLDER_SELFTEST_S
#define HOLDER_SELFTEST_S 0
#endif
#ifndef HOLDER_SELFTEST_DIE
#define HOLDER_SELFTEST_DIE 0
#endif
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
#ifdef OTMOD_DEBUG_LINES
#define HOLDER_PREFIX "TCPHOLDER: "
static void emit(void) { gLine[gLen] = '\0'; dprintf(0, gLine); }
#else
/* Shipped build: no debugger output, and not even the debug prefix in the code (a compiler that keeps the unused line buffer would keep the
 * text).  Blanks of the same length: with another length our compiler's program changes, and the tested, stored PEF would no longer match. */
#define HOLDER_PREFIX "           "
static void emit(void) { gLine[gLen] = '\0'; }                    /* shipped build: no debugger output */
#endif
static void begin(const char *s) { gLen = 0; put(HOLDER_PREFIX); put(s); }
static void say(const char *s) { begin(s); emit(); }

static void *gDnr;                      /* the private-call stream (dnr) */
static void dnr_lock(void); static void dnr_unlock(void);      /* its lock, shared with the heartbeat task (below); holder_seedfile.h takes it too */
static void *gCtl, *gLow1, *gLow2;      /* the control stream "rawip" (TCP/IP is on while it is open) */
static ThHolder gH;
static volatile int gQuitFlag;
static int gSawQuitLine;           /* test builds: the 'QUIT:' lines of the way out are printed once */
static int gResult;     /* 1 = it ran; 2 settings not read; 3 settings say off; 4 th_start failed */

/* ---- quit: the handler only sets the flag (F-79) ---- */
#ifdef HOLDER_QUIT_PROBE
/* TEST-ONLY probe (never in a shipping build; define HOLDER_QUIT_PROBE on the make command line): WHO sends the 'aevt' 'quit' the holder gets on Shut Down?  The handler only READS the event's
 * attributes into static storage (about 40 quick calls, no printing); the loop prints them ("TCPHOLDER: QPROBE ...") when it first sees the flag. */
typedef struct { uint32_t length; uint8_t *name; uint32_t psn_hi, psn_lo; uint32_t type, signature, mode, rest[8]; } PrbInfo;
extern OSErr AEGetAttributePtr(const void *event, uint32_t keyword, uint32_t want, uint32_t *type, void *data, int32_t max, int32_t *size);
extern OSErr GetNextProcess(uint32_t *psn);
extern OSErr GetProcessInformation(const uint32_t *psn, PrbInfo *info);
#define PRB_NKEY 8
#define PRB_NWANT 5
static const uint32_t gPrbKey[PRB_NKEY] = { H_FOUR('f','r','o','m'), H_FOUR('a','d','d','r'), H_FOUR('e','v','c','l'), H_FOUR('e','v','i','d'), H_FOUR('r','t','i','d'), H_FOUR('i','n','t','e'), H_FOUR('e','s','r','c'), H_FOUR('m','i','s','s') };
static const uint32_t gPrbWant[PRB_NWANT] = { H_FOUR('p','s','n',' '), H_FOUR('w','i','l','d'), H_FOUR('l','o','n','g'), H_FOUR('s','h','o','r'), H_FOUR('t','y','p','e') };
static struct { int32_t err; uint32_t type; int32_t size; uint32_t d[4]; } gPrb[PRB_NKEY][PRB_NWANT];
static uint32_t gPrbTick;
static int gPrbHave;
static OSErr quit_handler(const void *event, void *reply, int32_t refcon)
{
    unsigned k, w; (void)reply; (void)refcon;
    gPrbTick = TickCount();
    for (k = 0; k < PRB_NKEY; k++) for (w = 0; w < PRB_NWANT; w++) {
        uint32_t type = 0; int32_t size = -1; uint32_t buf[4] = { 0, 0, 0, 0 }; OSErr e;
        e = AEGetAttributePtr(event, gPrbKey[k], gPrbWant[w], &type, buf, 16, &size);
        gPrb[k][w].err = (int32_t)e; gPrb[k][w].type = type; gPrb[k][w].size = size;
        gPrb[k][w].d[0] = buf[0]; gPrb[k][w].d[1] = buf[1]; gPrb[k][w].d[2] = buf[2]; gPrb[k][w].d[3] = buf[3];
    }
    gPrbHave = 1;
    th_request_quit(&gH); gQuitFlag = 1; return 0;
}
static void put_hex(uint32_t v) { int i; put("0x"); for (i = 28; i >= 0; i -= 4) { uint32_t n = (v >> i) & 15u; if (gLen < sizeof gLine - 1) { gLine[gLen++] = (char)(n < 10 ? '0' + n : 'a' + n - 10); gLine[gLen] = '\0'; } } }
static void put_four(uint32_t v) { int i; put("'"); for (i = 24; i >= 0; i -= 8) { uint32_t c = (v >> i) & 255u; if (gLen < sizeof gLine - 1) { gLine[gLen++] = (char)((c >= 32u && c < 127u) ? c : '?'); gLine[gLen] = '\0'; } } put("'"); }
static void prb_proc_line(const char *what, const uint32_t *psn)
{
    PrbInfo pi; uint8_t nm[34]; unsigned i;
    for (i = 0; i < 34u; i++) nm[i] = 0;
    pi.length = 60u; pi.name = nm; pi.psn_hi = pi.psn_lo = 0; pi.type = pi.signature = pi.mode = 0; for (i = 0; i < 8u; i++) pi.rest[i] = 0;
    begin("QPROBE "); put(what); put(" psn "); put_hex(psn[0]); put(" "); put_hex(psn[1]);
    { OSErr e = GetProcessInformation(psn, &pi);
      put(" info-err "); put_signed((long)e);
      if (e == 0) { unsigned n = nm[0] > 31u ? 31u : nm[0]; put(" name \""); for (i = 0; i < n && gLen < sizeof gLine - 2; i++) { gLine[gLen++] = (char)(nm[1 + i] >= 32u && nm[1 + i] < 127u ? nm[1 + i] : '?'); } gLine[gLen] = '\0'; put("\" type "); put_four(pi.type); put(" signature "); put_four(pi.signature); put(" mode "); put_hex(pi.mode); }
    }
    emit();
}
static void prb_report(void)
{
    unsigned k, w; uint32_t psn[2]; int havepsn[2] = { 0, 0 }; uint32_t cursor[2] = { 0, 0 };
    begin("QPROBE tick at the event "); put_u(gPrbTick); put(" tick now "); put_u(TickCount()); emit();
    for (k = 0; k < PRB_NKEY; k++) for (w = 0; w < PRB_NWANT; w++) {
        begin("QPROBE attr "); put_four(gPrbKey[k]); put(" want "); put_four(gPrbWant[w]); put(" err "); put_signed((long)gPrb[k][w].err);
        put(" type "); put_four(gPrb[k][w].type); put(" size "); put_signed((long)gPrb[k][w].size);
        put(" d "); put_hex(gPrb[k][w].d[0]); put(" "); put_hex(gPrb[k][w].d[1]); emit();
    }
    for (k = 0; k < 2u; k++) if (gPrb[k][0].err == 0 && gPrb[k][0].size == 8) { psn[0] = gPrb[k][0].d[0]; psn[1] = gPrb[k][0].d[1]; prb_proc_line(k == 0 ? "SENDER (from)" : "SENDER (addr)", psn); havepsn[k] = 1; }
    if (!havepsn[0] && !havepsn[1]) say("QPROBE no process serial number could be read from 'from' or 'addr' as psn");
    for (;;) {   /* the whole process list at the moment the flag is first seen */
        if (GetNextProcess(cursor) != 0) break;
        prb_proc_line("list", cursor);
    }
    say("QPROBE end");
}
#else
static OSErr quit_handler(const void *event, void *reply, int32_t refcon) { (void)event; (void)reply; (void)refcon; th_request_quit(&gH); gQuitFlag = 1; return 0; }
#endif
static HAEProc const volatile gQuitProc = quit_handler;

/* ---- time: UpTime -> nanoseconds (units per ms measured against AddDurationToAbsolute) ---- */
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
static void wait_ticks(uint32_t ticks) { EventRecord ev; (void)WaitNextEvent(0, &ev, ticks, 0); }

/* ---- Pascal-string helpers ---- */
static size_t pstr_from_c(uint8_t *out, size_t cap, const char *s) { size_t n = 0; while (s[n] && n + 1 < cap && n < 63u) { out[n + 1] = (uint8_t)s[n]; n++; } out[0] = (uint8_t)n; return n; }

/* ---- the settings file (read only here: the panel writes it) ---- */
static int pref_spec(const uint8_t *name, HSpec *spec)
{
    int16_t vref; int32_t dir;
    if (FindFolder(kOnSystemDisk, H_FOUR('p', 'r', 'e', 'f'), 0, &vref, &dir) != 0) return -1;
    { OSErr e = FSMakeFSSpec(vref, dir, name, spec); return (e == 0 || e == -43) ? e : -1; }
}
static int io_load_settings(void *ctx, TcSettings *s)
{
    HSpec spec; int16_t ref = 0; int32_t n = 512; static char buf[512]; OSErr e; (void)ctx;
    static const uint8_t name[] = TC_PREFS_NAME;
    if (pref_spec(name, &spec) != 0) return -1;
    if (FSpOpenDF(&spec, 1, &ref) != 0) return -1;
    e = FSRead(ref, &n, buf);
    (void)FSClose(ref);
    if (e != 0 && e != -39 /* eofErr: a short file is the normal case */) return -1;
    (void)tc_load(buf, (size_t)n, s);
    return 0;
}

/* ---- the 24 reads ---- */
static int io_disk_times(void *ctx)
{
    uint32_t hi[TH_DISK_READS], lo[TH_DISK_READS], bl[TH_DISK_READS], i, st = 0, cr = 0, nblocks, slice, got = 0;
    static uint8_t name[80], buf[H_BLOCK];
    HSpec spec; int16_t ref = 0; OSErr e; (void)ctx;
    clock_start();
    pstr_from_c(name, sizeof name, HOLDER_DISK_PATH);
    {   int16_t svref = 0; int32_t sdir = 0; OSErr fe;          /* the volume number comes from FindFolder('pref'), the call that already works for the settings file; the directory is the ROOT (2), so nothing depends on the default directory */
        e = fe = FindFolder(kOnSystemDisk, H_FOUR('p', 'r', 'e', 'f'), 0, &svref, &sdir);
        if (e == 0) e = FSMakeFSSpec(svref, 2, name, &spec);
        if (e != 0) { begin("disk reads: spec failed: FindFolder "); put_signed((long)fe); put(" volume "); put_signed((long)svref); put(" FSMakeFSSpec "); put_signed((long)e); emit(); }
    }
    if (e == 0) e = FSpOpenDF(&spec, 1 /* fsRdPerm: this program never writes this file */, &ref);
    if (e != 0) { begin("disk reads: cannot open the file -> "); put_signed((long)e); emit(); return (int)e; }
    nblocks = HOLDER_DISK_SIZE / H_BLOCK; slice = nblocks / TH_DISK_READS;
    for (i = 0; i < TH_DISK_READS; i++) {
        HIOParam pb; uint8_t *p = (uint8_t *)&pb; size_t z; uint32_t block = i * slice + (i * i * 131u + 17u * i) % (slice / 2u); uint64_t t, t0r;
        for (z = 0; z < sizeof pb; z++) p[z] = 0;
        pb.ioRefNum = ref; pb.ioBuffer = buf; pb.ioReqCount = (int32_t)H_BLOCK;
        pb.ioPosMode = (int16_t)(H_FROMSTART | H_NOCACHE); pb.ioPosOffset = (int32_t)(block * H_BLOCK);
        t0r = to_ns(abs_now());
        e = PBReadSync(&pb);
        t = to_ns(abs_now()) - t0r;                        /* round 35e: what is sent is the DURATION of the read, not the time of day it ended (evenly spaced reads must earn nothing) */
        if (e == 0 && pb.ioActCount == (int32_t)H_BLOCK) { hi[got] = (uint32_t)(t >> 32); lo[got] = (uint32_t)t; bl[got] = block; got++; }
        wait_ticks(2u);                                       /* about 33 ms: more than the 20 ms the pool wants between two events */
    }
    (void)FSClose(ref);
    if (got == 0) return -1;
    e = (OSErr)CNetDiskTimes(gDnr, got, hi, lo, bl, &st, &cr);
    begin("disk reads: "); put_u((uint32_t)got); put(" read, DISK_TIMES -> "); put_signed((long)e); put(" status "); put_u((uint32_t)st); put(" credited "); put_u((uint32_t)cr); emit();
    return (int)(e != 0 ? e : (int)st);
}


#include "holder_seedfile.h"

/* ---- better random data (network plan 3b): this program owns the kernel queue, the reader task and the registry entry "NetEntropy"/"Queue" (tcpip_entropy_logic.h) ---- */
typedef struct { uint32_t w[4]; } HRegRef;
extern OSStatus CreateKernelQueue(uint32_t options, uint32_t *queue);                                                          /* Kernel */
extern OSStatus WaitOnKernelQueue(uint32_t queue, void **p1, void **p2, void **p3, int32_t timeOut);
extern OSStatus NotifyKernelQueue(uint32_t queue, void *p1, void *p2, void *p3);
extern OSStatus CreateTask(uint32_t name, uint32_t process, const void *entry, void *parameter, void *stack, uint32_t stackSize, const void *notification, uint32_t options, uint32_t *task);
extern uint32_t CurrentKernelProcessID(void);
typedef struct { uint32_t theInfo[2]; } HLock;
extern OSStatus CreateLock(HLock *theLock, uint32_t options);
extern OSStatus DeleteLock(HLock *theLock);
extern OSStatus BeginLockedSection(HLock *theLock);
extern OSStatus EndLockedSection(HLock *theLock);
static HLock gDnrLock;
static int gDnrLockOn;
static void dnr_lock(void) { if (gDnrLockOn) (void)BeginLockedSection(&gDnrLock); }
static void dnr_unlock(void) { if (gDnrLockOn) (void)EndLockedSection(&gDnrLock); }
extern OSStatus RegCreateEntry(uint32_t txn, const HRegRef *parent, const char *path, uint32_t options, HRegRef *entry);         /* NameRegistryLib */
extern OSStatus RegLookupEntry(uint32_t txn, const HRegRef *root, const char *path, HRegRef *entry);
extern OSStatus RegDeleteEntry(uint32_t txn, const HRegRef *entry, uint32_t options);
extern OSStatus RegCreateProperty(uint32_t txn, const HRegRef *entry, const char *name, const void *value, uint32_t size, uint32_t options, void *instance);
extern OSStatus RegSetProperty(uint32_t txn, const HRegRef *entry, const char *name, uint32_t instance, const void *value, uint32_t size);
#define H_ENT_FOREVER 0x7FFFFFFF
#define H_ENT_QUIT ((void *)(uintptr_t)0xFFFFFFFFu)       /* p3 of the notice that makes the reader task stop */
static TeRing gRing;
static TePump gPump;
static uint32_t gEntQueue, gEntPark;
static int gEntOn;
static void entropy_task(void *param)
{
    void *p1 = 0, *p2 = 0, *p3 = 0; (void)param;
    for (;;) {
        if (WaitOnKernelQueue(gEntQueue, &p1, &p2, &p3, H_ENT_FOREVER) == 0) {
            if (p3 == H_ENT_QUIT) break;
            te_ring_put(&gRing, (uint32_t)(uintptr_t)p1, (uint32_t)(uintptr_t)p2);      /* only the time words; never blocks */
        } else { for (;;) { void *a, *b, *c; (void)WaitOnKernelQueue(gEntPark, &a, &b, &c, H_ENT_FOREVER); } }   /* the queue is gone: park */
    }
    for (;;) { void *a, *b, *c; (void)WaitOnKernelQueue(gEntPark, &a, &b, &c, H_ENT_FOREVER); }                        /* park (a CreateTask task never returns here; the process ends it) */
}
static void (*const volatile gEntTaskEntry)(void *) = entropy_task;
static int er_create(void *c, uint32_t q)
{
    HRegRef node; (void)c;
    if (RegCreateEntry(0, 0, "NetEntropy", 0, &node) != 0) return -1;
    if (RegCreateProperty(0, &node, "Queue", &q, 4u, 0, 0) != 0) { (void)RegDeleteEntry(0, &node, 0); return -1; }
    return 0;
}
static int er_set(void *c, uint32_t q)
{
    HRegRef node; (void)c;
    if (RegLookupEntry(0, 0, "NetEntropy", &node) != 0) return -1;
    if (RegSetProperty(0, &node, "Queue", 0, &q, 4u) == 0) return 0;
    return RegCreateProperty(0, &node, "Queue", &q, 4u, 0, 0) == 0 ? 0 : -1;
}
static int er_remove(void *c)
{
    HRegRef node; (void)c;
    if (RegLookupEntry(0, 0, "NetEntropy", &node) != 0) return 0;     /* already gone */
    return RegDeleteEntry(0, &node, 0) == 0 ? 0 : -1;
}
static int ent_send(void *c, uint32_t n, const uint32_t *hi, const uint32_t *lo)
{
    int r; (void)c;
    dnr_lock();
    r = (int)CNetEntropy(gDnr, n, hi, lo);
    dnr_unlock();
    return r;
}
static const TeRegIo gEntReg = { 0, er_create, er_set, er_remove };
static void ent_start(void)
{
    uint32_t task = 0;
    gEntOn = 0;
    te_ring_init(&gRing);
    te_pump_init(&gPump, 0, ent_send);
    if (CreateKernelQueue(0, &gEntQueue) != 0 || CreateKernelQueue(0, &gEntPark) != 0) { say("entropy: no kernel queue: input timing is not used"); return; }
    if (CreateTask(H_FOUR('n', 'e', 't', 'e'), CurrentKernelProcessID(), (const void *)(uintptr_t)gEntTaskEntry, 0, 0, 0x2000u, 0, 0, &task) != 0) { say("entropy: no reader task: input timing is not used"); return; }
    gEntOn = te_publish(&gEntReg, gEntQueue);
    say(gEntOn ? "entropy: queue published" : "entropy: queue not published");
}
static void ent_run(void)
{
    if (!gEntOn) return;
    te_pump_run(&gPump, &gRing, TickCount());
#ifdef OTMOD_DEBUG_LINES
    {   static uint32_t last; uint32_t t = TickCount();                           /* test builds: a counter line every 5 s (counts only, no times) */
        if (t - last >= 300u) { last = t; begin("entropy: groups sent "); put_u(gPump.sent_groups); put(" words "); put_u(gPump.sent_words); put(" failed "); put_u(gPump.failed_groups); put(" ring dropped "); put_u(gRing.dropped); put(" received "); put_u(gRing.head); emit(); }
    }
#endif
}
static void ent_stop(void)
{
    if (!gEntOn) return;
    te_pump_flush(&gPump);
    te_unpublish(&gEntReg);                                           /* first: the library stops finding the queue */
    (void)NotifyKernelQueue(gEntQueue, 0, 0, H_ENT_QUIT);             /* the reader task stops; the queue and the task go away with the process */
    gEntOn = 0;
    say("entropy: queue unpublished");
}

/* ---- preemptive heartbeat task: keeps DNRC_HOLDER_BEAT flowing even while another program holds MenuSelect() > 60 s ---- */
#define H_HB_PERIOD_MS 1000
#define H_HB_STOP_WAIT_MS 2000
#define H_HB_QUIT ((void *)(uintptr_t)0xFFFFFFFEu)
static uint32_t gHbQueue, gHbDone, gHbPark;
static volatile int gHbRun;
static int gHbOn;
static void hb_task(void *param)
{
    void *p1 = 0, *p2 = 0, *p3 = 0; (void)param;
    for (;;) {
        OSStatus er = WaitOnKernelQueue(gHbQueue, &p1, &p2, &p3, H_HB_PERIOD_MS);
        if (er == 0 && p3 == H_HB_QUIT) break;
        if (gHbRun) {
            dnr_lock();
            if (gHbRun && gDnr != 0) (void)CNetHolderBeat(gDnr);
            dnr_unlock();
        }
    }
    (void)NotifyKernelQueue(gHbDone, 0, 0, 0);
    for (;;) { void *a, *b, *c; (void)WaitOnKernelQueue(gHbPark, &a, &b, &c, H_ENT_FOREVER); }
}
static void (*const volatile gHbTaskEntry)(void *) = hb_task;
static void hb_start(void)
{
    uint32_t task = 0;
    gHbOn = 0;
    gHbRun = 0;
    if (!gDnrLockOn) {
        if (CreateLock(&gDnrLock, 0u) != 0) { say("heartbeat: no lock; using cooperative beat"); return; }
        gDnrLockOn = 1;
    }
    if (CreateKernelQueue(0, &gHbQueue) != 0 || CreateKernelQueue(0, &gHbDone) != 0 || CreateKernelQueue(0, &gHbPark) != 0) {
        say("heartbeat: no kernel queue; using cooperative beat");
        return;
    }
    gHbRun = 1;
    if (CreateTask(H_FOUR('n', 'e', 't', 'h'), CurrentKernelProcessID(), (const void *)(uintptr_t)gHbTaskEntry, 0, 0, 0x2000u, 0, 0, &task) != 0) {
        gHbRun = 0;
        say("heartbeat: no task; using cooperative beat");
        return;
    }
    gHbOn = 1;
    say("heartbeat: preemptive task started");
}
static void hb_stop(void)
{
    void *p1 = 0, *p2 = 0, *p3 = 0;
    if (!gHbOn) return;
    gHbRun = 0;
    (void)NotifyKernelQueue(gHbQueue, 0, 0, H_HB_QUIT);
    OSStatus er = WaitOnKernelQueue(gHbDone, &p1, &p2, &p3, H_HB_STOP_WAIT_MS);
    gHbOn = 0;
    if (th_may_delete_lock(er == 0, &gDnrLockOn)) (void)DeleteLock(&gDnrLock);
    say("heartbeat: preemptive task stopped");
}

/* ---- SET_ADDR, open + link, close ---- */
static int io_set_addr(void *ctx, const TcSettings *s)
{
    uint32_t st = 0; OSErr e; (void)ctx;
    e = (OSErr)CNetSetAddr(gDnr, s->configure == TC_CONFIGURE_MANUAL ? 1u : 0u, s->address, s->mask, s->router, s->dns[0], s->dns[1], &st);
    begin("SET_ADDR -> "); put_signed((long)e); put(" status "); put_u((uint32_t)st); emit();
    if (e != 0 || st != 0u) return TC_E_ADDRESS;
    return TC_OK;
}
static void *link_lower(void *ctl)
{
    static const char *const names[] = { "enet0", "macegrc-", "enet" };
    unsigned i;
    for (i = 0; i < 3u; i++) {
        OSStatus err = 0; void *s = OTStreamOpen(names[i], 0, &err);
        if (s != 0 && err == 0) {
            if (OTStreamIoctl(ctl, 0x410Cu /* I_LINK */, s) >= 0) { (void)OTStreamClose(s); return s; }     /* Apple closes its own handle right after I_LINK, as NetUp does */
            (void)OTStreamClose(s);
        }
    }
    return 0;
}
static int io_ctl_open(void *ctx)
{
    OSStatus err = 0; (void)ctx;
    gCtl = OTStreamOpen("rawip", 0, &err);
    if (gCtl == 0 || err != 0) { gCtl = 0; return TC_E_START; }
#if HOLDER_CTL_WRAP
    { OSStatus e2 = 0; gCtlProv = OTOpenProviderOnStreamPriv(gCtl, &e2); begin("control stream wrapped as a provider: "); put(gCtlProv != 0 && e2 >= 0 ? "yes" : "NO (bare stream kept)"); emit(); if (e2 < 0) gCtlProv = 0; }
#endif
    gLow1 = link_lower(gCtl);
    gLow2 = gLow1 ? link_lower(gCtl) : 0;
    if (!gLow1 || !gLow2) { return TC_E_NO_ETHERNET; }
    say("TCP/IP ON");
    return TC_OK;
}
static int io_if_down(void *ctx) { uint32_t st = 0; int r; (void)ctx; dnr_lock(); r = (int)CNetIfaceDown(gDnr, 1u, &st); dnr_unlock(); return r; }
static int io_ctl_close(void *ctx)
{
    OSStatus e = 0; (void)ctx;
    if (gCtl) { uint32_t hst = 0; dnr_lock(); (void)CNetHolderState(gDnr, 0u, (uint32_t)TC_HE_CLOSING, &hst); dnr_unlock();        /* tell the module this close is on purpose (not a death) */
        e = gCtlProv ? OTCloseProvider(gCtlProv) : OTStreamClose(gCtl); gCtl = 0; gCtlProv = 0; gLow1 = gLow2 = 0; }
    say("TCP/IP OFF");
    return (int)e;
}
static void show_status(const char *when, void *dnr)
{
    DnrcStatus ds; OSStatus a;
    dnr_lock();
    a = CNetStatus(dnr, &ds);
    dnr_unlock();
    begin("STATUS "); put(when); put(": rc "); put_signed(a); put(" on "); put_u((uint32_t)ds.on); put(" flags "); put_u((uint32_t)ds.flags); put(" dhcp_state "); put_u((uint32_t)ds.dhcp_state);
    put(" holder_state "); put_u((uint32_t)ds.holder_state); put(" holder_error "); put_u((uint32_t)ds.holder_error); put(" ip "); put_u((uint32_t)ds.ip); emit();
}
static void io_report(void *ctx, int state, int error)
{
    uint32_t st = 0; (void)ctx;
    dnr_lock();
    (void)CNetHolderState(gDnr, (uint32_t)state, (uint32_t)error, &st);
    dnr_unlock();
    if (state == TC_HS_NONE && error == (int)TC_HE_ACK_GONE) say("helper-gone record acknowledged (nothing is written)");
}

void TcpipHolderMain(void);
void TcpipHolderMain(void)
{
    ThIo io; TcSettings s; EventRecord ev; DnrcStatus st; void *handler; OSStatus r;
    InitGraf((uint8_t *)gQD + 202);
    InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(0); InitCursor(); FlushEvents(0xFFFFu, 0);
    say("TCP/IP Holder started");
    r = InitOpenTransport();
    if (r != 0 || CNetOpen(&gDnr) != 0) { begin("cannot reach the network module -> "); put_signed(r); emit(); return; }
    { TcInfo ti; ti.have = 0; ti.on = 0; ti.holder_state = 0u; ti.holder_error = 0u;
      if (CNetStatus(gDnr, &st) == 0) { ti.have = 1; ti.on = (int)st.on; ti.holder_state = st.holder_state; ti.holder_error = st.holder_error; }
      if (!th_may_start(&ti)) {
        begin("another holder is running: leaving (STATUS_GET on "); put_u((uint32_t)st.on); put(" holder_state "); put_u((uint32_t)st.holder_state); put(")"); emit();
        CNetClose(gDnr);
        return;
      } }
    io.ctx = 0; io.disk_times = io_disk_times; io.seed_start = io_seed_start; io.seed_refresh = io_seed_refresh; io.set_addr = io_set_addr; io.ctl_open = io_ctl_open; io.if_down = io_if_down; io.ctl_close = io_ctl_close;
    io.load_settings = io_load_settings; io.report = io_report;
    handler = NewRoutineDescriptor(gQuitProc, 0x0FE0u /* uppAEEventHandlerProcInfo */, 1 /* kPowerPCISA */);
    if (handler) (void)AEInstallEventHandler(H_FOUR('a', 'e', 'v', 't'), H_FOUR('q', 'u', 'i', 't'), handler, 0, 0);
    th_init(&gH);
    gH.helper_gone = (st.holder_state == 0u && st.holder_error == TC_HE_HELPER_GONE) ? 1 : 0;
    gSawGone = gH.helper_gone;
    if (gH.helper_gone) say("STATUS says: TCP/IP was switched off because the previous helper program stopped");
    show_status("at start", gDnr);
    gResult = 1;
    { int lrc = io_load_settings(0, &s);
      if (lrc != 0) { begin("settings file not read (rc "); put_signed(lrc); put(") "); put("-> nothing done"); emit(); io_report(0, TC_HS_NONE, 0); gResult = 2; }
      else if (!th_should_start(&s)) { begin("settings read: connect="); put_u((uint32_t)s.connect); put(" configure="); put_u((uint32_t)s.configure); put(": TCP/IP is off or the numbers are not valid -> nothing done"); emit(); io_report(0, TC_HS_NONE, 0); gResult = 3; }
    }
    if (gResult == 1) {
        uint32_t t_start = 0, t_beat = 0;
#if HOLDER_SELFTEST_S
        uint32_t now = 0;
#endif
        { int src = th_start(&io, &gH, &s); if (src != TC_OK) { begin("th_start failed, TC_E_"); put_u((uint32_t)src); emit(); gResult = 4; } else { ent_start(); hb_start(); } }
        GetDateTime(&t_start);
        t_beat = TickCount() - 60u;
#if HOLDER_SELFTEST_S
        t_start = TickCount();
#endif
        for (;;) {
#if HOLDER_SELFTEST_S
            {
                now = TickCount();                                   /* ticks, as the probe counts: GetDateTime (the clock chip) ran slower than the ticks in the emulator (net44kill: no end after 45 s) */
                if (now - t_start >= (uint32_t)HOLDER_SELFTEST_S * 60u) {
                    if (HOLDER_SELFTEST_DIE && !gSawGone) { say("SELFTEST: leaving WITHOUT closing anything (the holder was 'killed')"); return; }
                    say("SELFTEST: quit flag set (the same flag the quit event sets)"); th_request_quit(&gH);
                }
            }
#endif
            if (!gHbOn && gH.state == TH_RUNNING && !gQuitFlag && !gH.quit && (uint32_t)(TickCount() - t_beat) >= 60u) {
                t_beat = TickCount();
                io_report(0, TC_HS_RUNNING, 0);
            }
            if (WaitNextEvent(0xFFFFu /* everyEvent: a high-level event needs highLevelEventMask 0x0400; (1<<15) = 0x8000 is app4Evt and never delivered the quit event (round 32d, tests/net/wire/check_holder_events.sh) */, &ev, 20, 0) && ev.what == 23 /* kHighLevelEvent */) (void)AEProcessAppleEvent(&ev);
            if (gQuitFlag && !gSawQuitLine) { gSawQuitLine = 1; say("QUIT: the quit event was received and its handler ran");
#ifdef HOLDER_QUIT_PROBE
                if (gPrbHave) prb_report(); else say("QPROBE flag set without the handler's record (the selftest flag?)");
#endif
            }
            ent_run();
            if (gQuitFlag || gH.quit) { ent_stop(); hb_stop(); }
            if (th_tick(&io, &gH)) { say("QUIT: th_tick finished (IFACE_DOWN, control stream closed): leaving the loop"); break; }
            if (gH.state == TH_FAILED && !gQuitFlag) { wait_ticks(60u); }                  /* failed: the state stays visible to the panel until a quit */
        }
    }
    hb_stop();
    if (handler) (void)AERemoveEventHandler(H_FOUR('a', 'e', 'v', 't'), H_FOUR('q', 'u', 'i', 't'), handler, 0);
    say("QUIT: event handler removed");
    show_status("at end", gDnr);
    dnr_lock();
    CNetClose(gDnr);               /* after a late heartbeat task: wait until it has left the stream; the end of the program frees the lock */
    dnr_unlock();
    say("QUIT: private-call stream closed");
    say("TCP/IP Holder leaves");
    if (gResult == 1) say("HOLDER RESULT: DONE");
    else { begin("HOLDER RESULT: NOTHING DONE OR FAILED, reason code "); put_u((uint32_t)gResult); emit(); }
}
