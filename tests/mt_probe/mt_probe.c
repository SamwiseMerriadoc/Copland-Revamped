/*
 * mt_probe.c — multitasking probe for Copland D11E4 (research, 2026-12-07).
 *
 * Runs inside the CST in-guest runtime (tests/b3_stress_suite/guest/cst_runtime.c supplies
 * CST_Main, telemetry and the results file); this file replaces cst_suite.c with the MT tests.
 * It measures, from a cooperative PowerPC application, how D11E4 schedules work:
 *
 *   MT-01  census of every kernel process and task (name, address space, options, priority,
 *          scheduler state, CPU time)                                     [IM8 ch.2, Kernel.h]
 *   MT-02  three preemptive workers at the same symbolic priority (kTaskAppPriority): are they
 *          time-sliced, and how long is a slice?
 *   MT-03  two workers at kTaskServerPriority: time-sliced or run-to-block?
 *   MT-04  the application spins without yielding while workers at Background, AppNonUI and App
 *          priority run: which of them get CPU?
 *   MT-05  which tasks get CPU while the application spins without yielding, and which while it
 *          calls WaitNextEvent (the cooperative hand-off)
 *
 * Workers only use microkernel and Driver Services calls (no Toolbox). Every worker measures its
 * own CPU share by watching UpTime: a jump of more than MT_GAP_US between two iterations means the
 * task was not running in between.
 */
#include "../b3_stress_suite/guest/cst.h"

/* ---------------------------------------------------------------- kernel census API [Kernel.h] */
typedef uint32_t PBVersionT;
typedef OSType SchedulerState;
typedef struct {
    TaskName        name;
    KernelProcessID owningKernelProcess;
    TaskOptions     options;
    uint32_t        priority;
    SchedulerState  taskState;
    SchedulerState  swiState;
    uint8_t         isTerminating;
    uint8_t         reserved2[3];
    ItemCount       softwareInterrupts;
    LogicalAddress  stackLimit;
    ByteCount       stackSize;
    AbsoluteTime    creationTime;
    AbsoluteTime    cpuTime;
    void           *reserved;
    uint32_t        pad[8];          /* over-allocated in case D11E4's record is longer */
} TaskInformation;
typedef struct {
    OSType          name;
    AddressSpaceID  addressSpace;
    OptionBits      options;
    uint32_t        pad[8];
} KernelProcessInformation;
extern OSStatus GetKernelProcessesInSystem(ItemCount requested, ItemCount *total, KernelProcessID *ids);
extern OSStatus GetKernelProcessInformation(KernelProcessID kp, PBVersionT version, KernelProcessInformation *info);
extern OSStatus GetTasksInKernelProcess(KernelProcessID kp, ItemCount requested, ItemCount *total, TaskID *ids);
extern OSStatus GetTaskInformation(TaskID task, PBVersionT version, TaskInformation *info);

enum { kTaskBackgroundPriority = 0x2001, kTaskAppCPUBoundPriority = 0x2002, kTaskAppNonUIPriority = 0x2003,
       kTaskAppPriority = 0x2004, kTaskServerPriority = 0x2007 };

#define MT_GAP_US 1000u

/* ---------------------------------------------------------------- time */
static uint32_t g_units_per_us = 1;
static AbsoluteTime g_t0;

static void mt_time_init(void) {
    AbsoluteTime s = DurationToAbsolute(1000);           /* one second in AbsoluteTime units */
    g_units_per_us = s.hi ? 0xFFFFFFFFu : s.lo / 1000000u;
    if (!g_units_per_us) g_units_per_us = 1;
    g_t0 = UpTime();
}

/* 64/32 division by shift-subtract (no libgcc); saturates at 2^32-1 microseconds. */
static uint32_t abs_to_us(uint32_t hi, uint32_t lo) {
    uint32_t q = 0, r = 0;
    for (int i = 63; i >= 0; i--) {
        uint32_t carry = r >> 31;
        r = (r << 1) | ((i >= 32 ? hi >> (i - 32) : lo >> i) & 1u);
        if (carry || r >= g_units_per_us) {
            r -= g_units_per_us;
            if (i >= 32) return 0xFFFFFFFFu;
            q |= 1u << i;
        }
    }
    return q;
}

