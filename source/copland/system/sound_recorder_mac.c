/*
 * The recording window in Copland: the Toolbox side of include/copland/sound_recorder.h. PowerPC only.
 *
 * Part of the library "SoundInput": SndRecord and SndRecordToFile (sound_input_copland.c) come here. The window
 * is a colour dialog, so that the drawing keeps its greys. The Sound Manager's playing calls are taken from
 * InterfaceLib (the library's caller, SoundBundle, is where they live).
 *
 * 68K programs reach these calls through SoundBundle like PowerPC ones; the only thing of theirs that is called
 * back is the filter procedure, through CallUniversalProc.
 */
#include <stdint.h>

#include "sound_input_core.h"
#include "sound_recorder.h"

typedef struct {
    int16_t top, left, bottom, right;
} Rect;
typedef struct {
    uint16_t red, green, blue;
} RGBColor;
#pragma pack(push, 2)
typedef struct {
    uint16_t what;
    uint32_t message, when, where;
    uint16_t modifiers;
} EventRecord;
typedef struct {
    uint32_t start, end, current;
    uint8_t busy, disposed, paused, unused;
    uint32_t attributes;
    int32_t load;
} SCStatus;
typedef struct {
    uint16_t cmd;
    int16_t param1;
    int32_t param2;
} SndCommand;
#pragma pack(pop)
typedef uint8_t *WindowRef;
typedef void **Handle;

enum { mouseDown = 1, keyDown = 3, autoKey = 5, updateEvt = 6, cmdKey = 0x100, everyEvent = 0xFFFF, highLevelEventMask = 0x0400 };
enum { dBoxProc = 1, fsFromStart = 1, pauseCmd = 11, resumeCmd = 12, sampledSynth = 5 };
#define SR_FILTER_PROC 0x00000FD0u /* uppModalFilterProcInfo */

extern int32_t CallUniversalProc(void *routine, uint32_t procInfo, ...);
extern Handle NewHandle(int32_t size);
extern int32_t GetHandleSize(Handle h);
extern void SetHandleSize(Handle h, int32_t size);
extern int16_t MemError(void);
extern void DisposeHandle(Handle h);
extern int8_t HGetState(Handle h);
extern void HSetState(Handle h, int8_t state);
extern void HLock(Handle h);
extern int32_t MaxMem(int32_t *grow);
extern int16_t GetFPos(int16_t file, int32_t *position);
extern int16_t SetFPos(int16_t file, int16_t mode, int32_t offset);
extern int16_t GetEOF(int16_t file, int32_t *end);
extern int16_t SetEOF(int16_t file, int32_t end);
extern int16_t FSWrite(int16_t file, int32_t *count, const void *data);
extern int16_t FSRead(int16_t file, int32_t *count, void *data);
extern int16_t GetVRefNum(int16_t file, int16_t *volume);
extern int16_t GetVInfo(int16_t drive, uint8_t *name, int16_t *volume, int32_t *free);
extern uint32_t TickCount(void);
extern void SysBeep(int16_t duration);
extern uint8_t WaitNextEvent(uint16_t mask, EventRecord *event, uint32_t sleep, void *region);
extern uint8_t StillDown(void);
extern void GetMouse(uint32_t *point);
extern void GlobalToLocal(uint32_t *point);
extern int16_t FindWindow(uint32_t point, WindowRef *window);
extern void BeginUpdate(WindowRef window);
extern void EndUpdate(WindowRef window);
extern void GetPort(WindowRef *port);
extern void SetPort(WindowRef port);
extern WindowRef NewColorDialog(void *storage, const Rect *bounds, const uint8_t *title, uint8_t visible, int16_t proc,
                           WindowRef behind, uint8_t go_away, int32_t refCon, Handle items);
extern void DisposeDialog(WindowRef dialog);
extern void RGBForeColor(const RGBColor *colour);
extern void PaintRect(const Rect *r);
extern void MoveTo(int16_t h, int16_t v);
extern void DrawString(const uint8_t *s);
extern int16_t StringWidth(const uint8_t *s);
extern void TextFont(int16_t font);
extern void TextSize(int16_t size);
extern void TextMode(int16_t mode);
extern int16_t SndNewChannel(void **channel, int16_t synth, int32_t init, void *routine);
extern int16_t SndPlay(void *channel, Handle sound, uint8_t async);
extern int16_t SndDoImmediate(void *channel, const SndCommand *command);
extern int16_t SndChannelStatus(void *channel, int16_t length, SCStatus *status);
extern int16_t SndDisposeChannel(void *channel, uint8_t quiet);

