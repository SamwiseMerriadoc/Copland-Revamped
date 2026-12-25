/*
 * sound_input_core.c - the Sound Input Manager's work (sound_input_core.h). D11E4's SoundBundle exports the
 * calls but they only report "unimplemented" and answer noErr. Freestanding C99; no 64-bit division, so no
 * helper from a compiler's run-time library is needed.
 *
 * Behaviour taken from the published description but NOT yet compared with System 7.5.5 is marked
 * "HYPOTHESIS" below.
 */
#include <stdint.h>

#include "sound_input_core.h"

#define SI_GAIN_LOW  0x8000u  /* 0.5 */
#define SI_GAIN_ONE  0x10000u
#define SI_GAIN_HIGH 0x18000u /* 1.5 */
#define SI_DMA_BYTES 4096u    /* siDeviceBufferInfo */

/* The rates 7.5.5 offers, 16.16, in its order (measured). */
#define SI_RATES 3
static const uint32_t si_rates[SI_RATES] = { 44100u << 16, 22050u << 16, 11025u << 16 };

/* Our own picture of a microphone, 32 rows of 32 dots: the icon, then its mask ('ICN#', HYPOTHESIS). */
static const uint32_t si_icon[64] = {
    0x00000000u, 0x00000000u, 0x00000000u, 0x0007E000u, 0x001FF800u, 0x001FF800u,
    0x001FF800u, 0x001FF800u, 0x001FF800u, 0x001FF800u, 0x001FF800u, 0x001FF800u,
    0x00DFFB00u, 0x00DFFB00u, 0x00DFFB00u, 0x00DFFB00u, 0x00DFFB00u, 0x00DFFB00u,
    0x00C7E300u, 0x00C00300u, 0x00C00300u, 0x007FFE00u, 0x001FF800u, 0x00018000u,
    0x00018000u, 0x00018000u, 0x00018000u, 0x00018000u, 0x007FFE00u, 0x007FFE00u,
    0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x0007E000u,
    0x001FF800u, 0x001FF800u, 0x001FF800u, 0x001FF800u, 0x001FF800u, 0x001FF800u,
    0x001FF800u, 0x001FF800u, 0x00DFFB00u, 0x00DFFB00u, 0x00DFFB00u, 0x00DFFB00u,
    0x00DFFB00u, 0x00DFFB00u, 0x00C7E300u, 0x00C00300u, 0x00C00300u, 0x007FFE00u,
    0x001FF800u, 0x00018000u, 0x00018000u, 0x00018000u, 0x00018000u, 0x00018000u,
    0x007FFE00u, 0x007FFE00u, 0x00000000u, 0x00000000u
};

/* ---- bytes ------------------------------------------------------------------------------------------------ */
static void copy_bytes(void *to, const void *from, uint32_t n)
{
    uint8_t *d = to;
    const uint8_t *s = from;
    uint32_t i;

    for (i = 0; i < n; i++) {
        d[i] = s[i];
    }
}

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v >> 16);
    put16(p + 2, v);
}

/* ---- names (Pascal strings, compared without case) --------------------------------------------------------- */
static uint32_t lower(uint32_t c)
{
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c;
}

static int same_name(const uint8_t *a, const uint8_t *b)
{
    uint32_t i;

    if (a[0] != b[0]) {
        return 0;
    }
    for (i = 1; i <= a[0]; i++) {
        if (lower(a[i]) != lower(b[i])) {
            return 0;
        }
    }
    return 1;
}

static void copy_name(uint8_t *to, const uint8_t *from)
{
    uint32_t n = from[0] < SI_NAME_BYTES ? from[0] : SI_NAME_BYTES - 1u;

    to[0] = (uint8_t)n;
    copy_bytes(to + 1, from + 1, n);
}

/* ---- devices ---------------------------------------------------------------------------------------------- */
void si_init(SICore *core, void *context)
{
    uint8_t *p = (uint8_t *)core;
    uint32_t i;

    for (i = 0; i < (uint32_t)sizeof *core; i++) {
        p[i] = 0;
    }
    core->context = context;
}

static int device_count(const SICore *core)
{
    int i, n = 0;

    for (i = 0; i < SI_MAX_DEVICES; i++) {
        n += core->device[i].used != 0;
    }
    return n;
}

static int find_device(const SICore *core, const uint8_t *name)
{
    int i;

    for (i = 0; i < SI_MAX_DEVICES; i++) {
        if (core->device[i].used && same_name(core->device[i].name, name)) {
            return i;
        }
    }
    return -1;
}

int si_add_device(SICore *core, const uint8_t *name, int driver)
{
    SIDevice *d;
    int i;

    for (i = 0; i < SI_MAX_DEVICES; i++) {
        d = &core->device[i];
        if (!d->used) {
            if (device_count(core) == 0) {
                core->default_device = i;
            }
            copy_name(d->name, name);
            d->used = 1;
            d->has_driver = driver >= 0;
            d->driver = driver;
            d->sign_in_refnum = 0;
            /* The settings a device starts with. */
            d->rate = 22050u << 16; /* as measured on 7.5.5 */
            d->channels = 2;
            d->size = 16;
            d->source = (int16_t)kSoundSourceMicrophone;
            d->gain_left = d->gain_right = SI_GAIN_ONE;
            d->meter_on = d->continuous = d->twos = d->thru = 0;
            return i;
        }
    }
    return -1;
}

uint32_t si_version(const SICore *core)
{
    (void)core;
    return SI_R1_VERSION;
}

/* A name from outside has no driver we can use: it is listed and cannot be opened. */
int16_t si_sign_in(SICore *core, int16_t refnum, const uint8_t *name)
{
    int i;

    if (name == 0 || name[0] == 0 || refnum == 0) {
        return paramErr;
    }
    if (find_device(core, name) >= 0) {
        return siBadDeviceName;
    }
    i = si_add_device(core, name, -1);
    if (i < 0) {
        return memFullErr;
    }
    core->device[i].sign_in_refnum = refnum;
    return noErr;
}

int16_t si_sign_out(SICore *core, int16_t refnum)
{
    int i, r;

    for (i = 0; i < SI_MAX_DEVICES; i++) {
        if (core->device[i].used && refnum != 0 && core->device[i].sign_in_refnum == refnum) {
            for (r = 0; r < SI_MAX_REFS; r++) {
                if (core->ref[r].used && core->ref[r].device == i) {
                    return siDeviceBusyErr;
                }
            }
            core->device[i].used = 0;
            if (core->default_device == i) {
                for (r = 0; r < SI_MAX_DEVICES - 1 && !core->device[r].used; r++) {
                }
                core->default_device = r;
            }
            return noErr;
        }
    }
    return siBadSoundInDevice;
}

