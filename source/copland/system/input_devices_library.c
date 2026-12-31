/*
 * input_devices_library.c: the InputDevices library of Copland D11E4 (Mac OS Folder:System Libraries),
 * its 7 names. Each call is a 20-byte message to InputDevicesServer, as D11E4's library sends it.
 *
 * Additions:
 *  - when InputDevGetEvents delivers events, the power server is told that the user is active, so it can
 *    dim or idle only an unused machine;
 *  - mouse tracking, key repeat, Sticky Keys, Slow Keys and Mouse Keys are done here, on the records of
 *    every device, ADB and USB (input_filter_logic.h), from the settings of input_settings.h; the two
 *    new calls InputDevGetSettings and InputDevSetSettings read and write them;
 *  - the Mouse Keys shortcut changes those settings only, so it counts for the session: the library writes no
 *    preferences file (a later change in "Easy Access" saves the settings as they are then);
 *  - what happens by time alone (a repeat, a Slow Keys delay, a step of Mouse Keys) needs the wait for
 *    the device to end at a time of our choosing. D11E4's keyboard plug-in raises an assertion when the
 *    server's wait ends that way, so no time of ours is ever given to the server: once a connection first
 *    needs one, a task of its own does the blocking call, with no time limit, and InputDevGetEvents waits
 *    for that task (a caller's own time limit then ends with noErr and no event). Until then the caller's
 *    time limit goes to the server, as D11E4 sends it;
 *  - a slot is used again only when it was closed, its reader task has left and no call is inside it.
 *    A call that is waiting when its connection is closed returns an error when the server's call comes back:
 *    D11E4's InputDevicesServer (DoClose) does not end a pending one.
 */
#include "power_management.h"     /* the activity notice and the name of the power server's queue */
#define INPUT_SETTINGS_REGISTRY
#include "input_settings.h"

extern int32_t FixMul(int32_t a, int32_t b);                     /* FixMath */
extern int32_t FixDiv(int32_t a, int32_t b);
#define IF_FIXMUL(a, b) FixMul(a, b)
#define IF_FIXDIV(a, b) FixDiv(a, b)
#include "input_filter_logic.h"

typedef int32_t OSStatus;
typedef IsRegRef IDRegRef;                                       /* RegEntryRef, and IODeviceRef */
typedef struct IDTime { uint32_t hi, lo; } IDTime;               /* AbsoluteTime */
typedef struct IDMessage { uint32_t selector, word[4]; } IDMessage;

extern void DebugStr(const char *message);
extern void DebugAssert(uint32_t signature, uint32_t options, const char *assertion, const char *label,
                        const char *error, const char *file, int32_t line, OSStatus value);
extern OSStatus SendMessageSync(uint32_t object, uint32_t type, const void *contents, uint32_t size,
                                void *reply, uint32_t *replySize, uint32_t options, int32_t timeOut);
extern OSStatus NotifyKernelQueue(uint32_t queue, void *p1, void *p2, void *p3);
extern OSStatus CreateTask(uint32_t name, uint32_t process, const void *entry, void *parameter, void *stack,
                           uint32_t stackSize, const void *notification, uint32_t options, uint32_t *task);
extern uint32_t CurrentKernelProcessID(void);
extern OSStatus CreateKernelQueue(uint32_t options, uint32_t *queue);
extern OSStatus DeleteKernelQueue(uint32_t queue);
extern OSStatus WaitOnKernelQueue(uint32_t queue, void **p1, void **p2, void **p3, int32_t timeOut);
typedef struct IDLock { uint32_t word[2]; } IDLock;
extern OSStatus CreateLock(IDLock *lock, uint32_t options);      /* Synchronization */
extern OSStatus BeginLockedSection(IDLock *lock);
extern OSStatus EndLockedSection(IDLock *lock);
extern void     UpTime(IDTime *now);                             /* the result comes back by address */
extern uint32_t AbsoluteToTicks(uint32_t hi, uint32_t lo);

enum { kGetEvents = 1, kGetDeviceData = 2, kOpen = 3, kClose = 4 };
enum { kReportTicks = 60 };
#define ID_SIGNATURE 0x496E4476u                                 /* 'InDv' */

