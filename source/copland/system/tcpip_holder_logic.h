/* ---------------------------------------------------------------------------------------------------
 * tcpip_holder_logic.h: the logic of the "TCP/IP holder", the small background-only program that keeps TCP/IP switched on (design decision of the
 * 2026-12-25; see the network plan step 3 and the holder design). Header only, portable C99, no Toolbox, no panel kit
 * (so it does not wait for batch 20). The program itself (Toolbox event loop, Open Transport streams, File Manager READS) is a thin shell around this; a
 * host test runs everything here against a fake backend.
 *
 * NO LOG (owner decision 2026-12-25): the holder writes NO file at all. There is no
 * connection log, no "(old)" half, no run marker file, and nothing else that records addresses, names or connections. The only file it touches is the settings
 * file, and that one only for reading.
 *
 * What the holder does
 *   start:  settings say connect=ethernet?  no -> it never starts (th_should_start); yes ->
 *           1. the disk read times (24 reads, 20 ms apart, no-cache, from the MAIN task) go to the pool by the private call DISK_TIMES  (before anything is sent)
 *           2. SET_ADDR (automatic or typed)     3. open the control stream "rawip" and link the two lower streams (this is "TCP/IP on")
 *           4. if the module still holds the record "TCP/IP was switched off because the previous holder stopped" it is acknowledged (ACK_GONE): the panel's status line
 *              has shown it by then; nothing is written anywhere.
 *   stop:   quit event (F-79: the handler only sets a flag and answers the event at once), Shut Down, Restart (the shut down helper sends 'quit' last): IFACE_DOWN (the
 *           lease is released while the lower streams are linked), close the control stream, leave.
 *   sleep:  the same as stop, and the holder stays; wake: start again from the settings.  NOT USED in B4 (its "sleep" keeps the network running); kept, tested.
 *   death:  nothing to do here: the module notices that the control stream is gone and switches TCP/IP off (fail closed); it keeps the reason (TC_HE_HELPER_GONE) in its
 *           memory for the panel's status line while the module lives; the panel shows TC_E_STOPPED and can start the holder again.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_TCPIP_HOLDER_LOGIC_H
#define COPLAND_TCPIP_HOLDER_LOGIC_H

#include "tcpip_settings.h"

#define TH_DISK_READS    24u            /* the holder's reads, 20 ms apart (TH_DISK_GAP_MS) */
#define TH_DISK_GAP_MS   20u

typedef struct ThIo {
    void *ctx;
    int      (*disk_times)(void *ctx);                                /* the reads + the DISK_TIMES call; 0 or an error (not fatal) */
    int      (*seed_start)(void *ctx);                                /* round 35f: the seed file at the start (read, overwrite FIRST, then hand the old bytes over); never fatal, never waits; may be NULL */
    int      (*seed_refresh)(void *ctx);                              /* round 35f: a new seed into the file at a CLEAN off only (no timer: a write every few minutes would keep the disk from resting); may be NULL */
    int      (*set_addr)(void *ctx, const TcSettings *s);             /* SET_ADDR; 0 or TC_E_x */
    int      (*ctl_open)(void *ctx);                                  /* open "rawip", link both lower streams; 0 or TC_E_x */
    int      (*if_down)(void *ctx);                                   /* IFACE_DOWN with release; the errors do not matter, the close follows */
    int      (*ctl_close)(void *ctx);                                 /* 0 or TC_E_x */
    int      (*load_settings)(void *ctx, TcSettings *s);              /* the settings file as it is NOW (wake reads it again); 0 or an error; may be NULL */
    void     (*report)(void *ctx, int state, int error);              /* HOLDER_STATE to the module (TC_HS_x); may be NULL */
} ThIo;

enum { TH_OFF = 0, TH_RUNNING, TH_SLEEPING, TH_FAILED };

typedef struct ThHolder {
    int      state;
    int      error;                     /* TC_E_x when FAILED */
    int      quit;                      /* the quit flag set by the event handler */
    int      helper_gone;               /* set by the program before th_start: the module switched TCP/IP off because the previous holder stopped (STATUS_GET holder_error); th_start acknowledges it once */
    int      disk_times_rc;
    int      seed_rc;
    TcSettings settings;
} ThHolder;

/* The start-up program starts the holder only when the settings say TCP/IP is on. */
TC_FN int th_should_start(const TcSettings *s) { return s->connect == TC_CONNECT_ETHERNET && tc_validate(s) == TC_OK; }

/* The holder program refuses to start when one is already there (started at start-up, or by a panel click a moment ago): `i` is a fresh STATUS_GET.  1 = may start. */
TC_FN int th_may_start(const TcInfo *i)
{
    if (!i->have) return 1;
    return !(i->on || i->holder_state == TC_HS_STARTING || i->holder_state == TC_HS_RUNNING || i->holder_state == TC_HS_SLEEPING);
}