static uint32_t now_us(void) {
    AbsoluteTime n = UpTime();
    uint32_t lo = n.lo - g_t0.lo, hi = n.hi - g_t0.hi - (n.lo < g_t0.lo ? 1u : 0u);
    return abs_to_us(hi, lo);
}

static uint32_t pct(uint32_t part, uint32_t whole) {   /* no 64-bit division */
    if (whole < 100u) return whole ? (part * 100u) / whole : 0u;
    return part / (whole / 100u);
}

static void fourcc(uint32_t v, char out[5]) {
    for (int i = 0; i < 4; i++) {
        char c = (char)(v >> (24 - 8 * i));
        out[i] = (c >= 32 && c < 127) ? c : '.';
    }
    out[4] = 0;
}

/* ---------------------------------------------------------------- worker tasks */
typedef struct {
    int index;
    uint32_t until_us;              /* stop at this time (since g_t0) */
    volatile uint32_t done;
    uint32_t start_us, end_us;      /* first / last iteration */
    uint32_t iterations;
    uint32_t gaps, gap_us, gap_max_us;
    uint32_t slices, slice_max_us;
} mt_ctx;

/* Spin until until_us, recording every interval during which this task did not run. */
static void mt_spin(mt_ctx *c) {
    uint32_t t = now_us(), last = t, slice_start = t;
    c->start_us = t;
    c->iterations = c->gaps = c->gap_us = c->gap_max_us = c->slices = c->slice_max_us = 0;
    while (t < c->until_us) {
        t = now_us();
        uint32_t d = t - last;
        if (d > MT_GAP_US) {
            c->gaps++;
            c->gap_us += d;
            if (d > c->gap_max_us) c->gap_max_us = d;
            uint32_t s = last - slice_start;
            c->slices++;
            if (s > c->slice_max_us) c->slice_max_us = s;
            slice_start = t;
        }
        last = t;
        c->iterations++;
    }
    uint32_t s = last - slice_start;
    c->slices++;
    if (s > c->slice_max_us) c->slice_max_us = s;
    c->end_us = last;
}

OSStatus MT_TaskEntry(void *parameter) {
    mt_ctx *c = parameter;
    mt_spin(c);
    c->done = 1;
    return noErr;
}
TaskProc volatile g_tv_mt_entry = MT_TaskEntry;

static OSStatus mt_start(mt_ctx *c, int index, TaskOptions prio, uint32_t until_us, TaskID *task) {
    memset(c, 0, sizeof *c);
    c->index = index;
    c->until_us = until_us;
    return CreateTask(CST_OSTYPE('m', 't', 'w', '0' + index), CurrentKernelProcessID(), g_tv_mt_entry, c,
                      0, 0, 0, prio, task);
}

static void mt_wait_done(mt_ctx *c, int n, uint32_t limit_us) {
    for (;;) {
        int all = 1;
        for (int i = 0; i < n; i++) if (!c[i].done) all = 0;
        if (all || now_us() > limit_us) return;
        (void)DelayFor(5);
    }
}

static void mt_report(const char *tag, const mt_ctx *c, TaskID task) {
    TaskInformation ti;
    memset(&ti, 0, sizeof ti);
    OSStatus e = GetTaskInformation(task, 1, &ti);
    uint32_t span = c->end_us - c->start_us, active = span > c->gap_us ? span - c->gap_us : 0;
    cst_log("%s w%d prio=%d(e=%d) start=%u end=%u span=%u active=%u share=%u%% gaps=%u gap_max=%u slices=%u slice_max=%u iters=%u",
            tag, c->index, ti.priority, e, c->start_us, c->end_us, span, active,
            pct(active, span), c->gaps, c->gap_max_us, c->slices,
            c->slice_max_us, c->iterations);
}

/* ---------------------------------------------------------------- census */
#define MT_MAXKP 64
#define MT_MAXT 64
typedef struct { TaskID id; uint32_t cpu_us; OSType kpname, tname; uint32_t prio; } mt_snap_t;
static mt_snap_t g_snap[2][256];
static int g_snap_n[2];

