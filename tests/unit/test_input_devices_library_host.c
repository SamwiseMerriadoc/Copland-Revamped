/*
 * Host test of the InputDevices library (source/copland/system/input_devices_library.c), compiled as
 * it is against a fake kernel, registry and clock: the message of every call, the results passed
 * through, the user activity notice, and the filter's path: repeat, the reader task, the settings.
 */
#ifdef _MSC_VER
/* function address as data pointer */
#pragma warning(disable : 4054 4152)
#endif
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* a message carries 32 bits: the fake server finds the buffer of a call here */
static void *gBuffers[8];
static unsigned gBufferCount;
static unsigned address_of(void *p);
#define ID_ADDRESS(p) address_of((void *)(p))

#include "../../source/copland/system/input_devices_library.c"

static unsigned address_of(void *p)
{
    uintptr_t n = (uintptr_t)p;
    if (n < 0x10000u)
        return (unsigned)n; /* the made-up addresses of the message tests */
    gBuffers[gBufferCount % 8] = p;
    return 0x10000u + gBufferCount++ % 8;
}

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static IDMessage gMessage;
static int       gSends, gDebugStrs, gAsserts, gClocks, gServerLookups, gPowerLookups, gNotices;
static OSStatus  gSendResult, gNoticeResult, gServerError, gPowerEntryError, gPowerPropertyError;
static uint32_t  gReply[2], gTicks, gQueueId, gNoticedQueue;

static uint32_t gRecords, gRecordBytes[25];
static int gNoTimeLimit, gServerAt;
static const OSStatus *gServerResults;
static void (*gOnGet)(void);                 /* what another task does while a GetEvents call is blocked */
/* the network stack's entropy queue (entry "NetEntropy", property "Queue"): present only when gEntropyEntryError == 0 */
static int       gEntropyLookups, gEntropyNotices;
static OSStatus  gEntropyEntryError = -2538, gEntropyPropertyError, gEntropyNoticeResult;
static uint32_t  gEntropyQueueId = 700, gEntropyP1, gEntropyP2, gEntropyP3;
static uint32_t gQueueNotices[64];           /* notices of the filter's own queues, by queue - 1000 */

void DebugStr(const char *message)
{
    CHECK((size_t)(unsigned char)message[0] == strlen(message + 1));
    gDebugStrs++;
}

void DebugAssert(uint32_t signature, uint32_t options, const char *assertion, const char *label,
                 const char *error, const char *file, int32_t line, OSStatus value)
{
    (void)assertion; (void)label; (void)file; (void)line;
    CHECK(signature == 0x496E4476u && options == 0 && error == 0 && value == 0);
    gAsserts++;
}

OSStatus SendMessageSync(uint32_t object, uint32_t type, const void *contents, uint32_t size, void *reply,
                         uint32_t *replySize, uint32_t options, int32_t timeOut)
{
    CHECK(object == (gServerError ? 0u : 77u) && type == 0 && size == 20 && options == 0);
    CHECK(replySize && *replySize == 8 && timeOut == 0x7FFFFFFF);
    memcpy(&gMessage, contents, sizeof gMessage);
    if (reply)
        memcpy(reply, gReply, sizeof gReply);
    if (gMessage.selector == kGetEvents && gMessage.word[3] >= 0x10000u && gRecords) {
        CHECK(gMessage.word[1] == 0x7FFFFFFFu || !gNoTimeLimit); /* the server never gets a time limit */
        memcpy(gBuffers[(gMessage.word[3] - 0x10000u) % 8], gRecordBytes, gMessage.word[2]);
    }
    if (gMessage.selector == kGetEvents && gOnGet) {
        void (*on)(void) = gOnGet;
        OSStatus err;
        gOnGet = 0;
        on();
        err = gServerResults && gServerAt < 4 ? gServerResults[gServerAt++] : gSendResult;
        return err;
    }
    if (gServerResults && gServerAt < 4)
        return gServerResults[gServerAt++];
    gSends++;
    return gSendResult;
}

OSStatus RegLookupEntry(uint32_t txn, const IDRegRef *root, const char *path, IDRegRef *entry)
{
    int power = !strcmp(path, "PowerManagement");
    if (!strcmp(path, "NetEntropy")) {
        memset(entry, 0, sizeof *entry);
        entry->word[0] = 2;
        gEntropyLookups++;
        return gEntropyEntryError;
    }
    CHECK(txn == 0 && root == 0 && (power || !strcmp(path, ":Families:family-tree:InputDev")));
    memset(entry, 0, sizeof *entry);
    entry->word[0] = (uint32_t)power;
    if (power) {
        gPowerLookups++;
        return gPowerEntryError;
    }
    gServerLookups++;
    return gServerError;
}

