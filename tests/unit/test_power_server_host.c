/*
 * Host test of PowerServer (source/copland/system/power_server.c): the server is compiled as is against
 * a fake kernel (messages, timers, Name Registry, pools). One absolute time unit is a millisecond.
 */
#ifdef _MSC_VER
/* flexible array member, function address as data pointer, unreachable return */
#pragma warning(disable : 4054 4152 4200 4702)
/* adminObject in PowerServerMain: set by CreateObject and read only when that call succeeded */
#pragma warning(disable : 4701)
#endif
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t gArena[1u << 20];
static size_t  gArenaUsed;
#define PM_REF(p) ((uint32_t)((const uint8_t *)(p) - gArena))
#define PM_HOST_TEST
#include "../../source/copland/system/power_server.c"

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

/* Checked at compile time: a constant CHECK() is C4127 under MSVC /W4 /WX. A negative array size is the failure. */
typedef char power_message_check[(sizeof(PMAPIMessage) == 0x24 && sizeof(PMFamilyMessage) == 16) ? 1 : -1];

/* ---- fake pools ------------------------------------------------------------------------------------ */
static int gLive, gFailAlloc;
void *PoolAllocateDefault(uint32_t size, uint8_t clear)
{
    void *p;
    (void)clear;
    if (gFailAlloc)
        return 0;
    if (gArenaUsed == 0)
        gArenaUsed = 16;                 /* reference 0 means "none" */
    p = gArena + gArenaUsed;
    gArenaUsed += (size + 15u) & ~15u;
    if (gArenaUsed > sizeof gArena)
        abort();
    memset(p, 0, size);
    gLive++;
    return p;
}
PMStatus PoolDeallocate(void *address) { (void)address; gLive--; return 0; }
void BlockZero(void *dest, int32_t count) { memset(dest, 0, (size_t)count); }

/* ---- fake time ------------------------------------------------------------------------------------- */
static uint32_t gNow = 1000;
typedef struct { uint32_t id, due; PMNotification n; int active; } FakeTimer;
static FakeTimer gTimers[2048];
static int gTimerCount, gSetCalls, gCancelCalls;
static uint32_t gQueueProperty;
void UpTime(PMTime *now) { now->hi = 0; now->lo = gNow; }
void AddDurationToAbsolute(PMTime *result, int32_t duration, uint32_t hi, uint32_t lo)
{
    result->hi = hi;
    result->lo = lo + (uint32_t)duration;
}
uint32_t AbsoluteToTicks(uint32_t hi, uint32_t lo) { (void)hi; return (uint32_t)((uint64_t)lo * 60u / 1000u); }
PMStatus SetTimer(const PMTime *when, const PMNotification *n, uint32_t options, uint32_t *timer)
{
    FakeTimer *t = &gTimers[gTimerCount++];
    (void)options;
    t->id = (uint32_t)gTimerCount;
    t->due = when->lo;
    t->n = *n;
    t->active = 1;
    *timer = t->id;
    gSetCalls++;
    return 0;
}
PMStatus CancelTimer(uint32_t timer, PMTime *remaining)
{
    remaining->hi = remaining->lo = 0;
    gTimers[timer - 1].active = 0;
    gCancelCalls++;
    return 0;
}
static int active_timers(void)
{
    int i, n = 0;
    for (i = 0; i < gTimerCount; i++)
        n += gTimers[i].active;
    return n;
}
static void advance(uint32_t ms)
{
    uint32_t end = gNow + ms;
    for (;;) {
        int i, best = -1;
        for (i = 0; i < gTimerCount; i++)
            if (gTimers[i].active && gTimers[i].due <= end && (best < 0 || gTimers[i].due < gTimers[best].due))
                best = i;
        if (best < 0)
            break;
        gTimers[best].active = 0;
        if (gTimers[best].due > gNow)
            gNow = gTimers[best].due;
        pm_event((uint32_t)(uintptr_t)gTimers[best].n.p1, gTimers[best].n.p2, 0);
    }
    gNow = end;
}

/* ---- fake messages ---------------------------------------------------------------------------------- */
typedef struct { PMObjectID object; uint32_t code, refCon, data, size, type; } Sent;
static Sent gSent[256];
static int  gSentCount, gAsserts;
static PMStatus gSendResult;
static uint32_t gRefuse[4];               /* state ids a family answers with an error */
typedef struct { PMObjectID object; uint32_t *reply; PMNotification n; PMFamilyMessage message; } Pending;
static Pending gPending[64];
static int gPendingCount;
static struct { uint32_t message; PMStatus status; uint32_t size, value; } gReply;
static uint32_t gRoom = 4;                /* the sender's reply buffer */
static const void *gTable;
static uint32_t gTableSize, gNextMessage = 100;
static int gTableReceives;

void DebugAssert(uint32_t signature, uint32_t options, const char *assertion, const char *label,
                 const char *error, const char *file, int32_t line, void *value)
{
    (void)signature; (void)options; (void)assertion; (void)label; (void)error; (void)file; (void)line;
    (void)value;
    gAsserts++;
}
void AMPSetMessageType(void *contents, uint32_t type) { *(uint32_t *)contents = type; }
void AMPGetMessageType(void *contents, uint32_t *type) { *type = *(uint32_t *)contents; }
PMStatus SendMessageSync(PMObjectID object, uint32_t type, const void *contents, uint32_t size, void *reply,
                         uint32_t *replySize, uint32_t options, int32_t timeOut)
{
    const PMFamilyMessage *m = (const PMFamilyMessage *)contents;
    Sent s;
    (void)reply; (void)replySize; (void)options; (void)timeOut;
    CHECK(m->ampReserved == kPMAMPPowerMessage);
    s.object = object; s.code = m->messageCode; s.refCon = m->refCon; s.data = m->data; s.size = size;
    s.type = type;
    gSent[gSentCount++] = s;
    if (m->messageCode == kPMChangeDeviceStateMessage)
        for (int i = 0; i < 4; i++)
            if (gRefuse[i] == m->data)
                return -1;
    return gSendResult;
}
PMStatus SendMessageAsync(PMObjectID object, uint32_t type, const void *contents, uint32_t size, void *reply,
                          uint32_t replyBufferSize, uint32_t options, const PMNotification *n,
                          uint32_t *replySize, uint32_t *message)
{
    Pending *p = &gPending[gPendingCount++];
    (void)options; (void)replySize;
    CHECK(type == kPMAMPMessageType && size == 16 && replyBufferSize == 4);
    p->object = object;
    p->reply = (uint32_t *)reply;
    p->n = *n;
    p->message = *(const PMFamilyMessage *)contents;
    *message = 1;
    return 0;
}
static void answer(int i, uint32_t count)
{
    Pending p = gPending[i];
    memmove(&gPending[i], &gPending[i + 1], (size_t)(--gPendingCount - i) * sizeof p);
    *p.reply = count;
    pm_event((uint32_t)(uintptr_t)p.n.p1, p.n.p2, 0);
}
PMStatus ReceiveMessageAsync(uint32_t port, uint32_t types, PMControlBlock *mcb, void *buffer, uint32_t size,
                             uint32_t options, const PMNotification *n, uint32_t *receiveID)
{
    (void)port; (void)types; (void)mcb; (void)buffer; (void)size; (void)options; (void)n;
    *receiveID = 1;
    return 0;
}
/* As the kernel: a reply longer than the sender's room is an error and answers nothing, and a message is
 * answered once. */