static int census(int print, int slot) {
    KernelProcessID kps[MT_MAXKP];
    ItemCount nkp = 0;
    OSStatus e = GetKernelProcessesInSystem(MT_MAXKP, &nkp, kps);
    if (e != noErr) { cst_log("GetKernelProcessesInSystem %d", e); return 0; }
    if (nkp > MT_MAXKP) nkp = MT_MAXKP;
    int n = 0;
    TaskID self = CurrentTaskID();
    for (ItemCount k = 0; k < nkp; k++) {
        KernelProcessInformation kpi;
        memset(&kpi, 0, sizeof kpi);
        OSStatus ek = GetKernelProcessInformation(kps[k], 1, &kpi);
        char kn[5];
        fourcc(kpi.name, kn);
        TaskID ts[MT_MAXT];
        ItemCount nt = 0;
        OSStatus et = GetTasksInKernelProcess(kps[k], MT_MAXT, &nt, ts);
        if (print) cst_log("KP %x '%s' space=%x options=%x tasks=%u (e=%d,%d)", kps[k], kn, kpi.addressSpace,
                           kpi.options, nt, ek, et);
        if (et != noErr) continue;
        if (nt > MT_MAXT) nt = MT_MAXT;
        for (ItemCount t = 0; t < nt; t++) {
            TaskInformation ti;
            memset(&ti, 0, sizeof ti);
            OSStatus ei = GetTaskInformation(ts[t], 1, &ti);
            uint32_t cpu = abs_to_us(ti.cpuTime.hi, ti.cpuTime.lo);
            if (slot >= 0 && n < 256) {
                g_snap[slot][n].id = ts[t];
                g_snap[slot][n].cpu_us = cpu;
                g_snap[slot][n].kpname = kpi.name;
                g_snap[slot][n].tname = ti.name;
                g_snap[slot][n].prio = ti.priority;
            }
            n++;
            if (print) {
                char tn[5], st[5], sw[5];
                fourcc(ti.name, tn);
                fourcc(ti.taskState, st);
                fourcc(ti.swiState, sw);
                cst_log("  T %x '%s' kp='%s' options=%x prio=%u state='%s' swi='%s' stack=%u cpu_ms=%u%s (e=%d)",
                        ts[t], tn, kn, ti.options, ti.priority, st, sw, ti.stackSize, cpu / 1000u,
                        ts[t] == self ? " SELF" : "", ei);
            }
        }
    }
    if (slot >= 0) g_snap_n[slot] = n > 256 ? 256 : n;
    return n;
}

static void census_delta(const char *tag, uint32_t window_us) {
    uint32_t total = 0;
    for (int i = 0; i < g_snap_n[1]; i++) {
        for (int j = 0; j < g_snap_n[0]; j++) {
            if (g_snap[0][j].id != g_snap[1][i].id) continue;
            uint32_t d = g_snap[1][i].cpu_us - g_snap[0][j].cpu_us;
            total += d;
            if (d >= 1000u) {
                char kn[5], tn[5];
                fourcc(g_snap[1][i].kpname, kn);
                fourcc(g_snap[1][i].tname, tn);
                cst_log("%s cpu %x '%s'/'%s' prio=%u +%u us (%u%%)", tag, g_snap[1][i].id, kn, tn,
                        g_snap[1][i].prio, d, pct(d, window_us));
            }
        }
    }
    cst_log("%s window=%u us, CPU accounted to listed tasks=%u us", tag, window_us, total);
}

/* ---------------------------------------------------------------- tests */
static cst_result mt01_census(void) {
    mt_time_init();
    int n = census(1, -1);
    cst_log("MT-01 tasks=%d units_per_us=%u self=%x kp=%x space=%x", n, g_units_per_us, CurrentTaskID(),
            CurrentKernelProcessID(), CurrentAddressSpaceID());
    return n > 0 ? CST_PASS : CST_FAIL;
}

static mt_ctx g_w[4];
static TaskID g_wt[4];

