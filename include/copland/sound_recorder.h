/*
 * The recording window behind SndRecord and SndRecordToFile: what it does and how it looks, with no Toolbox call
 * of its own. Everything outside goes through the sr_host_* functions: sound_recorder_mac.c in Copland, a test on
 * the host. Part of the library SoundInput.
 *
 * What it follows, and what is a guess: documentation/research/findings/Sound_Recording_Window.md
 */
#ifndef COPLAND_SOUND_RECORDER_H
#define COPLAND_SOUND_RECORDER_H

#include <stdint.h>

#include "sound_ima.h"
#include "sound_input.h"

/* The content of the window. SndRecord's corner is its top left, in global coordinates. */
#define SR_WIDTH  306
/* Left of the largest handle for the window and the playing: System 7.5.5's figure (its recording window takes
 * MaxMem less 30,720 bytes). */
#define SR_HEAP_RESERVE 0x7800u
#define SR_LEAST        22050u     /* sample bytes: a shorter room opens no window (a second of 'best') */
#define SR_ROOM_MOST    0x800000u  /* a heap that says it can grow further is not asked for more */
#define SR_ROOM_STEP    1024u
/* Compressed recording: the input fills a ring of 16-bit sound, from which the window makes packets. */
#define SR_RING_MOST    0x20000u   /* 3 s of mono at 22,050 Hz */
#define SR_RING_LEAST   0x8000u    /* 0.7 s: with less memory than that, the sound is not compressed */
#define SR_PACK_CHUNK   8192u      /* sample bytes made into packets in one go; a file is written that often */
#define SR_HEIGHT 100

/* The controls. The numbers are also the item numbers a filter procedure sees (HYPOTHESIS: 1 and 2 as in any
 * dialog; Inside Macintosh gives no numbers). */
typedef enum {
    SR_NOTHING = 0,
    SR_SAVE = 1,
    SR_CANCEL = 2,
    SR_RECORD = 3,
    SR_STOP = 4,
    SR_PAUSE = 5,
    SR_PLAY = 6
} SRItem;
#define SR_ITEMS 6

typedef enum {
    SR_EMPTY,       /* nothing recorded */
    SR_RECORDING,
    SR_RECORD_HELD, /* paused while recording */
    SR_STOPPED,     /* there is a sound */
    SR_PLAYING,
    SR_PLAY_HELD,
    SR_DONE         /* Save or Cancel: 'result' is what the call returns */
} SRState;

typedef struct {
    uint32_t rate; /* whole Hertz */
    int16_t channels, size;
    int twos;      /* 8-bit samples in two's complement (a file) instead of offset binary ('snd ') */
    int compress;  /* recorded as 16-bit and made IMA 4:1 (sound_ima.h) while it is recorded */
} SRFormat;

typedef struct {
    void *context;       /* handed to every sr_host_* function */
    int to_file;
    int16_t file;
    void ***handle_out;  /* SndRecord's sndHandle */
    void **handle;       /* where the samples go */
    int own_handle;      /* made here, not the program's */
    uint32_t header;     /* bytes before the samples */
    uint32_t capacity;   /* sample bytes there is room for */
    uint32_t done;       /* sample bytes recorded */
    int32_t mark, end;   /* the file's position and length before the call */
    SRFormat format;
    SRState state;
    uint32_t played;     /* sample bytes played */
    /* compressed recording only; 'capacity', 'done' and 'played' stay in 16-bit sample bytes */
    void **ring;
    uint32_t ring_size;
    uint32_t packed;     /* sample bytes made into packets */
    uint32_t packets;    /* bytes of packets in the handle or the file */
    SIImaState ima[2];
    uint8_t meter;
    int16_t result;
} SRWindow;

/* A quality's format. 0: not a quality there is. */
int sr_format(uint32_t quality, int to_file, SRFormat *format);

/* Takes what the recording needs. noErr: show the window and call the functions below until state == SR_DONE,
 * then sr_finish. Any other result is the call's, and the window leaves no handle of its own and no open input
 * behind. */
int16_t sr_begin_memory(SRWindow *w, void *context, uint32_t quality, void ***sndHandle);
int16_t sr_begin_file(SRWindow *w, void *context, uint32_t quality, int16_t fRefNum);
/* Gives the device back; returns the call's result. */
int16_t sr_finish(SRWindow *w);

