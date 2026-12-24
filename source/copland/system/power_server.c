/*
 * power_server.c: PowerServer, the power management family of Copland D11E4
 * (Mac OS Folder:Hardware Support:PowerServer). A small replacement for D11E4's server.
 *
 * The same as D11E4's: the port, the "PowerManagement" registry entry with its "call-me" object, request
 * selectors 0..11 with their message layout and result codes, the usage-count, state-change and notice
 * messages to families, the order of notices around a state change, and the platform plug-in.
 *
 * New: the settings (selectors 0x100..0x103), a display that is dimmed after a time without user
 * activity, disk usage counts that are asked for only while a disk time is set, a disk that is rested
 * when its count stays the same for that time and woken before a restart or shutdown, light sleep, and
 * the "user-activity" queue ID in the registry entry.
 *
 * Light sleep is "the whole machine sleeps" for desktop Macs: every display goes to its lowest state and
 * every disk rests, everything else goes on, and no processor state is changed. It begins after the idle
 * time or with PMEnterIdleState, and activity ends it.
 *
 * Not carried over: D11E4's power domains. Its only domain plug-ins accept one level, "off", and do
 * nothing with it, so this server leaves them unloaded.
 *
 * One task does everything from one kernel queue (messages, replies, three timers), so there are no locks.
 */
#include "power_management.h"

/* ---- kernel and library declarations (8-byte times are passed and returned by address) ------------ */
typedef struct PMTime { uint32_t hi, lo; } PMTime;

typedef struct PMNotification {          /* KernelNotification */
    uint32_t eventGroup, eventMask, swi, queue;
    void    *p1, *p2;
} PMNotification;

typedef struct PMControlBlock {          /* MessageControlBlock */
    uint32_t message, addressSpace, sendingKernelProcess, sendingTask;
    void    *refcon;
    uint32_t options, theType;
    void    *contents;
    uint32_t contentsSize;
    void    *replyBuffer;
    uint32_t replyBufferSize;
    PMStatus currentStatus;
    uint32_t reserved[4];
} PMControlBlock;

typedef struct PMDevNMessage {           /* DevNMessage */
    uint32_t adminMessageType, subMessageType, serviceCategory, event;
    const PMRegRef *device;
    void    *parm;
    uint32_t notRef, returnPermission;
} PMDevNMessage;

extern void     DebugAssert(uint32_t signature, uint32_t options, const char *assertion, const char *label,
                            const char *error, const char *file, int32_t line, void *value);
extern void     AMPGetMessageType(void *contents, uint32_t *type);
extern void     AMPSetMessageType(void *contents, uint32_t type);
extern PMStatus CreatePort(uint32_t options, uint32_t *port);
extern PMStatus DeletePort(uint32_t port);
extern PMStatus CreateObject(uint32_t port, void *refcon, uint32_t options, PMObjectID *object);
extern PMStatus CreateKernelQueue(uint32_t options, uint32_t *queue);
extern PMStatus WaitOnKernelQueue(uint32_t queue, void **p1, void **p2, void **p3, int32_t timeOut);
extern PMStatus ReceiveMessageAsync(uint32_t port, uint32_t types, PMControlBlock *mcb, void *buffer,
                                    uint32_t size, uint32_t options, const PMNotification *notification,
                                    uint32_t *receiveID);
extern PMStatus ReplyToMessage(uint32_t message, PMStatus status, const void *reply, uint32_t replySize);
extern PMStatus ReplyToMessageAndReceive(uint32_t message, PMStatus status, const void *reply,
                                         uint32_t replySize, uint32_t port, uint32_t types,
                                         PMControlBlock *mcb, void *buffer, uint32_t size, uint32_t options,
                                         int32_t timeOut);
extern PMStatus SendMessageSync(PMObjectID object, uint32_t type, const void *contents, uint32_t size,
                                void *reply, uint32_t *replySize, uint32_t options, int32_t timeOut);
extern PMStatus SendMessageAsync(PMObjectID object, uint32_t type, const void *contents, uint32_t size,
                                 void *reply, uint32_t replyBufferSize, uint32_t options,
                                 const PMNotification *notification, uint32_t *replySize, uint32_t *message);
extern PMStatus CreateTask(uint32_t name, uint32_t process, const void *entry, void *parameter, void *stack,
                           uint32_t stackSize, const void *notification, uint32_t options, uint32_t *task);
extern uint32_t CurrentKernelProcessID(void);
extern PMStatus SetTimer(const PMTime *when, const PMNotification *notification, uint32_t options,
                         uint32_t *timer);
extern PMStatus CancelTimer(uint32_t timer, PMTime *remaining);
extern void     BlockZero(void *dest, int32_t count);
/* 8-byte results come back through a hidden first argument, and MrC passes an 8-byte argument in two
 * registers, so both are declared the way they are called. */
extern void     UpTime(PMTime *now);
extern void     AddDurationToAbsolute(PMTime *result, int32_t duration, uint32_t hi, uint32_t lo);
extern uint32_t AbsoluteToTicks(uint32_t hi, uint32_t lo);
extern PMStatus RegCreateEntry(uint32_t txn, const PMRegRef *parent, const char *path, uint32_t options,
                               PMRegRef *entry);
extern PMStatus RegCreateProperty(uint32_t txn, const PMRegRef *entry, const char *name, const void *value,
                                  uint32_t size, uint32_t options, void *instance);
extern uint8_t  RegEntryRefIsEqual(const PMRegRef *a, const PMRegRef *b);
extern PMStatus RegGetPropertySize(uint32_t txn, const PMRegRef *entry, const char *name, uint32_t instance,
                                   uint32_t *size);
extern PMStatus RegGetProperty(uint32_t txn, const PMRegRef *entry, const char *name, uint32_t instance,
                               void *value, uint32_t *size);