PMStatus ReplyToMessage(uint32_t message, PMStatus status, const void *reply, uint32_t replySize)
{
    if (replySize > gRoom || message == gReply.message)
        return -1;
    gReply.message = message;
    gReply.status = status;
    gReply.size = replySize;
    gReply.value = replySize == 4 ? *(const uint32_t *)reply : 0;
    return 0;
}
PMStatus ReplyToMessageAndReceive(uint32_t message, PMStatus status, const void *reply, uint32_t replySize,
                                  uint32_t port, uint32_t types, PMControlBlock *mcb, void *buffer,
                                  uint32_t size, uint32_t options, int32_t timeOut)
{
    (void)message; (void)reply; (void)port; (void)options; (void)timeOut;
    CHECK(status == 0 && replySize == 0 && types == kPMTypeStateTable && size == gTableSize);
    memcpy(buffer, gTable, gTableSize);
    mcb->message = ++gNextMessage;
    gTableReceives++;
    return 0;
}

/* ---- fake registry, start-up, plug-ins ------------------------------------------------------------- */
static uint8_t  gDesc[0x80 * 3];
static PMDriverPtr gDriverPtr[3];
static uint32_t gPlatformTable[8] = { 0x01000000u, 0, 0, 0, 11, 12, 13, 14 };
static uint32_t gCalledRoutine, gInitReports, gInitStatus, gProperties, gRegistered;

uint8_t RegEntryRefIsEqual(const PMRegRef *a, const PMRegRef *b) { return memcmp(a, b, sizeof *a) == 0; }
PMStatus RegGetPropertySize(uint32_t txn, const PMRegRef *entry, const char *name, uint32_t instance,
                            uint32_t *size)
{
    (void)txn; (void)instance;
    if (!strcmp(name, "AAPL,DFMServiceCategories") && entry->word[1] == 1) { *size = 4; return 0; }
    if (!strcmp(name, "driver-description")) { *size = sizeof gDesc; return 0; }
    if (!strcmp(name, "driver-ptr")) { *size = sizeof gDriverPtr; return 0; }
    return -2536;
}
PMStatus RegGetProperty(uint32_t txn, const PMRegRef *entry, const char *name, uint32_t instance, void *value,
                        uint32_t *size)
{
    (void)txn; (void)entry; (void)instance;
    memcpy(value, !strcmp(name, "driver-ptr") ? (const void *)gDriverPtr : (const void *)gDesc, *size);
    return 0;
}
PMStatus CFragPrepareFragment(void *locator, const unsigned char *name, uint32_t flags, void *context,
                              uint32_t *connection, void **mainAddr, void *errName, void *extra)
{
    (void)name; (void)context; (void)connection; (void)errName; (void)extra;
    CHECK(flags == 3);
    CHECK(locator == gDriverPtr[1].locator);     /* only the platform plug-in is loaded */
    *mainAddr = gPlatformTable;
    return 0;
}
PMStatus PMCallPlatform(const void *tv, uint32_t a, uint32_t b)
{
    CHECK(a == 0 && b == 0);
    gCalledRoutine = (uint32_t)(uintptr_t)tv;
    return 0;
}
PMStatus CreatePort(uint32_t options, uint32_t *port) { (void)options; *port = 7; return 0; }
PMStatus DeletePort(uint32_t port) { (void)port; return 0; }
PMStatus CreateObject(uint32_t port, void *refcon, uint32_t options, PMObjectID *object)
{
    static PMObjectID next = 50;
    (void)port; (void)refcon; (void)options;
    *object = next++;
    return 0;
}
PMStatus CreateKernelQueue(uint32_t options, uint32_t *queue) { (void)options; *queue = 9; return 0; }
static jmp_buf gTaskExit;
static int gWaits;
PMStatus WaitOnKernelQueue(uint32_t queue, void **p1, void **p2, void **p3, int32_t timeOut)
{
    (void)queue; (void)p1; (void)p2; (void)p3; (void)timeOut;
    if (gWaits++ == 0)
        return -1;
    longjmp(gTaskExit, 1);
}
PMStatus CreateTask(uint32_t name, uint32_t process, const void *entry, void *parameter, void *stack,
                    uint32_t stackSize, const void *notification, uint32_t options, uint32_t *task)
{
    (void)process; (void)parameter; (void)stack; (void)stackSize; (void)notification; (void)options;
    CHECK(name == 0x70676d74u && entry == (const void *)(uintptr_t)PowerServerTaskEntry);
    *task = 3;
    return 0;
}
uint32_t CurrentKernelProcessID(void) { return 1; }
PMStatus RegCreateEntry(uint32_t txn, const PMRegRef *parent, const char *path, uint32_t options,
                        PMRegRef *entry)
{
    (void)txn; (void)parent; (void)options;
    CHECK(!strcmp(path, "PowerManagement"));
    memset(entry, 0, sizeof *entry);
    return 0;
}
PMStatus RegCreateProperty(uint32_t txn, const PMRegRef *entry, const char *name, const void *value,
                           uint32_t size, uint32_t options, void *instance)
{
    (void)txn; (void)entry; (void)options; (void)instance;
    CHECK((!strcmp(name, "call-me") && size == 4) || (!strcmp(name, "name") && size == 15) ||
          (!strcmp(name, "user-activity") && size == 4));
    if (!strcmp(name, "user-activity")) {
        memcpy(&gQueueProperty, value, 4);
        CHECK(gRegistered == 0);         /* published before the server asks for its plug-ins */
    }
    gProperties++;
    return 0;
}
PMStatus DevNRegisterInterestIn(uint32_t family, uint32_t count, const uint32_t *events, PMObjectID object,
                                uint32_t *registration, void *parm)
{
    (void)events; (void)object; (void)parm;
    CHECK(family == 0x70676d74u && count == 2);
    *registration = 4;
    gRegistered++;
    return 0;
}
uint32_t DFMReportInitStatus(uint32_t category, uint32_t status)
{
    CHECK(category == 0x70676d74u);
    gInitReports++;
    gInitStatus = status;
    return 0;
}

