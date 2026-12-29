/*
 * bs_pcvol.c: the Block Storage mapping plug-in that shows a FAT or ISO 9660 partition as a read-only HFS
 * volume (Mac OS Folder:Hardware Support:BSPCVolStore). Project-authored C99; no Apple code. The volume is made
 * by the reader in source/copland/pcdisk (include/copland/pc_volume.h).
 *
 * READ ONLY. IO refuses everything but a read before anything else is done, Format refuses, Flush has nothing
 * to write, and no call that writes a Store is imported.
 *
 * WHO RUNS WHAT. The server calls Examine and Init on a Store's setup task and IO on the caller's own task,
 * which may be the pager: none of them may wait for the disk. So Init only allocates and starts a task of the
 * plug-in's own; IO puts the request in a fixed queue and returns "pending"; the task mounts the volume at the
 * first request, serves the requests one at a time with pcv_read, and completes each one. A request made while
 * the volume is being mounted waits in the queue and is served or failed after the outcome; no lock is held
 * over the mount, and Cleanup ends it at its next read of the parent. The parent Store is
 * read through the connection that the server opened for its partitioning plug-in (BSStoreGetPPIConnection):
 * a connection of our own would be counted by the server, which then refuses to put the disk away.
 *
 * SIZE. The volume's size is not known until the disk has been read, so the Store says it is larger than any
 * volume made from this partition can be: four times the partition and 16 MB. The HFS volume begins at the
 * start and ends where its master block says; a copy of that block is also given at the second to last sector
 * of the Store, where the alternate one belongs, and the rest reads as zeros. A volume that would be larger
 * than the Store is not mounted.
 */
#include <stddef.h>
#include <stdint.h>

#include "bs_pcvol.h"
#include "pc_volume.h"

typedef int32_t OSStatus;

/* BlockStorage */
extern BSOSStatus BSStoreConnRead(uint32_t connection, uint32_t offsetHi, uint32_t offsetLo, uint32_t bytes,
                                  void *buffer);
extern BSOSStatus BSBlockListDescriptorGetExtent(void *descriptor, uint32_t requestedLen, BSUInt64 *startingByte,
                                                 uint32_t *extentLen);
/* BlockStorageServer: what the Store says of itself, asked by another plug-in of the same server */
extern BSOSStatus BSStoreGetMPIInfo(BSStore *store, BSStoreMPIInfo *info);
/* IOMemoryLists */
extern OSStatus MemListDescriptorDataCopyFromMemory(const void *srcBuffer, void *destDescriptor, uint32_t bytes);
/* Kernel */
extern OSStatus CreateKernelQueue(uint32_t options, uint32_t *queue);
extern OSStatus DeleteKernelQueue(uint32_t queue);
extern OSStatus WaitOnKernelQueue(uint32_t queue, void **p1, void **p2, void **p3, int32_t duration);
extern OSStatus NotifyKernelQueue(uint32_t queue, void *p1, void *p2, void *p3);
extern OSStatus CreateTask(uint32_t name, uint32_t process, const void *entryPoint, void *parameter,
                           void *stackBase, uint32_t stackSize, void *notification, uint32_t options,
                           uint32_t *task);
extern uint32_t CurrentKernelProcessID(void);
/* Pools / Synchronization */
extern void *PoolAllocateResident(uint32_t byteSize, uint8_t clear);
extern OSStatus PoolDeallocate(void *address);
typedef struct Lock {
    uint32_t theInfo[2];
} Lock;
extern OSStatus CreateLock(Lock *theLock, uint32_t options);
extern OSStatus DeleteLock(Lock *theLock);
extern OSStatus BeginLockedSection(Lock *theLock);
extern OSStatus EndLockedSection(Lock *theLock);

enum {
    PV_SLOTS = 64,            /* requests that may wait at once; one more is answered "busy" */
    PV_CHUNK_SECTORS = 32,    /* sectors built and copied in one step */
    PV_STACK = 0x8000,
    PV_FOREVER = 0x7FFFFFFF,
    PV_STOP_WAIT = 60000,     /* ms that Cleanup waits for the task */
    PV_SPARE_SECTORS = 32768,
    PV_MOST_SECTORS = 0x7FFFFFFF
};