extern PMStatus DevNRegisterInterestIn(uint32_t family, uint32_t count, const uint32_t *events,
                                       PMObjectID adminObject, uint32_t *registration, void *parm);
extern uint32_t DFMReportInitStatus(uint32_t category, uint32_t status);
extern PMStatus CFragPrepareFragment(void *locator, const unsigned char *name, uint32_t flags, void *context,
                                     uint32_t *connection, void **mainAddr, void *errName, void *extra);
extern void    *PoolAllocateDefault(uint32_t size, uint8_t clear);
extern PMStatus PoolDeallocate(void *address);

/* A reference given to a client is the address of the record. The host test overrides this. */
#ifndef PM_REF
#define PM_REF(p) ((uint32_t)(uintptr_t)(p))
#endif

/* Call the platform plug-in's routine (a CFM transition vector) with two arguments. */
PMStatus PMCallPlatform(const void *tv, uint32_t a, uint32_t b);
#ifndef PM_HOST_TEST
__asm__(
    "    .text\n"
    "    .align 2\n"
    "    .globl PMCallPlatform\n"
    "    .type PMCallPlatform,@function\n"
    "PMCallPlatform:\n"
    "    mflr  0\n"
    "    stwu  1,-64(1)\n"
    "    stw   0,56(1)\n"
    "    stw   2,20(1)\n"
    "    mr    12,3\n"
    "    mr    3,4\n"
    "    mr    4,5\n"
    "    lwz   0,0(12)\n"
    "    lwz   2,4(12)\n"
    "    mtctr 0\n"
    "    bctrl\n"
    "    lwz   2,20(1)\n"
    "    lwz   0,56(1)\n"
    "    addi  1,1,64\n"
    "    mtlr  0\n"
    "    blr\n"
    "    .size PMCallPlatform,.-PMCallPlatform\n");
#endif

/* ---- data ---------------------------------------------------------------------------------------- */
#define PM_FOURCC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))
#define PM_FOREVER   0x7FFFFFFF
#define PM_FAMILY    PM_FOURCC('p', 'g', 'm', 't')
#define PM_POLL_MS   10000
#define PM_MAX_TABLE 4096u
#define PM_WAKE_HOLD_MS 2000     /* after a sleep request: the mouse button that chose it is still coming up */

enum { PM_MONITORED = 1, PM_MANAGED = 2, PM_POLLABLE = 4, PM_PENDING = 8, PM_RESTING = 16, PM_DIMMED = 32,
       PM_DISPLAY = 64,
       PM_SLOW = 128 };   /* asleep: this disk rests only after a minute of quiet, not after one poll */

typedef struct PMNotifyee {
    struct PMNotifyee *next;
    PMObjectID         object;
    uint32_t           refCon, flags;
} PMNotifyee;

typedef struct PMDevice {
    struct PMDevice     *next;
    PMRegRef             entry;
    PMObjectID           monitorObject, managerObject;
    uint32_t             monitorRefCon, managerRefCon;
    PMDeviceDescription *table;
    PMDeviceState       *current;
    PMNotifyee          *notifyees;
    int32_t              disabled;
    uint32_t             bits;
    uint32_t             previousCount, count;
    uint32_t             idlePolls;      /* polls in a row that found the usage count unchanged */
    PMFamilyMessage      usage;          /* stays valid while the asynchronous request is out */
} PMDevice;

typedef struct PMTimer { uint32_t id, generation; uint32_t armed; PMTime due; } PMTimer;

enum { PM_EV_ADMIN = 1, PM_EV_API, PM_EV_OTHER, PM_EV_USAGE, PM_EV_POLL, PM_EV_DISPLAY, PM_EV_IDLE = 8 };
typedef char pm_event_tags_check[(uint32_t)PM_EV_DISPLAY < (uint32_t)kPMUserActivityNotice &&
                                 (uint32_t)PM_EV_IDLE > (uint32_t)kPMUserActivityNotice ? 1 : -1]; /* must not collide */

typedef struct PMReceiver {
    uint32_t       event, types;
    void          *buffer;
    uint32_t       size, id;
    PMControlBlock mcb;
} PMReceiver;

static struct {
    uint32_t     port, queue;
    PMDevice    *devices;
    const uint32_t *platform;            /* PMPlatformPlugin: version, 3 reserved, 4 routines */
    uint32_t     settings[kPMSettingCount];
    PMTime       lastActivity[kPMActivityKinds];
    PMTime       periodStart;            /* the display time counts from here */
    PMTime       idleStart;              /* the idle time counts from here */
    PMTime       holdUntil;              /* asleep: activity before this does not wake */
    PMTimer      poll, display, idle;
    PMReceiver   admin, api, other;
    PMAPIMessage apiBuffer;
    int          halting;                /* a restart or shutdown has been asked for: no more rest */
    int          asleep;                 /* light sleep */
} g;

/* TheFamilyDescription: signature, version 0, low-level family, 'pgmt' 1.0.0, load option 4, name. */
const uint32_t TheFamilyDescription[29] = {
    PM_FOURCC('f', 'd', 'e', 's'), 0, 1, PM_FAMILY, 0x01000000u, 0, 4,
    PM_FOURCC(11, 'P', 'o', 'w'), PM_FOURCC('e', 'r', 'S', 'e'), PM_FOURCC('r', 'v', 'e', 'r')
};

static const char kPMNodeName[] = "PowerManagement";

static void pm_assert(const char *text, int32_t line)
{
    DebugAssert(PM_FOURCC('p', 'o', 'w', 'r'), 0, text, 0, 0, "power_server.c", line, 0);
}
#define PM_ASSERT_FAILED(text) pm_assert(text, __LINE__)

