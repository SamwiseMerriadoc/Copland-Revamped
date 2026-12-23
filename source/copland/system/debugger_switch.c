/* ---------------------------------------------------------------------------------------------------
 * DebuggerSwitch -- a faceless end-user program: sets the low-level debugger nub at start-up and keeps
 * the crash log.
 *
 * 1. Nub. Copland D11E4 hands an unhandled exception in a program to the low-level nub, which waits for
 *    a debugger host on the serial port. With no host the whole machine freezes. One Kernel call, made
 *    from an ordinary program once the system is up, clears the nub's enable flag; from then on a
 *    crashing program ends with the standard "unexpectedly quit" alert (error -2,418) and the machine
 *    keeps running (Study C addendum, task 3.2: VERIFIED on pm7500, pmg3dt and pm7100, 2026-12-16..18).
 *    KernelDebugUtil (a 'tvect' export of Kernel) with selector 0 and a 24-byte block whose first word
 *    is 'LNUB' calls ConfigureLowLevelNub(flags) before any privilege check; flags bit 0 clear = nub off.
 *    The nub is switched off unless the "Power Debugger" control panel's settings file says "nub=1"; the
 *    panel only writes that file, so a change takes effect at the next start-up (owner, 2026-12-18).
 *
 * 2. Crash log (owner decision 2026-12-18: "have Copland write the program name, exception type and
 *    address to a file when a program crashes"). D11E4's DebuggerSupport library lets one program
 *    register as the system's high-level debugger. KernelCore RunExceptionHandler then sends it every
 *    task exception as a message (SendExceptionToDebugger: a 648-byte copy of the exception record,
 *    sent and waited for with no time limit) before the program's own handler and again, when there is
 *    no handler, before the task is ended; any reply other than 0 and -2,499 lets the kernel go on
 *    exactly as with no debugger registered (KernelCore 0x1000c270..0x1000c29c and 0x1000c3a0..; read
 *    from the binary, 2026-12-18). This is independent of the nub: it works with the nub on or off.
 *
 *    The answer must come from a kernel task, never from the program's cooperative side: the kernel
 *    also sends task-creation notices, and launching a program then waits for the debugger while the
 *    launch holds the cooperative scheduler, so a cooperative debugger stops every launch (probe run
 *    20261218_163133_pm7500_clprobe: the second startup program never started, menu bar empty for
 *    3 min). So a kernel task of this program waits in DSWaitForException and answers every message at
 *    once (DSResumeFromException with -2,418). A crash is first put in a small queue (four entries).
 *    The cooperative side wakes once a second, keeps a list of the running programs' names (a crashed
 *    program is usually gone from the Process Manager's list by the time its line is written: run
 *    20261218_163559_pm7500_cl_v2) and appends one line per queued crash to "Crash Log" in the
 *    Preferences folder. Task creation and termination notices (kinds 16 and 15) are answered without
 *    logging; a second notice in a row for the same task, address and kind (the kernel's last-chance
 *    call) is not queued again. A crash that keeps repeating (run 20261218_173544_alias3_pm7500: the
 *    Finder trapping every 1.5 s) is written once, then summed up in one line; the log stops at 64 KB.
 *
 * Owner decision 2026-12-18: end-user images only, as a companion to `enduserpatch
 * --no-debugger-traps`, installed hidden in "Mac OS Folder:Extensions" as a background-only 'appe'
 * (SIZE flags 0x1480, like D11E4's own NotificationServer). SystemProcess:LaunchBackgroundApps starts
 * every 'appe' there at boot. Goldens, CST images and play mode keep the nub. With the crash log off
 * ("log=0"), the program makes the nub call and has nothing else to do.
 *
 * It never ends during the start: every path that ends it first waits until the Finder runs and five seconds
 * more (three minutes at most for the Finder), as sounds_monitors_startup.c does. A background program that
 * ends at once during the start disturbs the Finder on the G3 and the Power Mac 7100 (F-55): an empty 'appe' raised
 * assertions and the Finder crashed (runs g_e1 and g_e2, 2026-12-22); this program with "log=0" gave a data
 * access exception in the Finder's task (runs r2 and r3 *_l0n, 2026-12-22). The nub call stays before the wait.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

typedef int16_t OSErr;
typedef int32_t OSStatus;
typedef uint8_t Boolean;
typedef uint32_t KernelID;
typedef KernelID TaskID, KernelProcessID;
typedef int32_t Duration;
typedef OSStatus (*TaskProc)(void *parameter);

typedef struct {
    int16_t vRefNum;
    int32_t parID;
    uint8_t name[64];
} FSSpec;

typedef struct {
    uint16_t what;
    uint32_t message;
    uint32_t when;
    int16_t v, h;
    uint16_t modifiers;
} EventRecord;

typedef struct {
    uint32_t hi, lo;
} ProcessSerialNumber;

typedef struct {
    int16_t year, month, day, hour, minute, second, dayOfWeek;
} DateTimeRec;

/* ProcessInfoRec, mac68k alignment (60 bytes): length 0, name 4, PSN 8, type 16, signature 20, ... */
typedef struct {
    uint32_t length;
    uint8_t *name;
    uint32_t rest[13];
} ProcessInfoRec;