static int read_settings_property(const char *name, void *value, uint32_t *size);

OSStatus RegGetProperty(uint32_t txn, const IDRegRef *entry, const char *name, uint32_t instance, void *value,
                        uint32_t *size)
{
    if (!strcmp(name, "InputSettings"))
        return read_settings_property(name, value, size);
    CHECK(txn == 0 && instance == 0 && *size == 4);
    if (entry->word[0] == 2) {
        CHECK(!strcmp(name, "Queue"));
        *(uint32_t *)value = gEntropyQueueId;
        return gEntropyPropertyError;
    }
    if (entry->word[0]) {
        CHECK(!strcmp(name, "user-activity"));
        *(uint32_t *)value = gQueueId;
        return gPowerPropertyError;
    }
    CHECK(!strcmp(name, "ObjectID"));
    *(uint32_t *)value = 77;
    return 0;
}

void UpTime(IDTime *now)
{
    now->hi = 5;
    now->lo = gTicks;
    gClocks++;
}

uint32_t AbsoluteToTicks(uint32_t hi, uint32_t lo)
{
    CHECK(hi == 5);
    return lo;
}

OSStatus NotifyKernelQueue(uint32_t queue, void *p1, void *p2, void *p3)
{
    if (queue == gEntropyQueueId) { /* the network stack's entropy queue: the time words only, p3 is 0 */
        gEntropyP1 = (uint32_t)(uintptr_t)p1; gEntropyP2 = (uint32_t)(uintptr_t)p2; gEntropyP3 = (uint32_t)(uintptr_t)p3;
        gEntropyNotices++;
        return gEntropyNoticeResult;
    }
    if (queue > 1000) { /* the filter's own queues */
        gQueueNotices[(queue - 1000u) % 64]++;
        return 0;
    }
    CHECK(p1 == (void *)7 && p2 == 0 && p3 == 0);
    gNoticedQueue = queue;
    gNotices++;
    return gNoticeResult;
}

/* ---- the parts the filter needs ----------------------------------------------------------------- */
static uint8_t  gSettings[kIsBytes];
static int      gHaveSettings, gTasks, gWaits, gQueues, gTaskFails;
static int32_t  gLastWait;
static void   (*gOnWait)(uint32_t queue, int32_t timeOut);
static OSStatus gWaitResult;

int32_t RegSetProperty(uint32_t txn, const IsRegRef *entry, const char *name, uint32_t instance, const void *value,
                       uint32_t size)
{
    (void)txn; (void)entry; (void)name; (void)instance;
    if (!gHaveSettings)
        return -2547;
    memcpy(gSettings, value, size);
    return 0;
}

int32_t RegCreateProperty(uint32_t txn, const IsRegRef *entry, const char *name, const void *value, uint32_t size,
                          uint32_t options, void *instance)
{
    (void)txn; (void)entry; (void)name; (void)options; (void)instance;
    memcpy(gSettings, value, size);
    gHaveSettings = 1;
    return 0;
}

int32_t FixMul(int32_t a, int32_t b)
{
    return (int32_t)(((int64_t)a * b) / 0x10000);
}

int32_t FixDiv(int32_t a, int32_t b)
{
    return (int32_t)(((int64_t)a * 0x10000) / b);
}

OSStatus CreateTask(uint32_t name, uint32_t process, const void *entry, void *parameter, void *stack,
                    uint32_t stackSize, const void *notification, uint32_t options, uint32_t *task)
{
    (void)name; (void)parameter; (void)stack; (void)notification; (void)options;
    CHECK(process == 9 && entry != 0 && stackSize >= 0x1000);
    *task = 5;
    gTasks++;
    return gTaskFails ? -1 : 0;
}

uint32_t CurrentKernelProcessID(void)
{
    return 9;
}

OSStatus CreateKernelQueue(uint32_t options, uint32_t *queue)
{
    (void)options;
    *queue = 1000u + (uint32_t)++gQueues;
    return 0;
}

OSStatus DeleteKernelQueue(uint32_t queue)
{
    CHECK(queue > 1000);
    return 0;
}

OSStatus WaitOnKernelQueue(uint32_t queue, void **p1, void **p2, void **p3, int32_t timeOut)
{
    *p1 = *p2 = *p3 = 0;
    gWaits++;
    gLastWait = timeOut;
    if (gOnWait)
        gOnWait(queue, timeOut);
    return gWaitResult;
}

