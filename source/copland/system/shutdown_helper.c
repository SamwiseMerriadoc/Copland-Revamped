/* ---------------------------------------------------------------------------------------------------
 * "Shut Down Helper" / "Restart Helper" (F-58): before the Mac is switched off or restarted, every open
 * program is asked to quit, so that it can ask about unsaved work.
 *
 * D11E4's Finder switches off without asking anyone. The patched Finder starts this program instead; one
 * program, installed twice in "Mac OS Folder", and the file's name says what was chosen. Any other name:
 * nothing is done.
 *
 * One program at a time, the front one first: bring it to the front, send 'aevt' 'quit' without asking
 * for a reply (a reply says nothing about what the user chooses), and watch the list of processes. A
 * program has agreed only when its process is gone. When all are gone, the session's state is written as
 * ended (shutdown_state.h) and the Finder gets an 'aevt' 'ansr'
 * and switches off by the path it already has. When the user turns to something else, this program ends
 * and nothing happens. A program that takes high-level events and has been in front is waited for without a time
 * limit while its question stands. It never switches the Mac off itself. Background-only programs and the Finder are
 * not asked; the one exception is the network holder (quit_holder, round 30), which is asked last, after every program
 * has agreed. Choosing again starts another helper (LaunchApplication does not look for a running copy):
 * the newest one goes on, the older ones end.
 *
 * Never "all gone" on an error. A process is gone only when a complete list does not have it: a list that
 * ends with -600 from GetNextProcess, with the information of every entry read, and with this program and
 * the Finder in it. Anything else is tried again for a second; then the Finder is told of an error. The
 * error codes of GetProcessInformation are not used for this: D11E4's gives -50 for a process that has
 * ended. GetNextProcess gives -50 when the process it is asked to go on from has ended meanwhile. While a
 * program is being started, its entry has no low serial word yet and the list cannot be walked past it.
 *
 * The answer to the Finder, as its 'ansr' case reads it: the attribute 'rtid' = 'shut' or 'rest' (four
 * bytes; AECreateAppleEvent's return ID has only two, so it is set afterwards), and the parameters 'errn'
 * and 'psn ' (the program its alert names). The Finder needs both parameters in every answer.
 *
 * The Finder shows its message only if the event has the attribute 'inte' = 'alwi' (type 'enum'): it asks
 * TThread::CanInteractWithUser, which reads it. D11E4's AESend ignores the interaction bits of the send mode,
 * so make_event puts the attribute in (as F-24f does for 'obit'). 'quit' gets it too: a program built on
 * Apple's Copland framework reads it before it asks the user. A message from a program in the background is
 * not seen, so the Finder is brought to the front before an answer with an error.
 *
 * Cancel ends it: the Mac stays on and no message appears (System 7.5.5 shuts down when that last program is
 * quit later; this is meant to differ). A Cancel is not reported to anyone, so two things are watched:
 *  - a "ping", an event of our own with a queued reply, one at a time. A program reads it only in its main event
 *    loop: ModalDialog asks for no high-level events. A reply while the program shows no dialog window, and the
 *    program still there a second later: it did not quit, the matter is over. A reply while a dialog is up says
 *    nothing, and the next ping goes out.
 *  - its dialog windows: visible windows of kind 2 that were not there when it was asked, from the Window
 *    Manager's list of all programs' windows. A dialog was there, none for 10 s, and no window that was not there
 *    before (a program saving with a progress window): over as well.
 * Both times count only while the helper itself gets time: a program that saves without letting anything else
 * run does not use them up.
 * When one of these calls fails, neither is used and the program is waited for.
 *
 * tests/unit/test_shutdown_helper_host.c builds this file with fake calls.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

typedef int16_t OSErr;
typedef uint8_t Boolean;

typedef struct {
    uint32_t hi, lo;
} ProcessSerialNumber;

typedef struct __attribute__((packed, aligned(2))) {
    uint16_t what;
    uint32_t message, when, where;
    uint16_t modifiers;
} EventRecord;

/* ProcessInfoRec, 60 bytes. */
typedef struct {
    uint32_t length;
    uint8_t *name;
    ProcessSerialNumber number;
    uint32_t type, signature, mode;
    uint32_t rest[8];
} ProcessInfoRec;