/* TaskInformation (Kernel.h D11E4, version 1): name first (blue_box_68k_exception_vectors.c). */
typedef struct { /* D11E4 Kernel.h: 60 bytes for kTaskInformationVersion 1; name first */
    uint32_t name;
    uint32_t other[15];
} TaskInformation;

enum { noErr = 0, fnfErr = -43, dupFNErr = -48 };
enum { fsRdPerm = 1, fsRdWrPerm = 3, fsFromLEOF = 2 };
enum { kOnSystemDisk = -32768 };
enum { kDurationForever = 0x7FFFFFFF };
enum { kTaskTermination = 15, kTaskCreation = 16, kKindCount = 17 };

/* ---- imports: InterfaceLib unless noted ---- */
extern OSErr KernelDebugUtil(int32_t selector, void *block);                             /* Kernel */
extern OSStatus CreateTask(uint32_t name, KernelProcessID owner, TaskProc entry, void *parameter,
                           void *stackBase, uint32_t stackSize, const void *notification, uint32_t options,
                           TaskID *task);                                                 /* Kernel */
extern KernelProcessID CurrentKernelProcessID(void);                                     /* Kernel */
extern OSStatus GetTaskInformation(TaskID task, uint32_t version, TaskInformation *info); /* Kernel */
extern OSStatus DelayFor(Duration d);                                                     /* Kernel */
extern OSStatus DSRegisterDebugger(void);                                     /* DebuggerSupport */
extern OSStatus DSWaitForException(uint32_t *record, Duration timeout);      /* DebuggerSupport */
extern OSStatus DSResumeFromException(uint32_t messageID, OSStatus result);  /* DebuggerSupport */
extern OSErr FindFolder(int16_t vRefNum, uint32_t folderType, Boolean createFolder, int16_t *foundVRefNum,
                        int32_t *foundDirID);
extern OSErr FSMakeFSSpec(int16_t vRefNum, int32_t dirID, const uint8_t *fileName, FSSpec *spec);
extern OSErr FSpCreate(const FSSpec *spec, uint32_t creator, uint32_t fileType, int16_t scriptTag);
extern OSErr FSpOpenDF(const FSSpec *spec, int8_t permission, int16_t *refNum);
extern OSErr FSRead(int16_t refNum, int32_t *count, void *buffer);
extern OSErr FSWrite(int16_t refNum, int32_t *count, const void *buffer);
extern OSErr SetFPos(int16_t refNum, int16_t posMode, int32_t posOff);
extern OSErr GetEOF(int16_t refNum, int32_t *logEOF);
extern OSErr FSClose(int16_t refNum);
extern OSErr FlushVol(const uint8_t *volName, int16_t vRefNum);
extern Boolean WaitNextEvent(uint16_t mask, EventRecord *event, uint32_t sleep, void *mouseRgn);
extern void GetDateTime(uint32_t *secs);
extern void SecondsToDate(uint32_t secs, DateTimeRec *d);
extern OSErr GetNextProcess(ProcessSerialNumber *psn);
extern OSErr GetProcessInformation(const ProcessSerialNumber *psn, ProcessInfoRec *info);

#define FOURCC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

/* =================================================================================================
 * Settings (format shared with power_debugger.c): "nub=0|1", "log=0|1"; defaults nub off, log on.
 * ================================================================================================= */
static const uint8_t kPrefsName[] = "\x1A" "Power Debugger Preferences";

