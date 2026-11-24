/*
 * page_allocator.h
 * Reconstructed from :Mac OS Folder:System Libraries:PageAllocator
 * Original Apple source: :Allocators:Page:PageAllocator.c
 * PEF size: 13,424 B (code 8,320 B, data 4,420 B), 9 exports, 11 functions.
 */
#ifndef COPLAND_PAGE_ALLOCATOR_H
#define COPLAND_PAGE_ALLOCATOR_H

#include "copland_m3_types.h"

#define kPageSizeShift                  12U
#define kPageSize                       (1U << kPageSizeShift)
#define kPageMask                       (kPageSize - 1U)

#define kPageAllocatorPlugInType        0x6D656D61U /* 'mema' */
#define kPageAllocatorRefMagic          0x70677266U /* 'pgrf' */
#define kPageAllocatorHeaderMagic       0x70676872U /* 'pghr' */
#define kFreePageMagic                  0x66727067U /* 'frpg' */

#define kFlag_SparseAreaAttached        0x00000001U
#define kMemAllocatorAttribute_UsedAtSIH 0x00000001U
#define kPageAllocatorMaxGrowAreas      16U

typedef struct FreePageNode {
    struct FreePageNode *next;
    FourCharCode         magic;       /* 'frpg' */
} FreePageNode;

typedef struct PageAllocatorHeader {
    FourCharCode          magic;          /* 'pghr' */
    OptionBits            flags;
    OptionBits            attributes;
    AddressSpaceID        addressSpaceID;
    AreaID                backingAreaID;
    LogicalAddress        areaBase;
    ByteCount             areaSize;
    ByteCount             minSize;
    ByteCount             maxSize;
    ByteCount             growSize;
    FreePageNode *volatile freeListHead;
    volatile int32_t      allocatedCount;
    volatile int32_t      freeCount;
    uint32_t              grownAreaCount;
    AreaID                grownAreaIDs[kPageAllocatorMaxGrowAreas];
} PageAllocatorHeader;

typedef struct PageAllocatorRef {
    FourCharCode          magic;          /* 'pgrf' */
    PageAllocatorHeader  *header;
} PageAllocatorRef;

typedef struct PageAllocatorCreateArgs {
    LogicalAddress        staticStorage;
    ByteCount             staticStorageSize;
    ByteCount             minSize;
    ByteCount             maxSize;
    ByteCount             growSize;
    OptionBits            attributes;
} PageAllocatorCreateArgs;

/* Exact 64-byte (16-word) Apple Copland D11E4 MemAllocatorPlugInExports ABI
 * Verified byte-for-byte against pristine PageAllocator.pef sec1 + 0x0098..0x00d7 */
typedef struct PageAllocatorPlugInExports {
    FourCharCode type;                                                                    /* +0x00: 'mema' (0x6d656d61) */
    uint32_t     reserved04;                                                              /* +0x04: 0x00000000 */
    OSStatus   (*create)(const PageAllocatorCreateArgs *args, PageAllocatorRef **outRef); /* +0x08: PageAllocator_Create */
    OSStatus   (*clone)(PageAllocatorRef *srcRef, PageAllocatorRef **outRef);             /* +0x0c: PageAllocator_Clone */
    void        *initializeLate;                                                          /* +0x10: NULL (PoolAllocator only) */
    OSStatus   (*destroy)(PageAllocatorRef *ref);                                         /* +0x14: PageAllocator_Destroy */
    OSStatus   (*newFixed)(PageAllocatorRef *ref, ByteCount inSize, LogicalAddress *outAddr); /* +0x18: PageAllocator_NewFixed */
    OSStatus   (*newFixedAligned)(PageAllocatorRef *ref, ByteCount inSize, uint32_t inAlignment, LogicalAddress *outAddr); /* +0x1c */
    OSStatus   (*disposeFixed)(PageAllocatorRef *ref, LogicalAddress page);               /* +0x20: PageAllocator_DisposeFixed */
    void        *newVariable;                                                             /* +0x24: NULL */
    void        *disposeVariable;                                                         /* +0x28: NULL */
    void        *getVariableSize;                                                         /* +0x2c: NULL */
    void        *sizeVariable;                                                            /* +0x30: NULL */
    void        *checkPool;                                                               /* +0x34: NULL */
    void       (*dump)(PageAllocatorRef *ref);                                            /* +0x38: PageAllocator_Dump */
    void        *reserved3c;                                                              /* +0x3c: NULL */
} PageAllocatorPlugInExports;

extern const PageAllocatorPlugInExports PageAllocatorExports;

OSStatus PageAllocator_Create(const PageAllocatorCreateArgs *args, PageAllocatorRef **outRef);
OSStatus PageAllocator_Clone(PageAllocatorRef *srcRef, PageAllocatorRef **outRef);
OSStatus PageAllocator_Destroy(PageAllocatorRef *ref);
OSStatus PageAllocator_NewFixed(PageAllocatorRef *ref, ByteCount inSize, LogicalAddress *outAddr);
OSStatus PageAllocator_NewFixedAligned(PageAllocatorRef *ref, ByteCount inSize, uint32_t inAlignment, LogicalAddress *outAddr);
OSStatus PageAllocator_DisposeFixed(PageAllocatorRef *ref, LogicalAddress page);
OSStatus PageAllocator_AttachSparseArea(PageAllocatorRef *ref, AreaID areaID, LogicalAddress start, ByteCount size);
void     PageAllocator_Dump(PageAllocatorRef *ref);

#endif /* COPLAND_PAGE_ALLOCATOR_H */
