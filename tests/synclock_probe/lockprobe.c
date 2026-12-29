/*
 * lockprobe.c -- LockProbe: proves the waiter leak of the Synchronization library's read/write lock with the library
 * itself (no file timing). A Startup Items program, no window; its lines go out by LLDebugStr ("[LP] ...") and into the
 * file "LOCKPROBE LOG" of the start-up folder.
 *
 * The lock is 20 bytes the caller supplies (CreateReadWriteLock(lock, options)): +0 flags, +2 critical-section waiters,
 * +4 event group, +8 writer task, +12 write nesting, +14 WRITE WAITERS, +16 READERS, +18 READ WAITERS. Every step prints them.
 *
 *   a  A holds READ; B asks WRITE and blocks (+14 = 1); B is terminated while it waits (TerminateTask: the wait of B returns
 *      -2417); A lets go; C asks READ. Shipped library: C never gets it (+14 stays 1). With the repair: C gets it.
 *   b  mirror: A holds WRITE; B asks READ and blocks (+18 = 1); B is terminated; A lets go; C asks READ. +18 leaks; harmless.
 *   c  control: as a, B is not terminated: A lets go, B gets the write, ends it, C gets the read.
 *   (a also asks a WRITER D after C.) The result lines carry the milliseconds C waited ("ms"): shipped library: STUCK;
 *   repaired library: about 1000 ms (the bounded wait of the reader, then the stale count is taken away).
 *   d  A holds READ and is terminated while it holds; then a reader C asks, then a writer D (out of scope for the repair:
 *      shows what the system does).
 *   e  A holds WRITE and is terminated while it holds; then a reader C asks, then a writer D (same).
 *   f  as a (leak), then TWO readers C and E ask at once: both must get it.
 *   g  A holds READ; a live writer B waits 5 s; a new reader C arrives; A lets go. B must get the lock, then C; nothing
 *      underflows (+14, +18 stay small); the milliseconds B and C waited are printed.
 *   h  A holds WRITE, nobody is killed; two readers C and E ask and sleep behind it (+18 = 2); A lets go. Each reader that gets
 *      the lock must pass the wake on: on the shipped library only the first gets it (the second STUCK). H = the same with three.
 *   i  the leak of a (stale +14), then a reader C asks while a short writer comes every 300 ms for 8 s: C must get the lock
 *      within about 3 s although a wake arrives every 300 ms (the heal must not be restarted by every wake).
 *   j  a lock made with option 2: A holds READ, B asks WRITE: B must wait (not return an error at once with +14 raised).
 * Judge: grep '\[LP\]'. "RESULT a C=STUCK" is the fault; "RESULT a C=ACQUIRED" is the repaired library.
 */
#include "cst.h"

typedef uint32_t RWLock[5];
extern OSStatus CreateReadWriteLock(RWLock *lock, uint32_t options);
extern OSStatus BeginReadLockedSection(RWLock *lock);
extern OSStatus BeginWriteLockedSection(RWLock *lock);
extern OSStatus EndReadLockedSection(RWLock *lock);
extern OSStatus EndWriteLockedSection(RWLock *lock);
extern OSStatus TerminateTask(TaskID task, OptionBits options, uint32_t p3, uint32_t p4);

static RWLock g_lock;
static char g_log[40960];
static int g_log_len;
static volatile uint32_t g_a, g_b, g_c, g_d, g_e, g_f;           /* 0 not started, 1 started/blocked, 2 got it (or ended) */
static volatile int32_t g_b_st, g_c_st, g_d_st, g_e_st, g_f_st;
static volatile uint32_t g_release_a;
static volatile uint32_t g_a_write;                     /* A holds WRITE */
static volatile uint32_t g_b_write;                     /* B asks WRITE */

enum { kRoleA = 1, kRoleB = 2, kRoleC = 3, kRoleD = 4, kRoleE = 5, kRoleF = 6 };
OSStatus LP_Task(void *parameter);
TaskProc volatile g_lp_task = LP_Task;

static uint8_t lp_hexdig(uint32_t v) { v &= 15u; return (uint8_t)(v < 10u ? '0' + v : 'a' + (v - 10u)); }