OSStatus CreateLock(IDLock *lock, uint32_t options)
{
    (void)options;
    lock->word[0] = 1;
    return 0;
}

static int gLocked;

OSStatus BeginLockedSection(IDLock *lock)
{
    CHECK(lock->word[0] == 1 && !gLocked);
    gLocked = 1;
    return 0;
}

OSStatus EndLockedSection(IDLock *lock)
{
    CHECK(lock->word[0] == 1 && gLocked);
    gLocked = 0;
    return 0;
}

#define PTR(n) ((void *)(uintptr_t)(n))
#define MESSAGE(s, a, b, c, d) CHECK(gMessage.selector == (s) && gMessage.word[0] == (a) && \
    gMessage.word[1] == (b) && gMessage.word[2] == (c) && gMessage.word[3] == (d))

static int read_settings_property(const char *name, void *value, uint32_t *size)
{
    (void)name;
    if (!gHaveSettings)
        return -2547;
    memcpy(value, gSettings, *size);
    return 0;
}

/* one key record from the fake server */
static void serve_key(uint32_t code, uint32_t state)
{
    memset(gRecordBytes, 0, sizeof gRecordBytes);
    gRecordBytes[0] = 20;
    gRecordBytes[3] = 1;
    ((uint8_t *)gRecordBytes)[16] = (uint8_t)code;
    ((uint8_t *)gRecordBytes)[17] = (uint8_t)state;
    gRecords = 1;
    gReply[0] = 1;
    gReply[1] = 0;
}

static IdConn *gWaiting;

/* what the reader task does when the device delivers: fills the slot and says so */
static void reader_delivers(uint32_t queue, int32_t timeOut)
{
    uint32_t i;
    (void)timeOut;
    CHECK(queue == gWaiting->queue);
    serve_key(0, 0);
    for (i = 0; i < kStageWords; i++)
        gWaiting->raw[i] = gRecordBytes[i];
    gWaiting->rawCount = 1;
    gWaiting->rawStatus = 0;
    gWaiting->ready = 1;
}

static void time_passes(uint32_t queue, int32_t timeOut)
{
    (void)queue;
    gTicks += (uint32_t)timeOut * 60u / 1000u;
}

static void test_filter_path(void)
{
    uint32_t connection = 0, count = 0, more = 0, buffer[25];
    const uint8_t *b = (const uint8_t *)buffer;
    InputSettings s;
    IDRegRef dev = { { 1, 2, 3, 4 } };

    CHECK(InputDevGetSettings(0) == -50 && InputDevSetSettings(0) == -50);
    CHECK(InputDevGetSettings(&s) == 0 && s.repeatDelay == 30 && s.maxGain == 0x20000);
    gSendResult = 0;
    gReply[0] = 100;
    CHECK(InputDevOpen(&dev, &connection) == 0 && connection == 100);
    gWaiting = id_find(100);
    CHECK(gWaiting != 0);
    if (!gWaiting)
        return;
    gNoTimeLimit = 1;

    /* a key down: handed out at once, no task yet */
    gEntropyEntryError = 0; gEntropyQueue = 0; gEntropyLook = 0u - kReportTicks; gEntropySent = 0; gEntropyNotices = 0;
    gTicks = 10000;
    serve_key(0, 1);
    CHECK(InputDevGetEvents(100, 0x7FFFFFFF, 100, buffer, &count, &more) == 0);
    CHECK(count == 1 && more == 0 && b[16] == 0 && b[17] == 1 && gTasks == 0);
    CHECK(gEntropyNotices == 1 && gEntropyP1 == 5 && gEntropyP2 == 10000 && gEntropyP3 == 0);   /* the driver's key: its time only */

    /* the next call needs a time: a task, and a wait of half a second; then the repeat */
    gOnWait = time_passes;
    gWaitResult = -30000; /* the wait ran out */
    CHECK(InputDevGetEvents(100, 0x7FFFFFFF, 100, buffer, &count, &more) == 0);
    CHECK(gTasks == 1 && count == 1 && b[17] == 2 && gLastWait >= 500 && gLastWait <= 520 && gTicks >= 10030);
    CHECK(gEntropyNotices == 1);                                  /* the repeat is the filter's own: no notice */

    /* the device delivers the key up through the task: the repeat ends */
    gOnWait = reader_delivers;
    gWaitResult = 0;
    CHECK(InputDevGetEvents(100, 0x7FFFFFFF, 100, buffer, &count, &more) == 0);
    CHECK(count == 1 && b[17] == 0 && gTasks == 1);

    /* a failed call of the device ends the connection with its error */
    gOnWait = 0;
    gWaiting->rawStatus = -2536;
    gWaiting->rawCount = 0;
    gWaiting->ready = 1;
    CHECK(InputDevGetEvents(100, 0x7FFFFFFF, 100, buffer, &count, &more) == -2536 && count == 0);
    CHECK(gWaiting->closing == 1 && id_find(100) == 0);

    /* the task itself: one delivery, then an error, then it leaves */
    {
        static const OSStatus results[4] = { 0, -5, -5, -5 };
        IdConn *c = &gConns[1];
        memset(c, 0, sizeof *c);
        c->connection = 101;
        c->inUse = 1;
        c->queue = 2001;
        c->go = 2002;
        serve_key(7, 1);
        gServerResults = results;
        gServerAt = 0;
        id_reader(c);
        CHECK(c->readerGone == 1 && c->ready == 1 && c->rawStatus == -5 && c->rawCount == 0 && gServerAt == 2);
        CHECK(((const uint8_t *)(const void *)c->raw)[16] == 7);
        gServerResults = 0;
        c->inUse = 0;
    }
}

