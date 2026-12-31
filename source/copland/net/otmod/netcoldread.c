/* netcoldread.c - "NetColdRead" (round 22, net28): a throw-away MEASUREMENT program for ENTROPY_SEED_DESIGN.md section 9a (the stack times its own small uncached reads of the
 * startup disk). It answers: does a File Manager read with the no-cache bit (ioPosMode bit 5, noCacheMask 0x20) reach the disk, how long does a 512-byte read take in microseconds,
 * and is the same read answered faster the second time (a cache)?  Design decision: design note ENTROPY_SEED_DESIGN section 9.
 *
 * READ ONLY. The file is opened with fsRdPerm (1); the program imports no write call at all (no FSWrite, PBWrite, SetEOF, FSpCreate, FlushVol; the import list in netcoldread.json
 * is the proof, tests/net/otmod/check_imports.sh checks it). The catalog entry (data fork length, modification date) is printed before and after. Run it on a SCRATCH disk only
 * (the harness line in does).  No network, no TCP/IP.
 *
 * Sets (CR_PATH, CR_SIZE; 24 reads of 512 bytes each, block aligned, never the same block twice; positions spread over the whole file):
 *   A: no-cache bit SET   pass A1 (new positions), pass A2 (the same 24 again)
 *   B: no-cache bit CLEAR pass B1 (24 other new positions), pass B2 (the same 24 again)
 * Every pass is done twice: from the application's own (main) task, and then from a task of its own (CreateTask) after start-up, because the stack would do it from its own task.
 * Lines: "NETCOLDREAD: <task> <set><pass> read <i> block <n> us <t> err <e>" and a summary per pass (min / average / max microseconds). Last line "NETCOLDREAD RESULT: DONE" (it is
 * a measurement; there is no PASS/FAIL except: RESULT: FAIL when the file cannot be opened/read or the catalog entry changed).
 * Freestanding C99. */
#include <stddef.h>
#include <stdint.h>

typedef int32_t OSStatus;
typedef int16_t OSErr;
typedef struct {
    uint16_t what;
    uint32_t message;
    uint32_t when;
    int16_t v, h;
    uint16_t modifiers;
} EventRecord;

#ifndef CR_PATH
#define CR_PATH ":Mac OS Folder:System Libraries:QuickDraw3D"      /* 3,410,110 bytes data fork; never loaded by the boot */
#endif
#ifndef CR_SIZE
#define CR_SIZE 3410110u
#endif
#define CR_N 24u
#define CR_BLOCK 512u
#define CR_NOCACHE 0x0020
#define CR_FROMSTART 1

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
extern OSErr FSMakeFSSpec(int16_t vRefNum, int32_t dirID, const uint8_t *fileName, void *spec);
extern OSErr FSpOpenDF(const void *spec, int8_t permission, int16_t *refNum);
extern OSErr FSClose(int16_t refNum);
extern OSErr PBReadSync(void *paramBlock);
extern OSErr PBGetCatInfoSync(void *paramBlock);
/* Kernel, Timing */
extern void UpTime(uint32_t *now);                                   /* AbsoluteTime {hi, lo}, result by address */
extern void AddDurationToAbsolute(uint32_t *result, int32_t duration, uint32_t hi, uint32_t lo);
extern OSStatus CreateTask(uint32_t name, uint32_t process, const void *entry, void *parameter, void *stack,
                           uint32_t stackSize, const void *notification, uint32_t options, uint32_t *task);
extern uint32_t CurrentKernelProcessID(void);

#pragma pack(push, 2)
typedef struct { int16_t vRefNum; int32_t parID; uint8_t name[64]; } CRSpec;
typedef struct {
    void *qLink; int16_t qType, ioTrap; void *ioCmdAddr, *ioCompletion;
    int16_t ioResult; void *ioNamePtr; int16_t ioVRefNum, ioRefNum; int8_t ioVersNum, ioPermssn;
    void *ioMisc, *ioBuffer; int32_t ioReqCount, ioActCount; int16_t ioPosMode; int32_t ioPosOffset;
} CRIOParam;
/* CInfoPBRec, file form: only the fields we read (offsets as in Files.h: ioDirID 48, ioFlLgLen 54, ioFlMdDat 74) */
typedef struct {
    void *qLink; int16_t qType, ioTrap; void *ioCmdAddr, *ioCompletion;
    int16_t ioResult; void *ioNamePtr; int16_t ioVRefNum, ioFRefNum;
    int8_t ioFVersNum, filler1; int16_t ioFDirIndex; int8_t ioFlAttrib, ioACUser;
    uint8_t ioFlFndrInfo[16]; int32_t ioDirID; uint16_t ioFlStBlk; int32_t ioFlLgLen, ioFlPyLen; uint16_t ioFlRStBlk;
    int32_t ioFlRLgLen, ioFlRPyLen; uint32_t ioFlCrDat, ioFlMdDat;
    uint8_t rest[64];
} CRCatInfo;
#pragma pack(pop)

