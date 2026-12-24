/*
 * test_awacs_record.c - the recording logic of the AWACS / Screamer plug-in (awacs_record.h) against a model of
 * the input DMA: the two-buffer program with its STOP flags, the result words and the interrupt. Every frame the
 * model "records" carries its own number, so lost or repeated sound shows.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "awacs_record.h"
#include "awacs_record_message.h"

#define CHECK(c)                                                             \
    do {                                                                     \
        if (!(c)) {                                                          \
            fprintf(stderr, "line %d: %s\n", __LINE__, #c);                  \
            g_bad = 1;                                                       \
        }                                                                    \
    } while (0)

static int g_bad;
static AwacsRecorder g_rec;
static uint8_t g_buffer[2][AWACS_REC_BUFFER_BYTES];
static uint8_t g_commands[80];

static struct {
    int stop_after[2]; /* the no-op behind this buffer is STOP */
    int active, irq_enabled, pending;
    uint32_t current, fill, next_frame;
    int allocated, allocations, programs, stops, enables_while_off;
    uint32_t notices, notice[3];
    int refuse_notify, refuse_signal;
    int woken;           /* SetEvents has not yet been answered by the task */
    int task_late;       /* the task does not run by itself */
    uint32_t thru_writes;
    int interrupt_at_barrier; /* the input interrupt comes wherever the code puts a barrier */
    uint32_t barriers;
} g_dma;

static uint8_t *rec_hw_alloc(uint32_t bytes)
{
    g_dma.allocated++;
    g_dma.allocations++;
    return malloc(bytes);
}

static void rec_hw_free(uint8_t *memory)
{
    g_dma.allocated--;
    free(memory);
}

static void rec_hw_copy(const uint8_t *from, uint8_t *to, uint32_t bytes)
{
    memcpy(to, from, bytes);
}

static void barrier_interrupt(void);

static void rec_hw_barrier(void)
{
    barrier_interrupt();
}

static void rec_hw_program(uint32_t physical, uint32_t bytes)
{
    CHECK(physical == 0x10000u);
    CHECK(bytes == 2u * AWACS_REC_BUFFER_BYTES);
    g_dma.active = 0;
    g_dma.stop_after[0] = g_dma.stop_after[1] = 0;
    g_dma.programs++;
    memset(g_commands, 0, sizeof g_commands);
}

static void rec_hw_enable(uint32_t index)
{
    CHECK(index < 2u);
    g_dma.stop_after[index] = 1;
    g_dma.stop_after[1u - index] = 0;
    if (!g_dma.active) {
        g_dma.active = 1;
        g_dma.current = index;
        g_dma.fill = 0;
    }
}

static void rec_hw_stop(void)
{
    g_dma.active = 0;
    g_dma.stops++;
}

static void rec_hw_interrupt(int on)
{
    g_dma.irq_enabled = on;
}

static void rec_hw_thru(void)
{
    g_dma.thru_writes++;
}

static int rec_hw_signal(void)
{
    if (g_dma.refuse_signal) {
        return 0;
    }
    g_dma.woken = 1;
    return 1;
}

static int rec_hw_notify(uint32_t queue, uint32_t p1, uint32_t p2)
{
    if (g_dma.refuse_notify) {
        return 0;
    }
    g_dma.notices++;
    g_dma.notice[0] = queue;
    g_dma.notice[1] = p1;
    g_dma.notice[2] = p2;
    return 1;
}

/* The chip takes 'frames' frames; a STOP ends the transfer and what follows is lost. */
static void dma_run(uint32_t frames)
{
    uint8_t *p, *result;

    while (frames-- != 0) {
        if (g_dma.active) {
            p = g_buffer[g_dma.current] + g_dma.fill;
            p[0] = (uint8_t)(g_dma.next_frame >> 24);
            p[1] = (uint8_t)(g_dma.next_frame >> 16);
            p[2] = (uint8_t)(g_dma.next_frame >> 8);
            p[3] = (uint8_t)g_dma.next_frame;
            g_dma.fill += 4u;
            if (g_dma.fill == AWACS_REC_BUFFER_BYTES) {
                result = g_commands + 32u * g_dma.current + 12u;
                result[0] = result[1] = 0; /* nothing left over */
                result[2] = 0x00;          /* status, little-endian: run and active */
                result[3] = 0x84;
                g_dma.pending++;
                g_dma.fill = 0;
                if (g_dma.stop_after[g_dma.current]) {
                    g_dma.active = 0;
                } else {
                    g_dma.current = 1u - g_dma.current;
                }
            }
        }
        g_dma.next_frame++;
    }
}

