/*
 * sound_input_driver.h - how a sound input request travels from a program to the sound plug-in. Shared by
 * the library (sound_input_copland.c), SoundFPI (sound_family_interface.c), the driver (awacs_plugin.c,
 * awacs_record_message.h) and its recording logic (awacs_record.h).
 *
 * TRANSPORT. SoundFamilyRecord (SoundFPI) sends the sound family's "SoundOutObjectID" a message of seven
 * words: word 0 = SOUND_RECORD_MESSAGE, word 1 = the request, words 2..6 its parameters. The family hands
 * every word 0 other than "open output" to the plug-in's SoundPlugInSetInfo in its own task (goldenpatch
 * operation sound_family_output_info) with word 1, the address of word 2 and, in the third argument, the
 * address of the received message's control block. The answer's status is SetInfo's result; samples come
 * back in the reply buffer, by value, so no memory is shared between a program and the family.
 * A plug-in that does not know the requests (D11E4's Power Mac 7100 driver answers 38 to an unknown
 * selector) is a machine without sound input.
 *
 * WHO ASKS. Word 6 of every request is the program's own kernel process, as the library sees it when the
 * program opens the input. The library also takes samples from its cooperative interrupt handler, which
 * runs on another task and need not send with the program's process; the driver then refuses its requests
 * with -230. Runs 20261224_011829 and 20261224_011831 ended with that code at once, most likely for this
 * reason (not shown on the machine).
 *
 * Requests and their parameters (words 2..; a gain word holds the left step low, the right step high):
 *   'prob'  none                          is there an input? (nothing is allocated)
 *   'open'  none                          one kernel process at a time; see awacs_record_message.h
 *   'clos'  none
 *   'strt'  rate, source, gains, thru
 *   'stop'  none
 *   'read'  capacity, seen                reply: SoundRecordReply, then 'got' bytes; never waits
 *   'levl'  source, gains, thru
 *   'ntfy'  queue, p1, p2, seen           where to say that samples are waiting (SoundRecordNotify)
 *
 * SAMPLES WAITING. So that a program which only waits still gets its callbacks, the plug-in posts one kernel
 * notification (DeliverKernelNotification: queue, p1, p2) when the ring has samples. The kernel refuses that
 * call at hardware interrupt level (kernelExecutionLevelErr, -2411), so the input interrupt only sets an event
 * and a task of the plug-in posts (awacs_record_task.h). ONE MESSAGE AT A TIME: it posts no further one to
 * that queue until the reader says the last one has arrived ('seen' in 'read' or 'ntfy'). A queue the kernel
 * no longer takes is forgotten. 'open' and 'clos' forget the address.
 *
 * Recorded data is what the input DMA delivers: 16-bit stereo frames, left first, high byte first
 * (HYPOTHESIS for real hardware: taken from the output side of the same chip).
 */
#ifndef COPLAND_SOUND_INPUT_DRIVER_H
#define COPLAND_SOUND_INPUT_DRIVER_H

#include <stdint.h>

#define SOUND_RECORD_MESSAGE     7u     /* word 0 */
#define SOUND_RECORD_WORDS       7u
#define SOUND_RECORD_PROGRAM     6u     /* the word that says which program asks; 0: the sender */
#define SOUND_RECORD_DATA_BYTES  4080u  /* most recorded bytes in one reply: the reply stays within 4096 */

#define SOUND_RECORD_PROBE  0x70726F62u /* 'prob' */
#define SOUND_RECORD_OPEN   0x6F70656Eu /* 'open': get the memory; no parameter */
#define SOUND_RECORD_CLOSE  0x636C6F73u /* 'clos': stop and give it back; no parameter */
#define SOUND_RECORD_START  0x73747274u /* 'strt': SoundRecordStart */
#define SOUND_RECORD_STOP   0x73746F70u /* 'stop': no parameter */
#define SOUND_RECORD_READ   0x72656164u /* 'read': SoundRecordRead, never waits */
#define SOUND_RECORD_LEVELS 0x6C65766Cu /* 'levl': SoundRecordLevels, also while recording */
#define SOUND_RECORD_NOTIFY 0x6E746679u /* 'ntfy': SoundRecordNotify, queue 0 = nowhere */

/* Input sources. Which of them a machine has is UNKNOWN. */
enum { kSoundSourceNone = 0, kSoundSourceMicrophone = 1, kSoundSourceCD = 2, kSoundSourceLine = 3 };

typedef struct {
    uint32_t queue, p1, p2;                 /* the reader's cooperative interrupt queue and its two words */
    uint32_t seen;                          /* 1: the last message has arrived */
} SoundRecordNotify;

typedef struct {
    uint32_t source, gain_left, gain_right; /* gain: codec steps 0..15, 1.5 dB each */
    uint32_t thru;                          /* nonzero: the input is heard at the outputs; 'clos' ends it */
} SoundRecordLevels;

typedef struct {
    uint32_t rate;                          /* 16.16 frames a second */
    SoundRecordLevels levels;
} SoundRecordStart;

typedef struct {
    uint8_t *buffer;
    uint32_t capacity;                      /* bytes */
    uint32_t seen;                          /* 1: the last message has arrived */
    uint32_t got;                           /* out: bytes copied, whole frames */
    uint32_t dropped;                       /* out: bytes lost since the start because nobody read them */
    uint32_t stalls;                        /* out: times the DMA ran out of buffers (sound lost) */
} SoundRecordRead;

typedef struct {
    uint32_t got, dropped, stalls, zero;    /* the start of a 'read' reply */
} SoundRecordReply;

#endif