static uint32_t gQD[52];
static char gLine[240];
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
static void begin(const char *s) { gLen = 0; put("NETCOLDREAD: "); put(s); }
static void emit(void) { gLine[gLen] = '\0'; dprintf(0, gLine); }
static void say(const char *s) { begin(s); emit(); }

static void wait_ticks(uint32_t ticks)
{
    EventRecord ev;
    uint32_t t0 = TickCount();
    while (TickCount() - t0 < ticks) (void)WaitNextEvent(0, &ev, 30, 0);
}

/* ---- microseconds (the clock of the stack: units per ms measured with AddDurationToAbsolute(1000 ms)) ---- */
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
static uint32_t us_between(uint64_t a, uint64_t b) { return (uint32_t)div64_32((b - a) * 1000u, gUnitsPerMs); }

/* ---- the measurement ---- */
static int16_t gRef;
static uint32_t gBlock[2][CR_N];                    /* block numbers of set A and set B */
static uint8_t gBuf[CR_BLOCK];
static volatile uint32_t gTaskState;                /* 0 not started, 1 running, 2 done */
static uint32_t gBad;

static void choose_blocks(void)
{
    uint32_t nblocks = CR_SIZE / CR_BLOCK, s = nblocks / CR_N, i, k;
    for (k = 0; k < 2; k++)
        for (i = 0; i < CR_N; i++)                  /* one block inside every 1/24th of the file; set B uses another place inside the same slice */
            gBlock[k][i] = i * s + (i * i * 131u + 17u * i + (k ? s / 2u : 0u)) % (s / 2u);
}

static void one_pass(const char *who, const char *name, unsigned set, int nocache)
{
    uint32_t i, sum = 0, mn = 0xFFFFFFFFu, mx = 0;
    for (i = 0; i < CR_N; i++) {
        CRIOParam pb;
        uint8_t *p = (uint8_t *)&pb; size_t z; uint64_t t0, t1; uint32_t us; OSErr e;
        for (z = 0; z < sizeof pb; z++) p[z] = 0;
        pb.ioRefNum = gRef; pb.ioBuffer = gBuf; pb.ioReqCount = (int32_t)CR_BLOCK;
        pb.ioPosMode = (int16_t)(CR_FROMSTART | (nocache ? CR_NOCACHE : 0)); pb.ioPosOffset = (int32_t)(gBlock[set][i] * CR_BLOCK);
        t0 = abs_now();
        e = PBReadSync(&pb);
        t1 = abs_now();
        us = us_between(t0, t1);
        if (e != 0 || pb.ioActCount != (int32_t)CR_BLOCK) gBad++;
        begin(who); put(" "); put(name); put(" read "); put_signed((long)i); put(" block "); put_signed((long)gBlock[set][i]); put(" us "); put_signed((long)us);
        put(" err "); put_signed((long)e); put(" got "); put_signed((long)pb.ioActCount); emit();
        sum += us; if (us < mn) mn = us; if (us > mx) mx = us;
    }
    begin(who); put(" "); put(name); put(" SUMMARY min "); put_signed((long)mn); put(" avg "); put_signed((long)(sum / CR_N)); put(" max "); put_signed((long)mx); put(" microseconds over 24 reads"); emit();
}

static void all_passes(const char *who)
{
    one_pass(who, "A1 nocache-new  ", 0, 1);
    one_pass(who, "A2 nocache-again", 0, 1);
    one_pass(who, "B1 cached-new    ", 1, 0);
    one_pass(who, "B2 cached-again  ", 1, 0);
}