/* PV_MOUNTING is a state of its own: only PV_FAILED, the outcome of a mount, has PVIO refuse. */
enum { PV_UNMOUNTED, PV_MOUNTING, PV_MOUNTED, PV_FAILED };

typedef struct {
    volatile uint32_t busy;
    void *blocks, *memory;
    uint32_t queue; /* where the completion goes */
    void *request;
} PVSlot;

typedef struct {
    Lock lock; /* guards the slots' busy words */
    uint32_t work, done;
    volatile uint32_t closing;
    volatile uint32_t state;
    uint32_t readFailed; /* a read of the parent has failed */
    uint32_t connection, blockSize;
    BSStore *parent;     /* the disk the partition is on */
    BSUInt64 start;      /* bytes from the parent's start */
    uint32_t blocks;     /* blocks of the parent in the partition */
    uint32_t sectors;    /* sectors the Store says it has */
    uint32_t volSectors; /* sectors of the mounted volume */
    pcv_volume *volume;
    uint8_t *chunk; /* PV_CHUNK_SECTORS sectors */
    uint32_t quit;  /* its address is the message that ends the task */
    PVSlot slot[PV_SLOTS];
} PVPrivate;

/* ---- what the reader asks of its surroundings ----------------------------------------------------- */
static int pv_parent_read(void *ctx, uint32_t block, uint32_t count, void *buf)
{
    PVPrivate *p = (PVPrivate *)ctx;
    uint64_t at = (((uint64_t)p->start.hi << 32) | p->start.lo) + (uint64_t)block * p->blockSize;

    if (p->closing != 0 || block >= p->blocks || count > p->blocks - block)
        return 1;
    if (BSStoreConnRead(p->connection, (uint32_t)(at >> 32), (uint32_t)at, count * p->blockSize, buf) != 0) {
        p->readFailed = 1;
        return 1;
    }
    return 0;
}

static void *pv_alloc(void *ctx, uint32_t size)
{
    (void)ctx;
    return PoolAllocateResident(size, 0);
}

static void pv_free(void *ctx, void *ptr)
{
    (void)ctx;
    (void)PoolDeallocate(ptr);
}

/* ---- the task ------------------------------------------------------------------------------------- */
static void pv_mount(PVPrivate *p)
{
    pcv_device dev;
    pcv_allocator al;
    pcv_info info;

    dev.ctx = p;
    dev.read = pv_parent_read;
    dev.block_size = p->blockSize;
    dev.block_count = p->blocks;
    al.ctx = p;
    al.alloc = pv_alloc;
    al.free = pv_free;
    p->state = PV_MOUNTING;
    if (pcv_mount(&dev, &al, NULL, &p->volume) != PCV_OK) {
        p->state = PV_FAILED;
        return;
    }
    pcv_get_info(p->volume, &info);
    /* The reader shows what it could read. Nothing at all after a failed read is a failed mount, not an empty
     * disk; so is a volume larger than the Store. */
    if ((p->readFailed != 0 && info.files == 0 && info.folders == 0) || info.sectors > p->sectors - 2u) {
        pcv_unmount(p->volume);
        p->volume = NULL;
        p->state = PV_FAILED;
        return;
    }
    p->volSectors = info.sectors;
    p->state = PV_MOUNTED;
}

/* Sectors [sector, sector + count) of the Store into the chunk; returns how many were made, 0 on an error. */
static uint32_t pv_make(PVPrivate *p, uint32_t sector, uint32_t count)
{
    uint32_t alternate = p->sectors - 2u, i;

    if (count > PV_CHUNK_SECTORS)
        count = PV_CHUNK_SECTORS;
    if (sector < p->volSectors) {
        if (count > p->volSectors - sector)
            count = p->volSectors - sector;
        return pcv_read(p->volume, sector, count, p->chunk) == PCV_OK ? count : 0u;
    }
    if (sector == alternate) /* a copy of the master block */
        return pcv_read(p->volume, 2u, 1u, p->chunk) == PCV_OK ? 1u : 0u;
    if (sector < alternate && count > alternate - sector)
        count = alternate - sector;
    for (i = 0; i < count * PCV_SECTOR; i++)
        p->chunk[i] = 0;
    return count;
}

