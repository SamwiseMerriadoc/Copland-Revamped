/*
 * Host test of the disk rest plug-in (source/copland/drivers/bs_disk_rest.c): compiled as is against a
 * made-up disk, D11E4 plug-in and kernel. One thread: this checks the order of requests, rest and wake.
 */
#define _CRT_SECURE_NO_WARNINGS
#ifdef _MSC_VER
/* function address as data pointer, unreachable code after longjmp */
#pragma warning(disable : 4054 4152 4702)
#endif
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RD_HOST_TEST
#define RD_LOAD(p)          (*(p))
#define RD_STORE(p, v)      (*(p) = (v))
#define RD_ADD(p, v)        (*(p) += (v))
#define RD_CAS(p, old, new) (*(p) == (old) ? (*(p) = (new), 1) : 0)
uint32_t RDCallApple(const void *tv, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d, uintptr_t e,
                     uintptr_t f);
#include "../../source/copland/drivers/bs_disk_rest.c"

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

/* ---- what happened, as letters ---------------------------------------------------------------------
 * S START, P STOP, T TEST UNIT READY, Q INQUIRY, F Apple Flush, I Apple IO, C Apple ioCompletion,
 * M Apple Format, X Apple Cleanup, G Apple GotoState, N Apple Init, D a delay */
static char gLog[512];
static void note(char c)
{
    size_t n = strlen(gLog);
    if (n + 1 < sizeof gLog) {
        gLog[n] = c;
        gLog[n + 1] = 0;
    }
}
static int logged(const char *expected)
{
    int same = strcmp(gLog, expected) == 0;
    if (!same)
        printf("log is \"%s\", expected \"%s\"\n", gLog, expected);
    gLog[0] = 0;
    return same;
}

/* ---- the disk -------------------------------------------------------------------------------------- */
static RDDisk *gLastRecord;
static int     gSpinning = 1, gStartFails, gStopFails, gReadyAfter, gInquiryFails, gDelayed;
static uint8_t gInquiry[2];
static uint32_t *gDelayWord;               /* a disk word that the next delay sets to gDelayState */
static uint32_t gDelayState;
enum { MEDIUM_BLOCKS = 16 };
static uint8_t gMedium[MEDIUM_BLOCKS][512];  /* the first blocks of the disk */
static int     gReads, gBadBlock = -1, gPublished;
static int     gBadTimes = 1000;           /* how often a read of gBadBlock fails */
static uint32_t gBlockSize = 512;          /* what D11E4's plug-in reports */
static int     gDeleted, gDeletedBeforeCreate;
int32_t RegDeleteProperty(uint32_t transaction, const PMRegRef *entry, const char *name, uint32_t instance)
{
    CHECK(transaction == 0 && entry && instance == 0 && strcmp(name, START_DISK_PROPERTY) == 0);
    gDeleted++;
    return 0;
}
static StartDiskInfo gInfo;
int32_t RegCreateProperty(uint32_t transaction, const PMRegRef *entry, const char *name, const void *value,
                          uint32_t size, uint32_t modifiers, void *instance)
{
    CHECK(transaction == 0 && entry && !modifiers && instance);
    CHECK(strcmp(name, START_DISK_PROPERTY) == 0 && size == sizeof gInfo);
    memcpy(&gInfo, value, sizeof gInfo);
    gPublished++;
    gDeletedBeforeCreate = gDeleted > 0;
    return 0;
}
int32_t SCSIExecIOSyncCmd(uint32_t connection, uint32_t data, uint32_t dataLength, uint32_t dataTypeAndCount,
                          uint32_t cdb0, uint32_t cdb1, uint32_t cdb2, uint32_t cdb3, uint32_t cdb4,
                          uint32_t flags, uint32_t ioAndTransfer, uint32_t *result, uint32_t *tag)
{
    uint32_t op = (cdb0 >> 8) & 0xFFu;
    (void)tag;
    CHECK(connection == 0x1234 && dataTypeAndCount == 1 && ioAndTransfer == 1);
    if (op == RD_READ10) {               /* not logged: it only reads */
        (void)data;
        CHECK((cdb0 >> 16) == 10 && (cdb0 & 0xFFu) == 0x40u && cdb2 == 0x100u && cdb3 == 0 && cdb4 == 0);
        CHECK(dataLength == RD_SECTOR && flags == RD_FLAGS_IN);
        gReads++;
        if (cdb1 >= MEDIUM_BLOCKS || ((int)cdb1 == gBadBlock && gBadTimes-- > 0)) {
            *result = 0x2u;
            return 0;
        }
        memcpy(gLastRecord->sector, gMedium[cdb1], RD_SECTOR);
        *result = 0;
        return 0;
    }
    CHECK((cdb0 >> 16) == 6 && (cdb0 & 0xFFu) == 0x40u && cdb2 == 0 && cdb3 == 0 && cdb4 == 0);  /* LUN 2 */
    if (op == RD_INQUIRY) {
        uint8_t *answer = gLastRecord->inquiry;
        note('Q');
        CHECK(dataLength == 36 && flags == RD_FLAGS_IN && cdb1 == 36u << 8);
        answer[0] = gInquiry[0];
        answer[1] = gInquiry[1];
        *result = gInquiryFails ? 0xFFFFu : 0;
        return 0;
    }
    CHECK(dataLength == 0 && flags == RD_FLAGS_NONE);
    if (op == RD_TEST_UNIT_READY) {
        note('T');
        if (gReadyAfter > 0 && --gReadyAfter == 0)
            gSpinning = 1;
        *result = gSpinning ? 0u : 0x2u;
        return 0;
    }
    CHECK(op == RD_START_STOP && (cdb1 == 0 || cdb1 == 0x100u));
    if (cdb1) {
        note('S');
        if (gStartFails) {
            *result = 0x2u;
            return 0;
        }
        gSpinning = 1;
    } else {
        note('P');
        if (gStopFails)
            return -36;
        gSpinning = 0;
    }
    return 0;
}

