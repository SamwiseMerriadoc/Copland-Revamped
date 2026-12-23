/* The Shut Down Helper (F-58) on the host, with a made-up process list and Apple event calls. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_MSC_VER)
#define __attribute__(x)
#endif
/* Win32 has functions of these two names: the fakes must not take their place in an MSVC build */
#define GetCurrentProcess fake_GetCurrentProcess
#define GetProcessInformation fake_GetProcessInformation

#include "../../source/copland/system/shutdown_helper.c"

/* what a fake program does when it gets 'quit' */
enum { QUITS, STAYS, USER_SWITCHES, USER_STARTS, STARTS_THEN_QUITS, SEND_FAILS, HELPER_ARRIVES };

typedef struct {
    const char *name;
    uint32_t signature, mode;
    int does;
    uint32_t after; /* ticks from the request */
    int alive;
    int asked;
    uint32_t asked_at;
    uint32_t born; /* ticks at its start */
    uint32_t loading; /* ticks until it has its low serial word */
} Proc;

#define MAXP 16
static Proc proc[MAXP];
static int nproc, self_i, front_i;
static int stuck_i; /* a program that cannot be brought to the front, or -1 */
static uint32_t ticks, ticks_at_reset;
static int order[MAXP], norder;
static int answers;
static uint32_t ans_rtid, ans_eventid;
static int32_t ans_errn;
static int ans_psn, ans_have;
static int has_inte;       /* the event being made has 'inte' = 'alwi' */
static int finder_fronted; /* SetFrontProcess was called for the Finder */
static OSErr quit_inte_err; /* if not 0: putting 'inte' on a 'quit' returns it */
static OSErr send_err;      /* what sending to a SEND_FAILS program returns */
static uint32_t made_id;
static int made_to;
static int failures;

/* Errors: the calls that can fail are numbered; calls fail_from .. fail_from + fail_n - 1 return fail_err. */
static long call_no, fail_from, fail_n;
static OSErr fail_err;
static int injected(void)
{
    call_no++;
    return fail_from && call_no >= fail_from && call_no - fail_from < fail_n;
}
#define MAY_FAIL() \
    do { \
        if (injected()) \
            return fail_err; \
    } while (0)

static int add(const char *name, const char *sig, uint32_t mode, int does, uint32_t after)
{
    Proc *p = &proc[nproc];
    p->name = name;
    p->signature = FOUR(sig[0], sig[1], sig[2], sig[3]);
    p->mode = mode;
    p->does = does;
    p->after = after;
    p->alive = 1;
    p->asked = 0;
    p->born = ticks;
    p->loading = 0;
    return nproc++;
}

static void reset(void)
{
    nproc = norder = answers = 0;
    stuck_i = -1;
    ticks = ticks_at_reset = 1000;
    ans_have = 0;
    has_inte = finder_fronted = 0;
    quit_inte_err = 0;
    send_err = -609;
    call_no = fail_from = fail_n = 0;
    add("SystemProcess", "proc", 0x5CE0, STAYS, 0);
    add("NotificationServer", "noti", 0x1480, STAYS, 0);
    front_i = add("Finder", "MACS", 0x7BE0, STAYS, 0);
}

static int helper(const char *name)
{
    return add(name, "SdHp", 0x14C0, STAYS, 0);
}

static void step_world(void)
{
    for (int i = 0; i < nproc; i++) {
        Proc *p = &proc[i];
        if (!p->alive || !p->asked || ticks - p->asked_at < p->after)
            continue;
        if (p->does == QUITS || p->does == STARTS_THEN_QUITS) {
            p->alive = 0;
            if (front_i == i) /* the next layer comes forward: here the last started program */
                for (int k = nproc - 1; k >= 0; k--)
                    if (proc[k].alive && !(proc[k].mode & 0x400)) {
                        front_i = k;
                        break;
                    }
        } else if (p->does == USER_SWITCHES) {
            front_i = 2; /* the Finder */
        } else if (p->does == HELPER_ARRIVES) {
            p->does = STAYS;
            add("Restart Helper", "SdHp", 0x14C0, STAYS, 0);
        } else if (p->does == USER_STARTS) {
            p->does = STAYS;
            front_i = add("Note Pad", "npad", 0x58E0, QUITS, 1);
        }
    }
}

