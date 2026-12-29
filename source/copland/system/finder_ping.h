/* ---------------------------------------------------------------------------------------------------
 * finder_ping.h: the "ping" (F-58) and the Finder's serial number, shared by the Shut Down Helper and
 * "Control Panels Startup" (TM-2).
 *
 * A ping is an event of our own ('SdHp' 'ping') with a queued reply, matched by its return ID. A program
 * reads it only in its main event loop; the reply says only that it was read. The sender's SIZE resource
 * must say that it takes high-level events, and it installs ping_reply for 'aevt' 'ansr'.
 *
 * The includer declares first: OSErr, ProcessSerialNumber, ProcessInfoRec (60 bytes), FOUR(a,b,c,d),
 * EventRecord with "what", TickCount, WaitNextEvent, GetNextProcess, GetProcessInformation, and defines
 * FP_SIGNATURE(info) as the signature's member of its ProcessInfoRec.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_FINDER_PING_H
#define COPLAND_FINDER_PING_H

typedef struct {
    uint32_t descriptorType;
    void *dataHandle;
} AEDesc;

typedef OSErr (*ReplyProc)(const AEDesc *event, AEDesc *reply, int32_t refcon);

enum {
    kQueueReply = 0x02,
    kEveryEvent = 0xFFFF, /* a background program without windows gets null and high-level events only */
    kHighLevelEvent = 23,
    kErrNotHandled = -1708,
    kTicksBetweenLooks = 10,
    kUppAEHandler = 0x0FE0 /* uppAEEventHandlerProcInfo */
};

extern OSErr AECreateDesc(uint32_t type, const void *data, int32_t size, AEDesc *desc);
extern OSErr AEDisposeDesc(AEDesc *desc);
extern OSErr AECreateAppleEvent(uint32_t eventClass, uint32_t eventID, const AEDesc *target, int16_t returnID,
                                int32_t transactionID, AEDesc *event);
extern OSErr AESend(const AEDesc *event, AEDesc *reply, int32_t mode, int16_t priority, int32_t timeOut,
                    void *idleProc, void *filterProc);
extern OSErr AEGetAttributePtr(const AEDesc *event, uint32_t keyword, uint32_t want, uint32_t *type, void *data,
                               int32_t max, int32_t *size);
extern OSErr AEInstallEventHandler(uint32_t eventClass, uint32_t eventID, void *handler, int32_t refcon,
                                   uint8_t isSysHandler);
extern OSErr AERemoveEventHandler(uint32_t eventClass, uint32_t eventID, void *handler, uint8_t isSysHandler);
extern OSErr AEProcessAppleEvent(const EventRecord *event);

/* The reply to the ping: the handler takes the one with the number last sent, and nothing else. An includer
 * that defines FP_KEEPS_EARLIER_PINGS also takes those of the pings before it: the handler then takes the
 * last ping_open ones, send_ping leaves only its own open and send_ping_more keeps the earlier ones too. */
static int16_t ping_id; /* 1 .. kPingIds, then 1 again */
static int ping_answered;
enum { kPingIds = 32000 };
#ifdef FP_KEEPS_EARLIER_PINGS
static int ping_open;
#endif

static OSErr ping_reply(const AEDesc *event, AEDesc *reply, int32_t refcon)
{
    uint32_t type = 0;
    int32_t id = 0, size = 0;
    (void)reply;
    (void)refcon;
    if (AEGetAttributePtr(event, FOUR('r', 't', 'i', 'd'), FOUR('l', 'o', 'n', 'g'), &type, &id, 4, &size) ||
#ifdef FP_KEEPS_EARLIER_PINGS
        id < 1 || id > kPingIds || (ping_id - id + kPingIds) % kPingIds >= ping_open)
#else
        id != ping_id)
#endif
        return kErrNotHandled;
    ping_answered = 1;
    return 0;
}

static void give_time(void)
{
    EventRecord ev;
    ev.what = 0;
    (void)WaitNextEvent(kEveryEvent, &ev, kTicksBetweenLooks, 0);
    if (ev.what == kHighLevelEvent)
        (void)AEProcessAppleEvent(&ev);
}

static OSErr create_event(uint32_t eventClass, uint32_t eventID, const ProcessSerialNumber *to, int16_t returnID,
                          AEDesc *event)
{
    AEDesc target;
    OSErr err = AECreateDesc(FOUR('p', 's', 'n', ' '), to, (int32_t)sizeof *to, &target);
    if (err)
        return err;
    err = AECreateAppleEvent(eventClass, eventID, &target, returnID, 0, event);
    (void)AEDisposeDesc(&target);
    return err;
}

/* An event of our own, which no program knows: the reply says only that it was read. */
static OSErr send_ping(const ProcessSerialNumber *to)
{
    AEDesc event, reply = {0, 0};
    OSErr err;
    ping_id = (int16_t)(ping_id >= kPingIds ? 1 : ping_id + 1);
#ifdef FP_KEEPS_EARLIER_PINGS
    ping_open = 1;
#endif
    ping_answered = 0;
    err = create_event(FOUR('S', 'd', 'H', 'p'), FOUR('p', 'i', 'n', 'g'), to, ping_id, &event);
    if (err)
        return err;
    err = AESend(&event, &reply, kQueueReply, 0, -1, 0, 0);
    (void)AEDisposeDesc(&event);
    return err;
}

#ifdef FP_KEEPS_EARLIER_PINGS
/* One more ping to the program the earlier ones went to: their replies still count. */
static inline OSErr send_ping_more(const ProcessSerialNumber *to)
{
    int open = ping_open;
    OSErr err = send_ping(to);
    ping_open = open < kPingIds ? open + 1 : open;
    return err;
}
#endif

/* The Finder's serial number. 0: not in the list, or the list cannot be read to it: an error, or a program
 * that is still being started (no low serial word: going on from it would begin at the head again). */
static int finder_psn(ProcessSerialNumber *out)
{
    ProcessSerialNumber psn = {0, 0};
    for (int n = 0; n < 128; n++) {
        ProcessInfoRec info;
        volatile uint32_t *p = (volatile uint32_t *)&info; /* volatile: keep GCC from calling memset */
        if (GetNextProcess(&psn) != 0 || psn.lo == 0)
            return 0;
        for (int i = 0; i < 15; i++)
            p[i] = 0;
        info.length = 60;
        if (GetProcessInformation(&psn, &info) == 0 && FP_SIGNATURE(info) == FOUR('M', 'A', 'C', 'S')) {
            out->hi = psn.hi;
            out->lo = psn.lo;
            return 1;
        }
    }
    return 0;
}

#endif /* COPLAND_FINDER_PING_H */