static void read_settings(Boolean *nub, Boolean *log)
{
    int16_t vref, ref;
    int32_t dir, n;
    FSSpec spec;
    char buf[128];
    *nub = 0;
    *log = 1;
    if (FindFolder(kOnSystemDisk, FOURCC('p', 'r', 'e', 'f'), 0, &vref, &dir) != noErr ||
        FSMakeFSSpec(vref, dir, kPrefsName, &spec) != noErr || FSpOpenDF(&spec, fsRdPerm, &ref) != noErr)
        return;
    n = (int32_t)sizeof buf;
    (void)FSRead(ref, &n, buf);
    (void)FSClose(ref);
    for (int32_t i = 0; i + 4 < n; i++) {
        if ((i == 0 || buf[i - 1] == '\r' || buf[i - 1] == '\n') && buf[i + 3] == '=') {
            Boolean on = buf[i + 4] == '1';
            if (buf[i] == 'n' && buf[i + 1] == 'u' && buf[i + 2] == 'b')
                *nub = on;
            else if (buf[i] == 'l' && buf[i + 1] == 'o' && buf[i + 2] == 'g')
                *log = on;
        }
    }
}

/* =================================================================================================
 * Crash watch: kernel task (no Toolbox calls) -> cooperative writer.
 * DSWaitForException record (DebuggerSupport, read from the binary 2026-12-18):
 *   [0] first word of the kernel's exception record (TaskID of the task that took the exception)
 *   [1] sending kernel process, [2] address space, [3] message ID (for DSResumeFromException)
 *   [4] exception kind, [5] MachineInformation *, [6] RegisterInformation *, [7] FPUInformation *,
 *   [8] info word; [5..7] point into the message, valid until the reply.
 * MachineInformation (PowerPC): CTR 0, LR 8, PC 16 (UnsignedWide, low word at +4), ..., DAR 48.
 * ================================================================================================= */
typedef struct {
    uint32_t task, taskName, kind, pc, lr, dar;
} Crash;

enum { kQueueSize = 4 };                 /* power of two */
static volatile Crash g_queue[kQueueSize];
static volatile uint32_t g_put, g_got;   /* written by the kernel task / by the cooperative side */

OSStatus CrashWatchTask(void *parameter);
TaskProc volatile g_tv_crash_watch = CrashWatchTask; /* elf2pef turns this into a TVect address */

static uint32_t rd32(const volatile uint32_t *p, uint32_t byteOffset)
{
    return p ? p[byteOffset / 4u] : 0u;
}

OSStatus CrashWatchTask(void *parameter)
{
    uint32_t m[16];
    uint32_t lastTask = 0, lastPC = 0, lastKind = 0;
    (void)parameter;
    for (;;) {
        for (int i = 0; i < 16; i++)
            m[i] = 0;
        if (DSWaitForException(m, kDurationForever) != noErr) {
            (void)DelayFor(1000);
            continue;
        }
        uint32_t kind = m[4];
        const volatile uint32_t *ms = (const volatile uint32_t *)(uintptr_t)m[5];
        uint32_t pc = rd32(ms, 20);
        if (kind != kTaskTermination && kind != kTaskCreation && g_put - g_got < kQueueSize &&
            !(m[0] == lastTask && pc == lastPC && kind == lastKind)) {
            TaskInformation ti;
            ti.name = 0;
            (void)GetTaskInformation(m[0], 1, &ti);
            volatile Crash *q = &g_queue[g_put & (kQueueSize - 1)];
            q->task = m[0];
            q->taskName = ti.name;
            q->kind = kind;
            q->pc = pc;
            q->lr = rd32(ms, 12);
            q->dar = rd32(ms, 52);
            lastTask = m[0], lastPC = pc, lastKind = kind;
            __asm__ volatile("sync" ::: "memory");
            g_put = g_put + 1;
        }
        (void)DSResumeFromException(m[3], -2418);
    }
    return 0;
}

/* ---- cooperative writer ---- */
static const char *const kKindNames[kKindCount] = {
    "kUnknownException", "kIllegalInstructionException", "kTrapException", "kAccessException",
    "kUnmappedMemoryException", "kExcludedMemoryException", "kReadOnlyMemoryException",
    "kUnresolvablePageFaultException", "kPrivilegeViolationException", "kTraceException",
    "kInstructionBreakpointException", "kDataBreakpointException", "kIntegerException",
    "kFloatingPointException", "kStackOverflowException", "kTaskTerminationException",
    "kTaskCreationException"};

static char g_line[256];
static uint32_t g_len;