/* The address of a buffer, as it goes into a message (a host test gives its own). */
#ifndef ID_ADDRESS
#define ID_ADDRESS(p) ((uint32_t)(uintptr_t)(p))
#endif

enum { kForever = 0x7FFFFFFF, kConnections = 8, kStageBytes = 100, kStageWords = kStageBytes / 4 };
enum { kSettingsTicks = 15, kReaderStack = 0x2000, kSpinMost = 200 };
enum { kClosedStatus = -50 };                /* closed, and the server gave no error of its own */

/* One open device. The reader task, where there is one, fills raw[] and waits for `go`. */
typedef struct {
    uint32_t          connection, inUse;
    uint32_t          hasReader;
    volatile uint32_t ready, readerGone, closing;
    volatile OSStatus rawStatus, closeStatus;                /* closeStatus: what ended the reader's call */
    volatile uint32_t rawCount, rawMore, raw[kStageWords];
    volatile uint32_t users;                                 /* calls of InputDevGetEvents inside the slot */
    uint32_t          gone;                                  /* the error has been handed to the caller */
    uint32_t          queue, go;
    uint32_t          ended;                                 /* the device's call failed with `status` */
    OSStatus          status;
    IfConn            f;
} IdConn;

static IdConn   gConns[kConnections];
static IfShared gShared;                                         /* under gLock */
static IDLock   gLock;
static uint32_t gLockMade, gSettingsRead, gSettingsKnown;

static uint32_t gServer;                                         /* InputDevicesServer's object */
static uint32_t gPowerQueue;                                     /* 0: not found yet */
static uint32_t gLastReport = 0u - kReportTicks;                 /* so that the first event reports */
static uint32_t gEntropyQueue;                                   /* the network stack's queue; 0: not known */
static uint32_t gEntropyLook = 0u - kReportTicks;                /* tick of the last look for it */
static uint32_t gLastEntropyTick;                                /* tick of the last notice */
static int      gEntropySent;                                    /* a notice has been sent since the library started */

/* A one-word property of a registry entry; *word is meaningful only on success. */
static OSStatus id_property(const char *path, const char *name, uint32_t *word)
{
    IDRegRef entry;
    uint32_t size = sizeof *word;
    OSStatus err = RegLookupEntry(0, 0, path, &entry);
    if (err == 0)
        err = RegGetProperty(0, &entry, name, 0, word, &size);
    return err;
}

/* Every request is the same five words; reply is two words, or 0 for none. */
static OSStatus id_send(uint32_t selector, uint32_t w0, uint32_t w1, uint32_t w2, uint32_t w3, uint32_t *reply)
{
    IDMessage m = { selector, { w0, w1, w2, w3 } };
    uint32_t size = 8;
    if (gServer == 0) {
        uint32_t object = 0;
        if (id_property(":Families:family-tree:InputDev", "ObjectID", &object) == 0)
            gServer = object;
        else
            DebugAssert(ID_SIGNATURE, 0, "InputDev server", "RegLookupFailed", 0, "InputDevices", 0, 0);
    }
    return SendMessageSync(gServer, 0, &m, sizeof m, reply, &size, 0, 0x7FFFFFFF);
}

/*
 * At most one notice a second. Several of UserInputServer's tasks come through here without a lock:
 * the two words are each read and written whole, and the worst a race does is one extra notice.
 */
static void id_report_activity(void)
{
    IDTime now;
    uint32_t ticks, queue;
    UpTime(&now);
    ticks = AbsoluteToTicks(now.hi, now.lo);
    if (ticks - gLastReport < kReportTicks)                      /* unsigned: a wrap is harmless */
        return;
    gLastReport = ticks;
    queue = gPowerQueue;
    if (queue == 0) {
        /* no power server (yet), or Apple's, which publishes no queue: look again next time */
        if (id_property("PowerManagement", kPMUserActivityProperty, &queue) != 0)
            return;
        gPowerQueue = queue;
    }
    if (NotifyKernelQueue(queue, (void *)kPMUserActivityNotice, 0, 0) != 0)
        gPowerQueue = 0;                                         /* the server has been restarted */
}

