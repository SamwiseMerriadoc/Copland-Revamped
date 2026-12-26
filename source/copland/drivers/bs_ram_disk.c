/*
 * bs_ram_disk.c: the Block Storage mapping plug-in of the RAM disk (Mac OS Folder:Hardware Support:BSRAMDisk).
 * Project-authored C99; no Apple code.
 *
 * The device node is made by the library "RAMDisk" (ramdisk_library.c) under "Devices:device-tree": entry
 * "BSRAMDisk" with "RAMDisk,mb" (size) and "RAMDisk,stamp" (volume creation date), through the server
 * "RAMDiskServer" (ramdisk_server.c), then
 * DevNNotifyEvents(added). DriverFamilyMatching matches the node's name with this plug-in's description; the
 * Block Storage expert calls DeviceExamine, then Init, which wires all the memory (nothing is allocated later,
 * so a write can never fail for lack of memory), writes an empty HFS volume into it and says "ready" in the
 * node's "RAMDisk,state". The Store is a file system, not partitionable: File Manager mounts it as a floppy.
 * The contents live only in memory.
 */
#include <stddef.h>
#include <stdint.h>

#include "block_storage_server_d11e4.h"
#include "ramdisk.h"
#include "ramdisk_format.h"

typedef int32_t OSStatus;

enum { kBSRead = 0, kBSWrite = 1 };
enum { kBSMPIDeviceNotSupported = 0, kBSMPIDeviceModelRecognized = 3 };
enum { kBSPlugInInterfaceVersion = 0x02011996u };
enum { kBSIOCompleted = 1, kBSIOFailed = 3, kBSIONotStarted = 4 };

#define RD_CHUNK 65536u
#define RD_CHUNK_SECTORS (RD_CHUNK / 512u)
#define RD_MAX_CHUNKS (RD_MAX_MB * 16u)
#define RD_PARAM_ERR (-50)

typedef struct Lock {
    uint32_t theInfo[2];
} Lock;

typedef struct {
    Lock lock;
    uint32_t sectors;
    uint32_t nChunks;
    uint8_t *chunks[RD_MAX_CHUNKS];
} RDPrivate;

/* BlockStorage */
extern BSOSStatus BSBlockListDescriptorGetExtent(void *descriptor, uint32_t requestedLen, BSUInt64 *startingByte,
                                                 uint32_t *extentLen);
/* IOMemoryLists */
extern OSStatus MemListDescriptorDataCopyToMemory(void *srcDescriptor, void *destBuffer, uint32_t bytes);
extern OSStatus MemListDescriptorDataCopyFromMemory(const void *srcBuffer, void *destDescriptor, uint32_t bytes);
/* NameRegistryLib */
extern OSStatus RegistryPropertyGet(const BSRegEntryID *entryID, const char *name, void *value, uint32_t *size);
extern OSStatus RegistryPropertyCreate(const BSRegEntryID *entryID, const char *name, const void *value,
                                       uint32_t size);
/* Pools / Synchronization. Not DriverSupport's PoolAllocateResident of the same name: that one does not look at
 * the allocator's answer and, asked to clear, writes through the pointer of a failed request. */
extern void *PoolAllocateResident(uint32_t byteSize, uint8_t clear);
extern OSStatus PoolDeallocate(void *address);
extern OSStatus CreateLock(Lock *theLock, uint32_t options);
extern OSStatus DeleteLock(Lock *theLock);
extern OSStatus BeginLockedSection(Lock *theLock);
extern OSStatus EndLockedSection(Lock *theLock);

static OSStatus rd_node(BSStore *store, BSRegEntryID *node)
{
    BSStoreMPIComponent component;
    OSStatus err;
    uint32_t i;

    if (BSStoreGetNumComponents(store) != 1u)
        return kBSErrBadComponent;
    err = BSStoreGetComponent(store, 0u, &component);
    if (err != 0)
        return err;
    if (component.componentType != kBSComponentPhysical)
        return kBSErrBadComponent;
    for (i = 0; i < 4u; i++)
        node->contents[i] = component.sourceNode.contents[i];
    return 0;
}

static OSStatus rd_u32(const BSRegEntryID *node, const char *property, uint32_t *value)
{
    uint32_t size = sizeof *value;
    OSStatus err = RegistryPropertyGet(node, property, value, &size);

    if (err == 0 && size != sizeof *value)
        err = RD_PARAM_ERR;
    return err;
}