static char *lp_hex(char *p, uint32_t v, int digits)
{
    int i;
    for (i = digits - 1; i >= 0; i--)
        *p++ = (char)lp_hexdig(v >> (4 * i));
    return p;
}

static char *lp_dec(char *p, int32_t v)
{
    char t[12];
    int n = 0;
    uint32_t u = v < 0 ? (uint32_t)(-(int64_t)v) : (uint32_t)v;
    if (v < 0)
        *p++ = '-';
    do { t[n++] = (char)('0' + u % 10u); u /= 10u; } while (u);
    while (n)
        *p++ = t[--n];
    return p;
}

static char *lp_str(char *p, const char *s)
{
    while (*s)
        *p++ = *s++;
    return p;
}

static void lp_emit(char *line, char *end)
{
    unsigned char pas[256];
    int n = (int)(end - line), i;
    if (n > 250)
        n = 250;
    pas[0] = (unsigned char)n;
    for (i = 0; i < n; i++)
        pas[1 + i] = (unsigned char)line[i];
    LLDebugStr(pas);
    for (i = 0; i < n && g_log_len < (int)sizeof g_log - 2; i++)
        g_log[g_log_len++] = line[i];
    g_log[g_log_len++] = '\r';
}

static void lp_save(void)
{
    static const uint8_t name[] = "\x0C" "LOCKPROBE LOG";
    FSSpec spec;
    int16_t ref = 0;
    int32_t n = g_log_len;
    {
        OSErr e = FSMakeFSSpec(0, 0, name, &spec);
        if (e != noErr && e != -43)
            return;
    }
    (void)FSpCreate(&spec, CST_OSTYPE('C','S','T','X'), CST_OSTYPE('T','E','X','T'), 0);
    if (FSpOpenDF(&spec, 3, &ref) != noErr)
        return;
    (void)SetEOF(ref, 0);
    (void)FSWrite(ref, &n, g_log);
    (void)FlushVol(0, spec.vRefNum);
    (void)FSClose(ref);
}

/* "[LP] <scn> <what> status=<n> | f cs grp wid nest +14 +16 +18" */
static void lp_dump(const char *scn, const char *what, int32_t status, int show_status)
{
    char line[200], *p = line;
    const volatile uint8_t *b = (const volatile uint8_t *)&g_lock[0];
    int o;
    p = lp_str(p, "[LP] ");
    p = lp_str(p, scn);
    *p++ = ' ';
    p = lp_str(p, what);
    if (show_status) {
        p = lp_str(p, " st=");
        p = lp_dec(p, status);
    }
    p = lp_str(p, " | flags ");
    p = lp_hex(p, ((uint32_t)b[0] << 8) | b[1], 4);
    p = lp_str(p, " cs ");
    p = lp_hex(p, ((uint32_t)b[2] << 8) | b[3], 4);
    p = lp_str(p, " grp ");
    p = lp_hex(p, ((uint32_t)b[4] << 24) | ((uint32_t)b[5] << 16) | ((uint32_t)b[6] << 8) | b[7], 8);
    p = lp_str(p, " wid ");
    p = lp_hex(p, ((uint32_t)b[8] << 24) | ((uint32_t)b[9] << 16) | ((uint32_t)b[10] << 8) | b[11], 8);
    p = lp_str(p, " nest ");
    p = lp_hex(p, ((uint32_t)b[12] << 8) | b[13], 4);
    p = lp_str(p, " +14 ");
    p = lp_hex(p, ((uint32_t)b[14] << 8) | b[15], 4);
    p = lp_str(p, " +16 ");
    p = lp_hex(p, ((uint32_t)b[16] << 8) | b[17], 4);
    p = lp_str(p, " +18 ");
    p = lp_hex(p, ((uint32_t)b[18] << 8) | b[19], 4);
    (void)o;
    lp_emit(line, p);
}

static void lp_say(const char *scn, const char *what, int32_t v, int show)
{
    char line[160], *p = line;
    p = lp_str(p, "[LP] ");
    p = lp_str(p, scn);
    *p++ = ' ';
    p = lp_str(p, what);
    if (show) {
        p = lp_str(p, " ");
        p = lp_dec(p, v);
    }
    lp_emit(line, p);
}

