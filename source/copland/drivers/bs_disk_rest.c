/*
 * bs_disk_rest.c: lets a fixed SCSI disk rest. A Block Storage mapping plug-in of our own that stands
 * where D11E4's BSSCSIDisk stood and passes every call on to it; D11E4's plug-in keeps doing all I/O,
 * unchanged, as the library "BSSCSIDiskApple".
 *
 * A background task registers two states with PowerServer, "on--" and "stan", and carries them out with
 * START STOP UNIT. IO, Flush and Format count themselves in flight; a disk is stopped only with none in
 * flight, and any request that finds it stopped starts it first. The server tells a disk to rest when
 * its usage count has stood still for the disk time, and to start before a restart or shutdown.
 *
 * A Flush for a resting disk is answered as done, without waking it: the rest has written the cache. No
 * Flush counts as use of a disk: the system flushes every few seconds with nothing to write, so the driver
 * takes back the one that BlockStorageServer adds to the store's usage count.
 *
 * Nothing on the IO path calls the Power library: the server may itself be waiting for this disk.
 *
 * Any request that finds the disk not running sends START itself and none waits for another's: the
 * request that started first may need a page from this disk before it can go on. A second START to a
 * running disk does nothing. The only wait is for the power task's STOP, whose stack is resident.
 */
#include "block_storage_server_d11e4.h"
#include "start_disk_info.h"
#include "power_management.h"

/* The usage count that the server reports to PowerServer (D11E4's place for it, and our rebuild's). */
BSD_STATIC_ASSERT(offsetof(BSStore, ioRequestCount) == 0x40, rd_store_count);

/* ---- imports ------------------------------------------------------------------------------------- */
typedef struct RDControlBlock {          /* MessageControlBlock */
    uint32_t message, addressSpace, sendingKernelProcess, sendingTask;
    void    *refcon;
    uint32_t options, theType;
    void    *contents;
    uint32_t contentsSize;
    void    *replyBuffer;
    uint32_t replyBufferSize;
    int32_t  currentStatus;
    uint32_t reserved[4];
} RDControlBlock;

extern int32_t  CreatePort(uint32_t options, uint32_t *port);
extern int32_t  DeletePort(uint32_t port);
extern int32_t  CreateObject(uint32_t port, void *refcon, uint32_t options, uint32_t *object);
extern int32_t  ReceiveMessageSync(uint32_t port, uint32_t types, RDControlBlock *mcb, void *buffer,
                                   uint32_t size, uint32_t options, int32_t timeOut);
extern int32_t  ReplyToMessage(uint32_t message, int32_t status, const void *reply, uint32_t replySize);
extern int32_t  SendMessageSync(uint32_t object, uint32_t type, const void *contents, uint32_t size,
                                void *reply, uint32_t *replySize, uint32_t options, int32_t timeOut);
extern int32_t  CreateTask(uint32_t name, uint32_t process, const void *entry, void *parameter, void *stack,
                           uint32_t stackSize, const void *notification, uint32_t options, uint32_t *task);
extern uint32_t CurrentKernelProcessID(void);
extern int32_t  DelayFor(int32_t duration);
extern void    *PoolAllocateResident(uint32_t size, uint8_t clear);
extern int32_t  PoolDeallocate(void *address);
extern int32_t  PMManageDeviceState(PMRegRef *device, uint32_t adminObject, PMDeviceDescription *states,
                                    uint32_t size, uint32_t current, void *refCon, void **newRef);
extern int32_t  PMStopManaging(void *ref);
/* The data, CDB and flags objects are passed by value, so they are words here (the CDB object is a
 * 16-bit length and 16 bytes of CDB). */
extern int32_t  SCSIExecIOSyncCmd(uint32_t connection, uint32_t data, uint32_t dataLength,
                                  uint32_t dataTypeAndCount, uint32_t cdb0, uint32_t cdb1, uint32_t cdb2,
                                  uint32_t cdb3, uint32_t cdb4, uint32_t flags, uint32_t ioAndTransfer,
                                  uint32_t *result, uint32_t *tag);
