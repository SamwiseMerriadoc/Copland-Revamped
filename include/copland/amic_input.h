/*
 * amic_input.h - sound input on the Power Mac 7100 (AMIC): the register side under the recorder that the
 * AWACS / Screamer plug-in also uses (awacs_record.h). Host-tested against a model of the registers
 * (tests/unit/test_amic_input.c); not wired into a driver yet and never run on a machine or in an emulator
 * (DingusPPC has no AMIC input).
 *
 * What the registers do is read from Apple's own sound input driver for this machine (ROM and System 7.5.5)
 * and from D11E4's motherboard code, not measured. Bits whose meaning is unknown are written exactly as
 * Apple's driver writes them. Registers are bytes at offsets from AAPL,address entry 0:
 *
 *   +0x00..0x02  codec command        +0x06  status          +0x08, +0x09  buffer size (shared with output)
 *   +0x10        output control: bit 0 the output DMA runs, bits 2-1 the rate of BOTH directions
 *   +0x11        input control: bit 7 the input DMA runs, bits 5-2 a field Apple sets to 1
 *   +0x14        input DMA: bits 7, 6 buffer 1, 0 is full (write 1 to clear), bits 3, 2 their interrupt enables
 *                (bit 3 for buffer 1, bit 2 for buffer 0: by symmetry with the output register, not proven)
 *
 * The two input buffers are AAPL,address entries 1 and 2, the interrupt sources driver-ist entries 1
 * (buffer 0) and 0 (buffer 1); both lead to amic_input_isr. The DMA alternates between the buffers by itself.
 *
 * ONE CLOCK: the input never changes the rate while the output DMA runs, and the output must not change it
 * while the input records (amic_output_rate_allowed).
 *
 * The includer provides amic_hw_read, amic_hw_write, amic_hw_interrupt and amic_hw_output_register, and the
 * memory, copy, barrier and notification hooks of awacs_record.h. All codec writes are made at task level:
 * one from an interrupt could land inside another command.
 */
#ifndef COPLAND_AMIC_INPUT_H
#define COPLAND_AMIC_INPUT_H

#include "awacs_codec.h"
#include "awacs_record.h"

#define AMIC_CODEC     0x00u
#define AMIC_STATUS    0x06u
#define AMIC_SIZE_HIGH 0x08u
#define AMIC_SIZE_LOW  0x09u
#define AMIC_OUT_CTRL  0x10u
#define AMIC_IN_CTRL   0x11u
#define AMIC_IN_DMA    0x14u

#define AMIC_FRAMES_PER_BUFFER 0x400u /* what AWACS_REC_BUFFER_BYTES holds; the output uses the same */
#define AMIC_OUT_RUNS          0x01u
#define AMIC_OUT_RATE          0x06u
#define AMIC_IN_RUNS           0x80u
#define AMIC_IN_FIELD          0x3Cu
#define AMIC_IN_FIELD_APPLE    0x04u
#define AMIC_FLAG_BUFFER0      0x40u
#define AMIC_FLAG_BUFFER1      0x80u
#define AMIC_FLAGS             (AMIC_FLAG_BUFFER0 | AMIC_FLAG_BUFFER1)
#define AMIC_ENABLES           0x0Cu
#define AMIC_CODEC_WAITS       167000u /* Apple's count */
/* Input interrupts in a row with no buffer full, after which the two sources are turned off: a source that
 * keeps asking would hold the machine. */
#define AMIC_SPURIOUS_LIMIT    64u

#define AMIC_BAD_RATE (-225) /* siInvalidSampleRate */
#define AMIC_BUSY     (-227) /* siDeviceBusyErr */
#define AMIC_NO_INPUT (-230) /* siInputDeviceErr */

static uint32_t amic_hw_read(uint32_t offset);
static void amic_hw_write(uint32_t offset, uint32_t value);
static void amic_hw_interrupt(int on);              /* both input sources */
static uint32_t amic_hw_output_register(void);      /* register 1 as the output driver last set it */

static struct {
    AwacsRecorder *rec;
    uint8_t results[64];    /* stands for the DBDMA result words awacs_record.h reads */
    int started;
    int rate_changed;
    uint32_t rate_before;   /* +0x10 bits 2-1 */
    uint32_t spurious;
} s_amic;