static cst_result mt02_equal_priority(void) {
    uint32_t until = now_us() + 600000u;
    for (int i = 0; i < 3; i++) {
        OSStatus e = mt_start(&g_w[i], i, kTaskAppPriority, until, &g_wt[i]);
        CST_CHECK(e == noErr, "MT-02 CreateTask %d", e);
    }
    mt_wait_done(g_w, 3, until + 3000000u);
    for (int i = 0; i < 3; i++) mt_report("MT-02", &g_w[i], g_wt[i]);
    return CST_PASS;
}

static cst_result mt03_server_priority(void) {
    uint32_t until = now_us() + 300000u;
    for (int i = 0; i < 2; i++) {
        OSStatus e = mt_start(&g_w[i], i, kTaskServerPriority, until, &g_wt[i]);
        CST_CHECK(e == noErr, "MT-03 CreateTask %d", e);
    }
    mt_wait_done(g_w, 2, until + 3000000u);
    for (int i = 0; i < 2; i++) mt_report("MT-03", &g_w[i], g_wt[i]);
    return CST_PASS;
}

static cst_result mt04_app_spins(void) {
    static const TaskOptions prio[3] = { kTaskBackgroundPriority, kTaskAppNonUIPriority, kTaskAppPriority };
    uint32_t until = now_us() + 600000u;
    for (int i = 0; i < 3; i++) {
        OSStatus e = mt_start(&g_w[i], i, prio[i], until, &g_wt[i]);
        CST_CHECK(e == noErr, "MT-04 CreateTask %d", e);
    }
    mt_ctx me;                          /* the application's own task spins over the same window */
    memset(&me, 0, sizeof me);
    me.index = 9;
    me.until_us = until;
    mt_spin(&me);
    mt_report("MT-04 app", &me, CurrentTaskID());
    mt_wait_done(g_w, 3, until + 5000000u);
    for (int i = 0; i < 3; i++) mt_report("MT-04", &g_w[i], g_wt[i]);
    return CST_PASS;
}

static cst_result mt05_cooperative(void) {
    /* (a) spin 1.5 s without yielding */
    census(0, 0);
    uint32_t t0 = now_us();
    mt_ctx me;
    memset(&me, 0, sizeof me);
    me.until_us = t0 + 1500000u;
    mt_spin(&me);
    uint32_t w = now_us() - t0;
    census(0, 1);
    mt_report("MT-05 spin app", &me, CurrentTaskID());
    census_delta("MT-05 spin", w);
    /* (b) 1.5 s of WaitNextEvent(null events only, sleep 0) */
    census(0, 0);
    t0 = now_us();
    uint32_t calls = 0, max_us = 0;
    EventRecord ev;
    while (now_us() - t0 < 1500000u) {
        uint32_t a = now_us();
        (void)WaitNextEvent(0, &ev, 0, 0);
        uint32_t d = now_us() - a;
        if (d > max_us) max_us = d;
        calls++;
    }
    w = now_us() - t0;
    census(0, 1);
    cst_log("MT-05 wne calls=%u avg_us=%u max_us=%u", calls, calls ? w / calls : 0u, max_us);
    census_delta("MT-05 wne", w);
    return CST_PASS;
}

const cst_test g_cst_tests[] = {
    { "MTP-01", "Census of kernel processes and tasks" },
    { "MTP-02", "Three preemptive workers at kTaskAppPriority (time slicing)" },
    { "MTP-03", "Two preemptive workers at kTaskServerPriority" },
    { "MTP-04", "Cooperative application spins; Background/AppNonUI/App workers" },
    { "MTP-05", "CPU by task while the application spins vs calls WaitNextEvent" },
};
const int g_cst_test_count = (int)(sizeof g_cst_tests / sizeof g_cst_tests[0]);

cst_result cst_run_test(int index) {
    switch (index) {
    case 0: return mt01_census();
    case 1: return mt02_equal_priority();
    case 2: return mt03_server_priority();
    case 3: return mt04_app_spins();
    case 4: return mt05_cooperative();
    default: return CST_SKIP;
    }
}
