/*
 * worker.c -- the sample of a program whose long calculation runs in a second task, so that its window
 * stays usable.
 *
 * The program makes a kernel queue and starts a task with CreateTask, naming the queue as the place to
 * send the notification when the task ends. Its event loop looks at the queue without waiting, shows the
 * progress that the task leaves in a variable, and keeps answering clicks, drags and update events.
 *
 * The rule: the worker task calls nothing of the Toolbox or the File Manager. It shares only plain
 * variables with the program.
 *
 * Stopping: a task is stopped by asking it. The program sets g_stop, the worker looks at it before each
 * number it tests, and the program waits for the notification that the task has ended. TerminateTask is
 * only for a task that has not ended after a second (end_worker).
 *
 * Test: "SDK:Worker Log" holds a line about once a second while the task runs, with the number of passes
 * of the event loop and the progress (none if the task ends within a second), and ends with the count of
 * primes: "RESULT: YES" if it is right and the task's notification came.
 */
#include <Kernel.h>
#include <sdk/points.h>

#include "../common/sample_program.h"
#include "worker_wait.h"

enum {
    kLimit = 4000000, /* long enough to use, or close, the window while it counts */
    kPrimes = 283146, /* primes below kLimit */
    kNoWait = 0,    /* look and go on: an empty queue answers -2401 (worker_wait.h) */
    kEndWait = 1000 /* milliseconds to wait for a task that was told to end; then -2415 */
};

static const unsigned char kLog[] = "\x0F" ":SDK:Worker Log";
static volatile unsigned long g_reached; /* written by the worker */
static volatile unsigned long g_found;
static volatile Boolean g_stop; /* written by the program: the worker is to end early */

OSStatus CountPrimes(void *parameter); /* the worker task (exported: the kernel needs its TVect) */
/* A routine given to Apple's code must be a transition vector: this way elf2pef makes one. */
TaskProc volatile g_worker = CountPrimes;

void WorkerProgramMain(void); /* the program's main routine */

OSStatus CountPrimes(void *parameter)
{
    unsigned long n, d, found = 1; /* 2 */
    (void)parameter;
    for (n = 3; n < kLimit && !g_stop; n += 2) {
        for (d = 3; d * d <= n; d += 2)
            if (n % d == 0)
                break;
        if (d * d > n)
            found++;
        if ((n & 1023) == 1)
            g_reached = n;
    }
    g_found = found;
    g_reached = n < kLimit ? n : kLimit; /* below kLimit: asked to stop, n was not tested */
    return 0; /* the task ends and the kernel posts its notification */
}

/* "label number" as a Pascal string, drawn on its own cleared line. */
static void draw_line(WindowRef w, short v, const char *label, unsigned long number)
{
    static LogText l; /* no initializer: the compiler would call memset for one */
    Rect area;
    SetPort(w);
    l.len = 1; /* text[0] is the Pascal length byte */
    text_str(&l, label);
    text_str(&l, " ");
    text_dec(&l, (long)number);
    l.text[0] = (char)(l.len - 1);
    area.top = (short)(v - 14);
    area.left = 16;
    area.bottom = (short)(v + 4);
    area.right = 360;
    EraseRect(&area);
    MoveTo(20, v);
    DrawString((const unsigned char *)l.text);
}

/*
 * Ends the worker task while it may still be at work. It returns only when the task's notification has
 * come: the task runs this program's code on this program's variables, so the program must not end before
 * the task. The task is first asked to stop (g_stop); if it has not ended after kEndWait, it is also
 * terminated. Should the notification never come, the program stays open instead of leaving the task
 * behind.
 */
static void end_worker(KernelQueueID queue, TaskID task)
{
    static EventRecord event;
    static LogText line;
    void *p1, *p2, *p3;
    OSStatus status;
    Boolean reported = false;

    g_stop = true;
    for (;;) {
        status = WaitOnKernelQueue(queue, &p1, &p2, &p3, kEndWait);
        if (worker_wait(status) == kWorkerEnded)
            break;
        if (!reported) {
            reported = true;
            text_str(&line, "still waiting for the worker: WaitOnKernelQueue ");
            text_dec(&line, status);
            text_str(&line, ", TerminateTask ");
            text_dec(&line, TerminateTask(task, kTaskOnly, 0, 0));
            log_line(kLog, &line);
        }
        /* let other programs run: a failing wait returns at once */
        (void)WaitNextEvent(0, &event, 60, 0);
    }
    text_str(&line, "worker asked to stop and ended, reached ");
    text_dec(&line, (long)g_reached);
    log_line(kLog, &line);
}