#define FOUR(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

/* FSSpec, 70 bytes: only the volume is looked at here (shutdown_state.h; the name for
 * appearance_theme_files.h, whose reader of the chosen theme is not used). */
typedef struct {
    int16_t vRefNum;
    uint16_t parID[2];
    uint8_t name[64];
} FSSpec;
typedef char **Handle;

enum { noErr = 0, fnfErr = -43, dupFNErr = -48 };
enum { fsRdPerm = 1, fsRdWrPerm = 3 };
enum { kOnSystemDisk = -32768 };
#define PK_FN static inline
#define SM_FN static inline
#define FOURCC(a, b, c, d) FOUR(a, b, c, d)
#include "shutdown_state.h"
#include "appearance_theme_files.h"


#define FP_SIGNATURE(info) ((info).signature)
extern OSErr GetNextProcess(ProcessSerialNumber *psn);
extern OSErr GetProcessInformation(const ProcessSerialNumber *psn, ProcessInfoRec *info);
extern uint8_t WaitNextEvent(uint16_t mask, EventRecord *event, uint32_t sleep, void *mouseRgn);
extern uint32_t TickCount(void);
#include "finder_ping.h"

enum {
    kModeHighLevelEventAware = 0x40,
    kModeOnlyBackground = 0x400,
    kDialogKind = 2,
    kPowerPCISA = 1,
    kAfterReplyTicks = 60,             /* a program that replies on its way out is gone by then */
    kSilentAfterDialogTicks = 10 * 60, /* the dialog gone, no reply, no sign of saving */
    kMostTicksPerLook = 20,            /* what one look adds to the two times at most */
    kMaxWindows = 16,
    /* kAENoReply | kAEAlwaysInteract. D11E4 ignores the interaction bits: the attribute 'inte' counts. */
    kNoReplyAlwaysInteract = 0x31,
    kThemePingTicks = 2 * 60, /* for the Finder's answer before a theme is confirmed (TM-2) */
    kFrontWaitTicks = 5 * 60,  /* for a program to come to the front before it is asked */
    kOtherFrontTicks = 3 * 60, /* another program in front this long: the user's choice. A program that is slow
                                  to quit may lose the front well before it is gone */
    kGiveUpTicks = 120 * 60,      /* never came to the front: the user has not seen a question */
    kGiveUpUnawareTicks = 5 * 60, /* no high-level events: nothing in D11E4 turns 'quit' into anything for it */
    kBadListTicks = 60,           /* how long a list with an error is tried again */
    kBusyListTicks = 30 * 60,     /* how long a program may take to start */
    kHolderWaitTicks = 5 * 60,    /* the network holder is waited for this long: a switch-off, not a server wait */
    kErrEndOfList = -600,         /* procNotFound */
    kErrTimeout = -1712,
    kErrUserCanceled = -128,      /* the Finder shows no message for it */
    kMaxProcesses = 128
};

extern OSErr GetCurrentProcess(ProcessSerialNumber *psn);
extern OSErr GetFrontProcess(ProcessSerialNumber *psn);
extern OSErr SetFrontProcess(const ProcessSerialNumber *psn);
extern OSErr AEPutAttributePtr(AEDesc *event, uint32_t keyword, uint32_t type, const void *data, int32_t size);
extern OSErr AEPutParamPtr(AEDesc *event, uint32_t keyword, uint32_t type, const void *data, int32_t size);
extern void *NewRoutineDescriptor(ReplyProc proc, uint32_t procInfo, int8_t isa);
/* From "Windows". EachWindow with -1 walks the windows of every program (read at code+0x2EDC). */
typedef int16_t (*WindowProc)(void *window, void *layer, void *refcon);
extern int16_t EachWindow(void *first, void *stop, void *layer, WindowProc proc, void *refcon);
extern OSErr GetWindowProcess(void *window, ProcessSerialNumber *psn);
extern int16_t GetWindowKind(void *window);
extern uint8_t IsWindowVisible(void *window);

