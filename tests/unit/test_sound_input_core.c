/*
 * test_sound_input_core.c - the Sound Input Manager core (sound_input_core.c) with a made-up system: counted
 * memory, a driver whose "microphone" is a list of frames the test puts in, and routines of a "program" that
 * can call back into the library.
 */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sound_input_core.h"

#define CHECK(c)                                                             \
    do {                                                                     \
        if (!(c)) {                                                          \
            fprintf(stderr, "line %d: %s\n", __LINE__, #c);                  \
            g_bad = 1;                                                       \
        }                                                                    \
    } while (0)

static int g_bad;
static SICore g_core;
static void *g_kept; /* the last buffer for a file */

static struct {
    int live, handles, fail_alloc;
    void *handle[16];
    uint32_t handle_bytes[16];
    /* driver */
    int opened, running, starts, stops, levels_calls;
    int32_t start_error, read_error;
    SoundRecordStart start;
    SoundRecordLevels levels;
    uint8_t queue[1 << 17];
    uint32_t queued, taken;
    uint32_t dropped, stalls; /* what the driver says it has lost */
    /* program */
    int completions, interrupts, on_completion, on_interrupt;
    SPB *again;
    uint32_t interrupt_bytes;
    int16_t peak;
    uint8_t file[1 << 21];
    uint32_t file_bytes; /* the file's mark: what is in it */
    int32_t file_error;  /* every write fails with this */
    /* the write under way */
    const uint8_t *w_data;
    uint32_t w_bytes, w_done;
    int w_pending, w_delay, w_left, w_hold;
    int not_own_task; /* a routine of the program's on the cooperative interrupt that is not ours */
    int32_t begin_error;   /* starting a write fails with this */
    uint32_t busy_slots;   /* slots whose parameter block is still under way, one bit each */
    uint32_t alloc_limit;  /* 0: none; else no buffer larger than this */
    uint32_t allocs, background_allocs;
    uint32_t file_room;  /* 0: no limit; else the file takes no byte beyond this */
    uint32_t mark, writes, short_writes, unaligned_writes, positions, waits;
    int idles, idle_feeds, idle_limit;
    uint32_t ticks;
    int clock_stands, stuck_busy;
} g;

enum { DO_NOTHING, DO_STOP, DO_CLOSE, DO_RECORD_AGAIN, DO_CLOSE_AND_RECORD, DO_FILE_AGAIN };

static void feed(int left, int right, uint32_t frames)
{
    uint8_t *p;

    while (frames-- != 0 && g.queued + 4u <= sizeof g.queue) {
        p = g.queue + g.queued;
        p[0] = (uint8_t)((uint32_t)left >> 8);
        p[1] = (uint8_t)left;
        p[2] = (uint8_t)((uint32_t)right >> 8);
        p[3] = (uint8_t)right;
        g.queued += 4u;
    }
}

void *si_host_alloc(void *context, uint32_t bytes)
{
    (void)context;
    if (g.fail_alloc || (g.alloc_limit != 0 && bytes > g.alloc_limit)) {
        return 0;
    }
    g.live++;
    g.allocs++;
    g.background_allocs += g_core.background != 0;
    if (bytes >= SI_RING_MIN) {
        return g_kept = malloc(bytes);
    }
    return malloc(bytes);
}

void si_host_release(void *context, void *memory)
{
    (void)context;
    g.live--;
    free(memory);
}

void *si_host_new_handle(void *context, const void *data, uint32_t bytes)
{
    void *m;

    (void)context;
    if (g.fail_alloc || g.handles >= 16) {
        return 0;
    }
    m = malloc(bytes);
    memcpy(m, data, bytes);
    g.handle[g.handles] = m;
    g.handle_bytes[g.handles++] = bytes;
    return m;
}

int32_t si_host_driver(void *context, int device, uint32_t selector, void *parameter, uint32_t size)
{
    SoundRecordRead *read;
    uint32_t n;

    (void)context;
    CHECK(device == 7);
    switch (selector) {
    case SOUND_RECORD_OPEN:
        CHECK(!g.opened);
        g.opened = 1;
        return 0;
    case SOUND_RECORD_CLOSE:
        CHECK(g.opened);
        g.opened = g.running = 0;
        return 0;
    case SOUND_RECORD_START:
        CHECK(g.opened && size == sizeof g.start);
        if (g.running) {
            CHECK(g.stuck_busy);
            return siDeviceBusyErr;
        }
        if (g.start_error != 0) {
            return g.start_error;
        }
        memcpy(&g.start, parameter, sizeof g.start);
        g.running = 1;
        g.starts++;
        g.queued = g.taken = 0; /* like the driver: nothing old */
        return 0;
    case SOUND_RECORD_STOP:
        g.running = 0;
        g.stops++;
        return 0;
    case SOUND_RECORD_READ:
        read = parameter;
        if (g.read_error != 0) {
            return g.read_error;
        }
        n = g.queued - g.taken;
        if (n > read->capacity) {
            n = read->capacity;
        }
        memcpy(read->buffer, g.queue + g.taken, n);
        g.taken += n;
        read->got = n;
        read->dropped = g.dropped;
        read->stalls = g.stalls;
        return 0;
    case SOUND_RECORD_LEVELS:
        memcpy(&g.levels, parameter, sizeof g.levels);
        g.levels_calls++;
        return 0;
    default:
        return siUnknownInfoType;
    }
}

static void act(int what, SPB *spb)
{
    int32_t ref = spb->inRefNum;

    switch (what) {
    case DO_STOP:
        CHECK(si_stop(&g_core, ref) == noErr);
        break;
    case DO_CLOSE:
        CHECK(si_close(&g_core, ref) == noErr);
        break;
    case DO_RECORD_AGAIN:
        CHECK(si_record(&g_core, g.again, 1) == noErr);
        break;
    case DO_FILE_AGAIN: /* the next recording into the same file, from the completion */
        if (g.completions == 1) {
            CHECK(si_record_to_file(&g_core, 3, spb, 1) == noErr);
        }
        break;
    case DO_CLOSE_AND_RECORD: /* from the completion that a close calls: both must be refused */
        CHECK(si_close(&g_core, ref) == siBadRefNum);
        CHECK(si_record(&g_core, spb, 1) == siDeviceBusyErr);
        break;
    default:
        break;
    }
}

void si_host_completion(void *context, SICompletionUPP routine, SPB *spb)
{
    (void)context;
    CHECK(routine == (void *)&g);
    CHECK(spb->error != 1);
    g.completions++;
    if (g.completions < 10 || g.on_completion != DO_RECORD_AGAIN) {
        act(g.on_completion, spb);
    }
}

void si_host_interrupt(void *context, SIInterruptUPP routine, SPB *spb, void *data, int16_t peak, uint32_t bytes)
{
    (void)context;
    CHECK(routine == (void *)&g);
    CHECK(data != 0);
    g.interrupts++;
    g.interrupt_bytes += bytes;
    g.peak = peak;
    act(g.on_interrupt, spb);
}

/* The file: a write is only started by si_host_write_begin and its bytes are taken when it ends, so a buffer
 * that was written over meanwhile shows in the file. There is no synchronous write at all; asking for the
 * mark is synchronous and must not happen on the cooperative interrupt. */
int32_t si_host_write_begin(void *context, int slot, int16_t file, const void *data, uint32_t bytes)
{
    (void)context;
    CHECK(file == 3 && slot >= 0 && slot < SI_MAX_REFS);
    CHECK(!g.w_pending && bytes != 0 && bytes <= SI_WRITE_MAX);
    if (g.begin_error != 0) {
        return g.begin_error;
    }
    g.writes++;
    g.short_writes += bytes < SI_WRITE_MIN;
    g.unaligned_writes += ((g.mark + g.file_bytes + bytes) & 511u) != 0;
    g.w_data = data;
    g.w_bytes = bytes;
    g.w_pending = 1;
    g.w_left = g.w_delay;
    return 0;
}

int si_host_write_busy(void *context, int slot)
{
    (void)context;
    return (g.busy_slots >> slot & 1u) != 0;
}

int32_t si_host_write_state(void *context, int slot, uint32_t *written)
{
    uint32_t n;

    (void)context;
    (void)slot;
    CHECK(g.w_pending);
    if (g.w_hold || g.w_left > 0) {
        g.w_left--;
        return 1;
    }
    g.w_pending = 0;
    n = g.w_bytes;
    if (g.file_error != 0) {
        *written = 0;
        return g.file_error;
    }
    if (g.file_room != 0 && g.file_bytes + n > g.file_room) {
        n = g.file_room - g.file_bytes;
    }
    CHECK(g.file_bytes + n <= sizeof g.file);
    memcpy(g.file + g.file_bytes, g.w_data, n);
    g.file_bytes += n;
    *written = n;
    return n == g.w_bytes ? 0 : -34;
}

void si_host_wait(void *context)
{
    (void)context;
    CHECK(g_core.background == 0); /* the cooperative interrupt is never held up */
    CHECK(++g.waits < 100000u);
    g.ticks++;
}

int si_host_own_task(void *context)
{
    (void)context;
    return !g.not_own_task;
}

uint32_t si_host_file_position(void *context, int16_t file)
{
    (void)context;
    CHECK(file == 3 && g_core.background == 0);
    g.positions++;
    return g.file_bytes + g.mark;
}

int si_host_idle(void *context)
{
    (void)context;
    if (g.idle_feeds != 0) {
        g.idle_feeds--;
        feed(1000, -1000, 300);
    }
    g.ticks += g.clock_stands ? 0u : 1u;
    return ++g.idles >= g.idle_limit;
}

uint32_t si_host_ticks(void *context)
{
    (void)context;
    return g.ticks;
}

int si_host_program(void *context, SIProgram *program)
{
    (void)context;
    program->high = 1;
    program->low = 0;
    return 1;
}

int si_host_runs(void *context, const SIProgram *program)
{
    (void)context;
    return program->high == 1;
}

void si_host_lost(void *context)
{
    (void)context;
    g_bad = 1; /* no program ends in these tests (test_sound_input_copland has those) */
}

/* ---- helpers --------------------------------------------------------------------------------------------- */
static const uint8_t mic_name[] = "\010Built-in";

static void fresh(int with_device)
{
    int i;

    for (i = 0; i < g.handles; i++) {
        free(g.handle[i]);
    }
    memset(&g, 0, sizeof g);
    g.idle_limit = 100;
    si_init(&g_core, 0);
    if (with_device) {
        CHECK(si_add_device(&g_core, mic_name, 7) == 0);
    }
}

static int32_t open_writer(void)
{
    int32_t ref = 0;

    CHECK(si_open(&g_core, 0, siWritePermission, &ref) == noErr);
    CHECK(ref > 0);
    return ref;
}

static void mono8_of(int32_t ref);

static void set16(int32_t ref, uint32_t selector, int16_t v)
{
    CHECK(si_set_info(&g_core, ref, selector, &v) == noErr);
}

static void set32(int32_t ref, uint32_t selector, uint32_t v)
{
    CHECK(si_set_info(&g_core, ref, selector, &v) == noErr);
}

static int get16(int32_t ref, uint32_t selector)
{
    int16_t v[2] = { -99, -99 };

    CHECK(si_get_info(&g_core, ref, selector, v) == noErr);
    return v[0];
}

static void make_spb(SPB *spb, int32_t ref, uint8_t *buffer, uint32_t bytes)
{
    memset(spb, 0, sizeof *spb);
    spb->inRefNum = ref;
    spb->bufferPtr = buffer;
    spb->bufferLength = bytes;
}

static void mono8_of(int32_t ref)
{
    set16(ref, siNumberChannels, 1);
    set16(ref, siSampleSize, 8);
}

/* 22050 Hz, stereo, 16 bit: four bytes a frame, nothing converted. */
static int32_t stereo16(void)
{
    int32_t ref = open_writer();

    set16(ref, siNumberChannels, 2);
    set16(ref, siSampleSize, 16);
    return ref;
}

/* ---- tests ------------------------------------------------------------------------------------------------ */
/* checked when compiled: a constant CHECK() is C4127 under MSVC /W4 /WX */
typedef char spb_layout_buffer[(offsetof(SPB, bufferPtr) == 16) ? 1 : -1];
typedef char spb_layout_error[(offsetof(SPB, error) == 16 + 3 * sizeof(void *) + 4) ? 1 : -1];
typedef char spb_layout_unused[(offsetof(SPB, unused1) == offsetof(SPB, error) + 2) ? 1 : -1];

static void test_no_device(void)
{
    SPB spb;
    uint8_t name[64] = { 0 }, buffer[16];
    void *icon = 0;
    int32_t ref = 0, v = 10;
    int16_t w = 0;

    fresh(0);
    make_spb(&spb, 257, buffer, sizeof buffer);
    CHECK(si_version(&g_core) == 0x01048000u);
    CHECK(si_get_indexed(&g_core, 1, name, &icon) == siBadSoundInDevice);
    CHECK(si_open(&g_core, 0, siWritePermission, &ref) == SI_R1_OPEN_NO_DEVICE);
    CHECK(si_get_default(&g_core, name) == SI_R1_DEFAULT_DEVICE);
    CHECK(si_set_default(&g_core, mic_name) == SI_R1_DEFAULT_DEVICE);
    spb.inRefNum = 257;
    spb.error = 0x5A5A;
    CHECK(si_record(&g_core, &spb, 0) == badUnitErr);
    CHECK(spb.error == 0x5A5A);
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == badUnitErr);
    CHECK(si_close(&g_core, 257) == siBadRefNum);
    CHECK(si_pause(&g_core, 257) == badUnitErr);
    CHECK(si_resume(&g_core, 257) == badUnitErr);
    CHECK(si_stop(&g_core, 257) == badUnitErr);
    CHECK(si_status(&g_core, 257, &w, 0, 0, 0, 0, 0) == badUnitErr);
    CHECK(si_get_info(&g_core, 257, siSampleRate, &v) == badUnitErr);
    CHECK(si_set_info(&g_core, 257, siSampleRate, &v) == badUnitErr);
    CHECK(si_ms_to_bytes(&g_core, 257, &v) == badUnitErr);
    CHECK(si_bytes_to_ms(&g_core, 257, &v) == badUnitErr);
    CHECK(v == 10 && g.completions == 0 && g.live == 0);
}