/* Index 0 and one past the end: -221, the outputs untouched (measured on 7.5.5). */
int16_t si_get_indexed(const SICore *core, int16_t index, uint8_t *name, void **icon)
{
    int i, n = 0;

    for (i = 0; i < SI_MAX_DEVICES; i++) {
        if (core->device[i].used && ++n == index) {
            if (name != 0) {
                copy_name(name, core->device[i].name);
            }
            if (icon != 0) {
                *icon = si_host_new_handle(core->context, si_icon, (uint32_t)sizeof si_icon);
            }
            return noErr;
        }
    }
    return device_count(core) == 0 ? (int16_t)SI_R1_GET_INDEXED : (int16_t)siBadSoundInDevice;
}

int16_t si_get_default(const SICore *core, uint8_t *name)
{
    if (device_count(core) == 0) {
        return (int16_t)SI_R1_DEFAULT_DEVICE;
    }
    if (name == 0) {
        return paramErr;
    }
    copy_name(name, core->device[core->default_device].name);
    return noErr;
}

int16_t si_set_default(SICore *core, const uint8_t *name)
{
    int i;

    if (device_count(core) == 0) {
        return (int16_t)SI_R1_DEFAULT_DEVICE;
    }
    if (name == 0) {
        return paramErr;
    }
    i = find_device(core, name);
    if (i < 0) {
        return siBadDeviceName;
    }
    core->default_device = i;
    return noErr;
}

/* ---- references ------------------------------------------------------------------------------------------- */
static SIRef *find_ref(SICore *core, int32_t refnum)
{
    uint32_t slot = ((uint32_t)refnum & 0xFFu) - 1u;

    if (refnum <= 0 || slot >= SI_MAX_REFS || !core->ref[slot].used ||
        core->ref[slot].serial != (uint32_t)refnum >> 8) {
        return 0;
    }
    return &core->ref[slot];
}

/* What a reference number that names nothing open gets. Measured on 7.5.5 with 0 and -1 for stop, pause, resume,
 * recording status, getting and setting information and the two conversions (which leave the value alone). Any
 * other number gets the same: 7.5.5 follows such a number as an address and can crash. SPBCloseDevice and
 * SPBRecord answer differently, see there. */
static int16_t bad_ref(void)
{
    return badUnitErr;
}

static int32_t drive(SICore *core, const SIRef *r, uint32_t selector, void *parameter, uint32_t size)
{
    return si_host_driver(core->context, core->device[r->device].driver, selector, parameter, size);
}

int16_t si_open(SICore *core, const uint8_t *name, int16_t permission, int32_t *refnum)
{
    SIRef *r = 0;
    int i, device;
    int32_t err;

    if (device_count(core) == 0) {
        return (int16_t)SI_R1_OPEN_NO_DEVICE;
    }
    if (refnum == 0 || (permission != siReadPermission && permission != siWritePermission)) {
        return paramErr;
    }
    device = name == 0 || name[0] == 0 ? core->default_device : find_device(core, name);
    if (device < 0) {
        return siBadDeviceName; /* measured on 7.5.5: -228, 'refnum' untouched */
    }
    if (!core->device[device].has_driver) {
        return siBadSoundInDevice;
    }
    si_reap(core); /* what a gone program left open does not stand in the way */
    for (i = 0; i < SI_MAX_REFS; i++) {
        if (!core->ref[i].used) {
            if (r == 0 && !si_host_write_busy(core->context, i)) {
                r = &core->ref[i];
            }
        } else if (permission == siWritePermission && core->ref[i].write && core->ref[i].device == device) {
            return permErr; /* HYPOTHESIS: one writer for a device */
        }
    }
    if (r == 0) {
        return siDeviceBusyErr;
    }
    r->device = device;
    r->write = permission == siWritePermission;
    r->owned = si_host_program(core->context, &r->owner);
    r->closing = r->pumping = r->async = r->to_file = 0;
    r->state = SI_IDLE;
    r->spb = 0;
    r->target = r->done = 0;
    r->last_error = noErr;
    r->meter = 0;
    r->stage = 0;
    r->ring = 0;
    r->ring_size = r->ring_in = r->ring_out = r->ring_used = 0;
    r->in_flight = r->written = r->mark = 0;
    r->write_error = r->end_error = noErr;
    r->close_after = 0;
    r->file = 0;
    if (r->write) {
        r->stage = si_host_alloc(core->context, SI_STAGE_BYTES);
        if (r->stage == 0) {
            return memFullErr;
        }
        err = drive(core, r, SOUND_RECORD_OPEN, 0, 0);
        if (err != 0) {
            si_host_release(core->context, r->stage);
            r->stage = 0;
            return (int16_t)err;
        }
    }
    r->used = 1;
    r->serial = (r->serial + 1u) & 0x3FFFFFu;
    *refnum = (int32_t)((r->serial << 8) | (uint32_t)(r - core->ref + 1));
    return noErr;
}

/* ---- conversions of time and size -------------------------------------------------------------------------- */
static uint32_t frame_bytes(const SIDevice *d)
{
    return (uint32_t)d->channels * ((uint32_t)d->size / 8u);
}

/* Bytes a second; all the codec's rates are whole numbers. */
static uint32_t byte_rate(const SIDevice *d)
{
    return (d->rate >> 16) * frame_bytes(d);
}

/* Whole frames, rounded down, never above 0x7FFFFFFF. */
static uint32_t ms_to_bytes(const SIDevice *d, uint32_t ms)
{
    uint32_t rate = byte_rate(d), seconds = ms / 1000u, bytes;

    if (seconds >= 0x7FFFFFFFu / rate) {
        bytes = 0x7FFFFFFFu;
    } else {
        bytes = seconds * rate + (ms % 1000u) * rate / 1000u;
    }
    return bytes - bytes % frame_bytes(d);
}

static uint32_t bytes_to_ms(const SIDevice *d, uint32_t bytes)
{
    uint32_t rate = byte_rate(d), seconds = bytes / rate;

    if (seconds >= 0x7FFFFFFFu / 1000u) {
        return 0x7FFFFFFFu;
    }
    return seconds * 1000u + (bytes % rate) * 1000u / rate;
}

/* Raw frames (16-bit, stereo, high byte first) to the chosen format, in place. 8-bit is offset binary unless
 * two's complement is asked for; 16-bit is two's complement, high byte first; mono is the two channels'
 * mean. *peak is raised to the largest magnitude. Returns the bytes written. */
