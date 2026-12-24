/*
 * worker_wait.h -- what the status of a wait on the kernel queue tells the worker sample. Plain C with no
 * Apple header, so that the project's host test can check it.
 *
 * "Nothing there" has two numbers (Errors.h):
 *   -2401 kernelIncompleteErr  a wait that does not block (time limit 0) found the queue empty (seen on a
 *                              machine with WaitOnKernelQueue)
 *   -2415 kernelTimeoutErr     a wait with a time limit ran out of time
 * A poll that accepts only the time-out takes the first empty queue for a failure.
 */
#ifndef WORKER_WAIT_H
#define WORKER_WAIT_H

enum {
    kWaitNoError = 0,
    kWaitErrIncomplete = -2401,
    kWaitErrTimeout = -2415
};

typedef enum {
    kWorkerEnded,   /* a notification came: the task has ended */
    kWorkerNotYet,  /* nothing in the queue */
    kWorkerFailed   /* the wait itself failed */
} WorkerWait;

static inline WorkerWait worker_wait(long status)
{
    if (status == kWaitNoError)
        return kWorkerEnded;
    if (status == kWaitErrIncomplete || status == kWaitErrTimeout)
        return kWorkerNotYet;
    return kWorkerFailed;
}

#endif /* WORKER_WAIT_H */