/* ---- client side ------------------------------------------------------------------------------------ */
static PMRegRef ref_of(uint32_t n, int categorised)
{
    PMRegRef r = { { n, (uint32_t)categorised, 0, 0 } };
    return r;
}
static PMStatus send_message(const PMAPIMessage *m, uint32_t size)
{
    memcpy(&g.apiBuffer, m, sizeof *m);
    g.api.mcb.message = ++gNextMessage;
    g.api.mcb.contents = &g.apiBuffer;
    g.api.mcb.contentsSize = size;
    pm_event(PM_EV_API, &g.api, 0);
    CHECK(gReply.message == gNextMessage);
    /* the server replies with data exactly where the shared list says */
    CHECK(gReply.size == (size == sizeof *m && gReply.status == 0 && gRoom >= 4 &&
                          PM_SELECTOR_HAS_DATA(m->selector) ? 4u : 0u));
    return gReply.status;
}
static PMStatus request(uint32_t selector, uint32_t v0, uint32_t v1, uint32_t v2)
{
    PMAPIMessage m;
    memset(&m, 0, sizeof m);
    m.selector = selector;
    m.u.value[0] = v0; m.u.value[1] = v1; m.u.value[2] = v2;
    return send_message(&m, sizeof m);
}
static PMStatus device_request(uint32_t selector, PMRegRef device, uint32_t object, uint32_t refCon,
                               uint32_t flags)
{
    PMAPIMessage m;
    memset(&m, 0, sizeof m);
    m.selector = selector;
    m.u.device = device;
    m.object = object; m.refCon = refCon; m.notifyFlags = flags;
    return send_message(&m, sizeof m);
}
static uint32_t get(uint32_t setting)
{
    CHECK(request(kPMSelGetSetting, setting, 0, 0) == 0 && gReply.size == 4);
    return gReply.value;
}
static PMStatus set(uint32_t setting, uint32_t value) { return request(kPMSelSetSetting, setting, value, 0); }

/* FrameBufferServer's table. */
static const uint32_t kDisplayTable[2 + 4 * 3] = {
    1, 4, 0x6f6e2d2du, 3, 0x207, 0x6f66662du, 0, 0x100, 0x73757370u, 2, 3, 0x7374616eu, 1, 3
};
enum { ON = 0x6f6e2d2d, SUSP = 0x73757370, STAN = 0x7374616e, OFF = 0x6f66662d };
static uint32_t manage_display(PMRegRef device, uint32_t object, uint32_t refCon)
{
    uint32_t ref;
    CHECK(device_request(kPMSelManageDeviceState, device, object, refCon, 0) == 0 && gReply.size == 4);
    ref = gReply.value;
    gTable = kDisplayTable;
    gTableSize = sizeof kDisplayTable;
    CHECK(request(kPMSelNewDeviceState, ref, 0x6f6e2d2du, sizeof kDisplayTable) == 0 && gReply.size == 0);
    CHECK(gReply.message == gNextMessage);
    return ref;
}
#define SENT(i, o, c, r, d) \
    CHECK(gSent[i].object == (o) && gSent[i].code == (uint32_t)(c) && gSent[i].refCon == (r) && \
          gSent[i].data == (uint32_t)(d) && gSent[i].size == 16 && gSent[i].type == kPMAMPMessageType)

/* ---- light sleep ------------------------------------------------------------------------------------ */
static int sleep_now(void) { return request(kPMSelEnterIdleState, kPMIdleStateKindSleep, 0, 0) == 0; }
static void key_press(void) { pm_event(kPMUserActivityNotice, 0, 0); }
/* The next poll of the one monitored disk, answered. */
static void poll_disk(uint32_t count)
{
    advance(10000);
    CHECK(gPendingCount == 1);
    answer(0, count);
}