/* ====================================================================== the rule for giving up */
enum { kGoOn = 0, kStopQuietly = 1, kStopNamed = 2, kNextProgram = 3 };

typedef struct {
    uint32_t now;               /* TickCount() */
    uint32_t waited;            /* ticks since the program was asked */
    int alive;
    int target_in_front;
    uint32_t other_front_ticks; /* how long another program has been in front, after the asked one was */
    int new_program;            /* the user started something since the request */
    int takes_events;           /* the asked program takes high-level events */
    int was_front;              /* it has been in front, when asked or later */
    int windows_known;          /* its windows could be read, and it can be pinged */
    int dialog;                 /* it shows a dialog window that was not there when it was asked */
    int more_windows;           /* it shows more windows than when it was asked */
    int replied;                /* the ping last sent has been answered */
} StopInputs;

typedef struct {
    uint32_t looked_at, reply_ticks, quiet_ticks;
    int replied, quiet, dialog_seen;
} StopState; /* all zero when the program is asked */

/* Wait, go on with the next program, give up without a word, or give up and name the program? Neither way of
 * giving up leads to switching off. */
int shutdown_decide(StopState *st, const StopInputs *in)
{
    uint32_t step = in->now - st->looked_at;
    st->looked_at = in->now;
    if (step > kMostTicksPerLook)
        step = kMostTicksPerLook;
    if (!in->alive)
        return kNextProgram;
    if (in->new_program || (!in->target_in_front && in->other_front_ticks >= kOtherFrontTicks))
        return kStopQuietly;
    if (!in->takes_events || !in->was_front) {
        if (in->waited >= (in->takes_events ? (uint32_t)kGiveUpTicks : (uint32_t)kGiveUpUnawareTicks))
            return kStopNamed;
        return kGoOn;
    }
    /* no time limit; only a Cancel ends the wait */
    if (!in->windows_known || in->dialog) {
        st->replied = st->quiet = 0;
        if (in->windows_known)
            st->dialog_seen = 1;
        return kGoOn;
    }
    if (in->replied) {
        st->reply_ticks = st->replied ? st->reply_ticks + step : 0;
        st->replied = 1;
        if (st->reply_ticks >= kAfterReplyTicks)
            return kStopQuietly;
    } else {
        st->replied = 0;
    }
    if (st->dialog_seen && !in->more_windows) {
        st->quiet_ticks = st->quiet ? st->quiet_ticks + step : 0;
        st->quiet = 1;
        if (st->quiet_ticks >= kSilentAfterDialogTicks)
            return kStopQuietly;
    } else {
        st->quiet = 0;
    }
    return kGoOn;
}

/* ====================================================================== processes */
static void copy_psn(ProcessSerialNumber *to, const ProcessSerialNumber *from)
{
    to->hi = from->hi;
    to->lo = from->lo;
}

static int same_psn(const ProcessSerialNumber *a, const ProcessSerialNumber *b)
{
    return a->hi == b->hi && a->lo == b->lo;
}

/* 0: the process could not be read (its end included). name, if given, has room for 32 bytes. */
static int look(const ProcessSerialNumber *psn, ProcessInfoRec *info, uint8_t *name)
{
    info->length = 60;
    info->name = name;
    info->number.hi = info->number.lo = 0;
    info->type = info->signature = info->mode = 0;
    for (int i = 0; i < 8; i++)
        info->rest[i] = 0; /* no FSSpec wanted */
    return GetProcessInformation(psn, info) == 0;
}

