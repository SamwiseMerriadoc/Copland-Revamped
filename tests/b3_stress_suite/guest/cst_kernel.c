/*
 * cst_kernel.c — microkernel-layer tests CST-03 .. CST-07 (Copland D11E4, Beta B3 "Piedmont").
 */
#include "cst.h"

extern int32_t g_shared_counter;
extern uint32_t g_spin_lock;
extern volatile uint32_t g_spin_plain;

#define KB 1024u
#define MB (1024u * 1024u)
#define TASK_NAME(c) CST_OSTYPE('C', 'S', 'T', (c))

static cst_task_ctx s_ctx[32];

/* Wait for the exit-notification bits in `mask`; on timeout report which tasks never signalled. */
static int wait_exits(EventGroupID g, EventMask mask, Duration timeout, const char *what) {
    EventMask got = 0;
    OSStatus err = WaitForEvents(g, timeout, mask, kEventFlagAllClear, &got);
    if (err == noErr) return 1;
    EventMask now = 0;
    (void)ReadEvents(g, &now);
    cst_log("  %s: WaitForEvents(mask=%x) -> %d, flags now %x (missing %x)", what, mask, err, now, mask & ~now);
    return 0;
}

/* ------------------------------------------------------------------ CST-03 */
static AreaID s_areas[512];
static LogicalAddress s_bases[512];

cst_result cst03_area_churn(void) {
    KernelProcessID kp = CurrentKernelProcessID();
    int ok = 1;
    uint32_t churn_err = 0, zero_bad = 0;
    OSStatus first = noErr;
    for (uint32_t i = 0; i < 200; i++) {
        LogicalAddress b = 0;
        AreaID a = kNoID;
        OSStatus err = CreateArea(kp, kNoID, 0, 64 * KB, kMemoryReadWrite, kMemoryReadWrite, 4096, kZeroFill, &b, &a);
        if (err != noErr) { if (!churn_err++) first = err; continue; }
        volatile uint32_t *w = b;
        if (w[0] != 0 || w[(64 * KB) / 4 - 1] != 0) zero_bad++;
        w[0] = i; w[(64 * KB) / 4 - 1] = ~i;
        if (w[0] != i || w[(64 * KB) / 4 - 1] != ~i) zero_bad++;
        if (DeleteArea(a) != noErr) churn_err++;
    }
    cst_log("  churn: 200 x CreateArea/DeleteArea(64 KiB, guard 4 KiB) errors=%u (first %d) zero-fill/rw faults=%u",
            churn_err, first, zero_bad);
    ok &= churn_err == 0 && zero_bad == 0;

    uint32_t n = 0;
    OSStatus stop = noErr;
    AbsoluteTime t0 = UpTime();
    while (n < 512) {
        stop = CreateArea(kp, kNoID, 0, MB, kMemoryReadWrite, kMemoryReadWrite, 4096, kZeroFill, &s_bases[n], &s_areas[n]);
        if (stop != noErr) break;
        *(volatile uint32_t *)s_bases[n] = 0xA0000000u | n;
        n++;
    }
    uint32_t mism = 0, del_err = 0;
    for (uint32_t i = 0; i < n; i++)
        if (*(volatile uint32_t *)s_bases[i] != (0xA0000000u | i)) mism++;
    for (uint32_t i = 0; i < n; i++)
        if (DeleteArea(s_areas[i]) != noErr) del_err++;
    cst_log("  exhaustion: %u x 1 MiB areas (%s, stop status %d) in %u ms; cross-talk=%u delete errors=%u",
            n, n == 512 ? "cap reached" : "kernel refused", stop, cst_elapsed_us(t0) / 1000u, mism, del_err);
    ok &= n >= 16 && mism == 0 && del_err == 0;

    LogicalAddress b = 0;
    AreaID a = kNoID;
    OSStatus err = CreateArea(kp, kNoID, 0, MB, kMemoryReadWrite, kMemoryReadWrite, 4096, kZeroFill, &b, &a);
    cst_log("  recovery: CreateArea(1 MiB) after release -> %d", err);
    ok &= err == noErr;
    if (err == noErr) ok &= DeleteArea(a) == noErr;
    return ok ? CST_PASS : CST_FAIL;
}