static void dma_interrupt(void)
{
    if (g_dma.pending != 0 && g_dma.irq_enabled) {
        g_dma.pending = 0;
        rec_isr(&g_rec);
    if (g_dma.woken && !g_dma.task_late) { /* the driver's task runs after the interrupt */
        g_dma.woken = 0;
        rec_deliver(&g_rec);
    }
    }
}

static void set_up(void)
{
    memset(&g_dma, 0, sizeof g_dma);
    memset(&g_rec, 0, sizeof g_rec);
    g_rec.buffer[0] = g_buffer[0];
    g_rec.buffer[1] = g_buffer[1];
    g_rec.physical[0] = 0x10000u;
    g_rec.physical[1] = 0x10000u + AWACS_REC_BUFFER_BYTES;
    g_rec.commands = g_commands;
}

/* Read everything there is and check that the frames follow on from *expect. Returns the bytes. */
static uint32_t drain(uint32_t chunk, uint32_t *expect)
{
    static uint8_t out[AWACS_REC_RING_BYTES + 8];
    uint32_t total = 0, got, i, n;

    for (;;) {
        got = rec_read(&g_rec, out, chunk);
        CHECK((got & 3u) == 0 && got <= chunk);
        if (got == 0) {
            return total;
        }
        for (i = 0; i < got; i += 4u) {
            n = ((uint32_t)out[i] << 24) | ((uint32_t)out[i + 1] << 16) | ((uint32_t)out[i + 2] << 8) | out[i + 3];
            if (n != *expect) {
                CHECK(n == *expect);
                return total;
            }
            (*expect)++;
        }
        total += got;
    }
}

static void test_refusals(void)
{
    set_up();
    CHECK(!rec_start(&g_rec)); /* not opened */
    CHECK(rec_read(&g_rec, g_buffer[0], 16) == 0);
    rec_stop(&g_rec);
    rec_close(&g_rec);
    CHECK(g_dma.stops == 0 && g_dma.allocated == 0);
    CHECK(rec_open(&g_rec));
    CHECK(rec_open(&g_rec));
    CHECK(g_dma.allocations == 1);
    g_rec.physical[1] += 4096u; /* the two buffers apart */
    CHECK(!rec_start(&g_rec));
    CHECK(g_dma.programs == 0);
    g_rec.physical[1] -= 4096u;
    CHECK(rec_start(&g_rec));
    CHECK(!rec_start(&g_rec));
    CHECK(g_dma.programs == 1 && g_dma.irq_enabled && g_dma.active);
    rec_isr(&g_rec); /* nothing finished */
    CHECK(g_rec.written == 0);
    rec_close(&g_rec);
    CHECK(!g_dma.irq_enabled && !g_dma.active && g_dma.allocated == 0);
}

static void test_stream_and_wrap(void)
{
    uint32_t expect = 0, total = 0, i;

    set_up();
    CHECK(rec_open(&g_rec));
    CHECK(rec_start(&g_rec));
    for (i = 0; i < 300u; i++) {
        dma_run(700); /* not a whole buffer: the interrupts fall between the steps */
        dma_interrupt();
        total += drain(i & 1u ? 1002u : 5000u, &expect);
    }
    CHECK(total == (300u * 700u / 1024u) * AWACS_REC_BUFFER_BYTES);
    CHECK(total > 4u * AWACS_REC_RING_BYTES);
    CHECK(g_rec.dropped == 0 && g_rec.stalls == 0);
    rec_close(&g_rec);
}