static void test_devices(void)
{
    static const uint8_t other[] = "\005Other", upper[] = "\010BUILT-IN", nobody[] = "\004none";
    uint8_t name[64] = { 0 };
    int32_t ref, ref2 = 0, reader[4] = { 0 };
    int i;

    fresh(1);
    CHECK(si_sign_in(&g_core, -5, other) == noErr);
    CHECK(si_sign_in(&g_core, -6, other) == siBadDeviceName);
    CHECK(si_sign_in(&g_core, -6, 0) == paramErr);
    {
        void *icon = 0;

        CHECK(si_get_indexed(&g_core, 1, name, &icon) == noErr && memcmp(name, mic_name, 9) == 0);
        CHECK(icon == g.handle[0] && g.handle_bytes[0] == 256);
    }
    CHECK(si_get_indexed(&g_core, 2, name, 0) == noErr && memcmp(name, other, 6) == 0);
    CHECK(si_get_indexed(&g_core, 3, name, 0) == siBadSoundInDevice);
    CHECK(si_get_indexed(&g_core, 0, name, 0) == siBadSoundInDevice);
    CHECK(si_open(&g_core, other, siWritePermission, &ref2) == siBadSoundInDevice); /* no driver behind it */
    CHECK(si_open(&g_core, nobody, siWritePermission, &ref2) == siBadDeviceName);
    CHECK(si_open(&g_core, 0, 2, &ref2) == paramErr);
    CHECK(si_set_default(&g_core, other) == noErr);
    CHECK(si_get_default(&g_core, name) == noErr && memcmp(name, other, 6) == 0);
    CHECK(si_set_default(&g_core, nobody) == siBadDeviceName);
    CHECK(si_set_default(&g_core, upper) == noErr); /* names without case */
    ref = open_writer();
    CHECK(si_open(&g_core, upper, siWritePermission, &ref2) == permErr);
    for (i = 0; i < 3; i++) {
        CHECK(si_open(&g_core, mic_name, siReadPermission, &reader[i]) == noErr);
        CHECK(reader[i] != ref);
    }
    CHECK(si_open(&g_core, mic_name, siReadPermission, &reader[3]) == siDeviceBusyErr);
    CHECK(si_set_default(&g_core, other) == noErr);
    CHECK(si_sign_out(&g_core, -5) == noErr);
    CHECK(si_get_default(&g_core, name) == noErr && memcmp(name, mic_name, 9) == 0); /* the default left */
    CHECK(si_sign_out(&g_core, -5) == siBadSoundInDevice);
    CHECK(si_close(&g_core, ref) == noErr);
    CHECK(si_close(&g_core, ref) == siBadRefNum);
    CHECK(si_close(&g_core, 0) == siBadRefNum);
    CHECK(si_close(&g_core, -1) == siBadRefNum);
    ref2 = open_writer();
    CHECK(ref2 != ref); /* a closed number does not come back at once */
    CHECK(si_stop(&g_core, ref) == badUnitErr);
    CHECK(si_close(&g_core, ref2) == noErr);
    for (i = 0; i < 3; i++) {
        CHECK(si_close(&g_core, reader[i]) == noErr);
    }
    CHECK(g.live == 0 && !g.opened);
    g.fail_alloc = 1;
    CHECK(si_open(&g_core, 0, siWritePermission, &ref2) == memFullErr);
    g.fail_alloc = 0;
    CHECK(!g.opened);
}

