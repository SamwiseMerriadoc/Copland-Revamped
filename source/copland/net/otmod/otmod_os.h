/*
 * otmod_os.h -- the thin Open Transport layer under the module glue (otmod_core.c).
 *
 * Two implementations: otmod_os_ot.c (REAL: compiled for the PEF, calls the OT kernel imports) and tests/net/otmod/os_mock.c
 * (HOST: queues, a scheduler, timers, a fake clock).  The glue never calls an OT function directly.
 *
 * The STREAMS structures are the layouts measured in D11E4 (OTKernelLib, Apple's OTModl$log, MODULE_CONTRACT.md):
 *   mblk_t: b_next 0, b_prev 4, b_cont 8, b_rptr 12, b_wptr 16, b_datap 20      datab: db_frtnp 0, db_base 4, db_lim 8, db_ref 12, db_type 13
 *   queue_t: opaque except q_ptr at +20 (set by mi_open_comm)
 * Freestanding C99, MSVC-clean (no VLAs, no GNU extensions).
 */
#ifndef OTMOD_OS_H
#define OTMOD_OS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct datab {
    void    *db_frtnp;
    uint8_t *db_base;
    uint8_t *db_lim;
    uint8_t  db_ref;
    uint8_t  db_type;
};
typedef struct msgb {
    struct msgb *b_next, *b_prev, *b_cont;
    uint8_t     *b_rptr, *b_wptr;
    struct datab *b_datap;
} mblk_t;
typedef struct queue queue_t;

/* message types used here (SVR4 values; M_DATA/M_PROTO/M_PCPROTO/M_IOCTL/M_FLUSH verified in D11E4, M_ERROR HYPOTHESIS) */
#define OS_M_DATA     0x00u
#define OS_M_PROTO    0x01u
#define OS_M_IOCTL    0x0Eu
#define OS_M_PCPROTO  0x83u
#define OS_M_IOCACK   0x81u
#define OS_M_IOCNAK   0x82u
#define OS_M_FLUSH    0x86u
#define OS_BPRI_MED   2
#define OS_BPRI_HI    3

/* ---- messages ---- */
mblk_t *os_allocb(size_t size, int pri);                 /* NULL when no memory; b_rptr == b_wptr == db_base, db_type M_DATA */
void    os_freeb(mblk_t *mp);                            /* ONE block */
void    os_freemsg(mblk_t *mp);                          /* the chain */
/* ---- queues ---- (q = a queue handed to us by the kernel; rq = read queue, the one open() receives) */
void    os_putnext(queue_t *q, mblk_t *mp);              /* put on q's neighbour (upstream when q is a read queue) */
void    os_qreply(queue_t *wq, mblk_t *mp);              /* answer on the read side of the pair of wq */
int     os_canputnext(queue_t *q);                       /* nonzero: the next queue takes one more message */
int     os_putq(queue_t *q, mblk_t *mp);
int     os_putbq(queue_t *q, mblk_t *mp);
mblk_t *os_getq(queue_t *q);
void    os_flushq(queue_t *q, int all);
void    os_qenable(queue_t *q);
size_t  os_qsize(queue_t *q);                            /* messages queued */
queue_t *os_other(queue_t *q);                           /* OTHERQ: the partner of q in its pair */
void   *os_q_ptr(queue_t *q);                            /* q->q_ptr (+20) */
void    os_bufcall(queue_t *q, size_t size);             /* back-enable q when memory may be available (mi_bufcall) */
/* ---- open/close (Mentat) ---- */
int     os_open_comm(void **head, size_t size, queue_t *rq, uint32_t *devp, int oflag, int sflag, void *cred);
int     os_close_comm(void **head, queue_t *rq);
/* ---- memory (interrupt-safe in OT) ---- */
void   *os_alloc_mem(size_t n);
void    os_free_mem(void *p);
/* ---- Mentat timer: a message that comes back to the queue it was allocated for ---- */
mblk_t *os_timer_alloc(queue_t *rq, size_t size);
void    os_timer_arm(mblk_t *tmr, unsigned ms);          /* (re)arm; min 8 ms */
int     os_timer_cancel(mblk_t *tmr);
void    os_timer_free(mblk_t *tmr);
int     os_timer_valid(mblk_t *tmr);                     /* call when the timer message arrived; nonzero = a real expiry */
/* ---- deferred task (OTCreateDeferredTask): a probe of where such a task runs ---- */
long    os_dt_create(void (*proc)(void *), void *arg);   /* cookie or 0 */
int     os_dt_schedule(long cookie);
void    os_dt_destroy(long cookie);
/* ---- environment ---- */
void     os_log(const char *line);                       /* one line, no '%' characters */
uint32_t os_stack_remaining(void);                       /* RemainingStackSpace(); 0 when unknown */
void     os_stack_paint(uint32_t *window);               /* paint `*window` bytes below the caller (0 = none); see os_stack_depth */
uint32_t os_stack_depth(void);                           /* bytes of the painted window that were used since os_stack_paint (0 = no window) */
uint32_t os_task_id(void);
uint32_t os_exec_level(void);
uint32_t os_random_seed(void);
uint32_t os_clock_secs(void);

#ifdef __cplusplus
}
#endif
#endif /* OTMOD_OS_H */
