/*
 * sound_input_core.h - the Sound Input Manager's work, independent of the operating system
 * (sound_input_core.c). Everything outside goes through the si_host_* functions: memory, the sound input driver, files and the
 * program's routines. sound_input_copland.c is Copland's side of it.
 *
 * Memory: one SICore (static in the library) and, for each reference opened with write permission, one stage
 * buffer of SI_STAGE_BYTES. The driver's ring comes on top (awacs_record.h).
 *
 * THE PROGRAM THAT OPENED A DEVICE is remembered. Before the core touches anything of a program's (its SPB, its
 * buffer, its file, its routines) on a reference whose program may be another than the one running, it asks
 * whether that program still runs. If not, the reference is dropped: the driver is stopped and closed, nothing
 * of the program is read, written, freed or called.
 *
 * Nothing here runs by itself: si_pump moves recorded data and ends recordings. It is also run by si_status,
 * si_stop and a synchronous si_record. Not safe against being entered from a real interrupt while another
 * call is inside; routines called from here may call back in.
 */
#ifndef COPLAND_SOUND_INPUT_CORE_H
#define COPLAND_SOUND_INPUT_CORE_H

#include <stdint.h>

#include "sound_input.h"
#include "sound_input_driver.h"

/* ---- ANSWERS NOT YET MEASURED ON SYSTEM 7.5.5 -----------------------------------------------------------------
 * What a Mac without a sound input device answers (7.5.5 has been measured only WITH one: the settings a device
 * starts with, the information below and the version come from that run). Each is a published error code of
 * the Sound Input Manager that fits the case, a HYPOTHESIS until the 7.5.5 probe says otherwise. A Copland-only
 * call (SPBGetDefaultDevice, SPBSetDefaultDevice) has nothing to be compared with.
 * What a bad reference number gets was measured on 7.5.5 with a device and is in sound_input_core.c. */
#define SI_R1_VERSION            0x01048000u         /* measured, on a Mac WITH input; confirm on one without */
#define SI_R1_OPEN_NO_DEVICE     siBadSoundInDevice  /* SPBOpenDevice */
#define SI_R1_DEFAULT_DEVICE     siBadSoundInDevice  /* SPBGetDefaultDevice, SPBSetDefaultDevice */
#define SI_R1_GET_INDEXED        siBadSoundInDevice

/* ---- ours ---------------------------------------------------------------------------------------------- */
#define SI_MAX_DEVICES 4
#define SI_MAX_REFS    4
#define SI_STAGE_BYTES 4080u /* one driver reply (sound_input_driver.h) */
#define SI_NAME_BYTES  64 /* a Str63 */
#define SI_UNLIMITED   0xFFFFFFFCu
/* A recording that gets no byte for this long (ticks of 1/60 s) ends with siInputDeviceErr: an input that
 * delivers nothing does not hold the program. A synchronous one also ends after SI_STALL_LOOKS looks without
 * a byte, should the clock not move. */
#define SI_STALL_TICKS 180u
#define SI_STALL_LOOKS 3000u

/* RECORDING INTO A FILE. Copland lets a program's cooperative interrupt task start an asynchronous file call but
 * not a synchronous one (Devices: PBWriteSync asserts on any task but the program's own, PBWriteAsync also
 * allows the cooperative interrupt task). So the samples are put into a buffer and written from it with one
 * asynchronous write at a time, whoever is running. The buffer holds at least SI_RING_SECONDS of sound at the
 * rate of the recording (SI_RING_LEAST_SECONDS if the program's memory is short), never less than
 * SI_RING_MIN. Writes are at least SI_WRITE_MIN bytes and end on a 512-byte boundary of the file, but for the
 * last one. */
#define SI_RING_SECONDS 3u
#define SI_RING_LEAST_SECONDS 2u
#define SI_RING_MIN 65536u
#define SI_WRITE_MIN 4096u
#define SI_WRITE_MAX 32768u
/* How long the end of the program waits for a write that is under way (ticks). After that the buffer stays. */
#define SI_WRITE_LIMIT_TICKS 600u
/* The buffer overflowed: the disk did not keep up, or nobody was there to start the next write. */
#define SI_OVERFLOW_ERR (-36) /* ioErr (HYPOTHESIS: nothing on 7.5.5 to compare with) */

#define SI_AIFF_HEADER_BYTES 54
#define SI_SND_HEADER_MAX    84