/* ------------------------------------------------------------------------------------------- life cycle */
TC_FN void th_init(ThHolder *h)
{
    size_t i;
    unsigned char *p = (unsigned char *)h;
    for (i = 0; i < sizeof *h; i++)
        p[i] = 0;
    h->state = TH_OFF;
}

TC_FN int th_start(const ThIo *io, ThHolder *h, const TcSettings *s)
{
    int e;
    if (h->state == TH_RUNNING)
        return TC_OK;
    if (!th_should_start(s))
        return TC_E_START;
    tc_copy(&h->settings, s);
    h->quit = 0;
    if (io->report) io->report(io->ctx, TC_HS_STARTING, 0);
    h->disk_times_rc = io->disk_times(io->ctx);                      /* not fatal: without it the pool only has what it has */
    h->seed_rc = io->seed_start ? io->seed_start(io->ctx) : 0;       /* not fatal, never waits: a missing, damaged or locked file only means no credit */
    e = io->set_addr(io->ctx, s);
    if (e != TC_OK) { h->state = TH_FAILED; h->error = e; if (io->report) io->report(io->ctx, TC_HS_FAILED, e); return e; }
    e = io->ctl_open(io->ctx);
    if (e != TC_OK) { (void)io->ctl_close(io->ctx); h->state = TH_FAILED; h->error = e; if (io->report) io->report(io->ctx, TC_HS_FAILED, e); return e; }       /* a half-open start is closed again */
    h->state = TH_RUNNING;
    h->error = TC_OK;
    if (io->report) io->report(io->ctx, TC_HS_RUNNING, 0);
    if (h->helper_gone) { h->helper_gone = 0; if (io->report) io->report(io->ctx, TC_HS_NONE, (int)TC_HE_ACK_GONE); }   /* after RUNNING: the module accepts the acknowledgement only from the live holder */
    return TC_OK;
}

/* The event loop calls this at every pass. Returns 1 when the program should leave (stop was done). */
TC_FN int th_tick(const ThIo *io, ThHolder *h)
{
    int crc = 0;
    if (h->quit && h->state != TH_OFF) {
        if (h->state == TH_RUNNING) {                                /* from SLEEPING or FAILED the stream is already closed: nothing to close twice */
            if (io->seed_refresh) (void)io->seed_refresh(io->ctx);   /* the clean off: the pool is at its fullest, the stream is still open, the module still knows this holder */
            (void)io->if_down(io->ctx);
            crc = io->ctl_close(io->ctx);
            if (crc != 0 && io->report) io->report(io->ctx, TC_HS_FAILED, crc);      /* the close failed: the control stream may still be open; saying so makes the module switch off (no network without a holder) */
        }
        h->state = TH_OFF;
        if (io->report) io->report(io->ctx, TC_HS_NONE, 0);
        return 1;
    }
    return h->state == TH_OFF && h->quit;
}

/* The quit event handler: sets the flag and returns, so the event is answered at once (F-79); th_tick does the work in the next pass of the loop. */
TC_FN void th_request_quit(ThHolder *h) { h->quit = 1; }

/* The heartbeat task was told to stop; `answered` = it said so in time.  Only then may its lock be deleted (returns 1, once).  After a timeout the late task may
 * still be inside it: the lock stays IN USE, so every later call on the stream waits for the task; the end of the program cleans up. */
TC_FN int th_may_delete_lock(int answered, int *lock_on)
{
    if (!answered || !*lock_on)
        return 0;
    *lock_on = 0;
    return 1;
}

/* Sleep: switch off cleanly and stay; wake: start again from the settings. */
TC_FN void th_sleep(const ThIo *io, ThHolder *h)
{
    if (h->state != TH_RUNNING)
        return;
    (void)io->if_down(io->ctx);
    { int crc = io->ctl_close(io->ctx); if (crc != 0 && io->report) io->report(io->ctx, TC_HS_FAILED, crc);       /* see th_tick */ }
    h->state = TH_SLEEPING;
    if (io->report) io->report(io->ctx, TC_HS_SLEEPING, 0);        /* after the close, which resets the module's state */
}
TC_FN int th_wake(const ThIo *io, ThHolder *h)
{
    if (h->state != TH_SLEEPING)
        return TC_OK;
    h->state = TH_OFF;
    if (io->load_settings) {                                          /* the settings as they are now: they may have been changed (or set to off) while the Mac slept */
        TcSettings s;
        if (io->load_settings(io->ctx, &s) == 0) tc_copy(&h->settings, &s);
    }
    if (!th_should_start(&h->settings)) { h->quit = 1; return TC_E_START; }       /* off now: the program leaves at the next tick */
    return th_start(io, h, &h->settings);
}

#endif
