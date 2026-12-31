/*
 * otmod_mock.h -- the HOST implementation of otmod_os.h (os_mock.c): STREAMS queues with a service scheduler, a stream head per endpoint (an
 * inbox with a limit and back-enable), Mentat timers on the virtual clock of port_host_time.c, a deferred task, leak accounting and failure
 * injection.  Host tests only.
 */
#ifndef OTMOD_MOCK_H
#define OTMOD_MOCK_H

#include "otmod.h"
#include "otmod_os.h"

typedef struct mstream mstream;

/* stream head of one endpoint */
mstream *ms_open(unsigned kind);                    /* otm_open; NULL = refused (mock_last_open_err) */
void     ms_close(mstream *s);
int      ms_send(mstream *s, mblk_t *mp);           /* the stream head's putnext(wq): 0 = taken, -1 = flow control (the caller keeps the message) */
mblk_t  *ms_recv(mstream *s);                       /* oldest upstream message, NULL = none; may back-enable the read queue */
queue_t *ms_rq(mstream *s);
/* a LOWER stream (the Ethernet driver's stream as the control stream links it): a queue pair that was not opened through otm_open.  wq = what I_LINK hands over
 * (l_qbot); everything the module puts down arrives in the inbox (ms_recv); ms_lower_up() is the driver putting a message up to the module's lower read queue. */
mstream *ms_lower_new(void);
void     ms_lower_free(mstream *s);
void     ms_lower_up(mstream *s, mblk_t *mp);
queue_t *ms_wq(mstream *s);
size_t   ms_inbox(const mstream *s);
unsigned ms_flushes(const mstream *s);              /* upstream M_FLUSH messages the (mock) stream head has received; it honours FLUSHR: drops its queued M_DATA/M_PROTO */
unsigned ms_flush_dropped(const mstream *s);
unsigned ms_flush_last(const mstream *s);           /* first byte of the last one */
size_t   ms_wq_queued(mstream *s);
extern int mock_last_open_err;

/* scheduler and time */
void mock_run(void);                                /* run enabled service procedures and deferred tasks until nothing is left */
void mock_advance(unsigned ms);                     /* advance the virtual clock in 10 ms steps: timers fire, bufcalls fire, mock_run after each step */
void mock_reset(void);                              /* new test: no streams may be open; clears counters and injections */

/* accounting and injection */
long mock_blocks(void);                             /* live allocb blocks */
long mock_mem(void);                                /* live OTAllocMem blocks */
long mock_streams_open(void);
long mock_timers_live(void);                        /* allocated Mentat timers (must be 1 while a stream is open, 0 after the last close) */
long mock_timers_armed(void);
void mock_fail_allocb_in(unsigned n);               /* the n-th allocb from now fails (0 = off) */
void mock_fail_allocb_pct(unsigned pct);
void mock_fail_mem_in(unsigned n);
void mock_set_inbox_limit(mstream *s, size_t n);    /* canputnext(rq) is true while the inbox holds fewer messages */
void mock_set_stack(uint32_t remaining);            /* 0 = unknown */
extern unsigned mock_timer_mode;                    /* 0: timer message arrives via putq + service; 1: via rput directly */
extern unsigned mock_log_lines, mock_log_percent;
extern int mock_log_verbose;
extern unsigned mock_dt_runs;
extern unsigned mock_dt_foreign;
extern unsigned mock_bufcalls;
unsigned mock_flush_calls(void);
unsigned mock_log_count(const char *needle);        /* log lines (since mock_reset / mock_log_clear, the last 2048) that contain needle */
const char *mock_log_last(const char *needle);      /* the newest such line or NULL */
void mock_log_clear(void);

/* message building / parsing (control part from int32 words + tail bytes, optional data) */
mblk_t *mk_msg(uint8_t type, const int32_t *w, unsigned nw, const void *tail, size_t tl, const void *data, size_t dl);
int32_t mw(const mblk_t *m, unsigned idx);          /* int32 word idx of the first block, -999999 when short */
int     mprim(const mblk_t *m);                     /* primitive of an M_PROTO/M_PCPROTO message, -1 otherwise */
size_t  mdatalen(const mblk_t *m);                  /* bytes in the M_DATA blocks (b_cont chain after the control block) or in a pure M_DATA message */
size_t  mcopy_data(const mblk_t *m, size_t off, void *dst, size_t n);

#endif