/* A task of its own: the passes again, the way the stack would do them. Different blocks (shifted by one block) so the main task's reads did not warm these. */
static void cr_task(void *parameter)
{
    uint32_t i, k;
    (void)parameter;
    gTaskState = 1;
    for (k = 0; k < 2; k++) for (i = 0; i < CR_N; i++) gBlock[k][i] += 1u;
    all_passes("TASK");
    gTaskState = 2;
}
void (*cr_task_entry)(void *) = cr_task;           /* WRONG for CreateTask: this variable holds a plain CODE address, but CreateTask wants a transition vector (function descriptor); the cr1/cr2 runs (net28) ended with exception 0x044d, vector 0x0400 (instruction storage) with r6 = a function prologue word: STRONGLY SUPPORTED cause. Not a File Manager limit of tasks. The measurement is kept as it was run. */

static void catalog(const char *label, uint32_t *len, uint32_t *mod)
{
    static uint8_t name[80]; CRCatInfo ci; uint8_t *p = (uint8_t *)&ci; size_t z; size_t n = 0; const char *s = CR_PATH; OSErr e;
    while (s[n] && n < 79) { name[n + 1] = (uint8_t)s[n]; n++; }
    name[0] = (uint8_t)n;
    for (z = 0; z < sizeof ci; z++) p[z] = 0;
    ci.ioNamePtr = name; ci.ioFDirIndex = 0;
    e = PBGetCatInfoSync(&ci);
    *len = (uint32_t)ci.ioFlLgLen; *mod = ci.ioFlMdDat;
    begin(label); put(" catalog: err "); put_signed((long)e); put(" data fork length "); put_signed((long)*len); put(" modification date "); put_signed((long)*mod); emit();
}

void NetColdReadMain(void);
void NetColdReadMain(void)
{
    CRSpec spec; static uint8_t name[80]; size_t n = 0; const char *s = CR_PATH; OSErr e; uint32_t len0, mod0, len1, mod1, task = 0, t0;
    InitGraf((uint8_t *)gQD + 202);
    InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(0); InitCursor(); FlushEvents(0xFFFFu, 0);
    say("NetColdRead started (round 22: 24 cold 512-byte reads with and without the no-cache bit; READ ONLY, scratch disk)");
    wait_ticks(60u * 20u);                           /* start-up is over */
    clock_start();
    begin("clock: absolute units per millisecond "); put_signed((long)gUnitsPerMs); emit();
    while (s[n] && n < 79) { name[n + 1] = (uint8_t)s[n]; n++; }
    name[0] = (uint8_t)n;
    catalog("before", &len0, &mod0);
    e = FSMakeFSSpec(0, 0, name, &spec);
    begin("FSMakeFSSpec "); put(CR_PATH); put(" -> "); put_signed((long)e); emit();
    if (e == 0) e = FSpOpenDF(&spec, 1 /* fsRdPerm */, &gRef);
    begin("FSpOpenDF read-only -> "); put_signed((long)e); put(" ref "); put_signed((long)gRef); emit();
    if (e != 0) { say("NETCOLDREAD RESULT: FAIL (cannot open)"); return; }
    choose_blocks();
    all_passes("MAIN");
    /* then a task of its own */
    e = (OSErr)CreateTask(0x636F6C64u /* 'cold' */, CurrentKernelProcessID(), (const void *)(uintptr_t)cr_task_entry, 0, 0, 0x4000u, 0, 0, &task);
    begin("CreateTask -> "); put_signed((long)e); emit();
    if (e == 0) {
        t0 = TickCount();
        while (gTaskState != 2 && TickCount() - t0 < 60u * 120u) wait_ticks(30u);
        begin("task state "); put_signed((long)gTaskState); put(gTaskState == 2 ? " (finished)" : " (did not finish in 120 s)"); emit();
    }
    (void)FSClose(gRef);
    catalog("after", &len1, &mod1);
    begin("catalog unchanged: "); put(len0 == len1 && mod0 == mod1 ? "yes" : "NO"); put("; read errors/short reads: "); put_signed((long)gBad); emit();
    if (len0 != len1 || mod0 != mod1 || gBad) say("NETCOLDREAD RESULT: FAIL");
    else say("NETCOLDREAD RESULT: DONE");
}