static OSStatus pv_serve(PVPrivate *p, const PVSlot *job)
{
    BSUInt64 start;
    uint32_t len = 0;

    while (BSBlockListDescriptorGetExtent(job->blocks, 0u, &start, &len) == 0) {
        uint32_t sector, count;

        if (start.hi >= 512u || (start.lo % PCV_SECTOR) != 0u || (len % PCV_SECTOR) != 0u)
            return kBSPCParamErr;
        sector = (start.hi << 23) | (start.lo >> 9);
        count = len / PCV_SECTOR;
        if (sector >= p->sectors || count > p->sectors - sector)
            return kBSPCParamErr;
        while (count != 0u) {
            uint32_t n;

            if (p->closing != 0)
                return kBSErrIOFailed;
            n = pv_make(p, sector, count);
            if (n == 0u || MemListDescriptorDataCopyFromMemory(p->chunk, job->memory, n * PCV_SECTOR) != 0)
                return kBSErrIOFailed;
            sector += n;
            count -= n;
        }
    }
    return 0;
}

static void pv_free_slot(PVPrivate *p, PVSlot *s)
{
    BeginLockedSection(&p->lock);
    s->busy = 0;
    EndLockedSection(&p->lock);
}

static void pv_task(void *parameter)
{
    PVPrivate *p = (PVPrivate *)parameter;

    for (;;) {
        void *first = NULL, *second = NULL, *third = NULL;
        PVSlot *s, job;
        OSStatus result = kBSErrIOFailed;

        if (WaitOnKernelQueue(p->work, &first, &second, &third, PV_FOREVER) != 0)
            continue;
        if (first == (void *)&p->quit)
            break;
        s = (PVSlot *)first;
        job = *s;
        if (p->closing == 0) {
            if (p->state == PV_UNMOUNTED)
                pv_mount(p);
            if (p->state == PV_MOUNTED)
                result = pv_serve(p, &job);
        }
        pv_free_slot(p, s); /* before the completion, after which the caller may ask again */
        (void)NotifyKernelQueue(job.queue, job.request, NULL, (void *)(uintptr_t)result);
    }
    if (p->volume != NULL) {
        pcv_unmount(p->volume);
        p->volume = NULL;
    }
    (void)NotifyKernelQueue(p->done, NULL, NULL, NULL); /* the last use of p */
}

/* Writable and not static, so that the compiler reads it and the loader makes a transition vector of it. */
void (*bspcvol_task_entry)(void *) = pv_task;

/* ---- mapping plug-in operations ------------------------------------------------------------------- */
static uint32_t pv_component(BSStore *store, BSStoreMPIComponent *c)
{
    if (BSStoreGetNumComponents(store) != 1u || BSStoreGetComponent(store, 0u, c) != 0 ||
        c->componentType != kBSComponentLogical || c->srcStore == NULL)
        return 0;
    return bspcvol_marked(&c->partitionInfo);
}

OSStatus PVExamine(BSStore *store, uint32_t *confidence)
{
    BSStoreMPIComponent c;

    *confidence = pv_component(store, &c) != 0u ? (uint32_t)kBSPCVolRecognized : 0u;
    return 0;
}

static void pv_release(PVPrivate *p)
{
    if (p->work != 0)
        (void)DeleteKernelQueue(p->work);
    if (p->done != 0)
        (void)DeleteKernelQueue(p->done);
    if (p->chunk != NULL)
        (void)PoolDeallocate(p->chunk);
    (void)DeleteLock(&p->lock);
    (void)PoolDeallocate(p);
}

