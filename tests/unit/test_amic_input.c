/*
 * test_amic_input.c - sound input on the Power Mac 7100 (amic_input.h) against a model of the AMIC registers
 * as Apple's driver uses them. The model is our reading of that driver: these tests show that the code and the
 * reading agree, not that a machine behaves so. Every recorded frame carries its own number.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "amic_input.h"

#define CHECK(c)                                                             \
    do {                                                                     \
        if (!(c)) {                                                          \
            fprintf(stderr, "line %d: %s\n", __LINE__, #c);                  \
            g_bad = 1;                                                       \
        }                                                                    \
    } while (0)

#define RATE22 (22050u << 16)
#define RATE44 (44100u << 16)

static int g_bad;
static AwacsRecorder g_rec;
static uint8_t g_buffer[2][0x2000];

static struct {
    uint8_t reg[32];
    int irq_on;
    uint32_t log[64], logged; /* offset << 8 | value, the DMA registers only */
    uint32_t codec[32], codecs;
    uint32_t next_frame, filling; /* the buffer the DMA fills next */
    uint32_t output_register, notices;
    int stop_in_notify;
    uint32_t arrive_on_read; /* flags that come up right after the next read of +0x14 */
    int allocated;
} g_m;

static uint32_t amic_hw_read(uint32_t offset)
{
    uint32_t v = g_m.reg[offset];

    if (offset == AMIC_IN_DMA && g_m.arrive_on_read != 0) {
        g_m.reg[offset] |= (uint8_t)g_m.arrive_on_read;
        g_m.arrive_on_read = 0;
    }
    return v;
}

static void amic_hw_write(uint32_t offset, uint32_t value)
{
    CHECK(value <= 0xFFu);
    if (offset == AMIC_IN_DMA) {
        /* bits 4-7: writing 1 clears; bits 0-3: enables */
        g_m.reg[offset] = (uint8_t)((g_m.reg[offset] & 0xF0u & ~value) | (value & 0x0Fu));
    } else {
        g_m.reg[offset] = (uint8_t)value;
    }
    if (offset == AMIC_CODEC && value == 0xC0u) {
        if (g_m.codecs < 32u) {
            g_m.codec[g_m.codecs++] = ((uint32_t)g_m.reg[1] << 8) | g_m.reg[2];
        }
        g_m.reg[0] = 0x40u; /* done at once */
    } else if (offset > 2u && g_m.logged < 64u) {
        g_m.log[g_m.logged++] = (offset << 8) | value;
    }
}

static void amic_hw_interrupt(int on)
{
    g_m.irq_on = on;
}

static uint32_t amic_hw_output_register(void)
{
    return g_m.output_register;
}

static uint8_t *rec_hw_alloc(uint32_t bytes)
{
    g_m.allocated++;
    return malloc(bytes);
}

static void rec_hw_free(uint8_t *memory)
{
    g_m.allocated--;
    free(memory);
}

static void rec_hw_copy(const uint8_t *from, uint8_t *to, uint32_t bytes)
{
    memcpy(to, from, bytes);
}

static void rec_hw_barrier(void)
{
}

static int rec_hw_signal(void)
{
    rec_deliver(&g_rec); /* the driver's task, without the delay (test_awacs_record covers it) */
    return 1;
}

static int rec_hw_notify(uint32_t queue, uint32_t p1, uint32_t p2)
{
    CHECK(queue == 7u && p1 == 1u && p2 == 2u);
    g_m.notices++;
    if (g_m.stop_in_notify) {
        g_m.stop_in_notify = 0;
        amic_input_stop();
    }
    return 1;
}

/* The DMA fills the next buffer with numbered frames and raises its flag. */
static void fill(void)
{
    uint32_t i, frame;
    uint8_t *p = g_buffer[g_m.filling];

    if ((g_m.reg[AMIC_IN_CTRL] & AMIC_IN_RUNS) == 0) {
        return;
    }
    for (i = 0; i < AWACS_REC_BUFFER_BYTES; i += 4u) {
        frame = g_m.next_frame++;
        p[i] = (uint8_t)(frame >> 24);
        p[i + 1u] = (uint8_t)(frame >> 16);
        p[i + 2u] = (uint8_t)(frame >> 8);
        p[i + 3u] = (uint8_t)frame;
    }
    g_m.reg[AMIC_IN_DMA] |= (uint8_t)(AMIC_FLAG_BUFFER0 << g_m.filling);
    g_m.filling = 1u - g_m.filling;
}

static void interrupt(void)
{
    uint32_t r = g_m.reg[AMIC_IN_DMA];

    if (g_m.irq_on && (((r & 0x40u) != 0 && (r & 0x04u) != 0) || ((r & 0x80u) != 0 && (r & 0x08u) != 0))) {
        amic_input_isr();
    }
}