typedef struct {
    ProcessSerialNumber psn;
    uint32_t signature, mode;
} Entry;

/* One walk through the processes, in the order they were started (the server appends new ones). */
typedef struct {
    int count;
    int self, finder; /* index, or -1 */
    Entry e[kMaxProcesses];
} List;

typedef struct {
    ProcessSerialNumber self, finder;
    uint32_t creator;
    int have_finder;
    void *handler; /* for the ping's reply; 0: none */
} Helper;

enum { kListOk, kListBusy, kListBad };

static int walk(Helper *h, List *list)
{
    ProcessSerialNumber psn = {0, 0};
    ProcessInfoRec info;
    list->count = 0;
    list->self = list->finder = -1;
    for (;;) {
        OSErr err = GetNextProcess(&psn);
        Entry *e;
        if (err == kErrEndOfList)
            break;
        if (err)
            return kListBad;
        if (psn.lo == 0)
            return kListBusy; /* still being started: going on from here would begin at the head again */
        if (list->count == kMaxProcesses || !look(&psn, &info, 0))
            return kListBad;
        e = &list->e[list->count];
        copy_psn(&e->psn, &psn);
        e->signature = info.signature;
        e->mode = info.mode;
        if (same_psn(&psn, &h->self))
            list->self = list->count;
        if (info.signature == FOUR('M', 'A', 'C', 'S')) {
            list->finder = list->count;
            copy_psn(&h->finder, &psn); /* kept even if this walk fails: the Finder is told of errors */
            h->have_finder = 1;
        }
        list->count++;
    }
    return list->self >= 0 && list->finder >= 0 ? kListOk : kListBad;
}

/* A list that can be believed, or 0. */
static int get_list(Helper *h, List *list)
{
    uint32_t start = TickCount();
    for (;;) {
        int result = walk(h, list);
        if (result == kListOk)
            return 1;
        if (TickCount() - start >= (result == kListBusy ? (uint32_t)kBusyListTicks : (uint32_t)kBadListTicks))
            return 0;
        give_time();
    }
}

static int find(const List *list, const ProcessSerialNumber *psn)
{
    for (int i = 0; i < list->count; i++)
        if (same_psn(&list->e[i].psn, psn))
            return i;
    return -1;
}

/* Another helper started after this one: it goes on, this one ends. */
static int newer_helper(const Helper *h, const List *list)
{
    for (int i = list->self + 1; i < list->count; i++)
        if (list->e[i].signature == h->creator)
            return 1;
    return 0;
}

static int is_asked(const Helper *h, const Entry *e)
{
    return !(e->mode & kModeOnlyBackground) && e->signature != FOUR('M', 'A', 'C', 'S') &&
           e->signature != h->creator && !same_psn(&e->psn, &h->self);
}

/* The front program if it is one to ask, else the first of the list: after the front one has quit the next
 * comes forward, so they are asked front to back. Returns the entry, or -1: nothing to ask. */
static int choose(const Helper *h, const List *list)
{
    ProcessSerialNumber front = {0, 0};
    if (GetFrontProcess(&front) == 0) {
        int i = find(list, &front);
        if (i >= 0 && is_asked(h, &list->e[i]))
            return i;
    }
    for (int i = 0; i < list->count; i++)
        if (is_asked(h, &list->e[i]))
            return i;
    return -1;
}

static int started_since(const Helper *h, const List *before, const List *now)
{
    for (int i = 0; i < now->count; i++)
        if (is_asked(h, &now->e[i]) && find(before, &now->e[i].psn) < 0)
            return 1;
    return 0;
}

static int in_front(const ProcessSerialNumber *psn)
{
    ProcessSerialNumber front = {0, 0};
    return GetFrontProcess(&front) == 0 && same_psn(&front, psn);
}

/* ====================================================================== windows */
typedef struct {
    ProcessSerialNumber psn;
    int visible, dialogs, unknown;
    void *dialog[kMaxWindows]; /* its visible dialog windows */
} Windows;