static void test_info(void)
{
    static const uint8_t names[] = "\000\003\012Microphone\002CD\007Line In";
    int32_t ref, reader = 0;
    uint32_t v32 = 0, pair[2], rates[3];
    int16_t list[5] = { 0 }, two[2], sizes[2];
    void *handle;
    uint8_t name[64] = { 0 };

    fresh(1);
    ref = open_writer();
    /* what 7.5.5 answers on a freshly opened device (measured) */
    CHECK(get16(ref, siNumberChannels) == 2 && get16(ref, siSampleSize) == 16);
    CHECK(si_get_info(&g_core, ref, siSampleRate, &v32) == noErr && v32 == 0x56220000u);
    CHECK(si_get_info(&g_core, ref, siInputGain, &v32) == noErr && v32 == 0x10000u);
    CHECK(get16(ref, siContinuous) == 0 && get16(ref, siLevelMeterOnOff) == 0);
    CHECK(si_get_info(&g_core, ref, siAGCOnOff, &v32) == siUnknownInfoType);
    v32 = 1000;
    {
        int32_t v = 1000;

        CHECK(si_ms_to_bytes(&g_core, ref, &v) == noErr && v == 0x15888);
        v = 1000;
        CHECK(si_bytes_to_ms(&g_core, ref, &v) == noErr && v == 11);
    }
    CHECK(get16(ref, siChannelAvailable) == 2 && get16(ref, siInputSource) == 1);
    CHECK(get16(ref, siAsync) == 1 && get16(ref, siDeviceConnected) == 0 && get16(ref, siPlayThruOnOff) == 0);
    CHECK(get16(ref, siHardwareBusy) == 0 && get16(ref, siCompressionFactor) == 1);
    CHECK(si_get_info(&g_core, ref, siDeviceBufferInfo, &v32) == noErr && v32 == 4096);
    CHECK(si_get_info(&g_core, ref, siCompressionType, &v32) == noErr && v32 == siNoCompression);
    CHECK(si_get_info(&g_core, ref, siDeviceName, name) == noErr && memcmp(name, mic_name, 9) == 0);
    CHECK(si_get_info(&g_core, ref, siSampleRateAvailable, list) == noErr && list[0] == 3);
    memcpy(&handle, (uint8_t *)list + 2, sizeof handle);
    CHECK(g.handles == 1 && handle == g.handle[0] && g.handle_bytes[0] == 12);
    memcpy(rates, g.handle[0], 12);
    CHECK(rates[0] == 0xAC440000u && rates[1] == 0x56220000u && rates[2] == 0x2B110000u);
    CHECK(si_get_info(&g_core, ref, siSampleSizeAvailable, list) == noErr && list[0] == 2);
    memcpy(sizes, g.handle[1], 4);
    CHECK(sizes[0] == 8 && sizes[1] == 16);
    CHECK(si_get_info(&g_core, ref, siInputSourceNames, &handle) == noErr);
    CHECK(g.handle_bytes[2] == sizeof names - 1 && memcmp(g.handle[2], names, sizeof names - 1) == 0);
    CHECK(si_get_info(&g_core, ref, siAsync + 1, &v32) == siUnknownInfoType);
    CHECK(si_get_info(&g_core, ref, siSampleRate, 0) == paramErr);

    two[0] = 3;
    CHECK(si_set_info(&g_core, ref, siNumberChannels, two) == notEnoughHardwareErr);
    two[0] = 12;
    CHECK(si_set_info(&g_core, ref, siSampleSize, two) == siInvalidSampleSize);
    v32 = 48000u << 16;
    CHECK(si_set_info(&g_core, ref, siSampleRate, &v32) == siInvalidSampleRate);
    v32 = siBetterQuality;
    CHECK(si_set_info(&g_core, ref, siRecordingQuality, &v32) == siUnknownQuality);
    v32 = SI_FOURCC('M', 'A', 'C', '3');
    CHECK(si_set_info(&g_core, ref, siCompressionType, &v32) == siInvalidCompression);
    two[0] = 8;
    CHECK(si_set_info(&g_core, ref, siPlayThruOnOff, two) == paramErr);
    two[0] = -1;
    CHECK(si_set_info(&g_core, ref, siPlayThruOnOff, two) == paramErr);
    two[0] = 4;
    CHECK(si_set_info(&g_core, ref, siInputSource, two) == paramErr);
    CHECK(si_set_info(&g_core, ref, siDeviceName, two) == siUnknownInfoType);
    CHECK(get16(ref, siNumberChannels) == 2 && get16(ref, siSampleSize) == 16);

    mono8_of(ref);
    set32(ref, siRecordingQuality, siCDQuality);
    CHECK(get16(ref, siNumberChannels) == 2 && get16(ref, siSampleSize) == 16);
    CHECK(si_get_info(&g_core, ref, siSampleRate, &v32) == noErr && v32 == (44100u << 16));
    set16(ref, siInputSource, 3);
    CHECK(g.levels.source == 3 && g.levels.gain_left == 8 && g.levels.gain_right == 8);
    set32(ref, siInputGain, 0x8000);
    CHECK(g.levels.gain_left == 0 && g.levels.gain_right == 0);
    pair[0] = 0x18000;
    pair[1] = 0x10000;
    CHECK(si_set_info(&g_core, ref, siStereoInputGain, pair) == noErr);
    CHECK(g.levels.gain_left == 15 && g.levels.gain_right == 8);
    CHECK(si_get_info(&g_core, ref, siInputGain, &v32) == noErr && v32 == 0x14000);
    pair[0] = pair[1] = 0;
    CHECK(si_get_info(&g_core, ref, siStereoInputGain, pair) == noErr && pair[0] == 0x18000 && pair[1] == 0x10000);
    v32 = 0x18001;
    CHECK(si_set_info(&g_core, ref, siInputGain, &v32) == paramErr);
    v32 = 0x7FFF;
    CHECK(si_set_info(&g_core, ref, siInputGain, &v32) == paramErr);
    CHECK(g.levels_calls == 3); /* a refused value sends nothing */

    CHECK(si_open(&g_core, 0, siReadPermission, &reader) == noErr);
    two[0] = 1;
    CHECK(si_set_info(&g_core, reader, siNumberChannels, two) == permErr);
    CHECK(si_close(&g_core, reader) == noErr);
    CHECK(si_close(&g_core, ref) == noErr);
}

/* 'plth': off to start with, works with no recording, stays through a change of source, goes with a start,
 * and is off again once the device is closed. */
static void test_play_through(void)
{
    int32_t ref = 0, again = 0;
    static uint8_t buffer[64];
    SPB spb;

    fresh(1);
    CHECK(si_open(&g_core, 0, siWritePermission, &ref) == noErr);
    CHECK(get16(ref, siPlayThruOnOff) == 0);
    set16(ref, siPlayThruOnOff, 5);
    CHECK(g.levels_calls == 1 && g.levels.thru == 5 && g.levels.source == 1 && !g.running);
    CHECK(get16(ref, siPlayThruOnOff) == 5);
    set16(ref, siInputSource, 3);
    CHECK(g.levels.source == 3 && g.levels.thru == 5);
    memset(&spb, 0, sizeof spb);
    spb.inRefNum = ref;
    spb.bufferPtr = buffer;
    spb.bufferLength = sizeof buffer;
    CHECK(si_record(&g_core, &spb, 1) == noErr && g.start.levels.thru == 5);
    CHECK(si_stop(&g_core, ref) == noErr && get16(ref, siPlayThruOnOff) == 5);
    set16(ref, siPlayThruOnOff, 0);
    CHECK(g.levels.thru == 0);
    set16(ref, siPlayThruOnOff, 7);
    CHECK(si_close(&g_core, ref) == noErr);
    CHECK(si_open(&g_core, 0, siWritePermission, &again) == noErr);
    CHECK(get16(again, siPlayThruOnOff) == 0);
    set16(again, siInputSource, 2);
    CHECK(g.levels.thru == 0);
    CHECK(si_close(&g_core, again) == noErr);
}

static void test_time_and_size(void)
{
    int32_t ref, v;

    fresh(1);
    ref = open_writer();
    mono8_of(ref); /* 22050 Hz mono 8 bit */
    v = 1000;
    CHECK(si_ms_to_bytes(&g_core, ref, &v) == noErr && v == 22050);
    CHECK(si_bytes_to_ms(&g_core, ref, &v) == noErr && v == 1000);
    v = 1;
    CHECK(si_ms_to_bytes(&g_core, ref, &v) == noErr && v == 22);
    set32(ref, siRecordingQuality, siCDQuality);
    v = 999;
    CHECK(si_ms_to_bytes(&g_core, ref, &v) == noErr && v == 176220); /* whole frames */
    v = 176400 * 3 + 176399;
    CHECK(si_bytes_to_ms(&g_core, ref, &v) == noErr && v == 3999);
    v = 0x7FFFFFFF;
    CHECK(si_ms_to_bytes(&g_core, ref, &v) == noErr && v == 0x7FFFFFFC);
    v = 0;
    CHECK(si_ms_to_bytes(&g_core, ref, &v) == noErr && v == 0);
    v = -1;
    CHECK(si_ms_to_bytes(&g_core, ref, &v) == paramErr);
    CHECK(si_bytes_to_ms(&g_core, ref, 0) == paramErr);
    CHECK(si_close(&g_core, ref) == noErr);
}

