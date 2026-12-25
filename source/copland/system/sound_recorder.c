/*
 * The recording window behind SndRecord and SndRecordToFile (include/copland/sound_recorder.h): its states,
 * the storage, and the drawing. No Toolbox call here. What it follows, and what is a guess:
 * documentation/research/findings/Sound_Recording_Window.md
 */
#include "sound_recorder.h"
#include "sound_ima.h"
#include "sound_input_core.h"

enum { SR_DSK_FUL = -34 };

#define SR_NONE SI_FOURCC('N', 'O', 'N', 'E')
#define SR_MIDDLE_C 60

int sr_format(uint32_t quality, int to_file, SRFormat *format)
{
    format->rate = 22050;
    format->channels = 1;
    format->size = 8;
    format->twos = to_file != 0; /* AIFF's 8-bit samples are signed, those of a 'snd ' are not */
    format->compress = 0;
    if (quality == SI_FOURCC('c', 'd', ' ', ' ')) {
        format->rate = 44100;
        format->channels = 2;
        format->size = 16;
        return 1;
    }
    /* 'betr' and 'good' are compressed on 7.5.5 (MACE 3:1 and 6:1). We have no MACE compressor: they ask for our
     * IMA 4:1, which is made from 16-bit samples. */
    if (quality == SI_FOURCC('b', 'e', 't', 'r') || quality == SI_FOURCC('g', 'o', 'o', 'd')) {
        format->size = 16;
        format->compress = 1;
        return 1;
    }
    return quality == SI_FOURCC('b', 'e', 's', 't');
}

static uint32_t frame_bytes(const SRWindow *w)
{
    return (uint32_t)w->format.channels * ((uint32_t)w->format.size / 8u);
}

static uint32_t second_bytes(const SRWindow *w)
{
    return w->format.rate * frame_bytes(w);
}

/* ---- begin and end ---------------------------------------------------------------------------------------- */
static void clear(SRWindow *w, void *context, int to_file)
{
    w->context = context;
    w->to_file = to_file;
    w->file = 0;
    w->handle_out = 0;
    w->handle = 0;
    w->own_handle = 0;
    w->header = w->capacity = w->done = w->played = 0;
    w->ring = 0;
    w->ring_size = w->packed = w->packets = 0;
    w->ima[0].predictor = w->ima[0].index = w->ima[1].predictor = w->ima[1].index = 0;
    w->format.compress = 0;
    w->mark = w->end = 0;
    w->state = SR_EMPTY;
    w->meter = 0;
    w->result = userCanceledErr;
}

static int gives(void *context, uint32_t bytes)
{
    void **h = sr_host_new_handle(context, bytes);

    if (h == 0) {
        return 0;
    }
    sr_host_dispose_handle(context, h);
    return 1;
}

/* MaxMem and MaxBlock look at the heap as it is. A program that has not called MaxApplZone has a small one that
 * NewHandle makes larger, so what there is room for is what NewHandle grants: asked for, not worked out. */
uint32_t sr_room(void *context)
{
    uint32_t got = sr_host_largest_block(context), growth = sr_host_heap_growth(context), most, half;

    if (got >= SR_ROOM_MOST) {
        return SR_ROOM_MOST;
    }
    most = growth > SR_ROOM_MOST - got ? SR_ROOM_MOST : got + growth;
    if (most == got || gives(context, most)) {
        return most;
    }
    while (most - got > SR_ROOM_STEP) {
        half = got + (most - got) / 2u;
        if (gives(context, half)) {
            got = half;
        } else {
            most = half;
        }
    }
    return got;
}

static void ring_free(SRWindow *w)
{
    if (w->ring != 0) {
        sr_host_dispose_handle(w->context, w->ring);
        w->ring = 0;
    }
}

/* The ring, taken before the sound's own room so that there is memory for it. Without one the recording is not
 * compressed: 8-bit sound, as 'best'. */