static int16_t each_window(void *window, void *layer, void *refcon)
{
    Windows *w = refcon;
    ProcessSerialNumber owner = {0, 0};
    (void)layer;
    /* A null window, or one whose program cannot be read (GetWindowProcess can return -50), is skipped: to our
     * knowledge it cannot be the asked program's. Skipping is safe: the rule ends the wait only on a reply, which
     * comes from the program's main event loop alone, or after a dialog that was seen here has gone. */
    if (!window || GetWindowProcess(window, &owner))
        return 0;
    if (!same_psn(&owner, &w->psn) || !IsWindowVisible(window))
        return 0;
    w->visible++;
    if (GetWindowKind(window) == kDialogKind) {
        if (w->dialogs < kMaxWindows)
            w->dialog[w->dialogs++] = window;
        else
            w->unknown = 1;
    }
    return 0;
}

/* elf2pef gives a function's address through a data word only (a TVector). */
static const WindowProc volatile window_proc = each_window;

static void look_at_windows(const ProcessSerialNumber *psn, Windows *w)
{
    copy_psn(&w->psn, psn);
    w->visible = w->dialogs = w->unknown = 0;
    if (EachWindow((void *)-1, 0, 0, window_proc, w))
        w->unknown = 1;
}

/* A dialog window that was not there before. */
static int new_dialog(const Windows *before, const Windows *now)
{
    for (int i = 0; i < now->dialogs; i++) {
        int k = 0;
        while (k < before->dialogs && before->dialog[k] != now->dialog[i])
            k++;
        if (k == before->dialogs)
            return 1;
    }
    return 0;
}

/* ====================================================================== debugger lines (TEST BUILDS ONLY)
 * OTMOD_DEBUG_LINES: the helper prints what it sees to the debugger (process list, the holder found or not, the result of the quit event, how long it waited).
 * The shipped build has no such lines and no dprintf import (config/pef/shutdown_helper.json). No line contains a '%'. */
#ifdef OTMOD_DEBUG_LINES
extern void dprintf(uint32_t unused, const char *format, ...); /* Debugger */
static char dbg_buf[120];
static int dbg_len;
static void dbg_s(const char *t)
{
    while (*t && dbg_len < (int)sizeof dbg_buf - 1)
        dbg_buf[dbg_len++] = *t++;
    dbg_buf[dbg_len] = 0;
}
static void dbg_n(uint32_t v, int hex)
{
    char d[12];
    int n = 0;
    do {
        uint32_t k = hex ? (v & 15u) : (v % 10u);
        d[n++] = (char)(k < 10u ? '0' + k : 'a' + (k - 10u));
        v = hex ? (v >> 4) : (v / 10u);
    } while (v && n < 11);
    while (n && dbg_len < (int)sizeof dbg_buf - 1)
        dbg_buf[dbg_len++] = d[--n];
    dbg_buf[dbg_len] = 0;
}
static void dbg_begin(const char *t)
{
    dbg_len = 0;
    dbg_s("SHD: ");
    dbg_s(t);
}
static void dbg_end(void) { dbg_buf[dbg_len] = 0; dprintf(0, dbg_buf); }
#define DBG_LINE(t) do { dbg_begin(t); dbg_end(); } while (0)
#define DBG_NUM(t, v) do { dbg_begin(t); dbg_n((uint32_t)(v), 0); dbg_end(); } while (0)
#define DBG_HEX(t, v) do { dbg_begin(t); dbg_s("0x"); dbg_n((uint32_t)(v), 1); dbg_end(); } while (0)
#else
#define DBG_LINE(t) ((void)0)
#define DBG_NUM(t, v) ((void)0)
#define DBG_HEX(t, v) ((void)0)
#endif

