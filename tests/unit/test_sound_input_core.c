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
    /* program */
    int completions, interrupts, on_completion, on_interrupt;
    SPB *again;
    uint32_t interrupt_bytes;
    int16_t peak;
    uint8_t file[1 << 14];
    uint32_t file_bytes;
    int32_t file_error;
    int idles, idle_feeds, idle_limit;
    uint32_t ticks;
    int clock_stands, stuck_busy;
} g;

enum { DO_NOTHING, DO_STOP, DO_CLOSE, DO_RECORD_AGAIN, DO_CLOSE_AND_RECORD };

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
    if (g.fail_alloc) {
        return 0;
    }
    g.live++;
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

int32_t si_host_file_write(void *context, int16_t file, const void *data, uint32_t bytes)
{
    (void)context;
    CHECK(file == 3);
    if (g.file_error != 0) {
        return g.file_error;
    }
    CHECK(g.file_bytes + bytes <= sizeof g.file);
    memcpy(g.file + g.file_bytes, data, bytes);
    g.file_bytes += bytes;
    return 0;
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
    CHECK(si_snd_record(&g_core, 0) == SI_R1_SND_RECORD);
    CHECK(si_snd_record(&g_core, 1) == SI_R1_SND_RECORD_TO_FILE);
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
    test_pause_and_stop();
    test_close_while_recording();
    test_calls_from_inside();
    test_to_file_and_errors();
    test_stall();
    test_end_paths();
    test_close_all();
    test_cycles();
    test_headers();
    fresh(0);
    printf("SICore %u bytes, stage %u bytes\n", (unsigned)sizeof(SICore), (unsigned)SI_STAGE_BYTES);
    return g_bad;
}