static void amic_codec_wait(void)
{
    uint32_t n;

    for (n = 0; n < AMIC_CODEC_WAITS && (amic_hw_read(AMIC_CODEC) & 0x80u) != 0; n++) {
    }
}

/* value: address in bits 12-15, the register's bits below */
static void amic_codec_write(uint32_t value)
{
    amic_codec_wait();
    amic_hw_write(AMIC_CODEC, 0x40u);
    amic_hw_write(AMIC_CODEC + 2u, value & 0xFFu);
    amic_hw_write(AMIC_CODEC + 1u, (value >> 8) & 0xFFu);
    amic_hw_write(AMIC_CODEC, 0xC0u);
    amic_codec_wait();
}

/* Register 1 with play through and the feedback mute added to what the output driver set. To be called after
 * every call that may have made the output driver write the register, and from time to time while play through
 * is on (Apple: once a second; no timer is built yet). Without play through the output's value goes back. */
static void amic_write_mutes(void)
{
    uint32_t r = amic_hw_output_register();
    int thru = s_amic.rec->thru;

    if (thru) {
        r |= AWACS_LOOP_THROUGH;
    }
    if (awacs_feedback_mute(AWACS_FEEDBACK_AMIC, thru, amic_hw_read(AMIC_STATUS))) {
        r |= AWACS_MUTE_SPEAKER;
    }
    amic_codec_write(r);
}

/* source and gains as awacs_input_register takes them (register 0) */
static void amic_input_levels(uint32_t source, uint32_t gain_left, uint32_t gain_right)
{
    amic_codec_write(awacs_input_register(source, gain_left, gain_right));
}

/* rec: the recorder, its ring not yet open. in0, in1: AAPL,address entries 1 and 2. */
static void amic_input_init(AwacsRecorder *rec, uint8_t *in0, uint8_t *in1)
{
    s_amic.rec = rec;
    s_amic.started = 0;
    s_amic.rate_changed = 0;
    s_amic.spurious = 0;
    rec->buffer[0] = in0;
    rec->buffer[1] = in1;
    rec->physical[0] = 0; /* not used: the AMIC has fixed buffers. rec_start wants them in one run. */
    rec->physical[1] = AWACS_REC_BUFFER_BYTES;
    rec->commands = s_amic.results;
}

static int amic_input_open(void)
{
    uint32_t v;

    if (!rec_open(s_amic.rec)) {
        return 0;
    }
    v = amic_hw_read(AMIC_IN_CTRL);
    if ((v & AMIC_IN_FIELD) == 0) {
        amic_hw_write(AMIC_IN_CTRL, (v & ~AMIC_IN_FIELD) | AMIC_IN_FIELD_APPLE);
    }
    return 1;
}

static int32_t amic_input_start(uint32_t rate)
{
    uint32_t out, code, whole = rate >> 16;

    if (s_amic.rec->ring == 0) {
        return AMIC_NO_INPUT;
    }
    if (s_amic.rec->running) {
        return AMIC_BUSY;
    }
    if (whole == 22050u) {
        code = 0;
    } else if (whole == 44100u) {
        code = 4u;
    } else {
        return AMIC_BAD_RATE;
    }
    out = amic_hw_read(AMIC_OUT_CTRL);
    if ((out & AMIC_OUT_RATE) != code) {
        if ((out & AMIC_OUT_RUNS) != 0) {
            return AMIC_BAD_RATE;
        }
        s_amic.rate_before = out & AMIC_OUT_RATE;
        s_amic.rate_changed = 1;
        amic_hw_write(AMIC_OUT_CTRL, (out & ~AMIC_OUT_RATE) | code);
    }
    s_amic.spurious = 0;
    return rec_start(s_amic.rec) ? 0 : AMIC_NO_INPUT;
}

/* May the output set this rate (16.16) now? Not another one while the input records. */
static int amic_output_rate_allowed(uint32_t rate)
{
    uint32_t code = (rate >> 16) == 44100u ? 4u : 0u;

    return !s_amic.rec->running || ((rate >> 16 == 22050u || rate >> 16 == 44100u) &&
                                    (amic_hw_read(AMIC_OUT_CTRL) & AMIC_OUT_RATE) == code);
}

