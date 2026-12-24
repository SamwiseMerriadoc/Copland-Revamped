/*
 * awacs_record_task.h - the recording task of both sound input drivers (awacs_plugin.c, awacs_pdm_input.c).
 * Machine only; the logic is rec_isr and rec_deliver (awacs_record.h) and rec_message_reap
 * (awacs_record_message.h).
 *
 * The kernel refuses DeliverKernelNotification at hardware interrupt level (kernelExecutionLevelErr, -2411,
 * seen on the emulated 7500 and G3). So the interrupt does what D11E4's SoundFamily does there, SetEvents,
 * and a task of the driver posts to the reader's queue. The same task looks every REC_TASK_LOOK_MS whether
 * the owner still lives, and closes the input if not.
 *
 * THE TASK is made at the first 'open', in the sound family's kernel process, and ends only with that
 * process: nothing deletes it, so there is nothing to race with at sleep or 'clos'. It and the family's task
 * take the same lock (an event group used as a binary semaphore) around the recording requests, so the ring
 * and the buffers are not freed under either of them.
 */
#ifndef COPLAND_AWACS_RECORD_TASK_H
#define COPLAND_AWACS_RECORD_TASK_H

#include "awacs_record.h"
#include "awacs_record_message.h"

extern int32_t CreateEventGroup(uint32_t *group);
extern int32_t DeleteEventGroup(uint32_t group);
extern int32_t SetEvents(uint32_t group, uint32_t mask);
extern int32_t WaitForEvents(uint32_t group, int32_t timeout, uint32_t mask, uint32_t operation, uint32_t *value);
/* the ninth argument is passed on the stack (manifest import_stack_words) */
extern int32_t CreateTask(uint32_t name, uint32_t process, const void *entry, void *parameter, void *stack,
                          uint32_t stack_size, const void *notification, uint32_t options, uint32_t *task);
extern uint32_t CurrentKernelProcessID(void);
extern int32_t DeliverKernelNotification(const uint32_t *notification, int32_t status);

#define REC_TASK_WAKE       1u
#define REC_TASK_FOREVER    0x7FFFFFFF  /* durationForever */
#define REC_TASK_LOOK_MS    250
#define REC_TASK_TIMEOUT    (-2415)     /* kernelTimeoutErr */
#define REC_TASK_ANY_CLEAR  3u          /* kEventFlagAnyClear: looks and clears in one step */
#define REC_TASK_STACK      0x2000u
/* orphan, resident stack, driver priority (as the disk rest plug-in's task) */
#define REC_TASK_OPTIONS    0x0040600Au

static uint32_t s_wake_group, s_lock_group;
static int s_wake_ready, s_lock_ready;
static AwacsRecorder *s_wake_recorder;
static uint32_t *s_wake_owner;

/* A KernelNotification with only its queue part: eventGroup, eventMask, swi, queue, p1, p2. */
static int rec_hw_notify(uint32_t queue, uint32_t p1, uint32_t p2)
{
    volatile uint32_t notification[6];

    notification[0] = 0;
    notification[1] = 0;
    notification[2] = 0;
    notification[3] = queue;
    notification[4] = p1;
    notification[5] = p2;
    return DeliverKernelNotification((const uint32_t *)notification, 0) == 0;
}

/* Hardware interrupt level. */
static int rec_hw_signal(void)
{
    return s_wake_ready && SetEvents(s_wake_group, REC_TASK_WAKE) == 0;
}

/* The family's task makes the lock at the first request, before there is a second task. */
static void rec_lock(void)
{
    uint32_t value = 0;

    if (!s_lock_ready && CreateEventGroup(&s_lock_group) == 0) {
        s_lock_ready = SetEvents(s_lock_group, REC_TASK_WAKE) == 0;
    }
    if (s_lock_ready) {
        (void)WaitForEvents(s_lock_group, REC_TASK_FOREVER, REC_TASK_WAKE, REC_TASK_ANY_CLEAR, &value);
    }
}

static void rec_unlock(void)
{
    if (s_lock_ready) {
        (void)SetEvents(s_lock_group, REC_TASK_WAKE);
    }
}

static int32_t rec_task(void *parameter)
{
    uint32_t value = 0;
    int32_t err;

    (void)parameter;
    do {
        err = WaitForEvents(s_wake_group, *(volatile uint32_t *)s_wake_owner != 0 ? REC_TASK_LOOK_MS
                            : REC_TASK_FOREVER, REC_TASK_WAKE, REC_TASK_ANY_CLEAR, &value);
        if (err != 0 && err != REC_TASK_TIMEOUT) {
            break;
        }
        rec_lock();
        if (!rec_message_reap(s_wake_owner)) {
            if (err == REC_TASK_TIMEOUT) {
                rec_watch(s_wake_recorder);
            }
            rec_deliver(s_wake_recorder);
        }
        rec_unlock();
    } while (s_wake_ready);
    return err;
}

/* in data, so that the pointer is a transition vector */
static void *volatile s_rec_task = (void *)rec_task;

/* Task level, the family's task only. 1: the task is there. */
static int rec_task_start(AwacsRecorder *r, uint32_t *owner)
{
    uint32_t task = 0;

    if (s_wake_ready) {
        return 1;
    }
    if (!s_lock_ready) {
        return 0;
    }
    s_wake_recorder = r;
    s_wake_owner = owner;
    if (CreateEventGroup(&s_wake_group) != 0) {
        return 0;
    }
    s_wake_ready = 1;
    if (CreateTask(0x73696E6Eu /* 'sinn' */, CurrentKernelProcessID(), s_rec_task, 0, 0, REC_TASK_STACK, 0,
                   REC_TASK_OPTIONS, &task) != 0) {
        s_wake_ready = 0;
        (void)DeleteEventGroup(s_wake_group);
        return 0;
    }
    return 1;
}

/* A recording request from the family's task (rec_msg_deliver), in the lock. */
static int32_t rec_task_deliver(AwacsRecorder *r, uint32_t *owner, const uint32_t *message, uint32_t *control,
                                uint32_t *reply)
{
    int32_t err;

    rec_lock();
    err = rec_msg_deliver(owner, message, control, reply);
    if (message[1] == SOUND_RECORD_OPEN && err == 0 && rec_task_start(r, owner)) {
        (void)SetEvents(s_wake_group, REC_TASK_WAKE); /* there is an owner to look after now */
    }
    rec_unlock();
    return err;
}

#endif