static uint32_t gOtherConnection;

/* While the caller waits for its reader task, the device is closed and the server ends the reader's call. */
static void close_under_reader(uint32_t queue, int32_t timeOut)
{
    static const OSStatus ended[4] = { -2536, -2536, -2536, -2536 };
    uint32_t before;
    (void)timeOut;
    gOnWait = 0;
    CHECK(queue == gWaiting->queue);
    before = gQueueNotices[(queue - 1000u) % 64];
    CHECK(InputDevClose(gWaiting->connection) == 0);
    gServerResults = ended;
    gServerAt = 0;
    id_reader(gWaiting);
    gServerResults = 0;
    /* without this notice the caller would wait for ever */
    CHECK(gWaiting->readerGone == 1 && gQueueNotices[(queue - 1000u) % 64] == before + 1);
}

/* While the caller is blocked in the server's call, the device is closed and another one is opened. */
static void close_and_open_under_call(void)
{
    IDRegRef dev = { { 5, 6, 7, 8 } };
    uint32_t connection = 0;
    CHECK(InputDevClose(201) == 0);
    gReply[0] = 202;
    CHECK(InputDevOpen(&dev, &connection) == 0 && connection == 202);
    gOtherConnection = connection;
    {
        static const OSStatus ended[4] = { -2536, -2536, -2536, -2536 };
        gServerResults = ended;                  /* then the server ends the blocked call */
        gServerAt = 0;
    }
}

static void test_close(void)
{
    uint32_t connection = 0, count = 9, more = 9, buffer[25];
    const uint8_t *b = (const uint8_t *)buffer;
    IDRegRef dev = { { 1, 2, 3, 4 } };
    IdConn *c;
    int i;

    for (i = 0; i < kConnections; i++)
        gConns[i].inUse = 0;
    gSendResult = 0;
    gReply[0] = 200;
    gReply[1] = 0;
    CHECK(InputDevOpen(&dev, &connection) == 0);
    gWaiting = id_find(200);
    CHECK(gWaiting != 0);
    if (!gWaiting)
        return;

    /* a key held down, and the reader task started for its repeat */
    gTicks = 20000;
    serve_key(0, 1);
    CHECK(InputDevGetEvents(200, kForever, 100, buffer, &count, &more) == 0 && count == 1);
    gOnWait = time_passes;
    gWaitResult = -30000;
    CHECK(InputDevGetEvents(200, kForever, 100, buffer, &count, &more) == 0 && b[17] == 2);
    CHECK(gWaiting->hasReader == 1 && gWaiting->users == 0);

    /* the caller's own time runs out before the repeat: no event and no error */
    gOnWait = 0;
    CHECK(InputDevGetEvents(200, 1, 100, buffer, &count, &more) == 0 && count == 0 && more == 0);

    /* Close while the caller waits: it is woken and gets the server's error */
    gOnWait = close_under_reader;
    gWaitResult = 0;
    CHECK(InputDevGetEvents(200, kForever, 100, buffer, &count, &more) == -2536 && count == 0);
    CHECK(gWaiting->users == 0 && gWaiting->closing == 1 && id_find(200) == 0);

    /* without a reader: the slot is not given away while a call is blocked in it */
    for (i = 0; i < kConnections; i++)
        gConns[i].inUse = 0;
    gRecords = 0;
    gReply[0] = 201;
    CHECK(InputDevOpen(&dev, &connection) == 0);
    c = id_find(201);
    CHECK(c != 0);
    if (!c)
        return;
    gOnGet = close_and_open_under_call;
    CHECK(InputDevGetEvents(201, kForever, 100, buffer, &count, &more) == -2536 && count == 0);
    gServerResults = 0;
    CHECK(gOtherConnection == 202 && id_find(202) != 0 && id_find(202) != c);
    CHECK(id_find(202)->ended == 0 && id_find(202)->closing == 0 && c->users == 0 && id_find(201) == 0);
}