static void test_formats(void)
{
    static const uint8_t raw[16] = { 0x80, 0x00, 0x80, 0x00,   0x7F, 0xFF, 0x7F, 0xFF,
                                     0x7F, 0xFF, 0x80, 0x00,   0xFF, 0xFF, 0xFF, 0xFF };
    static const uint8_t mono16[8] = { 0x80, 0x00, 0x7F, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    static const uint8_t mono8[4] = { 0x00, 0xFF, 0x7F, 0x7F };
    static const uint8_t mono8twos[4] = { 0x80, 0x7F, 0xFF, 0xFF };
    static const uint8_t stereo8[8] = { 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x00, 0x7F, 0x7F };
    uint8_t s[16];
    int peak;

#define CONVERT(channels, size, twos, want)                                  \
    do {                                                                     \
        memcpy(s, raw, sizeof raw);                                          \
        peak = 0;                                                            \
        CHECK(si_frames_to_output(s, 4, channels, size, twos, &peak) == sizeof want); \
        CHECK(memcmp(s, want, sizeof want) == 0);                            \
        CHECK(peak == 32768);                                                \
    } while (0)

    CONVERT(2, 16, 0, raw);
    CONVERT(1, 16, 0, mono16);
    CONVERT(1, 8, 0, mono8);
    CONVERT(1, 8, 1, mono8twos);
    CONVERT(2, 8, 0, stereo8);
}

static void test_synchronous(void)
{
    static uint8_t buffer[9000];
    SPB spb;
    int32_t ref;
    uint32_t i;

    fresh(1);
    ref = stereo16();
    make_spb(&spb, ref, buffer, 8000);
    buffer[8000] = 0x5A;
    g.idle_feeds = 20;
    g.interrupts = 0;
    CHECK(si_record(&g_core, &spb, 0) == noErr);
    CHECK(spb.error == noErr && spb.count == 8000 && spb.milliseconds == 90);
    for (i = 0; i < 8000; i += 4) {
        CHECK(buffer[i] == 0x03 && buffer[i + 1] == 0xE8 && buffer[i + 2] == 0xFC && buffer[i + 3] == 0x18);
    }
    CHECK(buffer[8000] == 0x5A);
    CHECK(g.starts == 1 && g.stops == 1 && !g.running && g.completions == 0);
    CHECK(g.start.rate == (22050u << 16) && g.start.levels.source == 1 && g.start.levels.gain_left == 8);
    /* nothing arrives and the host gives up */
    make_spb(&spb, ref, buffer, 8000);
    g.idles = 0;
    g.idle_limit = 5;
    g.idle_feeds = 0;
    CHECK(si_record(&g_core, &spb, 0) == abortErr && spb.count == 0 && g.idles == 5);
    CHECK(si_close(&g_core, ref) == noErr && g.live == 0);
}

static void test_refused(void)
{
    uint8_t buffer[64];
    SPB spb;
    int32_t ref, reader = 0;
    static const int32_t bad[4] = {0, -1, 0x12345678, 257 + 0x7F00};
    int16_t status, expected;
    int i;

    fresh(1);
    ref = stereo16();
    CHECK(si_record(&g_core, 0, 1) == paramErr);
    make_spb(&spb, ref, 0, 0);
    CHECK(si_record(&g_core, &spb, 1) == siNoBufferSpecified && spb.error == siNoBufferSpecified);
    make_spb(&spb, ref, buffer, 0);
    CHECK(si_record(&g_core, &spb, 1) == siNoBufferSpecified);
    CHECK(si_open(&g_core, 0, siReadPermission, &reader) == noErr);
    make_spb(&spb, reader, buffer, 64);
    CHECK(si_record(&g_core, &spb, 1) == permErr && spb.error == permErr);
    make_spb(&spb, ref, buffer, 64);
    spb.completionRoutine = (void *)&g;
    g.start_error = siInvalidSampleRate;
    spb.count = 64;
    spb.milliseconds = 5;
    CHECK(si_record(&g_core, &spb, 1) == siInvalidSampleRate && spb.error == siInvalidSampleRate);
    CHECK(g.completions == 0 && g.stops == 0 && spb.count == 64 && spb.milliseconds == 5);
    CHECK(si_record(&g_core, &spb, 0) == siInvalidSampleRate && spb.count == 64);
    g.start_error = 0;
    /* bad reference numbers, as 7.5.5 answers them: nothing of the block is written, no completion routine */
    for (i = 0; i < 4; i++) {
        make_spb(&spb, bad[i], buffer, 64);
        spb.completionRoutine = (void *)&g;
        spb.count = 64;
        spb.milliseconds = 5;
        spb.error = 0x5A5A;
        expected = (int16_t)(bad[i] == 0 ? siDeviceBusyErr : badUnitErr);
        CHECK(si_record(&g_core, &spb, i & 1) == expected);
        CHECK(spb.count == 64 && spb.milliseconds == 5 && spb.error == 0x5A5A && g.completions == 0);
        CHECK(si_close(&g_core, bad[i]) == siBadRefNum && si_stop(&g_core, bad[i]) == badUnitErr);
        CHECK(si_record_to_file(&g_core, 0, &spb, 0) == rfNumErr && spb.error == 0x5A5A && spb.count == 64);
        status = 1;
        CHECK(si_status(&g_core, bad[i], &status, 0, 0, 0, 0, 0) == badUnitErr && status == badUnitErr);
    }
    CHECK(si_close(&g_core, reader) == noErr);
    CHECK(si_close(&g_core, ref) == noErr && g.live == 0);
}

static void test_asynchronous(void)
{
    static uint8_t buffer[4096];
    SPB spb;
    int32_t ref;
    int16_t status = 9, meter = 9;
    uint32_t total = 9, done = 9, total_ms = 9, ms = 9;
    int16_t two[2];

    fresh(1);
    ref = stereo16();
    set16(ref, siLevelMeterOnOff, 1);
    make_spb(&spb, ref, buffer, sizeof buffer);
    spb.count = 100000; /* more than the buffer: the buffer is the limit */
    spb.completionRoutine = (void *)&g;
    CHECK(si_record(&g_core, &spb, 1) == noErr && spb.error == 1);
    CHECK(si_record(&g_core, &spb, 1) == siDeviceBusyErr);
    spb.error = 1;
    two[0] = 1;
    CHECK(si_set_info(&g_core, ref, siNumberChannels, two) == siDeviceBusyErr);
    CHECK(get16(ref, siHardwareBusy) == 1);
    feed(16384, -100, 256);
    CHECK(si_status(&g_core, ref, &status, &meter, &total, &done, &total_ms, &ms) == noErr);
    CHECK(status == 1 && meter == 128 && total == 4096 && done == 1024 && total_ms == 46 && ms == 11); /* bytes */
    CHECK(si_get_info(&g_core, ref, siLevelMeterOnOff, two) == noErr && two[0] == 1 && two[1] == 128);
    CHECK(g.completions == 0);
    feed(-32768, 0, 5000);
    si_pump(&g_core);
    CHECK(g.completions == 1 && spb.error == noErr && spb.count == 4096 && spb.milliseconds == 46);
    si_pump(&g_core);
    CHECK(si_status(&g_core, ref, &status, &meter, &total, &done, 0, 0) == noErr);
    CHECK(status == noErr && meter == 0 && done == 4096);
    CHECK(si_stop(&g_core, ref) == noErr);
    CHECK(g.completions == 1 && g.stops == 1);
    /* by milliseconds */
    make_spb(&spb, ref, buffer, sizeof buffer);
    spb.milliseconds = 10;
    CHECK(si_record(&g_core, &spb, 1) == noErr);
    feed(1, 1, 1000);
    si_pump(&g_core);
    CHECK(spb.error == noErr && spb.count == 880 && g.completions == 1); /* no completion routine given */
    CHECK(si_close(&g_core, ref) == noErr && g.live == 0);
}

/* Feeds frames whose two channels both count up from *next: what a ring holds can be checked sample by sample. */
static void feed_count(uint32_t *next, uint32_t frames)
{
    while (frames-- != 0) {
        feed((int16_t)*next, (int16_t)*next, 1);
        (*next)++;
    }
}

static uint32_t sample(const uint8_t *ring, uint32_t size, uint32_t at)
{
    at = at * 2u % size;
    return (uint32_t)ring[at] << 8 | ring[at + 1u];
}

static void test_ring(void)
{
    static uint8_t ring[1024];
    SPB spb;
    int32_t ref;
    uint32_t next = 0, done = 0, i;
    int16_t status = 9;
    int turn;

    fresh(1);
    ref = open_writer();
    set16(ref, siNumberChannels, 1);
    set16(ref, siSampleSize, 16);
    make_spb(&spb, ref, 0, sizeof ring);
    CHECK(si_record_ring(&g_core, &spb) == siNoBufferSpecified);
    make_spb(&spb, ref, ring, sizeof ring);
    CHECK(si_record_ring(&g_core, &spb) == noErr);
    /* round the ring several times, as long as it is emptied; no end of its own */
    for (turn = 0; turn < 10; turn++) {
        feed_count(&next, 300);
        si_pump(&g_core);
        CHECK(si_status(&g_core, ref, &status, 0, 0, &done, 0, 0) == noErr && status == 1 && done == next * 2u);
        for (i = next - 300u; i < next; i++) {
            CHECK(sample(ring, sizeof ring, i) == (i & 0xFFFFu));
        }
        CHECK(si_ring_take(&g_core, ref, 600) == noErr);
    }
    /* not emptied: it ends with what fits, and nothing that was not taken is written over */
    feed_count(&next, 400);
    si_pump(&g_core);
    feed_count(&next, 400);
    si_pump(&g_core);
    CHECK(si_status(&g_core, ref, &status, 0, 0, &done, 0, 0) == noErr && status == SI_OVERFLOW_ERR);
    CHECK(done == (3000u + 400u) * 2u && spb.error == SI_OVERFLOW_ERR && spb.count == done);
    for (i = 3000; i < done / 2u; i++) {
        CHECK(sample(ring, sizeof ring, i) == (i & 0xFFFFu));
    }
    /* sound the driver lost ends it too, before anything after the gap is taken */
    for (turn = 0; turn < 2; turn++) {
        g.dropped = g.stalls = 0;
        make_spb(&spb, ref, ring, sizeof ring);
        CHECK(si_record_ring(&g_core, &spb) == noErr);
        next = 0;
        feed_count(&next, 100);
        si_pump(&g_core);
        if (turn == 0) {
            g.dropped = 4096;
        } else {
            g.stalls = 1;
        }
        feed_count(&next, 100);
        si_pump(&g_core);
        CHECK(spb.error == SI_OVERFLOW_ERR && spb.count == 200);
    }
    g.dropped = g.stalls = 0;
    /* its own end, a pause, a stop */
    make_spb(&spb, ref, ring, sizeof ring);
    spb.count = 5000;
    CHECK(si_record_ring(&g_core, &spb) == noErr);
    for (turn = 0; turn < 20; turn++) {
        feed_count(&next, 200);
        si_pump(&g_core);
        CHECK(si_ring_take(&g_core, ref, 100000) == noErr); /* no more than there is */
    }
    CHECK(spb.error == noErr && spb.count == 5000);
    make_spb(&spb, ref, ring, sizeof ring);
    CHECK(si_record_ring(&g_core, &spb) == noErr);
    feed_count(&next, 10);
    CHECK(si_pause(&g_core, ref) == noErr);
    g.dropped = 4096; /* lost while nothing is wanted */
    feed_count(&next, 10);
    si_pump(&g_core);
    CHECK(si_resume(&g_core, ref) == noErr);
    feed_count(&next, 10);
    si_pump(&g_core);
    CHECK(si_status(&g_core, ref, &status, 0, 0, &done, 0, 0) == noErr && status == 1 && done == 40);
    CHECK(si_stop(&g_core, ref) == noErr && spb.count == 40);
    CHECK(si_ring_take(&g_core, -1, 1) != noErr);
}

static void test_pause_and_stop(void)
{
    static uint8_t buffer[4096];
    SPB spb;
    int32_t ref;
    int16_t status = 0;

    fresh(1);
    ref = stereo16();
    CHECK(si_pause(&g_core, ref) == noErr && si_resume(&g_core, ref) == noErr && si_stop(&g_core, ref) == noErr);
    make_spb(&spb, ref, buffer, sizeof buffer);
    spb.completionRoutine = (void *)&g;
    CHECK(si_record(&g_core, &spb, 1) == noErr);
    feed(0x0101, 0x0101, 100);
    CHECK(si_pause(&g_core, ref) == noErr); /* what came before the pause is kept */
    feed(0x0202, 0x0202, 100);
    si_pump(&g_core);
    feed(0x0303, 0x0303, 100);
    CHECK(si_status(&g_core, ref, &status, 0, 0, 0, 0, 0) == noErr && status == 1);
    feed(0x0404, 0x0404, 100);
    CHECK(si_resume(&g_core, ref) == noErr);
    feed(0x0505, 0x0505, 100);
    CHECK(si_stop(&g_core, ref) == noErr); /* takes what is there, then ends */
    CHECK(g.completions == 1 && spb.error == abortErr && spb.count == 800);
    CHECK(buffer[0] == 1 && buffer[399] == 1 && buffer[400] == 5 && buffer[799] == 5 && buffer[800] == 0);
    CHECK(si_status(&g_core, ref, &status, 0, 0, 0, 0, 0) == noErr && status == abortErr);
    CHECK(si_stop(&g_core, ref) == noErr && g.completions == 1);
    /* stopped while paused */
    make_spb(&spb, ref, buffer, sizeof buffer);
    spb.completionRoutine = (void *)&g;
    CHECK(si_record(&g_core, &spb, 1) == noErr);
    CHECK(si_pause(&g_core, ref) == noErr);
    feed(7, 7, 100);
    CHECK(si_stop(&g_core, ref) == noErr && spb.count == 0 && g.completions == 2 && !g.running);
    /* a stop whose last look fills the buffer ends as full */
    make_spb(&spb, ref, buffer, 40);
    spb.completionRoutine = (void *)&g;
    CHECK(si_record(&g_core, &spb, 1) == noErr);
    feed(7, 7, 100);
    CHECK(si_stop(&g_core, ref) == noErr && spb.count == 40 && spb.error == noErr && g.completions == 3);
    CHECK(si_close(&g_core, ref) == noErr && g.live == 0);
}

static void test_close_while_recording(void)
{
    static uint8_t buffer[4096];
    SPB spb;
    int32_t ref;

    fresh(1);
    ref = stereo16();
    make_spb(&spb, ref, buffer, sizeof buffer);
    spb.completionRoutine = (void *)&g;
    g.on_completion = DO_CLOSE_AND_RECORD;
    CHECK(si_record(&g_core, &spb, 1) == noErr);
    feed(1, 1, 10);
    CHECK(si_close(&g_core, ref) == noErr);
    CHECK(g.completions == 1 && !g.running && !g.opened && g.live == 0);
    CHECK(g.starts == 1);
    /* closed by the completion routine of a full buffer */
    ref = stereo16();
    make_spb(&spb, ref, buffer, 400);
    spb.completionRoutine = (void *)&g;
    g.on_completion = DO_CLOSE;
    CHECK(si_record(&g_core, &spb, 1) == noErr);
    feed(1, 1, 500);
    si_pump(&g_core);
    CHECK(g.completions == 2 && !g.opened && g.live == 0 && spb.count == 400);
}

static void test_calls_from_inside(void)
{
    static uint8_t buffer[8192], second[400];
    SPB spb, next;
    int32_t ref;
    int i;

    fresh(1);
    ref = stereo16();
    /* stop inside the interrupt routine, with more data waiting */
    make_spb(&spb, ref, buffer, sizeof buffer);
    spb.completionRoutine = (void *)&g;
    spb.interruptRoutine = (void *)&g;
    g.on_interrupt = DO_STOP;
    CHECK(si_record(&g_core, &spb, 1) == noErr);
    feed(300, -400, 1500);
    si_pump(&g_core);
    CHECK(g.interrupts == 1 && g.completions == 1 && g.stops == 1 && g.peak == 400);
    CHECK(spb.error == abortErr && spb.count == SI_STAGE_BYTES);
    si_pump(&g_core);
    CHECK(g.interrupts == 1 && g.completions == 1);
    /* close inside the interrupt routine, no buffer of its own */
    make_spb(&spb, ref, 0, 0);
    spb.completionRoutine = (void *)&g;
    spb.interruptRoutine = (void *)&g;
    g.on_interrupt = DO_CLOSE;
    CHECK(si_record(&g_core, &spb, 1) == noErr);
    feed(1, 1, 1500);
    si_pump(&g_core);
    CHECK(g.interrupts == 2 && g.completions == 2 && !g.opened && g.live == 0);
    /* no buffer, no count: goes on until stopped */
    ref = stereo16();
    make_spb(&spb, ref, 0, 0);
    spb.interruptRoutine = (void *)&g;
    g.on_interrupt = DO_NOTHING;
    g.interrupt_bytes = 0;
    CHECK(si_record(&g_core, &spb, 1) == noErr);
    for (i = 0; i < 50; i++) {
        g.queued = g.taken = 0;
        feed(1, 1, 1000);
        si_pump(&g_core);
    }
    CHECK(g.interrupt_bytes == 200000);
    CHECK(si_stop(&g_core, ref) == noErr && spb.count == 200000);
    /* one buffer after another from the completion routine */
    make_spb(&spb, ref, second, sizeof second);
    spb.completionRoutine = (void *)&g;
    next = spb;
    g.again = &next;
    g.on_completion = DO_RECORD_AGAIN;
    g.completions = 0;
    CHECK(si_record(&g_core, &spb, 1) == noErr);
    for (i = 0; i < 12; i++) {
        feed(2, 2, 100);
        si_pump(&g_core);
        g.again = g.completions & 1 ? &spb : &next;
    }
    CHECK(g.completions == 10 && !g.running);
    CHECK(si_close(&g_core, ref) == noErr && g.live == 0);
}

static void test_to_file_and_errors(void)
{
    static uint8_t buffer[400];
    SPB spb;
    int32_t ref;

    fresh(1);
    ref = stereo16();
    make_spb(&spb, ref, 0, 0);
    spb.count = 6000;
    spb.completionRoutine = (void *)&g;
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == noErr);
    feed(0x1234, 0x5678, 2000);
    si_pump(&g_core);
    CHECK(g.file_bytes == 6000 && g.completions == 1 && spb.count == 6000 && spb.error == noErr);
    CHECK(g.file[0] == 0x12 && g.file[1] == 0x34 && g.file[5998] == 0x56 && g.file[5999] == 0x78);
    g.file_error = -34;
    make_spb(&spb, ref, 0, 0);
    spb.completionRoutine = (void *)&g;
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == noErr);
    feed(1, 1, 10);
    si_pump(&g_core);
    CHECK(si_stop(&g_core, ref) == noErr); /* the write is under way: it fails when it ends */
    CHECK(spb.error == -34 && spb.count == 0 && g.completions == 2 && !g.running);
    g.file_error = 0;
    make_spb(&spb, ref, buffer, sizeof buffer);
    spb.completionRoutine = (void *)&g;
    CHECK(si_record(&g_core, &spb, 1) == noErr);
    g.read_error = siInputDeviceErr;
    si_pump(&g_core);
    CHECK(spb.error == siInputDeviceErr && g.completions == 3);
    g.read_error = 0;
    CHECK(si_close(&g_core, ref) == noErr && g.live == 0);
}