/* Entered with one display managed by object 201 (on, no notices) and one other managed device. */
static void light_sleep(void)
{
    static const uint32_t diskTable[8] = { 0, 2, 0x6f6e2d2du, 100, 0x200, 0x7374616eu, 10, 0 };
    PMRegRef display = ref_of(1, 1), drive = ref_of(2, 1);
    PMDevice *screen, *d;
    uint32_t disk;
    int i, k, sets;

    CHECK(set(kPMSettingIdleKind, 3) == 0 && set(kPMSettingAutoSleepDisabled, 0) == 0);
    CHECK(set(kPMSettingIdleSeconds, 0) == 0 && set(kPMSettingDisplaySeconds, 0) == 0);
    CHECK(device_request(kPMSelNotifyStateChange, display, 203, 33, kPMNotifyAlwaysMask | 7) == 0);
    CHECK(device_request(kPMSelMonitorUsage, drive, 202, 22, 0) == 0);
    disk = gReply.value;
    CHECK(device_request(kPMSelManageDeviceState, drive, 301, 77, 0) == 0);
    gTable = diskTable; gTableSize = sizeof diskTable;
    CHECK(request(kPMSelNewDeviceState, disk, ON, sizeof diskTable) == 0);
    d = pm_from_ref(disk);
    screen = pm_find(&display);

    /* idle time 0 and nobody asks: no messages and no timers */
    gSentCount = 0; sets = gSetCalls;
    advance(3600000);
    CHECK(gSentCount == 0 && gPendingCount == 0 && active_timers() == 0 && gSetCalls == sets);

    /* a request with display and disk time 0: lowest state in one go, one pair of notices, polls */
    CHECK(sleep_now() && g.asleep);
    CHECK(gSentCount == 3 && screen->current->id == OFF && (screen->bits & PM_DIMMED));
    SENT(0, 203, 3, 33, kPMNotifyBeforeMask);
    SENT(1, 201, 2, 11, OFF);
    SENT(2, 203, 3, 33, kPMNotifyAfterMask);
    CHECK(active_timers() == 1 && g.poll.armed);
    gSentCount = 0;
    CHECK(sleep_now() && gSentCount == 0);

    /* the first 2 s do not wake */
    advance(1999);
    key_press();
    CHECK(request(kPMSelUserActivity, kPMOverallActivity, 0, 0) == 0);
    CHECK(g.asleep && gSentCount == 0);

    /* the first answer is a count never seen; one quiet poll later the disk rests */
    advance(8001);
    answer(0, 5);
    CHECK(gSentCount == 0);
    poll_disk(5);
    CHECK(gSentCount == 1 && (d->bits & PM_RESTING) && d->current->id == STAN);
    SENT(0, 301, 2, 77, STAN);
    /* it starts itself for a request: now a minute of quiet, not one poll */
    gSentCount = 0;
    poll_disk(6);
    CHECK(gSentCount == 1 && !(d->bits & PM_RESTING));
    SENT(0, 301, 2, 77, ON);
    gSentCount = 0;
    for (k = 0; k < 5; k++)
        poll_disk(6);
    CHECK(gSentCount == 0);
    poll_disk(6);
    CHECK(gSentCount == 1 && (d->bits & PM_RESTING));

    /* a key press wakes: the display on again, the disk not started, nothing left to time */
    gSentCount = 0;
    key_press();
    CHECK(!g.asleep && gSentCount == 3 && screen->current->id == ON);
    SENT(1, 201, 2, 11, ON);
    CHECK((d->bits & PM_RESTING) && active_timers() == 0);

    /* the disk was used unwatched: the next sleep finds that out and still rests it after one poll */
    CHECK(sleep_now());
    gSentCount = 0;
    poll_disk(9);
    CHECK(gSentCount == 1 && !(d->bits & PM_RESTING));
    poll_disk(9);
    CHECK(gSentCount == 2 && (d->bits & PM_RESTING));

    /* settings changed while asleep: it stays asleep, the displays stay dark, no display timer */
    gSentCount = 0;
    CHECK(set(kPMSettingDisplaySeconds, 60) == 0 && set(kPMSettingDimmingDisabled, 1) == 0);
    CHECK(set(kPMSettingDimmingDisabled, 0) == 0 && set(kPMSettingDisplaySeconds, 0) == 0);
    CHECK(set(kPMSettingDiskSeconds, 600) == 0 && set(kPMSettingIdleSeconds, 700) == 0);
    CHECK(set(kPMSettingAutoSleepDisabled, 1) == 0 && set(kPMSettingAutoSleepDisabled, 0) == 0);
    CHECK(g.asleep && gSentCount == 0 && screen->current->id == OFF && active_timers() == 1);
    CHECK(set(kPMSettingIdleSeconds, 0) == 0);
    /* awake again the disk time holds */
    advance(2000);
    key_press();
    poll_disk(10);                                   /* started */
    gSentCount = 0;
    for (k = 0; k < 59; k++)
        poll_disk(10);
    CHECK(gSentCount == 0);
    poll_disk(10);
    CHECK(gSentCount == 1 && (d->bits & PM_RESTING));
    /* a disk already resting under its time that starts during sleep waits the minute */
    CHECK(sleep_now());
    poll_disk(11);
    gSentCount = 0;
    for (k = 0; k < 5; k++)
        poll_disk(11);
    CHECK(gSentCount == 0);
    poll_disk(11);
    CHECK(gSentCount == 1 && (d->bits & PM_RESTING));
    CHECK(set(kPMSettingDiskSeconds, 0) == 0);
    advance(2000);
    key_press();
    CHECK(device_request(kPMSelMakeUsable, drive, 0, 0, 0) == 0 && !(d->bits & PM_RESTING));

    /* a refusing disk is asked after one poll, then only once a minute */
    CHECK(sleep_now());
    gRefuse[0] = STAN; gSentCount = 0;
    poll_disk(11);
    CHECK(gSentCount == 1 && !(d->bits & PM_RESTING));
    for (k = 0; k < 5; k++)
        poll_disk(11);
    CHECK(gSentCount == 1);
    poll_disk(11);
    CHECK(gSentCount == 2);
    gRefuse[0] = 0;
    advance(2000);
    key_press();

    /* spindown disabled: the display only */
    CHECK(set(kPMSettingSpindownDisabled, 1) == 0);
    gSentCount = 0;
    CHECK(sleep_now() && gSentCount == 3 && active_timers() == 0);
    advance(600000);
    CHECK(gSentCount == 3 && gPendingCount == 0);
    key_press();
    CHECK(!g.asleep && screen->current->id == ON && set(kPMSettingSpindownDisabled, 0) == 0);

    /* disabled devices are left alone */
    CHECK(device_request(kPMSelDisable, display, 0, 0, 0) == 0);
    CHECK(device_request(kPMSelDisable, drive, 0, 0, 0) == 0);
    gSentCount = 0;
    CHECK(sleep_now());
    for (k = 0; k < 8; k++)
        poll_disk(11);
    CHECK(gSentCount == 0 && screen->current->id == ON && d->current->id == ON);
    advance(2000);
    key_press();
    CHECK(device_request(kPMSelEnable, display, 0, 0, 0) == 0);
    CHECK(device_request(kPMSelEnable, drive, 0, 0, 0) == 0);

    /* displays that refuse the lowest state get the lowest one they accept; the 7100 accepts "off" */
    {
        static const uint32_t refused[4][3] = {
            { SUSP, STAN, 0 }, { OFF, 0, 0 }, { OFF, STAN, 0 }, { OFF, STAN, SUSP }
        };
        static const uint32_t reached[4] = { OFF, STAN, SUSP, ON };
        static const int changes[4] = { 1, 2, 3, 3 };
        for (i = 0; i < 4; i++) {
            memcpy(gRefuse, refused[i], sizeof refused[i]);
            gSentCount = 0;
            CHECK(sleep_now() && screen->current->id == reached[i] && gSentCount == changes[i] + 2);
            CHECK(((screen->bits & PM_DIMMED) != 0) == (i < 3));
            memset(gRefuse, 0, sizeof gRefuse);
            advance(2000);
            key_press();
            CHECK(!g.asleep && screen->current->id == ON);
        }
    }

    /* a display already one step down goes on to the lowest */
    CHECK(set(kPMSettingDisplaySeconds, 60) == 0);
    advance(60000);
    CHECK(screen->current->id == SUSP);
    gSentCount = 0;
    CHECK(sleep_now() && screen->current->id == OFF && gSentCount == 3);
    advance(2000);
    key_press();
    CHECK(screen->current->id == ON && set(kPMSettingDisplaySeconds, 0) == 0);

    /* the idle time: one timer, not set again at each activity */
    while (gPendingCount)
        answer(0, 11);
    CHECK(set(kPMSettingIdleSeconds, 60) == 0 && active_timers() == 1 && g.idle.armed);
    gSentCount = 0; sets = gSetCalls;
    advance(30000);
    key_press();
    CHECK(gSetCalls == sets);
    advance(59999);
    CHECK(!g.asleep && gSentCount == 0 && gSetCalls == sets + 1);
    advance(1);
    CHECK(g.asleep && gSentCount == 3 && screen->current->id == OFF && !g.idle.armed);
    /* no grace after the idle time; network activity is not the user */
    CHECK(request(kPMSelUserActivity, kPMNetworkActivity, 0, 0) == 0 && g.asleep);
    CHECK(request(kPMSelUserActivity, kPMOverallActivity, 0, 0) == 0 && !g.asleep);
    CHECK(screen->current->id == ON && g.idle.armed && active_timers() == 1);
    pm_event(PM_EV_IDLE, (void *)(uintptr_t)0, 0);    /* a stale notification */
    CHECK(!g.asleep);

    /* never by itself with automatic sleep disabled or the kind "shutdown"; a request still works */
    gSentCount = 0;
    CHECK(set(kPMSettingAutoSleepDisabled, 1) == 0 && active_timers() == 0);
    advance(600000);
    CHECK(!g.asleep && gSentCount == 0 && sleep_now() && g.asleep);
    advance(2000);
    key_press();
    CHECK(set(kPMSettingAutoSleepDisabled, 0) == 0 && set(kPMSettingIdleKind, 1) == 0);
    gSentCount = 0; gCalledRoutine = 0;
    CHECK(active_timers() == 0);
    advance(600000);
    CHECK(!g.asleep && gSentCount == 0 && gCalledRoutine == 0);
    CHECK(set(kPMSettingIdleKind, 3) == 0 && active_timers() == 1);

    /* restart and shutdown while asleep: display and disk awake first, and no more sleeping */
    for (i = 0; i < 2; i++) {
        CHECK(sleep_now());
        while (!(d->bits & PM_RESTING))
            poll_disk(12);
        gSentCount = 0; gCalledRoutine = 0;
        CHECK(request(i ? kPMSelRestart : kPMSelEnterIdleState, i ? 0u : 1u, 0, 0) == 0);
        CHECK(gCalledRoutine == (i ? 14u : 13u) && !g.asleep);
        CHECK(screen->current->id == ON && !(d->bits & PM_RESTING) && gSentCount == 4);
        CHECK(!g.idle.armed && !g.poll.armed);
        g.halting = 0;
    }

    CHECK(set(kPMSettingIdleSeconds, 0) == 0 && active_timers() == 0);
    CHECK(request(kPMSelStopMonitoring, disk, 0, 0) == 0);
    CHECK(request(kPMSelStopManaging, disk, 0, 0) == 0);
}

