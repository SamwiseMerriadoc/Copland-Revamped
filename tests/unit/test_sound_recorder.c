/* Host test of the recording window behind SndRecord and SndRecordToFile (source/copland/system/sound_recorder.c)
 * with a made-up input, handle and file. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sound_recorder.h"
#include "sound_input_core.h"

static int g_bad;
#define CHECK(x) do { if (!(x)) { g_bad++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

#define FILE_ROOM 262144u

typedef struct {
    int16_t open_error, record_error, write_error, resize_error, play_error;
    int open, running, held, playing, play_held, beeps, locks, handles, channel;
    uint32_t got, meter, limit, largest, growth, refuse_above, free_space;
    uint8_t *buffer;
    void *master;          /* the one handle */
    uint32_t handle_bytes;
    uint8_t file[FILE_ROOM];
    int32_t position, end;
    int writable;
} Fake;

static Fake f;

/* Records `bytes` more, as the input would. */
static void hear(uint32_t bytes)
{
    if (!f.running || f.held) {
        return;
    }
    if (bytes > f.limit - f.got) {
        bytes = f.limit - f.got;
    }
    if (f.buffer != 0) {
        memset(f.buffer + f.got, 0x42, bytes);
    } else if ((uint32_t)f.position + bytes <= FILE_ROOM) {
        memset(f.file + f.position, 0x42, bytes);
        f.position += (int32_t)bytes;
        if (f.position > f.end) {
            f.end = f.position;
        }
    }
    f.got += bytes;
    f.meter = 200;
    if (f.got == f.limit) {
        f.running = 0;
    }
}

int16_t sr_host_open(void *c, const SRFormat *format)
{
    (void)c;
    CHECK(format->channels == 1 || format->channels == 2);
    if (f.open_error == noErr) {
        f.open++;
    }
    return f.open_error;
}

void sr_host_close(void *c)
{
    (void)c;
    f.open--;
}

int16_t sr_host_record(void *c, uint8_t *buffer, int16_t file, uint32_t bytes)
{
    (void)c;
    (void)file;
    if (f.record_error != noErr) {
        return f.record_error;
    }
    f.buffer = buffer;
    f.limit = bytes;
    f.got = 0;
    f.running = 1;
    f.held = 0;
    return noErr;
}

void sr_host_pause(void *c) { (void)c; f.held = 1; }
void sr_host_resume(void *c) { (void)c; f.held = 0; }
void sr_host_stop(void *c) { (void)c; f.running = 0; }

void sr_host_status(void *c, int *running, uint32_t *done, uint8_t *meter)
{
    (void)c;
    *running = f.running;
    *done = f.got;
    *meter = (uint8_t)(f.running && !f.held ? f.meter : 0u);
}

int16_t sr_host_play(void *c, const SRWindow *w, void **handle, int32_t from)
{
    (void)c;
    if (f.play_error != noErr) {
        return f.play_error;
    }
    if (w->to_file) {
        CHECK(handle == 0 && from == w->mark + (int32_t)w->header);
    } else {
        CHECK(handle == w->handle && ((uint8_t *)*handle)[1] == 1); /* a format 1 'snd ' is ready */
    }
    f.playing = 1;
    f.channel = 1;
    return noErr;
}

void sr_host_play_hold(void *c, int hold) { (void)c; f.play_held = hold; }
void sr_host_play_stop(void *c) { (void)c; f.playing = 0; f.channel = 0; }
int sr_host_playing(void *c, uint32_t *played) { (void)c; *played = f.got / 2u; return f.playing; }
void sr_host_beep(void *c) { (void)c; f.beeps++; }

void **sr_host_new_handle(void *c, uint32_t bytes)
{
    (void)c;
    if (bytes > f.largest + f.growth || (f.refuse_above != 0 && bytes > f.refuse_above)) {
        return 0;
    }
    f.master = malloc(bytes);
    if (f.master == 0) {
        return 0;
    }
    f.handle_bytes = bytes;
    f.handles++;
    return &f.master;
}

uint32_t sr_host_handle_size(void *c, void **h) { (void)c; (void)h; return f.handle_bytes; }