/* ---- D11E4's plug-in -------------------------------------------------------------------------------- */
static char    gTv[10];
BSStoreMappingOps RDAppleOps = { { 0, 0, 0, 0 }, gTv, gTv + 1, gTv + 2, gTv + 3, gTv + 4, gTv + 5, gTv + 6,
                                 gTv + 7, gTv + 8, gTv + 9 };
static uint32_t gAnswer[10];
static uintptr_t gArgs[6];
static int gIdentifying(uintptr_t b)
{
    return b >= (uintptr_t)gLastRecord && b < (uintptr_t)(gLastRecord + 1);
}

uint32_t RDCallApple(const void *tv, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d, uintptr_t e,
                     uintptr_t f)
{
    static const char letter[10] = { 'E', 'N', 'X', 'I', 'F', 'A', 'G', 'M', 'O', 'C' };
    int op = (int)((const char *)tv - gTv);
    gArgs[0] = a; gArgs[1] = b; gArgs[2] = c; gArgs[3] = d; gArgs[4] = e; gArgs[5] = f;
    if (op == 8 && gLastRecord && b != (uintptr_t)0 && gIdentifying(b)) {  /* not logged */
        BSStoreMPIInfo *info = (BSStoreMPIInfo *)b;
        info->readBlockSize.hi = 0;
        info->readBlockSize.lo = gBlockSize;
        return gAnswer[op];
    }
    note(letter[op]);
    if (op == 3 || op == 4 || op == 7)
        CHECK(gSpinning || gStartFails);
    return gAnswer[op];
}

/* ---- kernel, family server, Power library ----------------------------------------------------------- */
static int      gFailRegister, gLive, gFailAlloc, gFailPort, gFailObject, gFailTask, gTasks, gPorts, gManaged, gRegistrations;
static uint8_t  gPriv[0x50];
static uint32_t gComponentType = kBSComponentPhysical;

