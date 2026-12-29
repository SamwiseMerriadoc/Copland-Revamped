/* finder_watch.h (TM-2) on the host, with a made-up Finder: when does "Control Panels Startup" take the desktop
 * as working? The two calls of its main program are made as there: 30 s, the other settings, 150 s. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if defined(_MSC_VER)
#define __attribute__(x)
#endif

typedef int16_t OSErr;
typedef struct {
    uint32_t hi, lo;
} ProcessSerialNumber;
typedef struct {
    uint32_t length;
    uint8_t *name;
    uint32_t rest[13];
} ProcessInfoRec;
typedef struct {
    uint16_t what;
} EventRecord;
#define FOUR(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))
#define FP_SIGNATURE(info) ((info).rest[3])

extern OSErr GetNextProcess(ProcessSerialNumber *psn);
extern OSErr GetProcessInformation(const ProcessSerialNumber *psn, ProcessInfoRec *info);
extern uint8_t WaitNextEvent(uint16_t mask, EventRecord *event, uint32_t sleep, void *mouseRgn);
extern uint32_t TickCount(void);

#define FP_KEEPS_EARLIER_PINGS
#include "../../source/copland/system/finder_ping.h"
#include "../../source/copland/system/finder_watch.h"

enum {
    ANSWERS,
    SILENT,
    CRASH_LOOP,
    ANSWER_EACH_THEN_CRASH,
    LATE,      /* every ping is answered `lat` seconds after it was sent */
    ONCE_ONLY,
    SEND_ERROR,
    OTHER_ID,
    BEING_STARTED,
    BUSY_ONCE, /* nothing until `lat` seconds have passed, then every ping that waits, at once */
    GONE_ANSWERS_LATE /* the Finder is replaced after 20 s and stays silent; the first one's replies still arrive */
};
static int finder_does;
static int lat;
static uint32_t ticks, born, start_ticks, number;
enum { kQueue = 256 };
static struct {
    int id;
    uint32_t sent_at;
} queue[kQueue]; /* the pings not yet answered, the oldest first */
static int head, tail, reply, pings, failures;

static void step(void)
{
    uint32_t life = ticks - born;
    if ((finder_does == CRASH_LOOP && life >= 4 * 60) || (finder_does == ANSWER_EACH_THEN_CRASH && life >= 6 * 60) ||
        (finder_does == GONE_ANSWERS_LATE && !number && life >= 20 * 60)) {
        born = ticks;
        number++;
        if (finder_does != GONE_ANSWERS_LATE)
            head = tail; /* its events go with it */
    }
    if (head == tail || reply)
        return;
    int id = queue[head % kQueue].id;
    uint32_t sent_at = queue[head % kQueue].sent_at;
    if (finder_does == ANSWERS || finder_does == ANSWER_EACH_THEN_CRASH || finder_does == BEING_STARTED ||
        finder_does == ONCE_ONLY || (finder_does == LATE && ticks - sent_at >= (uint32_t)lat * 60) ||
        (finder_does == BUSY_ONCE && ticks - start_ticks >= (uint32_t)lat * 60) ||
        (finder_does == GONE_ANSWERS_LATE && ticks - sent_at >= 30 * 60)) {
        reply = id;
        head++;
    } else if (finder_does == OTHER_ID) {
        reply = id + 1000;
        head++;
    }
}

