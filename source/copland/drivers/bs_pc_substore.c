/*
 * bs_pc_substore.c: the Block Storage mapping plug-in of a PC disk's partitions
 * (Mac OS Folder:Hardware Support:BSPCSubStore). Project-authored C99; no Apple code.
 *
 * READ ONLY. It takes exactly the partitions that BSPCPar marked (bs_pc.h); the Store says it is not writeable,
 * not a file system and not partitionable; IO forwards reads and refuses everything else before the parent is
 * asked; Format refuses; Flush writes nothing.
 *
 * Reads go on as D11E4's BSSubStore does it (VERIFIED by decompilation, 2026-12-24): the block list is wrapped
 * in one that adds the partition's start, and BSStoreRW goes to the parent with a small record that
 * ioCompletion frees; error blocks are given back relative to the partition.
 */
#include <stddef.h>
#include <stdint.h>

#include "bs_pc.h"

/* BlockStorage */
extern BSOSStatus BSBlockListDescriptorCheckBounds(void *descriptor, uint32_t boundHi, uint32_t boundLo);
extern BSOSStatus BSBlockListAddSimpleDescriptor(void *descriptor, uint32_t lengthHi, uint32_t lengthLo,
                                                 uint32_t biasHi, uint32_t biasLo, void **newDescriptor);
extern BSOSStatus BSBlockListDescriptorDelete(void *descriptor);
/* Pools */
extern void *PoolAllocateResident(uint32_t byteSize, uint8_t clear);
extern BSOSStatus PoolDeallocate(void *address);

enum { kBSPCReadOption = 0 };

typedef struct {
    BSUInt64 len;   /* bytes */
    BSUInt64 start; /* bytes from the parent's start */
    BSStore *parent;
} BSPCPrivate;

typedef struct {
    void *descriptor;
} BSPCRequest;

static int bspc_component(BSStore *store, BSStoreMPIComponent *c)
{
    return BSStoreGetNumComponents(store) == 1u && BSStoreGetComponent(store, 0u, c) == 0 &&
           c->componentType == kBSComponentLogical && c->srcStore != NULL && bspc_marked(&c->partitionInfo);
}

BSOSStatus BSPCSubExamine(BSStore *store, uint32_t *confidence)
{
    BSStoreMPIComponent c;

    *confidence = 0;
    if (bspc_component(store, &c))
        *confidence = kBSPCModelRecognized;
    return 0;
}

BSOSStatus BSPCSubInit(BSStore *store)
{
    BSStoreMPIComponent c;
    BSPCPrivate *p;

    if (!bspc_component(store, &c))
        return kBSErrBadComponent;
    p = (BSPCPrivate *)PoolAllocateResident(sizeof *p, 1);
    if (p == NULL)
        return kBSErrNoMemory;
    p->len = c.partitionInfo.len;
    p->start = c.partitionInfo.start;
    p->parent = c.srcStore;
    BSSetMappingPIPrivateData(store, p);
    return 0;
}

BSOSStatus BSPCSubCleanup(BSStore *store)
{
    BSPCPrivate *p = (BSPCPrivate *)BSGetMappingPIPrivateData(store);

    if (p != NULL) {
        BSSetMappingPIPrivateData(store, NULL);
        PoolDeallocate(p);
    }
    return 0;
}

/* One entry of an error list, or none when there is no memory (the server then makes one itself). */
static BSIOStatus bspc_refuse(BSErrorList **errors, BSOSStatus why)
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

BSIOStatus BSPCSubIO(BSStore *store, void *blocks, void *memory, void *parentRequest, uint32_t options,
                     BSErrorList **errors)
{
    BSPCPrivate *p = (BSPCPrivate *)BSGetMappingPIPrivateData(store);
    BSPCRequest *r;
    BSErrorList *ignored = NULL;
    void *wrapped = NULL;
    BSIOStatus result;

    if (errors != NULL)
        *errors = NULL;
    if (p == NULL)
        return bspc_refuse(errors, kBSErrIOFailed);
    if (options != kBSPCReadOption) /* only a read goes on: this is what keeps the disk as it is */
        return bspc_refuse(errors, kBSPCWriteProtected);
    if (BSBlockListDescriptorCheckBounds(blocks, p->len.hi, p->len.lo) != 0)
        return bspc_refuse(errors, kBSPCParamErr);
    r = (BSPCRequest *)PoolAllocateResident(sizeof *r, 1);
    if (r == NULL)
        return bspc_refuse(errors, kBSErrNoMemory);
    if (BSBlockListAddSimpleDescriptor(blocks, 0u, 0u, p->start.hi, p->start.lo, &wrapped) != 0) {
        PoolDeallocate(r);
        return bspc_refuse(errors, kBSErrIOFailed);
    }
    r->descriptor = wrapped;
    result = BSStoreRW(p->parent, wrapped, memory, (BSIORequestBlock *)parentRequest, r, kBSPCReadOption,
                       &ignored); /* as D11E4: the completion brings the errors */
    if (result != kBSPCStatusDone && result != kBSIOStatusPending && result != kBSPCStatusError) {
        /* no request was made (no memory), so no completion will free these */
        BSBlockListDescriptorDelete(wrapped);
        PoolDeallocate(r);
        return bspc_refuse(errors, kBSErrNoMemory);
    }
    return result;
}