uint32_t si_frames_to_output(uint8_t *samples, uint32_t frames, int channels, int size, int twos, int *peak)
{
    uint32_t i, out = 0;
    int32_t v[2];
    int c, m;

    for (i = 0; i < frames; i++) {
        for (c = 0; c < 2; c++) {
            v[c] = (int32_t)(((uint32_t)samples[4u * i + 2u * (uint32_t)c] << 8) |
                             samples[4u * i + 2u * (uint32_t)c + 1u]);
            if (v[c] >= 0x8000) {
                v[c] -= 0x10000;
            }
            m = v[c] < 0 ? -v[c] : v[c];
            if (m > *peak) {
                *peak = m;
            }
        }
        if (channels == 1) {
            v[0] = (v[0] + v[1] + 0x10000) / 2 - 0x8000; /* rounds down for either sign */
        }
        for (c = 0; c < channels; c++) {
            if (size == 16) {
                put16(samples + out, (uint32_t)v[c]);
                out += 2u;
            } else {
                samples[out++] = (uint8_t)(((uint32_t)(v[c] + 0x8000) >> 8) ^ (twos ? 0x80u : 0u));
            }
        }
    }
    return out;
}

/* ---- a program that is gone -------------------------------------------------------------------------------- */
/* 1: the reference's program no longer runs, and the reference is dropped. Its SPB, buffers, file, routines
 * and stage buffer are all in that program's memory: none of them is touched. */
static int gone(SICore *core, SIRef *r)
{
    if (!r->owned || si_host_runs(core->context, &r->owner)) {
        return 0;
    }
    r->state = SI_IDLE;
    r->generation++; /* whoever is in the middle of this reference stops */
    r->pumping = 0;
    r->spb = 0;
    r->meter = 0;
    if (r->write) {
        (void)drive(core, r, SOUND_RECORD_STOP, 0, 0);
        (void)drive(core, r, SOUND_RECORD_CLOSE, 0, 0);
        core->device[r->device].thru = 0;
    }
    r->stage = 0;
    r->ring = 0; /* that program's memory; a write under way is the system's business */
    r->ring_size = r->ring_used = r->in_flight = 0;
    r->close_after = 0;
    r->owned = 0;
    r->closing = 0;
    r->used = 0;
    si_host_lost(core->context);
    return 1;
}

void si_reap(SICore *core)
{
    int i;

    for (i = 0; i < SI_MAX_REFS; i++) {
        if (core->ref[i].used) {
            (void)gone(core, &core->ref[i]);
        }
    }
}

/* May a synchronous file call be made, and the disk be waited for? Not on the cooperative interrupt, neither in
 * our handler nor in any routine of the program's that runs there. */
static int may_wait(const SICore *core)
{
    return core->background == 0 && si_host_own_task(core->context) != 0;
}

/* ---- the bytes on their way into a file --------------------------------------------------------------------- */
/* Take note of a write that has ended. This and finish() are not re-entrant: the caller's lock keeps the
 * cooperative interrupt out while the program is in the core (enter and leave in sound_input_copland.c). */
static void file_poll(SICore *core, SIRef *r)
{
    uint32_t written = 0;
    int32_t state;

    if (r->in_flight == 0) {
        return;
    }
    state = si_host_write_state(core->context, (int)(r - core->ref), &written);
    if (state > 0) {
        return;
    }
    if (state < 0) {
        r->write_error = (int16_t)state;
        r->written += written < r->in_flight ? written : r->in_flight;
        r->ring_used = 0; /* nothing more goes into this file */
    } else {
        r->written += r->in_flight;
        r->ring_used -= r->in_flight;
        r->ring_out = (r->ring_out + r->in_flight) % r->ring_size;
    }
    r->in_flight = 0;
}

/* Start the next write, if there is enough for one. flush: the last bytes too. */
static void file_start(SICore *core, SIRef *r, int flush)
{
    uint32_t n, run, end;
    int32_t err;

    if (r->in_flight != 0 || r->write_error != noErr || r->ring_used == 0) {
        return;
    }
    run = r->ring_size - r->ring_out; /* to the end of the buffer, which is a boundary of the file too */
    n = r->ring_used < run ? r->ring_used : run;
    if (n < SI_WRITE_MIN && n < run && !flush) {
        return;
    }
    if (n > SI_WRITE_MAX) {
        n = SI_WRITE_MAX;
    }
    if (n < run && !(flush && n == r->ring_used)) {
        end = (r->ring_out + n) & ~511u;
        if (end > r->ring_out) {
            n = end - r->ring_out;
        }
    }
    if (n < SI_WRITE_MIN && n < run && !flush) {
        return; /* cut to the boundary, it is not enough yet */
    }
    err = si_host_write_begin(core->context, (int)(r - core->ref), r->file, r->ring + r->ring_out, n);
    if (err != 0) {
        r->write_error = (int16_t)err;
        r->ring_used = 0;
        return;
    }
    r->in_flight = n;
}

static void file_service(SICore *core, SIRef *r)
{
    file_poll(core, r);
    file_start(core, r, r->state == SI_DRAINING);
}

/* Everything still in the buffer into the file, and wait for it. On the program's own task only: nothing here
 * depends on that task running, but the cooperative interrupt is not held up. */
static void file_drain(SICore *core, SIRef *r)
{
    for (;;) {
        file_poll(core, r);
        file_start(core, r, 1);
        if (r->in_flight == 0) {
            return; /* all written, or the file takes no more */
        }
        si_host_wait(core->context);
    }
}

/* 0: no room, on the cooperative interrupt. */
static int file_put(SICore *core, SIRef *r, const uint8_t *from, uint32_t bytes)
{
    uint32_t first;

    while (r->ring_size - r->ring_used < bytes) {
        file_service(core, r);
        if (r->write_error != noErr) {
            return 1; /* the recording ends with that error */
        }
        if (r->ring_size - r->ring_used >= bytes) {
            break;
        }
        if (!may_wait(core)) {
            return 0;
        }
        si_host_wait(core->context); /* the program's own task can wait for the disk */
    }
    first = r->ring_size - r->ring_in;
    if (first > bytes) {
        first = bytes;
    }
    copy_bytes(r->ring + r->ring_in, from, first);
    copy_bytes(r->ring, from + first, bytes - first);
    r->ring_in = (r->ring_in + bytes) % r->ring_size;
    r->ring_used += bytes;
    return 1;
}