static uint32_t lp_half(int off)
{
    const volatile uint8_t *b = (const volatile uint8_t *)&g_lock[0];
    return ((uint32_t)b[off] << 8) | b[off + 1];
}

/* up to ms milliseconds for *v == want; returns the milliseconds used, or -1 */
static int lp_wait(volatile uint32_t *v, uint32_t want, int ms)
{
    int t;
    for (t = 0; t <= ms; t += 10) {
        if (*v == want)
            return t;
        (void)DelayFor(10);
    }
    return -1;
}

static int lp_wait_half(int off, uint32_t want, int ms)
{
    int t;
    for (t = 0; t <= ms; t += 10) {
        if (lp_half(off) == want)
            return t;
        (void)DelayFor(10);
    }
    return -1;
}

OSStatus LP_Task(void *parameter)
{
    switch ((uint32_t)parameter) {
    case kRoleA:
        if (g_a_write)
            (void)BeginWriteLockedSection(&g_lock);
        else
            (void)BeginReadLockedSection(&g_lock);
        g_a = 1;
        while (!g_release_a)
            (void)DelayFor(20);
        if (g_a_write)
            (void)EndWriteLockedSection(&g_lock);
        else
            (void)EndReadLockedSection(&g_lock);
        g_a = 2;
        break;
    case kRoleB:
        g_b = 1;
        g_b_st = g_b_write ? BeginWriteLockedSection(&g_lock) : BeginReadLockedSection(&g_lock);
        if (g_b_st == 0) {
            if (g_b_write)
                (void)EndWriteLockedSection(&g_lock);
            else
                (void)EndReadLockedSection(&g_lock);
        }
        g_b = 2;
        break;
    case kRoleC:
        g_c = 1;
        g_c_st = BeginReadLockedSection(&g_lock);
        if (g_c_st == 0)
            (void)EndReadLockedSection(&g_lock);
        g_c = 2;
        break;
    case kRoleD:
        g_d = 1;
        g_d_st = BeginWriteLockedSection(&g_lock);
        if (g_d_st == 0)
            (void)EndWriteLockedSection(&g_lock);
        g_d = 2;
        break;
    case kRoleE:
        g_e = 1;
        g_e_st = BeginReadLockedSection(&g_lock);
        if (g_e_st == 0)
            (void)EndReadLockedSection(&g_lock);
        g_e = 2;
        break;
    case kRoleF:
        g_f = 1;
        g_f_st = BeginReadLockedSection(&g_lock);
        if (g_f_st == 0)
            (void)EndReadLockedSection(&g_lock);
        g_f = 2;
        break;
    default:
        break;
    }
    return 0;
}

static OSStatus lp_start(uint32_t role, TaskID *t)
{
    static const TaskName names[] = { 0, CST_OSTYPE('L','P','_','A'), CST_OSTYPE('L','P','_','B'), CST_OSTYPE('L','P','_','C'), CST_OSTYPE('L','P','_','D'), CST_OSTYPE('L','P','_','E'), CST_OSTYPE('L','P','_','F') };
    return CreateTask(names[role], CurrentKernelProcessID(), g_lp_task, (void *)role, 0, 0, 0, 0, t);
}

/* scn: 'a' write waiter terminated, 'b' read waiter terminated (A holds write), 'c' control (nobody terminated),
 * 'd' as a, then a writer asks. */