void *PoolAllocateResident(uint32_t size, uint8_t clear)
{
    void *p;
    CHECK(clear == 1 && size == sizeof(RDDisk));
    if (gFailAlloc)
        return 0;
    p = calloc(1, size);
    gLive++;
    gLastRecord = (RDDisk *)p;
    return p;
}
int32_t PoolDeallocate(void *address) { free(address); gLive--; return 0; }
void *BSGetMappingPIPrivateData(BSStore *store) { (void)store; return gPriv; }
BSOSStatus BSStoreGetComponent(BSStore *store, uint32_t number, BSStoreMPIComponent *component)
{
    (void)store;
    CHECK(number == 0);
    memset(component, 0, sizeof *component);
    component->componentType = gComponentType;
    return 0;
}
int32_t CreatePort(uint32_t options, uint32_t *port) { (void)options; if (gFailPort) return -1; *port = 50; gPorts++; return 0; }
int32_t DeletePort(uint32_t port) { CHECK(port == 50); gPorts--; return 0; }
int32_t CreateObject(uint32_t port, void *refcon, uint32_t options, uint32_t *object)
{
    (void)refcon; (void)options;
    CHECK(port == 50);
    if (gFailObject)
        return -1;
    *object = 60;
    return 0;
}
static void *gParameter;
int32_t CreateTask(uint32_t name, uint32_t process, const void *entry, void *parameter, void *stack,
                   uint32_t stackSize, const void *notification, uint32_t options, uint32_t *task)
{
    (void)name; (void)stack; (void)stackSize; (void)notification; (void)task;
    CHECK(process == 7 && entry != 0 && options == 0x0040600Au);
    if (gFailTask)
        return -1;
    gParameter = parameter;
    gTasks++;
    return 0;
}
uint32_t CurrentKernelProcessID(void) { return 7; }
int32_t DelayFor(int32_t duration)
{
    CHECK(duration == 500 || duration == 10 || duration == RD_READ_PAUSE_MS);
    gDelayed += duration;
    note('D');
    if (gDelayWord) {                    /* what the power task does meanwhile */
        *gDelayWord = (*gDelayWord & ~(uint32_t)RD_STATE) | gDelayState;
        gDelayWord = 0;
    }
    return 0;
}

int32_t PMManageDeviceState(PMRegRef *device, uint32_t adminObject, PMDeviceDescription *states, uint32_t size,
                            uint32_t current, void *refCon, void **newRef)
{
    (void)device;
    CHECK(adminObject == 60 && size == 32 && states->numberOfStates == 2 && current == RD_FOURCC('o', 'n', '-', '-'));
    CHECK(states->states[0].flags == kPMDeviceHighestFlag && refCon == gParameter);
    CHECK(states->states[0].relativeConsumption > states->states[1].relativeConsumption);
    if (gFailRegister)
        return -1;
    *newRef = refCon;
    gRegistrations++;
    gManaged = 1;
    return 0;
}
int32_t PMStopManaging(void *ref) { (void)ref; gManaged = 0; return 0; }

/* One message at a time: the task is run until it waits for the next one, or ends. */
static PMFamilyMessage gMessage;
static int     gQueued;
static int32_t gReplyStatus;
static jmp_buf gWaiting;
int32_t ReceiveMessageSync(uint32_t port, uint32_t types, RDControlBlock *mcb, void *buffer, uint32_t size,
                           uint32_t options, int32_t timeOut)
{
    (void)buffer; (void)size; (void)options;
    CHECK(port == 50 && types == kPMAMPMessageType && timeOut == RD_FOREVER);
    if (!gQueued)
        longjmp(gWaiting, 1);
    gQueued = 0;
    mcb->message = 9;
    mcb->contents = &gMessage;
    return 0;
}
int32_t ReplyToMessage(uint32_t message, int32_t status, const void *reply, uint32_t replySize)
{
    CHECK(message == 9 && reply == 0 && replySize == 0);
    gReplyStatus = status;
    return 0;
}
static void run_task(void)
{
    if (setjmp(gWaiting) == 0)
        RDTaskEntry(gParameter);
}
static int32_t tell(uint32_t code, uint32_t data)
{
    gMessage.messageCode = code;
    gMessage.data = data;
    gQueued = 1;
    gReplyStatus = 12345;
    run_task();
    return gReplyStatus;
}
int32_t SendMessageSync(uint32_t object, uint32_t type, const void *contents, uint32_t size, void *reply,
                        uint32_t *replySize, uint32_t options, int32_t timeOut)
{
    (void)reply; (void)replySize; (void)options; (void)timeOut;
    CHECK(object == 60 && type == kPMAMPMessageType && size == sizeof(PMFamilyMessage));
    return tell(((const PMFamilyMessage *)contents)->messageCode, ((const PMFamilyMessage *)contents)->data);
}