/* As D11E4's ProcessServer: serial numbers {kernel id, low word}; the list in the order of starting; -600 at its
 * end; -50 for a process that has ended; no low word while a program is being started. */
static int loading(int i) { return ticks - proc[i].born < proc[i].loading; }
static void psn_of(int i, ProcessSerialNumber *psn)
{
    psn->hi = 500 - (uint32_t)i; /* kernel ids say nothing about age */
    psn->lo = loading(i) ? 0 : (uint32_t)i + 1;
}
static int index_of(const ProcessSerialNumber *psn)
{
    int i = 500 - (int)psn->hi;
    return i >= 0 && i < nproc && proc[i].alive ? i : -1;
}
OSErr GetCurrentProcess(ProcessSerialNumber *psn) { MAY_FAIL(); psn_of(self_i, psn); return 0; }
OSErr GetNextProcess(ProcessSerialNumber *psn)
{
    int from = 0;
    if (injected()) {
        psn->hi = psn->lo = 0; /* as the server does on an error */
        return fail_err;
    }
    if (psn->lo) {
        from = index_of(psn) + 1;
        if (from == 0)
            return -50;
    }
    for (int i = from; i < nproc; i++)
        if (proc[i].alive) {
            psn_of(i, psn);
            return 0;
        }
    psn->hi = psn->lo = 0;
    return -600;
}
OSErr GetProcessInformation(const ProcessSerialNumber *psn, ProcessInfoRec *info)
{
    int i = index_of(psn);
    MAY_FAIL();
    if (i < 0)
        return -50;
    info->signature = proc[i].signature;
    info->mode = proc[i].mode;
    if (info->name) {
        info->name[0] = (uint8_t)strlen(proc[i].name);
        memcpy(info->name + 1, proc[i].name, strlen(proc[i].name));
    }
    return 0;
}
OSErr GetFrontProcess(ProcessSerialNumber *psn) { MAY_FAIL(); psn_of(front_i, psn); return 0; }
OSErr SetFrontProcess(const ProcessSerialNumber *psn)
{
    if (index_of(psn) == 2) /* the Finder; noted even if the call then fails */
        finder_fronted = 1;
    MAY_FAIL();
    if (index_of(psn) < 0)
        return -50;
    if (index_of(psn) != stuck_i)
        front_i = index_of(psn);
    return 0;
}
uint8_t WaitNextEvent(uint16_t mask, EventRecord *event, uint32_t sleep, void *mouseRgn)
{
    (void)mask, (void)event, (void)mouseRgn;
    ticks += sleep;
    step_world();
    if (ticks - ticks_at_reset > 1000000) {
        printf("FAIL: the helper waits for ever\n");
        exit(1);
    }
    return 0;
}
uint32_t TickCount(void) { return ticks; }
static int target_of[1];
OSErr AECreateDesc(uint32_t type, const void *data, int32_t size, AEDesc *desc)
{
    const ProcessSerialNumber *psn = data;
    desc->descriptorType = type;
    MAY_FAIL();
    target_of[0] = 500 - (int)psn->hi;
    desc->dataHandle = target_of;
    return (OSErr)(type == FOUR('p', 's', 'n', ' ') && size == 8 ? 0 : -50);
}
OSErr AEDisposeDesc(AEDesc *desc) { desc->dataHandle = 0; return 0; }
OSErr AECreateAppleEvent(uint32_t c, uint32_t id, const AEDesc *target, int16_t ret, int32_t tr, AEDesc *event)
{
    (void)tr;
    MAY_FAIL();
    event->descriptorType = FOUR('a', 'e', 'v', 't');
    made_id = id;
    made_to = *(const int *)target->dataHandle;
    ans_have = 0;
    has_inte = 0;
    return (OSErr)(c == FOUR('a', 'e', 'v', 't') && ret == -1 ? 0 : -50);
}
OSErr AEPutAttributePtr(AEDesc *e, uint32_t key, uint32_t type, const void *data, int32_t size)
{
    (void)e;
    MAY_FAIL();
    if (key == FOUR('i', 'n', 't', 'e')) {
        uint32_t level;
        if (type != FOUR('e', 'n', 'u', 'm') || size != 4)
            return -50;
        if (made_id == FOUR('q', 'u', 'i', 't') && quit_inte_err)
            return quit_inte_err;
        memcpy(&level, data, 4);
        has_inte = level == FOUR('a', 'l', 'w', 'i');
        return 0;
    }
    if (key != FOUR('r', 't', 'i', 'd') || type != FOUR('l', 'o', 'n', 'g') || size != 4)
        return -50;
    memcpy(&ans_rtid, data, 4);
    ans_have |= 1;
    return 0;
}
OSErr AEPutParamPtr(AEDesc *e, uint32_t key, uint32_t type, const void *data, int32_t size)
{
    (void)e;
    MAY_FAIL();
    if (key == FOUR('e', 'r', 'r', 'n') && type == FOUR('l', 'o', 'n', 'g') && size == 4) {
        memcpy(&ans_errn, data, 4);
        ans_have |= 2;
    } else if (key == FOUR('p', 's', 'n', ' ') && type == FOUR('p', 's', 'n', ' ') && size == 8) {
        ans_psn = 500 - (int)((const ProcessSerialNumber *)data)->hi;
        ans_have |= 4;
    } else
        return -50;
    return 0;
}
OSErr AESend(const AEDesc *e, AEDesc *reply, int32_t mode, int16_t priority, int32_t timeOut, void *idle, void *filter)
{
    (void)e, (void)reply, (void)priority, (void)timeOut, (void)idle, (void)filter;
    MAY_FAIL();
    if (mode != 0x31)
        return -50;
    if (!has_inte)
        printf("FAIL: an event is sent without 'inte' = 'alwi'\n"), failures++;
    if (made_id == FOUR('q', 'u', 'i', 't')) {
        Proc *p = &proc[made_to];
        if (front_i != made_to && made_to != stuck_i && !fail_from)
            printf("FAIL: %s asked while not in front\n", p->name), failures++;
        if (p->does == SEND_FAILS)
            return send_err;
        p->asked = 1;
        p->asked_at = ticks;
        order[norder++] = made_to;
        if (p->does == STARTS_THEN_QUITS) /* another program appears while nobody is waiting yet */
            p->after = 30;
    } else if (made_id == FOUR('a', 'n', 's', 'r') && made_to == 2) {
        answers++;
        ans_eventid = made_id;
        if (ans_errn == 0)
            for (int i = 0; i < nproc; i++)
                if (proc[i].alive && !(proc[i].mode & 0x400) && proc[i].signature != FOUR('M', 'A', 'C', 'S') &&
                    proc[i].signature != FOUR('S', 'd', 'H', 'p'))
                    printf("FAIL: \"all gone\" with %s alive (call %ld, %ld calls, error %d)\n", proc[i].name,
                           fail_from, fail_n, fail_err), failures++;
        if (ans_have != 7)
            printf("FAIL: the answer is not complete\n"), failures++;
        /* the Finder to the front for a message, and only then */
        if (finder_fronted != (ans_errn != 0 && ans_errn != -128))
            printf("FAIL: error %d answered with the Finder %sbrought to the front\n", (int)ans_errn,
                   finder_fronted ? "" : "not "), failures++;
        if (finder_fronted && !fail_from && front_i != made_to)
            printf("FAIL: the Finder is not in front at its message\n"), failures++;
    } else
        return -50;
    return 0;
}