/* the library's own calls (sound_input_copland.c) */
extern int16_t SPBGetIndexedDevice(int16_t count, uint8_t *name, void **icon);
extern int16_t SPBOpenDevice(const uint8_t *name, int16_t permission, int32_t *refnum);
extern int16_t SPBCloseDevice(int32_t refnum);
extern int16_t SPBRecord(SPB *spb, uint8_t async);
extern int16_t SPBRecordToFile(int16_t file, SPB *spb, uint8_t async);
extern int16_t SoundInputRecordRing(SPB *spb);
extern int16_t SoundInputTakeRing(int32_t refnum, uint32_t bytes);
extern int16_t SPBPauseRecording(int32_t refnum);
extern int16_t SPBResumeRecording(int32_t refnum);
extern int16_t SPBStopRecording(int32_t refnum);
extern int16_t SPBGetRecordingStatus(int32_t refnum, int16_t *status, int16_t *meter, uint32_t *total,
                                     uint32_t *samples, uint32_t *total_ms, uint32_t *ms);
extern int16_t SPBGetDeviceInfo(int32_t refnum, uint32_t selector, void *data);
extern int16_t SPBSetDeviceInfo(int32_t refnum, uint32_t selector, const void *data);

/* One window at a time: it is modal. */
typedef struct {
    int32_t ref;
    SPB spb;
    int16_t channels, size, twos, meter[2]; /* the device as it was; 'lmet' answers on/off and the level */
    uint32_t rate;
    void *channel;
    Handle play;          /* a sound made for playing from a file */
    uint32_t play_from, play_bytes, byte_rate, held_at;
    int8_t state;         /* HGetState of the sound's handle */
} Mac;

static Mac g_mac;

#define SEL(a, b, c, d) SI_FOURCC(a, b, c, d)

int16_t sr_host_open(void *context, const SRFormat *format)
{
    Mac *m = context;
    uint8_t name[256];
    int16_t err, v;
    uint32_t rate = format->rate << 16;

    if (SPBGetIndexedDevice(1, name, 0) != noErr) {
        return siNoSoundInHardware; /* HYPOTHESIS: 7.5.5 has not been measured without an input */
    }
    err = SPBOpenDevice(0, siWritePermission, &m->ref);
    if (err != noErr) {
        /* this program already records with it: "busy", like another program's (HYPOTHESIS) */
        return err == permErr ? (int16_t)siDeviceBusyErr : err;
    }
    (void)SPBGetDeviceInfo(m->ref, SEL('c', 'h', 'a', 'n'), &m->channels);
    (void)SPBGetDeviceInfo(m->ref, SEL('s', 's', 'i', 'z'), &m->size);
    (void)SPBGetDeviceInfo(m->ref, SEL('s', 'r', 'a', 't'), &m->rate);
    (void)SPBGetDeviceInfo(m->ref, SEL('t', 'w', 'o', 's'), &m->twos);
    (void)SPBGetDeviceInfo(m->ref, SEL('l', 'm', 'e', 't'), m->meter);
    err = SPBSetDeviceInfo(m->ref, SEL('c', 'h', 'a', 'n'), &format->channels);
    if (err == noErr) {
        err = SPBSetDeviceInfo(m->ref, SEL('s', 's', 'i', 'z'), &format->size);
    }
    if (err == noErr) {
        err = SPBSetDeviceInfo(m->ref, SEL('s', 'r', 'a', 't'), &rate);
    }
    if (err != noErr) {
        sr_host_close(m);
        return err;
    }
    v = (int16_t)format->twos;
    (void)SPBSetDeviceInfo(m->ref, SEL('t', 'w', 'o', 's'), &v);
    v = 1;
    (void)SPBSetDeviceInfo(m->ref, SEL('l', 'm', 'e', 't'), &v);
    m->byte_rate = format->rate * (uint32_t)format->channels * ((uint32_t)format->size / 8u);
    return noErr;
}