static void ring_prepare(SRWindow *w)
{
    uint32_t room = sr_room(w->context), size = SR_RING_MOST;
    /* where the sound's handle also comes from this heap, it must still get what the window asks for */
    int made = !w->to_file && *w->handle_out == 0;

    room = room > SR_HEAP_RESERVE ? room - SR_HEAP_RESERVE : 0u;
    while (size > SR_RING_LEAST && size > room / 4u) {
        size /= 2u;
    }
    while (room >= SR_RING_LEAST + (made ? SR_LEAST + SI_IMA_SND_BYTES : 0u)) {
        w->ring = sr_host_new_handle(w->context, size);
        if (w->ring != 0 || size <= SR_RING_LEAST) {
            break;
        }
        size /= 2u;
    }
    if (w->ring == 0) {
        w->format.size = 8;
        w->format.compress = 0;
        return;
    }
    w->ring_size = size;
    sr_host_lock(w->context, w->ring); /* gone with the window: never unlocked */
}

static int16_t open_input(SRWindow *w, uint32_t quality)
{
    int16_t err;

    if (!sr_format(quality, w->to_file, &w->format)) {
        return siUnknownQuality;
    }
    if (w->format.compress) {
        ring_prepare(w);
    }
    err = sr_host_open(w->context, &w->format);
    if (err != noErr) {
        ring_free(w);
    }
    return err;
}

/* 16-bit sample bytes whose packets fit into 'room' bytes. */
static uint32_t packed_room(const SRWindow *w, uint32_t room)
{
    return room / (SI_IMA_PACKET * (uint32_t)w->format.channels) * (SI_IMA_FRAMES * frame_bytes(w));
}

static int16_t memory_room(SRWindow *w)
{
    int16_t length = 0;
    uint32_t size;

    (void)si_snd_header(0, 0, w->format.channels, w->format.rate << 16, w->format.size, SR_NONE, SR_MIDDLE_C, 0,
                        &length);
    w->header = w->format.compress ? SI_IMA_SND_BYTES : (uint32_t)length;
    if (*w->handle_out != 0) {
        /* the program's own handle: its size is the limit */
        w->handle = *w->handle_out;
        size = sr_host_handle_size(w->context, w->handle);
        if (size < w->header + (w->format.compress ? SI_IMA_PACKET * (uint32_t)w->format.channels : frame_bytes(w))) {
            return memFullErr; /* HYPOTHESIS */
        }
    } else {
        size = sr_room(w->context);
        size = size > SR_HEAP_RESERVE ? size - SR_HEAP_RESERVE : 0u;
        if (size < w->header + SR_LEAST) {
            return memFullErr;
        }
        w->handle = sr_host_new_handle(w->context, size);
        if (w->handle == 0) {
            return memFullErr;
        }
        w->own_handle = 1;
    }
    w->capacity = w->format.compress ? packed_room(w, size - w->header)
                                     : (size - w->header) - (size - w->header) % frame_bytes(w);
    sr_host_lock(w->context, w->handle);
    return noErr;
}

int16_t sr_begin_memory(SRWindow *w, void *context, uint32_t quality, void ***sndHandle)
{
    int16_t err;

    clear(w, context, 0);
    if (sndHandle == 0) {
        return paramErr;
    }
    w->handle_out = sndHandle;
    err = open_input(w, quality);
    if (err != noErr) {
        return err;
    }
    err = memory_room(w);
    if (err != noErr) {
        ring_free(w);
        sr_host_close(context);
    }
    return err;
}

/* The file's length and position as before the call. Bytes already written over an existing part of the file
 * stay written. */
static void restore_file(const SRWindow *w)
{
    (void)sr_host_set_end(w->context, w->file, w->end);
    (void)sr_host_set_position(w->context, w->file, w->mark);
}