void WorkerProgramMain(void)
{
    static EventRecord event;
    static LogText line;
    static KernelNotification note;
    KernelQueueID queue = 0;
    TaskID task = 0;
    OSStatus err, queued = 0;
    void *p1 = 0, *p2 = 0, *p3 = 0;
    unsigned long passes = 0, events = 0, clicks = 0, next_line, quit_at = 0;
    Boolean running = false, quit = false;
    Boolean alive = false; /* the task exists and its end has not been seen */
    Rect drag;
    WindowRef w = open_window((const unsigned char *)"\x11" "SDK Sample Worker", 80, 60, 130, 380);

    if (!w)
        return;
    drag.top = 24;
    drag.left = 4;
    drag.bottom = 1200;
    drag.right = 1900;
    err = CreateKernelQueue(0, &queue);
    text_str(&line, "CreateKernelQueue ");
    text_dec(&line, err);
    log_line(kLog, &line);
    if (err == 0) {
        note.kernelQueue = queue;
        note.queueP1 = (void *)'Wrkr';
        err = CreateTask('Wrkr', CurrentKernelProcessID(), g_worker, 0, 0, 0, &note, 0, &task);
        text_str(&line, "CreateTask ");
        text_dec(&line, err);
        log_line(kLog, &line);
        running = alive = err == 0;
    }
    next_line = TickCount() + 60;
    while (!quit) {
        passes++;
        if (WaitNextEvent(everyEvent, &event, 6, 0)) {
            events++;
            if (event.what == updateEvt) {
                BeginUpdate(w);
                draw_line(w, 40, running ? "Counting primes, reached" : "Primes found:",
                          running ? g_reached : g_found);
                draw_line(w, 70, "Clicks in the window:", clicks);
                EndUpdate(w);
            } else if (event.what == mouseDown) {
                WindowRef hit = 0;
                short part = SDK_FindWindow(SDK_POINT(event.where), &hit);
                if (hit == w && part == inContent) {
                    clicks++;
                    draw_line(w, 70, "Clicks in the window:", clicks);
                    text_str(&line, running ? "click while the worker runs, " : "click, ");
                    text_dec(&line, (long)clicks);
                    log_line(kLog, &line);
                } else if (hit == w && part == inDrag) {
                    SDK_DragWindow(w, SDK_POINT(event.where), &drag);
                } else if (hit == w && part == inGoAway && SDK_TrackGoAway(w, SDK_POINT(event.where))) {
                    quit = true;
                }
            }
        }
        if (running) {
            queued = WaitOnKernelQueue(queue, &p1, &p2, &p3, kNoWait);
            if (worker_wait(queued) == kWorkerEnded) {
                running = false;
                alive = false; /* the notification says it has ended */
                draw_line(w, 40, "Primes found:", g_found);
                text_str(&line, "worker ended: notification ");
                text_dec(&line, (long)p1);
                text_str(&line, " ");
                text_dec(&line, (long)p2);
                text_str(&line, " ");
                text_dec(&line, (long)p3);
                log_line(kLog, &line);
                text_str(&line, "primes ");
                text_dec(&line, (long)g_found);
                text_str(&line, ", passes of the event loop while it ran ");
                text_dec(&line, (long)passes);
                log_line(kLog, &line);
                text_str(&line, g_found == kPrimes ? "RESULT: YES" : "RESULT: NO");
                log_line(kLog, &line);
                quit_at = TickCount() + 300UL * 60UL;
            } else if (worker_wait(queued) == kWorkerFailed) {
                text_str(&line, "RESULT: NO, WaitOnKernelQueue ");
                text_dec(&line, queued);
                log_line(kLog, &line);
                running = false;
                quit_at = TickCount() + 300UL * 60UL;
            }
        }
        if (running && (long)(TickCount() - next_line) >= 0) {
            next_line = TickCount() + 60;
            draw_line(w, 40, "Counting primes, reached", g_reached);
            text_str(&line, "running: passes ");
            text_dec(&line, (long)passes);
            text_str(&line, ", events ");
            text_dec(&line, (long)events);
            text_str(&line, ", reached ");
            text_dec(&line, (long)g_reached);
            log_line(kLog, &line);
        }
        if (quit_at && (long)(TickCount() - quit_at) >= 0)
            quit = true;
    }
    /* "alive", not "running": after a failed wait in the loop the task may still be at work. */
    if (alive) {
        text_str(&line, "quit while the worker runs, reached ");
        text_dec(&line, (long)g_reached);
        log_line(kLog, &line);
        end_worker(queue, task);
    }
    if (queue)
        (void)DeleteKernelQueue(queue);
    text_str(&line, "program ends");
    log_line(kLog, &line);
    DisposeWindow(w);
}