static void test_ring_overrun(void)
{
    uint32_t expect = 0, i;

    set_up();
    CHECK(rec_open(&g_rec));
    CHECK(rec_start(&g_rec));
    for (i = 0; i < 11u; i++) {
        dma_run(1024);
        dma_interrupt();
    }
    CHECK(g_rec.written == AWACS_REC_RING_BYTES);
    CHECK(g_rec.dropped == 3u * AWACS_REC_BUFFER_BYTES);
    CHECK(g_dma.active); /* a full ring does not stop the DMA */
    CHECK(drain(4096, &expect) == AWACS_REC_RING_BYTES); /* the oldest are kept, in order */
    expect = 11u * 1024u;
    dma_run(1024);
    dma_interrupt();
    CHECK(drain(4096, &expect) == AWACS_REC_BUFFER_BYTES);
    rec_close(&g_rec);
}

static void test_late_interrupt(void)
{
    uint32_t expect = 0;

    set_up();
    CHECK(rec_open(&g_rec));
    CHECK(rec_start(&g_rec));
    dma_run(3000); /* both buffers full, then STOP */
    CHECK(!g_dma.active);
    dma_interrupt();
    CHECK(g_rec.stalls == 1 && g_dma.active && g_dma.current == 0);
    CHECK(drain(4096, &expect) == 2u * AWACS_REC_BUFFER_BYTES);
    dma_run(1024);
    dma_interrupt();
    expect = 3000;
    CHECK(drain(4096, &expect) == AWACS_REC_BUFFER_BYTES);
    dma_run(1024);
    dma_interrupt();
    CHECK(drain(4096, &expect) == AWACS_REC_BUFFER_BYTES);
    CHECK(g_rec.stalls == 1);
    /* the same when the second buffer is the next one */
    dma_run(1024);
    dma_interrupt();
    CHECK(drain(4096, &expect) == AWACS_REC_BUFFER_BYTES);
    dma_run(2048);
    dma_interrupt();
    CHECK(g_rec.stalls == 2);
    CHECK(drain(4096, &expect) == 2u * AWACS_REC_BUFFER_BYTES);
    rec_close(&g_rec);
}

static void test_stop(void)
{
    uint32_t expect = 0;

    set_up();
    CHECK(rec_open(&g_rec));
    CHECK(rec_start(&g_rec));
    dma_run(1500); /* one buffer finished and not yet taken, one half full */
    rec_stop(&g_rec);
    CHECK(!g_dma.irq_enabled && !g_dma.active && g_dma.stops == 1);
    CHECK(g_rec.written == AWACS_REC_BUFFER_BYTES);
    rec_isr(&g_rec); /* a late interrupt */
    CHECK(g_rec.written == AWACS_REC_BUFFER_BYTES && !g_dma.active);
    CHECK(drain(4096, &expect) == AWACS_REC_BUFFER_BYTES); /* still readable */
    rec_stop(&g_rec);
    CHECK(g_dma.stops == 1);
    /* even if a result word turns up after the stop, nothing is collected and the channel stays stopped */
    g_commands[15] = g_commands[47] = 0x84;
    rec_isr(&g_rec);
    CHECK(g_rec.written == AWACS_REC_BUFFER_BYTES && !g_dma.active);
    CHECK(g_commands[15] == 0x84 && g_commands[47] == 0x84);
    /* a finished buffer's result word with something left over */
    CHECK(rec_start(&g_rec));
    g_commands[12] = 96;
    g_commands[15] = 0x84;
    rec_isr(&g_rec);
    CHECK(g_rec.written == AWACS_REC_BUFFER_BYTES - 96u);
    CHECK(g_commands[15] == 0);
    rec_close(&g_rec);
}

/* Buffers that are not full ('left' bytes not transferred) put the ring's end inside a block. */
static void test_part_buffers(void)
{
    uint32_t expect = 0, number = 0, i, k, n, bytes = AWACS_REC_BUFFER_BYTES - 96u;
    uint8_t *p;

    set_up();
    CHECK(rec_open(&g_rec));
    CHECK(rec_start(&g_rec));
    for (i = 0; i < 40u; i++) {
        n = g_rec.next;
        for (k = 0; k < bytes; k += 4u, number++) {
            p = g_buffer[n] + k;
            p[0] = (uint8_t)(number >> 24);
            p[1] = (uint8_t)(number >> 16);
            p[2] = (uint8_t)(number >> 8);
            p[3] = (uint8_t)number;
        }
        g_commands[32u * n + 12u] = 96;
        g_commands[32u * n + 15u] = 0x84;
        rec_isr(&g_rec);
        CHECK(drain(i & 1u ? 1000u : 8192u, &expect) == bytes);
    }
    CHECK(expect == number && g_rec.dropped == 0);
    rec_close(&g_rec);
}