/* Reads everything; the frames must be first, first + 1, .. Returns how many. */
static uint32_t drain(uint32_t first)
{
    uint8_t out[1000];
    uint32_t got, i, frame, n = 0;

    while ((got = rec_read(&g_rec, out, sizeof out)) != 0) {
        for (i = 0; i < got; i += 4u, n++) {
            frame = ((uint32_t)out[i] << 24) | ((uint32_t)out[i + 1u] << 16) | ((uint32_t)out[i + 2u] << 8) |
                    out[i + 3u];
            CHECK(frame == first + n);
        }
    }
    return n;
}

/* The machine as D11E4's output driver leaves it: output DMA running at 22050. */
static void reset(void)
{
    if (g_rec.ring != 0) {
        amic_input_close();
    }
    memset(&g_m, 0, sizeof g_m);
    memset(&g_rec, 0, sizeof g_rec);
    g_m.reg[AMIC_OUT_CTRL] = 0x01u;
    g_m.reg[AMIC_IN_CTRL] = 0x40u | 0x03u; /* bits of unknown meaning, to see what is kept */
    g_m.output_register = 0x1000u;
    amic_input_init(&g_rec, g_buffer[0], g_buffer[1]);
    CHECK(amic_input_open());
}

static void expect_log(const uint32_t *want, uint32_t n)
{
    uint32_t i;

    CHECK(g_m.logged == n);
    for (i = 0; i < n && i < g_m.logged; i++) {
        if (g_m.log[i] != want[i]) {
            fprintf(stderr, "write %u: %04X, expected %04X\n", (unsigned)i, (unsigned)g_m.log[i], (unsigned)want[i]);
            g_bad = 1;
        }
    }
}

static void test_start_stop_writes(void)
{
    static const uint32_t start[] = { 0x0804, 0x0900, 0x14F0, 0x140C, 0x1144, 0x11C4 };
    static const uint32_t stop[] = { 0x1400, 0x1144 };

    reset();
    CHECK(g_m.reg[AMIC_IN_CTRL] == 0x47u); /* open: the field to 1, the other bits kept */
    g_m.logged = 0;
    CHECK(amic_input_start(RATE22) == 0);
    expect_log(start, 6);
    CHECK(g_m.irq_on && g_m.reg[AMIC_OUT_CTRL] == 0x01u);
    CHECK(amic_input_start(RATE22) == AMIC_BUSY);
    g_m.logged = 0;
    amic_input_stop();
    expect_log(stop, 2);
    CHECK(!g_m.irq_on && g_m.reg[AMIC_OUT_CTRL] == 0x01u);
    g_m.reg[AMIC_IN_CTRL] = 0x08u; /* a field someone else set stays */
    CHECK(amic_input_open() && g_m.reg[AMIC_IN_CTRL] == 0x08u);
    CHECK(g_m.reg[0x18] == 0); /* the output's flags are never touched */
}

static void test_rates(void)
{
    reset();
    CHECK(amic_input_start(48000u << 16) == AMIC_BAD_RATE);
    CHECK(amic_input_start(RATE44) == AMIC_BAD_RATE); /* the output runs at 22050 */
    CHECK(g_m.reg[AMIC_OUT_CTRL] == 0x01u && g_m.reg[AMIC_IN_DMA] == 0 && !g_rec.running);
    CHECK(amic_output_rate_allowed(RATE44));
    g_m.reg[AMIC_OUT_CTRL] = 0x05u; /* the output runs at 44100 */
    CHECK(amic_input_start(RATE44) == 0 && g_m.reg[AMIC_OUT_CTRL] == 0x05u);
    CHECK(amic_output_rate_allowed(RATE44) && !amic_output_rate_allowed(RATE22));
    CHECK(!amic_output_rate_allowed(29400u << 16));
    amic_input_stop();
    CHECK(amic_output_rate_allowed(RATE22));
    g_m.reg[AMIC_OUT_CTRL] = 0x00u; /* no output: the input sets the rate and puts it back */
    CHECK(amic_input_start(RATE44) == 0 && g_m.reg[AMIC_OUT_CTRL] == 0x04u);
    amic_input_stop();
    CHECK(g_m.reg[AMIC_OUT_CTRL] == 0x00u);
    CHECK(amic_input_start(RATE44) == 0);
    g_m.reg[AMIC_OUT_CTRL] = (uint8_t)(g_m.reg[AMIC_OUT_CTRL] | 0x01u); /* output started meanwhile: its rate is not changed under it */
    amic_input_stop();
    CHECK(g_m.reg[AMIC_OUT_CTRL] == 0x05u);
}

static void test_stream(void)
{
    uint32_t i, n = 0;

    reset();
    rec_set_notify(&g_rec, 7, 1, 2);
    CHECK(amic_input_start(RATE22) == 0);
    for (i = 0; i < 21u; i++) {
        fill();
        interrupt();
        CHECK((g_m.reg[AMIC_IN_DMA] & 0xF0u) == 0 && (g_m.reg[AMIC_IN_DMA] & 0x0Fu) == AMIC_ENABLES);
        n += drain(n);
    }
    CHECK(n == 21u * 1024u && g_rec.stalls == 0 && g_rec.dropped == 0);
    CHECK(g_m.notices == 1); /* one message until the reader has it */
    rec_notify_seen(&g_rec);
    fill();
    interrupt();
    CHECK(g_m.notices == 2);
    interrupt(); /* nothing pending */
    amic_input_isr();
    CHECK(drain(n) == 1024u);
}