/* ---- into a file, moved on by the cooperative interrupt only (a program that runs nothing but its event loop) -- */
/* The i-th frame of the input, so that the file shows order, loss and repeats. */
static void feed_counted(uint32_t *next, uint32_t frames)
{
    while (frames-- != 0) {
        feed((int)(*next & 0x7FFFu), (int)((*next >> 15) & 0x7FFFu), 1);
        (*next)++;
    }
}

static int counted(uint32_t bytes)
{
    uint32_t i, n;

    for (i = 0; 4u * i + 4u <= bytes; i++) {
        n = ((uint32_t)g.file[4u * i] << 8 | g.file[4u * i + 1u]) |
            ((uint32_t)g.file[4u * i + 2u] << 8 | g.file[4u * i + 3u]) << 15;
        if (n != i) {
            fprintf(stderr, "frame %u of the file is frame %u of the input\n", (unsigned)i, (unsigned)n);
            return 0;
        }
    }
    return 1;
}

/* The driver's ring empties into the library: room for more frames in the made-up input. */
static void more(uint32_t *next, uint32_t frames)
{
    if (g.taken == g.queued) {
        g.taken = g.queued = 0;
    }
    feed_counted(next, frames);
}

static int32_t to_file(SPB *spb, uint32_t count)
{
    int32_t ref;

    fresh(1);
    ref = stereo16();
    make_spb(spb, ref, 0, 0);
    spb->count = count;
    spb->completionRoutine = (void *)&g;
    return ref;
}