static int16_t file_room(SRWindow *w)
{
    uint8_t blank[SI_IMA_AIFC_BYTES]; /* the longer of the two headers */
    uint32_t room = 0, i;
    int16_t err;

    err = sr_host_get_position(w->context, w->file, &w->mark);
    if (err == noErr) {
        err = sr_host_get_end(w->context, w->file, &w->end);
    }
    if (err == noErr) {
        err = sr_host_free_space(w->context, w->file, &room);
    }
    if (err != noErr) {
        return err;
    }
    w->header = w->format.compress ? SI_IMA_AIFC_BYTES : SI_AIFF_HEADER_BYTES;
    if (room > 0x7FFF0000u) {
        room = 0x7FFF0000u;
    }
    if (room < w->header + (w->format.compress ? second_bytes(w) / 3u : second_bytes(w))) {
        return SR_DSK_FUL; /* HYPOTHESIS */
    }
    w->capacity = w->format.compress ? packed_room(w, room - w->header)
                                     : (room - w->header) - (room - w->header) % frame_bytes(w);
    for (i = 0; i < w->header; i++) {
        blank[i] = 0;
    }
    /* the header's place; a file that cannot be written says so here, before any window */
    err = sr_host_write(w->context, w->file, blank, w->header);
    if (err != noErr) {
        restore_file(w);
    }
    return err;
}

int16_t sr_begin_file(SRWindow *w, void *context, uint32_t quality, int16_t fRefNum)
{
    int16_t err;

    clear(w, context, 1);
    if (fRefNum == 0) {
        return rfNumErr; /* measured on 7.5.5 for SPBRecordToFile; HYPOTHESIS for this call */
    }
    w->file = fRefNum;
    err = open_input(w, quality);
    if (err != noErr) {
        return err;
    }
    err = file_room(w);
    if (err != noErr) {
        ring_free(w);
        sr_host_close(context);
    }
    return err;
}

/* ---- the controls ----------------------------------------------------------------------------------------- */
typedef struct {
    int16_t left, top, right, bottom;
} SRBox;

static SRBox item_box(SRItem item)
{
    SRBox b = {0, 0, 0, 0};

    if (item >= SR_RECORD && item <= SR_PLAY) {
        b.left = (int16_t)(10 + 37 * ((int)item - (int)SR_RECORD));
        b.top = 10;
        b.right = (int16_t)(b.left + 30);
        b.bottom = 39;
    } else if (item == SR_CANCEL || item == SR_SAVE) {
        b.left = 230;
        b.top = item == SR_CANCEL ? 34 : 66;
        b.right = 294;
        b.bottom = (int16_t)(b.top + 20);
    }
    return b;
}

SRItem sr_hit(int h, int v)
{
    int i;

    for (i = SR_SAVE; i <= SR_ITEMS; i++) {
        SRBox b = item_box((SRItem)i);

        if (h >= b.left && h < b.right && v >= b.top && v < b.bottom) {
            return (SRItem)i;
        }
    }
    return SR_NOTHING;
}

int sr_enabled(const SRWindow *w, SRItem item)
{
    SRState s = w->state;

    switch (item) {
    case SR_SAVE:
        return w->done != 0 && (s == SR_STOPPED || s == SR_PLAYING || s == SR_PLAY_HELD);
    case SR_CANCEL:
        return s != SR_DONE;
    case SR_RECORD:
        return s == SR_EMPTY || s == SR_STOPPED || s == SR_RECORD_HELD;
    case SR_STOP:
    case SR_PAUSE:
        return s == SR_RECORDING || s == SR_RECORD_HELD || s == SR_PLAYING || s == SR_PLAY_HELD;
    case SR_PLAY:
        return s == SR_STOPPED || s == SR_PLAY_HELD;
    default:
        return 0;
    }
}

/* Takes what the recording has got to. */
static int follow_recording(SRWindow *w)
{
    int running = 0;
    uint32_t done = w->done;
    uint8_t meter = 0;

    sr_host_status(w->context, &running, &done, &meter);
    w->done = done > w->capacity ? w->capacity : done;
    w->meter = meter;
    return running;
}

