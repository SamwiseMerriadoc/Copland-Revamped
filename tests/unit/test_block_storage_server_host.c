/*
 * Host test of BlockStorageServer (source/copland/drivers/block_storage_server_d11e4.c): the server is
 * compiled as is against a fake kernel, Name Registry and pool, with a made-up plug-in that counts its
 * calls. Its tasks' own loops are run one message at a time. It covers opens, partitions, "may I remove
 * this?" and "removed" (plug and play).
 */
#ifdef _MSC_VER
/* function address as data pointer, unreachable return, unused parameter, setjmp interaction, strcpy */
#pragma warning(disable : 4054 4152 4100 4702 4611 4996)
#endif
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BS_HOST_TEST
#include "../../source/copland/drivers/block_storage_server_d11e4.c"

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

/* ---- fake pool ------------------------------------------------------------------------------------- */
#define MAX_BLOCKS 4096
static void *gBlocks[MAX_BLOCKS];
static void *pool_get(uint32_t size)
{
    void  *p = calloc(1, size);
    size_t i;
    for (i = 0; i < MAX_BLOCKS; i++) {
        if (gBlocks[i] == 0) {
            gBlocks[i] = p;
            return p;
        }
    }
    abort();
}
void *PoolAllocateResident(uint32_t size, BSBoolean clear) { (void)clear; return pool_get(size); }
void *PoolAllocateDefault(uint32_t size, BSBoolean clear) { (void)clear; return pool_get(size); }
BSOSStatus PoolDeallocate(void *address)
{
    size_t i;
    for (i = 0; i < MAX_BLOCKS; i++) {
        if (gBlocks[i] == address) {
            gBlocks[i] = 0;
            free(address);
            return 0;
        }
    }
    CHECK(address == 0);                       /* nothing is freed twice */
    return 0;
}
static void pool_drop_all(void)
{
    size_t i;
    for (i = 0; i < MAX_BLOCKS; i++) {
        free(gBlocks[i]);
        gBlocks[i] = 0;
    }
}
void BlockZero(void *dest, int32_t count) { memset(dest, 0, (size_t)count); }
void BlockMove(const void *src, void *dst, int32_t count) { memmove(dst, src, (size_t)count); }
void BlockMoveData(const void *src, void *dst, int32_t count) { memmove(dst, src, (size_t)count); }
char *CStrCat(char *dst, const char *src) { return strcat(dst, src); }
uint32_t CStrLen(const char *src) { return (uint32_t)strlen(src); }
char *CStrCopy(char *dst, const char *src) { return strcpy(dst, src); }
char *CStrNCopy(char *dst, const char *src, uint32_t max)
{
    uint32_t i = 0;
    while (i + 1U < max && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
    return dst;
}

/* ---- locks: one section at a time, and nothing is called out of the server while one is held --------- */
static int gLocked;
static int gInAccept;                          /* an accept proc is on the current task's stack */
BSOSStatus BeginLockedSection(BSLock *lock)
{
    (void)lock;
    CHECK(gInAccept == 0);                     /* page-ins come through the accept proc */
    CHECK(gLocked == 0);
    gLocked++;
    return 0;
}
BSOSStatus EndLockedSection(BSLock *lock) { (void)lock; CHECK(gLocked == 1); gLocked--; return 0; }
BSOSStatus CreateLock(BSLock *lock, uint32_t options) { (void)lock; (void)options; return 0; }
BSOSStatus DeleteLock(BSLock *lock) { (void)lock; return 0; }
#define OUTSIDE_LOCK() CHECK(gLocked == 0)

/* ---- objects --------------------------------------------------------------------------------------- */
#define MAX_OBJECTS 256
static struct { BSPortID port; void *refcon; int live; } gObjects[MAX_OBJECTS];
static uint32_t gObjectCount = 1;
static int gReuse;                             /* many rounds: take the places of deleted objects and entries */
BSOSStatus CreateObject(BSPortID port, void *refcon, uint32_t options, BSObjectID *object)
{
    uint32_t i = 4;
    (void)options;
    if (gReuse) {
        while (i < gObjectCount && gObjects[i].live)
            i++;
        if (i < gObjectCount) {
            gObjects[i].port = port;
            gObjects[i].refcon = refcon;
            gObjects[i].live = 1;
            *object = i;
            return 0;
        }
    }
    CHECK(gObjectCount < MAX_OBJECTS);
    gObjects[gObjectCount].port = port;
    gObjects[gObjectCount].refcon = refcon;
    gObjects[gObjectCount].live = 1;
    *object = gObjectCount++;
    return 0;
}
BSOSStatus DeleteObject(BSObjectID object) { gObjects[object].live = 0; return 0; }
BSOSStatus GetObjectInformation(BSObjectID object, BSPortID *port, void **refcon)
{
    if (object == 0 || object >= MAX_OBJECTS || !gObjects[object].live)
        return -1;
    *port = gObjects[object].port;
    *refcon = gObjects[object].refcon;
    return 0;
}

/* ---- Name Registry --------------------------------------------------------------------------------- */
#define MAX_ENTRIES 128
/* dfm: which of DriverFamilyMatching's three properties the node has (bit 0 driver-ptr, 1 driver-description,
 * 2 AAPL,DFMServiceCategories) */
typedef struct { BSRegEntryID id; int live, raw, hardware, dfm; char storeID[12]; } Entry;
static Entry    gEntries[MAX_ENTRIES];
static uint32_t gEntryCount;
static Entry *entry_of(const BSRegEntryID *ref)
{
    uint32_t i;
    for (i = 0; i < gEntryCount; i++)
        if (memcmp(&gEntries[i].id, ref, sizeof *ref) == 0)
            return &gEntries[i];
    return 0;
}
static uint32_t gEntrySerial;                  /* every entry has an ID of its own, also in a used place */
static Entry *entry_new(void)
{
    Entry   *e;
    uint32_t i = 0;

    while (i < gEntryCount && (!gReuse || gEntries[i].live))
        i++;
    if (i == gEntryCount) {
        CHECK(gEntryCount < MAX_ENTRIES);
        gEntryCount++;
    }
    e = &gEntries[i];
    memset(e, 0, sizeof *e);
    e->id.contents[0] = ++gEntrySerial;
    e->live = 1;
    return e;
}
BSBoolean RegEntryRefIsEqual(const BSRegEntryID *a, const BSRegEntryID *b)
{
    return (BSBoolean)(memcmp(a, b, sizeof *a) == 0);
}
BSBoolean RegistryEntryIDCompare(const BSRegEntryID *a, const BSRegEntryID *b)
{
    static const BSRegEntryID none = {0};
    return RegEntryRefIsEqual(a ? a : &none, b ? b : &none);
}
BSOSStatus RegCreateEntry(uint32_t txn, const BSRegEntryID *parent, const char *path, uint32_t options,
                          BSRegEntryID *entry)
{
    OUTSIDE_LOCK();
    (void)txn; (void)parent; (void)path; (void)options;
    *entry = entry_new()->id;
    return 0;
}
BSOSStatus RegCreateProperty(uint32_t txn, const BSRegEntryID *entry, const char *name, const void *value,
                             uint32_t size, uint32_t options, void *instance)
{
    Entry *e = entry_of(entry);
    (void)txn; (void)options; (void)instance;
    if (strcmp(name, "Id") == 0) {
        uint32_t i;
        for (i = 0; i < size && i < sizeof e->storeID; i++)
            e->storeID[i] = ((const char *)value)[i];
    }
    if (strcmp(name, "compatible") == 0)
        e->raw = 1;
    return 0;
}
static int gEntryDeletes;
BSOSStatus RegDeleteEntry(uint32_t txn, const BSRegEntryID *entry, uint32_t options)
{
    Entry *e = entry_of(entry);
    OUTSIDE_LOCK();
    (void)txn; (void)options;
    CHECK(e != 0 && e->live);                  /* no entry is deleted twice */
    if (e)
        e->live = 0;
    gEntryDeletes++;
    return 0;
}
BSOSStatus RegistryCStrEntryCreate(const BSRegEntryID *parent, const char *path, BSRegEntryID *entry)
{
    (void)parent; (void)path;
    *entry = entry_new()->id;
    return 0;
}
BSOSStatus RegistryPropertyCreate(const BSRegEntryID *entry, const char *name, const void *value,
                                  uint32_t size)
{
    (void)entry; (void)name; (void)value; (void)size;
    return 0;
}

static int gDfmCollisions;
static const char *const kDfmNames[3] = { "driver-ptr", "driver-description", "AAPL,DFMServiceCategories" };
BSOSStatus RegistryPropertyDelete(const BSRegEntryID *entry, const char *name)
{
    Entry *e = entry_of(entry);
    int    i;
    OUTSIDE_LOCK();
    for (i = 0; i < 3; i++) {
        if (e != 0 && strcmp(name, kDfmNames[i]) == 0 && (e->dfm & (1 << i)) != 0) {
            e->dfm &= ~(1 << i);
            return 0;
        }
    }
    return -1;
}

/* ---- the made-up plug-in ----------------------------------------------------------------------------- */
enum { CALL_EXAMINE, CALL_INIT, CALL_IO, CALL_FLUSH, CALL_GOTO, CALL_INFO, CALL_COMPLETION, CALL_PEXAMINE,
       CALL_PINIT, CALL_PINFO, CALL_ENTRY, CALL_SET, CALL_CLEANUP, CALL_PCLEANUP, CALLS };
static int gCalls[CALLS];
static int gAsync, gEjectable, gPartitions = 3;
static void (*gInitHook)(void);
#define MAX_NOTIFY 32
static struct { uint32_t queue; void *block; } gStarted[MAX_NOTIFY], gArrived[MAX_NOTIFY];
static int gStartedCount, gArrivedCount;
static BSStore *gLastStore;

static int32_t pi_examine(BSStore *s, uint32_t *confidence)
{
    OUTSIDE_LOCK(); gCalls[CALL_EXAMINE]++; (void)s; *confidence = 1; return 0;
}
static int32_t pi_init(BSStore *s)
{
    OUTSIDE_LOCK(); gCalls[CALL_INIT]++; gLastStore = s;
    if (gInitHook) {
        void (*hook)(void) = gInitHook;
        gInitHook = 0;
        hook();
    }
    return 0;
}
static void (*gCleanupHook)(void);
static int32_t pi_cleanup(BSStore *s)
{
    OUTSIDE_LOCK(); gCalls[CALL_CLEANUP]++; (void)s;
    if (gCleanupHook) {
        void (*hook)(void) = gCleanupHook;
        gCleanupHook = 0;
        hook();
    }
    return 0;
}
static uint32_t pi_start(BSStore *s, BSIORequestBlock *request)
{
    BSKernelNotification n;
    memset(&n, 0, sizeof n);
    CHECK(BSTrackOtherFamilyRequest(s, request, 0, &n) == 0);
    gStarted[gStartedCount].queue = n.kernelQueue;
    gStarted[gStartedCount].block = n.queueP1;
    gStartedCount++;
    return kBSIOStatusPending;
}
static uint32_t pi_io(BSStore *s, void *blocks, void *memory, BSIORequestBlock *request, uint32_t options,
                      BSErrorList **errors)
{
    OUTSIDE_LOCK(); gCalls[CALL_IO]++;
    if (!s->isPhysical)
        return BSStoreRW(s->parents[0], blocks, memory, request, 0, options, errors);
    return gAsync ? pi_start(s, request) : (uint32_t)kBSIOStatusDone;
}
static uint32_t pi_flush(BSStore *s, BSIORequestBlock *request, BSErrorList **errors)
{
    OUTSIDE_LOCK(); gCalls[CALL_FLUSH]++;
    if (!s->isPhysical)
        return BSStoreFlush(s->parents[0], request, 0, errors);
    return gAsync ? pi_start(s, request) : (uint32_t)kBSIOStatusDone;
}
static int32_t pi_goto(BSStore *s, uint32_t state) { OUTSIDE_LOCK(); gCalls[CALL_GOTO]++; (void)s; (void)state; return 0; }
static int32_t pi_info(BSStore *s, BSStoreMPIInfo *info)
{
    OUTSIDE_LOCK(); gCalls[CALL_INFO]++;
    memset(info, 0, sizeof *info);
    info->curState = kBSStateOnline;
    info->readBlockSize.lo = 512;
    info->writeBlockSize.lo = 512;
    info->isWriteable = 1;
    info->isEjectable = (BSBoolean)gEjectable;
    info->isPartitionable = (BSBoolean)(s->isPhysical && gPartitions != 0);
    info->isFilesystem = (BSBoolean)!info->isPartitionable;
    strcpy(info->name, "disk");
    return 0;
}
static uint32_t pi_completion(BSStore *s, void *privateData, BSErrorList *errors, int32_t status,
                              BSErrorList **newErrors)
{
    OUTSIDE_LOCK(); gCalls[CALL_COMPLETION]++; (void)s; (void)privateData; (void)errors; (void)status;
    (void)newErrors;
    return kBSIOStatusDone;
}
static int32_t pp_examine(uint32_t connection, uint32_t *certainty)
{
    OUTSIDE_LOCK(); gCalls[CALL_PEXAMINE]++; (void)connection; *certainty = 1; return 0;
}
static int32_t pp_init(BSStore *s) { OUTSIDE_LOCK(); gCalls[CALL_PINIT]++; (void)s; return 0; }
static int32_t pp_cleanup(BSStore *s) { OUTSIDE_LOCK(); gCalls[CALL_PCLEANUP]++; (void)s; return 0; }
static int32_t pp_info(BSStore *s, BSStorePPIInfo *info)
{
    OUTSIDE_LOCK(); gCalls[CALL_PINFO]++; (void)s;
    info->numPartitions = (uint32_t)gPartitions;
    info->maxPartitions = 8;
    return 0;
}
static int32_t pp_entry(BSStore *s, uint32_t n, BSPartitionDescriptor *desc)
{
    OUTSIDE_LOCK(); gCalls[CALL_ENTRY]++; (void)s;
    memset(desc, 0, sizeof *desc);
    desc->entryNum = n;
    memcpy(desc->destStoreID, "PARTITION000", 12);      /* the same IDs on every disk */
    desc->destStoreID[11] = (char)('0' + n);
    desc->reserved2 = 1;
    return 0;
}
static int32_t pp_set(BSStore *s, uint32_t n, BSPartitionDescriptor *d)
{
    OUTSIDE_LOCK(); gCalls[CALL_SET]++; (void)s; (void)n; (void)d; return 0;
}
static BSStoreMappingOps gMapOps = {
    { 0, 0, 0, 0 }, (const void *)pi_examine, (const void *)pi_init, (const void *)pi_cleanup,
    (const void *)pi_io, (const void *)pi_flush, 0, (const void *)pi_goto, 0, (const void *)pi_info,
    (const void *)pi_completion
};
static BSStorePartitioningOps gPartOps = {
    { 0, 0, 0, 0 }, (const void *)pp_examine, (const void *)pp_init, (const void *)pp_cleanup, 0,
    (const void *)pp_info, (const void *)pp_entry, (const void *)pp_set
};
typedef uint32_t (*SevenWords)(BSWord, BSWord, BSWord, BSWord, BSWord, BSWord, BSWord);
uint32_t BSCallTVector(const void *tv, BSWord a, BSWord b, BSWord c, BSWord d, BSWord e, BSWord f, BSWord g)
{
    CHECK(tv != 0);
    return ((SevenWords)(uintptr_t)tv)(a, b, c, d, e, f, g);
}

/* A disk's node gets the mapping plug-in; a partitionable Store's entry gets one fragment with both. */
BSOSStatus RegistryPropertyGetSize(const BSRegEntryID *entry, const char *name, uint32_t *size)
{
    const Entry *e = entry_of(entry);
    if (strcmp(name, "driver-ptr") != 0 || e == 0 || !e->live || (!e->hardware && !e->raw) ||
        (e->hardware && (e->dfm & 1) == 0))
        return -1;
    *size = (uint32_t)sizeof(BSDriverPtr);
    return 0;
}
BSOSStatus RegistryPropertyGet(const BSRegEntryID *entry, const char *name, void *value, uint32_t *size)
{
    Entry *e = entry_of(entry);
    if (e == 0 || !e->live)
        return -1;
    if (strcmp(name, "Id") == 0) {
        memcpy(value, e->storeID, 12);
        *size = 12;
    } else {
        BSDriverPtr locator;
        memset(&locator, 0, sizeof locator);
        locator.pluginLocator = e;
        memcpy(value, &locator, sizeof locator);
    }
    return 0;
}
static int gFragmentHardware;
BSOSStatus CFragPrepareFragment(void *locator, const unsigned char *name, uint32_t flags, uint32_t *context,
                                uint32_t *connection, void **mainAddr, void *errName, uint32_t *extra)
{
    (void)name; (void)flags; (void)mainAddr; (void)errName; (void)extra;
    gFragmentHardware = ((const Entry *)locator)->hardware;
    *context = 1;
    *connection = 1;
    return 0;
}
BSOSStatus CFragFindNamedSymbol(uint32_t connection, const unsigned char *symName, void **address,
                                uint8_t *symClass)
{
    (void)connection; (void)symClass;
    if (symName == kBSMappingOpsName) {
        *address = &gMapOps;
        return 0;
    }
    if (symName == kBSPartitioningOpsName && !gFragmentHardware) {
        *address = &gPartOps;
        return 0;
    }
    return -1;
}

/* ---- tasks, notifications, power -------------------------------------------------------------------- */
#define MAX_TASKS 64
static struct { const void *entry; void *parameter; } gTasks[MAX_TASKS];
static int gTaskCount;
static int gSweeperPending, gSweeperStarts, gInSweeper, gFailSweeper;
static jmp_buf gSweeperSleeps;
BSOSStatus CreateTask(uint32_t name, uint32_t process, const void *entry, void *parameter, void *stack,
                      uint32_t stackSize, const void *notification, uint32_t options, BSTaskID *task)
{
    OUTSIDE_LOCK();
    (void)name; (void)process; (void)stack; (void)stackSize; (void)notification; (void)options;
    if (entry == BSD11E4EntryPoints[kTV_SweepTask]) {
        if (gFailSweeper)
            return -1;
        CHECK(!gSweeperPending);               /* never two */
        gSweeperPending = 1;
        gSweeperStarts++;
        *task = 99;
        return 0;
    }
    gTasks[gTaskCount].entry = entry;
    gTasks[gTaskCount].parameter = parameter;
    *task = (BSTaskID)++gTaskCount;
    return 0;
}
static Entry *gEvents[MAX_TASKS];
static int    gEventCount, gFileNotices;
uint32_t DevNNotifyEvents(uint32_t what, BSRegEntryID *device, BSObjectID admin, uint32_t *ref, void *parm)
{
    OUTSIDE_LOCK();
    (void)admin; (void)ref; (void)parm;
    CHECK(what == 0);
    gEvents[gEventCount++] = entry_of(device);
    return 0;
}
uint32_t DevNNotifyThatThisChanged(uint32_t category, uint32_t what, BSRegEntryID *device, BSObjectID admin,
                                   uint32_t *ref, void *parm)
{
    OUTSIDE_LOCK();
    (void)category; (void)what; (void)device; (void)admin; (void)ref; (void)parm;
    gFileNotices++;
    return 0;
}
BSOSStatus DevNRegisterInterestIn(uint32_t family, uint32_t count, const uint32_t *events, BSObjectID admin,
                                  uint32_t *registration, void *parm)
{
    (void)family; (void)count; (void)events; (void)admin; (void)registration; (void)parm;
    return 0;
}
static int      gMonitors, gStops;
static BSStore *gMonitored;
static BSOSStatus gMonitorRef = 0;
BSOSStatus PMMonitorUsage(BSRegEntryID *device, BSObjectID admin, void *refCon, uint32_t *newRef)
{
    OUTSIDE_LOCK();
    (void)device; (void)admin;
    gMonitored = (BSStore *)refCon;
    gMonitors++;
    gMonitorRef++;
    *newRef = (uint32_t)gMonitorRef;
    return 0;
}
BSOSStatus PMStopMonitoring(void *ref) { OUTSIDE_LOCK(); CHECK(ref != 0); gStops++; return 0; }
uint32_t DFMReportInitStatus(uint32_t category, uint32_t status) { (void)category; (void)status; return 0; }
BSOSStatus DelayFor(int32_t duration)
{
    (void)duration;
    if (gInSweeper)
        longjmp(gSweeperSleeps, 1);            /* one pass of the sweeper at a time */
    return 0;
}
/* Run the sweeper task until it sleeps or ends: one sweep. */
static void sweep_once(void)
{
    if (!gSweeperPending)
        return;
    gInSweeper = 1;
    if (setjmp(gSweeperSleeps) == 0) {
        (void)BSSweeperTask(0);
        gSweeperPending = 0;
    }
    gInSweeper = 0;
}
/* A few seconds of it: enough for a disk and its partitions. */
static void sweep(void)
{
    int i;
    for (i = 0; i < 8; i++)
        sweep_once();
}
uint32_t CurrentAddressSpaceID(void) { return 1; }
uint32_t CurrentKernelProcessID(void) { return 1; }
BSOSStatus InterspaceBlockCopy(uint32_t from, uint32_t to, const void *source, void *target, uint32_t length,
                               uint32_t options)
{
    (void)from; (void)to; (void)options;
    memcpy(target, source, length);
    return 0;
}
BSUInt64 U64Set(int32_t value) { BSUInt64 v; v.hi = 0; v.lo = (uint32_t)value; return v; }
uint32_t U32SetU(uint32_t hi, uint32_t lo) { (void)hi; return lo; }
BSUInt64 UpTime(void) { BSUInt64 v = { 0, 1 }; return v; }
static int gAsserts;
void DebugAssert(uint32_t signature, uint32_t options, const char *assertion, const char *exception,
                 const char *error, const char *file, int32_t line, void *value)
{
    (void)signature; (void)options; (void)assertion; (void)exception; (void)error; (void)file; (void)line;
    (void)value;
    gAsserts++;
}
void DebugStr(const unsigned char *message) { (void)message; }
BSOSStatus MemListPrepareDescriptorForIO(void *descriptor, uint32_t length, uint32_t granularity,
                                         uint32_t options, void **newDescriptor, uint32_t *mapped)
{
    (void)length; (void)granularity; (void)options;
    *newDescriptor = descriptor;
    *mapped = 512;
    return 0;
}
static BSOSStatus gMemCopyError, gListCopyError;
static int        gMemCopies, gListCopies, gMemDeletes, gListDeletes;
/* also used for the prepared descriptor of a transfer */
BSOSStatus MemListDeleteDescriptor(void *descriptor) { (void)descriptor; gMemDeletes++; return 0; }
BSOSStatus MemListDescriptorCopy(void *descriptor, uint32_t space, void **copy)
{
    (void)space;
    if (gMemCopyError != 0)
        return gMemCopyError;
    gMemCopies++;
    *copy = descriptor;
    return 0;
}
BSOSStatus BSBlockListDescriptorCopy(void *descriptor, uint32_t space, void **copy)
{
    (void)space;
    if (gListCopyError != 0)
        return gListCopyError;
    gListCopies++;
    *copy = descriptor;
    return 0;
}
BSOSStatus BSBlockListDescriptorDelete(void *descriptor) { (void)descriptor; gListDeletes++; return 0; }
void AMPGetMessageType(void *contents, uint32_t *type) { *type = *(const uint32_t *)contents; }
BSOSStatus SendMessageSync(BSObjectID object, uint32_t type, const void *contents, uint32_t size, void *reply,
                           uint32_t *replySize, uint32_t options, int32_t timeOut)
{
    (void)object; (void)type; (void)contents; (void)size; (void)reply; (void)replySize; (void)options;
    (void)timeOut;
    return 0;
}
BSOSStatus AcceptMessage(BSPortID port, uint32_t types, const void *accept, const void *handler,
                         uint32_t options, void *refcon)
{
    (void)port; (void)types; (void)accept; (void)handler; (void)options; (void)refcon;
    return 0;
}
BSOSStatus CreatePort(uint32_t options, BSPortID *port) { static BSPortID next = 10; (void)options; *port = next++; return 0; }
BSOSStatus DeletePort(BSPortID port) { (void)port; return 0; }

/* ---- kernel queues: a completion arrives when the hook says so --------------------------------------- */
static uint32_t gQueues;
static int      gTicks;
static void (*gWaitHook)(void);
static jmp_buf  gHang;
BSOSStatus CreateKernelQueue(uint32_t options, BSKernelQueueID *queue) { (void)options; *queue = ++gQueues; return 0; }
BSOSStatus DeleteKernelQueue(BSKernelQueueID queue) { (void)queue; return 0; }
BSOSStatus WaitOnKernelQueue(BSKernelQueueID queue, void **p1, void **p2, void **p3, int32_t timeOut)
{
    int i;
    OUTSIDE_LOCK();
    if (gWaitHook)
        gWaitHook();
    for (i = 0; i < gArrivedCount; i++) {
        if (gArrived[i].queue == queue) {
            *p1 = gArrived[i].block;
            *p2 = 0;
            *p3 = 0;
            for (gArrivedCount--; i < gArrivedCount; i++)
                gArrived[i] = gArrived[i + 1];
            return 0;
        }
    }
    CHECK(timeOut != kBSForever);              /* a waiting request must be able to look around */
    if (++gTicks > 200)
        longjmp(gHang, 1);                     /* a client that waits for ever */
    return -2415;                              /* kernelTimeoutErr */
}
static void complete(int i)
{
    gArrived[gArrivedCount++] = gStarted[i];
}

/* ---- the server's tasks, one message at a time ------------------------------------------------------- */
static struct { BSMessageControlBlock mcb; int full; } gInbox[3];   /* expert, family, connection */
static jmp_buf *gIdle;
static int32_t  gReplyStatus;
static uint32_t gReplyWord;
static int      gReplies;
BSOSStatus ReceiveMessageSync(BSPortID port, uint32_t types, BSMessageControlBlock *mcb, void *buffer,
                              uint32_t size, uint32_t options, int32_t timeOut)
{
    int i = (port == gBSNotificationPort) ? 0 : (port == gBSMasterPort) ? 1 : 2;
    (void)types; (void)buffer; (void)size; (void)options; (void)timeOut;
    if (!gInbox[i].full)
        longjmp(*gIdle, 1);
    gInbox[i].full = 0;
    *mcb = gInbox[i].mcb;
    return 0;
}
BSOSStatus ReplyToMessage(uint32_t message, BSOSStatus status, const void *reply, uint32_t replySize)
{
    OUTSIDE_LOCK();
    (void)message;
    gReplies++;
    gReplyStatus = status;
    gReplyWord = 0;
    if (replySize == 4)
        memcpy(&gReplyWord, reply, 4);
    return 0;
}
static void deliver(int task, const BSMessageControlBlock *mcb)
{
    jmp_buf  here;
    jmp_buf *before = gIdle;
    int      accepting = gInAccept;
    gInAccept = 0;                             /* another task */
    gInbox[task].mcb = *mcb;
    gInbox[task].full = 1;
    gIdle = &here;
    if (setjmp(here) == 0) {
        if (task == 0)
            (void)BSExpertTask(0);
        else if (task == 1)
            (void)DoFamilyServer(0);
        else
            (void)DoStoreConnServer(0);
    }
    gIdle = before;
    gInAccept = accepting;
}
static void run_tasks(void)
{
    int i;
    for (i = 0; i < gTaskCount; i++) {         /* a task may make more */
        const void *entry = gTasks[i].entry;
        if (entry == BSD11E4EntryPoints[kTV_SetupStoreTask])
            (void)SetupStoreTask(gTasks[i].parameter);
        else if (entry == BSD11E4EntryPoints[kTV_StoreStateChange])
            (void)ExpertHandleStoreStateChange(gTasks[i].parameter);
        else
            CHECK(entry == 0);
    }
    gTaskCount = 0;
}
static uint32_t device_event(const Entry *device, uint32_t event)
{
    BSAdminMessage        am;
    BSMessageControlBlock mcb;
    BSRegEntryID          id = device->id;
    memset(&am, 0, sizeof am);
    memset(&mcb, 0, sizeof mcb);
    am.header0 = 1;
    am.event = event;
    am.device = &id;
    am.result = 77;
    mcb.theType = 0x08000000U;
    mcb.messageContents = &am;
    mcb.messageContentsSize = sizeof am;
    deliver(0, &mcb);
    return am.result;
}
/* everything that follows from the events sent so far */
static void settle(void)
{
    int i;
    do {
        run_tasks();
        for (i = 0; i < gEventCount; i++)
            (void)device_event(gEvents[i], 0);
        gEventCount = 0;
    } while (gTaskCount != 0);
}

/* ---- the server's world and its clients -------------------------------------------------------------- */
static void reset(void)
{
    pool_drop_all();
    memset(gObjects, 0, sizeof gObjects);
    memset(gEntries, 0, sizeof gEntries);
    memset(gCalls, 0, sizeof gCalls);
    gObjectCount = 1;
    gEntryCount = 0;
    gTaskCount = gEventCount = gFileNotices = gStartedCount = gArrivedCount = gTicks = 0;
    gEntryDeletes = gMonitors = gStops = gAsync = gEjectable = gAsserts = 0;
    gPartitions = 0;
    gDfmCollisions = 0;
    gReuse = 0;
    gInitHook = 0;
    gCleanupHook = 0;
    gSweeperPending = gSweeperStarts = gInSweeper = gFailSweeper = gInAccept = 0;
    gBSSweeper = 0;
    gWaitHook = 0;
    gBSIterators = 0;
    gBSIteratorCount = gBSRequestBlockCount = gBSStoreCount = gBSConnectionCount = 0;
    memset(&gBSStores, 0, sizeof gBSStores);
    memset(&gBSConnections, 0, sizeof gBSConnections);
    gBSActive = gBSGoneCount = 0;
    gBSDead = 0;
    CHECK(BlockStorageServerD11E4_Main() == 0);
    gTaskCount = 0;                            /* the three server tasks: run by deliver() */
    gEntryCount = 0;
    gObjectCount = 4;
}
/* What DriverFamilyMatching does before the server hears of "added": it writes the three properties, and
 * reports each one that is on the node already (D11E4: an assert, DFMHandler.c 1837 and 2237). */
static void dfm_added(Entry *node)
{
    int i;
    for (i = 0; i < 3; i++)
        gDfmCollisions += (node->dfm >> i) & 1;
    node->dfm = 7;
}
static void plug(Entry *node)
{
    dfm_added(node);
    (void)device_event(node, 0);
    settle();
}
static Entry *add_disk(int partitions)
{
    Entry *node = entry_new();
    node->hardware = 1;
    gPartitions = partitions;
    plug(node);
    return node;
}
static uint32_t store_count(void)
{
    BSStore *s;
    uint32_t n = 0;
    for (s = gBSStores.head; s != 0; s = s->next)
        n++;
    return n;
}
static BSStore *nth_store(uint32_t n)
{
    BSStore *s = gBSStores.head;
    while (n-- != 0 && s != 0)
        s = s->next;
    return s;
}
static uint32_t live_entries(void)
{
    uint32_t i, n = 0;
    for (i = 0; i < gEntryCount; i++)
        n += (uint32_t)(gEntries[i].live && !gEntries[i].hardware);
    return n;
}
static int32_t family(const void *contents, uint32_t size, void *refcon)
{
    BSMessageControlBlock mcb;
    memset(&mcb, 0, sizeof mcb);
    mcb.messageContents = (void *)contents;
    mcb.messageContentsSize = size;
    mcb.refcon = refcon;
    deliver(1, &mcb);
    return gReplyStatus;
}
static BSStoreConnection *client_open(const BSStore *store, int32_t *status)
{
    BSOpenMessage m;
    BSPortID      port = 0;
    void         *refcon = 0;
    int32_t       err;
    m.selector = 1;
    m.store = store->regEntry;
    m.options = 0;
    err = family(&m, sizeof m, 0);
    if (status)
        *status = err;
    if (err != 0 || GetObjectInformation(gReplyWord, &port, &refcon) != 0)
        return 0;
    return (BSStoreConnection *)refcon;
}
static int32_t server_message(BSStoreConnection *conn, const void *contents, uint32_t size)
{
    BSMessageControlBlock mcb;
    memset(&mcb, 0, sizeof mcb);
    mcb.messageContents = (void *)contents;
    mcb.messageContentsSize = size;
    mcb.refcon = conn;
    deliver(2, &mcb);
    return gReplyStatus;
}
static int32_t word_message(BSStoreConnection *conn, uint32_t selector)
{
    return server_message(conn, &selector, 4);
}
static int32_t go_offline(BSStoreConnection *conn)
{
    BSGoToStateMessage m = { 0x13, kBSStateOffline };
    return server_message(conn, &m, sizeof m);
}
static int32_t client_close(BSStoreConnection *conn) { return word_message(conn, 1); }
/* flush through the accept proc, as a client's call runs */
static int32_t client_flush(BSStoreConnection *conn)
{
    BSMessageControlBlock mcb;
    uint32_t              message[3] = { 5, 0, 0 };     /* as the library sends it */
    volatile int32_t      result = 0x7777;
    memset(&mcb, 0, sizeof mcb);
    mcb.messageContents = message;
    mcb.messageContentsSize = sizeof message;
    mcb.refcon = conn;
    gInAccept = 1;
    if (setjmp(gHang) == 0)
        result = BSStoreConnAccept(&mcb, 0);
    gInAccept = 0;
    CHECK(gBSActive == 0);
    return result;
}
/* read or write: the accept proc's own work, whose message has another size on a 64-bit host */
static int32_t client_rw(BSStoreConnection *conn, uint32_t isWrite)
{
    static uint32_t blocks, memory;
    volatile int32_t result = 0x7777;
    BSActiveAdd(1U);
    gInAccept = 1;
    if (setjmp(gHang) == 0)
        result = ServerBSStoreConnRW(conn->store, &blocks, &memory, isWrite);
    gInAccept = 0;
    BSActiveAdd(0xFFFFFFFFU);
    return result;
}
static int calls_except_cleanup(void)
{
    int i, n = 0;
    for (i = 0; i < CALL_CLEANUP; i++)
        n += gCalls[i];
    return n;
}
static void reap(void)
{
    uint32_t nothing = 0;
    (void)family(&nothing, 4, 0);
}

/* the Block Storage library's two calls that the expert task makes */
BSOSStatus BSStoreOpen(BSRegEntryID *store, uint32_t options, uint32_t *connection)
{
    BSOpenMessage m;
    int32_t       err;
    OUTSIDE_LOCK();
    m.selector = 1;
    m.store = *store;
    m.options = options;
    err = family(&m, sizeof m, 0);
    *connection = gReplyWord;
    return err;
}
BSOSStatus BSStoreConnClose(uint32_t connection)
{
    BSPortID port = 0;
    void    *refcon = 0;
    if (GetObjectInformation(connection, &port, &refcon) != 0)
        return -1;
    return client_close((BSStoreConnection *)refcon);
}

/* ---- tests ------------------------------------------------------------------------------------------- */
#define SOFT (kBSEventRemoved | kBSEventSoftRequest)

static void test_question(void)
{
    Entry             *disk, other;
    BSStoreConnection *c;
    reset();
    disk = add_disk(0);
    CHECK(store_count() == 1 && live_entries() == 1 && gMonitors == 1);
    CHECK(device_event(disk, SOFT) == kBSAnswerGranted);
    c = client_open(nth_store(0), 0);
    CHECK(c != 0 && nth_store(0)->numConnections == 1);
    CHECK(client_flush(c) == 0 && client_rw(c, 0) == 0);
    CHECK(device_event(disk, SOFT) == kBSAnswerDenied);
    CHECK(client_close(c) == 0 && nth_store(0)->numConnections == 0);
    CHECK(device_event(disk, SOFT) == kBSAnswerGranted);
    gEjectable = 0;
    memset(&other, 0, sizeof other);
    other.id.contents[0] = 999;
    CHECK(device_event(&other, SOFT) == kBSAnswerGranted);
    CHECK(device_event(&other, kBSEventRemoved) == kBSAnswerGranted);
    CHECK(device_event(disk, kBSEventSoftRequest) == kBSAnswerGranted);       /* "may I add?" */
    CHECK(device_event(disk, 0x40000000U | kBSEventRemoved) == kBSAnswerGranted);   /* a warning */
    CHECK(store_count() == 1 && gTaskCount == 0 && (nth_store(0)->flags & kBSStoreGone) == 0U);
}

static void test_partitions_question(void)
{
    Entry             *disk;
    BSStoreConnection *c;
    BSStore           *phys, *part;
    reset();
    disk = add_disk(3);
    phys = nth_store(0);
    CHECK(store_count() == 4 && phys->numChildren == 3 && phys->partitioned == 1);
    CHECK(phys->numConnections == 1);                              /* the server's own */
    CHECK(device_event(disk, SOFT) == kBSAnswerGranted);
    part = nth_store(2);
    c = client_open(part, 0);
    CHECK(c != 0);
    CHECK(device_event(disk, SOFT) == kBSAnswerDenied);
    CHECK(client_close(c) == 0);
    CHECK(device_event(disk, SOFT) == kBSAnswerGranted);
    c = client_open(phys, 0);
    CHECK(device_event(disk, SOFT) == kBSAnswerDenied);
    CHECK(client_close(c) == 0);
}

static void test_removed_idle(int partitions)
{
    Entry *disk;
    int    calls, notices;
    reset();
    disk = add_disk(partitions);
    calls = calls_except_cleanup();
    notices = gFileNotices;
    CHECK(device_event(disk, kBSEventRemoved) == kBSAnswerGranted);
    CHECK(live_entries() == 0 && gBSStores.nrHead == 0);
    CHECK(store_count() == (uint32_t)(1 + partitions) && gCalls[CALL_CLEANUP] == 0);   /* the expert deletes nothing */
    CHECK(gSweeperStarts == 1);
    sweep_once();                              /* seen idle: nothing goes yet */
    CHECK(store_count() == (uint32_t)(1 + partitions) && gCalls[CALL_CLEANUP] == 0 && gSweeperPending);
    sweep_once();                              /* idle twice: the leaves go, not yet what carries them */
    CHECK(store_count() == (partitions != 0 ? 1U : 0U) && gCalls[CALL_CLEANUP] == (partitions != 0 ? partitions : 1));
    if (partitions != 0) {
        sweep_once();
        CHECK(store_count() == 1);
        sweep_once();
    }
    CHECK(!gSweeperPending && gBSSweeper == 0);
    CHECK(store_count() == 0 && gBSGoneCount == 0);
    CHECK(calls_except_cleanup() == calls);
    CHECK(gCalls[CALL_CLEANUP] == 1 + partitions);
    CHECK(gCalls[CALL_PCLEANUP] == (partitions != 0 ? 1 : 0));
    CHECK(gFileNotices == notices && gEventCount == 0 && gStops == 1);
    CHECK(gBSConnectionCount == 0);
    reap();
    CHECK(gBSDead == 0);
    /* again: harmless */
    CHECK(device_event(disk, kBSEventRemoved) == kBSAnswerGranted);
    CHECK(device_event(disk, SOFT) == kBSAnswerGranted);
    CHECK(store_count() == 0 && gStops == 1 && gCalls[CALL_CLEANUP] == 1 + partitions);
}

static void test_removed_with_clients(void)
{
    Entry                *disk;
    BSStoreConnection    *c, *cp;
    BSStore              *phys, *part, probe;
    BSIORequestBlock      top;
    BSNotifyQueue         q;
    BSErrorList          *errors = 0;
    BSStoreMPIInfo        info;
    BSSetPartitionMessage set;
    BSGetPartitionMessage get;
    BSPartitionDescriptor desc;
    BSIORequestBlock     *done = 0;
    BSOSStatus            status = 0;
    int32_t               openStatus = 0;
    int                   calls, deletes;

    reset();
    disk = add_disk(3);
    phys = nth_store(0);
    part = nth_store(1);
    c = client_open(phys, 0);
    cp = client_open(part, 0);
    probe = *part;
    CHECK(device_event(disk, kBSEventRemoved) == kBSAnswerGranted);
    sweep();
    CHECK(gSweeperPending);
    CHECK(store_count() == 2 && live_entries() == 0 && gBSStores.nrHead == 0);   /* the two in use stay */
    CHECK((phys->flags & kBSStoreGone) != 0U && (part->flags & kBSStoreGone) != 0U);
    calls = calls_except_cleanup();
    deletes = gEntryDeletes;
    CHECK(client_open(&probe, &openStatus) == 0 && openStatus == kBSErrIOFailed);
    CHECK(client_rw(cp, 0) == kBSErrIOFailed && client_rw(cp, 1) == kBSErrIOFailed);
    CHECK(client_rw(c, 0) == kBSErrIOFailed);
    CHECK(client_flush(cp) == kBSErrIOFailed && client_flush(c) == kBSErrIOFailed);
    CHECK(word_message(c, 4) == kBSErrIOFailed);                       /* info */
    CHECK(word_message(c, 0x12) == kBSErrIOFailed);                    /* delete and close */
    CHECK(go_offline(c) == kBSErrIOFailed);
    memset(&set, 0, sizeof set);
    set.selector = 9;
    CHECK(server_message(c, &set, 0x150) == kBSErrIOFailed);
    get.selector = 8;
    get.target = &desc;
    get.entryNum = 0;
    CHECK(ServerBSStoreConnGetPartition(phys, 1, get.entryNum, get.target) == kBSErrIOFailed);
    CHECK(BSStoreGetMPIInfo(part, &info) == kBSErrIOFailed);
    /* a plug-in's own request on a gone Store ends at once with an error */
    memset(&top, 0, sizeof top);
    CHECK(BSInitNotifyQueue(&q) == 0);
    top.queue = &q;
    gInAccept = 1;
    CHECK(BSStoreRW(phys, 0, 0, &top, 0, 0, &errors) == kBSIOStatusPending);
    CHECK(BSStoreFlush(phys, &top, 0, &errors) == kBSIOStatusPending);
    while (q.doneHead != 0) {
        CHECK(BSWaitForNotification(&q, kBSTickMs, &done, &status) == 0);
        CHECK(status == kBSErrIOFailed && done->errors != 0 && done->errors->error == kBSErrIOFailed);
        DisposeErrorList(done->errors);
        BSDeallocateRequestBlock(done);
        q.count--;
    }
    gInAccept = 0;
    CHECK(q.count == 0 && top.outstanding == 0);
    CHECK(calls_except_cleanup() == calls && gEntryDeletes == deletes);
    CHECK(device_event(disk, kBSEventRemoved) == kBSAnswerGranted);
    CHECK(client_close(c) == 0);
    sweep();
    CHECK(store_count() == 2);                  /* the disk still has a partition on it */
    CHECK(client_close(cp) == 0);
    CHECK(store_count() == 2);                  /* only the sweeper deletes */
    sweep();
    CHECK(!gSweeperPending && gSweeperStarts == 1);
    CHECK(store_count() == 0 && gBSConnectionCount == 0 && gBSGoneCount == 0);
    CHECK(gCalls[CALL_CLEANUP] == 4 && gCalls[CALL_PCLEANUP] == 1 && calls_except_cleanup() == calls);
    reap();
}

static void test_new_device_same_place(void)
{
    Entry             *disk;
    BSStoreConnection *oldConn, *newConn;
    BSStore           *old, *fresh, *s;
    reset();
    disk = add_disk(3);
    old = nth_store(1);
    oldConn = client_open(old, 0);
    CHECK(device_event(disk, kBSEventRemoved) == kBSAnswerGranted);
    sweep();
    gPartitions = 3;
    plug(disk);
    CHECK(store_count() == 2 + 4 && live_entries() == 4 && gMonitors == 2);
    fresh = 0;
    for (s = gBSStores.head; s != 0; s = s->next)
        if ((s->flags & kBSStoreGone) == 0U && !s->isPhysical && fresh == 0)
            fresh = s;
    CHECK(fresh != 0 && fresh != old && fresh->numParents == 1 && (fresh->parents[0]->flags & kBSStoreGone) == 0U);
    newConn = client_open(fresh, 0);
    CHECK(newConn != 0 && client_rw(newConn, 0) == 0 && client_rw(oldConn, 0) == kBSErrIOFailed);
    CHECK(device_event(disk, SOFT) == kBSAnswerDenied);          /* asks about the new one */
    CHECK(client_close(oldConn) == 0);
    sweep();
    CHECK(!gSweeperPending && store_count() == 4 && client_rw(newConn, 0) == 0);
    CHECK(client_close(newConn) == 0);
    CHECK(device_event(disk, kBSEventRemoved) == kBSAnswerGranted);
    sweep();
    CHECK(store_count() == 0 && gStops == 2 && gSweeperStarts == 2);
    reap();
}

static Entry *gPulled;
static int    gPullAt, gCompleteAt, gWaitCount;
static void on_wait(void)
{
    int i;
    gWaitCount++;
    if (gWaitCount == gPullAt) {
        uint32_t before = store_count();
        int      accepting = gInAccept;
        (void)device_event(gPulled, kBSEventRemoved);
        gInAccept = 0;
        sweep();                               /* must not delete under a request */
        gInAccept = accepting;
        CHECK(store_count() == before && gSweeperPending);
    }
    if (gWaitCount == gCompleteAt)
        for (i = 0; i < gStartedCount; i++)
            complete(i);
}
static void arm(Entry *disk, int pullAt, int completeAt)
{
    gPulled = disk;
    gPullAt = pullAt;
    gCompleteAt = completeAt;
    gWaitCount = 0;
    gStartedCount = gArrivedCount = gTicks = 0;
    gAsync = 1;
    gWaitHook = on_wait;
}

static void test_waiting(int partitions)
{
    Entry             *disk;
    BSStoreConnection *c;
    int                completions, each = partitions != 0 ? 2 : 1;  /* a partition's request runs twice */

    /* a slow disk that stays is waited for, however long */
    reset();
    disk = add_disk(partitions);
    c = client_open(nth_store(partitions != 0 ? 1U : 0U), 0);
    arm(disk, 0, 40);
    CHECK(client_rw(c, 0) == 0 && gCalls[CALL_COMPLETION] == each && gWaitCount == 40);
    arm(disk, 0, 3);
    CHECK(client_flush(c) == 0 && gCalls[CALL_COMPLETION] == 2 * each);

    /* removed while it waits, and no completion ever comes */
    completions = gCalls[CALL_COMPLETION];
    arm(disk, 2, 0);
    CHECK(client_rw(c, 1) == kBSErrIOFailed);
    CHECK(gWaitCount == 1 + (int)kBSGoneTicks && gCalls[CALL_COMPLETION] == completions);
    CHECK((nth_store(0)->flags & kBSStoreGone) != 0U && gBSRequestBlockCount == 0);
    CHECK(client_rw(c, 0) == kBSErrIOFailed && client_flush(c) == kBSErrIOFailed && client_close(c) == 0);
    sweep();
    CHECK(store_count() == 0 && !gSweeperPending);
    reap();

    /* removed while it waits, and the completion arrives: the plug-in is not called with it */
    reset();
    disk = add_disk(partitions);
    c = client_open(nth_store(partitions != 0 ? 1U : 0U), 0);
    arm(disk, 1, 3);
    CHECK(client_flush(c) == kBSErrIOFailed && gCalls[CALL_COMPLETION] == 0 && gWaitCount == 3);
    CHECK(gBSRequestBlockCount == 0 && client_close(c) == 0);
    sweep();
    CHECK(store_count() == 0);
    reap();
}

/* A completion that arrives for a request already finished is not taken a second time. */
static void test_late_completion(void)
{
    BSNotifyQueue     q;
    BSIORequestBlock *done = 0;
    BSOSStatus        status = 0;
    BSIORequestBlock  stranger;
    reset();
    CHECK(BSInitNotifyQueue(&q) == 0);
    gArrived[0].queue = q.kernelQueue;
    gArrived[0].block = &stranger;
    gArrivedCount = 1;
    CHECK(BSWaitForNotification(&q, kBSTickMs, &done, &status) == -2415 && done == 0);
}

static Entry *gUnplug;
static void pull_now(void) { (void)device_event(gUnplug, kBSEventRemoved); }

static void test_setup_running(void)
{
    Entry *disk;

    /* removed before the setup task has run */
    reset();
    disk = entry_new();
    disk->hardware = 1;
    disk->dfm = 7;
    (void)device_event(disk, 0);
    CHECK(store_count() == 1 && gTaskCount == 1);
    (void)device_event(disk, kBSEventRemoved);
    sweep();
    CHECK(store_count() == 1);                              /* the task holds it */
    settle();
    sweep();
    CHECK(store_count() == 0 && calls_except_cleanup() == 0 && gCalls[CALL_CLEANUP] == 0);
    CHECK(live_entries() == 0 && gMonitors == 0);
    reap();

    /* removed while the plug-in's Init runs */
    reset();
    disk = entry_new();
    disk->hardware = 1;
    disk->dfm = 7;
    gUnplug = disk;
    gInitHook = pull_now;
    (void)device_event(disk, 0);
    settle();
    sweep();
    CHECK(store_count() == 0 && gCalls[CALL_INIT] == 1 && gCalls[CALL_INFO] == 0);
    CHECK(gCalls[CALL_CLEANUP] == 1 && live_entries() == 0 && gEventCount == 0 && gMonitors == 0);
    reap();

    /* removed before the Store's own "added" is handled: nothing is read from its deleted entry */
    reset();
    disk = entry_new();
    disk->hardware = 1;
    disk->dfm = 7;
    gPartitions = 3;
    (void)device_event(disk, 0);
    run_tasks();
    CHECK(gEventCount == 1);
    gInitHook = 0;
    BSAdd(&nth_store(0)->busy, 1U);                         /* as while its task still sends the notice */
    (void)device_event(disk, kBSEventRemoved);
    gAsserts = 0;
    (void)device_event(gEvents[0], 0);
    gEventCount = 0;
    CHECK(gAsserts == 0 && gTaskCount == 0 && gCalls[CALL_PEXAMINE] == 0);
    BSAdd(&nth_store(0)->busy, 0xFFFFFFFFU);
    sweep();
    CHECK(store_count() == 0);
    reap();

    /* removed while the partitions' setup tasks have not run */
    reset();
    disk = entry_new();
    disk->hardware = 1;
    disk->dfm = 7;
    gPartitions = 3;
    (void)device_event(disk, 0);
    run_tasks();                                            /* the disk */
    CHECK(gEventCount == 1);
    (void)device_event(gEvents[0], 0);                      /* its partitions are made */
    gEventCount = 0;
    CHECK(store_count() == 4 && gTaskCount == 3);
    (void)device_event(disk, kBSEventRemoved);
    CHECK(store_count() == 4);
    settle();
    sweep();
    CHECK(store_count() == 0 && gCalls[CALL_INIT] == 1 && gCalls[CALL_CLEANUP] == 1);
    CHECK(gCalls[CALL_PCLEANUP] == 1 && live_entries() == 0 && gBSConnectionCount == 0);
    reap();
}

static void test_iterator(void)
{
    Entry    *disk;
    uint32_t  create[5], next[1];
    BSStore  *phys;
    BSPortID  port = 0;
    void     *refcon = 0;
    reset();
    disk = add_disk(3);
    phys = nth_store(0);
    create[0] = 0x01000001U;
    memcpy(&create[1], &phys->regEntry, 16);
    CHECK(family(create, sizeof create, 0) == 0);
    CHECK(GetObjectInformation(gReplyWord, &port, &refcon) == 0 && refcon != 0);
    next[0] = 0x01000007U;
    CHECK(family(next, 4, refcon) == 0);
    (void)device_event(disk, kBSEventRemoved);
    sweep();
    CHECK(store_count() == 0);
    CHECK(family(next, 4, refcon) == kBSIterNoMore);
    CHECK(((BSStoreIterator *)refcon)->store == 0 || ((BSStoreIterator *)refcon)->store != phys);
    next[0] = 0x01000002U;
    CHECK(family(next, 4, refcon) == 0);
    CHECK(family(create, sizeof create, 0) == kBSIterNoStore);
}

/* Server hardening: what the server does not expect is answered with an error and nothing is read from it. */
static void test_rejected(void)
{
    Entry                *disk;
    BSStoreConnection    *c;
    BSMessageControlBlock mcb;
    BSAdminMessage        am;
    BSStateMessage        state;
    uint32_t              word[3], message[3];
    static uint32_t       blocks, memory;
    BSRWMessage           rw;
    uint32_t              sel;
    int                   flushes, replies;
    BSPortID              port = 0;
    void                 *master = 0, *iterator = 0;
    uint32_t              create[5];

    reset();
    disk = add_disk(0);
    /* iterator selectors on the family object (refcon 233) and on no object; unknown and short ones */
    master = (void *)233;
    for (sel = 0x01000002U; sel <= 0x01000008U; sel++) {
        CHECK(family(&sel, 4, master) == kBSErrBadMessage);
        CHECK(family(&sel, 4, 0) == kBSErrBadMessage);
    }
    sel = 0x01000009U;
    CHECK(family(&sel, 4, master) == kBSErrBadMessage);
    sel = 2U;
    CHECK(family(&sel, 4, master) == kBSErrBadMessage);
    CHECK(family(&sel, 3, master) == kBSErrBadMessage);
    create[0] = 0x01000001U;
    memcpy(&create[1], &nth_store(0)->regEntry, 16);
    CHECK(family(create, sizeof create, master) == 0);
    CHECK(GetObjectInformation(gReplyWord, &port, &iterator) == 0);
    word[0] = 0x01000005U;
    CHECK(family(word, 4, iterator) == kBSIterNoMore);     /* a real iterator is served: no children */
    word[0] = 0x01000002U;
    CHECK(family(word, 4, iterator) == 0);
    CHECK(family(word, 4, iterator) == kBSErrBadMessage);  /* disposed of: no longer one */

    c = client_open(nth_store(0), 0);
    CHECK(c != 0);
    /* store connection, server task */
    word[0] = 6;
    CHECK(server_message(c, word, 4) == kBSErrBadMessage);
    CHECK(server_message(c, word, 2) == kBSErrBadMessage);
    /* accept proc: unknown selector, short message, flush of the wrong size */
    flushes = gCalls[CALL_FLUSH];
    for (sel = 0; sel < 4; sel++) {
        uint32_t size = sel == 0 ? 2U : sel == 1 ? 4U : sel == 2 ? 8U : 0x0CU;
        message[0] = sel == 3 ? 7U : 5U;
        message[1] = message[2] = 0;
        memset(&mcb, 0, sizeof mcb);
        mcb.messageContents = message;
        mcb.messageContentsSize = size;
        mcb.refcon = c;
        gInAccept = 1;
        CHECK(BSStoreConnAccept(&mcb, 0) == kBSErrBadMessage && gReplyStatus == kBSErrBadMessage);
        gInAccept = 0;
    }
    CHECK(gCalls[CALL_FLUSH] == flushes && gBSActive == 0);
    CHECK(client_flush(c) == 0 && gCalls[CALL_FLUSH] == flushes + 1);

    /* a message cut off at the receive buffer */
    memset(&mcb, 0, sizeof mcb);
    mcb.messageContents = gBSStoreConnMessage.body;
    mcb.messageContentsSize = 0x150;
    mcb.refcon = c;
    memset(gBSStoreConnMessage.body, 0, sizeof gBSStoreConnMessage.body);
    sel = 9;                                               /* a partition write, all but 0x100 bytes lost */
    memcpy(gBSStoreConnMessage.body, &sel, 4);
    deliver(2, &mcb);
    CHECK(gReplyStatus == kBSErrBadMessage);

    /* selectors 2 and 3: the copies' results are used */
    rw.selector = 2;
    rw.blocks = &blocks;
    rw.memory = &memory;
    memset(&mcb, 0, sizeof mcb);
    mcb.messageContents = &rw;
    mcb.messageContentsSize = 0x0C;
    gListCopies = gMemCopies = gListDeletes = 0;
    gListCopyError = -1;
    CHECK(BSServerStoreConnRWRequest(&mcb, c->store, 0) == -1);
    CHECK(gMemCopies == 0 && gListDeletes == 0);
    gListCopyError = 0;
    gMemCopyError = -2;
    CHECK(BSServerStoreConnRWRequest(&mcb, c->store, 0) == -2);
    CHECK(gListCopies == 1 && gListDeletes == 1);
    gMemCopyError = 0;
    CHECK(BSServerStoreConnRWRequest(&mcb, c->store, 1) == 0 && gListCopies == 2 && gMemCopies == 1);
    CHECK(gListDeletes == 2);
    mcb.options = 8;                                       /* a privileged sender: no copies */
    CHECK(BSServerStoreConnRWRequest(&mcb, c->store, 1) == 0 && gListCopies == 2 && gMemCopies == 1);
    rw.blocks = 0;
    CHECK(BSServerStoreConnRWRequest(&mcb, c->store, 1) == kBSErrBadMessage);
    CHECK(client_close(c) == 0);

    /* expert: admin and state messages that are short, unknown or sent by value */
    memset(&am, 0, sizeof am);
    memset(&mcb, 0, sizeof mcb);
    am.header0 = 1;
    am.device = &disk->id;
    am.event = kBSEventRemoved;
    mcb.theType = 0x08000000U;
    mcb.messageContents = &am;
    mcb.messageContentsSize = 8;                           /* too short for either */
    replies = gReplies;
    gReplyStatus = 0;
    deliver(0, &mcb);
    CHECK(gReplies == replies + 1 && gReplyStatus == kBSErrBadMessage);
    mcb.messageContentsSize = (uint32_t)offsetof(BSAdminMessage, event); /* too short for a notification */
    deliver(0, &mcb);
    CHECK(gReplyStatus == kBSErrBadMessage);
    mcb.messageContents = 0;                               /* by value: nothing arrives */
    mcb.messageContentsSize = sizeof am;
    deliver(0, &mcb);
    CHECK(gReplyStatus == kBSErrBadMessage);
    CHECK((nth_store(0)->flags & kBSStoreGone) == 0U);
    mcb.messageContents = &am;
    am.header0 = 3;                                        /* arbitration: not ours */
    gReplyStatus = 0;
    deliver(0, &mcb);
    CHECK(gReplyStatus == kBSErrBadMessage);
    am.header0 = 2;
    am.subType = 3;                                        /* a power message that is no usage request */
    gReplyStatus = 0;
    deliver(0, &mcb);
    CHECK(gReplyStatus == kBSErrBadMessage);
    memset(&mcb, 0, sizeof mcb);
    state.store = nth_store(0);
    state.selector = 7;
    state.state = kBSStateOnline;
    mcb.messageContents = &state;
    mcb.messageContentsSize = sizeof state;
    deliver(0, &mcb);
    CHECK(gReplyStatus == kBSErrBadMessage);
    state.selector = 2;
    gReplyStatus = 0;
    mcb.messageContentsSize = 4;
    deliver(0, &mcb);
    CHECK(gReplyStatus == kBSErrBadMessage && gTaskCount == 0);
    reap();
}

static void test_usage_poll(void)
{
    Entry                *disk;
    BSAdminMessage        am;
    BSMessageControlBlock mcb;
    BSStateMessage        state;
    reset();
    disk = add_disk(0);
    memset(&am, 0, sizeof am);
    memset(&mcb, 0, sizeof mcb);
    am.header0 = 2;
    am.subType = 1;
    am.refCon = gMonitored;
    mcb.theType = 0x08000000U;
    mcb.messageContents = &am;
    mcb.messageContentsSize = sizeof am;
    nth_store(0)->ioRequestCount = 41;
    deliver(0, &mcb);
    CHECK(gReplyStatus == 0 && gReplyWord == 41);
    state.store = gMonitored;
    (void)device_event(disk, kBSEventRemoved);
    deliver(0, &mcb);                                       /* a poll still under way */
    CHECK(gReplyStatus == kBSErrIOFailed);
    state.selector = 2;                                     /* a plug-in's late state change */
    state.state = kBSStateOnline;
    memset(&mcb, 0, sizeof mcb);
    mcb.messageContents = &state;
    mcb.messageContentsSize = sizeof state;
    gReplyStatus = 77;
    deliver(0, &mcb);
    CHECK(gReplyStatus == 0 && gTaskCount == 0);
    reap();
}

/* Ejecting one partition takes the whole disk offline: every other partition must go, not every second. */
static void test_offline_three(void)
{
    BSStoreConnection *c;
    BSStore           *phys;
    reset();
    gEjectable = 1;
    (void)add_disk(3);
    phys = nth_store(0);
    c = client_open(nth_store(1), 0);
    CHECK(go_offline(c) == 0);
    CHECK(store_count() == 1 && phys->numChildren == 0 && phys->curState == kBSStateOffline);
    CHECK(gCalls[CALL_CLEANUP] == 3 && gCalls[CALL_PCLEANUP] == 1 && gCalls[CALL_GOTO] == 4);
    CHECK(gBSConnectionCount == 0 && live_entries() == 0);
}

/* Removals close together share one sweeper; one that arrives during a slow Cleanup is not lost. */
static Entry *gSecond;
static void pull_second(void)
{
    int sweeping = gInSweeper;
    jmp_buf saved;
    memcpy(saved, gSweeperSleeps, sizeof saved);
    gInSweeper = 0;                            /* the expert runs while Cleanup is slow */
    (void)device_event(gSecond, kBSEventRemoved);
    gInSweeper = sweeping;
    memcpy(gSweeperSleeps, saved, sizeof saved);
}
static void test_one_sweeper(void)
{
    Entry             *a, *b;
    BSStoreConnection *c;

    reset();
    a = add_disk(0);
    b = add_disk(0);
    c = client_open(nth_store(0), 0);
    (void)device_event(a, kBSEventRemoved);
    (void)device_event(b, kBSEventRemoved);
    CHECK(gSweeperStarts == 1 && store_count() == 2 && gCalls[CALL_CLEANUP] == 0);
    sweep();
    CHECK(gSweeperPending && store_count() == 1);
    (void)device_event(a, kBSEventRemoved);    /* again, while it sleeps */
    CHECK(gSweeperStarts == 1);
    CHECK(client_close(c) == 0);
    sweep();
    CHECK(!gSweeperPending && store_count() == 0 && gSweeperStarts == 1);

    reset();
    a = add_disk(0);
    gSecond = add_disk(0);
    (void)device_event(a, kBSEventRemoved);
    gCleanupHook = pull_second;                /* the expert answers during a's Cleanup */
    sweep();
    CHECK(!gSweeperPending && gSweeperStarts == 1 && store_count() == 0 && gCalls[CALL_CLEANUP] == 2);

    /* no task could be made: the records wait for the next "removed" */
    reset();
    a = add_disk(0);
    b = add_disk(0);
    gFailSweeper = 1;
    (void)device_event(a, kBSEventRemoved);
    CHECK(!gSweeperPending && gBSSweeper == 0 && store_count() == 2);
    gFailSweeper = 0;
    (void)device_event(b, kBSEventRemoved);
    sweep();
    CHECK(store_count() == 0);
    reap();
}

/* A record seen idle once and then in use again starts over. */
static void test_idle_twice(void)
{
    Entry *disk;

    reset();
    disk = add_disk(0);
    (void)device_event(disk, kBSEventRemoved);
    sweep_once();
    CHECK((nth_store(0)->flags & kBSStoreIdleSeen) != 0U);
    BSActiveAdd(1U);                           /* a request is under way somewhere */
    sweep_once();
    CHECK(store_count() == 1 && (nth_store(0)->flags & kBSStoreIdleSeen) == 0U);
    BSActiveAdd(0xFFFFFFFFU);
    sweep_once();
    CHECK(store_count() == 1);
    BSAdd(&nth_store(0)->busy, 1U);            /* held again */
    sweep_once();
    CHECK(store_count() == 1 && (nth_store(0)->flags & kBSStoreIdleSeen) == 0U);
    BSAdd(&nth_store(0)->busy, 0xFFFFFFFFU);
    sweep_once();
    CHECK(store_count() == 1 && gCalls[CALL_CLEANUP] == 0);
    sweep_once();
    CHECK(store_count() == 0 && gCalls[CALL_CLEANUP] == 1 && !gSweeperPending);
    reap();
}

/* Put the same node in and out again and again: it is found and served each time, DriverFamilyMatching meets
 * no property of the last time, and no memory is kept. */
static size_t blocks_used(void)
{
    size_t i, n = 0;
    for (i = 0; i < MAX_BLOCKS; i++)
        n += gBlocks[i] != 0;
    return n;
}
static void test_replug_rounds(int partitions)
{
    Entry             *node;
    BSStoreConnection *c;
    BSStore           *s;
    size_t             after = 0;
    int                round, i;

    reset();
    gReuse = 1;
    node = add_disk(partitions);
    for (round = 0; round < 200; round++) {
        CHECK(store_count() == (partitions ? 1U + (uint32_t)partitions : 1U) && node->dfm == 7);
        for (s = gBSStores.head; s != 0 && s->numChildren != 0; s = s->next) {
        }
        c = client_open(s, 0);
        CHECK(c != 0 && client_rw(c, 0) == 0 && client_flush(c) == 0);
        /* a question and a warning leave the node's properties alone */
        (void)device_event(node, SOFT);
        (void)device_event(node, 0x40000000U | kBSEventRemoved);
        CHECK(node->dfm == 7);
        (void)device_event(node, kBSEventRemoved);
        CHECK(node->dfm == 0);                     /* at once, while the client still holds the record */
        if ((round & 1) != 0) {                    /* back before the old record can be deleted */
            gPartitions = partitions;
            plug(node);
            CHECK(client_rw(c, 0) == kBSErrIOFailed);
        }
        CHECK(client_close(c) == 0);
        for (i = 0; i < 8; i++)
            sweep_once();
        reap();
        if ((round & 1) == 0) {
            CHECK(store_count() == 0);
            gPartitions = partitions;
            plug(node);
        }
        if (round == 3)
            after = blocks_used();
        if (round > 3 && (round & 1) == 1)
            CHECK(blocks_used() == after);
    }
    CHECK(gDfmCollisions == 0);
    (void)device_event(node, kBSEventRemoved);
    sweep();
    reap();
    CHECK(store_count() == 0 && node->dfm == 0);
}

int main(void)
{
    test_idle_twice();
    test_one_sweeper();
    test_question();
    test_partitions_question();
    test_removed_idle(0);
    test_removed_idle(3);
    test_removed_with_clients();
    test_new_device_same_place();
    test_waiting(0);
    test_waiting(3);
    test_late_completion();
    test_setup_running();
    test_iterator();
    test_rejected();
    test_usage_poll();
    test_offline_three();
    test_replug_rounds(0);
    test_replug_rounds(3);
    pool_drop_all();
    printf("block storage server: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