static void lp_scenario(char scn, int terminate_b, int a_write, int b_write, int then_writer, int two_readers)
{
    char name[2] = { scn, 0 };
    TaskID ta = 0, tb = 0, tc = 0, td = 0;
    OSStatus err;
    TaskID te = 0;
    int ms, got_c, ms_c = -1, ms_e = -1;

    g_a = g_b = g_c = g_d = g_e = 0;
    g_b_st = g_c_st = g_d_st = g_e_st = 0x7FFFFFFF; /* never written = the task never came back from the wait */
    g_release_a = 0;
    g_a_write = (uint32_t)a_write;
    g_b_write = (uint32_t)b_write;
    {
        uint32_t i;
        for (i = 0; i < 5; i++)
            g_lock[i] = 0xA5A5A5A5u;
    }
    err = CreateReadWriteLock(&g_lock, 0);
    lp_dump(name, "created", err, 1);
    err = lp_start(kRoleA, &ta);
    lp_say(name, a_write ? "A (holds WRITE) CreateTask" : "A (holds READ) CreateTask", err, 1);
    ms = lp_wait(&g_a, 1, 3000);
    lp_dump(name, ms < 0 ? "A did NOT get the lock" : "A holds", 0, 0);
    err = lp_start(kRoleB, &tb);
    lp_say(name, b_write ? "B (asks WRITE) CreateTask" : "B (asks READ) CreateTask", err, 1);
    ms = lp_wait_half(b_write ? 14 : 18, 1, 3000);
    lp_dump(name, ms < 0 ? "B did not show as a waiter" : "B waits", 0, 0);
    if (terminate_b) {
        err = TerminateTask(tb, 0, 0, 0);
        lp_say(name, "TerminateTask(B)", err, 1);
        ms = lp_wait(&g_b, 2, 1500);
        lp_say(name, ms < 0 ? "B NEVER CAME BACK from the wait (killed inside it: no library code of B runs again)"
                            : "B CAME BACK from the wait after ms", ms, 1);
        lp_say(name, "B wait result (2147483647 = none)", g_b_st, 1);
        lp_dump(name, "after the termination of B", 0, 0);
    }
    g_release_a = 1;
    ms = lp_wait(&g_a, 2, 3000);
    lp_say(name, ms < 0 ? "A did not let go" : "A let go after ms", ms, 1);
    if (!terminate_b) {
        ms = lp_wait(&g_b, 2, 3000);
        lp_say(name, ms < 0 ? "B did not get the lock (control)" : "B got the lock and ended after ms", ms, 1);
        lp_say(name, "B result", g_b_st, 1);
    }
    lp_dump(name, "after A let go", 0, 0);
    err = lp_start(kRoleC, &tc);
    lp_say(name, "C (asks READ) CreateTask", err, 1);
    if (two_readers) {
        err = lp_start(kRoleE, &te);
        lp_say(name, "E (asks READ) CreateTask", err, 1);
    }
    ms = lp_wait(&g_c, 2, 3000);
    ms_c = ms;
    got_c = ms >= 0;
    lp_dump(name, got_c ? "C got it" : "C STILL WAITING after 3 s", g_c_st, got_c);
    lp_say(name, got_c ? "RESULT C=ACQUIRED, ms C waited" : "RESULT C=STUCK, ms C waited (-1 = never)", ms_c, 1);
    if (two_readers) {
        ms_e = lp_wait(&g_e, 2, 3000);
        lp_dump(name, ms_e >= 0 ? "E got it" : "E STILL WAITING after 3 s", g_e_st, ms_e >= 0);
        lp_say(name, ms_e >= 0 ? "RESULT E=ACQUIRED, ms more E waited" : "RESULT E=STUCK, ms more E waited (-1 = never)", ms_e, 1);
        if (ms_e < 0)
            (void)TerminateTask(te, 0, 0, 0);
    }
    if (then_writer) {
        err = lp_start(kRoleD, &td);
        lp_say(name, "D (asks WRITE) CreateTask", err, 1);
        ms = lp_wait(&g_d, 2, 3000);
        lp_dump(name, ms >= 0 ? "D got it" : "D STILL WAITING after 3 s", g_d_st, ms >= 0);
        lp_say(name, ms >= 0 ? "RESULT D=ACQUIRED" : "RESULT D=STUCK", g_d_st, 1);
        if (ms < 0)
            (void)TerminateTask(td, 0, 0, 0);
    }
    if (!got_c) {
        err = TerminateTask(tc, 0, 0, 0);
        lp_say(name, "TerminateTask(C) clean-up", err, 1);
        (void)DelayFor(200);
        lp_dump(name, "after C clean-up", 0, 0);
    }
    lp_save();
}