/* Makes packets of what the ring holds, into the handle or the file, and gives that part of the ring back. Runs in
 * the program's task only. all: also a last packet that is not full, at the end of a recording. A file is written
 * a chunk at a time. An error: the write's; what was packed before it is kept. */
static int16_t pack(SRWindow *w, int all)
{
    uint32_t block, least;

    if (!w->format.compress) {
        return noErr;
    }
    block = SI_IMA_FRAMES * frame_bytes(w);
    least = w->to_file ? SR_PACK_CHUNK : block;
    while (w->done > w->packed && (all || w->done - w->packed >= least)) {
        uint8_t out[SR_PACK_CHUNK / 128u * SI_IMA_PACKET]; /* a mono block of 128 bytes becomes 34 */
        uint32_t n = w->done - w->packed, at = w->packed % w->ring_size, bytes;
        const uint8_t *from = (const uint8_t *)*w->ring + at;

        if (n > w->ring_size - at) {
            n = w->ring_size - at;
        }
        if (n > SR_PACK_CHUNK) {
            n = SR_PACK_CHUNK;
        }
        if (!all || n != w->done - w->packed) {
            n -= n % block;
        }
        if (w->to_file) {
            int16_t err = sr_host_set_position(w->context, w->file, w->mark + (int32_t)(w->header + w->packets));

            bytes = si_ima_encode(w->ima, from, n / frame_bytes(w), (uint32_t)w->format.channels, out);
            if (err == noErr) {
                err = sr_host_write(w->context, w->file, out, bytes);
            }
            if (err != noErr) {
                return err;
            }
        } else {
            bytes = si_ima_encode(w->ima, from, n / frame_bytes(w), (uint32_t)w->format.channels,
                                  (uint8_t *)*w->handle + w->header + w->packets);
        }
        w->packets += bytes;
        w->packed += n;
        sr_host_take(w->context, n);
    }
    return noErr;
}

static void recording_over(SRWindow *w)
{
    w->state = w->done != 0 ? SR_STOPPED : SR_EMPTY;
    w->meter = 0;
}

/* The file takes no more: the sound is what is in it. */
static void write_failed(SRWindow *w)
{
    w->done = w->packed;
    sr_host_beep(w->context);
    recording_over(w);
}

static void stop(SRWindow *w)
{
    if (w->state == SR_RECORDING || w->state == SR_RECORD_HELD) {
        int16_t err = pack(w, 0); /* room in the ring for what the driver still has */

        sr_host_stop(w->context);
        (void)follow_recording(w);
        if (err == noErr) {
            err = pack(w, 1);
        }
        if (err != noErr) {
            write_failed(w);
        } else {
            recording_over(w);
        }
    } else {
        /* also when the playing seems over: the channel goes before the sound may be moved or freed */
        sr_host_play_stop(w->context);
        if (w->state == SR_PLAYING || w->state == SR_PLAY_HELD) {
            w->state = SR_STOPPED;
        }
    }
}

/* RECORD AFTER STOP is decided here and nowhere else: a new recording starts at the beginning, so it replaces
 * the one that was there (HYPOTHESIS: System 7.5.5 has not been measured; it may add to the end instead). A
 * recording that cannot start leaves the old one as it was. */
