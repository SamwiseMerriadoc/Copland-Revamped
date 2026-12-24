/*
 * awacs_record.h - the recording half of the AWACS / Screamer plug-in: the input DMA buffers, a ring of
 * blocks behind them, start, stop and the interrupt. No allocation in the interrupt path; 'close' gives
 * everything back. The file that includes this provides the rec_hw_* functions (awacs_plugin.c on the
 * machine, tests/unit/test_awacs_record.c with a model of the DMA side).
 *
 * The DMA program is the one D11E4's "DBDMA" library builds for a buffered channel (VERIFIED by reading its
 * SetBufferedDBDMAPhysicalAddress and EnableBufferedDMABuffer): INPUT_MORE into buffer 0, a no-op, INPUT_MORE
 * into buffer 1, a no-op, a branch back to the start. Each buffer is one descriptor with "interrupt always".
 * "Enable buffer n" turns the no-op after buffer n into STOP and the other one back into a no-op, and starts a
 * channel that is not active at buffer n. A finished descriptor's result word (bytes 12-15, little-endian) has
 * the channel status, with "active" set, above the count of bytes not transferred.
 */
#ifndef COPLAND_AWACS_RECORD_H
#define COPLAND_AWACS_RECORD_H

#include <stdint.h>

#define AWACS_REC_BUFFER_BYTES 0x1000u /* one DMA buffer: 1024 frames */
#define AWACS_REC_RING_BYTES   0x8000u /* must be a power of two: 8 buffers, 0.19 s at 44.1 kHz */
#define AWACS_REC_DONE         0x04000000u
#define AWACS_REC_QUIET_LOOKS  14u     /* looks of 250 ms: about 3.5 s without a byte */

typedef struct {
    uint8_t *buffer[2];          /* the two DMA buffers, allocated by the plug-in's Init */
    uint32_t physical[2];
    uint8_t *commands;           /* the channel's command list */
    uint8_t *ring;               /* allocated by 'open', freed by 'close' */
    volatile uint32_t written;   /* bytes, free running; only the interrupt writes it while running */
    volatile uint32_t read;      /* bytes, free running; only the reader writes it */
    volatile uint32_t dropped;
    volatile uint32_t stalls;
    uint32_t next;               /* the buffer that finishes next */
    int running;
    volatile uint32_t notify_queue, notify_p1, notify_p2; /* see rec_set_notify */
    volatile uint32_t posted;    /* the queue that has a message of ours that has not arrived; 0: none */
    int thru;                    /* the input is heard at the outputs */
    volatile uint32_t due;       /* that message is still to be sent by rec_deliver: once */
    uint32_t looked, quiet;      /* rec_watch: 'written' at the last look, looks without a change */
} AwacsRecorder;

static uint8_t *rec_hw_alloc(uint32_t bytes);  /* resident memory, or 0 */
static void rec_hw_free(uint8_t *memory);
static void rec_hw_copy(const uint8_t *from, uint8_t *to, uint32_t bytes);
static void rec_hw_barrier(void);
static void rec_hw_program(uint32_t physical, uint32_t bytes); /* stops the channel, builds the program */
static void rec_hw_enable(uint32_t index);
static void rec_hw_stop(void);
static void rec_hw_interrupt(int on);
static int rec_hw_signal(void); /* interrupt level: 1 = rec_deliver will run at task level */
static int rec_hw_notify(uint32_t queue, uint32_t p1, uint32_t p2); /* task level: 1 = posted */
static void rec_hw_thru(void); /* write the codec register that holds r->thru */