/* ---- the test --------------------------------------------------------------------------------------- */
#define ON   RD_FOURCC('o', 'n', '-', '-')
#define REST RD_FOURCC('s', 't', 'a', 'n')

static BSStore gStoreMemory[RD_DISKS + 2];
static BSStore *store_of(int i) { return &gStoreMemory[i]; }

static void fresh_priv(void)
{
    uint32_t connection = 0x1234;
    memset(gPriv, 0, sizeof gPriv);
    memcpy(gPriv + 0x10, &connection, 4);
    gPriv[0x46] = 1;
    gPriv[0x4d] = 2;
}

/* Init that must end without a task and without anything left allocated. */
static int not_watched(const char *log)
{
    BSOSStatus err = RDInit(store_of(0));
    return err == (BSOSStatus)gAnswer[1] && logged(log) && gLive == 0 && gPorts == 0 && gTasks == 0 &&
           gDisks[0] == 0 && gUsed[0] == 0;
}

/* ---- what is on the disk -------------------------------------------------------------------------- */
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v;
}

static void map_entry(int block, const char *type, uint32_t start, uint32_t status)
{
    uint8_t *e = gMedium[block];
    memset(e, 0, 512);
    e[0] = 'P', e[1] = 'M';
    put32(e + 4, 3);
    put32(e + 8, start);
    strcpy((char *)e + 48, type);
    put32(e + 0x58, status);
}

static void volume_at(int block, const char *name, uint32_t folder)
{
    uint8_t *m = gMedium[block];
    memset(m, 0, 512);
    m[0] = 'B', m[1] = 'D';
    m[36] = (uint8_t)strlen(name);
    memcpy(m + 37, name, strlen(name));
    put32(m + 0x70, folder);
}

/* A disk as Copland's images are: map, MacOSPrep, HFS at block 8. */
static void copland_medium(void)
{
    memset(gMedium, 0, sizeof gMedium);
    map_entry(1, "Apple_partition_map", 1, 0x33);
    map_entry(2, "Apple_MacOSPrep", 5, 0x3F);
    map_entry(3, "Apple_HFS", 8, 0x37);
    volume_at(10, "Copland HD", 42);
}

/* Returns 1 if something was published. */
static int identified(void)
{
    static RDDisk d;
    memset(&d, 0, sizeof d);
    d.connection = 0x1234;
    d.lun = 2;
    gLastRecord = &d;
    gPublished = 0;
    memset(&gInfo, 0, sizeof gInfo);
    rd_identify(&d);
    return gPublished;
}

static int name_is(const char *name)
{
    return gInfo.name[0] == strlen(name) && memcmp(gInfo.name + 1, name, strlen(name)) == 0;
}

