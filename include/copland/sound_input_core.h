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
#define SI_R1_SND_RECORD         siNoSoundInHardware /* SndRecord */
#define SI_R1_SND_RECORD_TO_FILE siNoSoundInHardware /* SndRecordToFile */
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

#define SI_AIFF_HEADER_BYTES 54
#define SI_SND_HEADER_MAX    84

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
int32_t si_host_file_write(void *context, int16_t file, const void *data, uint32_t bytes);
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

typedef enum { SI_IDLE, SI_RECORDING, SI_PAUSED } SIState;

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
    uint32_t heard;      /* when the recording began, was resumed or last got bytes */
    int16_t last_error;
    uint8_t meter;
    uint8_t *stage;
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
int16_t si_pause(SICore *core, int32_t refnum);
int16_t si_resume(SICore *core, int32_t refnum);
int16_t si_stop(SICore *core, int32_t refnum);
int16_t si_status(SICore *core, int32_t refnum, int16_t *status, int16_t *meter, uint32_t *total_samples,
                  uint32_t *samples, uint32_t *total_ms, uint32_t *ms);
int16_t si_get_info(SICore *core, int32_t refnum, uint32_t selector, void *data);
int16_t si_set_info(SICore *core, int32_t refnum, uint32_t selector, const void *data);
int16_t si_ms_to_bytes(SICore *core, int32_t refnum, int32_t *value);
int16_t si_bytes_to_ms(SICore *core, int32_t refnum, int32_t *value);
int16_t si_snd_record(const SICore *core, int to_file);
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