static uint32_t rec_result(const AwacsRecorder *r, uint32_t n)
{
    const volatile uint8_t *p = r->commands + 32u * n + 12u;

    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void rec_clear_result(AwacsRecorder *r, uint32_t n)
{
    volatile uint8_t *p = r->commands + 32u * n + 12u;

    p[0] = p[1] = p[2] = p[3] = 0;
}

/* Move the finished buffers, oldest first, into the ring. rearm: hand each back to the DMA. */
static void rec_collect(AwacsRecorder *r, int rearm)
{
    uint32_t i, n, value, left, bytes, at, first;

    if ((rec_result(r, 0) & AWACS_REC_DONE) != 0 && (rec_result(r, 1) & AWACS_REC_DONE) != 0) {
        r->stalls++; /* both full: the program has reached its STOP */
    }
    for (i = 0; i < 2u; i++) {
        n = r->next;
        value = rec_result(r, n);
        if ((value & AWACS_REC_DONE) == 0) {
            break;
        }
        left = value & 0xFFFFu;
        bytes = left < AWACS_REC_BUFFER_BYTES ? AWACS_REC_BUFFER_BYTES - left : 0;
        bytes &= ~3u;
        if (AWACS_REC_RING_BYTES - (r->written - r->read) >= bytes) {
            at = r->written & (AWACS_REC_RING_BYTES - 1u);
            first = AWACS_REC_RING_BYTES - at;
            if (first > bytes) {
                first = bytes;
            }
            rec_hw_copy(r->buffer[n], r->ring + at, first);
            if (bytes > first) {
                rec_hw_copy(r->buffer[n] + first, r->ring, bytes - first);
            }
            r->written += bytes;
        } else {
            r->dropped += bytes; /* the newest block is dropped, what is in the ring stays in order */
        }
        rec_clear_result(r, n);
        rec_hw_barrier();
        if (rearm) {
            rec_hw_enable(n);
        }
        r->next = 1u - n;
    }
}

static int rec_open(AwacsRecorder *r)
{
    if (r->ring == 0) {
        r->ring = rec_hw_alloc(AWACS_REC_RING_BYTES);
        r->written = r->read = r->dropped = r->stalls = 0;
        r->notify_queue = 0;
    }
    return r->ring != 0;
}

/* The caller has set the codec up. 0 = not opened, or the two buffers are not one run of memory. */
static int rec_start(AwacsRecorder *r)
{
    if (r->ring == 0 || r->running || r->physical[1] != r->physical[0] + AWACS_REC_BUFFER_BYTES) {
        return 0;
    }
    r->written = r->read = r->dropped = r->stalls = 0;
    r->looked = r->quiet = 0;
    r->next = 0;
    rec_hw_program(r->physical[0], 2u * AWACS_REC_BUFFER_BYTES);
    rec_clear_result(r, 0);
    rec_clear_result(r, 1);
    r->running = 1;
    rec_hw_interrupt(1);
    rec_hw_enable(0); /* starts the channel */
    rec_hw_enable(1);
    return 1;
}

static void rec_isr(AwacsRecorder *r)
{
    if (r->running) {
        rec_collect(r, 1);
        if (r->notify_queue != 0 && r->posted != r->notify_queue && r->written != r->read) {
            r->posted = r->notify_queue;
            r->due = 1;
            rec_hw_barrier();
            if (!rec_hw_signal()) {
                r->posted = 0;
            }
        }
    }
}

/* Task level: post what the interrupt asked for. A queue the kernel does not take any more (its program is
 * gone) is forgotten, so nothing more is sent there. */
static inline void rec_deliver(AwacsRecorder *r)
{
    uint32_t queue = r->notify_queue, p1, p2;

    rec_hw_barrier();
    p1 = r->notify_p1;
    p2 = r->notify_p2;
    rec_hw_barrier();
    if (r->due == 0 || queue == 0 || queue != r->notify_queue || r->posted != queue) {
        return;
    }
    r->due = 0; /* this runs at every wake and every look: one message for one request */
    if (!rec_hw_notify(queue, p1, p2) && r->notify_queue == queue) {
        r->notify_queue = 0;
        r->posted = 0;
    }
}

/* Task level, every 250 ms: an input that delivers nothing raises no interrupt, so the reader's message is
 * asked for here after a while. The reader then finds nothing for too long and ends the recording, also for a
 * program that only waits. */
static inline void rec_watch(AwacsRecorder *r)
{
    if (!r->running || r->written != r->looked) {
        r->looked = r->written;
        r->quiet = 0;
    } else if (++r->quiet >= AWACS_REC_QUIET_LOOKS && r->notify_queue != 0 && r->posted != r->notify_queue) {
        r->posted = r->notify_queue;
        r->due = 1;
        r->quiet = 0;
    }
}

/* The interrupt may run between any two of these stores, and posts when the queue is not 0: so the queue is
 * cleared first and set last, and the order is fixed (volatile, and a barrier at both steps). */
static void rec_set_notify(AwacsRecorder *r, uint32_t queue, uint32_t p1, uint32_t p2)
{
    r->notify_queue = 0;
    rec_hw_barrier();
    r->notify_p1 = p1;
    r->notify_p2 = p2;
    rec_hw_barrier();
    r->notify_queue = queue;
}

/* The reader has the message: the next buffer may post again. */
static void rec_notify_seen(AwacsRecorder *r)
{
    r->posted = 0;
}

/* Play through does not depend on a recording: it lasts until it is turned off or the input is closed. */
static void rec_set_thru(AwacsRecorder *r, int on)
{
    if (r->thru != on) {
        r->thru = on;
        rec_hw_thru();
    }
}

/* What is in the ring stays readable; a buffer that is only partly filled is lost. */
static void rec_stop(AwacsRecorder *r)
{
    if (!r->running) {
        return;
    }
    rec_hw_interrupt(0);
    rec_hw_stop();
    rec_collect(r, 0);
    r->running = 0;
}

static uint32_t rec_read(AwacsRecorder *r, uint8_t *to, uint32_t capacity)
{
    uint32_t bytes, at, first;

    if (r->ring == 0) {
        return 0;
    }
    bytes = r->written - r->read;
    if (bytes > capacity) {
        bytes = capacity & ~3u;
    }
    at = r->read & (AWACS_REC_RING_BYTES - 1u);
    first = AWACS_REC_RING_BYTES - at;
    if (first > bytes) {
        first = bytes;
    }
    if (first != 0) {
        rec_hw_copy(r->ring + at, to, first);
    }
    if (bytes > first) {
        rec_hw_copy(r->ring, to + first, bytes - first);
    }
    r->read += bytes;
    return bytes;
}

static void rec_close(AwacsRecorder *r)
{
    rec_stop(r);
    rec_set_thru(r, 0);
    if (r->ring != 0) {
        rec_hw_free(r->ring);
        r->ring = 0;
    }
    r->written = r->read = 0;
    r->notify_queue = 0;
}

#endif