int16_t sr_host_set_handle_size(void *c, void **h, uint32_t bytes)
{
    (void)c;
    (void)h;
    CHECK(f.locks == 0 && !f.channel);
    if (f.resize_error != noErr) {
        return f.resize_error;
    }
    f.handle_bytes = bytes;
    return noErr;
}

void sr_host_dispose_handle(void *c, void **h)
{
    (void)c;
    (void)h;
    CHECK(!f.channel); /* never a sound freed under a channel */
    free(f.master);
    f.master = 0;
    f.handles--;
}

void sr_host_lock(void *c, void **h) { (void)c; (void)h; f.locks++; }
void sr_host_unlock(void *c, void **h) { (void)c; (void)h; f.locks--; }
uint32_t sr_host_largest_block(void *c) { (void)c; return f.largest; }
uint32_t sr_host_heap_growth(void *c) { (void)c; return f.growth; }

int16_t sr_host_get_position(void *c, int16_t file, int32_t *p) { (void)c; (void)file; *p = f.position; return noErr; }
int16_t sr_host_set_position(void *c, int16_t file, int32_t p) { (void)c; (void)file; f.position = p; return noErr; }
int16_t sr_host_get_end(void *c, int16_t file, int32_t *e) { (void)c; (void)file; *e = f.end; return noErr; }
int16_t sr_host_set_end(void *c, int16_t file, int32_t e)
{
    (void)c;
    (void)file;
    f.end = e;
    return noErr;
}

int16_t sr_host_write(void *c, int16_t file, const void *data, uint32_t bytes)
{
    (void)c;
    (void)file;
    if (!f.writable) {
        return -61; /* wrPermErr */
    }
    if (f.write_error != noErr) {
        return f.write_error;
    }
    memcpy(f.file + f.position, data, bytes);
    f.position += (int32_t)bytes;
    if (f.position > f.end) {
        f.end = f.position;
    }
    return noErr;
}

int16_t sr_host_free_space(void *c, int16_t file, uint32_t *bytes) { (void)c; (void)file; *bytes = f.free_space; return noErr; }
void sr_host_box(void *c, int t, int l, int b, int r, uint32_t colour)
{
    (void)c;
    (void)colour;
    CHECK(t >= 0 && l >= 0 && b <= SR_HEIGHT && r <= SR_WIDTH && t < b && l < r);
}
void sr_host_text(void *c, int h, int v, const char *s, int centre, int small, uint32_t colour)
{
    (void)c;
    (void)centre;
    (void)small;
    (void)colour;
    CHECK(h >= 0 && h < SR_WIDTH && v > 0 && v <= SR_HEIGHT && strstr(s, "app") == 0);
}

/* The core's two header writers are what the window takes from it; the rest of its host is not used. */
void *si_host_alloc(void *c, uint32_t n) { (void)c; (void)n; return 0; }
void si_host_release(void *c, void *p) { (void)c; (void)p; }
void *si_host_new_handle(void *c, const void *d, uint32_t n) { (void)c; (void)d; (void)n; return 0; }
int32_t si_host_driver(void *c, int d, uint32_t s, void *p, uint32_t n) { (void)c; (void)d; (void)s; (void)p; (void)n; return 0; }
void si_host_completion(void *c, SICompletionUPP r, SPB *s) { (void)c; (void)r; (void)s; }
void si_host_interrupt(void *c, SIInterruptUPP r, SPB *s, void *d, int16_t p, uint32_t n)
{ (void)c; (void)r; (void)s; (void)d; (void)p; (void)n; }
int32_t si_host_write_begin(void *c, int slot, int16_t f_, const void *d, uint32_t n)
{ (void)c; (void)slot; (void)f_; (void)d; (void)n; return 0; }
int si_host_write_busy(void *c, int slot) { (void)c; (void)slot; return 0; }
int32_t si_host_write_state(void *c, int slot, uint32_t *n) { (void)c; (void)slot; *n = 0; return 0; }
void si_host_wait(void *c) { (void)c; }
int si_host_own_task(void *c) { (void)c; return 1; }
uint32_t si_host_file_position(void *c, int16_t f_) { (void)c; (void)f_; return 0; }
int si_host_idle(void *c) { (void)c; return 0; }
uint32_t si_host_ticks(void *c) { (void)c; return 0; }
int si_host_program(void *c, SIProgram *p) { (void)c; (void)p; return 0; }
int si_host_runs(void *c, const SIProgram *p) { (void)c; (void)p; return 1; }
void si_host_lost(void *c) { (void)c; }