/* ====================================================================== Apple events */
/* 'aevt' with 'inte' = 'alwi' */
static OSErr make_event(uint32_t eventID, const ProcessSerialNumber *to, AEDesc *event)
{
    uint32_t level = FOUR('a', 'l', 'w', 'i');
    OSErr err = create_event(FOUR('a', 'e', 'v', 't'), eventID, to, -1, event);
    if (err)
        return err;
    err = AEPutAttributePtr(event, FOUR('i', 'n', 't', 'e'), FOUR('e', 'n', 'u', 'm'), &level, 4);
    if (err)
        (void)AEDisposeDesc(event);
    return err;
}

static OSErr send_and_dispose(AEDesc *event)
{
    AEDesc reply = {0, 0};
    OSErr err = AESend(event, &reply, kNoReplyAlwaysInteract, 0, -1, 0, 0);
    (void)AEDisposeDesc(event);
    return err;
}

static void answer_finder(const Helper *h, uint32_t command, int32_t error, const ProcessSerialNumber *about)
{
    AEDesc event;
    if (!h->have_finder || make_event(FOUR('a', 'n', 's', 'r'), &h->finder, &event))
        return;
    if (AEPutAttributePtr(&event, FOUR('r', 't', 'i', 'd'), FOUR('l', 'o', 'n', 'g'), &command, 4) ||
        AEPutParamPtr(&event, FOUR('e', 'r', 'r', 'n'), FOUR('l', 'o', 'n', 'g'), &error, 4) ||
        AEPutParamPtr(&event, FOUR('p', 's', 'n', ' '), FOUR('p', 's', 'n', ' '), about, (int32_t)sizeof *about)) {
        (void)AEDisposeDesc(&event);
        return;
    }
    if (error != 0 && error != kErrUserCanceled)
        (void)SetFrontProcess(&h->finder); /* so that its message is seen */
    {
        OSErr sent = send_and_dispose(&event);
        DBG_NUM("answer to the Finder sent, AESend error ", (uint32_t)sent);
        (void)sent;
    }
}

/* ====================================================================== asking */
enum { kNewer = 4, kNoList = 5 }; /* besides kStopQuietly, kStopNamed and kNextProgram */

/* The lists are too large for the stack of a small program. */
static List list_now, list_before;
static Windows windows_before, windows_now;

/* 0: go on with the target; else what to report. */
static int check(Helper *h, const ProcessSerialNumber *target)
{
    if (!get_list(h, &list_now))
        return kNoList;
    if (newer_helper(h, &list_now))
        return kNewer;
    return find(&list_now, target) < 0 ? kNextProgram : 0;
}

static int ask(Helper *h, const ProcessSerialNumber *target, int takes_events, int32_t *error)
{
    AEDesc event;
    StopState state = {0, 0, 0, 0, 0, 0};
    uint32_t start, other_since = 0;
    int result, was_front, can_ping, other = 0;
    OSErr err;

    (void)SetFrontProcess(target); /* a question in a background program is not seen */
    for (start = TickCount();;) {
        result = check(h, target);
        if (result)
            return result;
        was_front = in_front(target);
        if (was_front || TickCount() - start >= kFrontWaitTicks)
            break;
        give_time();
    }
    if (!get_list(h, &list_before))
        return kNoList;
    look_at_windows(target, &windows_before);
    can_ping = h->handler && takes_events && !windows_before.unknown;
    err = make_event(FOUR('q', 'u', 'i', 't'), target, &event);
    if (!err)
        err = send_and_dispose(&event);
    if (err) {
        result = check(h, target);
        *error = err;
        return result ? result : kStopNamed;
    }
    if (can_ping)
        can_ping = !send_ping(target); /* behind 'quit' in the program's queue */
    for (start = TickCount();;) {
        StopInputs in;
        ProcessSerialNumber front = {0, 0};
        int decision;
        give_time();
        result = check(h, target);
        if (result)
            return result;
        look_at_windows(target, &windows_now);
        in.windows_known = can_ping && !windows_now.unknown;
        in.dialog = new_dialog(&windows_before, &windows_now);
        in.more_windows = windows_now.visible > windows_before.visible;
        in.replied = ping_answered;
        in.alive = 1;
        in.target_in_front = in_front(target);
        was_front |= in.target_in_front;
        if (was_front && !in.target_in_front && GetFrontProcess(&front) == 0) {
            if (!other)
                other_since = TickCount();
            other = 1;
        } else {
            other = 0;
        }
        in.other_front_ticks = other ? TickCount() - other_since : 0;
        in.now = TickCount();
        in.waited = in.now - start;
        in.new_program = started_since(h, &list_before, &list_now);
        in.takes_events = takes_events;
        in.was_front = was_front;
        decision = shutdown_decide(&state, &in);
        if (decision == kGoOn && can_ping && ping_answered && in.dialog)
            can_ping = !send_ping(target); /* that reply said nothing: it came while a dialog was up */
        if (decision != kGoOn) {
            result = check(h, target); /* gone wins */
            *error = kErrTimeout;
            return result ? result : decision;
        }
    }
}