static void test_flag_between_read_and_clear(void)
{
    reset();
    CHECK(amic_input_start(RATE22) == 0);
    fill();
    g_m.arrive_on_read = AMIC_FLAG_BUFFER1; /* the second buffer fills just after the handler has looked */
    interrupt();
    CHECK((g_m.reg[AMIC_IN_DMA] & AMIC_FLAGS) == AMIC_FLAG_BUFFER1); /* not cleared with the first */
}

static void test_overrun(void)
{
    uint32_t n;

    reset();
    CHECK(amic_input_start(RATE22) == 0);
    fill(); /* both full before the handler runs */
    fill();
    interrupt();
    CHECK(g_rec.stalls == 1 && (g_m.reg[AMIC_IN_DMA] & AMIC_FLAGS) == 0);
    CHECK(drain(0) == 2048u); /* in order */
    fill(); /* and it goes on */
    interrupt();
    CHECK(drain(2048) == 1024u);
    /* only the buffer that was not expected: one was missed, the recording does not stick */
    g_m.next_frame = 9000;
    g_m.filling = 1u - g_m.filling;
    fill();
    interrupt();
    CHECK(drain(9000) == 1024u);
    fill();
    interrupt();
    CHECK(drain(10024) == 1024u);
    /* nobody reads: the ring keeps what it has and counts the rest */
    for (n = 0; n < 12u; n++) {
        fill();
        interrupt();
    }
    CHECK(g_rec.dropped == 4u * AWACS_REC_BUFFER_BYTES);
    CHECK(drain(11048) == 8u * 1024u);
}

static void test_stop_and_late_interrupts(void)
{
    reset();
    CHECK(amic_input_start(RATE22) == 0);
    fill(); /* full, but the interrupt has not been taken */
    amic_input_stop();
    CHECK(drain(0) == 1024u); /* the stop keeps it */
    CHECK((g_m.reg[AMIC_IN_DMA] & 0x0Fu) == 0);
    amic_input_isr(); /* a late interrupt: the flag is cleared, nothing is turned on */
    CHECK(g_m.reg[AMIC_IN_DMA] == 0 && drain(1024) == 0);

    /* the stop comes from inside the interrupt (the notification) */
    reset();
    rec_set_notify(&g_rec, 7, 1, 2);
    CHECK(amic_input_start(RATE22) == 0);
    g_m.stop_in_notify = 1;
    fill();
    interrupt();
    CHECK(!g_rec.running && g_m.reg[AMIC_IN_DMA] == 0 && (g_m.reg[AMIC_IN_CTRL] & AMIC_IN_RUNS) == 0);
    CHECK(drain(0) == 1024u); /* once */

    /* started again, the buffers count from 0 */
    g_m.filling = 0;
    g_m.next_frame = 0;
    CHECK(amic_input_start(RATE22) == 0);
    fill();
    interrupt();
    CHECK(drain(0) == 1024u);
}

static void test_play_through_and_levels(void)
{
    reset();
    g_m.output_register = 0x1200u; /* the output driver has muted the headphones */
    rec_set_thru(&g_rec, 1);
    CHECK(g_m.codecs == 1 && g_m.codec[0] == 0x1240u);
    g_m.reg[AMIC_STATUS] = 0x08u; /* the condition under which Apple mutes the speaker */
    amic_write_mutes();
    CHECK(g_m.codec[1] == 0x12C0u);
    g_m.reg[AMIC_STATUS] = 0xF7u;
    amic_write_mutes();
    CHECK(g_m.codec[2] == 0x1240u);
    g_m.reg[AMIC_STATUS] = 0x08u;
    rec_set_thru(&g_rec, 0); /* off: the output driver's value goes back */
    CHECK(g_m.codec[3] == 0x1200u);
    amic_input_levels(1u /* the microphone */, 7, 7);
    CHECK(g_m.codec[4] == 0x0477u);
    rec_set_thru(&g_rec, 1);
    amic_input_close();
    CHECK(g_m.codecs == 7 && g_m.codec[6] == 0x1200u && g_rec.ring == 0 && g_m.allocated == 0);
    CHECK(amic_input_start(RATE22) == AMIC_NO_INPUT);
}

int main(void)
{
    test_start_stop_writes();
    test_rates();
    test_stream();
    test_flag_between_read_and_clear();
    test_overrun();
    test_stop_and_late_interrupts();
    test_play_through_and_levels();
    if (g_rec.ring != 0) {
        amic_input_close();
    }
    return g_bad;
}