/* ---- time and timers ----------------------------------------------------------------------------- */
static int pm_before(PMTime a, PMTime b)
{
    return a.hi < b.hi || (a.hi == b.hi && a.lo < b.lo);
}

static void pm_disarm(PMTimer *t)
{
    PMTime remaining;
    if (t->armed) {
        t->armed = 0;
        (void)CancelTimer(t->id, &remaining);
    }
    t->generation++;                     /* a notification already queued is now stale */
}

static void pm_arm(PMTimer *t, PMTime due, uint32_t event)
{
    PMNotification n;
    pm_disarm(t);
    BlockZero(&n, sizeof n);
    n.queue = g.queue;
    n.p1 = (void *)(uintptr_t)event;
    n.p2 = (void *)(uintptr_t)t->generation;
    t->due = due;
    if (SetTimer(&due, &n, 0, &t->id) == 0)
        t->armed = 1;
    else
        PM_ASSERT_FAILED("SetTimer failed");
}

/* ---- messages to families ------------------------------------------------------------------------ */
/* An error from the other end is an answer, not a fault: a video plug-in may offer only some states. */
static PMStatus pm_tell(PMObjectID object, uint32_t code, uint32_t refCon, uint32_t data)
{
    PMFamilyMessage m;
    m.ampReserved = 0;
    m.messageCode = code;
    m.refCon = refCon;
    m.data = data;
    AMPSetMessageType(&m, kPMAMPPowerMessage);
    return SendMessageSync(object, kPMAMPMessageType, &m, sizeof m, 0, 0, 0, PM_FOREVER);
}

static void pm_notify(const PMDevice *d, uint32_t phase)
{
    const PMNotifyee *n;
    for (n = d->notifyees; n; n = n->next)
        if (n->flags & phase)
            (void)pm_tell(n->object, kPMNotifyStateChangeMessage, n->refCon, n->flags & phase);
}

/* The state with the largest consumption below the given one, or 0. */
static PMDeviceState *pm_below(const PMDevice *d, uint32_t consumption)
{
    PMDeviceState *best = 0;
    uint32_t i;
    for (i = 0; i < d->table->numberOfStates; i++) {
        PMDeviceState *s = &d->table->states[i];
        if (s->relativeConsumption < consumption &&
            (!best || s->relativeConsumption > best->relativeConsumption))
            best = s;
    }
    return best;
}

/* The lowest state below the current one that lies above `after` (0: the lowest of all), or 0. */
static PMDeviceState *pm_upward(const PMDevice *d, const PMDeviceState *after)
{
    PMDeviceState *best = 0;
    uint32_t i;
    for (i = 0; i < d->table->numberOfStates; i++) {
        PMDeviceState *s = &d->table->states[i];
        if (s->relativeConsumption < d->current->relativeConsumption &&
            (!after || s->relativeConsumption > after->relativeConsumption) &&
            (!best || s->relativeConsumption < best->relativeConsumption))
            best = s;
    }
    return best;
}

/* Notices before, the change, notices after. A refused state is followed at once by the next one below
 * it (step > 0) or above it (step < 0, from pm_upward); the notices are sent once around all the
 * attempts. True if a state was accepted. */
static int pm_change_state(PMDevice *d, PMDeviceState *state, int step)
{
    int accepted = 0;
    pm_notify(d, kPMNotifyBeforeMask);
    while (state && !accepted) {
        accepted = pm_tell(d->managerObject, kPMChangeDeviceStateMessage, d->managerRefCon, state->id) == 0;
        if (accepted)
            d->current = state;
        else
            state = step > 0 ? pm_below(d, state->relativeConsumption)
                             : step < 0 ? pm_upward(d, state) : 0;
    }
    pm_notify(d, kPMNotifyAfterMask);
    return accepted;
}

/* The highest state, or 0 if the device is in it or has none. */
static PMDeviceState *pm_highest(const PMDevice *d)
{
    uint32_t i;
    if (d->current && !(d->current->flags & kPMDeviceHighestFlag))
        for (i = 0; i < d->table->numberOfStates; i++)
            if (d->table->states[i].flags & kPMDeviceHighestFlag)
                return &d->table->states[i];
    return 0;
}

/* ---- display dimming ------------------------------------------------------------------------------ */
static int pm_dimming_on(void)
{
    return g.settings[kPMSettingDisplaySeconds] != 0 && !g.settings[kPMSettingDimmingDisabled];
}

/* The next state down for a display that may be dimmed. */
static PMDeviceState *pm_dim_step(const PMDevice *d)
{
    if (!(d->bits & PM_DISPLAY) || d->disabled != 0 || !d->current)
        return 0;
    return pm_below(d, d->current->relativeConsumption);
}

static PMTime pm_dim_due(void)
{
    PMTime due;
    AddDurationToAbsolute(&due, (int32_t)(g.settings[kPMSettingDisplaySeconds] * 1000u),
                          g.periodStart.hi, g.periodStart.lo);
    return due;
}

static void pm_display_schedule(void)
{
    const PMDevice *d;
    if (!g.asleep && pm_dimming_on())
        for (d = g.devices; d; d = d->next)
            if (pm_dim_step(d)) {
                PMTime due = pm_dim_due();
                if (!g.display.armed || pm_before(due, g.display.due))
                    pm_arm(&g.display, due, PM_EV_DISPLAY);
                return;
            }
    pm_disarm(&g.display);
}

static void pm_display_expired(void)
{
    PMTime now;
    PMDevice *d;
    if (!pm_dimming_on())
        return;
    UpTime(&now);
    if (pm_before(now, pm_dim_due())) {  /* there was activity since the timer was set */
        pm_display_schedule();
        return;
    }
    for (d = g.devices; d; d = d->next) {
        PMDeviceState *s = pm_dim_step(d);
        if (s && pm_change_state(d, s, 1))
            d->bits |= PM_DIMMED;
    }
    UpTime(&g.periodStart);
    pm_display_schedule();
}