OSStatus PVInit(BSStore *store)
{
    BSStoreMPIComponent c;
    uint32_t blockSize = pv_component(store, &c), task = 0;
    uint64_t len, sectors;
    PVPrivate *p;

    if (blockSize == 0u)
        return kBSErrBadComponent;
    len = ((uint64_t)c.partitionInfo.len.hi << 32) | c.partitionInfo.len.lo;
    sectors = (len >> 9) * 4u + PV_SPARE_SECTORS;
    p = (PVPrivate *)PoolAllocateResident(sizeof *p, 1);
    if (p == NULL)
        return kBSErrNoMemory;
    if (CreateLock(&p->lock, 0u) != 0) {
        (void)PoolDeallocate(p);
        return kBSErrNoMemory;
    }
    p->blockSize = blockSize;
    p->start = c.partitionInfo.start;
    p->blocks = (len >> (blockSize == 512u ? 9 : 11)) > 0xFFFFFFFFu
                    ? 0xFFFFFFFFu
                    : (uint32_t)(len >> (blockSize == 512u ? 9 : 11));
    p->sectors = sectors > PV_MOST_SECTORS ? (uint32_t)PV_MOST_SECTORS : (uint32_t)sectors;
    p->connection = BSStoreGetPPIConnection(c.srcStore);
    p->parent = c.srcStore;
    p->chunk = (uint8_t *)PoolAllocateResident(PV_CHUNK_SECTORS * PCV_SECTOR, 0);
    if (p->chunk == NULL || CreateKernelQueue(0u, &p->work) != 0 || CreateKernelQueue(0u, &p->done) != 0 ||
        CreateTask(0x50437656u /* 'PCvV' */, CurrentKernelProcessID(),
                   (const void *)(uintptr_t)bspcvol_task_entry, p, NULL, PV_STACK, NULL, 0u, &task) != 0) {
        pv_release(p);
        return kBSErrNoMemory;
    }
    BSSetMappingPIPrivateData(store, p);
    return 0;
}

/*
 * The last call. The server makes it once no request of the Store is left, also for a device that has gone.
 * What may still wait is failed by the task, which also gives back the reader's memory. A task that does not
 * answer keeps the memory: the fragment is never unloaded (see usb_msc_d11e4.c).
 */
OSStatus PVCleanup(BSStore *store)
{
    PVPrivate *p = (PVPrivate *)BSGetMappingPIPrivateData(store);
    void *first = NULL, *second = NULL, *third = NULL;

    if (p == NULL)
        return 0;
    BSSetMappingPIPrivateData(store, NULL);
    p->closing = 1;
    if (NotifyKernelQueue(p->work, &p->quit, NULL, NULL) != 0 ||
        WaitOnKernelQueue(p->done, &first, &second, &third, PV_STOP_WAIT) != 0)
        return 0;
    pv_release(p);
    return 0;
}

/* One entry of an error list, or none when there is no memory (the server then makes one itself). */
static BSIOStatus pv_refuse(BSErrorList **errors, OSStatus why)
{
    if (errors != NULL) {
        BSErrorList *e = (BSErrorList *)PoolAllocateResident(sizeof(BSErrorList), 1);
        if (e != NULL) {
            e->status = kBSPCStatusError;
            e->error = why;
        }
        *errors = e;
    }
    return kBSPCStatusError;
}

BSIOStatus PVIO(BSStore *store, void *blocks, void *memory, void *parentRequest, uint32_t options,
                BSErrorList **errors)
{
    PVPrivate *p = (PVPrivate *)BSGetMappingPIPrivateData(store);
    BSKernelNotification notify;
    PVSlot *s = NULL;
    uint32_t i;

    if (errors != NULL)
        *errors = NULL;
    if (options != 0u) /* only a read goes on: this is what keeps the disk as it is */
        return pv_refuse(errors, kBSPCWriteProtected);
    if (p == NULL || p->closing != 0 || p->state == PV_FAILED)
        return pv_refuse(errors, kBSErrIOFailed);
    BeginLockedSection(&p->lock);
    for (i = 0; i < PV_SLOTS; i++) {
        if (p->slot[i].busy == 0) {
            s = &p->slot[i];
            s->busy = 1;
            break;
        }
    }
    EndLockedSection(&p->lock);
    if (s == NULL)
        return pv_refuse(errors, kBSErrStoreBusy);
    if (BSTrackOtherFamilyRequest(store, (BSIORequestBlock *)parentRequest, NULL, &notify) != 0) {
        pv_free_slot(p, s);
        return pv_refuse(errors, kBSErrNoMemory);
    }
    s->blocks = blocks;
    s->memory = memory;
    s->queue = notify.kernelQueue;
    s->request = notify.queueP1;
    if (NotifyKernelQueue(p->work, s, NULL, NULL) != 0) {
        /* tracked, so it has to be completed */
        pv_free_slot(p, s);
        (void)NotifyKernelQueue(notify.kernelQueue, notify.queueP1, NULL, (void *)(uintptr_t)kBSErrIOFailed);
    }
    return kBSIOStatusPending;
}