BSIOStatus BSPCSubFlush(BSStore *store, void *parentRequest, BSErrorList **errors)
{
    (void)store;
    (void)parentRequest;
    if (errors != NULL)
        *errors = NULL;
    return kBSPCStatusDone; /* nothing was written */
}

BSOSStatus BSPCSubAddComponent(BSStore *store, BSStoreMPIComponent *component, BSStore *storeNewInfo)
{
    (void)store;
    (void)component;
    (void)storeNewInfo;
    return 0;
}

BSOSStatus BSPCSubGotoState(BSStore *store, BSAccessibilityState state)
{
    (void)store;
    (void)state;
    return 0;
}

BSOSStatus BSPCSubFormat(BSStore *store, uint32_t formatType)
{
    (void)store;
    (void)formatType;
    return kBSPCWriteProtected;
}

BSOSStatus BSPCSubGetInfo(BSStore *store, BSStoreMPIInfo *info)
{
    static const char name[] = "PC partition";
    BSPCPrivate *p = (BSPCPrivate *)BSGetMappingPIPrivateData(store);
    uint8_t *raw = (uint8_t *)info;
    uint32_t i;

    if (p == NULL)
        return kBSErrIOFailed;
    for (i = 0; i < sizeof *info; i++)
        raw[i] = 0;
    info->curState = kBSStateOnline;
    info->storeSize = p->len;
    info->readBlockSize.lo = 512u;
    info->writeBlockSize.lo = 512u;
    /* isWriteable, isFilesystem, isPartitionable stay 0 */
    for (i = 0; i < sizeof name; i++)
        info->name[i] = name[i];
    return 0;
}

/* The errors of a read, their blocks counted from the partition's start again. */
BSOSStatus BSPCSubIOCompletion(BSStore *store, void *privateData, BSErrorList *returned, BSOSStatus status,
                               BSErrorList **newErrors)
{
    BSPCPrivate *p = (BSPCPrivate *)BSGetMappingPIPrivateData(store);
    BSPCRequest *r = (BSPCRequest *)privateData;
    BSErrorList *out = NULL;

    if (status != 0) {
        for (; returned != NULL; returned = returned->next) {
            BSErrorList *e = (BSErrorList *)PoolAllocateResident(sizeof(BSErrorList), 1);
            if (e == NULL)
                break;
            *e = *returned;
            if (p != NULL && (e->startingBlock.hi != 0 || e->startingBlock.lo != 0)) {
                uint32_t lo = e->startingBlock.lo - p->start.lo;
                e->startingBlock.hi -= p->start.hi + (lo > e->startingBlock.lo ? 1u : 0u);
                e->startingBlock.lo = lo;
            }
            e->status = kBSPCStatusError;
            e->next = out;
            out = e;
        }
        if (newErrors != NULL)
            *newErrors = out;
    }
    if (r != NULL) {
        BSBlockListDescriptorDelete(r->descriptor);
        PoolDeallocate(r);
    }
    return kBSPCStatusDone;
}

BSStoreMappingOps BlockStorageMappingPIOps = {
    { kBSPCInterface, 0u, 0u, 0u },
    (const void *)BSPCSubExamine,
    (const void *)BSPCSubInit,
    (const void *)BSPCSubCleanup,
    (const void *)BSPCSubIO,
    (const void *)BSPCSubFlush,
    (const void *)BSPCSubAddComponent,
    (const void *)BSPCSubGotoState,
    (const void *)BSPCSubFormat,
    (const void *)BSPCSubGetInfo,
    (const void *)BSPCSubIOCompletion
};

const BSPCDescription TheDriverDescription = BSPC_DESCRIPTION("\x0A" "PCSubStore", "\x07" "RawDisk");