static void put(const char *s)
{
    while (*s && g_len < sizeof g_line - 2)
        g_line[g_len++] = *s++;
}
static void put_n(const uint8_t *s, uint32_t n)
{
    for (uint32_t i = 0; i < n && g_len < sizeof g_line - 2; i++)
        g_line[g_len++] = (char)s[i];
}
static void put_dec(uint32_t v, int width)
{
    char t[10];
    int n = 0;
    do {
        t[n++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v && n < 10);
    while (n < width && n < 10)
        t[n++] = '0';
    while (n)
        put_n((const uint8_t *)&t[--n], 1);
}
static void put_hex(uint32_t v)
{
    static const char d[] = "0123456789ABCDEF";
    char t[11] = "0x";
    for (int i = 9; i >= 2; i--, v >>= 4)
        t[i] = d[v & 15u];
    t[10] = 0;
    put(t);
}
static void put_type(uint32_t t)
{
    uint8_t c[4] = {(uint8_t)(t >> 24), (uint8_t)(t >> 16), (uint8_t)(t >> 8), (uint8_t)t};
    for (int i = 0; i < 4; i++)
        if (c[i] < 0x20 || c[i] == 0x7F)
            c[i] = '?';
    put_n(c, 4);
}

/* Names of the running programs by signature. Each program's main task is named after its creator
 * (e.g. 'ddsk' for Disk Copy), so a crashed task's name finds its program here even after the Process
 * Manager has removed it. Refreshed once a second; an entry stays until the slot is needed again. */
enum { kNames = 16 };
static struct {
    uint32_t signature;
    uint8_t name[32];
} g_names[kNames];
static uint32_t g_nextSlot;

static void remember_programs(void)
{
    ProcessSerialNumber psn = {0, 0};
    ProcessInfoRec info;
    uint8_t name[32];
    while (GetNextProcess(&psn) == noErr) {
        name[0] = 0;
        info.length = 60;
        info.name = name;
        for (int i = 0; i < 13; i++)
            info.rest[i] = 0;
        if (GetProcessInformation(&psn, &info) != noErr || name[0] == 0 || name[0] > 31)
            continue;
        uint32_t sig = info.rest[3]; /* processSignature, offset 20 */
        int k = 0;
        while (k < kNames && g_names[k].signature != sig)
            k++;
        if (k == kNames) {
            k = (int)(g_nextSlot++ % kNames);
            g_names[k].signature = sig;
        }
        for (int i = 0; i <= name[0]; i++)
            g_names[k].name[i] = name[i];
    }
}

static const uint8_t *program_name(uint32_t signature)
{
    for (int k = 0; k < kNames; k++)
        if (g_names[k].signature == signature && g_names[k].name[0])
            return g_names[k].name;
    return 0;
}

enum { kLogLimit = 65536 }; /* the log stops growing at 64 KB */

/* Append g_line[0..g_len) to "Crash Log" in the Preferences folder (created when missing). */
static void append_line(void)
{
    static const uint8_t kLogName[] = "\x09" "Crash Log";
    int16_t vref, ref;
    int32_t dir, n, eof = 0;
    FSSpec spec;
    OSErr err = FindFolder(kOnSystemDisk, FOURCC('p', 'r', 'e', 'f'), 1, &vref, &dir);
    if (err != noErr)
        return;
    err = FSMakeFSSpec(vref, dir, kLogName, &spec);
    if (err != noErr && err != fnfErr)
        return;
    err = FSpCreate(&spec, FOURCC('t', 't', 'x', 't'), FOURCC('T', 'E', 'X', 'T'), 0);
    if ((err != noErr && err != dupFNErr) || FSpOpenDF(&spec, fsRdWrPerm, &ref) != noErr)
        return;
    if (GetEOF(ref, &eof) == noErr && eof + (int32_t)g_len <= kLogLimit) {
        (void)SetFPos(ref, fsFromLEOF, 0);
        n = (int32_t)g_len;
        (void)FSWrite(ref, &n, g_line);
    }
    (void)FSClose(ref);
    (void)FlushVol(0, spec.vRefNum);
}

static void put_now(void)
{
    uint32_t secs;
    DateTimeRec dt;
    GetDateTime(&secs);
    SecondsToDate(secs, &dt);
    put_dec((uint32_t)dt.year, 4), put("-"), put_dec((uint32_t)dt.month, 2), put("-"), put_dec((uint32_t)dt.day, 2);
    put(" "), put_dec((uint32_t)dt.hour, 2), put(":"), put_dec((uint32_t)dt.minute, 2), put(":");
    put_dec((uint32_t)dt.second, 2);
}

static void log_crash(const Crash *c)
{
    const uint8_t *name;
    g_len = 0;
    put_now(), put("  ");
    if ((name = program_name(c->taskName)) != 0)
        put_n(name + 1, name[0]), put(" ");
    put("(task '"), put_type(c->taskName), put("')  ");
    put(c->kind < kKindCount ? kKindNames[c->kind] : "exception "), put(c->kind < kKindCount ? "" : "?");
    put(" at "), put_hex(c->pc), put("  LR "), put_hex(c->lr);
    if (c->kind >= 3 && c->kind <= 7)
        put("  data address "), put_hex(c->dar);
    put("\r");
    append_line();
}

/* A crash that repeats (same program, kind and address) is written once; the repeats are counted and
 * summed up in one line when a different crash arrives, ten seconds pass without another repeat, or,
 * while it keeps repeating, once a minute. */
static uint32_t g_lastName, g_lastPC, g_lastKind, g_repeats, g_quiet, g_since;

/* The kernel asks the debugger before the program's own exception handler runs (KernelCore
 * RunExceptionHandler), so an exception the program recovers from would be logged like a crash. The task of
 * the newest line is therefore checked about three seconds later; if it still exists, a note says so. A task
 * that is gone gives kernelIDErr (-2419; scratch diagnostic sessions 20261218_190200_diag_alias_pm7500 and
 * 20261218_190405_diag_dc_pm7100), and no note is written. */
static uint32_t g_watchTask, g_watchWakes;

static void check_watch(void)
{
    TaskInformation ti;
    if (g_watchTask == 0 || ++g_watchWakes < 3)
        return;
    if (GetTaskInformation(g_watchTask, 1, &ti) == noErr) {
        g_len = 0;
        put_now(), put("  the program kept running after the exception above\r");
        append_line();
    }
    g_watchTask = 0;
}

static void log_repeats(void)
{
    if (g_repeats == 0)
        return;
    g_len = 0;
    put_now(), put("  the crash above happened "), put_dec(g_repeats, 1), put(" more time");
    put(g_repeats == 1 ? "\r" : "s\r");
    append_line();
    g_repeats = 0;
    g_since = 0;
}

static void record(const Crash *c)
{
    if (c->taskName == g_lastName && c->pc == g_lastPC && c->kind == g_lastKind) {
        g_repeats++;
        g_quiet = 0;
        return;
    }
    log_repeats();
    if (g_watchTask) {                       /* settle the previous line's note first */
        g_watchWakes = 3;
        check_watch();
    }
    log_crash(c);
    g_lastName = c->taskName, g_lastPC = c->pc, g_lastKind = c->kind;
    g_watchTask = c->task, g_watchWakes = 0;
}

/* ---- the wait before the program ends ---- */
enum { kWaitMostSeconds = 180, kSettleSeconds = 5 };

static int finder_runs(void)
{
    ProcessSerialNumber psn = {0, 0};
    ProcessInfoRec info;
    while (GetNextProcess(&psn) == noErr) {
        info.length = 60;
        info.name = 0;
        for (int i = 0; i < 13; i++)
            info.rest[i] = 0;
        if (GetProcessInformation(&psn, &info) == noErr && info.rest[3] == FOURCC('M', 'A', 'C', 'S'))
            return 1;
    }
    return 0;
}

static void sleep_second(void)
{
    EventRecord ev;
    (void)WaitNextEvent(0, &ev, 60, 0); /* null events only */
}

static void wait_for_finder(void)
{
    for (int i = 0; i < kWaitMostSeconds && !finder_runs(); i++)
        sleep_second();
    for (int i = 0; i < kSettleSeconds; i++) /* the desktop is drawn just after the Finder appears */
        sleep_second();
}

static void crash_logger(void) /* returns only if the log cannot be started */
{
    EventRecord ev;
    TaskID task;
    if (DSRegisterDebugger() != noErr)
        return;
    if (CreateTask(FOURCC('C', 'r', 's', 'h'), CurrentKernelProcessID(), g_tv_crash_watch, 0, 0, 0, 0, 0,
                   &task) != noErr)
        return;
    for (;;) {
        (void)WaitNextEvent(0, &ev, 60, 0); /* null events only; once a second */
        remember_programs();
        while (g_got != g_put) {
            volatile Crash *q = &g_queue[g_got & (kQueueSize - 1)];
            Crash c;
            c.task = q->task, c.taskName = q->taskName, c.kind = q->kind;
            c.pc = q->pc, c.lr = q->lr, c.dar = q->dar;
            record(&c);
            g_got = g_got + 1;
        }
        if (g_repeats && (++g_quiet >= 10 || ++g_since >= 60))
            log_repeats();
        check_watch();
    }
}

void DebuggerSwitchMain(void)
{
    Boolean nub, log;
    read_settings(&nub, &log);
    if (!nub) {
        uint32_t block[6] = {FOURCC('L', 'N', 'U', 'B'), 0, 0, 0, 0, 0}; /* bit 0 clear: nub off */
        (void)KernelDebugUtil(0, block);
    }
    if (log)
        crash_logger();
    wait_for_finder();
}