/* ------------------------------------------------------------------ CST-04 */
cst_result cst04_task_storm(void) {
    enum { WAVE = 16, WAVES = 4, ITER = 20000 };
    EventGroupID g;
    CST_CHECK(CreateEventGroup(&g) == noErr, "  CreateEventGroup failed");
    int ok = 1;
    int32_t expected = 0;
    g_shared_counter = 0;
    for (int wave = 0; wave < WAVES; wave++) {
        EventMask mask = 0;
        AbsoluteTime t0 = UpTime();
        for (int i = 0; i < WAVE; i++) {
            cst_task_ctx *c = &s_ctx[i];
            c->role = ROLE_ATOMIC; c->index = i; c->iterations = ITER;
            KernelNotification onExit = { g, 1u << i, 0, 0, 0, 0 };
            TaskID t = kNoID;
            OSStatus err = cst_spawn(TASK_NAME('w'), c, 0, &onExit, &t);
            if (err != noErr) { cst_log("  wave %d: CreateTask #%d -> %d", wave, i, err); ok = 0; continue; }
            mask |= 1u << i;
            expected += ITER;
        }
        CST_CHECK(mask != 0, "  wave %d: no task could be created", wave);
        int exited = wait_exits(g, mask, 30000, "task storm");
        int done = 0;
        for (int i = 0; i < WAVE; i++) done += (mask >> i & 1u) && s_ctx[i].done;
        cst_log("  wave %d: %d tasks x %d IncrementAtomic, exit notifications %s, done=%d, counter=%d/%d, %u ms",
                wave, done, ITER, exited ? "all received" : "MISSING", done, g_shared_counter, expected,
                cst_elapsed_us(t0) / 1000u);
        ok &= exited;
    }
    ok &= g_shared_counter == expected;
    (void)DeleteEventGroup(g);
    return ok ? CST_PASS : CST_FAIL;
}

/* ------------------------------------------------------------------ CST-05 */
cst_result cst05_ipc(void) {
    static uint8_t msg[1024];
    PortID port = kNoID;
    ObjectID obj = kNoID;
    EventGroupID g = kNoID;
    CST_CHECK(CreateEventGroup(&g) == noErr, "  CreateEventGroup failed");
    OSStatus err = CreatePort(0, &port);
    CST_CHECK(err == noErr, "  CreatePort -> %d", err);
    err = CreateObject(port, (void *)0xC5700005u, 0, &obj);
    CST_CHECK(err == noErr, "  CreateObject -> %d", err);
    cst_task_ctx *srv = &s_ctx[0];
    srv->role = ROLE_IPC_SERVER; srv->index = 0; srv->param = port;
    KernelNotification onExit = { g, 1u, 0, 0, 0, 0 };
    TaskID t;
    err = cst_spawn(TASK_NAME('i'), srv, 0, &onExit, &t);
    CST_CHECK(err == noErr, "  CreateTask(server) -> %d", err);

    uint32_t seed = 0xC0FFEE05u, bad = 0, errs = 0;
    OSStatus first = noErr;
    AbsoluteTime t0 = UpTime();
    for (uint32_t i = 0; i < 400; i++) {
        uint32_t len = 1 + cst_rand(&seed) % sizeof msg, sum = 0;
        for (uint32_t k = 0; k < len; k++) { msg[k] = (uint8_t)cst_rand(&seed); sum += msg[k]; }
        uint32_t reply[3] = { 0, 0, 0 };
        ByteCount rlen = sizeof reply;
        err = SendMessageSync(obj, 1u, msg, len, reply, &rlen, kSendByValue, 5000);
        if (err != noErr) { if (!errs++) first = err; continue; }
        if (rlen != sizeof reply || reply[0] != sum || reply[1] != len || reply[2] != i) {
            if (!bad++) cst_log("  msg %u: reply len=%u sum=%x/%x size=%u/%u seq=%u", i, rlen, reply[0], sum, reply[1], len, reply[2]);
        }
    }
    uint32_t ms = cst_elapsed_us(t0) / 1000u;
    ByteCount zero = 0;
    OSStatus stop = SendMessageSync(obj, 2u, 0, 0, 0, &zero, kSendByValue, 5000);
    int exited = wait_exits(g, 1u, 10000, "IPC server");
    cst_log("  400 SendMessageSync by value (1..1024 B): errors=%u (first %d) bad replies=%u, %u ms; stop=%d server served=%d exit=%s",
            errs, first, bad, ms, stop, srv->status, exited ? "ok" : "MISSING");
    int ok = errs == 0 && bad == 0 && stop == noErr && exited && srv->status == 400;

    err = DeleteObject(obj);
    ok &= err == noErr;
    ByteCount rl = 0;
    OSStatus stale = SendMessageSync(obj, 1u, msg, 4, 0, &rl, kSendByValue, 1000);
    cst_log("  DeleteObject -> %d; send to deleted object -> %d (must fail)", err, stale);
    ok &= stale != noErr;

    MessageControlBlock mcb;
    t0 = UpTime();
    OSStatus to = ReceiveMessageSync(port, kAllMessages, &mcb, msg, sizeof msg, 0, 50);
    uint32_t to_ms = cst_elapsed_us(t0) / 1000u;
    cst_log("  ReceiveMessageSync(empty port, 50 ms) -> %d after %u ms (expect %d)", to, to_ms, kernelTimeoutErr);
    ok &= to == kernelTimeoutErr && to_ms >= 30;
    ok &= DeletePort(port) == noErr;
    (void)DeleteEventGroup(g);
    return ok ? CST_PASS : CST_FAIL;
}