static void test_cycles(void)
{
    uint32_t i, expect;

    set_up();
    for (i = 0; i < 200u; i++) {
        CHECK(rec_open(&g_rec));
        expect = g_dma.next_frame;
        CHECK(rec_start(&g_rec));
        dma_run(1024);
        dma_interrupt();
        CHECK(drain(4096, &expect) == AWACS_REC_BUFFER_BYTES);
        rec_close(&g_rec);
        CHECK(g_dma.allocated == 0 && !g_dma.active && !g_dma.irq_enabled);
    }
    CHECK(g_dma.allocations == 200);
}

static void barrier_interrupt(void)
{
    if (g_dma.interrupt_at_barrier) {
        g_dma.interrupt_at_barrier = 0; /* the interrupt has barriers of its own */
        g_dma.barriers++;
        g_rec.posted = 0;
        rec_isr(&g_rec);
        g_dma.interrupt_at_barrier = 1;
    }
}

/* An interrupt while the address is being changed posts to the whole old one, the whole new one or nowhere. */
static void test_notification_change(void)
{
    set_up();
    CHECK(rec_open(&g_rec));
    CHECK(rec_start(&g_rec));
    rec_set_notify(&g_rec, 7, 8, 9);
    dma_run(1024);
    dma_interrupt();
    CHECK(g_dma.notices == 1);
    g_dma.interrupt_at_barrier = 1; /* the ring has samples */
    rec_set_notify(&g_rec, 17, 18, 19);
    g_dma.interrupt_at_barrier = 0;
    CHECK(g_dma.barriers == 2);
    CHECK(g_dma.notices == 1); /* at both points the queue is cleared: nothing was posted */
    CHECK(g_rec.notify_queue == 17 && g_rec.notify_p1 == 18 && g_rec.notify_p2 == 19);
    dma_run(1024);
    dma_interrupt();
    CHECK(g_dma.notices == 2 && g_dma.notice[0] == 17 && g_dma.notice[1] == 18 && g_dma.notice[2] == 19);
    rec_close(&g_rec);
}

/* The interrupt only wakes the task; the task posts to the address it finds, once. */
static void test_task_delivery(void)
{
    set_up();
    CHECK(rec_open(&g_rec));
    CHECK(rec_start(&g_rec));
    rec_set_notify(&g_rec, 7, 8, 9);
    g_dma.task_late = 1;
    dma_run(1024);
    dma_interrupt();
    CHECK(g_dma.notices == 0 && g_dma.woken == 1 && g_rec.posted == 7); /* nothing at interrupt level */
    dma_run(1024);
    dma_interrupt();
    rec_deliver(&g_rec);
    CHECK(g_dma.notices == 1 && g_dma.notice[0] == 7 && g_dma.notice[2] == 9);
    rec_deliver(&g_rec); /* the task looks again before the message has arrived: not sent twice */
    CHECK(g_dma.notices == 1);
    rec_notify_seen(&g_rec);
    rec_deliver(&g_rec); /* woken for nothing */
    CHECK(g_dma.notices == 1);
    dma_run(1024);
    dma_interrupt();
    rec_set_notify(&g_rec, 70, 8, 9); /* another reader before the task ran: nothing of the old one */
    rec_deliver(&g_rec);
    CHECK(g_dma.notices == 1);
    dma_run(1024);
    dma_interrupt();
    rec_close(&g_rec); /* closed before the task ran */
    rec_deliver(&g_rec);
    CHECK(g_dma.notices == 1);
}