/* The buffer for a recording into 'file', before anything starts. */
static int16_t file_prepare(SICore *core, SIRef *r, const SIDevice *d, int16_t file)
{
    uint32_t want, least, size;
    uint32_t mark;

    want = (SI_RING_SECONDS * byte_rate(d) + 4095u) & ~4095u;
    least = (SI_RING_LEAST_SECONDS * byte_rate(d) + 4095u) & ~4095u;
    if (want < SI_RING_MIN) {
        want = SI_RING_MIN;
    }
    if (least < SI_RING_MIN) {
        least = SI_RING_MIN;
    }
    if (r->ring == 0 || r->ring_size < want) {
        if (!may_wait(core)) {
            /* no memory is asked for on the cooperative interrupt: the buffer there is, however small */
            if (r->ring == 0) {
                return memFullErr;
            }
        } else {
            if (r->ring != 0) {
                si_host_release(core->context, r->ring);
                r->ring = 0;
            }
            size = want;
            r->ring = si_host_alloc(core->context, size);
            if (r->ring == 0) {
                size = least;
                r->ring = si_host_alloc(core->context, size);
            }
            if (r->ring == 0) {
                /* A small program still records, as on 7.5.5, where nothing is allocated. 64 KB is 0.37 s at
                 * 176,400 bytes a second: a disk that stalls longer ends the recording with SI_OVERFLOW_ERR. */
                size = SI_RING_MIN;
                r->ring = si_host_alloc(core->context, size);
            }
            if (r->ring == 0) {
                r->ring_size = 0;
                return memFullErr;
            }
            r->ring_size = size;
        }
    }
    /* The mark is asked for only where a synchronous call may be made. From a completion routine on the
     * cooperative interrupt the next recording into the same file begins where the last one stopped. */
    if (may_wait(core)) {
        mark = si_host_file_position(core->context, file);
    } else {
        mark = file == r->file ? r->mark + r->written : 0;
    }
    r->mark = mark;
    r->ring_in = r->ring_out = mark & 511u;
    r->ring_used = r->in_flight = r->written = 0;
    r->write_error = r->end_error = noErr;
    return noErr;
}

static void ring_release(SICore *core, SIRef *r)
{
    if (r->ring != 0 && r->in_flight == 0) { /* a write that did not end keeps its bytes */
        si_host_release(core->context, r->ring);
    }
    r->ring = 0;
    r->ring_size = 0;
}

/* The device is given back. */
static void release_ref(SICore *core, SIRef *r)
{
    if (r->write) {
        (void)drive(core, r, SOUND_RECORD_CLOSE, 0, 0);
        si_host_release(core->context, r->stage);
        r->stage = 0;
        ring_release(core, r);
        core->device[r->device].thru = 0; /* 'clos' has ended play through */
    }
    r->used = 0;
    r->closing = 0;
    r->close_after = 0;
}

/* ---- the recording ----------------------------------------------------------------------------------------- */
/* The one place a recording ends, however it ends: complete, error, stop, no data, close, end of program.
 * tell = 0: the program is ending, nothing of it is written or called. The completion routine of an
 * asynchronous recording is called here, once, after everything else: it may start the next recording or
 * close the device. */
static void end_recording(SICore *core, SIRef *r, int16_t error, int tell)
{
    SPB *spb = r->spb;
    int async = r->async;
    uint32_t count = r->to_file ? r->written : r->done;

    if (r->state == SI_IDLE || (tell && gone(core, r))) { /* before the SPB is written and its routine called */
        return;
    }
    r->state = SI_IDLE;
    r->generation++;
    r->pumping = 0;
    r->spb = 0;
    r->meter = 0;
    r->ring_used = 0;
    if (r->to_file) {
        r->done = r->written; /* after a write error the status call too says what is in the file */
    }
    r->last_error = error;
    r->stop_owed = drive(core, r, SOUND_RECORD_STOP, 0, 0) != 0;
    if (!tell) {
        return;
    }
    spb->count = count;
    spb->milliseconds = bytes_to_ms(&core->device[r->device], count);
    spb->error = error;
    if (r->close_after) {
        release_ref(core, r); /* SPBCloseDevice has been answered: now it is closed */
    }
    if (async && spb->completionRoutine != 0) {
        si_host_completion(core->context, spb->completionRoutine, spb);
    }
}

/* The recording is over. Into a file, it has ended only when its bytes are there: the program's own task writes
 * them and waits, the cooperative interrupt leaves the recording draining. */
static void finish(SICore *core, SIRef *r, int16_t error)
{
    if (r->state == SI_IDLE) {
        return;
    }
    if (r->state == SI_DRAINING) {
        error = r->end_error; /* decided when it began to drain */
    }
    if (r->to_file) {
        if (gone(core, r)) {
            return;
        }
        file_poll(core, r);
        if (r->write_error == noErr && (r->ring_used != 0 || r->in_flight != 0)) {
            if (!may_wait(core)) {
                r->state = SI_DRAINING;
                r->end_error = error;
                r->meter = 0;
                file_start(core, r, 1);
                if (r->write_error == noErr) {
                    return;
                }
            } else {
                r->state = SI_DRAINING; /* no more bytes are taken */
                r->end_error = error;
                file_drain(core, r);
            }
        }
        if (r->write_error != noErr) {
            error = r->write_error;
        }
    }
    end_recording(core, r, error, 1);
}

/* Nothing has come for too long. */
static int stalled_for_good(const SICore *core, const SIRef *r)
{
    return si_host_ticks(core->context) - r->heard >= SI_STALL_TICKS;
}

/* A STOP that did not arrive is sent again by the program's own next look. */
static void pay_stop(SICore *core, SIRef *r)
{
    if (r->stop_owed != 0 && core->background == 0 && r->state == SI_IDLE) {
        r->stop_owed = drive(core, r, SOUND_RECORD_STOP, 0, 0) != 0;
    }
}