/* A theme on trial is confirmed (TM-2) only if the Finder answers a ping and is still the same program when the
 * whole wait is over: a theme whose drawing crashes the Finder lets every program agree all the same. Silent,
 * kThemePingTicks at most, and nothing but the confirmation depends on it. */
static void confirm_theme(const Helper *h)
{
    ProcessSerialNumber before, after;
    uint32_t start;
    if (!ap_trial_running() || !h->handler || !finder_psn(&before) || send_ping(&before))
        return;
    for (start = TickCount(); TickCount() - start < kThemePingTicks;)
        give_time();
    if (ping_answered && finder_psn(&after) && same_psn(&before, &after))
        ap_confirm_start();
}

/* ====================================================================== the program */
static int name_is(const uint8_t *name, const char *want)
{
    int n = 0;
    while (want[n])
        n++;
    if (name[0] != n)
        return 0;
    for (int i = 0; i < n; i++)
        if (name[1 + i] != (uint8_t)want[i])
            return 0;
    return 1;
}

/* The network holder ('TCPh': "TCP/IP Holder", background only, so never asked above) switches TCP/IP off cleanly
 * (one DHCPRELEASE, its run marker deleted) when it is told to quit. It is told only when every ordinary program has
 * agreed, i.e. when nothing can cancel the shut down any more, and before the Finder is answered (the volumes are
 * closed after that). Not running: no delay. Not gone after 5 s, or any error: go on; the marker then stays, which is
 * true: TCP/IP was not switched off cleanly. */
static void quit_holder(Helper *h)
{
    ProcessSerialNumber psn;
    AEDesc event;
    uint32_t start;
    int i;
    OSErr err;
    DBG_LINE("quit_holder entered");
    if (!get_list(h, &list_now)) {
        DBG_LINE("quit_holder: no believable process list: the holder is not asked");
        return;
    }
    DBG_NUM("processes seen: ", list_now.count);
    for (i = 0; i < list_now.count; i++) {
        DBG_NUM("  process ", i);
        DBG_HEX("    signature ", list_now.e[i].signature);
        DBG_HEX("    mode ", list_now.e[i].mode);
        DBG_NUM("    is this helper (1) or the Finder (2), else 0: ", i == list_now.self ? 1 : (i == list_now.finder ? 2 : 0));
    }
    for (i = 0; i < list_now.count; i++)
        if (list_now.e[i].signature == FOUR('T', 'C', 'P', 'h') && i != list_now.self)
            break;
    if (i == list_now.count) {
        DBG_LINE("holder NOT found (no process with the creator TCPh): nothing to ask");
        return;
    }
    DBG_NUM("holder found at index ", i);
    copy_psn(&psn, &list_now.e[i].psn);
    err = make_event(FOUR('q', 'u', 'i', 't'), &psn, &event);
    if (err) {
        DBG_NUM("make_event failed, error ", (uint32_t)err);
        return;
    }
    err = send_and_dispose(&event);
    if (err) {
        DBG_NUM("AESend of quit failed, error ", (uint32_t)err);
        return;
    }
    DBG_LINE("quit sent; waiting for the holder to end (bounded)");
    for (start = TickCount(); TickCount() - start < (uint32_t)kHolderWaitTicks;) {
        give_time();
        if (walk(h, &list_now) == kListOk && find(&list_now, &psn) < 0) {
            DBG_NUM("holder gone after ticks ", TickCount() - start);
            return;
        }
    }
    DBG_LINE("holder still there after the bounded wait: going on");
}

