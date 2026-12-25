/* Host test of the Toolbox side of the recording window (source/copland/system/sound_recorder_mac.c, included
 * here) with a made-up Toolbox and input: the event loop and the playing channel. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../source/copland/system/sound_recorder_mac.c"

static int g_bad;
#define CHECK(x) do { if (!(x)) { g_bad++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

#define DIALOG ((WindowRef)(uintptr_t)0x1000u)
#define OTHER  ((WindowRef)(uintptr_t)0x2000u)

static struct {
    int channel, playing, status_error;
    int other_dirty, updating_other, waits, other_events, step, filter_takes, filtered;
    int sound_handle_live;
    uint32_t recorded, ticks, limit;
    int high_level, ends_at, click_turn[4];
    uint32_t click_at[4];
    void *port;
} t;

static void *g_masters[8];
static uint32_t g_sizes[8];

static int slot(Handle h)
{
    return (int)(h - g_masters);
}

Handle NewHandle(int32_t size)
{
    int i;

    for (i = 0; i < 8 && g_masters[i] != 0; i++) {
    }
    if (i == 8 || size <= 0 || (g_masters[i] = calloc(1, (size_t)size)) == 0) {
        return 0;
    }
    g_sizes[i] = (uint32_t)size;
    return &g_masters[i];
}

void DisposeHandle(Handle h)
{
    int i = slot(h);

    if (g_sizes[i] > 100000u) { /* the sound */
        CHECK(!t.channel);
    }
    free(g_masters[i]);
    g_masters[i] = 0;
}

int32_t GetHandleSize(Handle h) { return (int32_t)g_sizes[slot(h)]; }
void SetHandleSize(Handle h, int32_t size) { CHECK(!t.channel); g_sizes[slot(h)] = (uint32_t)size; }
int16_t MemError(void) { return 0; }
int8_t HGetState(Handle h) { (void)h; return 0; }
void HSetState(Handle h, int8_t state) { (void)h; (void)state; }
void HLock(Handle h) { (void)h; }
int32_t MaxMem(int32_t *grow) { *grow = 0; return 0x40000; }
int32_t CallUniversalProc(void *routine, uint32_t procInfo, ...)
{
    va_list args;
    EventRecord *e;

    (void)routine;
    va_start(args, procInfo);
    (void)va_arg(args, WindowRef);
    e = va_arg(args, EventRecord *);
    va_end(args);
    if (t.filter_takes && e->what == updateEvt) {
        t.filtered++;
        return 1;
    }
    return 0;
}
int16_t GetFPos(int16_t file, int32_t *position) { (void)file; *position = 0; return 0; }
int16_t SetFPos(int16_t file, int16_t mode, int32_t offset) { (void)file; (void)mode; (void)offset; return 0; }
int16_t GetEOF(int16_t file, int32_t *end) { (void)file; *end = 0; return 0; }
int16_t SetEOF(int16_t file, int32_t end) { (void)file; (void)end; return 0; }
int16_t FSWrite(int16_t file, int32_t *count, const void *data) { (void)file; (void)count; (void)data; return 0; }
int16_t FSRead(int16_t file, int32_t *count, void *data) { (void)file; (void)count; (void)data; return 0; }
int16_t GetVRefNum(int16_t file, int16_t *volume) { (void)file; *volume = -1; return 0; }
int16_t GetVInfo(int16_t drive, uint8_t *name, int16_t *volume, int32_t *free_bytes)
{ (void)drive; (void)name; *volume = -1; *free_bytes = 0; return 0; }
uint32_t TickCount(void) { return t.ticks += 2u; }
void SysBeep(int16_t duration) { (void)duration; }
uint8_t StillDown(void) { return 0; }
void GetMouse(uint32_t *point) { *point = 0; }
void GlobalToLocal(uint32_t *point) { (void)point; }
int16_t FindWindow(uint32_t point, WindowRef *window) { (void)point; *window = DIALOG; return 0; }
void BeginUpdate(WindowRef window) { t.updating_other = window == OTHER; }
void EndUpdate(WindowRef window)
{
    if (window == OTHER && t.updating_other) {
        t.other_dirty = 0;
    }
}
void GetPort(WindowRef *port) { *port = OTHER; }
void SetPort(WindowRef port) { t.port = port; }
WindowRef NewColorDialog(void *storage, const Rect *bounds, const uint8_t *title, uint8_t visible, int16_t proc,
                         WindowRef behind, uint8_t go_away, int32_t refCon, Handle items)
{
    (void)storage; (void)bounds; (void)title; (void)visible; (void)proc; (void)behind; (void)go_away; (void)refCon;
    DisposeHandle(items);
    return DIALOG;
}
void DisposeDialog(WindowRef dialog) { (void)dialog; }
void RGBForeColor(const RGBColor *colour) { (void)colour; }
void PaintRect(const Rect *r) { (void)r; }
void MoveTo(int16_t h, int16_t v) { (void)h; (void)v; }
void DrawString(const uint8_t *s) { (void)s; }
int16_t StringWidth(const uint8_t *s) { return (int16_t)(6 * s[0]); }
void TextFont(int16_t font) { (void)font; }
void TextSize(int16_t size) { (void)size; }
void TextMode(int16_t mode) { (void)mode; }
int16_t SndNewChannel(void **channel, int16_t synth, int32_t init, void *routine)
{ (void)synth; (void)init; (void)routine; *channel = &t; t.channel = 1; return 0; }
int16_t SndPlay(void *channel, Handle sound, uint8_t async) { (void)channel; (void)sound; (void)async; return 0; }
int16_t SndDoImmediate(void *channel, const SndCommand *command) { (void)channel; (void)command; return 0; }
int16_t SndChannelStatus(void *channel, int16_t length, SCStatus *status)
{
    (void)channel; (void)length;
    memset(status, 0, sizeof *status);
    status->busy = 1;
    return (int16_t)(t.status_error ? -50 : 0);
}
int16_t SndDisposeChannel(void *channel, uint8_t quiet) { (void)channel; (void)quiet; t.channel = 0; return 0; }
int16_t SPBGetIndexedDevice(int16_t count, uint8_t *name, void **icon) { (void)count; (void)icon; name[0] = 0; return 0; }
int16_t SPBOpenDevice(const uint8_t *name, int16_t permission, int32_t *refnum)
{ (void)name; (void)permission; *refnum = 1; return 0; }
int16_t SPBCloseDevice(int32_t refnum) { (void)refnum; return 0; }
int16_t SPBRecord(SPB *spb, uint8_t async) { (void)async; uint32_t most = t.limit != 0 ? t.limit : 1000u;
  t.recorded = spb->count < most ? spb->count : most; return 0; }