/* one InputDevGetEvents at the given time; returns the number of notices it sent */
static int events(uint32_t ticks)
{
    uint32_t count, more;
    int before = gNotices;
    gTicks = ticks;
    CHECK(InputDevGetEvents(9, 1, 100, PTR(0x2000), &count, &more) == gSendResult);
    CHECK(count == gReply[0] && more == gReply[1]);
    return gNotices - before;
}

/* Network plan 3b: the time of the driver's events goes to the network stack's queue, nothing else */
static void test_entropy(void)
{
    gSendResult = 0; gReply[0] = 1; gReply[1] = 0; gNoticeResult = 0; gPowerEntryError = 0; gPowerPropertyError = 0; gQueueId = 500;
    /* (a) the stack is off: nothing sent, looked up once a second */
    gEntropyEntryError = -2538; gEntropyQueue = 0; gEntropyLook = 0u - kReportTicks; gEntropySent = 0; gEntropyNotices = 0; gEntropyLookups = 0;
    events(50000); events(50010); events(50059);
    CHECK(gEntropyNotices == 0 && gEntropyLookups == 1);
    events(50060);
    CHECK(gEntropyNotices == 0 && gEntropyLookups == 2);
    /* a property that is missing is the same */
    gEntropyEntryError = 0; gEntropyPropertyError = -2539;
    events(50120);
    CHECK(gEntropyNotices == 0 && gEntropyLookups == 3 && gEntropyQueue == 0);
    /* (b) the stack is on: one notice per tick, the time words, p3 = 0 */
    gEntropyPropertyError = 0;
    events(50180);
    CHECK(gEntropyNotices == 1 && gEntropyQueue == 700 && gEntropyP1 == 5 && gEntropyP2 == 50180 && gEntropyP3 == 0);
    events(50180);                                                 /* the same tick */
    CHECK(gEntropyNotices == 1);
    events(50181);
    CHECK(gEntropyNotices == 2 && gEntropyP2 == 50181 && gEntropyLookups == 4);
    /* no event, no notice (a call that returns nothing) */
    gReply[0] = 0;
    events(50200);
    CHECK(gEntropyNotices == 2);
    gReply[0] = 1;
    /* (d) a failed notice: the queue is forgotten and looked up again after a second */
    gEntropyNoticeResult = -2;
    events(50300);
    CHECK(gEntropyNotices == 3 && gEntropyQueue == 0);
    gEntropyNoticeResult = 0; gEntropyEntryError = -2538;
    events(50301);
    CHECK(gEntropyNotices == 3 && gEntropyLookups == 5);          /* more than a second since the last look (50180): looked again, not found */
    events(50330);
    CHECK(gEntropyNotices == 3 && gEntropyLookups == 5);          /* 29 ticks: not again */
    events(50400);
    CHECK(gEntropyNotices == 3 && gEntropyLookups == 6);
    gEntropyEntryError = 0;
    events(50460);
    CHECK(gEntropyNotices == 4 && gEntropyQueue == 700);
    /* the holder was quit or killed: its entry is deleted (not found) or its property is 0: nothing is sent, nothing blocks, it looks again a second later */
    gEntropyQueueId = 0; gEntropyQueue = 0; gEntropyLook = 0u - kReportTicks; { int n0 = gEntropyNotices, l0 = gEntropyLookups;
      events(60000); events(60010); events(60059);
      CHECK(gEntropyNotices == n0 && gEntropyLookups == l0 + 1);
      events(60060);
      CHECK(gEntropyNotices == n0 && gEntropyLookups == l0 + 2); }
    gEntropyQueueId = 700;
    events(60200);
    CHECK(gEntropyNotices == 4 + 1 && gEntropyQueue == 700);
    /* (f) tick wrap */
    events(0xFFFFFFFEu); events(0xFFFFFFFFu); events(0u);
    CHECK(gEntropyNotices == 8);
    /* the time words, not the tick, are what the stack gets */
    CHECK(gEntropyP1 == 5);
}