static void record(SRWindow *w)
{
    uint32_t had = w->done;
    SRState was = w->state;
    int16_t err = noErr;
    uint8_t *buffer = 0;

    sr_host_play_stop(w->context); /* nothing plays from a buffer that is about to be overwritten */
    if (w->format.compress) {
        /* the sound goes through the ring: what was recorded before stays until the first packet */
    } else if (w->to_file) {
        err = sr_host_set_position(w->context, w->file, w->mark + (int32_t)w->header);
    } else {
        buffer = (uint8_t *)*w->handle + w->header;
    }
    w->done = 0;
    w->state = SR_EMPTY;
    if (err == noErr) {
        err = w->format.compress
                  ? sr_host_record_ring(w->context, (uint8_t *)*w->ring, w->ring_size, w->capacity)
                  : sr_host_record(w->context, buffer, w->file, w->capacity);
    }
    if (err == noErr) {
        w->packed = w->packets = 0;
        w->ima[0].predictor = w->ima[0].index = w->ima[1].predictor = w->ima[1].index = 0;
        w->state = SR_RECORDING;
    } else {
        w->done = had;
        w->state = was;
        sr_host_beep(w->context);
    }
}

/* A compressed recording is in its place already: only its header is written. */
static int16_t keep_packed(SRWindow *w)
{
    uint32_t channels = (uint32_t)w->format.channels, packets = w->packets / (SI_IMA_PACKET * channels);
    int16_t err;

    if (w->to_file) {
        uint8_t header[SI_IMA_AIFC_BYTES];
        int32_t end = w->mark + (int32_t)(w->header + w->packets); /* packets are of even length: no pad byte */

        si_ima_aifc_header(header, channels, w->format.rate << 16, packets);
        err = sr_host_set_position(w->context, w->file, w->mark);
        if (err == noErr) {
            err = sr_host_write(w->context, w->file, header, SI_IMA_AIFC_BYTES);
        }
        if (err == noErr) {
            err = sr_host_set_end(w->context, w->file, end);
        }
        if (err == noErr) {
            err = sr_host_set_position(w->context, w->file, end);
        }
        return err;
    }
    si_ima_snd_header((uint8_t *)*w->handle, channels, w->format.rate << 16, SR_MIDDLE_C, packets);
    sr_host_unlock(w->context, w->handle);
    err = sr_host_set_handle_size(w->context, w->handle, w->header + w->packets);
    if (err == noErr && w->own_handle) {
        *w->handle_out = w->handle;
    }
    return err;
}

/* Writes the header and keeps the sound. */
static int16_t keep(SRWindow *w)
{
    uint32_t rate = w->format.rate << 16, frames = w->done / frame_bytes(w);
    int16_t length = 0;
    int16_t err;

    if (w->format.compress) {
        return keep_packed(w);
    }
    if (!w->to_file) {
        err = si_snd_header((uint8_t *)*w->handle, w->header, w->format.channels, rate, w->format.size, SR_NONE,
                            SR_MIDDLE_C, w->done, &length);
        sr_host_unlock(w->context, w->handle); /* also on an error: the handle may be the program's */
        if (err != noErr) {
            return err;
        }
        err = sr_host_set_handle_size(w->context, w->handle, w->header + w->done);
        if (err == noErr && w->own_handle) {
            *w->handle_out = w->handle;
        }
        return err;
    } else {
        uint8_t header[SI_AIFF_HEADER_BYTES];
        static const uint8_t pad[1] = {0};
        int32_t end = w->mark + (int32_t)(w->header + w->done + (w->done & 1u));

        err = si_aiff_header(header, w->format.channels, rate, w->format.size, SR_NONE, w->done, frames);
        if (err == noErr && (w->done & 1u) != 0) {
            err = sr_host_set_position(w->context, w->file, end - 1);
            if (err == noErr) {
                err = sr_host_write(w->context, w->file, pad, 1);
            }
        }
        if (err == noErr) {
            err = sr_host_set_position(w->context, w->file, w->mark);
        }
        if (err == noErr) {
            err = sr_host_write(w->context, w->file, header, SI_AIFF_HEADER_BYTES);
        }
        if (err == noErr) {
            err = sr_host_set_end(w->context, w->file, end);
        }
        if (err == noErr) {
            err = sr_host_set_position(w->context, w->file, end);
        }
        return err;
    }
}

/* The handle made here is gone; the file has its old length and position. What was recorded over the program's
 * own handle, or over an existing part of the file, is not brought back. */