static void fresh(void)
{
    if (f.master != 0) {
        free(f.master);
    }
    memset(&f, 0, sizeof f);
    f.largest = 1048576u;
    f.free_space = 200000u;
    f.writable = 1;
}

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

#define BEST SI_FOURCC('b', 'e', 's', 't')

static void test_formats(void)
{
    SRFormat x;

    CHECK(sr_format(BEST, 0, &x) && x.rate == 22050 && x.channels == 1 && x.size == 8 && !x.twos);
    CHECK(sr_format(BEST, 1, &x) && x.twos);
    CHECK(sr_format(SI_FOURCC('c', 'd', ' ', ' '), 0, &x) && x.rate == 44100 && x.channels == 2 && x.size == 16);
    CHECK(sr_format(SI_FOURCC('g', 'o', 'o', 'd'), 0, &x) && x.size == 8);
    CHECK(sr_format(SI_FOURCC('b', 'e', 't', 'r'), 0, &x) && x.channels == 1);
    CHECK(!sr_format(0, 0, &x));
}

static void test_refused(void)
{
    SRWindow w;
    void **given = 0;

    fresh();
    CHECK(sr_begin_memory(&w, 0, BEST, 0) == paramErr);
    CHECK(sr_begin_memory(&w, 0, 1234, &given) == siUnknownQuality && f.open == 0);
    f.open_error = siNoSoundInHardware;
    CHECK(sr_begin_memory(&w, 0, BEST, &given) == siNoSoundInHardware && given == 0 && f.handles == 0);
    f.position = f.end = 10;
    CHECK(sr_begin_file(&w, 0, BEST, 3) == siNoSoundInHardware && f.end == 10);
    f.open_error = noErr;
    f.largest = 50000u; /* what is left is under SR_LEAST */
    CHECK(sr_begin_memory(&w, 0, BEST, &given) == memFullErr && f.open == 0 && f.handles == 0 && given == 0);
    CHECK(sr_begin_file(&w, 0, BEST, 0) == rfNumErr);
    f.writable = 0;
    CHECK(sr_begin_file(&w, 0, BEST, 3) == -61 && f.open == 0 && f.end == 10 && f.position == 10);
    f.writable = 1;
    f.free_space = 100;
    CHECK(sr_begin_file(&w, 0, BEST, 3) == -34 && f.open == 0 && f.end == 10);
}