/* One notification when samples wait, the next only after somebody has read. */
static void test_notification(void)
{
    uint32_t expect = 0;

    set_up();
    CHECK(rec_open(&g_rec));
    CHECK(rec_start(&g_rec));
    dma_run(1024);
    dma_interrupt();
    CHECK(g_dma.notices == 0); /* nobody asked */
    CHECK(drain(4096, &expect) == AWACS_REC_BUFFER_BYTES);
    rec_set_notify(&g_rec, 7, 8, 9);
    CHECK(g_dma.notices == 0);
    dma_run(1024);
    dma_interrupt();
    CHECK(g_dma.notices == 1 && g_dma.notice[0] == 7 && g_dma.notice[1] == 8 && g_dma.notice[2] == 9);
    dma_run(1024);
    dma_interrupt();
    CHECK(g_dma.notices == 1); /* the first has not arrived */
    CHECK(drain(4096, &expect) == 2u * AWACS_REC_BUFFER_BYTES);
    dma_run(1024);
    dma_interrupt();
    CHECK(g_dma.notices == 1); /* reading alone does not say that it has: never two on the way */
    rec_stop(&g_rec);
    CHECK(rec_start(&g_rec));
    rec_set_notify(&g_rec, 7, 8, 9);
    dma_run(1024);
    dma_interrupt();
    CHECK(g_dma.notices == 1); /* nor do a new start and the same address */
    expect = g_dma.next_frame - 1024u;
    CHECK(drain(4096, &expect) == AWACS_REC_BUFFER_BYTES);
    rec_notify_seen(&g_rec);
    CHECK(g_dma.notices == 1);
    dma_run(1024);
    dma_interrupt();
    CHECK(g_dma.notices == 2);
    CHECK(drain(4096, &expect) == AWACS_REC_BUFFER_BYTES);
    rec_notify_seen(&g_rec);
    g_dma.refuse_signal = 1; /* the task cannot be woken: nothing is on the way */
    dma_run(1024);
    dma_interrupt();
    CHECK(g_dma.notices == 2 && g_rec.posted == 0);
    g_dma.refuse_signal = 0;
    g_dma.refuse_notify = 1; /* the kernel does not take the queue: its program is gone */
    dma_run(1024);
    dma_interrupt();
    CHECK(g_dma.notices == 2 && g_rec.posted == 0 && g_rec.notify_queue == 0);
    g_dma.refuse_notify = 0;
    dma_run(1024);
    dma_interrupt();
    CHECK(g_dma.notices == 2); /* and nothing more is sent there */
    rec_set_notify(&g_rec, 7, 8, 9);
    dma_run(1024);
    dma_interrupt();
    CHECK(g_dma.notices == 3);
    CHECK(drain(16384, &expect) == 4u * AWACS_REC_BUFFER_BYTES);
    rec_set_notify(&g_rec, 70, 8, 9); /* another reader: its queue has nothing of ours */
    dma_run(1024);
    dma_interrupt();
    CHECK(g_dma.notices == 4 && g_dma.notice[0] == 70);
    CHECK(drain(4096, &expect) == AWACS_REC_BUFFER_BYTES);
    rec_set_notify(&g_rec, 0, 8, 9);
    dma_run(1024);
    dma_interrupt();
    CHECK(g_dma.notices == 4);
    rec_set_notify(&g_rec, 7, 8, 9);
    rec_close(&g_rec);
    CHECK(g_rec.notify_queue == 0);
    CHECK(rec_open(&g_rec));
    CHECK(rec_start(&g_rec));
    dma_run(1024);
    dma_interrupt();
    CHECK(g_dma.notices == 4); /* an address does not outlive 'close' */
    rec_close(&g_rec);
}

/* ---- the requests as they arrive in a message ------------------------------------------------------------- */
static struct {
    uint32_t selector[64], n, alive, fill;
    int32_t open_result;
    SoundRecordStart start;
    SoundRecordLevels levels;
    SoundRecordNotify notify;
    uint32_t read_capacity;
} g_msg;