/* The File Manager's parameter block as far as a write needs it (68K layout: ioResult at 16, ioRefNum at 24,
 * ioBuffer at 32, ioReqCount at 36, ioActCount at 40, ioPosMode at 44; no completion routine). */
typedef struct {
    uint8_t before_result[16];      /* 12: ioCompletion, 0: none */
    volatile int16_t result;        /* more than 0: under way */
    uint8_t before_refnum[6];
    int16_t refnum;
    uint8_t before_buffer[6];
    const void *buffer;
    int32_t request;
    volatile int32_t actual;
    int16_t pos_mode;               /* 0: at the mark */
    uint8_t rest[34];
} SIFileBlock;

/* A program, by its process serial number. */
typedef struct {
    uint32_t high, low;
} SIProgram;

/* What the core needs from outside. Plain functions, given at link time by sound_input_copland.c or by a test:
 * the Copland build cannot take the address of a function in code (tools/host/elf2pef). */
void *si_host_alloc(void *context, uint32_t bytes);
void si_host_release(void *context, void *memory);
/* A new handle holding a copy of the bytes (the caller of SPBGetDeviceInfo disposes of it), or 0. */
void *si_host_new_handle(void *context, const void *data, uint32_t bytes);
/* sound_input_driver.h; 'device' is the number given to si_add_device */
int32_t si_host_driver(void *context, int device, uint32_t selector, void *parameter, uint32_t size);
void si_host_completion(void *context, SICompletionUPP routine, SPB *spb);
void si_host_interrupt(void *context, SIInterruptUPP routine, SPB *spb, void *data, int16_t peak,
                       uint32_t bytes);
/* Start an asynchronous write at the file's mark; 'slot' is the reference's number (0..SI_MAX_REFS-1), one write
 * at a time for each. 0: under way, and the bytes must stay where they are until it has ended. */
int32_t si_host_write_begin(void *context, int slot, int16_t file, const void *data, uint32_t bytes);
/* 1: a write of this slot is still under way, also one that nobody waits for any more (its program is gone, or the
 * end of the program gave up): the slot's parameter block is the File Manager's until then. */
int si_host_write_busy(void *context, int slot);
/* 1: still under way. 0: done, negative: failed; *written then says how much went to the file. */
int32_t si_host_write_state(void *context, int slot, uint32_t *written);
void si_host_wait(void *context); /* let others run while a write is waited for */
/* Nonzero on the program's own task, the only one that may make a synchronous file call. */
int si_host_own_task(void *context);
/* The file's mark, or 0. A synchronous call: asked for on the program's own task only. */
uint32_t si_host_file_position(void *context, int16_t file);
int si_host_idle(void *context); /* inside a synchronous recording; nonzero = give it up */
uint32_t si_host_ticks(void *context); /* a clock that runs by itself, 60 a second */
int si_host_program(void *context, SIProgram *program);       /* the program that is calling; 0: not known */
int si_host_runs(void *context, const SIProgram *program);    /* does it still run? */
void si_host_lost(void *context); /* a program is gone: forget what was allocated in its memory */

typedef struct {
    uint8_t name[SI_NAME_BYTES];
    int used, has_driver, driver;
    int16_t sign_in_refnum; /* 0: not signed in with SPBSignInDevice */
    uint32_t rate;          /* 16.16 */
    uint32_t gain_left, gain_right; /* 16.16, 0.5 .. 1.5 */
    int16_t channels, size, source, meter_on, continuous, twos;
    int16_t thru;           /* play through: 0 off, 1..7 */
} SIDevice;

/* SI_DRAINING: a recording into a file whose end has come but whose bytes are not all written; the program sees it
 * as still under way. The input runs on (what it delivers is thrown away), so that the driver's messages keep
 * coming until the last write has ended. */
typedef enum { SI_IDLE, SI_RECORDING, SI_PAUSED, SI_DRAINING } SIState;

typedef struct {
    int used, device, write, closing, pumping, async, to_file;
    int stop_owed;       /* the driver did not take the STOP of an ended recording */
    int owned;           /* 'owner' is known */
    SIProgram owner;     /* the program that opened it */
    uint32_t serial;     /* part of the reference number */
    uint32_t generation; /* changes when a recording begins or ends */
    SIState state;
    SPB *spb;
    int16_t file;
    uint32_t target, done;
    int looped;          /* into a ring (si_record_ring): 'done' and 'taken' run on, the buffer is used again */
    uint32_t taken;      /* bytes of a looped recording the caller has used */
    uint32_t lost;       /* what the driver had counted as lost when it was last looked at */
    uint32_t heard;      /* when the recording began, was resumed or last got bytes */
    int16_t last_error;
    uint8_t meter;
    uint8_t *stage;
    /* into a file */
    uint8_t *ring;
    uint32_t ring_size, ring_in, ring_out, ring_used; /* ring_out is congruent to the file's mark modulo 512 */
    uint32_t in_flight;     /* bytes of the write under way, 0: none */
    uint32_t written;       /* bytes of this recording that are in the file */
    uint32_t mark;          /* the file's mark when the recording began */
    int16_t write_error;
    int16_t end_error;      /* what a draining recording ends with */
    int close_after;        /* SPBCloseDevice came while it was draining */
} SIRef;