int main(void)
{
    IDRegRef device = { { 11, 12, 13, 14 } };
    uint32_t connection = 0, total = 0, more = 0;

    /* message layouts; the server is looked up once, after a failure again */
    gServerError = -2536;
    CHECK(InputDevClose(5) == 0 && gAsserts == 1 && gServerLookups == 1);
    gServerError = 0;
    gReply[0] = 42;
    CHECK(InputDevOpen(&device, &connection) == 0 && connection == 42);
    MESSAGE(3, 11, 12, 13, 14);
    CHECK(InputDevClose(42) == 0 && gServerLookups == 2);
    MESSAGE(4, 42, 0, 0, 0);
    CHECK(InputDevGetDeviceData(8, &total, PTR(0x3000)) == 0 && total == 42);
    MESSAGE(2, 8, 0x3000, 0, 0);
    CHECK(InputDevGetDeviceData(8, 0, PTR(0x3000)) == 0);
    gReply[0] = 3;
    gReply[1] = 64;
    gQueueId = 500;
    CHECK(InputDevGetEvents(9, 0x7FFFFFFF, 100, PTR(0x2000), &total, &more) == 0);
    MESSAGE(1, 9, 0x7FFFFFFF, 100, 0x2000);
    CHECK(total == 3 && more == 64);

    /* the first event, even at tick 0, reports */
    CHECK(gClocks == 2 && gNotices == 1 && gNoticedQueue == 500 && gPowerLookups == 1);

    /* results pass through; GetDeviceData alone returns noErr */
    gSendResult = -30299;
    CHECK(InputDevOpen(&device, &connection) == -30299);
    CHECK(InputDevClose(1) == -30299);
    CHECK(InputDevGetDeviceData(1, &total, PTR(0x3000)) == 0);

    /* bad argument: no message */
    {
        int sends = gSends;
        total = 1234;
        CHECK(InputDevGetDeviceData(8, &total, 0) == -50 && total == 1234);
        CHECK(gSends == sends && gAsserts == 2);
    }

    /* no notice on an error or with no event */
    gLastReport = 0;
    CHECK(events(1000) == 0);
    gSendResult = 0;
    gReply[0] = 0;
    CHECK(events(1000) == 0 && gClocks == 2);
    gReply[0] = 1;

    /* once a second at most, and the queue is kept */
    CHECK(events(1000) == 1);
    CHECK(events(1000) == 0 && events(1059) == 0);
    CHECK(events(1060) == 1 && gPowerLookups == 1);

    /* tick wrap */
    CHECK(events(0xFFFFFFF0u) == 1);
    CHECK(events(0x2Bu) == 0);                            /* 59 ticks later */
    CHECK(events(0x2Cu) == 1);

    /* a failed notice: the queue is looked up again at the next report */
    gNoticeResult = -2;
    CHECK(events(2000) == 1 && gPowerLookups == 1 && gPowerQueue == 0);
    gNoticeResult = 0;
    gQueueId = 600;
    CHECK(events(2001) == 0 && gPowerLookups == 1);
    CHECK(events(2060) == 1 && gPowerLookups == 2 && gNoticedQueue == 600);

    /* no entry, then no property: silent, retried once a second */
    gPowerQueue = 0;
    gPowerEntryError = -2538;
    CHECK(events(3000) == 0 && gPowerLookups == 3);
    CHECK(events(3030) == 0 && gPowerLookups == 3);
    gPowerEntryError = 0;
    gPowerPropertyError = -2539;
    CHECK(events(3060) == 0 && gPowerLookups == 4 && gPowerQueue == 0);
    gPowerPropertyError = 0;
    CHECK(events(3120) == 1 && gPowerQueue == 600);
    CHECK(gAsserts == 2 && gDebugStrs == 0);

    /* the three calls D11E4 left out */
    {
        int sends = gSends;
        CHECK(InputDevGetElements(&device, 0, 0, 0, 0) == -1);
        CHECK(InputDevSetElements(&device, 0, 0) == -1);
        CHECK(InputDevSetActiveClient(1, 2) == -1);
        CHECK(gDebugStrs == 3 && gSends == sends);
    }

    test_filter_path();
    test_close();
    test_entropy();

    printf("input devices library: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