static int32_t rec_msg_request(uint32_t selector, void *parameter, uint32_t size)
{
    SoundRecordRead *read;

    g_msg.selector[g_msg.n++ % 64u] = selector;
    switch (selector) {
    case SOUND_RECORD_OPEN:
        return g_msg.open_result;
    case SOUND_RECORD_START:
        CHECK(size == sizeof g_msg.start);
        memcpy(&g_msg.start, parameter, sizeof g_msg.start);
        return 0;
    case SOUND_RECORD_LEVELS:
        CHECK(size == sizeof g_msg.levels);
        memcpy(&g_msg.levels, parameter, sizeof g_msg.levels);
        return 0;
    case SOUND_RECORD_NOTIFY:
        CHECK(size == sizeof g_msg.notify);
        memcpy(&g_msg.notify, parameter, sizeof g_msg.notify);
        return 0;
    case SOUND_RECORD_READ:
        read = parameter;
        CHECK(size == sizeof *read);
        g_msg.read_capacity = read->capacity;
        read->got = g_msg.fill < read->capacity ? g_msg.fill : read->capacity;
        memset(read->buffer, 0x6B, read->got);
        read->dropped = 5;
        read->stalls = 6;
        return 0;
    default:
        return 0;
    }
}

static int rec_msg_alive(uint32_t process)
{
    return process == g_msg.alive;
}

static int32_t ask(uint32_t *owner, uint32_t sender, uint32_t selector, uint32_t a, uint32_t room,
                   uint32_t *reply, uint32_t *size)
{
    uint32_t message[SOUND_RECORD_WORDS] = { SOUND_RECORD_MESSAGE, 0, 0, 12, 0x000E000Du, 15, 0 };

    message[1] = selector;
    message[2] = a;
    return rec_message(owner, message, sender, reply, room, size);
}

static void test_messages(void)
{
    static uint32_t reply[2000];
    uint32_t owner = 0, size = 99;

    memset(&g_msg, 0, sizeof g_msg);
    CHECK(ask(&owner, 100, SOUND_RECORD_PROBE, 0, 0, reply, &size) == 0 && size == 0 && owner == 0);
    CHECK(ask(&owner, 100, SOUND_RECORD_START, 1, 0, reply, &size) == -230); /* not opened */
    CHECK(ask(&owner, 100, SOUND_RECORD_CLOSE, 0, 0, reply, &size) == 0);
    CHECK(g_msg.n == 1);
    g_msg.open_result = -108;
    CHECK(ask(&owner, 100, SOUND_RECORD_OPEN, 0, 0, reply, &size) == -108 && owner == 0);
    g_msg.open_result = 0;
    CHECK(ask(&owner, 100, SOUND_RECORD_OPEN, 0, 0, reply, &size) == 0 && owner == 100);

    CHECK(ask(&owner, 100, SOUND_RECORD_START, 0x56220000u, 0, reply, &size) == 0);
    CHECK(g_msg.start.rate == 0x56220000u && g_msg.start.levels.source == 12 && g_msg.start.levels.gain_left == 13 &&
          g_msg.start.levels.gain_right == 14 && g_msg.start.levels.thru == 15);
    CHECK(ask(&owner, 100, SOUND_RECORD_LEVELS, 3, 0, reply, &size) == 0);
    CHECK(g_msg.levels.source == 3 && g_msg.levels.gain_left == 12 && g_msg.levels.gain_right == 0 &&
          g_msg.levels.thru == 0x000E000Du);

    /* a read is limited by what is asked, by the sender's room and by the most a reply carries */
    g_msg.fill = 100000;
    CHECK(ask(&owner, 100, SOUND_RECORD_READ, 100, 8000, reply, &size) == 0 && g_msg.read_capacity == 100);
    CHECK(size == 116 && reply[0] == 100 && reply[1] == 5 && reply[2] == 6 && reply[3] == 0);
    CHECK(((uint8_t *)reply)[16] == 0x6B && ((uint8_t *)reply)[115] == 0x6B);
    CHECK(ask(&owner, 100, SOUND_RECORD_READ, 8000, 16 + 43, reply, &size) == 0 && g_msg.read_capacity == 40);
    CHECK(size == 56);
    CHECK(ask(&owner, 100, SOUND_RECORD_READ, 8000, 8000, reply, &size) == 0);
    CHECK(g_msg.read_capacity == SOUND_RECORD_DATA_BYTES && size == 16 + SOUND_RECORD_DATA_BYTES);
    CHECK(ask(&owner, 100, SOUND_RECORD_READ, 100, 15, reply, &size) == -50 && size == 0);

    CHECK(ask(&owner, 100, SOUND_RECORD_NOTIFY, 21, 0, reply, &size) == 0);
    CHECK(g_msg.notify.queue == 21 && g_msg.notify.p1 == 12 && g_msg.notify.p2 == 0x000E000Du && g_msg.notify.seen == 15);
    CHECK(ask(&owner, 200, SOUND_RECORD_NOTIFY, 22, 0, reply, &size) == -230 && g_msg.notify.queue == 21);

    /* another process: refused while the owner lives */
    g_msg.alive = 100;
    g_msg.n = 0;
    CHECK(ask(&owner, 200, SOUND_RECORD_OPEN, 0, 0, reply, &size) == -227);
    CHECK(ask(&owner, 200, SOUND_RECORD_STOP, 0, 0, reply, &size) == -230);
    CHECK(ask(&owner, 200, SOUND_RECORD_READ, 100, 8000, reply, &size) == -230 && size == 0);
    CHECK(ask(&owner, 200, SOUND_RECORD_CLOSE, 0, 0, reply, &size) == -227);
    CHECK(g_msg.n == 0 && owner == 100);
    /* the owner is gone: what it left is closed first */
    g_msg.alive = 0;
    CHECK(ask(&owner, 200, SOUND_RECORD_OPEN, 0, 0, reply, &size) == 0 && owner == 200);
    CHECK(g_msg.n == 2 && g_msg.selector[0] == SOUND_RECORD_CLOSE && g_msg.selector[1] == SOUND_RECORD_OPEN);
    CHECK(ask(&owner, 200, SOUND_RECORD_STOP, 0, 0, reply, &size) == 0);
    CHECK(ask(&owner, 200, SOUND_RECORD_CLOSE, 0, 0, reply, &size) == 0 && owner == 0);
    /* the driver's task: an owner that lives is left alone, one that is gone has its input closed */
    g_msg.n = 0;
    CHECK(!rec_message_reap(&owner) && g_msg.n == 0);
    CHECK(ask(&owner, 300, SOUND_RECORD_OPEN, 0, 0, reply, &size) == 0);
    g_msg.alive = 300;
    g_msg.n = 0;
    CHECK(!rec_message_reap(&owner) && g_msg.n == 0 && owner == 300);
    g_msg.alive = 0;
    CHECK(rec_message_reap(&owner) && owner == 0 && g_msg.n == 1 && g_msg.selector[0] == SOUND_RECORD_CLOSE);
}