int main(void)
{
    uint32_t disk, shown, notify, notify2, plain;
    int i, asserts;
    PMRegRef display = ref_of(1, 1), drive = ref_of(2, 1), other = ref_of(3, 0);

    /* start-up */
    PowerServerMain();
    CHECK(gQueueProperty == 9 && gProperties == 3 && gRegistered == 1 && gInitReports == 1 && gInitStatus == 0);
    CHECK(PowerServerTaskEntry == pm_task);
    if (setjmp(gTaskExit) == 0)
        PowerServerTaskEntry();
    CHECK(gAsserts == 1 && g.api.size == 0x24 && g.other.types == 0xF7FFFFF9u);
    gAsserts = 0;
    CHECK(TheFamilyDescription[3] == 0x70676d74u && TheFamilyDescription[6] == 4 &&
          sizeof TheFamilyDescription == 0x74);

    /* defaults: everything off, sleep; nothing is timed */
    CHECK(get(kPMSettingDiskSeconds) == 0 && get(kPMSettingDisplaySeconds) == 0 &&
          get(kPMSettingIdleSeconds) == 0 && get(kPMSettingIdleKind) == 3);

    /* selectors 4, 5: manage a display; 0: monitor a drive; 2: notices */
    shown = manage_display(display, 201, 11);
    CHECK(device_request(kPMSelMonitorUsage, drive, 202, 22, 0) == 0 && gReply.size == 4);
    disk = gReply.value;
    CHECK(device_request(kPMSelNotifyStateChange, display, 203, 33, kPMNotifyAlwaysMask | 7) == 0);
    notify = gReply.value;
    CHECK(device_request(kPMSelNotifyStateChange, display, 204, 44, kPMNotifyAfterMask | 1) == 0);
    notify2 = gReply.value;
    CHECK(notify && notify2 && disk && shown);
    CHECK(active_timers() == 0 && gSetCalls == 0 && gPendingCount == 0);
    advance(3600000);
    CHECK(gSentCount == 0 && gPendingCount == 0);

    /* error codes and reply sizes */
    CHECK(device_request(kPMSelMonitorUsage, drive, 202, 22, 0) == -9999 && gReply.size == 0);
    CHECK(device_request(kPMSelManageDeviceState, display, 1, 1, 0) == -9998 && gReply.size == 0);
    CHECK(request(kPMSelStopMonitoring, 12345, 0, 0) == -666);
    CHECK(request(kPMSelStopNotification, 12345, 0, 0) == -666);
    CHECK(request(kPMSelStopManaging, 12345, 0, 0) == -666);
    CHECK(request(kPMSelNewDeviceState, 12345, 0, 56) == -666);
    CHECK(request(kPMSelNewDeviceState, disk, 0, 56) == -666);
    CHECK(device_request(kPMSelMakeUsable, other, 0, 0, 0) == -10000);
    CHECK(device_request(kPMSelDisable, other, 0, 0, 0) == -10000);
    CHECK(device_request(kPMSelEnable, other, 0, 0, 0) == -10000);
    CHECK(request(12, 0, 0, 0) == -1 && request(0x104, 0, 0, 0) == -1 && gReply.size == 0);
    { PMAPIMessage m; memset(&m, 0, sizeof m); CHECK(send_message(&m, 0x20) == -1); }

    /* a bad state table is refused, a good one restores the device */
    asserts = gAsserts;
    CHECK(request(kPMSelNewDeviceState, shown, 0, 4) == -9996);
    CHECK(request(kPMSelNewDeviceState, shown, 0, 100000) == -9996 && gAsserts == asserts + 2);
    gTable = kDisplayTable; gTableSize = sizeof kDisplayTable;
    CHECK(request(kPMSelNewDeviceState, shown, 0x78787878u, sizeof kDisplayTable) == -9996);
    CHECK(request(kPMSelNewDeviceState, shown, 0x6f6e2d2du, sizeof kDisplayTable) == 0);

    /* restart and idle states without a platform plug-in */
    CHECK(request(kPMSelRestart, 0, 0, 0) == -1 && request(kPMSelEnterIdleState, 1, 0, 0) == -1);

    /* the platform and domain plug-ins arrive */
    {
        PMDevNMessage m;
        PMRegRef plug = ref_of(9, 0);
        uint32_t one = 1, domn = 0x646f6d6eu, ptfm = 0x7074666du;
        for (i = 0; i < 2; i++) {
            memcpy(gDesc + i * 0x80 + 0x70, &one, 4);
            memcpy(gDesc + i * 0x80 + 0x78, i ? &ptfm : &domn, 4);
            gDriverPtr[i].locator = &gDriverPtr[i];
        }
        memset(&m, 0, sizeof m);
        m.adminMessageType = 1; m.subMessageType = 1; m.device = &plug; m.returnPermission = 5;
        g.admin.mcb.message = ++gNextMessage;
        g.admin.mcb.contents = &m;
        gLive += 0;
        i = gLive;
        pm_event(PM_EV_ADMIN, &g.admin, 0);
        CHECK(gReply.status == 0 && gReply.size == 0 && m.returnPermission == 0);
        CHECK(gInitReports == 2 && gInitStatus == 0 && gLive == i && g.platform == gPlatformTable);
        m.subMessageType = 2;
        g.admin.mcb.message = ++gNextMessage;
        pm_event(PM_EV_ADMIN, &g.admin, 0);
        CHECK(gReply.status == 0 && gInitReports == 2);
        m.adminMessageType = 3;
        g.admin.mcb.message = ++gNextMessage;
        pm_event(PM_EV_ADMIN, &g.admin, 0);
        CHECK(gReply.status == -1);
        g.other.mcb.message = ++gNextMessage;
        pm_event(PM_EV_OTHER, &g.other, 0);
        CHECK(gReply.status == -1 && gReply.message == gNextMessage);
    }
    CHECK(request(kPMSelRestart, 0, 0, 0) == 0 && gCalledRoutine == 14);
    gCalledRoutine = 0;                  /* sleep is the server's own: the plug-in's routine is not called */
    CHECK(request(kPMSelEnterIdleState, 3, 0, 0) == 0 && gCalledRoutine == 0 && g.asleep);
    CHECK(request(kPMSelEnterIdleState, 1, 0, 0) == 0 && gCalledRoutine == 13 && !g.asleep);
    CHECK(request(kPMSelEnterIdleState, 2, 0, 0) == -4 && request(kPMSelEnterIdleState, 7, 0, 0) == -50);
    CHECK(g.halting == 1);               /* after a restart or shutdown request no disk is rested */
    g.halting = 0;                       /* the machine here goes on */

    /* settings: minimum, 0 = off, idle never shorter than the others */
    CHECK(request(kPMSelGetSetting, 99, 0, 0) == -50 && set(99, 1) == -50);
    CHECK(set(kPMSettingIdleSeconds, 5) == 0 && get(kPMSettingIdleSeconds) == 60);
    CHECK(set(kPMSettingDiskSeconds, 600) == 0 && get(kPMSettingIdleSeconds) == 600);
    CHECK(set(kPMSettingIdleSeconds, 100) == 0 && get(kPMSettingIdleSeconds) == 600);
    CHECK(set(kPMSettingDiskSeconds, 0) == 0 && set(kPMSettingIdleSeconds, 0) == 0);
    CHECK(get(kPMSettingIdleSeconds) == 0);
    CHECK(set(kPMSettingDisplaySeconds, 0xFFFFFFFFu) == 0 &&
          get(kPMSettingDisplaySeconds) == kPMMaximumSeconds);
    CHECK(set(kPMSettingDisplaySeconds, 0) == 0);
    CHECK(set(kPMSettingIdleKind, 2) == -4 && set(kPMSettingIdleKind, 4) == -50);
    CHECK(set(kPMSettingIdleKind, 1) == 0 && get(kPMSettingIdleKind) == 1);
    CHECK(set(kPMSettingAutoSleepDisabled, 9) == 0 && get(kPMSettingAutoSleepDisabled) == 1);
    CHECK(active_timers() == 0);

    /* display: one step per period, notices before and after, back to highest on activity */
    CHECK(set(kPMSettingDisplaySeconds, 1) == 0 && get(kPMSettingDisplaySeconds) == 60);
    CHECK(active_timers() == 1);
    gSentCount = 0;
    advance(59999);
    CHECK(gSentCount == 0);
    advance(1);
    CHECK(gSentCount == 4);
    SENT(0, 203, 3, 33, kPMNotifyBeforeMask);
    SENT(1, 201, 2, 11, 0x73757370u);                        /* on -> suspend */
    SENT(2, 203, 3, 33, kPMNotifyAfterMask);
    SENT(3, 204, 3, 44, kPMNotifyAfterMask);
    gSentCount = 0;
    advance(60000);
    CHECK(gSentCount == 4); SENT(1, 201, 2, 11, 0x7374616eu);
    gSentCount = 0;
    advance(60000);
    CHECK(gSentCount == 4); SENT(1, 201, 2, 11, 0x6f66662du);
    gSentCount = 0;
    CHECK(active_timers() == 0);                             /* lowest state: nothing left to time */
    advance(600000);
    CHECK(gSentCount == 0);
    CHECK(request(kPMSelUserActivity, kPMNetworkActivity, 0, 0) == 0 && gSentCount == 0);
    CHECK(request(kPMSelUserActivity, kPMUserActivity, 0, 0) == 0 && gSentCount == 4);
    SENT(1, 201, 2, 11, 0x6f6e2d2du);
    CHECK(gReply.size == 4 && gReply.value == AbsoluteToTicks(0, gNow) && active_timers() == 1);
    CHECK(request(kPMSelGetLastActivity, kPMUserActivity, 0, 0) == 0 &&
          gReply.value == AbsoluteToTicks(0, gNow));
    CHECK(request(kPMSelGetLastActivity, 4, 0, 0) == -50 && request(kPMSelUserActivity, 4, 0, 0) == -50);

    /* activity postpones without setting a timer each time */
    gSentCount = 0;
    i = gSetCalls;
    advance(30000);
    CHECK(request(kPMSelUserActivity, kPMOverallActivity, 0, 0) == 0 && gSetCalls == i);
    advance(59999);
    CHECK(gSentCount == 0 && gSetCalls == i + 1);
    advance(1);
    CHECK(gSentCount == 4);

    /* MakeUsable */
    gSentCount = 0;
    CHECK(device_request(kPMSelMakeUsable, display, 0, 0, 0) == 0 && gSentCount == 4);
    SENT(1, 201, 2, 11, 0x6f6e2d2du);
    gSentCount = 0;
    CHECK(device_request(kPMSelMakeUsable, display, 0, 0, 0) == 0 && gSentCount == 0);

    /* disable count */
    CHECK(device_request(kPMSelDisable, display, 0, 0, 0) == 0);
    CHECK(device_request(kPMSelDisable, display, 0, 0, 0) == 0 && active_timers() == 0);
    advance(600000);
    CHECK(gSentCount == 0);
    CHECK(device_request(kPMSelEnable, display, 0, 0, 0) == 0 && active_timers() == 0);
    CHECK(device_request(kPMSelEnable, display, 0, 0, 0) == 0 && active_timers() == 1);
    asserts = gAsserts;
    CHECK(device_request(kPMSelEnable, display, 0, 0, 0) == 0 && gAsserts == asserts + 1);
    advance(60000);
    CHECK(gSentCount == 4);

    /* dimming control, then time off, restore the display */
    gSentCount = 0;
    CHECK(set(kPMSettingDimmingDisabled, 1) == 0 && gSentCount == 4 && active_timers() == 0);
    CHECK(set(kPMSettingDimmingDisabled, 0) == 0 && active_timers() == 1);
    advance(60000);
    gSentCount = 0;
    CHECK(set(kPMSettingDisplaySeconds, 0) == 0 && gSentCount == 4 && active_timers() == 0);

    /* refusals: one "before", the attempts, then the two "after" notices; never an assertion */
    {
        const PMDevice *d = pm_from_ref(shown);
        asserts = gAsserts;
        CHECK(set(kPMSettingDisplaySeconds, 60) == 0);

        gRefuse[0] = SUSP; gRefuse[1] = STAN;            /* the 7100: only on and off */
        gSentCount = 0;
        advance(60000);
        CHECK(gSentCount == 6 && d->current->id == OFF && (d->bits & PM_DIMMED) && active_timers() == 0);
        SENT(1, 201, 2, 11, SUSP);
        SENT(2, 201, 2, 11, STAN);
        SENT(3, 201, 2, 11, OFF);
        CHECK(gSent[0].code == kPMNotifyStateChangeMessage && gSent[4].code == kPMNotifyStateChangeMessage &&
              gSent[5].code == kPMNotifyStateChangeMessage);
        gSentCount = 0;
        pm_event(kPMUserActivityNotice, 0, 0);
        CHECK(gSentCount == 4 && d->current->id == ON && !(d->bits & PM_DIMMED) && active_timers() == 1);

        gRefuse[1] = 0;                                  /* only suspend */
        gSentCount = 0;
        advance(60000);
        CHECK(gSentCount == 5 && d->current->id == STAN && (d->bits & PM_DIMMED));
        gSentCount = 0;
        advance(60000);
        CHECK(gSentCount == 4 && d->current->id == OFF);
        pm_event(kPMUserActivityNotice, 0, 0);

        gRefuse[1] = STAN; gRefuse[2] = OFF;             /* everything: stays on, tried again each period */
        for (i = 0; i < 2; i++) {
            gSentCount = 0;
            advance(60000);
            CHECK(gSentCount == 6 && d->current->id == ON && !(d->bits & PM_DIMMED) && active_timers() == 1);
        }
        gSentCount = 0;
        pm_event(kPMUserActivityNotice, 0, 0);
        CHECK(gSentCount == 0);

        gRefuse[0] = gRefuse[1] = gRefuse[2] = 0;        /* "on" refused at restore */
        advance(60000);
        CHECK(d->current->id == SUSP && (d->bits & PM_DIMMED));
        gRefuse[0] = ON;
        gSentCount = 0;
        pm_event(kPMUserActivityNotice, 0, 0);
        CHECK(gSentCount == 4 && d->current->id == SUSP && (d->bits & PM_DIMMED));
        gSentCount = 0;
        CHECK(device_request(kPMSelMakeUsable, display, 0, 0, 0) == 0);
        CHECK(gSentCount == 4 && d->current->id == SUSP && (d->bits & PM_DIMMED));
        gRefuse[0] = 0;
        advance(1000);
        gSentCount = 0;
        pm_event(kPMUserActivityNotice, 0, 0);
        CHECK(gSentCount == 4 && d->current->id == ON && !(d->bits & PM_DIMMED));

        gSendResult = -1;                                /* clients and family all answer with errors */
        advance(60000);
        CHECK(d->current->id == ON && !(d->bits & PM_DIMMED));
        gSendResult = 0;
        CHECK(gAsserts == asserts);
    }
    CHECK(set(kPMSettingDisplaySeconds, 0) == 0);

    /* a stale timer notification does nothing */
    gSentCount = 0;
    pm_event(PM_EV_DISPLAY, (void *)(uintptr_t)0, 0);
    pm_event(PM_EV_POLL, (void *)(uintptr_t)0, 0);
    CHECK(gSentCount == 0 && gPendingCount == 0);

    /* disk: polled every 10 s only while a time is set, and only categorised devices */
    CHECK(device_request(kPMSelMonitorUsage, other, 205, 55, 0) == 0);
    plain = gReply.value;
    CHECK(set(kPMSettingDiskSeconds, 60) == 0 && active_timers() == 1);
    advance(9999);
    CHECK(gPendingCount == 0);
    advance(1);
    CHECK(gPendingCount == 1 && gPending[0].object == 202 && gPending[0].message.messageCode == 1 &&
          gPending[0].message.refCon == 22);
    advance(10000);
    CHECK(gPendingCount == 1);                               /* one request out at a time */
    answer(0, 5);
    CHECK(pm_from_ref(disk)->idlePolls == 0);
    advance(10000);
    CHECK(gPendingCount == 1);
    answer(0, 5);
    CHECK(pm_from_ref(disk)->idlePolls == 1);
    CHECK(set(kPMSettingSpindownDisabled, 1) == 0 && active_timers() == 0);
    CHECK(set(kPMSettingSpindownDisabled, 0) == 0 && active_timers() == 1);

    /* a disk rests after its count stood still for the disk time, and wakes when it moves */
    {
        static const uint32_t diskTable[8] = { 0, 2, 0x6f6e2d2du, 100, 0x200, 0x7374616eu, 10, 0 };
        const uint32_t REST = 0x7374616eu;
        PMDevice *d;
        int k, n;
        CHECK(device_request(kPMSelManageDeviceState, drive, 301, 77, 0) == 0);
        gTable = diskTable; gTableSize = sizeof diskTable;
        CHECK(request(kPMSelNewDeviceState, disk, ON, sizeof diskTable) == 0);
        d = pm_from_ref(disk);
        CHECK(!(d->bits & (PM_DISPLAY | PM_RESTING)) && d->current->id == ON);
        gSentCount = 0;
        for (k = 0; k < 5; k++) { advance(10000); answer(0, 5); }
        CHECK(gSentCount == 0 && !(d->bits & PM_RESTING));
        advance(10000); answer(0, 5);
        CHECK(gSentCount == 1 && (d->bits & PM_RESTING) && d->current->id == REST);
        SENT(0, 301, 2, 77, REST);
        for (k = 0; k < 20; k++) { advance(10000); answer(0, 5); }
        pm_event(kPMUserActivityNotice, 0, 0);
        CHECK(gSentCount == 1);                          /* once, and user activity leaves it alone */
        advance(10000); answer(0, 6);
        CHECK(gSentCount == 2 && !(d->bits & PM_RESTING) && d->current->id == ON);
        SENT(1, 301, 2, 77, ON);

        /* a refusal: asked again after another full time, not before */
        gRefuse[0] = REST;
        gSentCount = 0;
        for (k = 0; k < 17; k++) { advance(10000); answer(0, 6); }
        CHECK(gSentCount == 2 && !(d->bits & PM_RESTING) && d->current->id == ON);
        gRefuse[0] = 0;

        /* MakeUsable, then Restart and Shutdown, wake it; after those it is not rested again */
        for (n = 0; n < 3; n++) {
            g.halting = 0;
            d->idlePolls = 0;
            for (k = 0; k < 6; k++) { advance(10000); answer(0, 6); }
            CHECK((d->bits & PM_RESTING) != 0);
            gSentCount = 0; gCalledRoutine = 0;
            if (n == 0)
                CHECK(device_request(kPMSelMakeUsable, drive, 0, 0, 0) == 0);
            else if (n == 1)
                CHECK(request(kPMSelRestart, 0, 0, 0) == 0 && gCalledRoutine == 14);
            else
                CHECK(request(kPMSelEnterIdleState, 1, 0, 0) == 0 && gCalledRoutine == 13);
            CHECK(gSentCount == 1 && !(d->bits & PM_RESTING));
            SENT(0, 301, 2, 77, ON);
        }
        gSentCount = 0;
        for (k = 0; k < 20; k++) { advance(10000); answer(0, 6); }
        CHECK(gSentCount == 0 && g.halting == 1);
        g.halting = 0;
        CHECK(request(kPMSelStopManaging, disk, 0, 0) == 0);

        /* time 0: nothing is polled and nothing is sent */
        CHECK(set(kPMSettingDiskSeconds, 0) == 0 && active_timers() == 0);
        advance(3600000);
        CHECK(gSentCount == 0 && gPendingCount == 0);
        CHECK(set(kPMSettingDiskSeconds, 60) == 0);
    }

    /* removal with a request outstanding: the record lives until the reply */
    advance(10000);
    CHECK(gPendingCount == 1);
    i = gLive;
    CHECK(request(kPMSelStopMonitoring, disk, 0, 0) == 0 && gLive == i && active_timers() == 0);
    answer(0, 9);
    CHECK(gLive == i - 1 && pm_from_ref(disk) == 0);
    CHECK(set(kPMSettingDiskSeconds, 0) == 0 && request(kPMSelStopMonitoring, plain, 0, 0) == 0);

    /* selectors 3 and 6; the records go away */
    CHECK(request(kPMSelStopNotification, notify, 0, 0) == 0);
    CHECK(request(kPMSelStopManaging, shown, 0, 0) == 0 && pm_from_ref(shown) != 0);
    CHECK(request(kPMSelStopNotification, notify2, 0, 0) == 0);
    CHECK(pm_from_ref(shown) == 0 && g.devices == 0 && gLive == 0);

    /* two managed devices, one not a display */
    {
        static const uint32_t plainTable[8] = { 1, 2, 0x686f6920u, 2, 0x207, 0x6c6f2020u, 1, 0x100 };
        PMRegRef second = ref_of(4, 0);
        (void)manage_display(display, 201, 11);
        CHECK(device_request(kPMSelManageDeviceState, second, 301, 1, 0) == 0);
        gTable = plainTable; gTableSize = sizeof plainTable;
        CHECK(request(kPMSelNewDeviceState, gReply.value, 0x686f6920u, sizeof plainTable) == 0);
        CHECK(set(kPMSettingDisplaySeconds, 60) == 0);
        gSentCount = 0;
        advance(60000);
        CHECK(gSentCount == 1);
        SENT(0, 201, 2, 11, 0x73757370u);
    }

    /* activity notices from the kernel queue (one display still managed, time 60 s, currently dimmed) */
    {
        int sets, cancels, live;
        uint32_t start;
        pm_event(kPMUserActivityNotice, 0, 0);
        CHECK(set(kPMSettingDisplaySeconds, 60) == 0);
        /* not dimmed: only the times move */
        advance(30000);
        sets = gSetCalls; cancels = gCancelCalls; live = gLive; gSentCount = 0;
        pm_event(kPMUserActivityNotice, 0, 0);
        CHECK(g.lastActivity[kPMUserActivity].lo == gNow && g.periodStart.lo == gNow);
        CHECK(gSetCalls == sets && gCancelCalls == cancels && gSentCount == 0 && gLive == live);
        advance(59999);                  /* the old timer fires on the way and moves to the new period */
        CHECK(gSentCount == 0);
        advance(1);
        CHECK(gSentCount == 1);
        SENT(0, 201, 2, 11, 0x73757370u);
        /* dimmed: highest state at once, full period re-armed */
        advance(10000);
        gSentCount = 0; sets = gSetCalls;
        pm_event(kPMUserActivityNotice, 0, 0);
        start = gNow;
        CHECK(gSentCount == 1 && gSetCalls == sets + 1 && active_timers() == 1 && g.display.due.lo == start + 60000);
        SENT(0, 201, 2, 11, 0x6f6e2d2du);
        gSentCount = 0;
        advance(59999);
        CHECK(gSentCount == 0);
        advance(1);                      /* one full period after the restore: the first step again */
        CHECK(gSentCount == 1);
        SENT(0, 201, 2, 11, 0x73757370u);
        /* dimming off */
        CHECK(set(kPMSettingDisplaySeconds, 0) == 0);
        gSentCount = 0; sets = gSetCalls; cancels = gCancelCalls; live = gLive;
        advance(5000);
        pm_event(kPMUserActivityNotice, 0, 0);
        CHECK(gSentCount == 0 && gSetCalls == sets && gCancelCalls == cancels && gLive == live &&
              active_timers() == 0);
    }

    light_sleep();

    /* a sender without room for the word still gets the status */
    {
        uint32_t room;
        for (room = 0; room < 4; room += 2) {
            gRoom = room;
            CHECK(request(kPMSelUserActivity, kPMUserActivity, 0, 0) == 0 && gReply.size == 0);
            CHECK(request(kPMSelGetSetting, kPMSettingDiskSeconds, 0, 0) == 0 && gReply.size == 0);
            CHECK(request(kPMSelGetLastActivity, kPMUserActivity, 0, 0) == 0);
        }
        gRoom = 4;
    }

    /* no memory */
    gFailAlloc = 1;
    CHECK(device_request(kPMSelMonitorUsage, ref_of(8, 0), 1, 1, 0) == -666 && gReply.size == 0);
    CHECK(device_request(kPMSelNotifyStateChange, display, 1, 1, kPMNotifyAlwaysMask | 1) == -666);
    gFailAlloc = 0;

    CHECK(gTableReceives == 7);
    printf("power_server: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