static void amic_input_stop(void)
{
    uint32_t out;

    rec_stop(s_amic.rec);
    if (s_amic.rate_changed) {
        out = amic_hw_read(AMIC_OUT_CTRL);
        if ((out & AMIC_OUT_RUNS) == 0) { /* the output has not started meanwhile */
            amic_hw_write(AMIC_OUT_CTRL, (out & ~AMIC_OUT_RATE) | s_amic.rate_before);
        }
        s_amic.rate_changed = 0;
    }
}

static void amic_input_close(void)
{
    amic_input_stop();
    rec_close(s_amic.rec);
}

/* Turn the full flags into result words. When the buffer expected next is not full but the other is, one was
 * missed: go on with the full one. */
static void amic_mark_full(uint32_t flags)
{
    AwacsRecorder *r = s_amic.rec;
    uint32_t i;

    if ((flags & (AMIC_FLAG_BUFFER0 << r->next)) == 0 && flags != 0) {
        r->next = 1u - r->next;
    }
    for (i = 0; i < 2u; i++) {
        if ((flags & (AMIC_FLAG_BUFFER0 << i)) != 0) {
            s_amic.results[32u * i + 15u] = (uint8_t)(AWACS_REC_DONE >> 24); /* all bytes transferred */
        }
    }
}

/* Either input source. Every write to +0x14 is the exact value wanted: an OR or AND on it would write back,
 * and so clear, a flag that came in meanwhile. */
static void amic_input_isr(void)
{
    uint32_t flags = amic_hw_read(AMIC_IN_DMA) & AMIC_FLAGS;

    if (flags == 0) {
        if (++s_amic.spurious == AMIC_SPURIOUS_LIMIT) {
            amic_hw_interrupt(0); /* the recording then gets nothing and ends with an error */
        }
        return;
    }
    s_amic.spurious = 0;
    if (!s_amic.rec->running) {
        amic_hw_write(AMIC_IN_DMA, flags); /* clear, leave the interrupts off */
        return;
    }
    amic_mark_full(flags);
    amic_hw_write(AMIC_IN_DMA, flags | AMIC_ENABLES);
    rec_isr(s_amic.rec);
}

/* ---- awacs_record.h's way to the machine ---------------------------------------------------------- */
static void rec_hw_program(uint32_t physical, uint32_t bytes)
{
    (void)physical;
    (void)bytes;
    amic_hw_write(AMIC_SIZE_HIGH, AMIC_FRAMES_PER_BUFFER >> 8);
    amic_hw_write(AMIC_SIZE_LOW, AMIC_FRAMES_PER_BUFFER & 0xFFu);
    amic_hw_write(AMIC_IN_DMA, 0xF0u);
}

/* The recorder enables buffer 0, then buffer 1: the second starts the DMA. Later calls, which hand a buffer
 * back, have nothing to do here. */
static void rec_hw_enable(uint32_t index)
{
    if (s_amic.started || index != 1u) {
        return;
    }
    s_amic.started = 1;
    amic_hw_write(AMIC_IN_DMA, AMIC_ENABLES);
    amic_hw_write(AMIC_IN_CTRL, amic_hw_read(AMIC_IN_CTRL) & 0xFCu);
    amic_hw_write(AMIC_IN_CTRL, amic_hw_read(AMIC_IN_CTRL) | AMIC_IN_RUNS);
}

static void rec_hw_stop(void)
{
    amic_mark_full(amic_hw_read(AMIC_IN_DMA) & AMIC_FLAGS); /* a buffer that filled and was not yet taken */
    amic_hw_write(AMIC_IN_DMA, 0);
    amic_hw_write(AMIC_IN_CTRL, amic_hw_read(AMIC_IN_CTRL) & ~AMIC_IN_RUNS);
    s_amic.started = 0;
}

static void rec_hw_interrupt(int on)
{
    amic_hw_interrupt(on);
}

static void rec_hw_thru(void)
{
    amic_write_mutes();
}

#endif