/* d / e: the holder is terminated while it holds. A holds (read or write) and is killed; then C (read) and D (write) ask. */
static void lp_holder_killed(char scn, int a_write)
{
    char name[2] = { scn, 0 };
    TaskID ta = 0, tc = 0, td = 0;
    OSStatus err;
    int ms;

    g_a = g_c = g_d = 0;
    g_c_st = g_d_st = 0x7FFFFFFF;
    g_release_a = 0;
    g_a_write = (uint32_t)a_write;
    err = CreateReadWriteLock(&g_lock, 0);
    lp_dump(name, "created", err, 1);
    err = lp_start(kRoleA, &ta);
    lp_say(name, a_write ? "A (holds WRITE) CreateTask" : "A (holds READ) CreateTask", err, 1);
    ms = lp_wait(&g_a, 1, 3000);
    lp_dump(name, ms < 0 ? "A did NOT get the lock" : "A holds", 0, 0);
    err = TerminateTask(ta, 0, 0, 0);
    lp_say(name, "TerminateTask(A) while it holds", err, 1);
    (void)DelayFor(300);
    lp_dump(name, "after the termination of A", 0, 0);
    err = lp_start(kRoleC, &tc);
    ms = lp_wait(&g_c, 2, 3000);
    lp_dump(name, ms >= 0 ? "C (READ) got it" : "C (READ) STILL WAITING after 3 s", g_c_st, ms >= 0);
    lp_say(name, ms >= 0 ? "RESULT C=ACQUIRED, ms C waited" : "RESULT C=STUCK, ms C waited (-1 = never)", ms, 1);
    if (ms < 0)
        (void)TerminateTask(tc, 0, 0, 0);
    err = lp_start(kRoleD, &td);
    ms = lp_wait(&g_d, 2, 3000);
    lp_dump(name, ms >= 0 ? "D (WRITE) got it" : "D (WRITE) STILL WAITING after 3 s", g_d_st, ms >= 0);
    lp_say(name, ms >= 0 ? "RESULT D=ACQUIRED, ms D waited" : "RESULT D=STUCK, ms D waited (-1 = never)", ms, 1);
    if (ms < 0)
        (void)TerminateTask(td, 0, 0, 0);
    (void)err;
    lp_save();
}

/* g: a live writer waits 5 s behind a long reader; a new reader arrives; the reader lets go. */
static void lp_live_writer(void)
{
    static const char name[2] = { 'g', 0 };
    TaskID ta = 0, tb = 0, tc = 0;
    OSStatus err;
    int ms, ms_b, ms_c, i;
    uint32_t worst14 = 0, worst18 = 0;

    g_a = g_b = g_c = 0;
    g_b_st = g_c_st = 0x7FFFFFFF;
    g_release_a = 0;
    g_a_write = 0;
    g_b_write = 1;
    err = CreateReadWriteLock(&g_lock, 0);
    lp_dump(name, "created", err, 1);
    err = lp_start(kRoleA, &ta);
    ms = lp_wait(&g_a, 1, 3000);
    lp_dump(name, ms < 0 ? "A did NOT get the lock" : "A (reader) holds", 0, 0);
    err = lp_start(kRoleB, &tb);
    ms = lp_wait_half(14, 1, 3000);
    lp_dump(name, ms < 0 ? "B (live writer) did not show as a waiter" : "B (live writer) waits", 0, 0);
    for (i = 0; i < 50; i++) {                       /* 5 s: B's waits end by time-out and it counts itself in again */
        (void)DelayFor(100);
        if (lp_half(14) > worst14) worst14 = lp_half(14);
        if (lp_half(18) > worst18) worst18 = lp_half(18);
    }
    lp_dump(name, "after 5 s, B still waits", 0, 0);
    err = lp_start(kRoleC, &tc);
    lp_say(name, "C (new reader) CreateTask", err, 1);
    for (i = 0; i < 15; i++) {                       /* 1.5 s more */
        (void)DelayFor(100);
        if (lp_half(14) > worst14) worst14 = lp_half(14);
        if (lp_half(18) > worst18) worst18 = lp_half(18);
    }
    lp_dump(name, "1.5 s after C arrived (C must not have the lock before B)", g_c_st, 0);
    lp_say(name, g_c == 2 ? "C GOT THE LOCK BEFORE THE WRITER (writer priority lost)" : "C waits (writer priority kept)", 0, 0);
    g_release_a = 1;
    ms_b = lp_wait(&g_b, 2, 4000);
    ms_c = lp_wait(&g_c, 2, 4000);
    lp_dump(name, "after A let go", 0, 0);
    lp_say(name, ms_b >= 0 && g_b_st == 0 ? "RESULT B=ACQUIRED, ms after A let go" : "RESULT B=STUCK, ms (-1 = never)", ms_b, 1);
    lp_say(name, ms_c >= 0 && g_c_st == 0 ? "RESULT C=ACQUIRED, ms" : "RESULT C=STUCK, ms (-1 = never)", ms_c, 1);
    lp_say(name, "largest +14 seen (must be 1)", (int32_t)worst14, 1);
    lp_say(name, "largest +18 seen (must be 1)", (int32_t)worst18, 1);
    lp_say(name, lp_half(14) == 0 && lp_half(18) == 0 && lp_half(16) == 0 && lp_half(12) == 0
                     ? "RESULT counts all 0 at the end" : "RESULT counts NOT 0 at the end", 0, 0);
    lp_dump(name, "end", 0, 0);
    if (ms_b < 0) (void)TerminateTask(tb, 0, 0, 0);
    if (ms_c < 0) (void)TerminateTask(tc, 0, 0, 0);
    lp_save();
}