BSIOStatus PVFlush(BSStore *store, void *parentRequest, BSErrorList **errors)
{
    (void)store;
    (void)parentRequest;
    if (errors != NULL)
        *errors = NULL;
    return kBSPCStatusDone; /* nothing was written */
}

OSStatus PVAddComponent(BSStore *store, BSStoreMPIComponent *component, BSStore *storeNewInfo)
{
    (void)store;
    (void)component;
    (void)storeNewInfo;
    return 0;
}

OSStatus PVGotoState(BSStore *store, BSAccessibilityState state)
{
    (void)store;
    (void)state;
    return 0;
}

OSStatus PVFormat(BSStore *store, uint32_t formatType)
{
    (void)store;
    (void)formatType;
    return kBSPCWriteProtected;
}

OSStatus PVGetInfo(BSStore *store, BSStoreMPIInfo *info)
{
    static const char name[] = "PC volume";
    PVPrivate *p = (PVPrivate *)BSGetMappingPIPrivateData(store);
    uint8_t *raw = (uint8_t *)info;
    BSBoolean ejectable = 1;
    uint32_t i;

    if (p == NULL)
        return kBSErrIOFailed;
    /* Ejectable is what the disk says, so that a partition of a fixed disk is not drawn as a floppy. The
     * parent's answer is read into the caller's buffer, as D11E4's BSSubStore does, and cleared again. */
    if (BSStoreGetMPIInfo(p->parent, info) == 0)
        ejectable = info->isEjectable;
    for (i = 0; i < sizeof *info; i++)
        raw[i] = 0;
    info->curState = kBSStateOnline;
    info->storeSize.hi = p->sectors >> 23;
    info->storeSize.lo = p->sectors << 9;
    info->readBlockSize.lo = PCV_SECTOR;
    info->writeBlockSize.lo = PCV_SECTOR;
    info->isEjectable = ejectable;
    info->isFilesystem = 1; /* isWriteable and isPartitionable stay 0 */
    for (i = 0; i < sizeof name; i++)
        info->name[i] = name[i];
    return 0;
}

OSStatus PVIOCompletion(BSStore *store, void *privateData, BSErrorList *returned, OSStatus status,
                        BSErrorList **newErrors)
{
    (void)store;
    (void)privateData;
    (void)returned;
    if (newErrors != NULL)
        *newErrors = NULL;
    if (status == 0)
        return kBSPCStatusDone;
    return (OSStatus)pv_refuse(newErrors, status);
}

/* Writable data, so the function pointers stay relocations that elf2pef turns into TVectors. */
BSStoreMappingOps BlockStorageMappingPIOps = {
    { kBSPCInterface, 0u, 0u, 0u },
    (const void *)PVExamine,
    (const void *)PVInit,
    (const void *)PVCleanup,
    (const void *)PVIO,
    (const void *)PVFlush,
    (const void *)PVAddComponent,
    (const void *)PVGotoState,
    (const void *)PVFormat,
    (const void *)PVGetInfo,
    (const void *)PVIOCompletion
};

const BSPCDescription TheDriverDescription = BSPC_DESCRIPTION("\x0D" "PCVolumeStore", "\x07" "RawDisk");