void sr_host_close(void *context)
{
    Mac *m = context;

    sr_host_play_stop(m);
    (void)SPBSetDeviceInfo(m->ref, SEL('c', 'h', 'a', 'n'), &m->channels);
    (void)SPBSetDeviceInfo(m->ref, SEL('s', 's', 'i', 'z'), &m->size);
    (void)SPBSetDeviceInfo(m->ref, SEL('s', 'r', 'a', 't'), &m->rate);
    (void)SPBSetDeviceInfo(m->ref, SEL('t', 'w', 'o', 's'), &m->twos);
    (void)SPBSetDeviceInfo(m->ref, SEL('l', 'm', 'e', 't'), &m->meter[0]);
    (void)SPBCloseDevice(m->ref);
}

int16_t sr_host_record(void *context, uint8_t *buffer, int16_t file, uint32_t bytes)
{
    Mac *m = context;

    m->spb.inRefNum = m->ref;
    m->spb.count = bytes;
    m->spb.milliseconds = 0;
    m->spb.bufferLength = buffer != 0 ? bytes : 0u;
    m->spb.bufferPtr = buffer;
    m->spb.completionRoutine = 0;
    m->spb.interruptRoutine = 0;
    return buffer != 0 ? SPBRecord(&m->spb, 1) : SPBRecordToFile(file, &m->spb, 1);
}

int16_t sr_host_record_ring(void *context, uint8_t *ring, uint32_t size, uint32_t limit)
{
    Mac *m = context;

    m->spb.inRefNum = m->ref;
    m->spb.count = limit;
    m->spb.milliseconds = 0;
    m->spb.bufferLength = size;
    m->spb.bufferPtr = ring;
    m->spb.completionRoutine = 0;
    m->spb.interruptRoutine = 0;
    return SoundInputRecordRing(&m->spb);
}

void sr_host_take(void *context, uint32_t bytes) { (void)SoundInputTakeRing(((Mac *)context)->ref, bytes); }

void sr_host_pause(void *context) { (void)SPBPauseRecording(((Mac *)context)->ref); }
void sr_host_resume(void *context) { (void)SPBResumeRecording(((Mac *)context)->ref); }
void sr_host_stop(void *context) { (void)SPBStopRecording(((Mac *)context)->ref); }

void sr_host_status(void *context, int *running, uint32_t *done, uint8_t *meter)
{
    Mac *m = context;
    int16_t status = 0, level = 0;
    uint32_t bytes = *done;

    if (SPBGetRecordingStatus(m->ref, &status, &level, 0, &bytes, 0, 0) != noErr) {
        status = 0;
    }
    *running = status > 0;
    *done = bytes;
    *meter = (uint8_t)(level < 0 ? 0 : level > 255 ? 255 : level);
}

/* ---- playing ---------------------------------------------------------------------------------------------- */
/* What was recorded into the file, as much of it as memory takes (HYPOTHESIS: 7.5.5 plays it all). */
static int16_t load(Mac *m, const SRWindow *w, int32_t from)
{
    int16_t length = 0;
    uint32_t bytes = w->done, room;
    int32_t count, back = 0;
    uint8_t *p;
    uint32_t i;
    int16_t err;

    if (w->format.compress) {
        length = (int16_t)SI_IMA_SND_BYTES;
        bytes = w->packets; /* what is in the file is packets */
    } else {
        (void)si_snd_header(0, 0, w->format.channels, w->format.rate << 16, w->format.size, SEL('N', 'O', 'N', 'E'),
                            60, 0, &length);
    }
    room = sr_room(m);
    room = room > SR_HEAP_RESERVE ? room - SR_HEAP_RESERVE : 0u;
    if (room <= (uint32_t)length + 4u) {
        return memFullErr;
    }
    if (bytes > room - (uint32_t)length) {
        bytes = (room - (uint32_t)length) & ~3u;
    }
    if (w->format.compress) {
        bytes -= bytes % (SI_IMA_PACKET * (uint32_t)w->format.channels);
    }
    m->play = NewHandle((int32_t)((uint32_t)length + bytes));
    if (m->play == 0) {
        return memFullErr;
    }
    HLock(m->play);
    p = (uint8_t *)*m->play;
    (void)GetFPos(w->file, &back);
    count = (int32_t)bytes;
    err = SetFPos(w->file, fsFromStart, from);
    if (err == noErr) {
        err = FSRead(w->file, &count, p + length);
    }
    (void)SetFPos(w->file, fsFromStart, back);
    if (err == noErr && w->format.size == 8) {
        for (i = 0; i < bytes; i++) {
            p[(uint32_t)length + i] ^= 0x80u; /* the file's samples are signed, a 'snd ' wants them offset */
        }
    }
    if (err == noErr && w->format.compress) {
        si_ima_snd_header(p, (uint32_t)w->format.channels, w->format.rate << 16, 60,
                          bytes / (SI_IMA_PACKET * (uint32_t)w->format.channels));
    } else if (err == noErr) {
        err = si_snd_header(p, (uint32_t)length, w->format.channels, w->format.rate << 16, w->format.size,
                            SEL('N', 'O', 'N', 'E'), 60, bytes, &length);
    }
    if (err != noErr) {
        DisposeHandle(m->play);
        m->play = 0;
    }
    return err;
}