/* The size the node asks for, 1..64 MB; 0 if there is none. */
static uint32_t rd_node_mb(BSStore *store, BSRegEntryID *node, uint32_t *stamp)
{
    uint32_t mb = 0;

    if (rd_node(store, node) != 0 || rd_u32(node, RD_PROP_MB, &mb) != 0 || rd_u32(node, RD_PROP_STAMP, stamp) != 0)
        return 0;
    return mb >= 1u && mb <= RD_MAX_MB ? mb : 0u;
}

static void rd_free(RDPrivate *p)
{
    uint32_t i;

    for (i = 0; i < p->nChunks; i++) {
        if (p->chunks[i] != NULL)
            PoolDeallocate(p->chunks[i]);
    }
    PoolDeallocate(p);
}

static uint8_t *rd_sector(const RDPrivate *p, uint32_t sector)
{
    return p->chunks[sector / RD_CHUNK_SECTORS] + (sector % RD_CHUNK_SECTORS) * 512u;
}

static int rd_put(void *ctx, uint32_t sector, const uint8_t *data)
{
    RDPrivate *p = (RDPrivate *)ctx;
    uint8_t *d;
    uint32_t i;

    if (sector >= p->sectors)
        return -1;
    d = rd_sector(p, sector);
    for (i = 0; i < 512u; i++)
        d[i] = data[i];
    return 0;
}

/* ---- mapping plug-in operations ------------------------------------------------------------------ */
OSStatus RDExamine(BSStore *store, uint32_t *confidence)
{
    BSRegEntryID node;
    uint32_t stamp = 0;

    *confidence = rd_node_mb(store, &node, &stamp) != 0 ? kBSMPIDeviceModelRecognized : kBSMPIDeviceNotSupported;
    return 0;
}

static void rd_report(const BSRegEntryID *node, int32_t state)
{
    (void)RegistryPropertyCreate(node, RD_PROP_STATE, &state, sizeof state);
}

OSStatus RDInit(BSStore *store)
{
    static const char volume[] = RD_VOLUME_NAME;
    BSRegEntryID node;
    RDPrivate *p;
    uint8_t *work;
    uint32_t stamp = 0, mb, i;
    OSStatus err;

    mb = rd_node_mb(store, &node, &stamp);
    if (mb == 0)
        return RD_PARAM_ERR;
    p = (RDPrivate *)PoolAllocateResident(sizeof *p, 1u);
    if (p == NULL) {
        rd_report(&node, kBSErrNoMemory);
        return kBSErrNoMemory;
    }
    p->sectors = mb * 2048u;
    p->nChunks = mb * 16u;
    work = (uint8_t *)PoolAllocateResident(512u, 1u);
    err = work != NULL ? 0 : kBSErrNoMemory;
    for (i = 0; err == 0 && i < p->nChunks; i++) {
        p->chunks[i] = (uint8_t *)PoolAllocateResident(RD_CHUNK, 1u);
        if (p->chunks[i] == NULL)
            err = kBSErrNoMemory;
    }
    if (err == 0 && rdf_format(rd_put, p, p->sectors, (const uint8_t *)volume, RD_VOLUME_NAME_LEN, stamp, work) != 0)
        err = RD_PARAM_ERR;
    if (work != NULL)
        PoolDeallocate(work);
    if (err == 0)
        err = CreateLock(&p->lock, 0u);
    if (err != 0) {
        rd_free(p);
        rd_report(&node, err);
        return err;
    }
    BSSetMappingPIPrivateData(store, p);
    rd_report(&node, RD_STATE_READY);
    return 0;
}

OSStatus RDCleanup(BSStore *store)
{
    RDPrivate *p = (RDPrivate *)BSGetMappingPIPrivateData(store);

    if (p != NULL) {
        BSSetMappingPIPrivateData(store, NULL);
        DeleteLock(&p->lock);
        rd_free(p);
    }
    return 0;
}