#define CHECK(x) \
    do { \
        if (!(x)) \
            printf("FAIL %s:%d: %s\n", __func__, __LINE__, #x), failures++; \
    } while (0)

static void run(int me)
{
    self_i = me;
    ShutdownHelperMain();
}

static void test_should_stop(void)
{
    StopInputs in = {0, 1, 0, 0, 1, 1};
    CHECK(shutdown_should_stop(&in) == kGoOn);
    in.waited = 30 * 60 * 60; /* no time limit */
    CHECK(shutdown_should_stop(&in) == kGoOn);
    in.waited = UINT32_MAX;
    CHECK(shutdown_should_stop(&in) == kGoOn);
    in.waited = 0;
    in.target_in_front = 0;
    in.other_front_ticks = 179;
    CHECK(shutdown_should_stop(&in) == kGoOn);
    in.other_front_ticks = 180;
    CHECK(shutdown_should_stop(&in) == kStopQuietly);
    in.waited = 120 * 60;
    CHECK(shutdown_should_stop(&in) == kStopQuietly);
    in.other_front_ticks = 0;
    in.target_in_front = 1;
    in.waited = 0;
    in.new_program = 1;
    CHECK(shutdown_should_stop(&in) == kStopQuietly);
    in.new_program = 0;
    in.was_front = 0; /* never in front: named after 120 s */
    in.target_in_front = 0;
    in.waited = 120 * 60 - 1;
    CHECK(shutdown_should_stop(&in) == kGoOn);
    in.waited = 120 * 60;
    CHECK(shutdown_should_stop(&in) == kStopNamed);
    in.target_in_front = 1;
    in.takes_events = 0; /* named after 5 s, in front or not */
    in.was_front = 1;
    in.waited = 5 * 60 - 1;
    CHECK(shutdown_should_stop(&in) == kGoOn);
    in.waited = 5 * 60;
    CHECK(shutdown_should_stop(&in) == kStopNamed);
    in.new_program = 1; /* the user's choice goes before the name */
    CHECK(shutdown_should_stop(&in) == kStopQuietly);
}

static void test_nothing_open(void)
{
    reset();
    run(helper("Shut Down Helper"));
    CHECK(norder == 0 && answers == 1 && ans_rtid == FOUR('s', 'h', 'u', 't') && ans_errn == 0);
    reset();
    run(helper("Restart Helper"));
    CHECK(norder == 0 && answers == 1 && ans_rtid == FOUR('r', 'e', 's', 't') && ans_errn == 0);
}

static void test_other_name(void)
{
    reset();
    add("SimpleText", "ttxt", 0x58F0, QUITS, 60);
    run(helper("Shut Down Helper copy"));
    CHECK(norder == 0 && answers == 0);
}

static void test_skips_and_order(void)
{
    reset();
    int a = add("ResEdit", "RSED", 0xF8D0, QUITS, 60);
    int b = add("SimpleText", "ttxt", 0x58F0, QUITS, 600);
    add("Print Monitor", "prnt", 0x1400, STAYS, 0); /* background only */
    int c = add("ClarisWorks", "BOBO", 0x58F0, QUITS, 6000);
    front_i = b;
    run(helper("Shut Down Helper"));
    /* the front one, then what comes forward: here the last started */
    CHECK(norder == 3 && order[0] == b && order[1] == c && order[2] == a);
    CHECK(!proc[a].alive && !proc[b].alive && !proc[c].alive && answers == 1 && ans_errn == 0);
    CHECK(!finder_fronted);
}

static void test_finder_in_front(void)
{
    reset();
    int a = add("ResEdit", "RSED", 0xF8D0, QUITS, 60);
    run(helper("Shut Down Helper")); /* the Finder is in front: the list's order */
    CHECK(norder == 1 && order[0] == a && answers == 1 && ans_errn == 0);
}

#define LONG_WAIT (30 * 60 * 60) /* 30 minutes of ticks */

static void test_long_wait(void)
{
    reset(); /* an unanswered question: waited for silently, then the program quits and it goes on */
    int b = add("ResEdit", "RSED", 0xF8D0, QUITS, 60);
    int a = add("SimpleText", "ttxt", 0x58F0, QUITS, LONG_WAIT);
    front_i = a;
    uint32_t t0 = ticks;
    run(helper("Restart Helper"));
    CHECK(ticks - t0 >= LONG_WAIT);
    CHECK(norder == 2 && order[0] == a && order[1] == b && !proc[a].alive && !proc[b].alive);
    CHECK(answers == 1 && ans_errn == 0 && ans_rtid == FOUR('r', 'e', 's', 't') && !finder_fronted);
}

static void test_tick_count_wraps(void)
{
    reset();
    ticks = ticks_at_reset = UINT32_MAX - 1000; /* TickCount() wraps during the wait */
    int a = add("SimpleText", "ttxt", 0x58F0, QUITS, LONG_WAIT);
    front_i = a;
    int h = helper("Shut Down Helper");
    run(h);
    CHECK(ticks < LONG_WAIT + 1000 && !proc[a].alive && answers == 1 && ans_errn == 0);
}

static void test_user_goes_elsewhere_late(void)
{
    reset();
    int a = add("SimpleText", "ttxt", 0x58F0, USER_SWITCHES, LONG_WAIT);
    front_i = a;
    uint32_t t0 = ticks;
    run(helper("Shut Down Helper"));
    CHECK(answers == 0 && proc[a].alive);
    CHECK(ticks - t0 >= LONG_WAIT + 3 * 60 && ticks - t0 < LONG_WAIT + 10 * 60);
}

static void test_never_in_front(void)
{
    reset(); /* the question cannot be seen: the message after 120 s, and the Mac stays on */
    int a = add("SimpleText", "ttxt", 0x58F0, STAYS, 0);
    stuck_i = a;
    int h = helper("Shut Down Helper");
    uint32_t t0 = ticks;
    run(h);
    CHECK(norder == 1 && proc[a].alive && front_i == 2);
    CHECK(answers == 1 && ans_errn == -1712 && ans_psn == a && finder_fronted);
    CHECK(ticks - t0 >= 120 * 60 && ticks - t0 < 130 * 60);
}

static void test_user_leaves_at_once(void)
{
    reset(); /* in front when asked, left before the first look: a quiet stop */
    int a = add("SimpleText", "ttxt", 0x58F0, USER_SWITCHES, 0);
    front_i = a;
    uint32_t t0 = ticks;
    run(helper("Shut Down Helper"));
    CHECK(answers == 0 && proc[a].alive && ticks - t0 < 600);
}

static void test_cannot_send(void)
{
    reset();
    int a = add("Old Program", "oldp", 0x0800, SEND_FAILS, 0);
    front_i = a;
    run(helper("Shut Down Helper"));
    CHECK(answers == 1 && ans_errn == -609 && ans_psn == a && finder_fronted && front_i == 2);
    reset(); /* userCanceledErr: the Finder shows nothing, so it stays where it is */
    a = add("Old Program", "oldp", 0x0800, SEND_FAILS, 0);
    front_i = a;
    send_err = -128;
    run(helper("Shut Down Helper"));
    CHECK(answers == 1 && ans_errn == -128 && !finder_fronted && front_i == a);
}

static void test_cannot_put_inte(void)
{
    reset(); /* 'quit' cannot be made: an error answer that names the program, never "all gone" */
    int a = add("SimpleText", "ttxt", 0x58F0, QUITS, 60);
    front_i = a;
    quit_inte_err = -108;
    run(helper("Shut Down Helper"));
    CHECK(norder == 0 && proc[a].alive);
    CHECK(answers == 1 && ans_errn == -108 && ans_psn == a && finder_fronted);
}

static void test_user_goes_elsewhere(void)
{
    reset();
    int a = add("SimpleText", "ttxt", 0x58F0, USER_SWITCHES, 300);
    front_i = a;
    uint32_t t0 = ticks;
    run(helper("Shut Down Helper"));
    CHECK(answers == 0 && proc[a].alive && ticks - t0 < 600);
}

static void test_user_starts_something(void)
{
    reset();
    int a = add("SimpleText", "ttxt", 0x58F0, USER_STARTS, 300);
    front_i = a;
    run(helper("Shut Down Helper"));
    CHECK(answers == 0 && norder == 1);
}

static void test_started_in_between(void)
{
    reset();
    int a = add("SimpleText", "ttxt", 0x58F0, STARTS_THEN_QUITS, 0);
    front_i = a;
    int h = helper("Shut Down Helper");
    /* a program that is there when the second is chosen, but was not at the start */
    int b = add("Late", "late", 0x58F0, QUITS, 30);
    run(h);
    CHECK(norder == 2 && order[0] == a && order[1] == b && answers == 1);
}

static void test_two_helpers(void)
{
    reset();
    int a = add("SimpleText", "ttxt", 0x58F0, QUITS, 60);
    int first = helper("Shut Down Helper"), second = helper("Restart Helper");
    front_i = a;
    run(first); /* the older one ends at once */
    CHECK(norder == 0 && answers == 0);
    run(second); /* the newer one goes on, although the older one is still listed */
    CHECK(norder == 1 && answers == 1 && ans_rtid == FOUR('r', 'e', 's', 't'));
}

static void test_newer_helper_arrives(void)
{
    reset();
    int a = add("SimpleText", "ttxt", 0x58F0, HELPER_ARRIVES, 300);
    front_i = a;
    uint32_t t0 = ticks;
    run(helper("Shut Down Helper"));
    CHECK(answers == 0 && proc[a].alive && ticks - t0 < 400);
}

static void test_program_takes_no_events(void)
{
    reset();
    int a = add("Old 68K", "old6", 0x5880, STAYS, 0);
    front_i = a;
    uint32_t t0 = ticks;
    run(helper("Shut Down Helper"));
    CHECK(answers == 1 && ans_errn == -1712 && ans_psn == a);
    CHECK(ticks - t0 >= 5 * 60 && ticks - t0 < 12 * 60);
}

static void test_slow_start(void)
{
    reset(); /* a program still being started when Shut Down is chosen: waited for, then asked */
    int b = add("Slow", "slow", 0x58F0, QUITS, 30);
    proc[b].loading = 600;
    run(helper("Shut Down Helper"));
    CHECK(norder == 1 && order[0] == b && answers == 1 && ans_errn == 0);
}

/* Every call that can fail, at every position, with several codes, once, a few times in a row, and from then on. */
static int scenario(int which)
{
    int a, h;
    reset();
    switch (which) {
    case 0: /* one program that quits only after a long time */
        a = add("Slow", "slow", 0x58F0, QUITS, 120 * 60);
        front_i = a;
        return helper("Shut Down Helper");
    case 1: /* two that quit, one of them after a while */
        a = add("ResEdit", "RSED", 0xF8D0, QUITS, 90);
        add("SimpleText", "ttxt", 0x58F0, QUITS, 30);
        front_i = a;
        return helper("Restart Helper");
    case 2: /* one quits, the one behind it (no high-level events) stays */
        add("Keeps", "keep", 0x5880, STAYS, 0);
        a = add("SimpleText", "ttxt", 0x58F0, QUITS, 30);
        front_i = a;
        return helper("Shut Down Helper");
    case 3: /* the only program was started after the helper: a list cut off behind the helper would miss it */
        h = helper("Shut Down Helper");
        add("Late", "late", 0x5880, STAYS, 0);
        return h;
    default: /* a program started after the helper, the Finder in front */
        add("Slow", "slow", 0x58F0, QUITS, 120 * 60);
        h = helper("Shut Down Helper");
        add("Late", "late", 0x5880, STAYS, 0);
        return h;
    }
}

static void test_every_error(void)
{
    static const OSErr codes[] = {-600, -50, -1, -108, -128, -609, -1712};
    static const long runs[] = {1, 2, 3, 7, 1000000};
    long tried = 0;

    for (int which = 0; which < 5; which++) {
        int h = scenario(which);
        run(h);
        long total = call_no < 4000 ? call_no : 4000; /* the long waits repeat the same calls */
        for (long at = 1; at <= total; at += at < 600 ? 1 : 7)
            for (size_t c = 0; c < sizeof codes / sizeof codes[0]; c++)
                for (size_t n = 0; n < sizeof runs / sizeof runs[0]; n++) {
                    h = scenario(which);
                    fail_from = at;
                    fail_n = runs[n];
                    fail_err = codes[c];
                    run(h); /* AESend checks "all gone" against the made-up processes */
                    tried++;
                }
    }
    printf("errors injected in %ld runs\n", tried);
}

int main(void)
{
    test_should_stop();
    test_nothing_open();
    test_other_name();
    test_skips_and_order();
    test_finder_in_front();
    test_long_wait();
    test_never_in_front();
    test_user_leaves_at_once();
    test_tick_count_wraps();
    test_user_goes_elsewhere_late();
    test_cannot_send();
    test_cannot_put_inte();
    test_user_goes_elsewhere();
    test_user_starts_something();
    test_started_in_between();
    test_two_helpers();
    test_newer_helper_arrives();
    test_program_takes_no_events();
    test_slow_start();
    test_every_error();
    printf(failures ? "%d failures\n" : "all passed (%d failures)\n", failures);
    return failures != 0;
}