static void interrupts(uint32_t *next, int times)
{
    while (times-- != 0 && g.completions == 0) {
        more(next, 1020);
        si_pump_background(&g_core);
        g.ticks++;
    }
}

static void test_file_background(void)
{
    SPB spb;
    int32_t ref;
    uint32_t next = 0, stops;
    int16_t status = 0;

    /* ends by its count; each write takes a few looks */
    ref = to_file(&spb, 300000);
    g.mark = 54;
    g.w_delay = 3;
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == noErr && g.positions == 1);
    stops = (uint32_t)g.stops;
    interrupts(&next, 1000);
    CHECK(g.completions == 1 && spb.error == noErr && spb.count == 300000 && g.file_bytes == 300000);
    CHECK(!g.w_pending && counted(g.file_bytes) && (uint32_t)g.stops == stops + 1u);
    CHECK(g.writes < 300000u / SI_WRITE_MIN + 2u && g.short_writes <= 2 &&
          g.unaligned_writes <= 1); /* short: at the end of the buffer and the last one */
    CHECK(si_close(&g_core, ref) == noErr && g.live == 0);

    /* the count is reached while a write is under way: the completion comes after the last byte */
    ref = to_file(&spb, 20000);
    g.w_hold = 1;
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == noErr);
    interrupts(&next, 40);
    CHECK(g.completions == 0 && g.running && g_core.ref[0].state == SI_DRAINING);
    CHECK(si_status(&g_core, ref, &status, 0, 0, 0, 0, 0) == noErr && status == 1); /* not all written yet */
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == siDeviceBusyErr);
    spb.error = 1;
    g.w_hold = 0;
    g.read_error = 0;
    next = 0;
    interrupts(&next, 100);
    CHECK(g.completions == 1 && spb.error == noErr && spb.count == 20000 && g.file_bytes == 20000);
    CHECK(si_status(&g_core, ref, &status, 0, 0, 0, 0, 0) == noErr && status == noErr);
    CHECK(si_close(&g_core, ref) == noErr && g.live == 0);
}

static void test_file_stop_and_close(void)
{
    SPB spb;
    int32_t ref;
    uint32_t next = 0;

    /* Stop on the program's own task returns when every byte is there */
    ref = to_file(&spb, 0);
    g.w_delay = 2;
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == noErr);
    interrupts(&next, 3);
    CHECK(g.file_bytes < 3u * 4080u);
    CHECK(si_stop(&g_core, ref) == noErr);
    CHECK(g.completions == 1 && spb.error == abortErr && !g.w_pending && !g.running);
    CHECK(spb.count == 3u * 4080u && g.file_bytes == spb.count && counted(g.file_bytes));
    CHECK(si_close(&g_core, ref) == noErr && g.live == 0);

    /* Stop from a routine on the cooperative interrupt: not waited for, the completion comes later */
    next = 0;
    ref = to_file(&spb, 0);
    g.w_hold = 1;
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == noErr);
    interrupts(&next, 3);
    g_core.background++;
    CHECK(si_stop(&g_core, ref) == noErr);
    g_core.background--;
    CHECK(g.completions == 0 && g.waits == 0 && g_core.ref[0].state == SI_DRAINING);
    g.w_hold = 0;
    interrupts(&next, 100);
    CHECK(g.completions == 1 && spb.error == abortErr && g.file_bytes == spb.count && spb.count == 3u * 4080u);
    CHECK(si_close(&g_core, ref) == noErr && g.live == 0);

    /* Close with bytes waiting, on the program's task and on the interrupt */
    next = 0;
    ref = to_file(&spb, 0);
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == noErr);
    interrupts(&next, 2);
    CHECK(si_close(&g_core, ref) == noErr && g.completions == 1 && g.file_bytes == spb.count && g.live == 0);
    next = 0;
    ref = to_file(&spb, 0);
    g.w_hold = 1;
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == noErr);
    interrupts(&next, 2);
    g_core.background++;
    CHECK(si_close(&g_core, ref) == noErr && g.opened && g.completions == 0);
    CHECK(si_close(&g_core, ref) == siBadRefNum);
    g_core.background--;
    g.w_hold = 0;
    interrupts(&next, 100);
    CHECK(g.completions == 1 && !g.opened && g.live == 0 && g.file_bytes == spb.count);
    CHECK(si_close(&g_core, ref) == siBadRefNum);
}

/* Stop from a routine of the program's that runs on the cooperative interrupt without our handler having
 * been entered: nothing is waited for there either. */
static void test_file_stop_elsewhere(void)
{
    SPB spb;
    int32_t ref;
    uint32_t next = 0;

    ref = to_file(&spb, 0);
    g.w_hold = 1;
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == noErr);
    interrupts(&next, 3);
    g.not_own_task = 1;
    CHECK(si_stop(&g_core, ref) == noErr && g.waits == 0 && g.completions == 0);
    g.not_own_task = 0;
    g.w_hold = 0;
    interrupts(&next, 100);
    CHECK(g.completions == 1 && g.file_bytes == spb.count);
    CHECK(si_close(&g_core, ref) == noErr && g.live == 0);
}

static void test_file_overflow_and_full(void)
{
    SPB spb;
    int32_t ref;
    uint32_t next = 0, count;

    /* the disk takes nothing for longer than the buffer holds: an error, and what is counted is in the file */
    ref = to_file(&spb, 0);
    g.w_hold = 1;
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == noErr);
    interrupts(&next, 200);
    CHECK(g.completions == 0 && g_core.ref[0].state == SI_DRAINING && g.file_bytes == 0);
    g.w_hold = 0;
    next = 0;
    interrupts(&next, 200);
    count = spb.count;
    CHECK(g.completions == 1 && spb.error == SI_OVERFLOW_ERR && count == g.file_bytes);
    CHECK(count >= 3u * 88200u - 4080u && counted(count));
    CHECK(si_close(&g_core, ref) == noErr && g.live == 0);

    /* the volume fills up */
    next = 0;
    ref = to_file(&spb, 0);
    g.file_room = 10000;
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == noErr);
    interrupts(&next, 100);
    CHECK(g.completions == 1 && spb.error == -34 && spb.count == 10000 && g.file_bytes == 10000 && !g.running);
    {
        uint32_t samples = 0, ms = 0;
        int16_t status = 0;

        /* the status call counts what is in the file too */
        CHECK(si_status(&g_core, ref, &status, 0, 0, &samples, 0, &ms) == noErr);
        CHECK(status == -34 && samples == 10000 && ms == spb.milliseconds);
    }
    CHECK(si_close(&g_core, ref) == noErr && g.live == 0);

    /* no memory for the buffer: nothing starts */
    ref = to_file(&spb, 0);
    g.fail_alloc = 1;
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == memFullErr && spb.error == memFullErr && g.starts == 0);
    g.fail_alloc = 0;
    CHECK(si_close(&g_core, ref) == noErr && g.live == 0);
}

/* The write cannot even be started. */
static void test_file_begin_error(void)
{
    SPB spb;
    int32_t ref;
    uint32_t next = 0;

    ref = to_file(&spb, 0);
    g.begin_error = -51;
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == noErr);
    interrupts(&next, 100);
    CHECK(g.completions == 1 && spb.error == -51 && spb.count == 0 && g.file_bytes == 0 && !g.running);
    CHECK(si_close(&g_core, ref) == noErr && g.live == 0);
}