/*
 * The time of an event that the DRIVER delivered, for the network stack's random data (network plan 3b). Only the time goes:
 * never a key code, a position or a device (p3 is 0). Not sent for what the filter makes up itself (key repeat, Mouse Keys): the
 * three callers are the records of the server (id_get_plain, id_hand_on, id_feed_records), not the three id_report_activity calls
 * on the output side. At most one notice a tick. The stack publishes entry "NetEntropy" with the property "Queue" only while it
 * is switched on: not found is no error and costs one look a second. A failed notice forgets the queue.
 */
static void id_report_driver_time(void)
{
    IDTime now;
    uint32_t ticks, queue;
    UpTime(&now);
    ticks = AbsoluteToTicks(now.hi, now.lo);
    if (gEntropySent && ticks == gLastEntropyTick)
        return;
    queue = gEntropyQueue;
    if (queue == 0) {
        if (ticks - gEntropyLook < kReportTicks)
            return;
        gEntropyLook = ticks;
        if (id_property("NetEntropy", "Queue", &queue) != 0 || queue == 0)
            return;
        gEntropyQueue = queue;
    }
    gLastEntropyTick = ticks;
    gEntropySent = 1;
    if (NotifyKernelQueue(queue, (void *)(uintptr_t)now.hi, (void *)(uintptr_t)now.lo, 0) != 0)
        gEntropyQueue = 0;                                       /* the stack was switched off or restarted */
}

static void id_lock_make(void)
{
    if (!gLockMade && CreateLock(&gLock, 0) == 0) {
        if_shared_reset(&gShared);
        gLockMade = 1;
    }
}

static void id_lock(void)
{
    (void)BeginLockedSection(&gLock);
}

static void id_unlock(void)
{
    (void)EndLockedSection(&gLock);
}

static void id_now(IfTime *t)
{
    IDTime now;
    UpTime(&now);
    t->hi = now.hi;
    t->lo = now.lo;
    t->ticks = AbsoluteToTicks(now.hi, now.lo);
}

static void id_adopt(const InputSettings *s)
{
    id_lock();
    is_copy(&gShared.set, s);
    id_unlock();
}

/* The panels are other programs: the property is the only way they reach us. Read while there is input. */
static void id_refresh(const IfTime *t)
{
    InputSettings s;
    if (gSettingsKnown && t->ticks - gSettingsRead < kSettingsTicks)
        return;
    gSettingsRead = t->ticks;
    if (is_read(&s) == 0) {
        gSettingsKnown = 1;
        id_adopt(&s);
    }
}

/* The Mouse Keys shortcut was struck. */
static void id_toggle_mouse_keys(void)
{
    InputSettings s;
    if (is_read(&s) != 0)
        return;
    s.mouseKeysOn = (uint16_t)!s.mouseKeysOn;
    (void)is_write(&s);
    id_adopt(&s);
}

/* The open slot of a connection, or else a closed one that still owes its caller something. */
static IdConn *id_find(uint32_t connection)
{
    IdConn *closed = 0;
    uint32_t i;
    for (i = 0; i < kConnections; i++) {
        IdConn *c = &gConns[i];
        if (!c->inUse || c->gone || c->connection != connection)
            continue;
        if (!c->closing)
            return c;
        closed = c;
    }
    return closed;
}

static void id_register(uint32_t connection)
{
    uint32_t i;
    id_lock();
    for (i = 0; i < kConnections; i++) {
        IdConn *c = &gConns[i];
        if (c->inUse && !(c->closing && c->users == 0 && (!c->hasReader || c->readerGone)))
            continue;
        c->connection = connection;
        c->inUse = 1;
        c->hasReader = 0;
        c->ready = c->readerGone = c->closing = 0;
        c->closeStatus = 0;
        c->users = 0;
        c->gone = 0;
        c->ended = 0;
        c->status = 0;
        if_conn_reset(&c->f);
        break;
    }
    id_unlock();
}

/* The connection is closed: a reader task waiting to go on is told. */
static void id_drop(IdConn *c)
{
    c->closing = 1;
    if (c->hasReader)
        (void)NotifyKernelQueue(c->go, 0, 0, 0);
}