static void test_states(void)
{
    SRWindow w;
    void **given = 0;
    int i;

    fresh();
    CHECK(sr_begin_memory(&w, 0, BEST, &given) == noErr && w.state == SR_EMPTY && f.locks == 1);
    CHECK(w.capacity == 1048576u - 0x7800u - w.header);
    CHECK(sr_enabled(&w, SR_RECORD) && sr_enabled(&w, SR_CANCEL));
    CHECK(!sr_enabled(&w, SR_STOP) && !sr_enabled(&w, SR_PAUSE) && !sr_enabled(&w, SR_PLAY) && !sr_enabled(&w, SR_SAVE));
    sr_item(&w, SR_SAVE);
    sr_item(&w, SR_PLAY);
    CHECK(w.state == SR_EMPTY && sr_key(&w, 13, 0) == SR_NOTHING);
    sr_item(&w, SR_RECORD);
    CHECK(w.state == SR_RECORDING && !sr_enabled(&w, SR_RECORD) && !sr_enabled(&w, SR_SAVE));
    hear(22050);
    sr_tick(&w);
    CHECK(w.done == 22050 && w.meter == 200);
    sr_item(&w, SR_PAUSE);
    CHECK(w.state == SR_RECORD_HELD && f.held && sr_enabled(&w, SR_RECORD));
    hear(1000);
    sr_tick(&w);
    CHECK(w.done == 22050);
    sr_item(&w, SR_PAUSE);
    CHECK(w.state == SR_RECORDING && !f.held);
    sr_item(&w, SR_PAUSE);
    sr_item(&w, SR_RECORD); /* Record also goes on */
    CHECK(w.state == SR_RECORDING && !f.held);
    hear(100);
    sr_item(&w, SR_STOP);
    CHECK(w.state == SR_STOPPED && w.done == 22150 && sr_enabled(&w, SR_PLAY) && sr_enabled(&w, SR_SAVE));
    CHECK(sr_key(&w, 13, 0) == SR_SAVE && sr_key(&w, 3, 0) == SR_SAVE && sr_key(&w, 27, 0) == SR_CANCEL);
    CHECK(sr_key(&w, '.', 1) == SR_CANCEL && sr_key(&w, '.', 0) == SR_NOTHING);
    sr_item(&w, SR_PLAY);
    CHECK(w.state == SR_PLAYING && f.playing);
    sr_item(&w, SR_PAUSE);
    CHECK(w.state == SR_PLAY_HELD && f.play_held);
    sr_item(&w, SR_PLAY);
    CHECK(w.state == SR_PLAYING && !f.play_held);
    sr_tick(&w);
    CHECK(w.played == 11075);
    f.playing = 0;
    sr_tick(&w);
    CHECK(w.state == SR_STOPPED);
    f.play_error = memFullErr;
    sr_item(&w, SR_PLAY);
    CHECK(w.state == SR_STOPPED && f.beeps == 1);
    sr_item(&w, SR_RECORD); /* a new recording replaces the old one */
    CHECK(w.state == SR_RECORDING && w.done == 0);
    sr_tick(&w);
    sr_item(&w, SR_STOP);
    CHECK(w.state == SR_EMPTY);
    sr_item(&w, SR_RECORD);
    hear(0xFFFFFFFFu); /* to the limit */
    sr_tick(&w);
    CHECK(w.state == SR_STOPPED && w.done == w.capacity && f.beeps == 1);
    sr_item(&w, SR_RECORD);
    hear(50);
    f.running = 0; /* the input failed */
    sr_tick(&w);
    CHECK(w.state == SR_STOPPED && w.done == 50 && f.beeps == 2);
    f.record_error = siInputDeviceErr;
    sr_item(&w, SR_RECORD); /* it cannot start: the sound that is there stays */
    CHECK(w.state == SR_STOPPED && w.done == 50 && f.beeps == 3 && sr_enabled(&w, SR_SAVE));
    sr_item(&w, SR_CANCEL);
    CHECK(w.state == SR_DONE && sr_finish(&w) == userCanceledErr);
    CHECK(sr_begin_memory(&w, 0, SI_FOURCC('b', 'e', 's', 't'), &given) == noErr);
    sr_item(&w, SR_RECORD); /* the first one cannot start: a window with nothing in it, no waiting */
    CHECK(w.state == SR_EMPTY && f.beeps == 4);
    for (i = SR_SAVE; i <= SR_ITEMS; i++) {
        CHECK(sr_enabled(&w, (SRItem)i) == (i == SR_CANCEL || i == SR_RECORD));
    }
    sr_draw(&w);
    sr_item(&w, SR_CANCEL);
    CHECK(w.state == SR_DONE && sr_finish(&w) == userCanceledErr && given == 0 && f.handles == 0 && f.locks == 0 && f.open == 0);
}