BSIOStatus RDIO(BSStore *store, void *blocks, void *memory, void *parentRequest, uint32_t options,
                BSErrorList **errors)
{
    RDPrivate *p = (RDPrivate *)BSGetMappingPIPrivateData(store);
    BSUInt64 start;
    uint32_t len = 0u;
    OSStatus err = 0;

    (void)parentRequest;
    if (errors != NULL)
        *errors = NULL;
    if (p == NULL || (options != kBSRead && options != kBSWrite))
        return kBSIONotStarted;
    BeginLockedSection(&p->lock);
    while (err == 0 && BSBlockListDescriptorGetExtent(blocks, 0u, &start, &len) == 0) {
        uint32_t sector, count;

        if (start.hi != 0u || (start.lo % 512u) != 0u || (len % 512u) != 0u) {
            err = RD_PARAM_ERR;
            break;
        }
        sector = start.lo / 512u;
        count = len / 512u;
        if (sector >= p->sectors || count > p->sectors - sector) {
            err = RD_PARAM_ERR;
            break;
        }
        while (count != 0u && err == 0) {
            uint32_t n = RD_CHUNK_SECTORS - sector % RD_CHUNK_SECTORS;
            uint8_t *at = rd_sector(p, sector);
            if (n > count)
                n = count;
            if (options == kBSRead)
                err = MemListDescriptorDataCopyFromMemory(at, memory, n * 512u);
            else
                err = MemListDescriptorDataCopyToMemory(memory, at, n * 512u);
            sector += n;
            count -= n;
        }
    }
    EndLockedSection(&p->lock);
    return err == 0 ? kBSIOCompleted : kBSIOFailed;
}

BSIOStatus RDFlush(BSStore *store, void *parentRequest, BSErrorList **errors)
{
    (void)store;
    (void)parentRequest;
    if (errors != NULL)
        *errors = NULL;
    return kBSIOCompleted;
}

OSStatus RDAddComponent(BSStore *store, BSStoreMPIComponent *component, BSStore *storeNewInfo)
{
    (void)store;
    (void)component;
    (void)storeNewInfo;
    return 0;
}

OSStatus RDGotoState(BSStore *store, BSAccessibilityState state)
{
    (void)store;
    (void)state;
    return 0; /* "Put Away" keeps the memory; RDDelete removes it */
}

OSStatus RDFormat(BSStore *store, uint32_t formatType)
{
    (void)store;
    (void)formatType;
    return kBSErrUnimplemented;
}

OSStatus RDGetStoreInfo(BSStore *store, BSStoreMPIInfo *info)
{
    static const char name[] = RD_VOLUME_NAME;
    RDPrivate *p = (RDPrivate *)BSGetMappingPIPrivateData(store);
    uint8_t *raw = (uint8_t *)info;
    uint32_t i;

    for (i = 0; i < sizeof *info; i++)
        raw[i] = 0u;
    info->curState = kBSStateOnline;
    if (p != NULL)
        info->storeSize.lo = p->sectors * 512u; /* at most 64 MB */
    info->readBlockSize.lo = 512u;
    info->writeBlockSize.lo = 512u;
    info->isWriteable = 1u;
    info->isEjectable = 1u;
    info->isFilesystem = 1u;
    for (i = 0; i < sizeof name; i++)
        info->name[i] = name[i];
    return 0;
}

OSStatus RDIOCompletion(BSStore *store, void *privateData, BSErrorList *returned, OSStatus status,
                        BSErrorList **newErrors)
{
    (void)store;
    (void)privateData;
    (void)returned;
    if (newErrors != NULL)
        *newErrors = NULL;
    return status; /* IO completes at once */
}

/* Writable data, so the function pointers stay relocations that elf2pef turns into TVectors. */
BSStoreMappingOps BlockStorageMappingPIOps = {
    { kBSPlugInInterfaceVersion, 0u, 0u, 0u },
    (const void *)RDExamine,
    (const void *)RDInit,
    (const void *)RDCleanup,
    (const void *)RDIO,
    (const void *)RDFlush,
    (const void *)RDAddComponent,
    (const void *)RDGotoState,
    (const void *)RDFormat,
    (const void *)RDGetStoreInfo,
    (const void *)RDIOCompletion
};

typedef struct {
    uint32_t signature;
    uint32_t version;
    uint8_t nameInfoStr[32];
    uint32_t numVersion;
    uint32_t runtimeFlags;
    uint8_t driverName[32];
    uint32_t reserved[8];
    uint32_t nServices;
    uint32_t serviceCategory;
    uint32_t serviceType;
    uint32_t serviceVersion;
} RDDescription;
BSD_STATIC_ASSERT(sizeof(RDDescription) == 0x80, rd_desc);

const RDDescription TheDriverDescription = {
    0x70646573u, /* 'pdes' */
    1u, "\x09" RD_NODE_NAME, 0x01000000u, 0x24u, "\x09" RD_NODE_NAME,
    { 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u }, 1u, 0x626C6F6Bu /* 'blok' */, 0u, 0u
};