/* Back to the highest state. A refusal leaves the device marked, so that it is tried again. */
static void pm_wake(PMDevice *d)
{
    PMDeviceState *s = pm_highest(d);
    if (!s || pm_change_state(d, s, 0))
        d->bits &= ~(uint32_t)(PM_DIMMED | PM_RESTING);
}

static void pm_restore_displays(void)
{
    PMDevice *d;
    for (d = g.devices; d; d = d->next)
        if (d->bits & PM_DIMMED) {
            pm_disarm(&g.display);       /* so that the next schedule arms a full period */
            pm_wake(d);
        }
}

/* Start a new display period and set or clear the timer to suit. */
static void pm_display_restart(void)
{
    UpTime(&g.periodStart);
    pm_display_schedule();
}

/* ---- disk usage counts ---------------------------------------------------------------------------- */
static int pm_polled(const PMDevice *d)
{
    return (d->bits & (PM_MONITORED | PM_POLLABLE)) == (PM_MONITORED | PM_POLLABLE);
}

static void pm_poll_schedule(void)
{
    PMDevice *d;
    if ((g.asleep || g.settings[kPMSettingDiskSeconds] != 0) && !g.settings[kPMSettingSpindownDisabled])
        for (d = g.devices; d; d = d->next)
            if (pm_polled(d)) {
                if (!g.poll.armed) {
                    PMTime now, due;
                    UpTime(&now);
                    AddDurationToAbsolute(&due, PM_POLL_MS, now.hi, now.lo);
                    pm_arm(&g.poll, due, PM_EV_POLL);
                }
                return;
            }
    pm_disarm(&g.poll);
    for (d = g.devices; d; d = d->next)
        d->idlePolls = 0;
}

static void pm_poll_expired(void)
{
    PMDevice *d;
    for (d = g.devices; d; d = d->next) {
        PMNotification n;
        uint32_t message;
        if (!pm_polled(d) || (d->bits & PM_PENDING))
            continue;
        d->previousCount = d->count;
        d->usage.messageCode = kPMRetrieveUsageCountMessage;
        d->usage.refCon = d->monitorRefCon;
        AMPSetMessageType(&d->usage, kPMAMPPowerMessage);
        BlockZero(&n, sizeof n);
        n.queue = g.queue;
        n.p1 = (void *)(uintptr_t)PM_EV_USAGE;
        n.p2 = d;
        if (SendMessageAsync(d->monitorObject, kPMAMPMessageType, &d->usage, sizeof d->usage, &d->count, 4, 0,
                             &n, 0, &message) == 0)
            d->bits |= PM_PENDING;
        else
            PM_ASSERT_FAILED("usage request failed");
    }
    pm_poll_schedule();
}

/* ---- light sleep ---------------------------------------------------------------------------------- */
/* The idle time acts only with the kind "sleep". A shutdown after an idle time is stored and never done:
 * it would lose open documents. */
static int pm_idle_on(void)
{
    return g.settings[kPMSettingIdleSeconds] != 0 && g.settings[kPMSettingIdleKind] == kPMIdleStateKindSleep &&
           !g.settings[kPMSettingAutoSleepDisabled] && !g.halting && !g.asleep;
}

static PMTime pm_idle_due(void)
{
    PMTime due;
    AddDurationToAbsolute(&due, (int32_t)(g.settings[kPMSettingIdleSeconds] * 1000u),
                          g.idleStart.hi, g.idleStart.lo);
    return due;
}

static void pm_idle_schedule(void)
{
    if (pm_idle_on()) {
        PMTime due = pm_idle_due();
        if (!g.idle.armed || pm_before(due, g.idle.due))
            pm_arm(&g.idle, due, PM_EV_IDLE);
    } else {
        pm_disarm(&g.idle);
    }
}

/* Every display to its lowest state at once, whatever the display time says, and the disks are polled
 * even without a disk time. Activity before holdMs have passed does not wake. */
static void pm_sleep(int32_t holdMs)
{
    PMTime now;
    PMDevice *d;
    UpTime(&now);
    AddDurationToAbsolute(&g.holdUntil, holdMs, now.hi, now.lo);
    g.asleep = 1;
    pm_disarm(&g.idle);
    pm_disarm(&g.display);
    for (d = g.devices; d; d = d->next) {
        d->idlePolls = 0;
        d->bits &= ~(uint32_t)PM_SLOW;
        /* Resting under a disk time: the mark is true, so a start from now on is a start in the sleep.
         * Without one the disk was not watched, and the first poll may still find an older start. */
        if ((d->bits & PM_RESTING) && g.settings[kPMSettingDiskSeconds] != 0)
            d->bits |= PM_SLOW;
        if ((d->bits & PM_DISPLAY) && d->disabled == 0 && d->current) {
            PMDeviceState *s = pm_upward(d, 0);
            if (s && pm_change_state(d, s, -1))
                d->bits |= PM_DIMMED;
        }
    }
    pm_poll_schedule();
}

/* The disks go back to the disk time; none is started. The caller restores the displays. */
static void pm_end_sleep(void)
{
    PMDevice *d;
    g.asleep = 0;
    for (d = g.devices; d; d = d->next)
        d->idlePolls = 0;
    pm_poll_schedule();
    UpTime(&g.idleStart);
    pm_idle_schedule();
}

static void pm_idle_expired(void)
{
    PMTime now;
    if (!pm_idle_on())
        return;
    UpTime(&now);
    if (pm_before(now, pm_idle_due()))   /* there was activity since the timer was set */
        pm_idle_schedule();
    else
        pm_sleep(0);
}