/* The device is gone or its call failed: nothing may stay held. */
static void id_end(IdConn *c, OSStatus status)
{
    IfTime t;
    id_now(&t);
    id_lock();
    c->f.repeatCode = -1;
    c->f.slowCount = 0;
    c->f.mkDirections = 0;
    if (c->f.mkButton) {
        c->f.mkButton = 0;
        if_button_out(&c->f, 0, &t);
    }
    if_release_latched(&gShared, &c->f, 1, &t);
    c->ended = 1;
    c->status = status;
    id_unlock();
}

/* The records the server delivered, through the filter. */
static void id_feed_records(IdConn *c, const uint32_t *stage, uint32_t count)
{
    IfTime t;
    uint32_t at = 0, i;
    int toggle = 0;
    if (count != 0)
        id_report_driver_time();
    id_now(&t);
    id_refresh(&t);
    id_lock();
    if_settle(&gShared, &c->f, &t);
    for (i = 0; i < count; i++) {
        toggle |= if_feed(&gShared, &c->f, stage + at / 4u, &t);
        at += stage[at / 4u];
    }
    id_unlock();
    if (toggle)
        id_toggle_mouse_keys();
}

static void id_poll(IdConn *c)
{
    IfTime t;
    id_now(&t);
    id_lock();
    if_settle(&gShared, &c->f, &t);
    if_poll(&gShared, &c->f, &t);
    id_unlock();
}

static void id_reader(void *parameter)
{
    IdConn *c = (IdConn *)parameter;
    uint32_t stage[kStageWords], queue;
    for (;;) {
        uint32_t reply[2] = { 0, 0 };
        void *p1, *p2, *p3;
        uint32_t i;
        OSStatus err = id_send(kGetEvents, c->connection, (uint32_t)kForever, kStageBytes,
                               ID_ADDRESS(stage), reply);
        if (c->closing) {
            c->closeStatus = err;
            break;
        }
        for (i = 0; i < kStageWords; i++)
            c->raw[i] = stage[i];
        c->rawCount = err ? 0 : reply[0];
        c->rawMore = err ? 0 : reply[1];
        c->rawStatus = err;
        c->ready = 1;
        (void)NotifyKernelQueue(c->queue, 0, 0, 0);
        if (err)
            break;
        if (WaitOnKernelQueue(c->go, &p1, &p2, &p3, kForever) != 0 || c->closing)
            break;
    }
    /* whoever waits for this task must not wait for ever; the queue is read before the slot can be reused */
    queue = c->queue;
    c->readerGone = 1;
    (void)NotifyKernelQueue(queue, 0, 0, 0);
}

/* CreateTask takes a transition vector: the loader makes one for this writable pointer. */
void (*id_reader_entry)(void *) = id_reader;

static int id_start_reader(IdConn *c)
{
    uint32_t task = 0;
    if (c->queue)
        (void)DeleteKernelQueue(c->queue);                      /* no old notice is left in it */
    if (c->go)
        (void)DeleteKernelQueue(c->go);
    c->queue = c->go = 0;
    if (CreateKernelQueue(0, &c->queue) != 0 || CreateKernelQueue(0, &c->go) != 0)
        return 0;
    c->ready = c->readerGone = 0;
    c->hasReader = 1;
    if (CreateTask(0x696E7072u /* 'inpr' */, CurrentKernelProcessID(), (const void *)(uintptr_t)id_reader_entry,
                   c, 0, kReaderStack, 0, 0, &task) != 0) {
        c->hasReader = 0;
        return 0;
    }
    return 1;
}

OSStatus InputDevGetDeviceData(uint32_t requestCount, uint32_t *totalCount, void *deviceData)
{
    uint32_t reply[2] = { 0, 0 };
    if (deviceData == 0) {
        DebugAssert(ID_SIGNATURE, 0, "deviceData != 0", "BadParms", 0, "InputDevices", 0, 0);
        return -50;                                              /* paramErr */
    }
    id_lock_make();                  /* UserInputServer calls this before it starts its device tasks */
    /* the server fills deviceData in place; D11E4 ignores a failed send here */
    (void)id_send(kGetDeviceData, requestCount, (uint32_t)(uintptr_t)deviceData, 0, 0, reply);
    if (totalCount)
        *totalCount = reply[0];
    return 0;
}