/* The program word: a request from another task of the program, which need not send as the program's
 * process, is the owner's; a stranger's is not. */
static int32_t ask_as(uint32_t *owner, uint32_t sender, uint32_t program, uint32_t selector)
{
    uint32_t message[SOUND_RECORD_WORDS] = { SOUND_RECORD_MESSAGE, 0, 100, 0, 0, 0, 0 };
    static uint32_t reply[2000];
    uint32_t size = 0;

    message[1] = selector;
    message[SOUND_RECORD_PROGRAM] = program;
    return rec_message(owner, message, sender, reply, 8000, &size);
}

static void test_program_word(void)
{
    uint32_t owner = 0;

    memset(&g_msg, 0, sizeof g_msg);
    g_msg.alive = 100;
    CHECK(ask_as(&owner, 100, 100, SOUND_RECORD_OPEN) == 0 && owner == 100);
    CHECK(ask_as(&owner, 999, 100, SOUND_RECORD_READ) == 0);
    CHECK(ask_as(&owner, 999, 100, SOUND_RECORD_STOP) == 0);
    CHECK(ask_as(&owner, 999, 100, SOUND_RECORD_START) == 0);
    CHECK(ask_as(&owner, 999, 0, SOUND_RECORD_READ) == -230);
    CHECK(ask_as(&owner, 999, 55, SOUND_RECORD_STOP) == -230);
    CHECK(ask_as(&owner, 999, 55, SOUND_RECORD_OPEN) == -227);
    CHECK(ask_as(&owner, 100, 0, SOUND_RECORD_CLOSE) == 0 && owner == 0);
    /* a word that names no process: the sender owns */
    CHECK(ask_as(&owner, 999, 55, SOUND_RECORD_OPEN) == 0 && owner == 999);
}

