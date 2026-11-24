/*
 * pool_allocator.c
 * Reconstructed variable-size segregated-freelist pool allocator with dummy boundary blocks.
 */
#include "pool_allocator.h"
#include <string.h>

static uint32_t SizeToListIndex(ByteCount sz) {
    uint32_t idx = 0;
    ByteCount bound = 32;
    while (idx + 1 < kPoolFreeListCount && sz > bound) {
        bound <<= 1;
        idx++;
    }
    return idx;
}

static void FreeListInsert(PoolHeader *pool, PoolBlockHeader *blk) {
    ByteCount sz = blk->sizeAndFlags & ~0x3U;
    uint32_t idx = SizeToListIndex(sz);
    blk->prevFree = NULL;
    blk->nextFree = pool->freeLists[idx];
    if (pool->freeLists[idx]) {
        pool->freeLists[idx]->prevFree = blk;
    }
    pool->freeLists[idx] = blk;
}

static void FreeListRemove(PoolHeader *pool, PoolBlockHeader *blk) {
    ByteCount sz = blk->sizeAndFlags & ~0x3U;
    uint32_t idx = SizeToListIndex(sz);
    if (blk->prevFree) blk->prevFree->nextFree = blk->nextFree;
    else pool->freeLists[idx] = blk->nextFree;
    if (blk->nextFree) blk->nextFree->prevFree = blk->prevFree;
    blk->nextFree = blk->prevFree = NULL;
}

static void LockPool(PoolHeader *pool, uint32_t *savedIRQ) {
    if (pool->lateInitialized && pool->rwLock != 0) {
        BeginWriteLockedSection(pool->rwLock);
    } else {
        *savedIRQ = DisableInterrupts();
    }
}

static void UnlockPool(PoolHeader *pool, uint32_t savedIRQ) {
    if (pool->lateInitialized && pool->rwLock != 0) {
        EndWriteLockedSection(pool->rwLock);
    } else {
        RestoreInterrupts(savedIRQ);
    }
}

OSStatus PoolAllocator_InitializeEarly(void) {
    return noErr;
}

OSStatus PoolAllocator_InitializeLate(PoolHeader *pool) {
    if (!pool || pool->magic != kPoolHeaderMagic) {
        DebugStr("Bad pool magic");
        return kParamErr;
    }
    if (!pool->lateInitialized) {
        OSStatus err = CreateReadWriteLock(&pool->rwLock);
        if (err != noErr) return err;
        pool->lateInitialized = true;
    }
    return noErr;
}

OSStatus PoolAllocator_CreateFromStorage(LogicalAddress storage, ByteCount size,
                                         OptionBits options, PoolAllocatorRef **outRef) {
    if (!storage || size < sizeof(PoolHeader) + sizeof(PoolAllocatorRef) + 2 * sizeof(PoolBlockHeader) + 32) {
        return kParamErr;
    }
    BlockZero(storage, size);
    PoolHeader *pool = (PoolHeader *)storage;
    pool->magic       = kPoolHeaderMagic;
    pool->options     = options;
    pool->baseAddress = storage;
    pool->totalSize   = size;

    PoolAllocatorRef *ref = (PoolAllocatorRef *)(pool + 1);
    ref->type = kPoolAllocatorPlugInType;
    ref->pool = pool;

    uint8_t *firstBlkAddr = (uint8_t *)(ref + 1);
    ByteCount avail = size - (ByteCount)(firstBlkAddr - (uint8_t *)storage) - sizeof(PoolBlockHeader);
    avail &= ~0xFU;

    PoolBlockHeader *freeBlk = (PoolBlockHeader *)firstBlkAddr;
    freeBlk->sizeAndFlags = avail;
    freeBlk->ownerPool = pool;
    FreeListInsert(pool, freeBlk);

    PoolBlockHeader *dummyEnd = (PoolBlockHeader *)(firstBlkAddr + avail);
    dummyEnd->sizeAndFlags = kPoolBlockDummyFlag;
    dummyEnd->ownerPool = pool;

    pool->freeBytes  = avail;
    pool->freeBlocks = 1;
    if (outRef) *outRef = ref;
    return noErr;
}

OSStatus PoolAllocator_GetPool(PoolAllocatorRef *ref, PoolHeader **outPool) {
    if (!ref || !outPool || !ref->pool) return kParamErr;
    *outPool = ref->pool;
    return noErr;
}

OSStatus PoolAllocator_CreatePool(ByteCount initSize, OptionBits options, PoolHeader **outPool) {
    if (!outPool || initSize == 0) return kParamErr;
    ByteCount aligned = (initSize + 0xFFFU) & ~0xFFFU;
    LogicalAddress base = NULL;
    AreaID areaID = 0;
    OSStatus err = CreateArea(CurrentAddressSpaceID(), &base, aligned, 0, 0x3U, &areaID);
    if (err != noErr) return err;
    PoolAllocatorRef *ref = NULL;
    err = PoolAllocator_CreateFromStorage(base, aligned, options, &ref);
    if (err != noErr) return err;
    *outPool = ref->pool;
    return noErr;
}