/* Activity of one System 7 kind. Runs about once a second while the Mac is in use: unless a display is
 * dimmed or the Mac asleep it makes no timer call and sends nothing (an armed timer notices the later
 * period when it fires). */
static void pm_user_activity(uint32_t kind)
{
    UpTime(&g.lastActivity[kind]);
    if (kind == kPMOverallActivity || kind == kPMUserActivity) {
        g.periodStart = g.idleStart = g.lastActivity[kind];
        if (g.asleep) {
            if (pm_before(g.lastActivity[kind], g.holdUntil))
                return;
            pm_end_sleep();
        }
        pm_restore_displays();
        pm_display_schedule();
    }
}

/* ---- device records ------------------------------------------------------------------------------- */
static PMDevice *pm_find(const PMRegRef *entry)
{
    PMDevice *d;
    for (d = g.devices; d; d = d->next)
        if (RegEntryRefIsEqual(entry, &d->entry))
            return d;
    return 0;
}

static PMDevice *pm_from_ref(uint32_t ref)
{
    PMDevice *d;
    for (d = g.devices; d; d = d->next)
        if (PM_REF(d) == ref)
            return d;
    return 0;
}

static PMDevice *pm_find_or_create(const PMRegRef *entry)
{
    PMDevice *d = pm_find(entry), **link;
    uint32_t i, size;
    if (d)
        return d;
    d = (PMDevice *)PoolAllocateDefault(sizeof *d, 1);
    if (!d) {
        PM_ASSERT_FAILED("alloc_dev");
        return 0;
    }
    for (i = 0; i < 4; i++)
        d->entry.word[i] = entry->word[i];
    /* D11E4 asks only devices with a service category for their usage count. */
    if (RegGetPropertySize(0, &d->entry, "AAPL,DFMServiceCategories", 0, &size) == 0)
        d->bits = PM_POLLABLE;
    for (link = &g.devices; *link; link = &(*link)->next)
        ;
    *link = d;
    return d;
}

static void pm_destroy_if_dead(PMDevice *d)
{
    PMDevice **link;
    if ((d->bits & (PM_MONITORED | PM_MANAGED | PM_PENDING)) || d->notifyees)
        return;
    for (link = &g.devices; *link; link = &(*link)->next)
        if (*link == d) {
            *link = d->next;
            if (d->table)
                (void)PoolDeallocate(d->table);
            (void)PoolDeallocate(d);
            return;
        }
}

/* A disk whose count stood still for the disk time goes one state down; one that refuses is asked again
 * after another such time. A count that moved means that the disk has started itself for a request.
 * Asleep the time is one poll, and a minute once the disk has been asked to rest (so that a short burst
 * of writes does not start and stop it, and one that refuses is not asked at every poll). */
static void pm_usage_reply(PMDevice *d, PMStatus status)
{
    uint32_t quiet = g.settings[kPMSettingDiskSeconds];
    if (g.asleep)
        quiet = (d->bits & PM_SLOW) ? (uint32_t)kPMMinimumSeconds : PM_POLL_MS / 1000u;
    d->bits &= ~(uint32_t)PM_PENDING;
    if (status != 0 || d->count != d->previousCount) {
        d->idlePolls = 0;
        if (status == 0 && (d->bits & PM_RESTING))
            pm_wake(d);
    } else if (quiet != 0 && !g.settings[kPMSettingSpindownDisabled] && !g.halting &&
               ++d->idlePolls >= quiet / (PM_POLL_MS / 1000u)) {
        d->idlePolls = 0;
        if (!(d->bits & (PM_DISPLAY | PM_RESTING)) && d->disabled == 0 && d->current) {
            PMDeviceState *s = pm_below(d, d->current->relativeConsumption);
            if (s && g.asleep)
                d->bits |= PM_SLOW;
            if (s && pm_change_state(d, s, 1))
                d->bits |= PM_RESTING;
        }
    }
    pm_destroy_if_dead(d);
}

/* ---- requests ------------------------------------------------------------------------------------- */
static PMStatus pm_new_device_state(const PMAPIMessage *a, PMControlBlock *mcb)
{
    PMDevice *d = pm_from_ref(a->u.value[0]);
    uint32_t wanted = a->u.value[1], size = a->u.value[2], i;
    PMStatus err;
    if (!d || !(d->bits & PM_MANAGED)) {
        PM_ASSERT_FAILED("verify_device");
        return kPMBadRefErr;
    }
    if (size < sizeof(PMDeviceDescription) || size > PM_MAX_TABLE) {
        PM_ASSERT_FAILED("bad_state");
        return kPMStateErr;
    }
    if (d->table)
        (void)PoolDeallocate(d->table);
    d->current = 0;
    d->bits &= ~(uint32_t)(PM_DISPLAY | PM_DIMMED | PM_RESTING);
    d->table = (PMDeviceDescription *)PoolAllocateDefault(size, 1);
    if (!d->table) {
        PM_ASSERT_FAILED("alloc_state");
        return kPMBadRefErr;
    }
    /* Reply to the request and take the state table, which the client sends next. */
    err = ReplyToMessageAndReceive(mcb->message, kPMNoErr, 0, 0, g.port, kPMTypeStateTable, mcb, d->table,
                                   size, 0, PM_FOREVER);
    if (err == 0) {
        err = kPMStateErr;
        if (d->table->numberOfStates <= (size - sizeof(PMDeviceDescription)) / sizeof(PMDeviceState))
            for (i = 0; i < d->table->numberOfStates; i++) {
                uint32_t id = d->table->states[i].id;
                if (id == PM_FOURCC('s', 'u', 's', 'p'))
                    d->bits |= PM_DISPLAY;       /* a VESA power state that a disk does not have */
                if (id == wanted) {
                    d->current = &d->table->states[i];
                    err = kPMNoErr;
                }
            }
    }
    if (err != 0) {
        PM_ASSERT_FAILED("receive");
        (void)PoolDeallocate(d->table);
        d->table = 0;
        d->bits &= ~(uint32_t)PM_DISPLAY;
    }
    pm_display_restart();
    return err;
}