/* Move what the driver has. callbacks = 0: no interrupt routine (the last look of a stop). */
static void pump_ref(SICore *core, SIRef *r, int callbacks)
{
    const SIDevice *d = &core->device[r->device];
    uint32_t generation = r->generation;
    uint32_t frame, frames, bytes;
    SoundRecordRead read;
    int32_t err;
    int peak;
    SPB *spb;

    pay_stop(core, r);
    if (r->state == SI_IDLE || r->pumping) {
        return;
    }
    r->pumping = 1;
    for (;;) {
        if (r->to_file && (r->ring_used != 0 || r->in_flight != 0 || r->state == SI_DRAINING)) {
            if (gone(core, r)) {
                return;
            }
            file_service(core, r);
            if (r->write_error != noErr) {
                finish(core, r, r->write_error);
                break;
            }
            if (r->state == SI_DRAINING && r->ring_used == 0 && r->in_flight == 0) {
                finish(core, r, r->end_error);
                break;
            }
        }
        spb = r->spb;
        frame = frame_bytes(d);
        frames = SI_STAGE_BYTES / 4u;
        if (r->state == SI_RECORDING) {
            if (r->target - r->done < frame) {
                finish(core, r, noErr);
                if (r->generation == generation && r->state == SI_DRAINING) {
                    continue;
                }
                return;
            }
            if (frames > (r->target - r->done) / frame) {
                frames = (r->target - r->done) / frame;
            }
        }
        read.buffer = r->stage;
        read.capacity = 4u * frames;
        read.got = read.dropped = read.stalls = 0;
        err = drive(core, r, SOUND_RECORD_READ, &read, (uint32_t)sizeof read);
        if (r->state == SI_DRAINING) {
            if (err != 0 || read.got == 0) {
                break;
            }
            continue; /* thrown away: the input runs on so that the driver's messages keep coming */
        }
        if (err != 0) {
            if (core->background != 0 && !stalled_for_good(core, r)) {
                break; /* left to the program's own calls */
            }
            finish(core, r, (int16_t)err);
            break;
        }
        if (read.got == 0) {
            /* paused: nothing is waited for, except inside a synchronous call, which nothing else would end */
            if (callbacks && (r->state == SI_RECORDING || !r->async) && stalled_for_good(core, r)) {
                finish(core, r, siInputDeviceErr);
            }
            break;
        }
        if (r->state == SI_PAUSED) {
            r->lost = read.dropped + read.stalls; /* what was lost in a pause is not missed */
            continue; /* thrown away, so that nothing old comes after the pause */
        }
        /* asked here, after the message to the driver and before the buffer, the file and the routine */
        if (gone(core, r)) {
            return;
        }
        peak = 0;
        bytes = si_frames_to_output(r->stage, read.got / 4u, d->channels, d->size, d->twos, &peak);
        r->meter = (uint8_t)(!d->meter_on ? 0 : peak >= 0x8000 ? 255 : peak >> 7);
        if (r->to_file) {
            if (!file_put(core, r, r->stage, bytes)) {
                finish(core, r, SI_OVERFLOW_ERR); /* what is in the buffer is still written */
                continue;
            }
            if (r->write_error != noErr) {
                continue; /* ends at the top */
            }
        } else if (r->looped) {
            /* a gap is never recorded over: the recording ends with what came before it */
            uint32_t at = r->done % spb->bufferLength, first = spb->bufferLength - at;

            if (read.dropped + read.stalls > r->lost || bytes > spb->bufferLength - (r->done - r->taken)) {
                finish(core, r, SI_OVERFLOW_ERR);
                break;
            }
            if (first > bytes) {
                first = bytes;
            }
            copy_bytes(spb->bufferPtr + at, r->stage, first);
            copy_bytes(spb->bufferPtr, r->stage + first, bytes - first);
        } else if (spb->bufferPtr != 0) {
            copy_bytes(spb->bufferPtr + r->done, r->stage, bytes);
        }
        r->done += bytes;
        r->heard = si_host_ticks(core->context);
        if (r->to_file) {
            file_service(core, r);
        }
        if (callbacks && spb->interruptRoutine != 0) {
            si_host_interrupt(core->context, spb->interruptRoutine, spb,
                                 !r->to_file && spb->bufferPtr != 0 ? spb->bufferPtr + r->done - bytes : r->stage,
                                 (int16_t)(peak > 0x7FFF ? 0x7FFF : peak), bytes);
            if (r->generation != generation) {
                return; /* stopped, closed or begun again from inside: nothing of this one is ours any more */
            }
        }
    }
    if (r->generation == generation) {
        r->pumping = 0;
    }
}

void si_pump_background(SICore *core)
{
    core->background++;
    si_pump(core);
    core->background--;
}

void si_pump(SICore *core)
{
    int i;

    si_reap(core); /* also a reference with nothing to move: the input does not stay taken */

    for (i = 0; i < SI_MAX_REFS; i++) {
        if (core->ref[i].used && (!core->ref[i].closing || core->ref[i].state == SI_DRAINING)) {
            pump_ref(core, &core->ref[i], 1);
        }
    }
}

static void device_levels(const SIDevice *d, SoundRecordLevels *levels)
{
    levels->source = (uint32_t)d->source;
    levels->gain_left = ((d->gain_left - SI_GAIN_LOW) * 15u + 0x8000u) >> 16;
    levels->gain_right = ((d->gain_right - SI_GAIN_LOW) * 15u + 0x8000u) >> 16;
    levels->thru = (uint32_t)d->thru;
}

/* A recording that does not begin: 'count' and 'milliseconds' stay as the program set them (measured on 7.5.5
 * for a bad reference number), so the same block can be used again. The result says why; spb.error gets it too,
 * for a program that watches the block, except with a bad reference number (measured: 7.5.5 leaves it). */
static int16_t not_started(SPB *spb, int16_t error)
{
    return spb->error = error;
}

static int16_t record(SICore *core, SPB *spb, int async, int to_file, int16_t file, int looped)
{
    const SIDevice *d;
    SIRef *r;
    SoundRecordStart start;
    uint32_t target, generation, stalled = 0;
    int32_t err;

    if (spb == 0) {
        return paramErr;
    }
    r = find_ref(core, spb->inRefNum);
    if (r == 0) {
        /* measured on 7.5.5: 0 and -1, synchronous and asynchronous; the block is not written. HYPOTHESIS:
         * a recording to a file that is open answers the same. */
        return spb->inRefNum == 0 ? siDeviceBusyErr : bad_ref();
    }
    d = &core->device[r->device];
    if (!r->write) {
        return not_started(spb, permErr); /* HYPOTHESIS */
    }
    if (r->closing || r->state != SI_IDLE) {
        return not_started(spb, siDeviceBusyErr);
    }
    if (!to_file && ((spb->bufferPtr == 0 && spb->interruptRoutine == 0) ||
                     (spb->bufferPtr != 0 && spb->bufferLength == 0))) {
        return not_started(spb, siNoBufferSpecified);
    }
    /* HYPOTHESIS: 'count' goes before 'milliseconds'; neither = the whole buffer, or until stopped */
    target = spb->count != 0 ? spb->count : spb->milliseconds != 0 ? ms_to_bytes(d, spb->milliseconds) : 0;
    if (!to_file && !looped && spb->bufferPtr != 0 && (target == 0 || target > spb->bufferLength)) {
        target = spb->bufferLength;
    }
    if (target == 0 || target > SI_UNLIMITED) {
        target = SI_UNLIMITED;
    }
    if (to_file) {
        int16_t no_room = file_prepare(core, r, d, file);

        if (no_room != noErr) {
            return not_started(spb, no_room);
        }
    }
    start.rate = d->rate;
    device_levels(d, &start.levels);
    err = drive(core, r, SOUND_RECORD_START, &start, (uint32_t)sizeof start);
    if (err == siDeviceBusyErr) {
        /* this reference is idle, so what runs is left over from a stop that did not arrive */
        (void)drive(core, r, SOUND_RECORD_STOP, 0, 0);
        err = drive(core, r, SOUND_RECORD_START, &start, (uint32_t)sizeof start);
    }
    if (err != 0) {
        /* Asynchronous too: the completion routine is NOT called for a recording that never began; the
         * result of SPBRecord and spb.error say why. 7.5.5 was measured to call none for a bad reference
         * number (nothing in one second); for a failing driver it is a HYPOTHESIS. */
        return not_started(spb, (int16_t)err);
    }
    r->spb = spb;
    r->async = async;
    r->to_file = to_file;
    r->file = file;
    r->target = target;
    r->done = 0;
    r->looped = looped;
    r->taken = r->lost = 0;
    r->heard = si_host_ticks(core->context);
    r->meter = 0;
    r->last_error = noErr;
    r->stop_owed = 0;
    r->state = SI_RECORDING;
    generation = ++r->generation;
    spb->error = 1; /* HYPOTHESIS: "under way", as for other asynchronous calls */
    if (async) {
        return noErr;
    }
    while (r->generation == generation) {
        uint32_t before = r->done;

        pump_ref(core, r, 1);
        if (r->generation != generation) {
            break;
        }
        stalled = r->done != before || r->state == SI_DRAINING ? 0 : stalled + 1u;
        if (stalled >= SI_STALL_LOOKS) {
            finish(core, r, siInputDeviceErr);
        } else if (si_host_idle(core->context) != 0) {
            finish(core, r, abortErr);
        }
        if (r->generation == generation && r->state == SI_DRAINING && may_wait(core)) {
            finish(core, r, r->end_error); /* nothing else would end a synchronous call: write and wait */
        }
    }
    return spb->error;
}