static void test_identify(void)
{
    copland_medium();
    CHECK(identified() && gInfo.version == kStartDiskVersion && gInfo.startable == 1 && name_is("Copland HD"));
    map_entry(2, "Apple_MacOSPrep", 5, 0x37); /* bit 0x08 clear: BootMacOS passes it over */
    CHECK(identified() && gInfo.startable == 0 && name_is("Copland HD"));
    copland_medium();
    map_entry(2, "Apple_Free", 5, 0x3F);
    CHECK(identified() && gInfo.startable == 0);
    copland_medium();
    map_entry(3, "Apple_HFS", 8, 0x33); /* 2ldr refuses it */
    CHECK(identified() && gInfo.startable == 0 && name_is("Copland HD"));
    copland_medium();
    volume_at(10, "Data", 0); /* no system folder */
    CHECK(identified() && gInfo.startable == 0 && name_is("Data"));
    /* read, but no volume or no usable name: published as "read, no system" or without the name */
    copland_medium();
    gMedium[10][0] = 'H';
    CHECK(identified() && !gInfo.startable && !gInfo.name[0]);
    copland_medium();
    volume_at(10, "", 42);
    CHECK(identified() && gInfo.startable == 1 && !gInfo.name[0]);
    copland_medium();
    gMedium[10][36] = 28;
    CHECK(identified() && gInfo.startable == 1 && !gInfo.name[0]);
    memset(gMedium, 0, sizeof gMedium); /* one volume over the whole disk */
    volume_at(2, "Data", 42);
    CHECK(identified() && gInfo.startable == 0 && name_is("Data"));
    memset(gMedium, 0, sizeof gMedium); /* a blank disk */
    CHECK(identified() && !gInfo.startable && !gInfo.name[0]);
    gMedium[0][0] = 0x55, gMedium[1][510] = 0xAA; /* another system's format */
    CHECK(identified() && !gInfo.startable && !gInfo.name[0]);
    copland_medium(); /* a map longer than is looked at: unknown unless a system was found */
    put32(gMedium[1] + 4, RD_MAP_ENTRIES + 1);
    map_entry(2, "Apple_Free", 5, 0);
    for (int i = 4; i < MEDIUM_BLOCKS; i++)
        if (i != 10)
            map_entry(i, "Apple_Free", 0, 0);
    gBadBlock = -1;
    CHECK(!identified());

    /* a read is tried three times, with a pause between */
    copland_medium();
    gBadBlock = 1, gBadTimes = 1, gLog[0] = 0;
    CHECK(identified() && gInfo.startable == 1 && logged("D"));
    gBadTimes = 2;
    CHECK(identified() && gInfo.startable == 1 && logged("DD"));
    gBadTimes = 1000, gReads = 0;
    CHECK(!identified() && gReads == 3 && logged("DD")); /* a dead disk costs three commands */
    gBadBlock = 10, gReads = 0;
    CHECK(!identified() && logged("DD"));
    gBadBlock = -1, gBadTimes = 1000;

    /* only a disk of 512-byte blocks is read */
    copland_medium();
    gBlockSize = 2048, gReads = 0;
    CHECK(!identified() && gReads == 0);
    gBlockSize = 512;
    gAnswer[8] = 0xFFFFu; /* GetInfo fails */
    CHECK(!identified() && gReads == 0);
    gAnswer[8] = 0;
    gLog[0] = 0;
}

/* What an earlier attach of the node left is removed before anything is looked at. */
static void test_stale_property(void)
{
    fresh_priv();
    gDeleted = 0, gPublished = 0;
    gPriv[0x46] = 0; /* no medium: nothing new, the old one gone */
    CHECK(RDInit(store_of(0)) == 0 && gDeleted == 1 && gPublished == 0);
    fresh_priv();
    gDeleted = 0;
    gInquiry[1] = 0x80; /* removable */
    CHECK(RDInit(store_of(0)) == 0 && gDeleted == 1 && gPublished == 0);
    gInquiry[1] = 0;
    copland_medium();
    gDeleted = 0, gDeletedBeforeCreate = 0;
    CHECK(RDInit(store_of(0)) == 0 && gPublished == 1 && gDeletedBeforeCreate && gInfo.startable);
    CHECK(RDCleanup(store_of(0)) == 0 && gLive == 0);
    memset(gMedium, 0, sizeof gMedium);
    gTasks = gPorts = gManaged = gRegistrations = 0;
    gLog[0] = 0;
}

