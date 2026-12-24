/*
 * awacs_record_message.h - the sound input requests as the plug-in receives them (sound_input_driver.h):
 * who has the input, what each request needs and what goes back. Part of awacs_plugin.c, kept apart so the
 * host test can run it. The includer provides:
 *
 *   static int32_t rec_msg_request(uint32_t selector, void *parameter, uint32_t size);
 *       does 'open', 'clos', 'strt', 'stop', 'read' (SoundRecordRead) and 'levl'; 'prob' answers 0 when
 *       this machine has an input
 *   static int rec_msg_alive(uint32_t process);   whether that kernel process still exists
 *
 * ONE OWNER. The input belongs to the kernel process of the program that opened it. A request is that
 * program's when the sender in the message's control block, or the message's program word, is that process
 * (sound_input_driver.h; the word is the program's own say, which is enough to keep programs that behave from
 * mixing up recordings, and no more). Another process is refused while the owner lives; once the owner is
 * gone, the next 'open' takes the input over. A program that quits normally closes it through the library's
 * termination routine; this check is for one that crashed. Each launched program, 68K or PowerPC, is a kernel
 * process of its own (ProcessServer). The driver's task (awacs_record_task.h) also looks while the input is
 * owned: an owner that is gone has its input closed, so the DMA stops and its queue is forgotten.
 */
#ifndef COPLAND_AWACS_RECORD_MESSAGE_H
#define COPLAND_AWACS_RECORD_MESSAGE_H

#include <stdint.h>

#include "sound_input_driver.h"

/* siDeviceBusyErr, siInputDeviceErr, paramErr */
#define REC_MSG_BUSY   (-227)
#define REC_MSG_DEVICE (-230)
#define REC_MSG_PARAM  (-50)

static int32_t rec_msg_request(uint32_t selector, void *parameter, uint32_t size);
static int rec_msg_alive(uint32_t process);

/* The owner is gone: stop and close what it left. 1: it was. */
static inline int rec_message_reap(uint32_t *owner)
{
    if (*owner == 0 || rec_msg_alive(*owner)) {
        return 0;
    }
    (void)rec_msg_request(SOUND_RECORD_CLOSE, 0, 0);
    *owner = 0;
    return 1;
}

/* message: all SOUND_RECORD_WORDS words. reply, room: the family's reply buffer for this plug-in, at least
 * as long as the sender's (room is the sender's). *reply_size stays 0 unless there is something to send. */
static int32_t rec_message(uint32_t *owner, const uint32_t *message, uint32_t sender, uint32_t *reply,
                           uint32_t room, uint32_t *reply_size)
{
    uint32_t selector = message[1], program = message[SOUND_RECORD_PROGRAM], capacity, who;
    SoundRecordStart start;
    SoundRecordLevels levels;
    SoundRecordRead read;
    SoundRecordNotify notify;
    SoundRecordReply *head = (SoundRecordReply *)(void *)reply;
    int32_t err;

    *reply_size = 0;
    if (selector == SOUND_RECORD_PROBE) {
        return rec_msg_request(selector, 0, 0);
    }
    if (selector == SOUND_RECORD_OPEN) {
        who = program != 0 && rec_msg_alive(program) ? program : sender;
        if (*owner != 0) {
            if (*owner != who && *owner != sender && rec_msg_alive(*owner)) {
                return REC_MSG_BUSY;
            }
            (void)rec_msg_request(SOUND_RECORD_CLOSE, 0, 0); /* what was left behind */
            *owner = 0;
        }
        err = rec_msg_request(selector, 0, 0);
        if (err == 0) {
            *owner = who;
        }
        return err;
    }
    if (*owner == 0 || (*owner != sender && *owner != program)) {
        if (selector == SOUND_RECORD_CLOSE) {
            return *owner == 0 ? 0 : REC_MSG_BUSY;
        }
        return REC_MSG_DEVICE;
    }
    switch (selector) {
    case SOUND_RECORD_CLOSE:
        err = rec_msg_request(selector, 0, 0);
        *owner = 0;
        return err;
    case SOUND_RECORD_START:
        start.rate = message[2];
        start.levels.source = message[3];
        start.levels.gain_left = message[4] & 0xFFFFu;
        start.levels.gain_right = message[4] >> 16;
        start.levels.thru = message[5];
        return rec_msg_request(selector, &start, (uint32_t)sizeof start);
    case SOUND_RECORD_LEVELS:
        levels.source = message[2];
        levels.gain_left = message[3] & 0xFFFFu;
        levels.gain_right = message[3] >> 16;
        levels.thru = message[4];
        return rec_msg_request(selector, &levels, (uint32_t)sizeof levels);
    case SOUND_RECORD_NOTIFY:
        notify.queue = message[2];
        notify.p1 = message[3];
        notify.p2 = message[4];
        notify.seen = message[5];
        return rec_msg_request(selector, &notify, (uint32_t)sizeof notify);
    case SOUND_RECORD_READ:
        if (room < (uint32_t)sizeof *head) {
            return REC_MSG_PARAM;
        }
        capacity = room - (uint32_t)sizeof *head;
        if (capacity > message[2]) {
            capacity = message[2];
        }
        if (capacity > SOUND_RECORD_DATA_BYTES) {
            capacity = SOUND_RECORD_DATA_BYTES;
        }
        read.buffer = (uint8_t *)(void *)(head + 1);
        read.capacity = capacity & ~3u;
        read.seen = message[3];
        read.got = read.dropped = read.stalls = 0;
        err = rec_msg_request(selector, &read, (uint32_t)sizeof read);
        if (err == 0) {
            head->got = read.got;
            head->dropped = read.dropped;
            head->stalls = read.stalls;
            head->zero = 0;
            *reply_size = (uint32_t)sizeof *head + read.got;
        }
        return err;
    default:
        return rec_msg_request(selector, 0, 0);
    }
}

/* Is this SetInfo call one of the family's recording messages? selector is its second word, value points at
 * its third. */
static inline int rec_msg_is_request(uint32_t selector, const uint32_t *value)
{
    switch (selector) {
    case SOUND_RECORD_PROBE:
    case SOUND_RECORD_OPEN:
    case SOUND_RECORD_CLOSE:
    case SOUND_RECORD_START:
    case SOUND_RECORD_STOP:
    case SOUND_RECORD_READ:
    case SOUND_RECORD_LEVELS:
    case SOUND_RECORD_NOTIFY:
        return value[-2] == SOUND_RECORD_MESSAGE; /* the message's first word */
    default:
        return 0;
    }
}

/* message: the whole message, as the family delivers it. control: the family server's MessageControlBlock.
 * Word 2 of the block is the sender's kernel process and word 10 the room in its reply buffer. The server
 * replies with the pointer and size 104 and 108 bytes from the block's start (its stack frame: r1+164 and
 * r1+168, block at r1+60, both 0 before the call). This belongs to the one SoundFamily that
 * sound_family_output_info produces (pinned). */
static inline int32_t rec_msg_deliver(uint32_t *owner, const uint32_t *message, uint32_t *control, uint32_t *reply)
{
    uint32_t size = 0;
    int32_t err = rec_message(owner, message, control[2], reply, control[10], &size);

    if (size != 0 && size <= control[10]) {
        control[26] = (uint32_t)(uintptr_t)reply;
        control[27] = size;
    }
    return err;
}

#endif