int16_t si_record(SICore *core, SPB *spb, int async)
{
    return record(core, spb, async != 0, 0, 0, 0);
}

int16_t si_record_to_file(SICore *core, int16_t file, SPB *spb, int async)
{
    if (file == 0 && spb != 0) {
        return rfNumErr; /* measured on 7.5.5 (with a bad reference number): the block is not written */
    }
    return record(core, spb, async != 0, 1, file, 0);
}

int16_t si_record_ring(SICore *core, SPB *spb)
{
    if (spb != 0 && (spb->bufferPtr == 0 || spb->bufferLength == 0)) {
        return siNoBufferSpecified;
    }
    return record(core, spb, 1, 0, 0, 1);
}

int16_t si_ring_take(SICore *core, int32_t refnum, uint32_t bytes)
{
    SIRef *r = find_ref(core, refnum);

    if (r == 0) {
        return bad_ref();
    }
    r->taken += bytes < r->done - r->taken ? bytes : r->done - r->taken;
    return noErr;
}

int16_t si_pause(SICore *core, int32_t refnum)
{
    SIRef *r = find_ref(core, refnum);

    if (r == 0) {
        return bad_ref();
    }
    if (r->state == SI_RECORDING) {
        if (!r->pumping) {
            pump_ref(core, r, 0); /* what was recorded before the pause belongs to the recording */
        }
        if (r->state == SI_RECORDING) {
            r->state = SI_PAUSED;
            r->meter = 0;
        }
    }
    return noErr; /* HYPOTHESIS: also when nothing is being recorded */
}

int16_t si_resume(SICore *core, int32_t refnum)
{
    SIRef *r = find_ref(core, refnum);

    if (r == 0) {
        return bad_ref();
    }
    if (r->state == SI_PAUSED) {
        if (!r->pumping) {
            pump_ref(core, r, 0); /* throws away what arrived during the pause */
        }
        if (r->state == SI_PAUSED) {
            r->state = SI_RECORDING;
            r->heard = si_host_ticks(core->context);
        }
    }
    return noErr;
}

static void stop(SICore *core, SIRef *r)
{
    uint32_t generation = r->generation;

    if (r->state == SI_IDLE) {
        pay_stop(core, r);
        return;
    }
    if (!r->pumping && r->state != SI_DRAINING) {
        pump_ref(core, r, 0); /* may fill the buffer: then the recording ends by itself */
    }
    if (r->generation == generation) {
        finish(core, r, abortErr); /* HYPOTHESIS */
    }
}

int16_t si_stop(SICore *core, int32_t refnum)
{
    SIRef *r = find_ref(core, refnum);

    if (r == 0) {
        return bad_ref();
    }
    stop(core, r);
    return noErr;
}

int16_t si_close(SICore *core, int32_t refnum)
{
    SIRef *r = find_ref(core, refnum);

    if (r == 0 || r->closing) {
        return siBadRefNum; /* measured on 7.5.5: 0, -1 and any other number */
    }
    r->closing = 1; /* a completion routine called below can neither record on it nor close it again */
    finish(core, r, abortErr);
    if (!r->used) {
        r->closing = 0;
        return noErr; /* its program is gone: dropped */
    }
    if (r->state == SI_DRAINING) {
        r->close_after = 1; /* on the cooperative interrupt: closed when the last byte is written */
        return noErr;
    }
    release_ref(core, r);
    return noErr;
}

/* Not si_close: the program's routines may no longer be mapped when it ends, and its SPB and file are its own
 * business then. */
void si_close_all(SICore *core)
{
    SIRef *r;
    int i;

    for (i = 0; i < SI_MAX_REFS; i++) {
        r = &core->ref[i];
        if (!r->used || (r->closing && r->state != SI_DRAINING)) {
            continue;
        }
        end_recording(core, r, abortErr, 0); /* whoever is in the middle of this reference stops */
        if (r->in_flight != 0) {
            /* its bytes and the block that describes it are this program's: the write ends first */
            uint32_t since = si_host_ticks(core->context);

            while (r->in_flight != 0 && si_host_ticks(core->context) - since < SI_WRITE_LIMIT_TICKS) {
                si_host_wait(core->context);
                file_poll(core, r);
                r->ring_used = 0;
            }
        }
        release_ref(core, r);
    }
}