static uint32_t pm_at_least(uint32_t value, uint32_t minimum)
{
    return value != 0 && value < minimum ? minimum : value;
}

static PMStatus pm_set_setting(uint32_t which, uint32_t value)
{
    uint32_t *s = g.settings, floor;
    if (which >= kPMSettingCount)
        return kPMParamErr;
    if (which <= kPMSettingIdleSeconds) {
        value = pm_at_least(value, kPMMinimumSeconds);
        if (value > kPMMaximumSeconds)
            value = kPMMaximumSeconds;
    } else if (which == kPMSettingIdleKind) {
        if (value == kPMIdleStateKindHibernate)
            return kPMUnimpErr;
        if (value != kPMIdleStateKindShutdown && value != kPMIdleStateKindSleep)
            return kPMParamErr;
    } else {
        value = value != 0;
    }
    s[which] = value;
    /* The idle time is never shorter than the disk or display time. */
    floor = s[kPMSettingDiskSeconds] > s[kPMSettingDisplaySeconds] ? s[kPMSettingDiskSeconds]
                                                                    : s[kPMSettingDisplaySeconds];
    s[kPMSettingIdleSeconds] = pm_at_least(s[kPMSettingIdleSeconds],
                                           floor > kPMMinimumSeconds ? floor : kPMMinimumSeconds);
    if (which == kPMSettingDisplaySeconds || which == kPMSettingDimmingDisabled) {
        if (!pm_dimming_on() && !g.asleep)
            pm_restore_displays();
        pm_display_restart();
    }
    pm_poll_schedule();
    UpTime(&g.idleStart);
    pm_idle_schedule();
    return kPMNoErr;
}

static PMStatus pm_platform_call(uint32_t slot)
{
    if (!g.platform)
        return kPMNoPlatform;
    return PMCallPlatform((const void *)(uintptr_t)g.platform[slot], 0, 0);
}

/* The plug-ins' sleep routine (slot 4) is empty in D11E4 and is not called. */
enum { PM_PLATFORM_SHUTDOWN = 6, PM_PLATFORM_RESTART = 7 };

/* A disk that was stopped by command is not started by a reset, and firmware may not start it. */
static PMStatus pm_halt(uint32_t platformCall)
{
    PMDevice *d;
    if (g.platform)
        g.halting = 1;
    if (g.asleep) {
        pm_end_sleep();
        pm_restore_displays();
        pm_display_restart();
    }
    for (d = g.devices; d; d = d->next)
        if (d->bits & PM_RESTING)
            pm_wake(d);
    return pm_platform_call(platformCall);
}

/* One request. The selectors of PM_SELECTOR_HAS_DATA set *reply when they answer kPMNoErr. */
static PMStatus pm_request(const PMAPIMessage *a, PMControlBlock *mcb, uint32_t *reply)
{
    PMDevice *d;
    PMNotifyee *n, **link;
    uint32_t arg = a->u.value[0];

    switch (a->selector) {
    case kPMSelMonitorUsage:
        d = pm_find_or_create(&a->u.device);
        if (!d)
            return kPMBadRefErr;
        if (d->bits & PM_MONITORED) {
            PM_ASSERT_FAILED("have_monitor");
            return kPMMonitoredErr;
        }
        d->bits |= PM_MONITORED;
        d->monitorObject = a->object;
        d->monitorRefCon = a->refCon;
        *reply = PM_REF(d);
        pm_poll_schedule();
        return kPMNoErr;

    case kPMSelStopMonitoring:
        d = pm_from_ref(arg);
        if (!d)
            break;
        d->bits &= ~(uint32_t)PM_MONITORED;
        pm_destroy_if_dead(d);
        pm_poll_schedule();
        return kPMNoErr;

    case kPMSelNotifyStateChange:
        d = pm_find_or_create(&a->u.device);
        if (!d)
            return kPMBadRefErr;
        n = (PMNotifyee *)PoolAllocateDefault(sizeof *n, 1);
        if (!n) {
            PM_ASSERT_FAILED("alloc_notifyee");
            pm_destroy_if_dead(d);
            return kPMBadRefErr;
        }
        n->object = a->object;
        n->refCon = a->refCon;
        n->flags = a->notifyFlags;
        for (link = &d->notifyees; *link; link = &(*link)->next)
            ;
        *link = n;
        *reply = PM_REF(n);
        return kPMNoErr;

    case kPMSelStopNotification:
        for (d = g.devices; d; d = d->next)
            for (link = &d->notifyees; (n = *link) != 0; link = &n->next)
                if (PM_REF(n) == arg) {
                    *link = n->next;
                    (void)PoolDeallocate(n);
                    pm_destroy_if_dead(d);
                    return kPMNoErr;
                }
        break;

    case kPMSelManageDeviceState:
        d = pm_find_or_create(&a->u.device);
        if (!d)
            return kPMBadRefErr;
        if (d->bits & PM_MANAGED) {
            PM_ASSERT_FAILED("have_manager");
            return kPMManagedErr;
        }
        d->bits |= PM_MANAGED;
        d->managerObject = a->object;
        d->managerRefCon = a->refCon;
        *reply = PM_REF(d);
        return kPMNoErr;

    case kPMSelNewDeviceState:
        return pm_new_device_state(a, mcb);

    case kPMSelStopManaging:
        d = pm_from_ref(arg);
        if (!d)
            break;
        d->bits &= ~(uint32_t)(PM_MANAGED | PM_DISPLAY | PM_DIMMED | PM_RESTING);
        if (d->table)
            (void)PoolDeallocate(d->table);
        d->table = 0;
        d->current = 0;
        pm_destroy_if_dead(d);
        pm_display_schedule();
        return kPMNoErr;

    case kPMSelMakeUsable:
    case kPMSelDisable:
    case kPMSelEnable:
        d = pm_find(&a->u.device);
        if (!d) {
            PM_ASSERT_FAILED("find_device");
            return kPMNoDeviceErr;
        }
        if (a->selector == kPMSelMakeUsable) {
            d->idlePolls = 0;
            pm_wake(d);
            pm_display_restart();
        } else if (a->selector == kPMSelDisable) {
            d->disabled++;
            pm_display_schedule();
        } else {
            if (d->disabled > 0)
                d->disabled--;
            else
                PM_ASSERT_FAILED("device->pmDisabled >= 1");
            pm_display_restart();
        }
        return kPMNoErr;

    case kPMSelRestart:
        return pm_halt(PM_PLATFORM_RESTART);

    case kPMSelEnterIdleState:
        if (arg == kPMIdleStateKindShutdown)
            return pm_halt(PM_PLATFORM_SHUTDOWN);
        if (arg == kPMIdleStateKindSleep) {
            if (!g.asleep)
                pm_sleep(PM_WAKE_HOLD_MS);
            return kPMNoErr;
        }
        return arg == kPMIdleStateKindHibernate ? kPMUnimpErr : kPMParamErr;

    case kPMSelGetSetting:
        if (arg >= kPMSettingCount)
            return kPMParamErr;
        *reply = g.settings[arg];
        return kPMNoErr;

    case kPMSelSetSetting:
        return pm_set_setting(arg, a->u.value[1]);

    case kPMSelUserActivity: /* F-65: answers with data */
        if (arg >= kPMActivityKinds)
            return kPMParamErr;
        pm_user_activity(arg);
        *reply = AbsoluteToTicks(g.lastActivity[arg].hi, g.lastActivity[arg].lo);
        return kPMNoErr;

    case kPMSelGetLastActivity:
        if (arg >= kPMActivityKinds)
            return kPMParamErr;
        *reply = AbsoluteToTicks(g.lastActivity[arg].hi, g.lastActivity[arg].lo);
        return kPMNoErr;

    default:
        PM_ASSERT_FAILED("(whichAPI >= kFirstAPI) && (whichAPI < kLastAPI)");
        return -1;
    }
    PM_ASSERT_FAILED("false != found");  /* selectors 1, 3 and 6 with an unknown reference */
    return kPMBadRefErr;
}