int16_t sr_host_play(void *context, const SRWindow *w, void **handle, int32_t from)
{
    Mac *m = context;
    int16_t err;

    sr_host_play_stop(m);
    if (handle == 0) {
        err = load(m, w, from);
        if (err != noErr) {
            return err;
        }
        handle = m->play;
    }
    err = SndNewChannel(&m->channel, sampledSynth, 0, 0);
    if (err == noErr) {
        err = SndPlay(m->channel, handle, 1);
    }
    if (err != noErr) {
        sr_host_play_stop(m);
        return err;
    }
    m->play_from = TickCount();
    m->play_bytes = w->done;
    m->held_at = 0;
    return noErr;
}

void sr_host_play_hold(void *context, int hold)
{
    Mac *m = context;
    SndCommand c = {0, 0, 0};

    if (m->channel == 0) {
        return;
    }
    c.cmd = (uint16_t)(hold ? pauseCmd : resumeCmd);
    (void)SndDoImmediate(m->channel, &c);
    if (hold) {
        m->held_at = TickCount();
    } else {
        m->play_from += TickCount() - m->held_at;
        m->held_at = 0;
    }
}

void sr_host_play_stop(void *context)
{
    Mac *m = context;

    if (m->channel != 0) {
        (void)SndDisposeChannel(m->channel, 1);
        m->channel = 0;
    }
    if (m->play != 0) {
        DisposeHandle(m->play);
        m->play = 0;
    }
}

int sr_host_playing(void *context, uint32_t *played)
{
    Mac *m = context;
    SCStatus status;
    uint32_t ticks;
    int16_t err;

    if (m->channel == 0) {
        return 0;
    }
    err = SndChannelStatus(m->channel, (int16_t)sizeof status, &status);
    ticks = (m->held_at != 0 ? m->held_at : TickCount()) - m->play_from;
    *played = ticks / 60u * m->byte_rate + ticks % 60u * m->byte_rate / 60u; /* by the clock */
    if (*played > m->play_bytes) {
        *played = m->play_bytes;
    }
    if (err != noErr) {
        return *played < m->play_bytes; /* the clock says when it is over */
    }
    return status.busy != 0 || status.paused != 0;
}

void sr_host_beep(void *context)
{
    (void)context;
    SysBeep(1);
}

/* ---- memory and files ------------------------------------------------------------------------------------- */
void **sr_host_new_handle(void *context, uint32_t bytes) { (void)context; return NewHandle((int32_t)bytes); }
uint32_t sr_host_handle_size(void *context, void **h) { (void)context; return (uint32_t)GetHandleSize(h); }
void sr_host_dispose_handle(void *context, void **h) { (void)context; DisposeHandle(h); }
uint32_t sr_host_largest_block(void *context)
{
    int32_t growth = 0;

    (void)context;
    return (uint32_t)MaxMem(&growth);
}

uint32_t sr_host_heap_growth(void *context)
{
    int32_t growth = 0;

    (void)context;
    (void)MaxMem(&growth);
    return growth > 0 ? (uint32_t)growth : 0u;
}

int16_t sr_host_set_handle_size(void *context, void **h, uint32_t bytes)
{
    (void)context;
    SetHandleSize(h, (int32_t)bytes);
    return MemError();
}

