/*
 * cst_tasks.c — preemptive worker tasks and kernel/Mixed Mode callbacks for the CST suite.
 *
 * Worker tasks never call the Toolbox (it is not reentrant and preemptive tasks may not use it);
 * they only use microkernel services and report through their cst_task_ctx and telemetry.
 */
#include "cst.h"

int32_t g_shared_counter;            /* CST-04: IncrementAtomic target shared by all workers */
uint32_t g_spin_lock;                /* CST-06: CompareAndSwap lock word */
volatile uint32_t g_spin_plain;      /* CST-06: plain counter protected only by g_spin_lock */
volatile int32_t g_swi_count;
EventGroupID volatile g_swi_group;

static OSStatus role_atomic(cst_task_ctx *c) {
    for (uint32_t i = 0; i < c->iterations; i++) (void)IncrementAtomic(&g_shared_counter);
    c->status = (int32_t)c->iterations;
    return noErr;
}

/* Echo server: replies to each data message (type 1) with {sum of bytes, length, seq}; a stop
 * message (type 2) ends the loop. status = number of data messages served, or an error code. */
static OSStatus role_ipc_server(cst_task_ctx *c) {
    static uint8_t buf[1024];
    int32_t served = 0;
    for (;;) {
        MessageControlBlock mcb;
        memset(&mcb, 0, sizeof mcb);
        OSStatus err = ReceiveMessageSync((PortID)c->param, kAllMessages, &mcb, buf, sizeof buf, 0, 20000);
        if (err != noErr) { c->status = err; return err; }
        if (mcb.theType == 2u) { (void)ReplyToMessage(mcb.message, noErr, 0, 0); break; }
        uint32_t n = mcb.messageContentsSize > sizeof buf ? sizeof buf : mcb.messageContentsSize;
        uint32_t reply[3] = { 0, n, (uint32_t)served };
        for (uint32_t i = 0; i < n; i++) reply[0] += buf[i];
        err = ReplyToMessage(mcb.message, noErr, reply, sizeof reply);
        if (err != noErr) { c->status = err; return err; }
        served++;
    }
    c->status = served;
    return noErr;
}

static OSStatus role_queue_producer(cst_task_ctx *c) {
    int32_t errors = 0;
    for (uint32_t i = 0; i < c->iterations; i++)
        if (NotifyKernelQueue((KernelQueueID)c->param, (void *)i, (void *)(i ^ 0x5A5A5A5Au), (void *)c->index) != noErr)
            errors++;
    c->status = errors;
    return noErr;
}

/* CompareAndSwap spin lock around a deliberately non-atomic read-modify-write with a widened
 * race window; lost updates show up as g_spin_plain < workers * iterations. */
static OSStatus role_spinlock(cst_task_ctx *c) {
    int32_t contended = 0;
    for (uint32_t i = 0; i < c->iterations; i++) {
        uint32_t spins = 0;
        while (!CompareAndSwap(0, 1, &g_spin_lock)) {
            if (++spins == 64) { (void)DelayFor(1); spins = 0; contended++; }
        }
        uint32_t v = g_spin_plain;
        for (volatile int w = 0; w < 16; w++) { }
        g_spin_plain = v + 1;
        __asm__ volatile("sync" ::: "memory");
        g_spin_lock = 0;
    }
    c->status = contended;
    return noErr;
}

/* Recurse with a 1 KiB frame until the stack guard is hit. The bound (ctx->iterations frames,
 * set far beyond any stack the test requests) only exists so the recursion is not provably
 * infinite; reaching it means the stack limit was NOT enforced. */
static uint32_t hog(volatile uint32_t depth, cst_task_ctx *c) {
    volatile uint8_t frame[1024];
    if (depth >= c->iterations) return depth;
    frame[0] = (uint8_t)depth;
    frame[1023] = (uint8_t)depth;
    c->status = (int32_t)depth;
    return hog(depth + 1, c) + frame[0] + frame[1023];
}

OSStatus CST_TaskEntry(void *parameter) {
    cst_task_ctx *c = parameter;
    OSStatus err;
    switch (c->role) {
    case ROLE_ATOMIC:         err = role_atomic(c); break;
    case ROLE_IPC_SERVER:     err = role_ipc_server(c); break;
    case ROLE_QUEUE_PRODUCER: err = role_queue_producer(c); break;
    case ROLE_SPINLOCK:       err = role_spinlock(c); break;
    case ROLE_STACK_HOG:      (void)hog(0, c); err = -1; break;
    default:                  err = -1; break;
    }
    c->done = 1;
    return err;
}

OSStatus cst_spawn(TaskName name, cst_task_ctx *ctx, ByteCount stackSize,
                   const KernelNotification *onExit, TaskID *task) {
    ctx->done = 0;
    ctx->status = 0;
    return CreateTask(name, CurrentKernelProcessID(), g_tv_task_entry, ctx, 0, stackSize, onExit, 0, task);
}

/* Software interrupt handler (CST-07): runs in the context of the target task. */
void CST_SwiHandler(void *p1, void *p2) {
    (void)p2;
    (void)IncrementAtomic((int32_t *)&g_swi_count);
    (void)SetEvents((EventGroupID)(uint32_t)p1, 1u);
}

/* PowerPC routine reached from 68K code through a Mixed Mode routine descriptor (CST-14). With
 * CST_PEEK_MAGIC it instead records the exception handler installed while 68K code is running. */
volatile uint32_t g_peek_handler, g_peek_code;
int32_t CST_PPCCallback(int32_t x) {
    if (x == CST_PEEK_MAGIC) {
        ExceptionHandler h = cst_peek_handler();
        g_peek_handler = (uint32_t)h;
        g_peek_code = h ? *(volatile uint32_t *)h : 0u;
        return CST_PEEK_MAGIC;
    }
    return x * 7;
}