extern int32_t  RegCreateProperty(uint32_t transaction, const PMRegRef *entry, const char *name,
                                  const void *value, uint32_t size, uint32_t modifiers, void *instance);
extern int32_t  RegDeleteProperty(uint32_t transaction, const PMRegRef *entry, const char *name,
                                  uint32_t instance);
/* D11E4's plug-in table. */
extern BSStoreMappingOps RDAppleOps;

/* ---- atomic operations and calls into D11E4's plug-in (the host test brings its own) -------------- */
#ifndef RD_HOST_TEST
#define RD_LOAD(p)         __atomic_load_n((p), __ATOMIC_SEQ_CST)
#define RD_STORE(p, v)     __atomic_store_n((p), (v), __ATOMIC_SEQ_CST)
#define RD_ADD(p, v)       (void)__atomic_add_fetch((p), (v), __ATOMIC_SEQ_CST)
#define RD_CAS(p, old, new) rd_cas((p), (old), (new))
static int rd_cas(uint32_t *p, uint32_t old, uint32_t value)
{
    return __atomic_compare_exchange_n(p, &old, value, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
}

/* Call a CFM transition vector with up to six words. */
uint32_t RDCallApple(const void *tv, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d, uintptr_t e,
                     uintptr_t f);
__asm__(
    "    .text\n"
    "    .align 2\n"
    "    .globl RDCallApple\n"
    "    .type RDCallApple,@function\n"
    "RDCallApple:\n"
    "    mflr  0\n"
    "    stwu  1,-64(1)\n"
    "    stw   0,56(1)\n"
    "    stw   2,20(1)\n"
    "    mr    12,3\n"
    "    mr    3,4\n"
    "    mr    4,5\n"
    "    mr    5,6\n"
    "    mr    6,7\n"
    "    mr    7,8\n"
    "    mr    8,9\n"
    "    lwz   0,0(12)\n"
    "    lwz   2,4(12)\n"
    "    mtctr 0\n"
    "    bctrl\n"
    "    lwz   2,20(1)\n"
    "    lwz   0,56(1)\n"
    "    addi  1,1,64\n"
    "    mtlr  0\n"
    "    blr\n"
    "    .size RDCallApple,.-RDCallApple\n");
#endif
#define RD_WORD(p) ((uintptr_t)(const void *)(p))

/* ---- data ---------------------------------------------------------------------------------------- */
#define RD_FOURCC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))
#define RD_FOREVER 0x7FFFFFFF
#define RD_DISKS   8

/* A disk's word: the state in the low two bits, above them the number of rests begun, so that a START
 * that is overtaken by a later rest cannot mark the disk as running. */
enum { RD_ON = 0, RD_STOPPING, RD_RESTING, RD_STARTING, RD_STATE = 3, RD_NEXT = 4 };

/* SCSIExecIOSyncCmd flags as D11E4's plug-in uses them, and the CDB operation codes. */
#define RD_FLAGS_NONE 0xC0050000u
#define RD_FLAGS_IN   0x40018000u
enum { RD_TEST_UNIT_READY = 0x00, RD_INQUIRY = 0x12, RD_START_STOP = 0x1B, RD_READ10 = 0x28 };
enum { RD_SECTOR = 512, RD_MAP_ENTRIES = 64, RD_READ_TRIES = 3, RD_READ_PAUSE_MS = 100 };

typedef struct RDDisk {
    uint32_t    word;                    /* see above */
    uint32_t    inFlight;                /* IO, Flush and Format requests inside D11E4's plug-in */
    const char *why;                     /* why this disk will not be rested, or 0 */
    int32_t     whyStatus;               /* the status that goes with it */
    BSStore    *store;
    PMRegRef    entry;
    uint32_t    connection, lun, port, object;
    uint8_t     inquiry[36];
    uint8_t     sector[RD_SECTOR];       /* for rd_identify; resident like the rest of the record */
    StartDiskInfo info;
    BSStoreMPIInfo mpi;                  /* D11E4's GetInfo; too big for the stack at set-up */
} RDDisk;

static RDDisk        *gDisks[RD_DISKS];
static const BSStore *gStores[RD_DISKS];      /* a search reads only this: a record may be going away */
static uint32_t       gUsed[RD_DISKS];

/* ---- SCSI ----------------------------------------------------------------------------------------- */
/* One command; 0 or the error. byte4 is the CDB's fifth byte: the allocation length or the start bit.
 * The result is on the stack, where D11E4's plug-in puts it too: several requests may be starting a disk. */
static int32_t rd_command(const RDDisk *d, uint32_t op, uint32_t byte4, void *data, uint32_t length)
{
    uint32_t result[68], tag = 0;        /* SCSIExecIOResult; its first word is the command's status */
    int32_t err;
    result[0] = 0;
    err = SCSIExecIOSyncCmd(d->connection, (uint32_t)RD_WORD(data), length, 1u,
                            (6u << 16) | (op << 8) | (d->lun << 5), byte4 << 8, 0, 0, 0,
                            length ? RD_FLAGS_IN : RD_FLAGS_NONE, 1u, result, &tag);
    return err ? err : (int32_t)result[0];
}

/* START, waiting for the disk. After a START that failed, up to 30 s of TEST UNIT READY; then the disk
 * counts as running anyway, so that D11E4's plug-in reports the real error. */
static void rd_start(RDDisk *d)
{
    uint32_t tries;
    if (rd_command(d, RD_START_STOP, 1, 0, 0) == 0)
        return;
    for (tries = 0; tries < 60; tries++) {
        if (rd_command(d, RD_TEST_UNIT_READY, 0, 0, 0) == 0)
            return;
        (void)DelayFor(500);
    }
}

/* ---- what is on the disk (start_disk_info.h) ------------------------------------------------------ */
/* One block, tried RD_READ_TRIES times: a unit attention or a disk not yet ready fails a single command. */
static int rd_read(RDDisk *d, uint32_t block)
{
    uint32_t tries;
    for (tries = 0; tries < RD_READ_TRIES; tries++) {
        uint32_t result[68], tag = 0;
        int32_t err;
        if (tries)
            (void)DelayFor(RD_READ_PAUSE_MS);
        result[0] = 0;
        err = SCSIExecIOSyncCmd(d->connection, (uint32_t)RD_WORD(d->sector), RD_SECTOR, 1u,
                                (10u << 16) | ((uint32_t)RD_READ10 << 8) | (d->lun << 5), block, 0x100u, 0, 0,
                                RD_FLAGS_IN, 1u, result, &tag);
        if (!err && !result[0])
            return 1;
    }
    return 0;
}

static uint32_t rd_be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

/* The 32-byte partition type equals this one. */
static int rd_type_is(const uint8_t *type, const char *name)
{
    uint32_t i;
    for (i = 0; i < 31 && name[i]; i++)
        if (type[i] != (uint8_t)name[i])
            return 0;
    return type[i] == 0;
}

/* Reads the partition map and the volume's directory block. A disk that was read is published, also when
 * it has no system or no volume; one with another block size, or with a block that cannot be read, is not.
 * The first such block ends it. */
static void rd_identify(RDDisk *d)
{
    const uint8_t *s = d->sector;
    uint32_t count = 0, i, any = 0, boot = 0, prep = 0, instance[3];
    int volume = 0;

    if (RDCallApple(RDAppleOps.GetInfo, RD_WORD(d->store), RD_WORD(&d->mpi), 0, 0, 0, 0) != 0 ||
        d->mpi.readBlockSize.hi != 0 || d->mpi.readBlockSize.lo != RD_SECTOR || !rd_read(d, 1))
        return;
    if (s[0] != 'P' || s[1] != 'M') {    /* no map: a volume over the whole disk, or neither */
        if (!rd_read(d, 2))
            return;
        volume = s[0] == 'B' && s[1] == 'D';
    } else {
        count = rd_be32(s + 4);
        for (i = 1; i <= count && i <= RD_MAP_ENTRIES; i++) {
            if (!rd_read(d, i))
                return;
            if (s[0] != 'P' || s[1] != 'M')
                break;
            if (rd_type_is(s + 48, "Apple_MacOSPrep") && (s[0x5B] & 0x08u))
                prep = 1;
            if (rd_type_is(s + 48, "Apple_HFS")) {
                if (!any)
                    any = rd_be32(s + 8);
                if (!boot && (rd_be32(s + 0x58) & 0x37u) == 0x37u)
                    boot = rd_be32(s + 8);
            }
        }
        if (count > RD_MAP_ENTRIES && !(prep && boot))
            return;                      /* the rest of the map may hold what is missing */
        if (any) {
            if (!rd_read(d, (boot ? boot : any) + 2))
                return;
            volume = s[0] == 'B' && s[1] == 'D';
        }
    }
    d->info.version = kStartDiskVersion;
    if (volume) {
        d->info.startable = prep && boot && rd_be32(s + 0x70) != 0;
        if (s[36] != 0 && s[36] <= kStartDiskNameMax)
            for (i = 0; i <= s[36]; i++)
                d->info.name[i] = s[36 + i];
    }
    (void)RegCreateProperty(0, &d->entry, START_DISK_PROPERTY, &d->info, sizeof d->info, 0, instance);
}

/* ---- states --------------------------------------------------------------------------------------- */
static void rd_wake(RDDisk *d)
{
    for (;;) {
        uint32_t word = RD_LOAD(&d->word);
        uint32_t state = word & RD_STATE;
        if (state == RD_ON)
            return;
        if (state == RD_STOPPING) {
            (void)DelayFor(10);
        } else if (state == RD_STARTING || RD_CAS(&d->word, word, word + 1u)) {
            word |= RD_STARTING;
            rd_start(d);
            (void)RD_CAS(&d->word, word, word & ~(uint32_t)RD_STATE);
            return;
        }
    }
}

/* Count a request in; it returns only with the disk running. */
static void rd_enter(RDDisk *d)
{
    for (;;) {
        RD_ADD(&d->inFlight, 1u);
        if ((RD_LOAD(&d->word) & RD_STATE) == RD_ON)
            return;
        RD_ADD(&d->inFlight, 0xFFFFFFFFu);
        rd_wake(d);
    }
}

static void rd_leave(RDDisk *d)
{
    RD_ADD(&d->inFlight, 0xFFFFFFFFu);
}

/* Stop the disk: 0 if it rests. A request in flight refuses this time; a command that fails refuses
 * from then on. Only the power task calls this. */
static int32_t rd_rest(RDDisk *d)
{
    BSErrorList *errors = 0;
    uint32_t word = RD_LOAD(&d->word), rest;
    int32_t err;

    if ((word & RD_STATE) != RD_ON)
        return 0;
    if (d->why)
        return kPMStateErr;
    rest = (word & ~(uint32_t)RD_STATE) + RD_NEXT;
    RD_STORE(&d->word, rest | RD_STOPPING);
    if (RD_LOAD(&d->inFlight) != 0) {
        RD_STORE(&d->word, rest | RD_ON);
        return kPMStateErr;
    }
    /* The cache first: D11E4's Flush is SYNCHRONIZE CACHE, and knows which disks lack it. */
    err = (int32_t)RDCallApple(RDAppleOps.Flush, RD_WORD(d->store), 0, RD_WORD(&errors), 0, 0, 0);
    if (err != kBSIOStatusDone) {
        d->why = "cache not written";
    } else {
        err = rd_command(d, RD_START_STOP, 0, 0, 0);
        if (err == 0) {
            RD_STORE(&d->word, rest | RD_RESTING);
            return 0;
        }
        d->why = "STOP failed";
        rd_start(d);                     /* in case it stopped after all */
    }
    d->whyStatus = err;
    RD_STORE(&d->word, rest | RD_ON);
    return kPMStateErr;
}

/* ---- the power task ------------------------------------------------------------------------------- */
/* Message code 0 is our own: start the disk and end. The server's codes begin at 1. */
static void rd_task(void *parameter)
{
    /* PMDeviceDescription: version, count, then id, relative consumption and flags of each state */
    static const uint32_t states[8] = { 0, 2,
                                        RD_FOURCC('o', 'n', '-', '-'), 100, kPMDeviceHighestFlag,
                                        RD_FOURCC('s', 't', 'a', 'n'), 10, 0 };
    RDDisk *d = (RDDisk *)parameter;
    PMRegRef entry = d->entry;
    uint32_t port = d->port;
    RDControlBlock mcb;
    void *registration = 0;
    int32_t err;

    err = PMManageDeviceState(&entry, d->object, (PMDeviceDescription *)(uintptr_t)states, sizeof states,
                              RD_FOURCC('o', 'n', '-', '-'), d, &registration);
    if (err != 0) {                      /* then no message will come and the disk stays on */
        d->why = "not registered";
        d->whyStatus = err;
    }
    while (ReceiveMessageSync(port, kPMAMPMessageType, &mcb, 0, 0, 0, RD_FOREVER) == 0) {
        const PMFamilyMessage *m = (const PMFamilyMessage *)mcb.contents;
        uint32_t code = m->messageCode, target = m->data;
        int32_t status = kPMParamErr;
        if (code == 0 || (code == kPMChangeDeviceStateMessage && target == RD_FOURCC('o', 'n', '-', '-'))) {
            rd_wake(d);
            status = kPMNoErr;
        } else if (code == kPMChangeDeviceStateMessage && target == RD_FOURCC('s', 't', 'a', 'n')) {
            status = rd_rest(d);
        }
        (void)ReplyToMessage(mcb.message, status, 0, 0);
        if (code == 0)
            break;                       /* the record now belongs to the sender of this message */
    }
    /* The port first: a server waiting in a send to us gets an error and can then serve us. */
    (void)DeletePort(port);
    if (registration)
        (void)PMStopManaging(registration);
}

/* CreateTask takes a transition vector: the loader relocates this pointer to the task's. External and
 * writable, so the compiler reads it from memory instead of putting the code address in its place. */
void (*RDTaskEntry)(void *parameter) = rd_task;

/* ---- disks ---------------------------------------------------------------------------------------- */
static RDDisk *rd_find(const BSStore *store)
{
    uint32_t i;
    for (i = 0; i < RD_DISKS; i++)
        if (gStores[i] == store)
            return gDisks[i];
    return 0;
}

/* A disk that D11E4's Init has just taken: if it is a fixed one with a medium, give it a power task. */
static void rd_watch(BSStore *store)
{
    /* D11E4's private data: the SCSI connection at +0x10, medium present at +0x46, the LUN at +0x4d */
    const uint8_t *priv = (const uint8_t *)BSGetMappingPIPrivateData(store);
    BSStoreMPIComponent component;
    PMRegRef entry;
    RDDisk *d;
    uint32_t i, task;

    if (!priv || rd_find(store) || BSStoreGetComponent(store, 0, &component) != 0 ||
        component.componentType != kBSComponentPhysical)
        return;
    for (i = 0; i < 4; i++)
        entry.word[i] = ((const uint32_t *)(const void *)&component.sourceNode)[i];
    /* what an earlier attach of this node found is not true of what is there now */
    (void)RegDeleteProperty(0, &entry, START_DISK_PROPERTY, 0);
    if (!priv[0x46])
        return;
    d = (RDDisk *)PoolAllocateResident(sizeof *d, 1);
    if (!d)
        return;
    d->store = store;
    d->connection = *(const uint32_t *)(const void *)(priv + 0x10);
    d->lun = priv[0x4d] & 7u;
    d->entry = entry;
    /* a direct-access device (type 0) without removable medium */
    if (rd_command(d, RD_INQUIRY, sizeof d->inquiry, d->inquiry, sizeof d->inquiry) != 0 ||
        d->inquiry[0] != 0 || (d->inquiry[1] & 0x80u) || CreatePort(0, &d->port) != 0) {
        (void)PoolDeallocate(d);
        return;
    }
    rd_identify(d);
    for (i = 0; i < RD_DISKS; i++)
        if (RD_CAS(&gUsed[i], 0u, 1u))
            break;
    if (i < RD_DISKS && CreateObject(d->port, d, 0, &d->object) == 0) {
        gDisks[i] = d;
        gStores[i] = store;
        /* orphan, resident stack, driver priority */
        if (CreateTask(RD_FOURCC('r', 'e', 's', 't'), CurrentKernelProcessID(),
                       (const void *)(uintptr_t)RDTaskEntry, d, 0, 0x2000u, 0, 0x0040600Au, &task) == 0)
            return;
        gStores[i] = 0;
        gDisks[i] = 0;
    }
    if (i < RD_DISKS)
        RD_STORE(&gUsed[i], 0u);
    (void)DeletePort(d->port);
    (void)PoolDeallocate(d);
}

/* The store goes: start the disk, end its task and registration, forget it. No IO is running here. */
static void rd_release(const BSStore *store)
{
    static const PMFamilyMessage end = { 0, 0, 0, 0 };
    uint32_t i;
    for (i = 0; i < RD_DISKS; i++) {
        if (gStores[i] == store) {
            RDDisk *d = gDisks[i];
            (void)SendMessageSync(d->object, kPMAMPMessageType, &end, sizeof end, 0, 0, 0, RD_FOREVER);
            gStores[i] = 0;
            gDisks[i] = 0;
            RD_STORE(&gUsed[i], 0u);
            (void)PoolDeallocate(d);
        }
    }
}

/* ---- mapping plug-in operations ------------------------------------------------------------------ */
BSOSStatus RDExamine(BSStore *store, uint32_t *confidence)
{
    return (BSOSStatus)RDCallApple(RDAppleOps.DeviceExamine, RD_WORD(store), RD_WORD(confidence), 0, 0, 0, 0);
}

BSOSStatus RDInit(BSStore *store)
{
    BSOSStatus err = (BSOSStatus)RDCallApple(RDAppleOps.Init, RD_WORD(store), 0, 0, 0, 0, 0);
    if (err == 0)
        rd_watch(store);
    return err;
}

BSOSStatus RDCleanup(BSStore *store)
{
    rd_release(store);
    return (BSOSStatus)RDCallApple(RDAppleOps.Cleanup, RD_WORD(store), 0, 0, 0, 0, 0);
}

BSIOStatus RDIO(BSStore *store, void *blocks, void *memory, void *request, uint32_t options,
                BSErrorList **errors)
{
    RDDisk *d = rd_find(store);
    BSIOStatus status;
    if (d)
        rd_enter(d);
    status = RDCallApple(RDAppleOps.IO, RD_WORD(store), RD_WORD(blocks), RD_WORD(memory), RD_WORD(request),
                         options, RD_WORD(errors));
    if (d && status != kBSIOStatusPending)
        rd_leave(d);
    return status;
}

BSIOStatus RDFlush(BSStore *store, void *request, BSErrorList **errors)
{
    RDDisk *d = rd_find(store);
    BSIOStatus status;
    if (d) {
        uint32_t state;
        /* BSStoreFlush has just added one to this store's usage count: take it back, in every state. The
         * server's additions have no lock, so an update can be lost, or a poll can fall between the two: then
         * one poll sees use that was none or misses use that there was. That moves a rest or a wake message
         * by a poll or so; no data is at risk, since what is in flight and what wakes a disk do not depend
         * on the count. */
        RD_ADD(&store->ioRequestCount, 0xFFFFFFFFu);
        /* A stop under way is waited for: to start again right after it would undo every rest. */
        for (;;) {
            state = RD_LOAD(&d->word) & RD_STATE;
            if (state != RD_STOPPING)
                break;
            (void)DelayFor(10);
        }
        /* Resting: done, as D11E4's Flush answers, with nothing sent. A rest writes the cache (its own Flush)
         * only after it has found no request in flight, and only then stops; from RESTING the disk goes to ON
         * only through STARTING. So while the word says RESTING no request has reached D11E4's plug-in since
         * that cache write. A write that its caller has been told is accepted or done has been through
         * rd_enter, which returns only with the disk ON, and stays in flight until it is finished: it had
         * finished before the rest went on, and is covered. A writer that is only now waking the disk has
         * been told nothing yet, so this Flush need not cover it. */
        if (state == RD_RESTING)
            return kBSIOStatusDone;
        rd_enter(d);
    }
    status = RDCallApple(RDAppleOps.Flush, RD_WORD(store), RD_WORD(request), RD_WORD(errors), 0, 0, 0);
    if (d && status != kBSIOStatusPending)
        rd_leave(d);
    return status;
}

BSOSStatus RDAddComponent(BSStore *store, BSStoreMPIComponent *component, BSStore *newInfo)
{
    return (BSOSStatus)RDCallApple(RDAppleOps.AddComponent, RD_WORD(store), RD_WORD(component),
                                   RD_WORD(newInfo), 0, 0, 0);
}

BSOSStatus RDGotoState(BSStore *store, BSAccessibilityState state)
{
    if (state == kBSStateOffline)
        rd_release(store);
    return (BSOSStatus)RDCallApple(RDAppleOps.GotoState, RD_WORD(store), state, 0, 0, 0, 0);
}

BSOSStatus RDFormat(BSStore *store, uint32_t formatType)
{
    RDDisk *d = rd_find(store);
    BSOSStatus status;
    if (d)
        rd_enter(d);
    status = (BSOSStatus)RDCallApple(RDAppleOps.Format, RD_WORD(store), formatType, 0, 0, 0, 0);
    if (d)
        rd_leave(d);
    return status;
}

BSOSStatus RDGetInfo(BSStore *store, BSStoreMPIInfo *info)
{
    return (BSOSStatus)RDCallApple(RDAppleOps.GetInfo, RD_WORD(store), RD_WORD(info), 0, 0, 0, 0);
}

/* Each further step of a request that IO or Flush left pending; the last one does not return pending. */
BSIOStatus RDIOCompletion(BSStore *store, void *privateData, BSErrorList *errors, BSOSStatus status,
                          BSErrorList **newErrors)
{
    RDDisk *d = rd_find(store);
    BSIOStatus result = RDCallApple(RDAppleOps.ioCompletion, RD_WORD(store), RD_WORD(privateData),
                                    RD_WORD(errors), (uint32_t)status, RD_WORD(newErrors), 0);
    if (d && result != kBSIOStatusPending)
        rd_leave(d);
    return result;
}

/* ---- exported data -------------------------------------------------------------------------------- */
/* Writable, so that the function pointers stay relocations that elf2pef turns into TVectors. */
BSStoreMappingOps BlockStorageMappingPIOps = {
    { 0x02011996u, 0u, 0u, 0u },
    (const void *)RDExamine,
    (const void *)RDInit,
    (const void *)RDCleanup,
    (const void *)RDIO,
    (const void *)RDFlush,
    (const void *)RDAddComponent,
    (const void *)RDGotoState,
    (const void *)RDFormat,
    (const void *)RDGetInfo,
    (const void *)RDIOCompletion
};

/* The description D11E4's plug-in gives, so that DriverFamilyMatching offers this one for the same
 * devices: 'pdes', version 1, "Target", 1.0, runtime flags 0x24, "Target", one service, 'blok'. */
const uint32_t TheDriverDescription[32] = {
    RD_FOURCC('p', 'd', 'e', 's'), 1,
    RD_FOURCC(6, 'T', 'a', 'r'), RD_FOURCC('g', 'e', 't', 0), 0, 0, 0, 0, 0, 0,
    0x01000000u, 0x24u,
    RD_FOURCC(6, 'T', 'a', 'r'), RD_FOURCC('g', 'e', 't', 0), 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0,
    1, RD_FOURCC('b', 'l', 'o', 'k'), 0, 0
};