/* As interrupts(), on through a second recording. */
static void both_recordings(uint32_t *next)
{
    int times;

    for (times = 0; times < 200 && g.completions < 2; times++) {
        if (g.taken == 0 && g.queued == 0) {
            *next = 0; /* the driver starts again */
        }
        more(next, 1020);
        si_pump_background(&g_core);
        g.ticks++;
    }
}

/* The next recording into the file, started by the completion routine on the cooperative interrupt: no
 * synchronous call, no memory asked for, nothing waited for. */
static void test_file_chained(void)
{
    SPB spb;
    int32_t ref;
    uint32_t next = 0;

    ref = to_file(&spb, 20000);
    g.mark = 54;
    g.on_completion = DO_FILE_AGAIN;
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == noErr);
    both_recordings(&next);
    CHECK(g.completions == 2 && spb.error == noErr && spb.count == 20000 && g.file_bytes == 40000);
    CHECK(g.positions == 1 && g.background_allocs == 0 && g.waits == 0 && !g.running);
    CHECK(g.unaligned_writes <= 2); /* the mark was carried on: only the two last writes end elsewhere */
    CHECK(si_close(&g_core, ref) == noErr && g.live == 0);
}

/* Stop from the program while a recording that has already ended is still draining: how it ended stays. */
static void test_file_stop_while_draining(void)
{
    SPB spb;
    int32_t ref;
    uint32_t next = 0;

    ref = to_file(&spb, 20000);
    g.w_hold = 1;
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == noErr);
    interrupts(&next, 40);
    CHECK(g_core.ref[0].state == SI_DRAINING);
    g.w_hold = 0;
    CHECK(si_stop(&g_core, ref) == noErr);
    CHECK(g.completions == 1 && spb.error == noErr && spb.count == 20000 && g.file_bytes == 20000);
    CHECK(si_close(&g_core, ref) == noErr && g.live == 0);

    next = 0;
    ref = to_file(&spb, 0);
    g.w_hold = 1;
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == noErr);
    interrupts(&next, 200);
    CHECK(g_core.ref[0].state == SI_DRAINING);
    g.w_hold = 0;
    CHECK(si_close(&g_core, ref) == noErr);
    CHECK(g.completions == 1 && spb.error == SI_OVERFLOW_ERR && g.file_bytes == spb.count && g.live == 0);
}

/* A program with little memory: 64 KB will do, also for the next recording from a completion routine. */
static void test_file_little_memory(void)
{
    SPB spb;
    int32_t ref;
    uint32_t next = 0;

    ref = to_file(&spb, 20000);
    g.alloc_limit = SI_RING_MIN;
    g.on_completion = DO_FILE_AGAIN;
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == noErr && g_core.ref[0].ring_size == SI_RING_MIN);
    both_recordings(&next);
    CHECK(g.completions == 2 && spb.error == noErr && g.file_bytes == 40000);
    CHECK(si_close(&g_core, ref) == noErr && g.live == 0);
}

/* A slot whose parameter block is still under way is not used again until it has ended. */
static void test_file_busy_block(void)
{
    int32_t ref[SI_MAX_REFS], more = 0;
    int i;

    fresh(1);
    g.busy_slots = 1u;
    CHECK(si_open(&g_core, 0, siReadPermission, &ref[0]) == noErr && (ref[0] & 0xFF) == 2);
    for (i = 1; i < SI_MAX_REFS - 1; i++) {
        CHECK(si_open(&g_core, 0, siReadPermission, &ref[i]) == noErr);
    }
    CHECK(si_open(&g_core, 0, siReadPermission, &more) == siDeviceBusyErr);
    g.busy_slots = 0;
    CHECK(si_open(&g_core, 0, siReadPermission, &more) == noErr && (more & 0xFF) == 1);
    for (i = 0; i < SI_MAX_REFS - 1; i++) {
        CHECK(si_close(&g_core, ref[i]) == noErr);
    }
    CHECK(si_close(&g_core, more) == noErr && g.live == 0);
}

static void test_file_program_ends(void)
{
    SPB spb;
    uint32_t next = 0, waited;

    /* the program ends while a write is under way: it is waited for, nothing is called */
    (void)to_file(&spb, 0);
    g.w_delay = 5;
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == noErr);
    interrupts(&next, 2);
    CHECK(g.w_pending);
    si_close_all(&g_core);
    CHECK(g.completions == 0 && !g.w_pending && g.live == 0 && !g.opened && g.writes == 1);

    /* a write that never ends does not hold the end of the program, and keeps its bytes */
    next = 0;
    (void)to_file(&spb, 0);
    g.w_hold = 1;
    CHECK(si_record_to_file(&g_core, 3, &spb, 1) == noErr);
    interrupts(&next, 2);
    si_close_all(&g_core);
    waited = g.waits;
    CHECK(waited >= SI_WRITE_LIMIT_TICKS && waited <= SI_WRITE_LIMIT_TICKS + 1u);
    CHECK(g.completions == 0 && g.live == 1 && !g.opened);
    free(g_kept);
}

/* An input that delivers nothing ends a synchronous recording; it does not hang the program. */
static void test_stall(void)
{
    static uint8_t buffer[8000];
    SPB spb;
    int32_t ref;
    int16_t status;
    int looks;

    fresh(1);
    ref = stereo16();
    make_spb(&spb, ref, buffer, sizeof buffer);
    g.idles = 0;
    g.idle_limit = 100000;
    g.idle_feeds = 0;
    CHECK(si_record(&g_core, &spb, 0) == siInputDeviceErr);
    CHECK(spb.error == siInputDeviceErr && spb.count == 0 && g.idles == (int)SI_STALL_TICKS && !g.running);
    make_spb(&spb, ref, buffer, sizeof buffer);
    g.idles = 0;
    g.idle_feeds = 1; /* data, then nothing: what came is kept */
    CHECK(si_record(&g_core, &spb, 0) == siInputDeviceErr && spb.count == 1200);
    /* asynchronous on a dead input, watched by the status call alone: it applies the limit itself */
    make_spb(&spb, ref, buffer, sizeof buffer);
    spb.completionRoutine = (void *)&g;
    g.completions = 0;
    CHECK(si_record(&g_core, &spb, 1) == noErr);
    for (status = 1, looks = 0; status > 0 && looks < 2 * (int)SI_STALL_TICKS; looks++) {
        g.ticks++;
        CHECK(si_status(&g_core, ref, &status, 0, 0, 0, 0, 0) == noErr);
    }
    CHECK(status == siInputDeviceErr && looks == (int)SI_STALL_TICKS);
    CHECK(g.completions == 1 && spb.error == siInputDeviceErr && !g.running);
    CHECK(si_close(&g_core, ref) == noErr && g.live == 0);
}

/* What an end of each kind leaves behind: nothing under way, the driver stopped, the next one works. */
static void check_next_works(int32_t ref, SPB *spb, uint8_t *buffer)
{
    int before = g.completions;

    CHECK(!g.running);
    make_spb(spb, ref, buffer, 400);
    spb->completionRoutine = (void *)&g;
    CHECK(si_record(&g_core, spb, 1) == noErr && g.running);
    feed(1, 1, 100);
    si_pump(&g_core);
    CHECK(spb->error == noErr && spb->count == 400 && !g.running && g.completions == before + 1);
}

