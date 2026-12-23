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
 * program has agreed only when its process is gone. When all are gone, the Finder gets an 'aevt' 'ansr'
 * and switches off by the path it already has. When the user turns to something else, this program ends
 * and nothing happens. A program that takes high-level events and has been in front is waited for without a time
 * limit, as System 7.5.5 does. It never switches the Mac off itself. Background-only programs and the Finder are
 * not asked. Choosing again starts another helper (LaunchApplication does not look for a running copy):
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
 * tests/unit/test_shutdown_helper_host.c builds this file with fake calls.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

typedef int16_t OSErr;

typedef struct {
    uint32_t hi, lo;
} ProcessSerialNumber;

typedef struct __attribute__((packed, aligned(2))) {
    uint16_t what;
    uint32_t message, when, where;
    uint16_t modifiers;
} EventRecord;

typedef struct {
    uint32_t descriptorType;
    void *dataHandle;
} AEDesc;

/* ProcessInfoRec, 60 bytes. */
typedef struct {
    uint32_t length;
    uint8_t *name;
    ProcessSerialNumber number;
    uint32_t type, signature, mode;
    uint32_t rest[8];
} ProcessInfoRec;

#define FOUR(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

enum {
    kModeHighLevelEventAware = 0x40,
    kModeOnlyBackground = 0x400,
    /* kAENoReply | kAEAlwaysInteract. D11E4 ignores the interaction bits: the attribute 'inte' counts. */
    kNoReplyAlwaysInteract = 0x31,
    kTicksBetweenLooks = 10,
    kFrontWaitTicks = 5 * 60,  /* for a program to come to the front before it is asked */
    kOtherFrontTicks = 3 * 60, /* another program in front this long: the user's choice. A program that is slow
                                  to quit may lose the front well before it is gone */
    kGiveUpTicks = 120 * 60,      /* never came to the front: the user has not seen a question */
    kGiveUpUnawareTicks = 5 * 60, /* no high-level events: nothing in D11E4 turns 'quit' into anything for it */
    kBadListTicks = 60,           /* how long a list with an error is tried again */
    kBusyListTicks = 30 * 60,     /* how long a program may take to start */
    kErrEndOfList = -600,         /* procNotFound */
    kErrTimeout = -1712,
    kErrUserCanceled = -128,      /* the Finder shows no message for it */
    kMaxProcesses = 128
};

extern OSErr GetCurrentProcess(ProcessSerialNumber *psn);
extern OSErr GetNextProcess(ProcessSerialNumber *psn);
extern OSErr GetProcessInformation(const ProcessSerialNumber *psn, ProcessInfoRec *info);
extern OSErr GetFrontProcess(ProcessSerialNumber *psn);
extern OSErr SetFrontProcess(const ProcessSerialNumber *psn);
extern uint8_t WaitNextEvent(uint16_t mask, EventRecord *event, uint32_t sleep, void *mouseRgn);
extern uint32_t TickCount(void);
extern OSErr AECreateDesc(uint32_t type, const void *data, int32_t size, AEDesc *desc);
extern OSErr AEDisposeDesc(AEDesc *desc);
extern OSErr AECreateAppleEvent(uint32_t eventClass, uint32_t eventID, const AEDesc *target, int16_t returnID,
                                int32_t transactionID, AEDesc *event);
extern OSErr AEPutAttributePtr(AEDesc *event, uint32_t keyword, uint32_t type, const void *data, int32_t size);
extern OSErr AEPutParamPtr(AEDesc *event, uint32_t keyword, uint32_t type, const void *data, int32_t size);
extern OSErr AESend(const AEDesc *event, AEDesc *reply, int32_t mode, int16_t priority, int32_t timeOut,
                    void *idleProc, void *filterProc);

/* ====================================================================== the rule for giving up */
enum { kGoOn = 0, kStopQuietly = 1, kStopNamed = 2 };

typedef struct {
    uint32_t waited;            /* ticks since the program was asked */
    int target_in_front;
    uint32_t other_front_ticks; /* how long another program has been in front, after the asked one was */
    int new_program;            /* the user started something since the request */
    int takes_events;           /* the asked program takes high-level events */
    int was_front;              /* it has been in front, when asked or later */
} StopInputs;

/* The program is still there: go on waiting, give up without a word, or give up and name it?
 * Neither stop leads to switching off. */
int shutdown_should_stop(const StopInputs *in)
{
    if (in->new_program || (!in->target_in_front && in->other_front_ticks >= kOtherFrontTicks))
        return kStopQuietly;
    if (in->takes_events && in->was_front)
        return kGoOn; /* no time limit */
    if (in->waited >= (in->takes_events ? (uint32_t)kGiveUpTicks : (uint32_t)kGiveUpUnawareTicks))
        return kStopNamed;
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

static void give_time(void)
{
    EventRecord ev;
    (void)WaitNextEvent(0, &ev, kTicksBetweenLooks, 0); /* null events only */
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

/* ====================================================================== Apple events */
static OSErr make_event(uint32_t eventID, const ProcessSerialNumber *to, AEDesc *event)
{
    AEDesc target;
    uint32_t level = FOUR('a', 'l', 'w', 'i');
    OSErr err = AECreateDesc(FOUR('p', 's', 'n', ' '), to, (int32_t)sizeof *to, &target);
    if (err)
        return err;
    err = AECreateAppleEvent(FOUR('a', 'e', 'v', 't'), eventID, &target, -1, 0, event);
    (void)AEDisposeDesc(&target);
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
    (void)send_and_dispose(&event);
}

/* ====================================================================== asking */
enum { kGone = 3, kNewer = 4, kNoList = 5 }; /* besides kStopQuietly and kStopNamed */

/* The lists are too large for the stack of a small program. */
static List list_now, list_before;

/* 0: go on with the target; else what to report. */
static int check(Helper *h, const ProcessSerialNumber *target)
{
    if (!get_list(h, &list_now))
        return kNoList;
    if (newer_helper(h, &list_now))
        return kNewer;
    return find(&list_now, target) < 0 ? kGone : 0;
}

static int ask(Helper *h, const ProcessSerialNumber *target, int takes_events, int32_t *error)
{
    AEDesc event;
    uint32_t start, other_since = 0;
    int result, was_front, other = 0;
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
    err = make_event(FOUR('q', 'u', 'i', 't'), target, &event);
    if (!err)
        err = send_and_dispose(&event);
    if (err) {
        result = check(h, target);
        *error = err;
        return result ? result : kStopNamed;
    }
    for (start = TickCount();;) {
        StopInputs in;
        ProcessSerialNumber front = {0, 0};
        int decision;
        give_time();
        result = check(h, target);
        if (result)
            return result;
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
        in.waited = TickCount() - start;
        in.new_program = started_since(h, &list_before, &list_now);
        in.takes_events = takes_events;
        in.was_front = was_front;
        decision = shutdown_should_stop(&in);
        if (decision != kGoOn) {
            result = check(h, target); /* gone wins */
            *error = kErrTimeout;
            return result ? result : decision;
        }
    }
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

void ShutdownHelperMain(void)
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
            answer_finder(&h, command, 0, &h.self);
            return;
        }
        copy_psn(&target, &list_now.e[i].psn);
        takes_events = (list_now.e[i].mode & kModeHighLevelEventAware) != 0;
        asked = 1;
        result = ask(&h, &target, takes_events, &error);
        if (result == kGone)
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