static void drop(SRWindow *w)
{
    if (w->to_file) {
        restore_file(w);
    } else {
        sr_host_unlock(w->context, w->handle);
        if (w->own_handle) {
            sr_host_dispose_handle(w->context, w->handle);
        }
    }
}

static void save(SRWindow *w)
{
    stop(w);
    w->result = keep(w);
    if (w->result != noErr) {
        /* the handle is already unlocked */
        if (w->to_file) {
            restore_file(w);
        } else if (w->own_handle) {
            sr_host_dispose_handle(w->context, w->handle);
        }
    }
    w->state = SR_DONE;
}

static void cancel(SRWindow *w)
{
    stop(w);
    drop(w);
    w->result = userCanceledErr; /* measured on 7.5.5 */
    w->state = SR_DONE;
}

static void play(SRWindow *w)
{
    int16_t err;

    if (w->state == SR_PLAY_HELD) {
        sr_host_play_hold(w->context, 0);
        w->state = SR_PLAYING;
        return;
    }
    if (!w->to_file && w->format.compress) {
        si_ima_snd_header((uint8_t *)*w->handle, (uint32_t)w->format.channels, w->format.rate << 16, SR_MIDDLE_C,
                          w->packets / (SI_IMA_PACKET * (uint32_t)w->format.channels));
        err = sr_host_play(w->context, w, w->handle, 0);
    } else if (!w->to_file) {
        int16_t length = 0;

        /* the header as it would be saved, in front of the samples */
        err = si_snd_header((uint8_t *)*w->handle, w->header, w->format.channels, w->format.rate << 16,
                            w->format.size, SR_NONE, SR_MIDDLE_C, w->done, &length);
        if (err == noErr) {
            err = sr_host_play(w->context, w, w->handle, 0);
        }
    } else {
        err = sr_host_play(w->context, w, 0, w->mark + (int32_t)w->header);
    }
    if (err == noErr) {
        w->played = 0;
        w->state = SR_PLAYING;
    } else {
        sr_host_beep(w->context);
    }
}

void sr_item(SRWindow *w, SRItem item)
{
    if (!sr_enabled(w, item)) {
        return;
    }
    switch (item) {
    case SR_SAVE:
        save(w);
        break;
    case SR_CANCEL:
        cancel(w);
        break;
    case SR_RECORD:
        if (w->state == SR_RECORD_HELD) {
            sr_host_resume(w->context);
            w->state = SR_RECORDING;
        } else {
            record(w);
        }
        break;
    case SR_STOP:
        stop(w);
        break;
    case SR_PAUSE:
        if (w->state == SR_RECORDING) {
            sr_host_pause(w->context);
            w->state = SR_RECORD_HELD;
            w->meter = 0;
        } else if (w->state == SR_RECORD_HELD) {
            sr_host_resume(w->context);
            w->state = SR_RECORDING;
        } else if (w->state == SR_PLAYING) {
            sr_host_play_hold(w->context, 1);
            w->state = SR_PLAY_HELD;
        } else {
            play(w);
        }
        break;
    default:
        play(w);
        break;
    }
}

SRItem sr_key(const SRWindow *w, int character, int command)
{
    SRItem item = SR_NOTHING;

    if (character == 27 || (command && character == '.')) {
        item = SR_CANCEL;
    } else if (!command && (character == 13 || character == 3)) {
        item = SR_SAVE;
    }
    return sr_enabled(w, item) ? item : SR_NOTHING;
}

void sr_tick(SRWindow *w)
{
    if (w->state == SR_RECORDING || w->state == SR_RECORD_HELD) {
        int running = follow_recording(w);

        if (pack(w, !running) != noErr) {
            sr_host_stop(w->context);
            write_failed(w);
        } else if (!running) {
            if (w->done < w->capacity) {
                sr_host_beep(w->context); /* it ended by itself and there was room left: the input failed */
            }
            recording_over(w);
        }
    } else if (w->state == SR_PLAYING) {
        if (!sr_host_playing(w->context, &w->played)) {
            w->state = SR_STOPPED;
        }
    }
}