int16_t SPBRecordToFile(int16_t file, SPB *spb, uint8_t async) { (void)file; (void)spb; (void)async; return 0; }
int16_t SoundInputRecordRing(SPB *spb) { uint32_t most = t.limit != 0 ? t.limit : 1000u;
  t.recorded = spb->count < most ? spb->count : most; return 0; }
int16_t SoundInputTakeRing(int32_t refnum, uint32_t bytes) { (void)refnum; (void)bytes; return 0; }
int16_t SPBPauseRecording(int32_t refnum) { (void)refnum; return 0; }
int16_t SPBResumeRecording(int32_t refnum) { (void)refnum; return 0; }
int16_t SPBStopRecording(int32_t refnum) { (void)refnum; return 0; }
int16_t SPBGetRecordingStatus(int32_t refnum, int16_t *status, int16_t *meter, uint32_t *total,
                              uint32_t *samples, uint32_t *total_ms, uint32_t *ms)
{
    (void)refnum; (void)total; (void)total_ms; (void)ms;
    *status = (int16_t)(t.ends_at != 0 && t.waits >= t.ends_at ? 0 : 1); /* 0: over, as at the limit */
    *meter = 0;
    *samples = t.recorded;
    return 0;
}
int16_t SPBGetDeviceInfo(int32_t refnum, uint32_t selector, void *data) { (void)refnum; (void)selector; (void)data; return 0; }
int16_t SPBSetDeviceInfo(int32_t refnum, uint32_t selector, const void *data)
{ (void)refnum; (void)selector; (void)data; return 0; }

static void key(EventRecord *e, int character)
{
    e->what = keyDown;
    e->message = (uint32_t)character;
}

/* The script: an input event at its turn; else another window's update while it is pending (the Event Manager
 * gives input first and updates again and again until the window is validated); Escape at the last turn. A
 * high-level event is given out, and so gone, only to a mask that asks for it. */
uint8_t WaitNextEvent(uint16_t mask, EventRecord *e, uint32_t sleep, void *region)
{
    int i;

    (void)sleep; (void)region;
    memset(e, 0, sizeof *e);
    t.waits++;
    if (t.high_level && (mask & 0x0400u) != 0) {
        e->what = 23; /* kHighLevelEvent */
        t.high_level = 0;
        return 1;
    }
    for (i = 0; i < 4; i++) {
        if (t.click_turn[i] == t.waits) {
            e->what = 1; /* mouseDown */
            e->where = t.click_at[i];
            return 1;
        }
    }
    if (t.waits >= 200) {
        key(e, 27);
    } else if (t.other_dirty) {
        e->what = updateEvt;
        e->message = 0x2000u;
        t.other_events++;
    }
    return 1;
}