OSStatus PoolAllocator_DeletePool(PoolHeader *pool) {
    if (!pool || pool->magic != kPoolHeaderMagic) return kParamErr;
    if (pool->lateInitialized && pool->rwLock != 0) {
        DeleteReadWriteLock(pool->rwLock);
    }
    pool->magic = 0;
    return noErr;
}

OSStatus PoolAllocator_PoolAllocate(PoolHeader *pool, ByteCount size, LogicalAddress *outPtr) {
    if (!pool || !outPtr || pool->magic != kPoolHeaderMagic) {
        DebugStr("Bad pool magic");
        return kParamErr;
    }
    if ((int32_t)size < 0) {
        DebugStr("Negative size pool allocation");
        return kParamErr;
    }
    ByteCount needed = ((size + sizeof(PoolBlockHeader) + 15U) & ~15U);
    uint32_t irq = 0;
    LockPool(pool, &irq);

    PoolBlockHeader *chosen = NULL;
    for (uint32_t idx = SizeToListIndex(needed); idx < kPoolFreeListCount && !chosen; idx++) {
        for (PoolBlockHeader *cur = pool->freeLists[idx]; cur; cur = cur->nextFree) {
            if ((cur->sizeAndFlags & ~0x3U) >= needed) {
                chosen = cur;
                break;
            }
        }
    }
    if (!chosen) {
        UnlockPool(pool, irq);
        return kMemFullErr;
    }

    FreeListRemove(pool, chosen);
    ByteCount blkSize = chosen->sizeAndFlags & ~0x3U;
    if (blkSize >= needed + sizeof(PoolBlockHeader) + 16U) {
        PoolBlockHeader *rem = (PoolBlockHeader *)((uint8_t *)chosen + needed);
        rem->sizeAndFlags = blkSize - needed;
        rem->ownerPool = pool;
        FreeListInsert(pool, rem);
        blkSize = needed;
    } else {
        pool->freeBlocks--;
    }

    chosen->sizeAndFlags = blkSize | kPoolBlockAllocatedFlag;
    chosen->ownerPool = pool;
    pool->freeBytes      -= blkSize;
    pool->allocatedBytes += blkSize;
    pool->allocatedBlocks++;
    UnlockPool(pool, irq);

    *outPtr = (LogicalAddress)(chosen + 1);
    return noErr;
}

OSStatus PoolAllocator_PoolDeallocate(LogicalAddress ptr) {
    if (!ptr) return kParamErr;
    PoolBlockHeader *blk = ((PoolBlockHeader *)ptr) - 1;
    PoolHeader *pool = blk->ownerPool;
    if (!pool || pool->magic != kPoolHeaderMagic) {
        DebugStr("Allocated block doesn't point to pool");
        return kParamErr;
    }
    if ((blk->sizeAndFlags & kPoolBlockAllocatedFlag) == 0) {
        DebugStr("Pool deallocating an already free block!");
        return kParamErr;
    }

    uint32_t irq = 0;
    LockPool(pool, &irq);
    ByteCount blkSize = blk->sizeAndFlags & ~0x3U;
    blk->sizeAndFlags = blkSize;
    FreeListInsert(pool, blk);
    pool->allocatedBytes -= blkSize;
    pool->allocatedBlocks--;
    pool->freeBytes += blkSize;
    pool->freeBlocks++;
    UnlockPool(pool, irq);
    return noErr;
}

OSStatus PoolAllocator_PoolDeallocateKernel(LogicalAddress ptr) {
    return PoolAllocator_PoolDeallocate(ptr);
}

OSStatus PoolAllocator_GetPoolInformation(PoolHeader *pool, PoolInformation *outInfo) {
    if (!pool || !outInfo || pool->magic != kPoolHeaderMagic) return kParamErr;
    uint32_t irq = 0;
    LockPool(pool, &irq);
    outInfo->totalSize       = pool->totalSize;
    outInfo->allocatedBytes  = pool->allocatedBytes;
    outInfo->freeBytes       = pool->freeBytes;
    outInfo->allocatedBlocks = pool->allocatedBlocks;
    outInfo->freeBlocks      = pool->freeBlocks;
    outInfo->options         = pool->options;
    UnlockPool(pool, irq);
    return noErr;
}

OSStatus PoolAllocator_PoolCheck(PoolHeader *pool) {
    if (!pool || pool->magic != kPoolHeaderMagic) {
        DebugStr("Bad pool magic");
        return kParamErr;
    }
    if (pool->freeBytes > pool->totalSize) {
        DebugStr("Free blocks are bigger than pool size");
        return kParamErr;
    }
    if (pool->allocatedBytes > pool->totalSize) {
        DebugStr("Allocated blocks are bigger than pool size");
        return kParamErr;
    }
    return noErr;
}