static void run_helper(void *handler)
{
    Helper h;
    ProcessInfoRec info;
    ProcessSerialNumber target = {0, 0};
    uint8_t name[64];
    uint32_t command, start;
    int32_t error = kErrTimeout;
    int asked = 0;

    name[0] = 0;
    h.self.hi = h.self.lo = h.finder.hi = h.finder.lo = 0;
    h.have_finder = 0;
    h.handler = handler;
    DBG_LINE("helper entered");
    if (GetCurrentProcess(&h.self))
        return;
    for (start = TickCount(); !look(&h.self, &info, name); give_time())
        if (TickCount() - start >= kBadListTicks)
            return; /* not even this program can be read: ask nobody, say nothing */
    h.creator = info.signature;
    if (name_is(name, "Shut Down Helper"))
        command = FOUR('s', 'h', 'u', 't');
    else if (name_is(name, "Restart Helper"))
        command = FOUR('r', 'e', 's', 't');
    else
        return;

    for (;;) { /* listed anew each time: a program started in between is asked too */
        int i, result, takes_events;

        if (!get_list(&h, &list_now))
            break;
        if (newer_helper(&h, &list_now))
            return;
        i = choose(&h, &list_now);
        if (i < 0) { /* "all gone" only when a second list, a moment later, says so too */
            give_time();
            if (!get_list(&h, &list_now))
                break;
            if (newer_helper(&h, &list_now))
                return;
            if (choose(&h, &list_now) >= 0)
                continue;
            DBG_LINE("no program left to ask: quit_holder, then the theme confirmation, then the session end, then the answer");
            quit_holder(&h);        /* the network holder (background only) is asked LAST, after every program agreed; bounded 5 s */
            confirm_theme(&h);      /* all agreed: a theme on trial may be confirmed (TM-2); silent */
            shutdown_session_end(); /* before the answer: the Finder switches off on it (batch 20); after the holder left, so a normal Shut Down counts only when it went through */
            DBG_LINE("answering the Finder");
            answer_finder(&h, command, 0, &h.self);
            return;
        }
        copy_psn(&target, &list_now.e[i].psn);
        takes_events = (list_now.e[i].mode & kModeHighLevelEventAware) != 0;
        asked = 1;
        result = ask(&h, &target, takes_events, &error);
        if (result == kNextProgram)
            continue;
        if (result == kNoList) {
            error = kErrTimeout;
            break;
        }
        if (result == kStopNamed)
            answer_finder(&h, command, error, &target);
        return;
    }
    /* no believable list: tell the Finder, naming the program asked last */
    answer_finder(&h, command, error, asked ? &target : &h.self);
}

static const ReplyProc volatile reply_proc = ping_reply;

void ShutdownHelperMain(void)
{
    void *handler = NewRoutineDescriptor(reply_proc, kUppAEHandler, kPowerPCISA);
    if (handler && AEInstallEventHandler(FOUR('a', 'e', 'v', 't'), FOUR('a', 'n', 's', 'r'), handler, 0, 0))
        handler = 0; /* no ping: programs are waited for as before */
    run_helper(handler);
    if (handler)
        (void)AERemoveEventHandler(FOUR('a', 'e', 'v', 't'), FOUR('a', 'n', 's', 'r'), handler, 0);
}