/* ------------------------------------------------------------------ CST-06 */
cst_result cst06_sync(void) {
    int ok = 1;
    EventGroupID g, ex;
    CST_CHECK(CreateEventGroup(&g) == noErr && CreateEventGroup(&ex) == noErr, "  CreateEventGroup failed");
    EventMask v = 0;
    (void)SetEvents(g, 0x5);
    (void)ReadEvents(g, &v);
    int ev_ok = v == 0x5;
    (void)ClearEvents(g, 0x1);
    (void)ReadEvents(g, &v);
    ev_ok &= v == 0x4;
    ev_ok &= WaitForEvents(g, 100, 0x4, kEventFlagAny, &v) == noErr;
    AbsoluteTime t0 = UpTime();
    OSStatus to = WaitForEvents(g, 100, 0x8, kEventFlagAny, &v);
    uint32_t to_ms = cst_elapsed_us(t0) / 1000u;
    ev_ok &= to == kernelTimeoutErr && to_ms >= 70 && to_ms < 2000;
    ev_ok &= WaitForEvents(g, 100, 0x4, kEventFlagAnyClear, &v) == noErr;
    (void)ReadEvents(g, &v);
    ev_ok &= v == 0;
    cst_log("  event group: set/clear/read/any/anyclear %s; timeout wait -> %d after %u ms",
            ev_ok ? "correct" : "WRONG", to, to_ms);
    ok &= ev_ok;

    /* kernel queue: 4 producer tasks x 500 entries, consumed here; per-producer order checked */
    enum { PRODUCERS = 4, PER = 500 };
    KernelQueueID q;
    OSStatus err = CreateKernelQueue(0, &q);
    CST_CHECK(err == noErr, "  CreateKernelQueue -> %d", err);
    EventMask mask = 0;
    for (int i = 0; i < PRODUCERS; i++) {
        cst_task_ctx *c = &s_ctx[i];
        c->role = ROLE_QUEUE_PRODUCER; c->index = i; c->iterations = PER; c->param = q;
        KernelNotification onExit = { ex, 1u << i, 0, 0, 0, 0 };
        TaskID t;
        if (cst_spawn(TASK_NAME('q'), c, 0, &onExit, &t) == noErr) mask |= 1u << i;
    }
    uint32_t next[PRODUCERS] = { 0, 0, 0, 0 }, got = 0, order_bad = 0, corrupt = 0;
    OSStatus qerr = noErr;
    t0 = UpTime();
    int producers = 0;
    for (int i = 0; i < PRODUCERS; i++) producers += mask >> i & 1u;
    while (got < (uint32_t)producers * PER) {
        void *p1, *p2, *p3;
        qerr = WaitOnKernelQueue(q, &p1, &p2, &p3, 5000);
        if (qerr != noErr) break;
        uint32_t idx = (uint32_t)p3, seq = (uint32_t)p1;
        if (idx >= PRODUCERS || (uint32_t)p2 != (seq ^ 0x5A5A5A5Au)) { corrupt++; continue; }
        if (seq != next[idx]) order_bad++;
        next[idx] = seq + 1;
        got++;
    }
    int qexit = wait_exits(ex, mask, 10000, "queue producers");
    int perrs = 0;
    for (int i = 0; i < PRODUCERS; i++) perrs += s_ctx[i].status;
    void *d1, *d2, *d3;
    OSStatus qto = WaitOnKernelQueue(q, &d1, &d2, &d3, 50);
    cst_log("  kernel queue: %d producers, received %u/%u in %u ms (last %d), order errors=%u corrupt=%u, notify errors=%d, empty wait -> %d",
            producers, got, (uint32_t)producers * PER, cst_elapsed_us(t0) / 1000u, qerr, order_bad, corrupt, perrs, qto);
    ok &= producers == PRODUCERS && got == PRODUCERS * PER && order_bad == 0 && corrupt == 0 && perrs == 0 &&
          qexit && qto == kernelTimeoutErr;
    ok &= DeleteKernelQueue(q) == noErr;

    /* CompareAndSwap spin lock: 4 tasks x 2000 protected non-atomic increments */
    enum { SPINNERS = 4, SPINS = 2000 };
    g_spin_lock = 0;
    g_spin_plain = 0;
    mask = 0;
    for (int i = 0; i < SPINNERS; i++) {
        cst_task_ctx *c = &s_ctx[i];
        c->role = ROLE_SPINLOCK; c->index = i; c->iterations = SPINS;
        KernelNotification onExit = { ex, 1u << i, 0, 0, 0, 0 };
        TaskID t;
        if (cst_spawn(TASK_NAME('l'), c, 0, &onExit, &t) == noErr) mask |= 1u << i;
    }
    int sexit = wait_exits(ex, mask, 60000, "spinlock tasks");
    int contended = 0;
    for (int i = 0; i < SPINNERS; i++) contended += s_ctx[i].status;
    cst_log("  CAS spinlock: counter=%u/%u (lost updates=%d), contention yields=%d, exits %s",
            g_spin_plain, SPINNERS * SPINS, (int)(SPINNERS * SPINS) - (int)g_spin_plain, contended, sexit ? "ok" : "MISSING");
    ok &= mask == 0xF && sexit && g_spin_plain == SPINNERS * SPINS && g_spin_lock == 0;
    (void)DeleteEventGroup(g);
    (void)DeleteEventGroup(ex);
    return ok ? CST_PASS : CST_FAIL;
}