int16_t sr_finish(SRWindow *w)
{
    if (w->state != SR_DONE) {
        cancel(w);
    }
    ring_free(w);
    sr_host_close(w->context);
    return w->result;
}

/* ---- the time line ---------------------------------------------------------------------------------------- */
static void two(char *out, uint32_t v)
{
    out[0] = (char)('0' + v / 10u % 10u);
    out[1] = (char)('0' + v % 10u);
}

static void clock_text(char *out, uint32_t seconds)
{
    two(out, seconds / 3600u);
    out[2] = ':';
    two(out + 3, seconds / 60u % 60u);
    out[5] = ':';
    two(out + 6, seconds % 60u);
    out[8] = 0;
}

void sr_elapsed_text(const SRWindow *w, char *out)
{
    clock_text(out, w->done / second_bytes(w));
}

void sr_limit_text(const SRWindow *w, char *out, const char **unit)
{
    uint32_t seconds = w->capacity / second_bytes(w);

    clock_text(out, seconds);
    *unit = seconds >= 3600u ? "hours" : seconds >= 60u ? "minutes" : "seconds";
}

/* ---- the drawing ------------------------------------------------------------------------------------------ */
#define SR_BLACK  0x000000u
#define SR_WHITE  0xFFFFFFu
#define SR_FACE   0xDDDDDDu
#define SR_SHADE  0x999999u
#define SR_DARK   0x777777u
#define SR_DOWN   0x888888u
#define SR_DIM    0x888888u
#define SR_RED    0xCC0000u
#define SR_PALE   0xC89999u /* a red that is not to be used */
#define SR_GREEN  0x009900u
#define SR_EMPTY_SEGMENT 0xBBBBBBu
#define SR_BLUE   0x3344BBu

static void box(const SRWindow *w, int left, int top, int right, int bottom, uint32_t colour)
{
    sr_host_box(w->context, top, left, bottom, right, colour);
}

static void bevel(const SRWindow *w, int l, int t, int r, int b, int down, int round)
{
    uint32_t light = down ? SR_DARK : SR_WHITE, dark = down ? SR_WHITE : SR_SHADE;

    box(w, l, t, r, b, SR_BLACK);
    box(w, l + 1, t + 1, r - 1, b - 1, down ? SR_DOWN : SR_FACE);
    box(w, l + 1, t + 1, r - 1, t + 2, light);
    box(w, l + 1, t + 1, l + 2, b - 1, light);
    box(w, l + 1, b - 2, r - 1, b - 1, dark);
    box(w, r - 2, t + 1, r - 1, b - 1, dark);
    if (round) { /* the four corner dots go back to the window's grey */
        box(w, l, t, l + 1, t + 1, SR_FACE);
        box(w, r - 1, t, r, t + 1, SR_FACE);
        box(w, l, b - 1, l + 1, b, SR_FACE);
        box(w, r - 1, b - 1, r, b, SR_FACE);
    }
}

/* The four symbols are our own: a disc, a square, two bars and a triangle, from boxes. */
static void symbol(const SRWindow *w, SRItem item, int cx, int cy, int on)
{
    static const uint8_t half[13] = {3, 4, 5, 6, 6, 6, 6, 6, 6, 6, 5, 4, 3};
    uint32_t ink = on ? SR_BLACK : SR_DIM;
    int i;

    switch (item) {
    case SR_RECORD:
        for (i = 0; i < 13; i++) {
            box(w, cx - half[i], cy - 6 + i, cx + half[i] + 1, cy - 5 + i, on ? SR_RED : SR_PALE);
        }
        break;
    case SR_STOP:
        box(w, cx - 5, cy - 5, cx + 6, cy + 6, ink);
        break;
    case SR_PAUSE:
        box(w, cx - 5, cy - 6, cx - 1, cy + 7, ink);
        box(w, cx + 2, cy - 6, cx + 6, cy + 7, ink);
        break;
    default:
        for (i = 0; i < 13; i++) {
            int width = 11 - (i < 6 ? 6 - i : i - 6) * 11 / 7;

            box(w, cx - 4, cy - 6 + i, cx - 4 + width, cy - 5 + i, ink);
        }
        break;
    }
}

