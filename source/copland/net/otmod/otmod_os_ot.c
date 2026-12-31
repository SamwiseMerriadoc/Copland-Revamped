/*
 * otmod_os_ot.c -- the REAL implementation of otmod_os.h: Open Transport's kernel functions (PowerPC target only, never built on the host).
 *
 * Imports (every one is exported by the named D11E4 library, checked against the PEF export lists of the pm7500 libraries):
 *   OTKernelLib:     allocb freeb freemsg putnext qreply canputnext putq putbq getq flushq qenable qsize OTHERQ mi_bufcall mi_open_comm
 *                    mi_close_comm mi_timer_alloc mi_timer mi_timer_cancel mi_timer_free mi_timer_valid OTAllocMem OTFreeMem
 *   OTKernelUtilLib: OTGetRandomSeed OTGetClockTimeInSecs OTCreateDeferredTask OTScheduleDeferredTask OTDestroyDeferredTask
 *   Kernel:          RemainingStackSpace CurrentTaskID CurrentExecutionLevel
 *   Timing:          UpTime AddDurationToAbsolute  (port_copland_time.c, which OTKernelLib itself imports)
 *   Debugger:        dprintf (as OTModl$nettest)
 * Prototypes follow OpenTptModule.h / OpenTransport.h; qsize(), getq() etc. are SVR4 STREAMS (Mentat) with the usual signatures (HYPOTHESIS
 * for qsize's return type: int).  The pascal keyword of OTCreateDeferredTask is the C convention on PowerPC.
 */
#include <stddef.h>
#include <stdint.h>

#include "net_port.h"
#include "otmod_os.h"

extern void dprintf(unsigned int unused, const char *format, ...);

extern mblk_t *allocb(size_t size, int pri);
extern void    freeb(mblk_t *mp);
extern void    freemsg(mblk_t *mp);
extern int     putnext(queue_t *q, mblk_t *mp);
extern void    qreply(queue_t *q, mblk_t *mp);
extern int     canputnext(queue_t *q);
extern int     putq(queue_t *q, mblk_t *mp);
extern int     putbq(queue_t *q, mblk_t *mp);
extern mblk_t *getq(queue_t *q);
extern void    flushq(queue_t *q, int flag);
extern void    qenable(queue_t *q);
extern int     qsize(queue_t *q);
extern queue_t *OTHERQ(queue_t *q);
extern void    mi_bufcall(queue_t *q, size_t size, int pri);
extern int     mi_open_comm(char **head, size_t size, queue_t *q, uint32_t *devp, int flag, int sflag, void *cred);
extern int     mi_close_comm(char **head, queue_t *q);
extern mblk_t *mi_timer_alloc(queue_t *q, size_t size);
extern void    mi_timer(mblk_t *mp, unsigned long ms);
extern int     mi_timer_cancel(mblk_t *mp);
extern void    mi_timer_free(mblk_t *mp);
extern int     mi_timer_valid(mblk_t *mp);
extern void   *OTAllocMem(size_t n);
extern void    OTFreeMem(void *p);
extern uint32_t OTGetRandomSeed(void);
extern uint32_t OTGetClockTimeInSecs(void);
extern long    OTCreateDeferredTask(void (*proc)(void *), void *arg);
extern int     OTScheduleDeferredTask(long cookie);
extern long    OTDestroyDeferredTask(long cookie);
extern uint32_t RemainingStackSpace(void);
extern uint32_t CurrentTaskID(void);
extern uint32_t CurrentExecutionLevel(void);
extern long     GetTaskInformation(uint32_t task, uint32_t version, void *info);     /* Kernel (VERIFIED export; record layout as tests/mt_probe) */

mblk_t *os_allocb(size_t size, int pri) { return allocb(size, pri); }
void os_freeb(mblk_t *mp) { freeb(mp); }
void os_freemsg(mblk_t *mp) { freemsg(mp); }
void os_putnext(queue_t *q, mblk_t *mp) { (void)putnext(q, mp); }
void os_qreply(queue_t *wq, mblk_t *mp) { qreply(wq, mp); }
int os_canputnext(queue_t *q) { return canputnext(q); }
int os_putq(queue_t *q, mblk_t *mp) { return putq(q, mp); }
int os_putbq(queue_t *q, mblk_t *mp) { return putbq(q, mp); }
mblk_t *os_getq(queue_t *q) { return getq(q); }
void os_flushq(queue_t *q, int all) { flushq(q, all); }
void os_qenable(queue_t *q) { qenable(q); }
size_t os_qsize(queue_t *q) { int n = qsize(q); return n > 0 ? (size_t)n : 0u; }
queue_t *os_other(queue_t *q) { return OTHERQ(q); }
void *os_q_ptr(queue_t *q) { return q != NULL ? *(void **)(void *)((uint8_t *)q + 20) : NULL; }
void os_bufcall(queue_t *q, size_t size) { mi_bufcall(q, size, 2); }
int os_open_comm(void **head, size_t size, queue_t *rq, uint32_t *devp, int oflag, int sflag, void *cred)
{
    return mi_open_comm((char **)(void *)head, size, rq, devp, oflag, sflag, cred);
}
int os_close_comm(void **head, queue_t *rq) { return mi_close_comm((char **)(void *)head, rq); }
void *os_alloc_mem(size_t n) { return OTAllocMem(n); }
void os_free_mem(void *p) { OTFreeMem(p); }
mblk_t *os_timer_alloc(queue_t *rq, size_t size) { return mi_timer_alloc(rq, size); }
void os_timer_arm(mblk_t *tmr, unsigned ms) { mi_timer(tmr, ms < 8u ? 8u : ms); }
int os_timer_cancel(mblk_t *tmr) { return mi_timer_cancel(tmr); }
void os_timer_free(mblk_t *tmr) { mi_timer_free(tmr); }
int os_timer_valid(mblk_t *tmr) { return mi_timer_valid(tmr); }
long os_dt_create(void (*proc)(void *), void *arg) { return OTCreateDeferredTask(proc, arg); }
int os_dt_schedule(long cookie) { return OTScheduleDeferredTask(cookie); }
void os_dt_destroy(long cookie) { (void)OTDestroyDeferredTask(cookie); }