int16_t si_status(SICore *core, int32_t refnum, int16_t *status, int16_t *meter, uint32_t *total_samples,
                  uint32_t *samples, uint32_t *total_ms, uint32_t *ms)
{
    SIRef *r = find_ref(core, refnum);
    const SIDevice *d;
    uint32_t total;

    if (r == 0) {
        /* measured on 7.5.5: the status word is written, nothing else (7.5.5 writes -21 for -1, -64 for 0),
         * so that a program that watches the word stops */
        if (status != 0) {
            *status = badUnitErr;
        }
        return bad_ref();
    }
    pump_ref(core, r, 1);
    d = &core->device[r->device];
    total = r->target == SI_UNLIMITED ? 0 : r->target; /* HYPOTHESIS: 0 while there is no end */
    if (status != 0) {
        *status = (int16_t)(r->state != SI_IDLE ? 1 : r->last_error); /* HYPOTHESIS: 1 */
    }
    if (meter != 0) {
        *meter = r->meter;
    }
    /* The two "samples" are bytes, whatever the name says: measured on 7.5.5, 88,200 for one second of 16-bit
     * stereo at 22,050 Hz (programs size their progress bars with them). Other formats: HYPOTHESIS. */
    if (total_samples != 0) {
        *total_samples = total;
    }
    if (samples != 0) {
        *samples = r->done;
    }
    if (total_ms != 0) {
        *total_ms = bytes_to_ms(d, total);
    }
    if (ms != 0) {
        *ms = bytes_to_ms(d, r->done);
    }
    return noErr;
}

int16_t si_ms_to_bytes(SICore *core, int32_t refnum, int32_t *value)
{
    SIRef *r = find_ref(core, refnum);

    if (r == 0) {
        return bad_ref();
    }
    if (value == 0 || *value < 0) {
        return paramErr;
    }
    *value = (int32_t)ms_to_bytes(&core->device[r->device], (uint32_t)*value);
    return noErr;
}

int16_t si_bytes_to_ms(SICore *core, int32_t refnum, int32_t *value)
{
    SIRef *r = find_ref(core, refnum);

    if (r == 0) {
        return bad_ref();
    }
    if (value == 0 || *value < 0) {
        return paramErr;
    }
    *value = (int32_t)bytes_to_ms(&core->device[r->device], (uint32_t)*value);
    return noErr;
}

/* ---- settings ---------------------------------------------------------------------------------------------- */
static void give16(void *data, int32_t v)
{
    int16_t w = (int16_t)v;

    copy_bytes(data, &w, 2);
}

static void give32(void *data, uint32_t v)
{
    copy_bytes(data, &v, 4);
}

static int32_t take16(const void *data)
{
    int16_t w;

    copy_bytes(&w, data, 2);
    return w;
}

static uint32_t take32(const void *data)
{
    uint32_t v;

    copy_bytes(&v, data, 4);
    return v;
}

/* { short count; Handle list } */
static int16_t give_list(SICore *core, void *data, int count, const void *list, uint32_t bytes)
{
    void *handle = si_host_new_handle(core->context, list, bytes);

    if (handle == 0) {
        return memFullErr;
    }
    give16(data, count);
    copy_bytes((uint8_t *)data + 2, &handle, (uint32_t)sizeof handle);
    return noErr;
}

/* The body of a 'STR#': a count and the names. */
static const uint8_t source_names[] = "\000\003" "\012Microphone" "\002CD" "\007Line In";

int16_t si_get_info(SICore *core, int32_t refnum, uint32_t selector, void *data)
{
    static const int16_t sizes[2] = { 8, 16 };
    SIRef *r = find_ref(core, refnum);
    const SIDevice *d;
    void *handle;
    int i, busy = 0;

    if (r == 0) {
        return bad_ref();
    }
    if (data == 0) {
        return paramErr;
    }
    d = &core->device[r->device];
    switch (selector) {
    case siNumberChannels:
        give16(data, d->channels);
        return noErr;
    case siChannelAvailable:
        give16(data, 2);
        return noErr;
    case siSampleSize:
        give16(data, d->size);
        return noErr;
    case siSampleSizeAvailable:
        return give_list(core, data, 2, sizes, (uint32_t)sizeof sizes);
    case siSampleRate:
        give32(data, d->rate);
        return noErr;
    case siSampleRateAvailable:
        return give_list(core, data, SI_RATES, si_rates, (uint32_t)sizeof si_rates);
    case siInputGain:
        give32(data, d->gain_left / 2u + d->gain_right / 2u);
        return noErr;
    case siStereoInputGain:
        give32(data, d->gain_left);
        give32((uint8_t *)data + 4, d->gain_right);
        return noErr;
    case siInputSource:
        give16(data, d->source);
        return noErr;
    case siInputSourceNames:
        handle = si_host_new_handle(core->context, source_names, (uint32_t)sizeof source_names - 1u);
        if (handle == 0) {
            return memFullErr;
        }
        copy_bytes(data, &handle, (uint32_t)sizeof handle);
        return noErr;
    case siLevelMeterOnOff: /* { short on; short level } */
        give16(data, d->meter_on);
        give16((uint8_t *)data + 2, r->meter);
        return noErr;
    case siContinuous:
        give16(data, d->continuous);
        return noErr;
    case siTwosComplementOnOff:
        give16(data, d->twos);
        return noErr;
    case siPlayThruOnOff:
        give16(data, d->thru);
        return noErr;
    case siAsync:
    case siCompressionFactor:
        give16(data, 1);
        return noErr;
    case siDeviceConnected:
        give16(data, 0); /* as measured */
        return noErr;
    case siHardwareBusy:
        for (i = 0; i < SI_MAX_REFS; i++) {
            busy |= core->ref[i].used && core->ref[i].device == r->device && core->ref[i].state != SI_IDLE;
        }
        give16(data, busy);
        return noErr;
    case siDeviceBufferInfo:
        give32(data, SI_DMA_BYTES);
        return noErr;
    case siCompressionType:
        give32(data, siNoCompression);
        return noErr;
    case siCompressionAvailable: {
        static const uint32_t none = siNoCompression;

        return give_list(core, data, 1, &none, 4);
    }
    case siDeviceName:
        copy_name(data, d->name);
        return noErr;
    default:
        return siUnknownInfoType;
    }
}

static int rate_known(uint32_t rate)
{
    int i;

    for (i = 0; i < SI_RATES; i++) {
        if (si_rates[i] == rate) {
            return 1;
        }
    }
    return 0;
}

static int16_t send_levels(SICore *core, const SIRef *r)
{
    const SIDevice *d = &core->device[r->device];
    SoundRecordLevels levels;

    device_levels(d, &levels);
    return (int16_t)drive(core, r, SOUND_RECORD_LEVELS, &levels, (uint32_t)sizeof levels);
}