OSStatus InputDevOpen(const IDRegRef *ref, uint32_t *connection)
{
    uint32_t reply[2] = { 0, 0 };
    OSStatus err = id_send(kOpen, ref->word[0], ref->word[1], ref->word[2], ref->word[3], reply);
    *connection = reply[0];
    if (err == 0) {
        id_lock_make();
        if (gLockMade)
            id_register(reply[0]);
    }
    return err;
}

OSStatus InputDevClose(uint32_t connection)
{
    IdConn *c = id_find(connection);
    if (c)
        id_drop(c);
    return id_send(kClose, connection, 0, 0, 0, 0);
}

/* A call for a connection that the filter does not know: as D11E4 sends it. */
static OSStatus id_get_plain(uint32_t connection, int32_t timeOut, uint32_t bufferSize, void *events,
                             uint32_t *count, uint32_t *additionalSize)
{
    uint32_t reply[2] = { 0, 0 };
    /* timeOut is for the server to wait on; the send itself waits for ever */
    OSStatus err = id_send(kGetEvents, connection, (uint32_t)timeOut, bufferSize,
                           ID_ADDRESS(events), reply);
    *count = reply[0];
    *additionalSize = reply[1];
    if (err == 0 && reply[0] != 0) {
        id_report_activity();
        id_report_driver_time();
    }
    return err;
}

/* A batch the filter cannot read is not ours to judge: it goes on as it is. */
static OSStatus id_hand_on(const uint32_t *stage, uint32_t cap, uint32_t got, uint32_t more, void *events,
                           uint32_t *count, uint32_t *additionalSize)
{
    uint32_t i;
    for (i = 0; i < cap / 4u; i++)
        ((uint32_t *)events)[i] = stage[i];
    *count = got;
    *additionalSize = more;
    id_report_activity();
    id_report_driver_time();
    return 0;
}