/* Debugger output exists ONLY in test builds (OTMOD_DEBUG_LINES, otmod.mk DEBUG_LINES=1, the default there).  The shipped module prints NOTHING: no address, no name, no counter. */
#ifdef OTMOD_DEBUG_LINES
void os_log(const char *line) { dprintf(0, line); }     /* the line is the format: the glue writes no '%' (checked in otmod_core.c) */
#else
void os_log(const char *line) { (void)line; }
#endif
/* ROUND 3: live loop2 printed RemainingStackSpace = -459728 (0xFFF8FC30) at wput entry: a value computed against another stack.  A plausible value
 * is passed on as it is; anything else is recomputed from the task's own bounds (GetTaskInformation: stackLimit, stackSize; same record as
 * tests/mt_probe, fields at word 8 and 9; HYPOTHESIS for which end `stackLimit` is, both are tried) with the current frame address; if that does not
 * fit either, the answer is 0 = unknown.  GetTaskInformation is called only at execution level 0 and once per task id (cached). */
static uint32_t gTI[64];                               /* over-allocated record (static: not on the 8 KB stack) */
static uint32_t gTiTask, gTiLimit, gTiSize;
static uint32_t stack_from_bounds(void)
{
    uint32_t sp = (uint32_t)(uintptr_t)__builtin_frame_address(0);
    uint32_t id = CurrentTaskID();
    if (CurrentExecutionLevel() != 0u) return 0u;
    if (id != gTiTask || gTiSize == 0u) {
        uint32_t i;
        for (i = 0; i < 64u; i++) gTI[i] = 0u;
        gTiTask = id; gTiLimit = 0u; gTiSize = 0u;
        if (GetTaskInformation(id, 1u, gTI) != 0) return 0u;
        if (gTI[9] >= 1024u && gTI[9] <= 0x1000000u && gTI[8] != 0u) { gTiLimit = gTI[8]; gTiSize = gTI[9]; }
        else return 0u;
    }
    if (sp > gTiLimit && sp - gTiLimit <= gTiSize) return sp - gTiLimit;                       /* limit = lowest address */
    if (sp < gTiLimit && gTiLimit - sp <= gTiSize) return gTiSize - (gTiLimit - sp);           /* limit = highest address */
    return 0u;
}
uint32_t os_stack_remaining(void)
{
    uint32_t r = RemainingStackSpace();
    if (r != 0u && r <= 0x100000u) return r;
    return stack_from_bounds();
}
uint32_t os_task_id(void) { return CurrentTaskID(); }
uint32_t os_exec_level(void) { return CurrentExecutionLevel(); }
uint32_t os_random_seed(void) { return OTGetRandomSeed(); }
uint32_t os_clock_secs(void) { return OTGetClockTimeInSecs(); }

/* ---- stack painting: a noinline function fills a 4096 byte local array with 0xA5 and returns; the next calls reuse that stack area, and
 * os_stack_depth() later reports how much of it was overwritten (lowest non-pattern byte).  A LOWER BOUND of the real depth: a frame
 * that does not write its deepest bytes is under-counted. */
#define PAINT_BYTES 4096u
#pragma GCC diagnostic ignored "-Wdangling-pointer"
static uint8_t *gPaintLo;
static uint32_t gPaintN;

__attribute__((noinline)) void os_stack_paint(uint32_t *window)
{
    volatile uint8_t buf[PAINT_BYTES];
    uint32_t i;
    for (i = 0; i < PAINT_BYTES; i++) buf[i] = 0xA5u;
    gPaintLo = (uint8_t *)(uintptr_t)(uint32_t)(uintptr_t)buf; /* the address survives the return on purpose */
    gPaintN = PAINT_BYTES;
    *window = PAINT_BYTES;
}

uint32_t os_stack_depth(void)
{
    uint32_t i;
    const volatile uint8_t *p = gPaintLo;
    if (p == NULL || gPaintN == 0u) return 0u;
    for (i = 0; i < gPaintN; i++)
        if (p[i] != 0xA5u) break;
    return gPaintN - i;
}

/* lwIP's assertion hook: the line, then a trap (a fault of the OT task is what the live run records; an assert means broken invariants) */
void net_port_assert(const char *message, const char *file, int line)
{
    (void)line;
#ifdef OTMOD_DEBUG_LINES
    dprintf(0, "OTMOD: ASSERT");
    dprintf(0, message != NULL ? message : "(null)");
    dprintf(0, file != NULL ? file : "(null)");
#else
    (void)message; (void)file;
#endif
    __builtin_trap();
    for (;;) {
    }
}