int16_t si_set_info(SICore *core, int32_t refnum, uint32_t selector, const void *data)
{
    SIRef *r = find_ref(core, refnum);
    SIDevice *d;
    uint32_t left, right;
    int32_t v;
    int i, busy = 0;

    if (r == 0) {
        return bad_ref();
    }
    if (data == 0) {
        return paramErr;
    }
    if (!r->write) {
        return permErr; /* HYPOTHESIS */
    }
    d = &core->device[r->device];
    for (i = 0; i < SI_MAX_REFS; i++) {
        busy |= core->ref[i].used && core->ref[i].device == r->device && core->ref[i].state != SI_IDLE;
    }
    switch (selector) {
    case siNumberChannels:
        v = take16(data);
        if (v != 1 && v != 2) {
            return notEnoughHardwareErr;
        }
        if (busy) {
            return siDeviceBusyErr;
        }
        d->channels = (int16_t)v;
        return noErr;
    case siSampleSize:
        v = take16(data);
        if (v != 8 && v != 16) {
            return siInvalidSampleSize;
        }
        if (busy) {
            return siDeviceBusyErr;
        }
        d->size = (int16_t)v;
        return noErr;
    case siSampleRate:
        if (!rate_known(take32(data))) {
            return siInvalidSampleRate;
        }
        if (busy) {
            return siDeviceBusyErr;
        }
        d->rate = take32(data);
        return noErr;
    case siRecordingQuality:
        left = take32(data);
        if (left != siCDQuality && left != siBestQuality) {
            return siUnknownQuality; /* the other two qualities need MACE compression */
        }
        if (busy) {
            return siDeviceBusyErr;
        }
        d->rate = left == siCDQuality ? 44100u << 16 : 22050u << 16;
        d->channels = (int16_t)(left == siCDQuality ? 2 : 1);
        d->size = (int16_t)(left == siCDQuality ? 16 : 8);
        return noErr;
    case siCompressionType:
        return take32(data) == siNoCompression ? (int16_t)noErr : (int16_t)siInvalidCompression;
    case siTwosComplementOnOff:
        if (busy) {
            return siDeviceBusyErr;
        }
        d->twos = (int16_t)(take16(data) != 0);
        return noErr;
    case siContinuous:
        d->continuous = (int16_t)(take16(data) != 0); /* kept; the DMA always runs without a break */
        return noErr;
    case siLevelMeterOnOff:
        d->meter_on = (int16_t)(take16(data) != 0);
        return noErr;
    case siPlayThruOnOff: /* 0 off, 1..7 the volume; the codec has no volume for it, so on is on */
        v = take16(data);
        if (v < 0 || v > 7) {
            return paramErr;
        }
        d->thru = (int16_t)v;
        return send_levels(core, r);
    case siInputSource:
        v = take16(data);
        if (v < (int32_t)kSoundSourceNone || v > (int32_t)kSoundSourceLine) {
            return paramErr;
        }
        d->source = (int16_t)v;
        return send_levels(core, r);
    case siInputGain:
    case siStereoInputGain:
        left = take32(data);
        right = selector == siStereoInputGain ? take32((const uint8_t *)data + 4) : left;
        if (left < SI_GAIN_LOW || left > SI_GAIN_HIGH || right < SI_GAIN_LOW || right > SI_GAIN_HIGH) {
            return paramErr;
        }
        d->gain_left = left;
        d->gain_right = right;
        return send_levels(core, r);
    default:
        return siUnknownInfoType;
    }
}

/* ---- file and resource headers ----------------------------------------------------------------------------- */
/* A 16.16 rate as an IEEE 80-bit number. */
static void put_extended(uint8_t *p, uint32_t rate)
{
    uint32_t exponent = 16383u + 15u, mantissa = rate;

    while ((mantissa & 0x80000000u) == 0 && mantissa != 0) {
        mantissa <<= 1;
        exponent--;
    }
    put16(p, mantissa != 0 ? exponent : 0);
    put32(p + 2, mantissa);
    put32(p + 6, 0);
}

static int16_t check_format(int16_t channels, uint32_t rate, int16_t size, uint32_t compression)
{
    if (compression != siNoCompression) {
        return siInvalidCompression;
    }
    if (channels != 1 && channels != 2) {
        return paramErr;
    }
    if (size != 8 && size != 16) {
        return siInvalidSampleSize;
    }
    return rate == 0 ? (int16_t)siInvalidSampleRate : (int16_t)noErr;
}

int16_t si_aiff_header(uint8_t *out, int16_t channels, uint32_t rate, int16_t size, uint32_t compression,
                       uint32_t bytes, uint32_t frames)
{
    int16_t err = check_format(channels, rate, size, compression);

    if (err != noErr) {
        return err;
    }
    put32(out, SI_FOURCC('F', 'O', 'R', 'M'));
    put32(out + 4, 46u + bytes + (bytes & 1u));
    put32(out + 8, SI_FOURCC('A', 'I', 'F', 'F'));
    put32(out + 12, SI_FOURCC('C', 'O', 'M', 'M'));
    put32(out + 16, 18);
    put16(out + 20, (uint32_t)channels);
    put32(out + 22, frames);
    put16(out + 26, (uint32_t)size);
    put_extended(out + 28, rate);
    put32(out + 38, SI_FOURCC('S', 'S', 'N', 'D'));
    put32(out + 42, 8u + bytes);
    put32(out + 46, 0); /* offset */
    put32(out + 50, 0); /* block size */
    return noErr;
}

/* HYPOTHESIS: the resource's layout follows Inside Macintosh; compare with what 7.5.5's routine writes. */
int16_t si_snd_header(uint8_t *out, uint32_t capacity, int16_t channels, uint32_t rate, int16_t size,
                      uint32_t compression, int16_t base_note, uint32_t bytes, int16_t *length)
{
    int16_t err = check_format(channels, rate, size, compression);
    int extended = channels != 1 || size != 8;
    uint32_t n = extended ? 84u : 42u, i;
    uint8_t *h;

    if (err != noErr) {
        return err;
    }
    if (length != 0) {
        *length = (int16_t)n;
    }
    if (out == 0) {
        return noErr;
    }
    if (capacity < n) {
        return paramErr;
    }
    for (i = 0; i < n; i++) {
        out[i] = 0;
    }
    put16(out, 1);                                  /* format 1 */
    put16(out + 2, 1);                              /* one synthesizer */
    put16(out + 4, 5);                              /* sampledSynth */
    put32(out + 6, channels == 2 ? 0xC0u : 0x80u);  /* initStereo or initMono */
    put16(out + 10, 1);                             /* one command */
    put16(out + 12, 0x8051u);                       /* bufferCmd, with data offset */
    put32(out + 16, 20);
    h = out + 20;
    put32(h + 4, extended ? (uint32_t)channels : bytes);
    put32(h + 8, rate);
    h[20] = (uint8_t)(extended ? 0xFFu : 0u);                  /* extSH or stdSH */
    h[21] = (uint8_t)base_note;
    if (extended) {
        put32(h + 22, bytes / ((uint32_t)channels * ((uint32_t)size / 8u)));
        put_extended(h + 26, rate);
        put16(h + 48, (uint32_t)size);
    }
    return noErr;
}
