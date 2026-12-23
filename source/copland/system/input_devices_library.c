/*
 * input_devices_library.c: the InputDevices library of Copland D11E4 (Mac OS Folder:System Libraries),
 * its 7 names. Each call is a 20-byte message to InputDevicesServer, as D11E4's library sends it.
 *
 * One addition: when InputDevGetEvents delivers events, the power server is told that the user is
 * active, so it can dim or idle only an unused machine.
 */
#include "power_management.h"     /* the activity notice and the name of the power server's queue */

typedef int32_t OSStatus;
typedef struct IDRegRef { uint32_t word[4]; } IDRegRef;          /* RegEntryRef, and IODeviceRef */
typedef struct IDTime { uint32_t hi, lo; } IDTime;               /* AbsoluteTime */
typedef struct IDMessage { uint32_t selector, word[4]; } IDMessage;

extern void DebugStr(const char *message);
extern void DebugAssert(uint32_t signature, uint32_t options, const char *assertion, const char *label,
                        const char *error, const char *file, int32_t line, OSStatus value);
extern OSStatus SendMessageSync(uint32_t object, uint32_t type, const void *contents, uint32_t size,
                                void *reply, uint32_t *replySize, uint32_t options, int32_t timeOut);
extern OSStatus NotifyKernelQueue(uint32_t queue, void *p1, void *p2, void *p3);
extern OSStatus RegLookupEntry(uint32_t txn, const IDRegRef *root, const char *path, IDRegRef *entry);
extern OSStatus RegGetProperty(uint32_t txn, const IDRegRef *entry, const char *name, uint32_t instance,
                               void *value, uint32_t *size);
extern void     UpTime(IDTime *now);                             /* the result comes back by address */
extern uint32_t AbsoluteToTicks(uint32_t hi, uint32_t lo);

enum { kGetEvents = 1, kGetDeviceData = 2, kOpen = 3, kClose = 4 };
enum { kReportTicks = 60 };
#define ID_SIGNATURE 0x496E4476u                                 /* 'InDv' */

static uint32_t gServer;                                         /* InputDevicesServer's object */
static uint32_t gPowerQueue;                                     /* 0: not found yet */
static uint32_t gLastReport = 0u - kReportTicks;                 /* so that the first event reports */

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

OSStatus InputDevGetDeviceData(uint32_t requestCount, uint32_t *totalCount, void *deviceData)
{
    uint32_t reply[2] = { 0, 0 };
    if (deviceData == 0) {
        DebugAssert(ID_SIGNATURE, 0, "deviceData != 0", "BadParms", 0, "InputDevices", 0, 0);
        return -50;                                              /* paramErr */
    }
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
    return err;
}

OSStatus InputDevClose(uint32_t connection)
{
    return id_send(kClose, connection, 0, 0, 0, 0);
}

OSStatus InputDevGetEvents(uint32_t connection, int32_t timeOut, uint32_t bufferSize, void *events,
                           uint32_t *count, uint32_t *additionalSize)
{
    uint32_t reply[2] = { 0, 0 };
    /* timeOut is for the server to wait on; the send itself waits for ever */
    OSStatus err = id_send(kGetEvents, connection, (uint32_t)timeOut, bufferSize,
                           (uint32_t)(uintptr_t)events, reply);
    *count = reply[0];
    *additionalSize = reply[1];
    if (err == 0 && reply[0] != 0)
        id_report_activity();
    return err;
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