/* h / H: A holds WRITE (nobody is killed); n readers ask and sleep; A lets go; every reader must get the lock. */
static void lp_readers_behind_writer(char scn, int n)
{
    char name[2] = { scn, 0 };
    TaskID ta = 0, tr[3] = { 0, 0, 0 };
    volatile uint32_t *flag[3];
    OSStatus err;
    int ms, k, t, done_ms[3] = { -1, -1, -1 };

    flag[0] = &g_c; flag[1] = &g_e; flag[2] = &g_f;
    g_a = g_c = g_e = g_f = 0;
    g_c_st = g_e_st = g_f_st = 0x7FFFFFFF;
    g_release_a = 0;
    g_a_write = 1;
    err = CreateReadWriteLock(&g_lock, 0);
    lp_dump(name, "created", err, 1);
    err = lp_start(kRoleA, &ta);
    ms = lp_wait(&g_a, 1, 3000);
    lp_dump(name, ms < 0 ? "A did NOT get the lock" : "A (writer) holds", 0, 0);
    for (k = 0; k < n; k++)
        err = lp_start(k == 0 ? kRoleC : k == 1 ? kRoleE : kRoleF, &tr[k]);
    ms = lp_wait_half(18, (uint32_t)n, 3000);
    lp_dump(name, ms < 0 ? "the readers did not all show as waiters" : "all readers wait behind the writer", 0, 0);
    g_release_a = 1;
    for (t = 0; t < 4000; t += 10) {
        for (k = 0; k < n; k++)
            if (done_ms[k] < 0 && *flag[k] == 2)
                done_ms[k] = t;
        if ((n < 1 || done_ms[0] >= 0) && (n < 2 || done_ms[1] >= 0) && (n < 3 || done_ms[2] >= 0))
            break;
        (void)DelayFor(10);
    }
    lp_dump(name, "after A let go", 0, 0);
    for (k = 0; k < n; k++) {
        lp_say(name, done_ms[k] >= 0 ? "RESULT reader ACQUIRED, ms after A let go" : "RESULT reader STUCK (-1 = never), ms", done_ms[k], 1);
        if (done_ms[k] < 0)
            (void)TerminateTask(tr[k], 0, 0, 0);
    }
    (void)err;
    lp_save();
}