void sr_host_lock(void *context, void **h)
{
    Mac *m = context;

    m->state = HGetState(h);
    HLock(h);
}

void sr_host_unlock(void *context, void **h)
{
    HSetState(h, ((Mac *)context)->state);
}

int16_t sr_host_get_position(void *c, int16_t file, int32_t *p) { (void)c; return GetFPos(file, p); }
int16_t sr_host_set_position(void *c, int16_t file, int32_t p) { (void)c; return SetFPos(file, fsFromStart, p); }
int16_t sr_host_get_end(void *c, int16_t file, int32_t *end) { (void)c; return GetEOF(file, end); }
int16_t sr_host_set_end(void *c, int16_t file, int32_t end) { (void)c; return SetEOF(file, end); }

int16_t sr_host_write(void *context, int16_t file, const void *data, uint32_t bytes)
{
    int32_t count = (int32_t)bytes;

    (void)context;
    return FSWrite(file, &count, data);
}

int16_t sr_host_free_space(void *context, int16_t file, uint32_t *bytes)
{
    int16_t volume = 0;
    int32_t free = 0;
    uint8_t name[32];
    int16_t err;

    (void)context;
    err = GetVRefNum(file, &volume);
    if (err == noErr) {
        err = GetVInfo(volume, name, &volume, &free);
    }
    *bytes = (uint32_t)free;
    return err;
}

/* ---- drawing ---------------------------------------------------------------------------------------------- */
static void colour(uint32_t rgb)
{
    RGBColor c;

    c.red = (uint16_t)(((rgb >> 16) & 0xFFu) * 257u);
    c.green = (uint16_t)(((rgb >> 8) & 0xFFu) * 257u);
    c.blue = (uint16_t)((rgb & 0xFFu) * 257u);
    RGBForeColor(&c);
}

void sr_host_box(void *context, int top, int left, int bottom, int right, uint32_t rgb)
{
    Rect r;

    (void)context;
    r.top = (int16_t)top;
    r.left = (int16_t)left;
    r.bottom = (int16_t)bottom;
    r.right = (int16_t)right;
    colour(rgb);
    PaintRect(&r);
}

void sr_host_text(void *context, int h, int v, const char *text, int centre, int small, uint32_t rgb)
{
    uint8_t p[32];
    int n = 0;

    (void)context;
    while (text[n] != 0 && n < 31) {
        p[n + 1] = (uint8_t)text[n];
        n++;
    }
    p[0] = (uint8_t)n;
    TextFont((int16_t)(small ? 3 /* Geneva */ : 0 /* the system font */));
    TextSize((int16_t)(small ? 9 : 12));
    TextMode(1 /* srcOr */);
    colour(rgb);
    MoveTo((int16_t)(centre ? h - StringWidth(p) / 2 : h), (int16_t)v);
    DrawString(p);
}

/* ---- the window ------------------------------------------------------------------------------------------- */
/* A dialog with one user item for each control, so that a filter procedure finds what it expects. */
static Handle item_list(void)
{
    static const int16_t boxes[SR_ITEMS][4] = { /* top, left, bottom, right */
        {66, 230, 86, 294}, {34, 230, 54, 294}, {10, 10, 39, 40}, {10, 47, 39, 77}, {10, 84, 39, 114},
        {10, 121, 39, 151}};
    Handle h = NewHandle(2 + SR_ITEMS * 14);
    uint8_t *p;
    int i, k;

    if (h == 0) {
        return 0;
    }
    p = (uint8_t *)*h;
    p[0] = 0;
    p[1] = SR_ITEMS - 1;
    for (i = 0; i < SR_ITEMS; i++) {
        uint8_t *item = p + 2 + i * 14;

        for (k = 0; k < 14; k++) {
            item[k] = 0;
        }
        for (k = 0; k < 4; k++) {
            item[4 + 2 * k] = (uint8_t)(boxes[i][k] >> 8);
            item[5 + 2 * k] = (uint8_t)boxes[i][k];
        }
    }
    return h;
}

