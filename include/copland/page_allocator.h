/*
 * page_allocator.h
 * Reconstructed from :Mac OS Folder:System Libraries:PageAllocator
 * Original Apple source: :Allocators:Page:PageAllocator.c
 * PEF size: 13,424 B (code 8,320 B, data 4,420 B), 9 exports, 11 functions;
 * pristine sha256 5c736f963651e3a645dd0a14cdeb36b602098a718de7c1a259390c491d1e0a87.
 *
 * Rebuilt to D11E4's ABI for B3 gate G1 (2026-12-05). The earlier reconstruction took a single
 * PageAllocatorCreateArgs pointer; D11E4's DefaultAllocator_Create calls PageAllocator_Create with
 * eight argument words (r3..r10), so the old entry rejected every real call with kParamErr and
 * DefaultAllocator asserted at DefaultAllocator.c line 168 (0xA8). Record layouts, field meanings,
 * call order and assertion lines below are read from the pristine binary (VERIFIED: disassembly;
 * field names are descriptive).
 */
#ifndef COPLAND_PAGE_ALLOCATOR_H
#define COPLAND_PAGE_ALLOCATOR_H

#ifndef COPLAND_D11E4_KERNEL_ABI
#define COPLAND_D11E4_KERNEL_ABI 1
#endif
#include "d11e4_kernel_abi.h"

#define kPageSizeShift                  12U
#define kPageSize                       (1U << kPageSizeShift)
#define kPageMask                       (kPageSize - 1U)

#define kPageAllocatorPlugInType        0x6D656D61U /* 'mema' */
#define kPageAllocatorRefMagic          0x70677266U /* 'pgrf' */
#define kPageAllocatorHeaderMagic       0x70676872U /* 'pghr' */
#define kFreePageMagic                  0x66727067U /* 'frpg' */

/* attributes (MemAllocators allocator attributes, as PageAllocator tests them) */
#define kPageAttr_Resident              0x00000001U /* CreateArea option 0x10 */
#define kPageAttr_ReadOnlyUser          0x00000002U /* user access 1 instead of 2 */
#define kPageAttr_Sparse                0x00000004U /* reserve maximumSize, page in on demand */
#define kPageAttr_Option8               0x00000008U /* CreateArea option 0x02 */
#define kPageAttr_KernelProcess         0x00000010U /* sparse area owned by the kernel process */
#define kMemAllocatorAttribute_UsedAtSIH 0x00000020U /* may be called above execution level 3 */
#define kPageAttr_KernelPaging          0x00000040U /* page in through xKernelControlPagingForRange */

#define kFlag_SparseAreaAttached        0x00000001U

/* A free page: link word at +0 (PushListElementAtomic offset 0), magic at +4. */
typedef struct FreePageNode {
    struct FreePageNode *next;
    FourCharCode         magic;       /* 'frpg' */
} FreePageNode;

/* 0x48 bytes (MemNewFixed(parent, 0x48) or the first 0x48 bytes of static storage). */
typedef struct PageAllocatorHeader {
    FourCharCode          magic;          /* +0x00 'pghr' */
    volatile uint32_t     nextPage;       /* +0x04 next never-used page of the current range */
    uint32_t              reserved08;     /* +0x08 never written by D11E4 */
    volatile uint32_t     lastPage;       /* +0x0C last page of the current range; volatile so that Grow's store
                                           *       stays behind nextPage's, as in D11E4 */
    void *volatile        freeList;       /* +0x10 LIFO of disposed pages */
    MemAllocatorRef       parent;         /* +0x14 allocator the records came from, or 0 */
    OptionBits            attributes;     /* +0x18 */
    OptionBits            flags;          /* +0x1C kFlag_SparseAreaAttached */
    ByteCount             growSize;       /* +0x20 */
    ByteCount             initialSize;    /* +0x24 page bytes of the first range */
    ByteCount             maximumSize;    /* +0x28 */
    uint32_t              sparseBase;     /* +0x2C */
    AreaID                sparseArea;     /* +0x30 */
    ByteCount             sparseSize;     /* +0x34 */
    volatile uint32_t     sparseUsed;     /* +0x38 bytes of the sparse area paged in */
    KernelProcessID       owner;          /* +0x3C CreateArea owner */
    volatile int32_t      allocatedCount; /* +0x40 */
    volatile int32_t      freeCount;      /* +0x44 */
} PageAllocatorHeader;