OSErr GetNextProcess(ProcessSerialNumber *psn)
{
    if (psn->lo)
        return -600;
    psn->hi = 7;
    /* BEING_STARTED: another program ahead of the Finder has no low word yet, every other second */
    psn->lo = finder_does == BEING_STARTED && (ticks / 60) % 2 ? 0 : number + 1;
    return 0;
}
OSErr GetProcessInformation(const ProcessSerialNumber *psn, ProcessInfoRec *info)
{
    (void)psn;
    info->rest[3] = FOUR('M', 'A', 'C', 'S');
    return 0;
}
uint32_t TickCount(void) { return ticks; }
uint8_t WaitNextEvent(uint16_t mask, EventRecord *event, uint32_t sleep, void *mouseRgn)
{
    (void)mask, (void)mouseRgn;
    ticks += sleep;
    step();
    event->what = reply ? 23 : 0;
    return reply != 0;
}
OSErr AECreateDesc(uint32_t type, const void *data, int32_t size, AEDesc *desc)
{
    (void)data, (void)size;
    desc->descriptorType = type;
    return 0;
}
OSErr AEDisposeDesc(AEDesc *desc) { (void)desc; return 0; }
static int made_id;
OSErr AECreateAppleEvent(uint32_t c, uint32_t id, const AEDesc *target, int16_t returnID, int32_t tr, AEDesc *event)
{
    (void)c, (void)id, (void)target, (void)tr, (void)event;
    made_id = returnID;
    return 0;
}
OSErr AESend(const AEDesc *e, AEDesc *r, int32_t mode, int16_t priority, int32_t timeOut, void *idle, void *filter)
{
    (void)e, (void)r, (void)priority, (void)timeOut, (void)idle, (void)filter;
    pings++;
    if (mode != kQueueReply)
        return -50;
    if (finder_does == SEND_ERROR)
        return -609;
    if (finder_does == ONCE_ONLY && pings > 1)
        return 0; /* taken, never read */
    /* GONE_ANSWERS_LATE: the second Finder reads nothing */
    if (finder_does == GONE_ANSWERS_LATE && number)
        return 0;
    queue[tail % kQueue].id = made_id;
    queue[tail % kQueue].sent_at = ticks;
    tail++;
    return 0;
}
OSErr AEGetAttributePtr(const AEDesc *e, uint32_t key, uint32_t want, uint32_t *type, void *data, int32_t max,
                        int32_t *size)
{
    int32_t id = (int32_t)e->descriptorType;
    (void)key, (void)max;
    *type = want;
    *size = 4;
    memcpy(data, &id, 4);
    return 0;
}
OSErr AEProcessAppleEvent(const EventRecord *event)
{
    AEDesc e = {0, 0}, r = {0, 0};
    (void)event;
    e.descriptorType = (uint32_t)reply;
    reply = 0;
    (void)ping_reply(&e, &r, 0);
    return 0;
}
OSErr AEInstallEventHandler(uint32_t c, uint32_t id, void *h, int32_t refcon, uint8_t sys)
{
    (void)c, (void)id, (void)h, (void)refcon, (void)sys;
    return 0;
}
OSErr AERemoveEventHandler(uint32_t c, uint32_t id, void *h, uint8_t sys)
{
    (void)c, (void)id, (void)h, (void)sys;
    return 0;
}

/* 1: confirmed in the first 30 s; 2: in the 150 s after the settings; 0: never. */
static int run(int does)
{
    static FinderWatch w;
    memset(&w, 0, sizeof w);
    finder_does = does;
    ticks = born = start_ticks = 1000;
    number = 0;
    head = tail = reply = pings = 0;
    ping_id = 0;
    if (watch_finder(&w, 30 * 60))
        return 1;
    ticks += 5 * 60; /* the other settings */
    step();
    return watch_finder(&w, 150 * 60) ? 2 : 0;
}

#define CHECK(x) \
    do { \
        if (!(x)) \
            printf("FAIL line %d: %s\n", __LINE__, #x), failures++; \
    } while (0)

int main(void)
{
    CHECK(run(ANSWERS) == 1 && pings == 2 && ticks - 1000 >= kFinderHoldTicks && ticks - 1000 < 12 * 60);
    CHECK(run(CRASH_LOOP) == 0 && pings >= 40);        /* one ping for each new Finder */
    CHECK(run(ANSWER_EACH_THEN_CRASH) == 0);           /* each answers, none lasts 10 s */
    CHECK(run(SILENT) == 0 && pings <= 4);             /* asked again only after a minute */
    lat = 45;
    CHECK(run(LATE) == 2);                             /* 45 s for each answer: after the settings */
    /* every latency up to 125 s confirms (30 s, 5 s of settings, 150 s, less the 60 s to the second ping) */
    for (lat = 1; lat <= 200; lat++) {
        int r = run(LATE);
        if ((r != 0) != (lat <= 125)) {
            printf("FAIL latency %d s: %s\n", lat, r ? "confirmed" : "never confirmed");
            failures++;
        }
        /* two answers, 10 s apart */
        CHECK(!r || ticks - start_ticks >= (uint32_t)lat * 60 + kFinderHoldTicks);
    }
    /* busy until 100 s, then both waiting pings answered at once: that is one answer, not two */
    lat = 100;
    CHECK(run(BUSY_ONCE) == 2 && ticks - start_ticks >= 100 * 60 + kFinderHoldTicks);
    CHECK(run(GONE_ANSWERS_LATE) == 0); /* replies to pings of an earlier Finder stay stale */
    CHECK(run(ONCE_ONLY) == 0);                        /* one answer is not enough */
    CHECK(run(SEND_ERROR) == 0 && pings <= 4);
    CHECK(run(OTHER_ID) == 0);
    CHECK(run(BEING_STARTED) == 1);                    /* a list that cannot be read for a while */
    printf(failures ? "%d failures\n" : "all passed (%d failures)\n", failures);
    return failures != 0;
}