/* i: stale +14 (the leak of a), then a reader C asks while a short writer comes every 300 ms. */
static void lp_stale_under_writers(void)
{
    static const char name[2] = { 'i', 0 };
    TaskID ta = 0, tb = 0, tc = 0, td = 0;
    OSStatus err;
    int ms, t, got = -1, nw = 0;

    g_a = g_b = g_c = g_d = 0;
    g_b_st = g_c_st = g_d_st = 0x7FFFFFFF;
    g_release_a = 0;
    g_a_write = 0;
    g_b_write = 1;
    err = CreateReadWriteLock(&g_lock, 0);
    err = lp_start(kRoleA, &ta);
    ms = lp_wait(&g_a, 1, 3000);
    err = lp_start(kRoleB, &tb);
    ms = lp_wait_half(14, 1, 3000);
    lp_dump(name, ms < 0 ? "B did not show as a waiter" : "B waits", 0, 0);
    (void)TerminateTask(tb, 0, 0, 0);
    (void)DelayFor(300);
    g_release_a = 1;
    ms = lp_wait(&g_a, 2, 3000);
    lp_dump(name, "stale +14 now (A let go)", 0, 0);
    err = lp_start(kRoleC, &tc);
    lp_say(name, "C (reader) CreateTask; a writer every 300 ms follows", err, 1);
    for (t = 0; t < 8000 && got < 0; t += 300) {
        g_d = 0;
        g_d_st = 0x7FFFFFFF;
        err = lp_start(kRoleD, &td);
        nw++;
        (void)lp_wait(&g_d, 2, 250);
        (void)DelayFor(50);
        if (g_c == 2)
            got = t;
    }
    lp_dump(name, got >= 0 ? "C got it" : "C STILL WAITING after 8 s", g_c_st, got >= 0);
    lp_say(name, got >= 0 ? "RESULT C=ACQUIRED, ms about" : "RESULT C=STUCK, ms (-1 = never)", got, 1);
    lp_say(name, "writers that ran", nw, 1);
    if (got < 0)
        (void)TerminateTask(tc, 0, 0, 0);
    lp_save();
}

/* j: a lock made with option 2 (priority of the holder is raised): A holds READ, B asks WRITE: B must wait. */
static void lp_option2(void)
{
    static const char name[2] = { 'j', 0 };
    TaskID ta = 0, tb = 0;
    OSStatus err;
    int ms;

    g_a = g_b = 0;
    g_b_st = 0x7FFFFFFF;
    g_release_a = 0;
    g_a_write = 0;
    g_b_write = 1;
    err = CreateReadWriteLock(&g_lock, 2);
    lp_dump(name, "created with option 2", err, 1);
    err = lp_start(kRoleA, &ta);
    ms = lp_wait(&g_a, 1, 3000);
    lp_dump(name, ms < 0 ? "A did NOT get the lock" : "A (reader) holds", 0, 0);
    err = lp_start(kRoleB, &tb);
    ms = lp_wait(&g_b, 2, 1500);
    lp_say(name, ms >= 0 ? "B RETURNED at once from BeginWrite, status" : "B waits (as it must), status (2147483647 = still inside)", g_b_st, 1);
    lp_dump(name, "after 1.5 s", 0, 0);
    lp_say(name, ms >= 0 ? "RESULT B=RETURNED-EARLY" : "RESULT B=WAITS", g_b_st, 1);
    g_release_a = 1;
    ms = lp_wait(&g_b, 2, 4000);
    lp_say(name, ms >= 0 ? "RESULT B=ACQUIRED after A let go, ms" : "RESULT B=STUCK after A let go, ms (-1 = never)", ms, 1);
    lp_dump(name, "end", 0, 0);
    if (ms < 0)
        (void)TerminateTask(tb, 0, 0, 0);
    (void)err;
    lp_save();
}

void LockProbeMain(void)
{
    EventRecord ev;
    (void)DelayFor(8000); /* the system settles; the nub is up */
    lp_say("-", "LockProbe start", 0, 0);
    lp_scenario('c', 0, 0, 1, 0, 0); /* control: write waiter, not terminated */
    lp_readers_behind_writer('h', 2);   /* the decisive one: nobody killed */
    lp_readers_behind_writer('H', 3);
    lp_scenario('a', 1, 0, 1, 1, 0); /* write waiter terminated; then a reader; then a writer */
    lp_scenario('b', 1, 1, 0, 0, 0); /* A holds write, read waiter terminated, then a reader */
    lp_scenario('f', 1, 0, 1, 0, 1); /* the leak, then two readers at once */
    lp_live_writer();               /* g */
    lp_stale_under_writers();       /* i */
    lp_option2();                   /* j */
    lp_holder_killed('d', 0);       /* reader killed while it holds */
    lp_holder_killed('e', 1);       /* writer killed while it holds */
    lp_say("-", "LockProbe DONE", 0, 0);
    lp_save();
    for (;;)
        (void)WaitNextEvent(0, &ev, 30, 0);
}
