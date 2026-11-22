/*
 * pool_allocator.h
 * Reconstructed from :Mac OS Folder:System Libraries:PoolAllocator
 * PEF size: 14,464 B (code 11,928 B, data 1,596 B), 12 exports, 33 functions.
 */
#ifndef COPLAND_POOL_ALLOCATOR_H
#define COPLAND_POOL_ALLOCATOR_H

#include "copland_m3_types.h"

#define kPoolAllocatorPlugInType 0x6D656D61U /* 'mema' */
#define kPoolHeaderMagic         0x706F6F6CU /* 'pool' */
#define kPoolFreeListCount       16U
#define kPoolBlockAllocatedFlag  0x00000001U
#define kPoolBlockDummyFlag      0x00000002U

typedef struct PoolBlockHeader {
    uint32_t                sizeAndFlags;
    struct PoolHeader      *ownerPool;    /* Allocated blocks point back to PoolHeader */
    struct PoolBlockHeader *nextFree;     /* Segregated free-list link when free */
    struct PoolBlockHeader *prevFree;
} PoolBlockHeader;

typedef struct PoolHeader {
    FourCharCode     magic;
    OptionBits       options;
    ReadWriteLockID  rwLock;
    bool             lateInitialized;
    LogicalAddress   baseAddress;
    ByteCount        totalSize;
    ByteCount        allocatedBytes;
    ByteCount        freeBytes;
    ItemCount        allocatedBlocks;
    ItemCount        freeBlocks;
    PoolBlockHeader *freeLists[kPoolFreeListCount];
    OSStatus       (*growProc)(struct PoolHeader *pool, ByteCount minGrow, void *refCon);
    void            *growRefCon;
} PoolHeader;

typedef struct PoolInformation {
    ByteCount  totalSize;
    ByteCount  allocatedBytes;
    ByteCount  freeBytes;
    ItemCount  allocatedBlocks;
    ItemCount  freeBlocks;
    OptionBits options;
} PoolInformation;

typedef struct PoolAllocatorRef {
    FourCharCode  type;
    PoolHeader   *pool;
} PoolAllocatorRef;

OSStatus PoolAllocator_InitializeEarly(void);
OSStatus PoolAllocator_InitializeLate(PoolHeader *pool);
OSStatus PoolAllocator_CreateFromStorage(LogicalAddress storage, ByteCount size,
                                         OptionBits options, PoolAllocatorRef **outRef);
OSStatus PoolAllocator_GetPool(PoolAllocatorRef *ref, PoolHeader **outPool);
OSStatus PoolAllocator_CreatePool(ByteCount initSize, OptionBits options, PoolHeader **outPool);
OSStatus PoolAllocator_DeletePool(PoolHeader *pool);
OSStatus PoolAllocator_PoolAllocate(PoolHeader *pool, ByteCount size, LogicalAddress *outPtr);
OSStatus PoolAllocator_PoolDeallocate(LogicalAddress ptr);
OSStatus PoolAllocator_PoolDeallocateKernel(LogicalAddress ptr);
OSStatus PoolAllocator_GetPoolInformation(PoolHeader *pool, PoolInformation *outInfo);
OSStatus PoolAllocator_PoolCheck(PoolHeader *pool);

#endif /* COPLAND_POOL_ALLOCATOR_H */