/* ---- plug-ins and admin messages ------------------------------------------------------------------ */
static void *pm_property(const PMRegRef *entry, const char *name, uint32_t *size)
{
    void *value;
    if (RegGetPropertySize(0, entry, name, 0, size) != 0 || *size == 0)
        return 0;
    value = PoolAllocateDefault(*size, 1);
    if (value && RegGetProperty(0, entry, name, 0, value, size) != 0) {
        (void)PoolDeallocate(value);
        value = 0;
    }
    return value;
}

typedef struct PMDriverPtr { void *locator; uint32_t length; } PMDriverPtr;

/* DriverFamilyMatching found plug-ins for 'pgmt': keep the platform plug-in's table. */
static void pm_load_plugins(const PMRegRef *entry)
{
    uint32_t descSize = 0, ptrSize = 0, offset = 0, i;
    uint32_t status = 1;                 /* kInitStatusNotOK */
    uint8_t *desc = (uint8_t *)pm_property(entry, "driver-description", &descSize);
    PMDriverPtr *ptr = (PMDriverPtr *)pm_property(entry, "driver-ptr", &ptrSize);

    if (desc && ptr) {
        status = 0;
        for (i = 0; i < ptrSize / sizeof *ptr && offset + 0x80u <= descSize; i++) {
            /* DriverDescription: nServices at +0x70, the first service's type at +0x78 */
            uint32_t services = *(const uint32_t *)(const void *)(desc + offset + 0x70);
            uint32_t type = *(const uint32_t *)(const void *)(desc + offset + 0x78);
            offset += 0x80u + (services ? services - 1u : 0u) * 0x10u;
            if (type == PM_FOURCC('p', 't', 'f', 'm')) {
                void *table = 0;
                if (CFragPrepareFragment(ptr[i].locator, 0, 3, 0, 0, &table, 0, 0) == 0)
                    g.platform = (const uint32_t *)table;
                else
                    status = 1;
            }
        }
    }
    if (desc)
        (void)PoolDeallocate(desc);
    if (ptr)
        (void)PoolDeallocate(ptr);
    if (status)
        PM_ASSERT_FAILED("plugin_problem");
    (void)DFMReportInitStatus(PM_FAMILY, status);
}

static void pm_admin_message(PMControlBlock *mcb)
{
    PMDevNMessage *m = (PMDevNMessage *)mcb->contents;
    uint32_t type = 0;
    PMStatus result = -1;
    AMPGetMessageType(mcb->contents, &type);
    if (type == 1) {                     /* device notification; event 1: load, 2: cancel */
        if (m->subMessageType == 1)
            pm_load_plugins(m->device);
        m->returnPermission = 0;
        result = kPMNoErr;
    } else {
        PM_ASSERT_FAILED("bogus admin message sent to power mgt");
    }
    (void)ReplyToMessage(mcb->message, result, 0, 0);
}