static void test_save_memory(void)
{
    SRWindow w;
    void **given = 0;
    void **mine;
    const uint8_t *s;

    fresh();
    CHECK(sr_begin_memory(&w, 0, BEST, &given) == noErr);
    sr_item(&w, SR_RECORD);
    hear(1000);
    sr_item(&w, SR_STOP);
    sr_item(&w, SR_SAVE);
    CHECK(sr_finish(&w) == noErr && given == &f.master && f.handle_bytes == w.header + 1000u && f.locks == 0);
    s = (const uint8_t *)*given;
    CHECK(s[0] == 0 && s[1] == 1 && be32(s + 24) == 1000u && s[w.header] == 0x42 && s[w.header + 999u] == 0x42);

    /* the program's own handle: its size is the limit; cancel leaves it the size it was */
    fresh();
    mine = sr_host_new_handle(0, 5000);
    given = mine;
    CHECK(sr_begin_memory(&w, 0, BEST, &given) == noErr && w.capacity == 5000u - w.header && !w.own_handle);
    sr_item(&w, SR_RECORD);
    hear(100000);
    sr_tick(&w);
    CHECK(w.state == SR_STOPPED && w.done == w.capacity);
    sr_item(&w, SR_CANCEL);
    CHECK(sr_finish(&w) == userCanceledErr && given == mine && f.handle_bytes == 5000 && f.handles == 1 && f.locks == 0);
    CHECK(sr_begin_memory(&w, 0, BEST, &given) == noErr);
    sr_item(&w, SR_RECORD);
    hear(10);
    sr_item(&w, SR_STOP);
    sr_item(&w, SR_SAVE);
    CHECK(sr_finish(&w) == noErr && given == mine && f.handle_bytes == w.header + 10u);
    f.handle_bytes = 20;
    CHECK(sr_begin_memory(&w, 0, BEST, &given) == memFullErr && f.open == 0);

    /* the playing seems over while the channel still stands: it goes before the sound does */
    for (int i = 0; i < 2; i++) {
        fresh();
        given = 0;
        CHECK(sr_begin_memory(&w, 0, BEST, &given) == noErr);
        sr_item(&w, SR_RECORD);
        hear(1000);
        sr_item(&w, SR_STOP);
        sr_item(&w, SR_PLAY);
        f.playing = 0;
        sr_tick(&w);
        CHECK(w.state == SR_STOPPED && f.channel);
        sr_item(&w, i == 0 ? SR_CANCEL : SR_SAVE);
        CHECK(!f.channel);
        (void)sr_finish(&w);
    }

    /* a header that cannot be written: the program's own handle is unlocked again */
    fresh();
    mine = sr_host_new_handle(0, 5000);
    given = mine;
    CHECK(sr_begin_memory(&w, 0, BEST, &given) == noErr);
    sr_item(&w, SR_RECORD);
    hear(10);
    sr_item(&w, SR_STOP);
    w.header = 4; /* no room for it */
    sr_item(&w, SR_SAVE);
    CHECK(sr_finish(&w) != noErr && given == mine && f.handles == 1 && f.locks == 0);

    /* a handle that cannot be trimmed: the error, and the handle made here is gone */
    fresh();
    given = 0;
    CHECK(sr_begin_memory(&w, 0, BEST, &given) == noErr);
    sr_item(&w, SR_RECORD);
    hear(10);
    sr_item(&w, SR_STOP);
    f.resize_error = memFullErr;
    sr_item(&w, SR_SAVE);
    CHECK(sr_finish(&w) == memFullErr && given == 0 && f.handles == 0 && f.locks == 0);
}

static void test_file(void)
{
    SRWindow w;
    uint32_t n;

    fresh();
    CHECK(sr_begin_file(&w, 0, BEST, 3) == noErr && w.header == SI_AIFF_HEADER_BYTES);
    CHECK(w.capacity == 200000u - SI_AIFF_HEADER_BYTES);
    sr_item(&w, SR_RECORD);
    hear(999);
    sr_item(&w, SR_STOP);
    sr_item(&w, SR_PLAY);
    CHECK(w.state == SR_PLAYING);
    sr_item(&w, SR_CANCEL);
    CHECK(sr_finish(&w) == userCanceledErr && f.end == 0 && f.position == 0 && !f.playing); /* measured: empty */

    CHECK(sr_begin_file(&w, 0, BEST, 3) == noErr);
    sr_item(&w, SR_RECORD);
    hear(5000);
    sr_item(&w, SR_STOP);
    sr_item(&w, SR_RECORD);
    hear(999); /* shorter than the first one: the file must not keep its tail */
    sr_item(&w, SR_STOP);
    sr_item(&w, SR_SAVE);
    CHECK(sr_finish(&w) == noErr);
    n = SI_AIFF_HEADER_BYTES + 1000u; /* one pad byte */
    CHECK(f.end == (int32_t)n && f.position == (int32_t)n && f.file[n - 1] == 0 && f.file[n - 2] == 0x42);
    CHECK(be32(f.file) == SI_FOURCC('F', 'O', 'R', 'M') && be32(f.file + 4) == n - 8u && be32(f.file + 22) == 999u);

    /* a write that fails at Save: the file as before */
    fresh();
    CHECK(sr_begin_file(&w, 0, BEST, 3) == noErr);
    sr_item(&w, SR_RECORD);
    hear(100);
    sr_item(&w, SR_STOP);
    f.write_error = -34;
    sr_item(&w, SR_SAVE);
    CHECK(sr_finish(&w) == -34 && f.end == 0);

    /* the program leaves the loop without an answer: as Cancel */
    fresh();
    CHECK(sr_begin_file(&w, 0, BEST, 3) == noErr);
    sr_item(&w, SR_RECORD);
    hear(100);
    CHECK(sr_finish(&w) == userCanceledErr && f.end == 0 && !f.running && f.open == 0);
}