int main(void)
{
    test_identify();
    test_stale_property();
    gLog[0] = 0;
    BSStore *store = store_of(0), *other = store_of(1);
    BSErrorList *errors = 0;
    BSStoreMPIInfo *info = 0;
    BSStoreMPIComponent *component = 0;
    uint32_t confidence;
    RDDisk *d;
    int i;

    for (i = 0; i < 10; i++)
        gAnswer[i] = 100u + (uint32_t)i;
    gAnswer[1] = gAnswer[2] = gAnswer[6] = 0;
    gAnswer[3] = gAnswer[4] = gAnswer[9] = kBSIOStatusDone;
    fresh_priv();

    /* a store without a record: everything goes straight to D11E4's plug-in */
    CHECK(RDExamine(store, &confidence) == 100 && gArgs[0] == RD_WORD(store) && gArgs[1] == RD_WORD(&confidence));
    CHECK(RDAddComponent(store, component, other) == 105 && RDGetInfo(store, info) == 108);
    CHECK(RDFormat(store, 3) == 107 && gArgs[1] == 3 && RDGotoState(store, kBSStateOnline) == 0);
    CHECK(RDIO(store, &errors, &confidence, &i, 5, &errors) == kBSIOStatusDone && gArgs[4] == 5 &&
          gArgs[5] == RD_WORD(&errors) && gArgs[2] == RD_WORD(&confidence));
    CHECK(RDFlush(store, &i, &errors) == kBSIOStatusDone && RDIOCompletion(store, &i, errors, 4, &errors) == 1 &&
          gArgs[3] == 4);
    CHECK(RDCleanup(store) == 0 && logged("EAOMGIFCX"));

    /* who gets no record: then no command but INQUIRY, and nothing left behind */
    gAnswer[1] = 5;                  CHECK(not_watched("N")); gAnswer[1] = 0;
    gPriv[0x46] = 0;                 CHECK(not_watched("N")); gPriv[0x46] = 1;
    gComponentType = kBSComponentPhysical + 1; CHECK(not_watched("N")); gComponentType = kBSComponentPhysical;
    gFailAlloc = 1;                  CHECK(not_watched("N")); gFailAlloc = 0;
    gInquiryFails = 1;               CHECK(not_watched("NQ")); gInquiryFails = 0;
    gInquiry[0] = 5;                 CHECK(not_watched("NQ")); gInquiry[0] = 0;      /* CD-ROM */
    gInquiry[1] = 0x80;              CHECK(not_watched("NQ")); gInquiry[1] = 0;      /* removable */
    gFailPort = 1;                   CHECK(not_watched("NQ")); gFailPort = 0;
    gFailObject = 1;                 CHECK(not_watched("NQ")); gFailObject = 0;
    gFailTask = 1;                   CHECK(not_watched("NQ")); gFailTask = 0;

    /* a fixed disk: a task that registers; with no message nothing else happens */
    CHECK(RDInit(store) == 0 && gTasks == 1 && gPorts == 1 && gLive == 1 && logged("NQ"));
    d = rd_find(store);
    CHECK(d != 0 && d == gParameter && d->connection == 0x1234 && d->lun == 2 && rd_find(other) == 0);
    run_task();
    CHECK(gManaged == 1 && gRegistrations == 1 && logged(""));
    CHECK(RDIO(store, 0, 0, 0, 0, &errors) == kBSIOStatusDone && d->inFlight == 0 && logged("I"));

    /* rest: cache first, then STOP; a request starts the disk before D11E4's plug-in sees it */
    CHECK(tell(kPMChangeDeviceStateMessage, REST) == 0 && !gSpinning && logged("FP"));
    CHECK((d->word & RD_STATE) == RD_RESTING && tell(kPMChangeDeviceStateMessage, REST) == 0 && logged(""));
    CHECK(RDIO(store, 0, 0, 0, 0, &errors) == kBSIOStatusDone && logged("SI") && gSpinning);
    CHECK((d->word & RD_STATE) == RD_ON && d->inFlight == 0);
    CHECK(tell(kPMChangeDeviceStateMessage, REST) == 0 && logged("FP"));
    /* Flush of a resting disk: done, no command, the errors left alone, still resting */
    gAnswer[4] = kBSIOStatusError;       /* D11E4's Flush is not asked */
    errors = (BSErrorList *)(void *)gStoreMemory;
    store->ioRequestCount = 10;          /* as the server has just added one */
    CHECK(RDFlush(store, &i, &errors) == kBSIOStatusDone && logged("") && !gSpinning && d->inFlight == 0);
    CHECK(errors == (BSErrorList *)(void *)gStoreMemory && (d->word & RD_STATE) == RD_RESTING);
    CHECK(store->ioRequestCount == 9);
    errors = 0;
    gAnswer[4] = kBSIOStatusDone;
    /* flush, then write; write, then flush */
    CHECK(RDIO(store, 0, 0, 0, 0, &errors) == kBSIOStatusDone && logged("SI") && store->ioRequestCount == 9);
    CHECK(RDFlush(store, 0, &errors) == kBSIOStatusDone && logged("F") && d->inFlight == 0);
    CHECK(store->ioRequestCount == 8);   /* an IO's count stays; a flush's is taken back */
    /* during STARTING the flush goes to the disk */
    d->word |= RD_STARTING;
    CHECK(RDFlush(store, 0, &errors) == kBSIOStatusDone && logged("SF") && (d->word & RD_STATE) == RD_ON);
    CHECK(store->ioRequestCount == 7);
    /* during STOPPING it waits: the stop succeeds and it is done with no start, or the disk is on again */
    d->word |= RD_STOPPING;
    gDelayWord = &d->word;
    gDelayState = RD_RESTING;
    CHECK(RDFlush(store, 0, &errors) == kBSIOStatusDone && logged("D") && (d->word & RD_STATE) == RD_RESTING);
    CHECK(store->ioRequestCount == 6 && d->inFlight == 0);
    d->word &= ~(uint32_t)RD_STATE;
    d->word |= RD_STOPPING;
    gDelayWord = &d->word;
    gDelayState = RD_ON;
    CHECK(RDFlush(store, 0, &errors) == kBSIOStatusDone && logged("DF") && d->inFlight == 0);
    CHECK(store->ioRequestCount == 5);
    /* a store that is not ours keeps its count */
    other->ioRequestCount = 3;
    CHECK(RDFlush(other, 0, &errors) == kBSIOStatusDone && logged("F") && other->ioRequestCount == 3);
    CHECK(tell(kPMChangeDeviceStateMessage, REST) == 0 && logged("FP"));
    CHECK(RDFormat(store, 0) == 107 && logged("SM") && d->inFlight == 0);
    CHECK(tell(kPMChangeDeviceStateMessage, REST) == 0 && logged("FP"));
    CHECK(tell(kPMChangeDeviceStateMessage, ON) == 0 && gSpinning && logged("S"));
    CHECK(tell(kPMChangeDeviceStateMessage, ON) == 0 && logged(""));
    CHECK(tell(kPMChangeDeviceStateMessage, RD_FOURCC('s', 'u', 's', 'p')) == kPMParamErr && tell(3, REST) == kPMParamErr &&
          logged(""));

    /* a pending request keeps the disk running until its last completion, and is no failure */
    gAnswer[3] = kBSIOStatusPending;
    gAnswer[9] = kBSIOStatusPending;
    CHECK(RDIO(store, 0, 0, 0, 0, &errors) == kBSIOStatusPending && d->inFlight == 1);
    CHECK(tell(kPMChangeDeviceStateMessage, REST) == kPMStateErr && d->why == 0 && gSpinning);
    CHECK(RDIOCompletion(store, 0, 0, 0, &errors) == kBSIOStatusPending && d->inFlight == 1);
    gAnswer[9] = kBSIOStatusError;
    CHECK(RDIOCompletion(store, 0, 0, 0, &errors) == kBSIOStatusError && d->inFlight == 0);
    CHECK(tell(kPMChangeDeviceStateMessage, REST) == 0 && logged("ICCFP"));
    gAnswer[3] = gAnswer[9] = kBSIOStatusDone;

    /* a START that fails: TEST UNIT READY until the disk answers, or for 30 s */
    gStartFails = 1;
    gReadyAfter = 3;
    gDelayed = 0;
    CHECK(RDIO(store, 0, 0, 0, 0, &errors) == kBSIOStatusDone && logged("STDTDTI") && gDelayed == 1000);
    CHECK(tell(kPMChangeDeviceStateMessage, REST) == 0 && logged("FP"));
    gDelayed = 0;
    CHECK(RDIO(store, 0, 0, 0, 0, &errors) == kBSIOStatusDone && gDelayed == 30000 &&
          (d->word & RD_STATE) == RD_ON);
    gLog[0] = 0;
    gStartFails = 0;
    gSpinning = 1;

    /* a start overtaken by a later rest does not mark the disk as running */
    d->word = (d->word | RD_STARTING);
    rd_wake(d);
    CHECK((d->word & RD_STATE) == RD_ON && logged("S"));

    /* a failed rest is final for this disk, and says why */
    gStopFails = 1;
    CHECK(tell(kPMChangeDeviceStateMessage, REST) == kPMStateErr && logged("FPS"));
    CHECK(strcmp(d->why, "STOP failed") == 0 && d->whyStatus == -36 && (d->word & RD_STATE) == RD_ON);
    gStopFails = 0;
    CHECK(tell(kPMChangeDeviceStateMessage, REST) == kPMStateErr && logged(""));

    /* Cleanup ends task and registration; then D11E4's Cleanup */
    CHECK(RDCleanup(store) == 0 && logged("X") && gManaged == 0 && gPorts == 0 && gLive == 0);
    CHECK(rd_find(store) == 0 && gUsed[0] == 0);
    store->ioRequestCount = 4;           /* no record any more */
    CHECK(RDFlush(store, 0, &errors) == kBSIOStatusDone && logged("F") && store->ioRequestCount == 4);

    /* the same with a resting disk, going offline; the cache that cannot be written */
    gTasks = 0;
    CHECK(RDInit(store) == 0 && gTasks == 1);
    d = rd_find(store);
    run_task();
    gAnswer[4] = kBSIOStatusError;
    gLog[0] = 0;
    CHECK(tell(kPMChangeDeviceStateMessage, REST) == kPMStateErr && logged("F"));
    CHECK(strcmp(d->why, "cache not written") == 0 && d->whyStatus == kBSIOStatusError && gSpinning);
    gAnswer[4] = kBSIOStatusDone;
    d->why = 0;
    CHECK(tell(kPMChangeDeviceStateMessage, REST) == 0 && logged("FP"));
    CHECK(RDGotoState(store, kBSStateOffline) == 0 && logged("SG") && gSpinning);
    CHECK(gManaged == 0 && gPorts == 0 && gLive == 0 && rd_find(store) == 0);
    CHECK(RDGotoState(store, kBSStateOffline) == 0 && logged("G"));

    /* a refused registration is left to be read with a debugger */
    CHECK(RDInit(store) == 0);
    gFailRegister = 1;
    run_task();
    d = rd_find(store);
    CHECK(strcmp(d->why, "not registered") == 0 && d->whyStatus == -1 && gManaged == 0);
    CHECK(RDCleanup(store) == 0 && gLive == 0);
    gFailRegister = 0;

    /* no more than the table holds */
    for (i = 0; i < RD_DISKS + 1; i++)
        CHECK(RDInit(store_of(i)) == 0);
    CHECK(gLive == RD_DISKS && rd_find(store_of(RD_DISKS)) == 0);

    printf("disk_rest: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