/* An input that delivers nothing raises no interrupt: the reader is asked to look after a while. */
static void test_watch(void)
{
    uint32_t i;

    set_up();
    CHECK(rec_open(&g_rec));
    CHECK(rec_start(&g_rec));
    rec_set_notify(&g_rec, 7, 8, 9);
    for (i = 0; i < AWACS_REC_QUIET_LOOKS - 1u; i++) {
        rec_watch(&g_rec);
        rec_deliver(&g_rec);
    }
    CHECK(g_dma.notices == 0);
    rec_watch(&g_rec);
    rec_deliver(&g_rec);
    CHECK(g_dma.notices == 1 && g_dma.notice[0] == 7);
    for (i = 0; i < 2u * AWACS_REC_QUIET_LOOKS; i++) {
        rec_watch(&g_rec); /* the message has not arrived: no second one */
        rec_deliver(&g_rec);
    }
    CHECK(g_dma.notices == 1);
    rec_notify_seen(&g_rec);
    rec_stop(&g_rec);
    for (i = 0; i < 2u * AWACS_REC_QUIET_LOOKS; i++) {
        rec_watch(&g_rec);
        rec_deliver(&g_rec);
    }
    CHECK(g_dma.notices == 1); /* nothing while no recording runs */
    rec_close(&g_rec);
}

/* Every request the message handler knows must be recognised as one by the plug-ins. */
static void test_requests_are_recognised(void)
{
    static const uint32_t all[] = { SOUND_RECORD_PROBE, SOUND_RECORD_OPEN,   SOUND_RECORD_CLOSE,
                                    SOUND_RECORD_START, SOUND_RECORD_STOP,   SOUND_RECORD_READ,
                                    SOUND_RECORD_LEVELS, SOUND_RECORD_NOTIFY };
    uint32_t message[7] = { SOUND_RECORD_MESSAGE, 0, 0, 0, 0, 0, 0 }, i;

    for (i = 0; i < 8u; i++) {
        CHECK(rec_msg_is_request(all[i], message + 2));
    }
    CHECK(!rec_msg_is_request(0x73726174u /* 'srat' */, message + 2));
    message[0] = 0;
    CHECK(!rec_msg_is_request(SOUND_RECORD_OPEN, message + 2));
}

/* The reply pointer and size go into the family server's control block, only when they fit the room. */
static void test_deliver(void)
{
    uint32_t message[7] = { SOUND_RECORD_MESSAGE, SOUND_RECORD_PROBE, 0, 0, 0, 0, 0 };
    uint32_t block[32], reply[8], owner = 0;

    memset(block, 0, sizeof block);
    block[2] = 100;
    block[10] = 64;
    CHECK(rec_msg_deliver(&owner, message, block, reply) == 0 && block[26] == 0 && block[27] == 0);
    message[1] = SOUND_RECORD_OPEN;
    CHECK(rec_msg_deliver(&owner, message, block, reply) == 0 && owner == 100);
}

static void test_play_through(void)
{
    g_rec.thru = 0;
    g_dma.thru_writes = 0;
    CHECK(rec_open(&g_rec) && !g_rec.thru);
    rec_set_thru(&g_rec, 1); /* without a recording */
    CHECK(g_rec.thru == 1 && g_dma.thru_writes == 1);
    rec_set_thru(&g_rec, 1);
    CHECK(g_dma.thru_writes == 1);
    CHECK(rec_start(&g_rec));
    rec_stop(&g_rec);
    CHECK(g_rec.thru == 1); /* a recording's end does not end it */
    rec_close(&g_rec);
    CHECK(g_rec.thru == 0 && g_dma.thru_writes == 2); /* closing does, and the codec is told */
    CHECK(rec_open(&g_rec) && !g_rec.thru);
    rec_close(&g_rec);
    CHECK(g_dma.thru_writes == 2);
}

int main(void)
{
    test_refusals();
    test_stream_and_wrap();
    test_ring_overrun();
    test_late_interrupt();
    test_stop();
    test_part_buffers();
    test_cycles();
    test_notification();
    test_task_delivery();
    test_notification_change();
    test_messages();
    test_play_through();
    test_requests_are_recognised();
    test_deliver();
    test_program_word();
    test_watch();
    return g_bad;
}