static void test_time_and_places(void)
{
    SRWindow w;
    void **given = 0;
    char text[16];
    const char *unit;

    fresh();
    f.free_space = 0x7FFFFFFFu;
    CHECK(sr_begin_file(&w, 0, BEST, 3) == noErr);
    sr_limit_text(&w, text, &unit);
    CHECK(strcmp(unit, "hours") == 0 && strcmp(text, "27:03:08") == 0);
    w.done = 22050u * 3723u;
    sr_elapsed_text(&w, text);
    CHECK(strcmp(text, "01:02:03") == 0);
    w.state = SR_STOPPED;
    sr_draw(&w);
    (void)sr_finish(&w);
    fresh();
    CHECK(sr_begin_memory(&w, 0, BEST, &given) == noErr);
    sr_limit_text(&w, text, &unit);
    CHECK(strcmp(unit, "seconds") == 0 && strcmp(text, "00:00:46") == 0);
    (void)sr_finish(&w);
    CHECK(sr_hit(10, 10) == SR_RECORD && sr_hit(39, 38) == SR_RECORD && sr_hit(47, 20) == SR_STOP);
    CHECK(sr_hit(90, 20) == SR_PAUSE && sr_hit(130, 20) == SR_PLAY && sr_hit(260, 44) == SR_CANCEL);
    CHECK(sr_hit(260, 76) == SR_SAVE && sr_hit(40, 20) == SR_NOTHING && sr_hit(180, 25) == SR_NOTHING);
}

/* A program that has not grown its heap: the block that is free now is small, NewHandle gives much more. */
static void test_small_heap(void)
{
    SRWindow w;
    void **given = 0;

    fresh();
    f.largest = 20000u;
    f.growth = 900000u;
    CHECK(sr_begin_memory(&w, 0, BEST, &given) == noErr && f.handles == 1);
    CHECK(w.capacity == 920000u - 0x7800u - w.header);
    CHECK(sr_finish(&w) == userCanceledErr && f.handles == 0 && f.locks == 0 && f.open == 0);
    /* the heap says more than it gives: what it does give is found, to SR_ROOM_STEP */
    fresh();
    f.largest = 20000u;
    f.growth = 900000u;
    f.refuse_above = 500000u;
    CHECK(sr_room(0) <= 500000u && sr_room(0) > 500000u - SR_ROOM_STEP && f.handles == 0);
    CHECK(sr_begin_memory(&w, 0, BEST, &given) == noErr && f.handles == 1);
    CHECK(w.capacity <= 500000u - 0x7800u - w.header && w.capacity > 498000u - 0x7800u - w.header);
    CHECK(sr_finish(&w) == userCanceledErr && f.handles == 0);
    /* a heap that can grow without end is asked for no more than SR_ROOM_MOST */
    fresh();
    f.growth = 0x7FFFFFFFu;
    CHECK(sr_room(0) == SR_ROOM_MOST && f.handles == 0);
    f.largest = 0x900000u;
    CHECK(sr_room(0) == SR_ROOM_MOST);
    /* no room even so */
    fresh();
    f.largest = 20000u;
    f.growth = 30000u;
    CHECK(sr_begin_memory(&w, 0, BEST, &given) == memFullErr && f.handles == 0 && f.open == 0 && given == 0);
}

int main(void)
{
    test_small_heap();
    test_formats();
    test_refused();
    test_states();
    test_save_memory();
    test_file();
    test_time_and_places();
    fresh();
    return g_bad != 0;
}