static void test_end_paths(void)
{
    static uint8_t buffer[4000];
    SPB spb;
    int32_t ref;
    int16_t status = 0;

    fresh(1);
    ref = stereo16();

    /* asynchronous after synchronous, then two asynchronous in a row */
    make_spb(&spb, ref, buffer, 400);
    g.idle_feeds = 2;
    CHECK(si_record(&g_core, &spb, 0) == noErr);
    check_next_works(ref, &spb, buffer);
    check_next_works(ref, &spb, buffer);

    /* no data ever: the program only asks */
    make_spb(&spb, ref, buffer, 400);
    spb.completionRoutine = (void *)&g;
    g.completions = 0;
    CHECK(si_record(&g_core, &spb, 1) == noErr);
    g.ticks += SI_STALL_TICKS - 1u;
    CHECK(si_status(&g_core, ref, &status, 0, 0, 0, 0, 0) == noErr && status == 1 && g.completions == 0);
    g.ticks += 1u;
    CHECK(si_status(&g_core, ref, &status, 0, 0, 0, 0, 0) == noErr && status == siInputDeviceErr);
    CHECK(spb.error == siInputDeviceErr && spb.count == 0 && g.completions == 1);
    check_next_works(ref, &spb, buffer);

    /* data that starts late, but in time */
    make_spb(&spb, ref, buffer, 400);
    CHECK(si_record(&g_core, &spb, 1) == noErr);
    g.ticks += SI_STALL_TICKS - 1u;
    si_pump(&g_core);
    feed(1, 1, 50);
    si_pump(&g_core);
    g.ticks += SI_STALL_TICKS - 1u;
    feed(1, 1, 50);
    si_pump(&g_core);
    CHECK(spb.error == noErr && spb.count == 400);

    /* data that stops midway: what came is kept */
    make_spb(&spb, ref, buffer, 400);
    CHECK(si_record(&g_core, &spb, 1) == noErr);
    feed(1, 1, 50);
    si_pump(&g_core);
    g.ticks += SI_STALL_TICKS;
    si_pump(&g_core);
    CHECK(spb.error == siInputDeviceErr && spb.count == 200);
    check_next_works(ref, &spb, buffer);

    /* paused asynchronously, nothing is waited for; after the resume the time starts again */
    make_spb(&spb, ref, buffer, 400);
    CHECK(si_record(&g_core, &spb, 1) == noErr && si_pause(&g_core, ref) == noErr);
    g.ticks += 10u * SI_STALL_TICKS;
    si_pump(&g_core);
    CHECK(spb.error == 1);
    CHECK(si_resume(&g_core, ref) == noErr);
    si_pump(&g_core);
    CHECK(spb.error == 1);

    /* stop while the program waits */
    CHECK(si_stop(&g_core, ref) == noErr && spb.error == abortErr && spb.count == 0);
    check_next_works(ref, &spb, buffer);

    /* a clock that stands does not hold a synchronous recording for ever */
    make_spb(&spb, ref, buffer, 400);
    g.clock_stands = 1;
    g.idles = 0;
    g.idle_feeds = 0;
    g.idle_limit = 100000;
    CHECK(si_record(&g_core, &spb, 0) == siInputDeviceErr && g.idles == (int)SI_STALL_LOOKS - 1);
    g.clock_stands = 0;

    /* the driver still thinks it records: stopped and started again */
    g.running = 1;
    g.stuck_busy = 1;
    g.stops = 0;
    make_spb(&spb, ref, buffer, 400);
    CHECK(si_record(&g_core, &spb, 1) == noErr && g.running && g.stops == 1);
    g.stuck_busy = 0;

    /* a failed look of the handler ends nothing until nothing has come for too long */
    g.read_error = siInputDeviceErr;
    si_pump_background(&g_core);
    CHECK(spb.error == 1 && g.running);
    g.read_error = 0;
    feed(1, 1, 50);
    si_pump(&g_core); /* the program's own look goes on */
    CHECK(spb.error == 1);
    g.read_error = siInputDeviceErr;
    g.ticks += SI_STALL_TICKS;
    si_pump_background(&g_core);
    CHECK(spb.error == siInputDeviceErr && spb.count == 200);
    g.read_error = 0;
    check_next_works(ref, &spb, buffer);

    /* close while the program waits */
    make_spb(&spb, ref, buffer, 400);
    spb.completionRoutine = (void *)&g;
    g.completions = 0;
    CHECK(si_record(&g_core, &spb, 1) == noErr);
    CHECK(si_close(&g_core, ref) == noErr && spb.error == abortErr && g.completions == 1);
    CHECK(!g.running && !g.opened && g.live == 0);
}

static void test_close_all(void)
{
    static uint8_t buffer[400];
    SPB spb;
    int32_t ref, reader = 0;

    fresh(1);
    ref = stereo16();
    CHECK(si_open(&g_core, 0, siReadPermission, &reader) == noErr);
    make_spb(&spb, ref, buffer, sizeof buffer);
    spb.completionRoutine = (void *)&g;
    CHECK(si_record(&g_core, &spb, 1) == noErr);
    si_close_all(&g_core);
    CHECK(g.completions == 0 && spb.error == 1); /* the program is ending: nothing of it is called or written */
    CHECK(!g.opened && !g.running && g.live == 0);
    CHECK(si_close(&g_core, ref) == siBadRefNum && si_close(&g_core, reader) == siBadRefNum);
    si_close_all(&g_core);
}

static void test_cycles(void)
{
    static uint8_t buffer[1000];
    SPB spb;
    int32_t ref, last = 0;
    int i;

    fresh(1);
    for (i = 0; i < 200; i++) {
        ref = open_writer();
        CHECK(ref != last);
        last = ref;
        make_spb(&spb, ref, buffer, sizeof buffer);
        spb.completionRoutine = (void *)&g;
        CHECK(si_record(&g_core, &spb, 1) == noErr);
        feed(1, 1, i & 1 ? 2000u : 10u); /* full, or closed while recording */
        si_pump(&g_core);
        CHECK(si_close(&g_core, ref) == noErr);
        CHECK(g.live == 0 && !g.opened && !g.running);
    }
    CHECK(g.completions == 200 && g.starts == 200 && g.stops == 200);
}

static void test_headers(void)
{
    /* 22050 Hz, mono, 16 bit, two frames */
    static const uint8_t aiff[54] = {
        'F', 'O', 'R', 'M', 0, 0, 0, 50, 'A', 'I', 'F', 'F',
        'C', 'O', 'M', 'M', 0, 0, 0, 18, 0, 1, 0, 0, 0, 2, 0, 16, 0x40, 0x0D, 0xAC, 0x44, 0, 0, 0, 0, 0, 0,
        'S', 'S', 'N', 'D', 0, 0, 0, 12, 0, 0, 0, 0, 0, 0, 0, 0 };
    /* 44100 Hz, stereo, 8 bit: a different exponent; 11025 Hz, mono, 8 bit, odd length */
    static const uint8_t rate44[10] = { 0x40, 0x0E, 0xAC, 0x44, 0, 0, 0, 0, 0, 0 };
    static const uint8_t rate11[10] = { 0x40, 0x0C, 0xAC, 0x44, 0, 0, 0, 0, 0, 0 };
    static const uint8_t snd_std[42] = {
        0, 1, 0, 1, 0, 5, 0, 0, 0, 0x80, 0, 1, 0x80, 0x51, 0, 0, 0, 0, 0, 20,
        0, 0, 0, 0, 0, 0, 0x03, 0xE8, 0x56, 0x22, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 60 };
    static const uint8_t snd_ext[84] = {
        0, 1, 0, 1, 0, 5, 0, 0, 0, 0xC0, 0, 1, 0x80, 0x51, 0, 0, 0, 0, 0, 20,
        0, 0, 0, 0, 0, 0, 0, 2, 0xAC, 0x44, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 60,
        0, 0, 0, 0xFA, 0x40, 0x0E, 0xAC, 0x44, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 16 };
    uint8_t out[100];
    int16_t length = 0;

    memset(out, 0xEE, sizeof out);
    CHECK(si_aiff_header(out, 1, 22050u << 16, 16, siNoCompression, 4, 2) == noErr);
    CHECK(memcmp(out, aiff, 54) == 0 && out[54] == 0xEE);
    CHECK(si_aiff_header(out, 2, 44100u << 16, 8, siNoCompression, 6, 3) == noErr);
    CHECK(out[21] == 2 && out[27] == 8 && memcmp(out + 28, rate44, 10) == 0 && out[7] == 52);
    CHECK(si_aiff_header(out, 1, 11025u << 16, 8, siNoCompression, 3, 3) == noErr);
    CHECK(memcmp(out + 28, rate11, 10) == 0 && out[7] == 50 && out[45] == 11); /* the pad byte counts in FORM */
    CHECK(si_aiff_header(out, 3, 22050u << 16, 16, siNoCompression, 4, 2) == paramErr);
    CHECK(si_aiff_header(out, 1, 22050u << 16, 12, siNoCompression, 4, 2) == siInvalidSampleSize);
    CHECK(si_aiff_header(out, 1, 0, 16, siNoCompression, 4, 2) == siInvalidSampleRate);
    CHECK(si_aiff_header(out, 1, 22050u << 16, 16, SI_FOURCC('M', 'A', 'C', '3'), 4, 2) == siInvalidCompression);

    memset(out, 0xEE, sizeof out);
    CHECK(si_snd_header(0, 0, 1, 22050u << 16, 8, siNoCompression, 60, 1000, &length) == noErr && length == 42);
    CHECK(si_snd_header(out, 41, 1, 22050u << 16, 8, siNoCompression, 60, 1000, &length) == paramErr);
    CHECK(out[0] == 0xEE);
    CHECK(si_snd_header(out, sizeof out, 1, 22050u << 16, 8, siNoCompression, 60, 1000, &length) == noErr);
    CHECK(length == 42 && memcmp(out, snd_std, 42) == 0 && out[42] == 0xEE);
    CHECK(si_snd_header(out, sizeof out, 2, 44100u << 16, 16, siNoCompression, 60, 1000, &length) == noErr);
    CHECK(length == 84 && memcmp(out, snd_ext, 84) == 0 && out[84] == 0xEE);
}

int main(void)
{
    test_no_device();
    test_devices();
    test_info();
    test_play_through();
    test_time_and_size();
    test_formats();
    test_synchronous();
    test_refused();
    test_asynchronous();
    test_ring();
    test_pause_and_stop();
    test_close_while_recording();
    test_calls_from_inside();
    test_to_file_and_errors();
    test_file_background();
    test_file_stop_and_close();
    test_file_stop_elsewhere();
    test_file_overflow_and_full();
    test_file_program_ends();
    test_file_begin_error();
    test_file_chained();
    test_file_stop_while_draining();
    test_file_little_memory();
    test_file_busy_block();
    test_stall();
    test_end_paths();
    test_close_all();
    test_cycles();
    test_headers();
    fresh(0);
    printf("SICore %u bytes, stage %u bytes\n", (unsigned)sizeof(SICore), (unsigned)SI_STAGE_BYTES);
    return g_bad;
}