/* InputDevGetEvents for a slot of the filter. */
static OSStatus id_get_filtered(IdConn *c, uint32_t connection, int32_t timeOut, uint32_t bufferSize,
                                void *events, uint32_t *count, uint32_t *additionalSize)
{
    uint32_t spins = 0, spinTick = 0;

    for (;;) {
        IfTime t;
        uint32_t n, rest, due = 0;
        int has;

        id_now(&t);
        id_refresh(&t);
        id_lock();
        if_settle(&gShared, &c->f, &t);
        n = if_take(&c->f, events, bufferSize, &rest);
        has = if_next_deadline(&c->f, &due);
        id_unlock();
        if (n != 0) {
            *count = n;
            *additionalSize = rest;
            id_report_activity();
            return 0;
        }
        if (c->ended) {
            OSStatus status = c->status;
            c->gone = 1;
            id_drop(c);
            *count = 0;
            *additionalSize = 0;
            return status;
        }

        /* closed by another task, or the reader left without a word of the device: nothing stays held */
        if (c->closing || (c->hasReader && c->readerGone && !c->ready)) {
            id_end(c, c->closeStatus ? c->closeStatus : kClosedStatus);
            continue;
        }

        if (c->hasReader) {
            if (!c->ready) {
                void *p1, *p2, *p3;
                int32_t wait = timeOut;
                int finite = 0;
                OSStatus err;
                if (has) {
                    int32_t left = (int32_t)(due - t.ticks), ms;
                    if (left <= 0) {
                        id_poll(c);
                        continue;
                    }
                    ms = left * 1000 / 60 + 1;                  /* a positive duration is milliseconds */
                    if (ms < timeOut) {
                        wait = ms;
                        finite = 1;
                    }
                }
                err = WaitOnKernelQueue(c->queue, &p1, &p2, &p3, wait);
                if (c->closing || (c->readerGone && !c->ready))
                    continue;
                if (!c->ready) {
                    if (err != 0) {
                        if (!finite) {
                            *count = 0;
                            *additionalSize = 0;
                            /* the caller's own time ran out: no event */
                            return timeOut == kForever ? err : 0;
                        }
                        /* a queue that fails at once and for ever must not spin */
                        id_now(&t);
                        spins = t.ticks == spinTick ? spins + 1 : 0;
                        spinTick = t.ticks;
                        if (spins > kSpinMost) {
                            *count = 0;
                            *additionalSize = 0;
                            return err;
                        }
                    }
                    id_poll(c);
                    continue;
                }
            }
            {
                uint32_t stage[kStageWords], got, more, i;
                OSStatus status = c->rawStatus;
                got = c->rawCount;
                more = c->rawMore;
                for (i = 0; i < kStageWords; i++)
                    stage[i] = c->raw[i];
                c->ready = 0;
                if (status != 0) {
                    id_end(c, status);
                    continue;
                }
                (void)NotifyKernelQueue(c->go, 0, 0, 0);
                if (got != 0) {
                    if (!if_well_formed(stage, kStageBytes, got))
                        return id_hand_on(stage, bufferSize < kStageBytes ? bufferSize : kStageBytes, got,
                                          more, events, count, additionalSize);
                    id_feed_records(c, stage, got);
                }
                id_poll(c);
            }
        } else {
            uint32_t stage[kStageWords], reply[2] = { 0, 0 }, cap;
            OSStatus status;

            if (has) {                       /* from now on something happens by time alone */
                if (!id_start_reader(c)) {
                    DebugAssert(ID_SIGNATURE, 0, "reader task", "NoTask", 0, "InputDevices", 0, 0);
                    c->gone = 1;             /* this device goes on without the filter */
                    id_drop(c);
                    return id_get_plain(connection, timeOut, bufferSize, events, count, additionalSize);
                }
                continue;
            }
            cap = bufferSize < kStageBytes ? bufferSize : kStageBytes;
            status = id_send(kGetEvents, connection, (uint32_t)timeOut, cap, ID_ADDRESS(stage), reply);
            if (status != 0) {
                id_end(c, status);
                continue;
            }
            if (reply[0] == 0) {
                *count = 0;
                *additionalSize = reply[1];
                return 0;
            }
            if (!if_well_formed(stage, cap, reply[0]))
                return id_hand_on(stage, cap, reply[0], reply[1], events, count, additionalSize);
            id_feed_records(c, stage, reply[0]);
        }
    }
}

OSStatus InputDevGetEvents(uint32_t connection, int32_t timeOut, uint32_t bufferSize, void *events,
                           uint32_t *count, uint32_t *additionalSize)
{
    IdConn *c = 0;
    OSStatus status;

    if (gLockMade && bufferSize >= kIfMotionBytes) {
        id_lock();
        c = id_find(connection);
        if (c)
            c->users++;
        id_unlock();
    }
    if (c == 0)
        return id_get_plain(connection, timeOut, bufferSize, events, count, additionalSize);
    status = id_get_filtered(c, connection, timeOut, bufferSize, events, count, additionalSize);
    id_lock();
    c->users--;
    id_unlock();
    return status;
}

OSStatus InputDevGetSettings(InputSettings *out)
{
    return out ? is_read(out) : -50;
}

OSStatus InputDevSetSettings(const InputSettings *in)
{
    return in ? is_write(in) : -50;
}

/* D11E4 never implemented these three. */
static OSStatus id_unimplemented(void)
{
    DebugStr("\033InputDevices: unimplemented");                 /* Pascal string */
    return -1;
}

OSStatus InputDevGetElements(const IDRegRef *ref, uint32_t bufferSize, void *elements, uint32_t *count,
                             uint32_t *additionalSize)
{
    (void)ref; (void)bufferSize; (void)elements; (void)count; (void)additionalSize;
    return id_unimplemented();
}

OSStatus InputDevSetElements(const IDRegRef *ref, void *elements, uint32_t count)
{
    (void)ref; (void)elements; (void)count;
    return id_unimplemented();
}

OSStatus InputDevSetActiveClient(uint32_t connection, uint32_t client)
{
    (void)connection; (void)client;
    return id_unimplemented();
}
