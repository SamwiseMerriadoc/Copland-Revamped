/*
 * Host test of the InputDevices library (source/copland/system/input_devices_library.c), compiled as
 * it is against a fake kernel, registry and clock: the message of every call, the results passed
 * through, and the user activity notice.
 */
#ifdef _MSC_VER
/* function address as data pointer */
#pragma warning(disable : 4054 4152)
#endif
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../../source/copland/system/input_devices_library.c"

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static IDMessage gMessage;
static int       gSends, gDebugStrs, gAsserts, gClocks, gServerLookups, gPowerLookups, gNotices;
static OSStatus  gSendResult, gNoticeResult, gServerError, gPowerEntryError, gPowerPropertyError;
static uint32_t  gReply[2], gTicks, gQueueId, gNoticedQueue;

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
    gSends++;
    return gSendResult;
}

OSStatus RegLookupEntry(uint32_t txn, const IDRegRef *root, const char *path, IDRegRef *entry)
{
    int power = !strcmp(path, "PowerManagement");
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

OSStatus RegGetProperty(uint32_t txn, const IDRegRef *entry, const char *name, uint32_t instance, void *value,
                        uint32_t *size)
{
    CHECK(txn == 0 && instance == 0 && *size == 4);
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
    CHECK(p1 == (void *)7 && p2 == 0 && p3 == 0);
    gNoticedQueue = queue;
    gNotices++;
    return gNoticeResult;
}

#define PTR(n) ((void *)(uintptr_t)(n))
#define MESSAGE(s, a, b, c, d) CHECK(gMessage.selector == (s) && gMessage.word[0] == (a) && \
    gMessage.word[1] == (b) && gMessage.word[2] == (c) && gMessage.word[3] == (d))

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
    CHECK(gClocks == 1 && gNotices == 1 && gNoticedQueue == 500 && gPowerLookups == 1);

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
    CHECK(events(1000) == 0 && gClocks == 1);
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

    printf("input devices library: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