#define AT(h, v) ((uint32_t)(v) << 16 | (uint32_t)(h))
#define AT_RECORD AT(25, 25)
#define AT_STOP   AT(62, 25)
#define AT_SAVE   AT(260, 76)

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

int main(void)
{
    SRWindow w;
    void **given = 0;
    int i;

    /* another window's update is left pending; the loop goes on and Escape still ends it */
    t.other_dirty = 1;
    CHECK(sr_mac_record(0, 0, SI_FOURCC('b', 'e', 's', 't'), &given) == userCanceledErr);
    CHECK(t.other_dirty && t.other_events > 100 && given == 0);

    /* with the update pending a recording still ends by itself: Save, dead while it records, then works */
    memset(&t, 0, sizeof t);
    t.other_dirty = 1;
    t.click_turn[0] = 2;
    t.click_at[0] = AT_RECORD;
    t.ends_at = 10;
    t.click_turn[1] = 20;
    t.click_at[1] = AT_SAVE;
    CHECK(sr_mac_record(0, 0, SI_FOURCC('b', 'e', 's', 't'), &given) == noErr);
    CHECK(given != 0 && t.waits == 20 && t.other_dirty);
    DisposeHandle((Handle)given);

    /* and Stop works */
    memset(&t, 0, sizeof t);
    given = 0;
    t.other_dirty = 1;
    t.click_turn[0] = 2;
    t.click_at[0] = AT_RECORD;
    t.click_turn[1] = 10;
    t.click_at[1] = AT_STOP;
    t.click_turn[2] = 20;
    t.click_at[2] = AT_SAVE;
    CHECK(sr_mac_record(0, 0, SI_FOURCC('b', 'e', 's', 't'), &given) == noErr);
    CHECK(given != 0 && t.waits == 20 && t.other_dirty);
    DisposeHandle((Handle)given);

    /* a high-level event is still in the queue after the window is gone */
    memset(&t, 0, sizeof t);
    given = 0;
    t.high_level = 1;
    CHECK(sr_mac_record(0, 0, SI_FOURCC('b', 'e', 's', 't'), &given) == userCanceledErr);
    CHECK(t.high_level == 1);

    /* one the filter procedure takes is left to it */
    memset(&t, 0, sizeof t);
    t.other_dirty = 1;
    t.filter_takes = 1;
    CHECK(sr_begin_memory(&w, &g_mac, SI_FOURCC('b', 'e', 's', 't'), &given) == noErr);
    CHECK(run(&w, &t, 0) == userCanceledErr);
    CHECK(t.other_dirty && t.filtered > 0); /* not cleared here */

    /* a status that cannot be read once is not the end of the playing, and the channel goes before the sound */
    memset(&t, 0, sizeof t);
    t.limit = 100000u; /* more than the clock passes in the ticks below */
    given = 0;
    CHECK(sr_begin_memory(&w, &g_mac, SI_FOURCC('b', 'e', 's', 't'), &given) == noErr);
    sr_item(&w, SR_RECORD);
    sr_item(&w, SR_STOP);
    sr_item(&w, SR_PLAY);
    CHECK(w.state == SR_PLAYING && t.channel);
    t.status_error = 1;
    sr_tick(&w);
    CHECK(w.state == SR_PLAYING);
    t.status_error = 0;
    for (i = 0; i < 5; i++) {
        sr_tick(&w);
        CHECK(w.state == SR_PLAYING);
    }
    sr_item(&w, SR_CANCEL);
    CHECK(!t.channel);
    CHECK(sr_finish(&w) == userCanceledErr);

    /* one that keeps failing does not hold the window in the playing state: the clock ends it */
    memset(&t, 0, sizeof t);
    t.limit = 100000u;
    given = 0;
    CHECK(sr_begin_memory(&w, &g_mac, SI_FOURCC('b', 'e', 's', 't'), &given) == noErr);
    sr_item(&w, SR_RECORD);
    sr_item(&w, SR_STOP);
    sr_item(&w, SR_PLAY);
    t.status_error = 1;
    for (i = 0; i < 1000 && w.state == SR_PLAYING; i++) {
        sr_tick(&w);
    }
    CHECK(w.state == SR_STOPPED && i > 5 && w.played >= t.recorded);
    sr_item(&w, SR_CANCEL);
    CHECK(sr_finish(&w) == userCanceledErr);

    printf("%s\n", g_bad ? "FAILED" : "OK");
    return g_bad != 0;
}