/* 0x0C bytes. */
typedef struct PageAllocatorRef {
    FourCharCode          magic;          /* +0x00 'pgrf' */
    PageAllocatorHeader  *header;         /* +0x04 */
    OptionBits            kernelPaging;   /* +0x08 attributes & kPageAttr_KernelPaging */
} PageAllocatorRef;

/* PageAllocator_Create's seventh argument ("args" in D11E4's assertion text). */
typedef struct PageAllocatorStaticStorage {
    LogicalAddress        staticStorage;
    ByteCount             staticStorageSize;
} PageAllocatorStaticStorage;

/* Exact 64-byte (16-word) Apple Copland D11E4 MemAllocatorPlugInExports ABI
 * Verified byte-for-byte against pristine PageAllocator.pef sec1 + 0x0098..0x00d7 */
typedef struct PageAllocatorPlugInExports {
    FourCharCode type;                                                    /* +0x00: 'mema' */
    uint32_t     reserved04;                                              /* +0x04: 0 */
    OSStatus   (*create)(MemAllocatorRef, OptionBits, KernelProcessID, ByteCount, ByteCount, ByteCount,
                         const PageAllocatorStaticStorage *, PageAllocatorRef **);  /* +0x08 */
    OSStatus   (*clone)(uint32_t, uint32_t, PageAllocatorRef *, PageAllocatorRef **); /* +0x0c */
    void        *initializeLate;                                          /* +0x10: NULL */
    OSStatus   (*destroy)(PageAllocatorRef *);                            /* +0x14 */
    OSStatus   (*newFixed)(PageAllocatorRef *, ByteCount, LogicalAddress *); /* +0x18 */
    OSStatus   (*newFixedAligned)(PageAllocatorRef *, ByteCount, uint32_t, LogicalAddress *); /* +0x1c */
    OSStatus   (*disposeFixed)(PageAllocatorRef *, ByteCount, LogicalAddress); /* +0x20 */
    void        *newVariable;                                             /* +0x24: NULL */
    void        *disposeVariable;                                         /* +0x28: NULL */
    void        *getVariableSize;                                         /* +0x2c: NULL */
    void        *sizeVariable;                                            /* +0x30: NULL */
    void        *checkPool;                                               /* +0x34: NULL */
    OSStatus   (*dump)(PageAllocatorRef *, CFMTransitionVector);          /* +0x38 */
    void        *reserved3c;                                              /* +0x3c: NULL */
} PageAllocatorPlugInExports;

extern const PageAllocatorPlugInExports PageAllocatorExports;

OSStatus PageAllocator_Create(MemAllocatorRef parent, OptionBits attributes, KernelProcessID owner,
                              ByteCount inMinimumSize, ByteCount inMaximumSize, ByteCount growSize,
                              const PageAllocatorStaticStorage *args, PageAllocatorRef **outRef);
OSStatus PageAllocator_Clone(uint32_t unused1, uint32_t unused2, PageAllocatorRef *ref, PageAllocatorRef **outRef);
OSStatus PageAllocator_Destroy(PageAllocatorRef *ref);
OSStatus PageAllocator_NewFixed(PageAllocatorRef *ref, ByteCount inSize, LogicalAddress *outPage);
OSStatus PageAllocator_NewFixedAligned(PageAllocatorRef *ref, ByteCount inSize, uint32_t inAlignment,
                                       LogicalAddress *outPage);
OSStatus PageAllocator_DisposeFixed(PageAllocatorRef *ref, ByteCount inSize, LogicalAddress page);
OSStatus PageAllocator_AttachSparseArea(PageAllocatorRef *ref);
OSStatus PageAllocator_Dump(PageAllocatorRef *ref, CFMTransitionVector printProc);

#endif /* COPLAND_PAGE_ALLOCATOR_H */