/* ------------------------------------------------------------------ CST-07 */
cst_result cst07_timers_swi(void) {
    int ok = 1;
    uint32_t dmin = 0xFFFFFFFFu, dmax = 0;
    for (int i = 0; i < 10; i++) {
        AbsoluteTime t0 = UpTime();
        (void)DelayFor(20);
        uint32_t us = cst_elapsed_us(t0);
        if (us < dmin) dmin = us;
        if (us > dmax) dmax = us;
    }
    cst_log("  DelayFor(20 ms) x10: min=%u us max=%u us", dmin, dmax);
    ok &= dmin >= 15000 && dmax < 500000;

    EventGroupID g;
    CST_CHECK(CreateEventGroup(&g) == noErr, "  CreateEventGroup failed");
    TimerID tm;
    EventMask v;
    KernelNotification n0 = { g, 1u, 0, 0, 0, 0 };
    AbsoluteTime when = cst_deadline_ms(30), t0 = UpTime();
    OSStatus err = SetTimer(&when, &n0, 0, &tm);
    OSStatus w = err == noErr ? WaitForEvents(g, 2000, 1u, kEventFlagAllClear, &v) : err;
    uint32_t fired_ms = cst_elapsed_us(t0) / 1000u;
    cst_log("  SetTimer(+30 ms) -> %d; notification wait -> %d after %u ms", err, w, fired_ms);
    ok &= err == noErr && w == noErr && fired_ms >= 20 && fired_ms < 1000;

    KernelNotification n1 = { g, 2u, 0, 0, 0, 0 };
    when = cst_deadline_ms(300);
    err = SetTimer(&when, &n1, 0, &tm);
    AbsoluteTime remaining = { 0, 0 };
    OSStatus c = err == noErr ? CancelTimer(tm, &remaining) : err;
    w = WaitForEvents(g, 600, 2u, kEventFlagAllClear, &v);
    cst_log("  SetTimer(+300 ms) -> %d, CancelTimer -> %d, cancelled timer wait -> %d (expect %d)", err, c, w, kernelTimeoutErr);
    ok &= err == noErr && c == noErr && w == kernelTimeoutErr;

    EventMask all = 0;
    uint32_t serr = 0;
    t0 = UpTime();
    for (int i = 0; i < 24; i++) {
        KernelNotification ni = { g, 1u << (i + 4), 0, 0, 0, 0 };
        AbsoluteTime wi = cst_deadline_ms(10u + 10u * (uint32_t)i);
        if (SetTimer(&wi, &ni, 0, &tm) == noErr) all |= 1u << (i + 4); else serr++;
    }
    w = WaitForEvents(g, 5000, all, kEventFlagAllClear, &v);
    cst_log("  timer storm: 24 timers (10..240 ms) set errors=%u, all fired -> %d after %u ms", serr, w,
            cst_elapsed_us(t0) / 1000u);
    ok &= serr == 0 && w == noErr;

    SoftwareInterruptID swi;
    g_swi_count = 0;
    err = CreateSoftwareInterrupt(g_tv_swi_handler, CurrentTaskID(), (void *)g, 1, &swi);
    CST_CHECK(err == noErr, "  CreateSoftwareInterrupt -> %d", err);
    uint32_t rt = 0, serrs = 0;
    t0 = UpTime();
    for (uint32_t i = 0; i < 200; i++) {
        if (SendSoftwareInterrupt(swi, (void *)i) != noErr) { serrs++; continue; }
        if (WaitForEvents(g, 1000, 1u, kEventFlagAnyClear, &v) == noErr) rt++;
    }
    cst_log("  software interrupts: 200 sends, send errors=%u, handler round trips=%u, handler count=%d, %u ms",
            serrs, rt, g_swi_count, cst_elapsed_us(t0) / 1000u);
    ok &= serrs == 0 && rt == 200 && g_swi_count == 200;
    ok &= DeleteSoftwareInterrupt(swi) == noErr;
    (void)DeleteEventGroup(g);
    return ok ? CST_PASS : CST_FAIL;
}