/* What the picture depends on: it is drawn again only when this changes. */
static uint32_t shown(const SRWindow *w)
{
    char t[16];
    uint32_t bar = w->state == SR_PLAYING || w->state == SR_PLAY_HELD ? w->played : w->done;

    sr_elapsed_text(w, t);
    return (uint32_t)w->state << 28 ^ (uint32_t)w->meter / 32u << 24 ^ bar / (w->capacity / 138u + 1u) << 16 ^
           (uint32_t)(t[7] + 16 * t[6]) << 8 ^ (uint32_t)(w->done != 0);
}

/* 1: released inside the control it was pressed on. */
static int track(SRWindow *w, SRItem item)
{
    uint32_t p = 0;
    int inside = 1;

    while (StillDown()) {
        sr_tick(w); /* a recording goes on while the button is held */
        GetMouse(&p);
        inside = sr_hit((int16_t)p, (int16_t)(p >> 16)) == item;
    }
    return inside;
}

static int16_t run(SRWindow *w, void *filter, uint32_t corner)
{
    Rect r;
    WindowRef dialog, before = 0, hit;
    Handle items = item_list();
    uint32_t last, now;
    EventRecord e;
    int16_t item;

    if (items == 0) {
        (void)sr_finish(w);
        return memFullErr;
    }
    /* the corner is a Point: v in the high word. HYPOTHESIS: taken as it is, also partly off the screen. */
    r.top = (int16_t)(corner >> 16);
    r.left = (int16_t)corner;
    r.bottom = (int16_t)(r.top + SR_HEIGHT);
    r.right = (int16_t)(r.left + SR_WIDTH);
    GetPort(&before);
    dialog = NewColorDialog(0, &r, (const uint8_t *)"", 1, dBoxProc, (WindowRef)-1, 0, 0, items);
    if (dialog == 0) {
        DisposeHandle(items);
        (void)sr_finish(w);
        return memFullErr;
    }
    SetPort(dialog);
    sr_draw(w);
    last = shown(w);
    while (w->state != SR_DONE) {
        /* not the high-level events: an Apple event (a quit, say) stays queued for the program's own loop */
        (void)WaitNextEvent(everyEvent & ~highLevelEventMask, &e, 2, 0);
        item = 0;
        if (filter != 0 && (CallUniversalProc(filter, SR_FILTER_PROC, dialog, &e, &item) & 0xFF) != 0) {
            if (item >= 1 && item <= SR_ITEMS) {
                sr_item(w, (SRItem)item);
            }
        } else if (e.what == updateEvt && (WindowRef)(uintptr_t)e.message == dialog) {
            SetPort(dialog);
            BeginUpdate(dialog);
            sr_draw(w);
            EndUpdate(dialog);
        } else if (e.what == mouseDown) {
            (void)FindWindow(e.where, &hit);
            if (hit != dialog) {
                SysBeep(1); /* modal */
            } else {
                uint32_t p = e.where;
                SRItem pressed;

                SetPort(dialog);
                GlobalToLocal(&p);
                pressed = sr_hit((int16_t)p, (int16_t)(p >> 16));
                if (pressed != SR_NOTHING && sr_enabled(w, pressed) && track(w, pressed)) {
                    sr_item(w, pressed);
                }
            }
        } else if (e.what == keyDown || e.what == autoKey) {
            sr_item(w, sr_key(w, (int)(e.message & 0xFFu), (e.modifiers & cmdKey) != 0));
        }
        /* Another window's update that the filter did not take is left pending: validating it here would mean the
         * program never repaints it. It comes back on every turn and keeps null events away, so the regular work
         * below runs whatever the event was. */
        if (w->state != SR_DONE) {
            sr_tick(w);
            now = shown(w);
            if (now != last) {
                SetPort(dialog);
                sr_draw(w);
                last = now;
            }
        }
    }
    DisposeDialog(dialog);
    SetPort(before);
    return sr_finish(w);
}

int16_t sr_mac_record(void *filter, uint32_t corner, uint32_t quality, void ***sndHandle)
{
    SRWindow w;
    int16_t err = sr_begin_memory(&w, &g_mac, quality, sndHandle);

    return err != noErr ? err : run(&w, filter, corner);
}

int16_t sr_mac_record_to_file(void *filter, uint32_t corner, uint32_t quality, int16_t fRefNum)
{
    SRWindow w;
    int16_t err = sr_begin_file(&w, &g_mac, quality, fRefNum);

    return err != noErr ? err : run(&w, filter, corner);
}