/* The largest handle the program's heap gives, growing it if need be; at most SR_ROOM_MOST. */
uint32_t sr_room(void *context);

SRItem sr_hit(int h, int v); /* the control at a point of the content */
int sr_enabled(const SRWindow *w, SRItem item);
void sr_item(SRWindow *w, SRItem item); /* a control was used; one that is not enabled does nothing */
SRItem sr_key(const SRWindow *w, int character, int command); /* the control a key stands for */
void sr_tick(SRWindow *w);              /* follow the recording or the playing, and compress: often */

/* The time line. 'out' takes 16 bytes. */
void sr_elapsed_text(const SRWindow *w, char *out);
void sr_limit_text(const SRWindow *w, char *out, const char **unit);

/* Draws the whole content with sr_host_box and sr_host_text. */
void sr_draw(const SRWindow *w);

/* ---- the calls in Copland (sound_recorder_mac.c) ----------------------------------------------------------- */
/* SndRecord and SndRecordToFile: the whole call, window and all. 'filter' may be 0; 'corner' is a Point. */
int16_t sr_mac_record(void *filter, uint32_t corner, uint32_t quality, void ***sndHandle);
int16_t sr_mac_record_to_file(void *filter, uint32_t corner, uint32_t quality, int16_t fRefNum);

/* ---- what the window needs from outside ------------------------------------------------------------------- */
/* Opens the input and sets the format; the result is the call's when not noErr. -220 (no input) is a HYPOTHESIS. */
int16_t sr_host_open(void *context, const SRFormat *format);
void sr_host_close(void *context); /* restores the input's settings */
/* Starts an asynchronous recording of at most 'bytes': into 'buffer', or with buffer 0 into 'file' at its mark. */
int16_t sr_host_record(void *context, uint8_t *buffer, int16_t file, uint32_t bytes);
/* The same into a ring used again and again, at most 'limit' bytes in all; sr_host_take says how many more bytes of
 * it have been used (sound_input_core.h: si_record_ring). */
int16_t sr_host_record_ring(void *context, uint8_t *ring, uint32_t size, uint32_t limit);
void sr_host_take(void *context, uint32_t bytes);
void sr_host_pause(void *context);
void sr_host_resume(void *context);
void sr_host_stop(void *context);
/* *running: still recording (or paused). *done: bytes. *meter: 0..255. */
void sr_host_status(void *context, int *running, uint32_t *done, uint8_t *meter);
/* Plays the recording: from 'handle' (header and samples), or with handle 0 from the file at 'from'. */
int16_t sr_host_play(void *context, const SRWindow *w, void **handle, int32_t from);
void sr_host_play_hold(void *context, int hold);
void sr_host_play_stop(void *context);
int sr_host_playing(void *context, uint32_t *played);
void sr_host_beep(void *context);

/* Memory Manager, the program's heap. A locked handle's bytes are at *handle. */
void **sr_host_new_handle(void *context, uint32_t bytes);
uint32_t sr_host_handle_size(void *context, void **handle);
int16_t sr_host_set_handle_size(void *context, void **handle, uint32_t bytes);
void sr_host_dispose_handle(void *context, void **handle);
void sr_host_lock(void *context, void **handle);
void sr_host_unlock(void *context, void **handle); /* back to what it was */
uint32_t sr_host_largest_block(void *context); /* in the heap as it is (MaxMem) */
uint32_t sr_host_heap_growth(void *context);   /* by how much the Memory Manager says the heap can grow */

/* File Manager */
int16_t sr_host_get_position(void *context, int16_t file, int32_t *position);
int16_t sr_host_set_position(void *context, int16_t file, int32_t position);
int16_t sr_host_get_end(void *context, int16_t file, int32_t *end);
int16_t sr_host_set_end(void *context, int16_t file, int32_t end);
int16_t sr_host_write(void *context, int16_t file, const void *data, uint32_t bytes);
int16_t sr_host_free_space(void *context, int16_t file, uint32_t *bytes);

/* Drawing, in the content's coordinates; colours 0xRRGGBB. text: centred on h if 'centre'; small: the small font. */
void sr_host_box(void *context, int top, int left, int bottom, int right, uint32_t colour);
void sr_host_text(void *context, int h, int v, const char *text, int centre, int small, uint32_t colour);

#endif