static void say(const SRWindow *w, int h, int v, const char *s, int centre, int small, int on)
{
    sr_host_text(w->context, h, v, s, centre, small, on ? SR_BLACK : SR_DIM);
}

void sr_draw(const SRWindow *w)
{
    static const char *const names[4] = {"Record", "Stop", "Pause", "Play"};
    char elapsed[16], limit[16];
    const char *unit;
    int i, on, filled;
    uint32_t part;

    box(w, 0, 0, SR_WIDTH, SR_HEIGHT, SR_FACE);
    for (i = SR_RECORD; i <= SR_PLAY; i++) {
        SRBox b = item_box((SRItem)i);
        int down = (i == SR_RECORD && w->state == SR_RECORDING) ||
                   (i == SR_PAUSE && (w->state == SR_RECORD_HELD || w->state == SR_PLAY_HELD)) ||
                   (i == SR_PLAY && w->state == SR_PLAYING);

        on = sr_enabled(w, (SRItem)i) || down;
        bevel(w, b.left, b.top, b.right, b.bottom, down, 0);
        symbol(w, (SRItem)i, b.left + 15, b.top + 14, on);
        say(w, b.left + 15, b.bottom + 12, names[i - SR_RECORD], 1, 1, on);
    }
    /* the level, as in "Sounds & Monitors" */
    for (i = 0; i < 8; i++) {
        int left = 164 + 7 * i;

        box(w, left, 17, left + 6, 32, SR_DARK);
        box(w, left + 1, 18, left + 5, 31, i < (w->meter + 31) / 32 ? SR_GREEN : SR_EMPTY_SEGMENT);
    }
    say(w, 191, 51, "Level", 1, 1, 1);

    for (i = SR_SAVE; i <= SR_CANCEL; i++) {
        SRBox b = item_box((SRItem)i);

        on = sr_enabled(w, (SRItem)i);
        if (i == SR_SAVE) { /* the default button's ring */
            box(w, b.left - 3, b.top - 3, b.right + 3, b.bottom + 3, on ? SR_BLACK : SR_DIM);
            box(w, b.left - 1, b.top - 1, b.right + 1, b.bottom + 1, SR_FACE);
        }
        bevel(w, b.left, b.top, b.right, b.bottom, 0, 1);
        say(w, (b.left + b.right) / 2, b.top + 14, i == SR_SAVE ? "Save" : "Cancel", 1, 0, on);
    }

    /* the time line: how much of the room is used */
    box(w, 10, 66, 150, 77, SR_BLACK);
    box(w, 11, 67, 149, 76, SR_WHITE);
    filled = 0;
    if (w->done != 0 && w->capacity != 0) {
        uint32_t done = w->state == SR_PLAYING || w->state == SR_PLAY_HELD ? w->played : w->done;

        part = w->capacity / 138u;
        filled = part != 0 ? (int)(done / part) : (int)(done * 138u / w->capacity);
        if (filled > 138) {
            filled = 138;
        }
    }
    if (filled > 0) {
        box(w, 11, 67, 11 + filled, 76, SR_BLUE);
    }
    sr_elapsed_text(w, elapsed);
    say(w, 185, 76, elapsed, 1, 0, 1);
    sr_limit_text(w, limit, &unit);
    say(w, 10, 90, "0", 0, 1, 1);
    say(w, 78, 90, unit, 1, 1, 1);
    say(w, 130, 90, limit, 1, 1, 1);
}