typedef struct {
    void *context;   /* handed to every si_host_* function */
    SIDevice device[SI_MAX_DEVICES];
    SIRef ref[SI_MAX_REFS];
    int default_device;
    int background;      /* inside si_pump_background */
} SICore;

void si_init(SICore *core, void *context);
/* name: a Pascal string. driver < 0: a name without a driver (it cannot be opened). Returns the index or -1. */
int si_add_device(SICore *core, const uint8_t *name, int driver);
uint32_t si_version(const SICore *core);
int16_t si_sign_in(SICore *core, int16_t refnum, const uint8_t *name);
int16_t si_sign_out(SICore *core, int16_t refnum);
int16_t si_get_indexed(const SICore *core, int16_t index, uint8_t *name, void **icon);
int16_t si_get_default(const SICore *core, uint8_t *name);
int16_t si_set_default(SICore *core, const uint8_t *name);
int16_t si_open(SICore *core, const uint8_t *name, int16_t permission, int32_t *refnum);
int16_t si_close(SICore *core, int32_t refnum);
/* The program is ending: what it left open is stopped and closed. Nothing of it is called or written. */
void si_close_all(SICore *core);
void si_reap(SICore *core);      /* drop the references of programs that no longer run */
int16_t si_record(SICore *core, SPB *spb, int async);
int16_t si_record_to_file(SICore *core, int16_t file, SPB *spb, int async);
/* The library's own, for the recording window: an asynchronous recording into spb->bufferPtr used as a ring of
 * spb->bufferLength bytes, a whole number of frames. spb->count: where it ends, 0: until stopped. The status call
 * counts all bytes so far; the bytes before 'taken' may be written over, the others never are. A ring with no room
 * left, or sound the driver reports as lost, ends the recording with SI_OVERFLOW_ERR: what is counted is whole up
 * to there. */
int16_t si_record_ring(SICore *core, SPB *spb);
int16_t si_ring_take(SICore *core, int32_t refnum, uint32_t bytes); /* that many more have been used */
int16_t si_pause(SICore *core, int32_t refnum);
int16_t si_resume(SICore *core, int32_t refnum);
int16_t si_stop(SICore *core, int32_t refnum);
int16_t si_status(SICore *core, int32_t refnum, int16_t *status, int16_t *meter, uint32_t *total_samples,
                  uint32_t *samples, uint32_t *total_ms, uint32_t *ms);
int16_t si_get_info(SICore *core, int32_t refnum, uint32_t selector, void *data);
int16_t si_set_info(SICore *core, int32_t refnum, uint32_t selector, const void *data);
int16_t si_ms_to_bytes(SICore *core, int32_t refnum, int32_t *value);
int16_t si_bytes_to_ms(SICore *core, int32_t refnum, int32_t *value);
void si_pump(SICore *core);
/* The same from the cooperative interrupt handler, whose requests may fail where the program's own do not: an
 * error there ends a recording only once nothing has come for SI_STALL_TICKS. */
void si_pump_background(SICore *core);

/* ---- formats -------------------------------------------------------------------------------------------- */
uint32_t si_frames_to_output(uint8_t *samples, uint32_t frames, int channels, int size, int twos, int *peak);
/* out: SI_AIFF_HEADER_BYTES. An odd byte count needs one pad byte after the data. */
int16_t si_aiff_header(uint8_t *out, int16_t channels, uint32_t rate, int16_t size, uint32_t compression,
                       uint32_t bytes, uint32_t frames);
/* A format 1 'snd ' with one bufferCmd and a sound header; the samples follow it. out: 0 to ask the length. */
int16_t si_snd_header(uint8_t *out, uint32_t capacity, int16_t channels, uint32_t rate, int16_t size,
                      uint32_t compression, int16_t base_note, uint32_t bytes, int16_t *length);

#endif