static void pm_api_message(PMControlBlock *mcb)
{
    PMStatus result = -1;
    uint32_t reply = 0, selector = 0;
    if (mcb->contentsSize == sizeof(PMAPIMessage)) {
        const PMAPIMessage *a = (const PMAPIMessage *)mcb->contents;
        selector = a->selector;          /* read first: a state table is received over the request */
        result = pm_request(a, mcb, &reply);
    } else {
        PM_ASSERT_FAILED("sizeof(APIMessage) == mcb->messageContentsSize");
    }
    /* A client is never left waiting: if it has no room for the word, the kernel refuses the reply and the
     * status goes alone. */
    if (result != 0 || !PM_SELECTOR_HAS_DATA(selector) || ReplyToMessage(mcb->message, result, &reply, 4u) != 0)
        (void)ReplyToMessage(mcb->message, result, 0, 0);
}

/* ---- the server task ------------------------------------------------------------------------------ */
static void pm_receive(PMReceiver *r)
{
    PMNotification n;
    BlockZero(&n, sizeof n);
    n.queue = g.queue;
    n.p1 = (void *)(uintptr_t)r->event;
    n.p2 = r;
    if (ReceiveMessageAsync(g.port, r->types, &r->mcb, r->buffer, r->size, 0, &n, &r->id) != 0)
        PM_ASSERT_FAILED("bad_receive");
}

/* One entry of the kernel queue: p1 says what happened, p2 which record, status how it went. */
static void pm_event(uint32_t event, void *object, PMStatus status)
{
    PMReceiver *r = (PMReceiver *)object;
    switch (event) {
    case PM_EV_ADMIN:
    case PM_EV_API:
    case PM_EV_OTHER:
        if (status != 0) {
            PM_ASSERT_FAILED("bad_receive");
        } else if (event == PM_EV_ADMIN) {
            pm_admin_message(&r->mcb);
        } else if (event == PM_EV_API) {
            pm_api_message(&r->mcb);
        } else {
            PM_ASSERT_FAILED("unknown message sent to power mgt");
            (void)ReplyToMessage(r->mcb.message, -1, 0, 0);
        }
        pm_receive(r);
        break;
    case PM_EV_USAGE:
        pm_usage_reply((PMDevice *)object, status);
        break;
    case PM_EV_POLL:
        if ((uint32_t)(uintptr_t)object == g.poll.generation) {
            g.poll.armed = 0;
            pm_poll_expired();
        }
        break;
    case PM_EV_DISPLAY:
        if ((uint32_t)(uintptr_t)object == g.display.generation) {
            g.display.armed = 0;
            pm_display_expired();
        }
        break;
    case PM_EV_IDLE:
        if ((uint32_t)(uintptr_t)object == g.idle.generation) {
            g.idle.armed = 0;
            pm_idle_expired();
        }
        break;
    case kPMUserActivityNotice:          /* from InputDevices, straight to the queue */
        pm_user_activity(kPMUserActivity);
        break;
    default:
        break;
    }
}

static void pm_start_receiving(void)
{
    g.settings[kPMSettingIdleKind] = kPMIdleStateKindSleep;
    UpTime(&g.periodStart);
    g.idleStart = g.periodStart;
    g.admin.event = PM_EV_ADMIN;
    g.admin.types = kPMAMPMessageType;
    g.api.event = PM_EV_API;
    g.api.types = kPMTypeAPI;
    g.api.buffer = &g.apiBuffer;
    g.api.size = sizeof g.apiBuffer;
    g.other.event = PM_EV_OTHER;
    g.other.types = ~((uint32_t)kPMAMPMessageType | (uint32_t)kPMTypeAPI | (uint32_t)kPMTypeStateTable);
    pm_receive(&g.admin);
    pm_receive(&g.api);
    pm_receive(&g.other);
}

static void pm_task(void)
{
    pm_start_receiving();
    for (;;) {
        void *event, *object, *status;
        if (WaitOnKernelQueue(g.queue, &event, &object, &status, PM_FOREVER) == 0)
            pm_event((uint32_t)(uintptr_t)event, object, (PMStatus)(intptr_t)status);
        else
            PM_ASSERT_FAILED("bad_receive");
    }
}

/* CreateTask takes a transition vector: the loader relocates this pointer to the task's. External and
 * writable, so the compiler reads it from memory instead of putting the code address in its place. */
void (*PowerServerTaskEntry)(void) = pm_task;

void PowerServerMain(void)
{
    static const uint32_t events[2] = { 0, 1 };
    PMObjectID adminObject, apiObject;
    PMRegRef node;
    uint32_t registration, task;
    PMStatus err;

    err = CreatePort(0, &g.port);
    if (!err) err = CreateObject(g.port, (void *)(uintptr_t)PM_FOURCC('a', 'd', 'm', 'n'), 0, &adminObject);
    if (!err) err = CreateObject(g.port, (void *)(uintptr_t)PM_FOURCC('f', 'u', 'n', 'c'), 0, &apiObject);
    if (!err) err = CreateKernelQueue(0, &g.queue);
    if (!err) err = RegCreateEntry(0, 0, kPMNodeName, 0, &node);
    if (!err) err = RegCreateProperty(0, &node, "call-me", &apiObject, sizeof apiObject, 0, 0);
    if (!err) err = RegCreateProperty(0, &node, kPMUserActivityProperty, &g.queue, sizeof g.queue, 0, 0);
    if (!err) err = RegCreateProperty(0, &node, "name", kPMNodeName, sizeof kPMNodeName - 1, 0, 0);
    if (!err) err = DevNRegisterInterestIn(PM_FAMILY, 2, events, adminObject, &registration, 0);
    if (!err) err = CreateTask(PM_FAMILY, CurrentKernelProcessID(), (const void *)(uintptr_t)PowerServerTaskEntry,
                               0, 0, 20000, 0, 0x6007u, &task);
    if (err) {
        PM_ASSERT_FAILED("noErr == status");
        (void)DeletePort(g.port);
    }
    (void)DFMReportInitStatus(PM_FAMILY, err ? 1u : 0u);
}
