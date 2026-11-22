/*
 * page_allocator.c
 * Reconstructed implementation of :Allocators:Page:PageAllocator.c
 * Lock-free atomic page freelist backed by NuKernel Areas.
 */
#include "page_allocator.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static const char kSourceFile[] = ":Allocators:Page:PageAllocator.c";

static void SerialLog(const char *fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsprintf(buf, fmt, ap);
    va_end(ap);
    SerialPutStr(buf);
}

static OSStatus CreateAreaLocal(PageAllocatorHeader *hdr, ByteCount size, bool sparse,
                                LogicalAddress *outBase, AreaID *outAreaID) {
    LogicalAddress base = NULL;
    AreaID areaID = 0;
    OptionBits opts = sparse ? 0x00000004U : 0U;
    OSStatus err = CreateArea(hdr->addressSpaceID, &base, size, opts, 0x3U, &areaID);
    if (err == noErr) {
        SerialLog("PageAllocator %lx: created a %s area at %lx size %lx",
                  (unsigned long)(uintptr_t)hdr, sparse ? "sparse" : "non-sparse",
                  (unsigned long)(uintptr_t)base, (unsigned long)size);
        *outBase = base;
        *outAreaID = areaID;
    }
    return err;
}

static void PushRangeToFreeList(PageAllocatorHeader *hdr, LogicalAddress start, ByteCount size) {
    COPLAND_ASSERT(((uintptr_t)start & kPageMask) == 0, kSourceFile, 120);
    COPLAND_ASSERT((size & kPageMask) == 0, kSourceFile, 121);
    uint8_t *cur = (uint8_t *)start;
    ByteCount rem = size;
    while (rem >= kPageSize) {
        FreePageNode *node = (FreePageNode *)cur;
        node->magic = kFreePageMagic;
        PushListElementAtomic((void *volatile *)&hdr->freeListHead, node);
        IncrementAtomicAligned(&hdr->freeCount);
        cur += kPageSize;
        rem -= kPageSize;
    }
}

static OSStatus Grow(PageAllocatorHeader *hdr, ByteCount growSize) {
    COPLAND_ASSERT(hdr->magic == kPageAllocatorHeaderMagic, kSourceFile, 160);
    COPLAND_ASSERT((growSize & kPageMask) == 0, kSourceFile, 161);
    COPLAND_ASSERT(growSize > 0, kSourceFile, 162);

    LogicalAddress base = NULL;
    AreaID areaID = 0;
    bool sparse = (hdr->flags & kFlag_SparseAreaAttached) != 0;
    OSStatus err = CreateAreaLocal(hdr, growSize, sparse, &base, &areaID);
    if (err != noErr) {
        return err;
    }
    if (hdr->backingAreaID == 0) {
        hdr->backingAreaID = areaID;
        hdr->areaBase = base;
    }
    hdr->areaSize += growSize;
    PushRangeToFreeList(hdr, base, growSize);
    return noErr;
}

OSStatus PageAllocator_Create(const PageAllocatorCreateArgs *args, PageAllocatorRef **outRef) {
    if (!args || !outRef) return kParamErr;
    COPLAND_ASSERT(args->staticStorage != NULL, kSourceFile, 210);
    COPLAND_ASSERT((args->minSize & kPageMask) == 0, kSourceFile, 211);
    COPLAND_ASSERT((args->maxSize & kPageMask) == 0, kSourceFile, 212);

    uintptr_t raw = (uintptr_t)args->staticStorage;
    uintptr_t pageAlignedStart = (raw + kPageMask) & ~(uintptr_t)kPageMask;
    ByteCount delta = (ByteCount)(pageAlignedStart - raw);
    if (args->staticStorageSize <= delta + sizeof(PageAllocatorHeader) + sizeof(PageAllocatorRef)) {
        return kMemFullErr;
    }
    ByteCount pageAlignedSize = (args->staticStorageSize - delta) & ~kPageMask;
    COPLAND_ASSERT((pageAlignedStart & kPageMask) == 0, kSourceFile, 220);
    COPLAND_ASSERT((pageAlignedSize & kPageMask) == 0, kSourceFile, 221);

    PageAllocatorHeader *hdr = (PageAllocatorHeader *)pageAlignedStart;
    memset(hdr, 0, sizeof(*hdr));
    hdr->magic          = kPageAllocatorHeaderMagic;
    hdr->attributes     = args->attributes;
    hdr->addressSpaceID = CurrentAddressSpaceID();
    hdr->minSize        = args->minSize;
    hdr->maxSize        = args->maxSize;
    hdr->growSize       = (args->growSize != 0) ? args->growSize : kPageSize;

    PageAllocatorRef *ref = (PageAllocatorRef *)(hdr + 1);
    ref->magic  = kPageAllocatorRefMagic;
    ref->header = hdr;

    if (pageAlignedSize > kPageSize) {
        PushRangeToFreeList(hdr, (LogicalAddress)(pageAlignedStart + kPageSize),
                            pageAlignedSize - kPageSize);
    }
    *outRef = ref;
    return noErr;
}

OSStatus PageAllocator_Clone(PageAllocatorRef *srcRef, PageAllocatorRef **outRef) {
    if (!srcRef || !outRef) return kParamErr;
    COPLAND_ASSERT(srcRef->magic == kPageAllocatorRefMagic, kSourceFile, 260);
    COPLAND_ASSERT(srcRef->header->magic == kPageAllocatorHeaderMagic, kSourceFile, 261);
    *outRef = srcRef;
    return noErr;
}

OSStatus PageAllocator_Destroy(PageAllocatorRef *ref) {
    if (!ref) return kParamErr;
    COPLAND_ASSERT(ref->magic == kPageAllocatorRefMagic, kSourceFile, 280);
    PageAllocatorHeader *hdr = ref->header;
    COPLAND_ASSERT(hdr->magic == kPageAllocatorHeaderMagic, kSourceFile, 281);
    OSStatus err = noErr;
    if (hdr->backingAreaID != 0) {
        err = DeleteArea(hdr->backingAreaID);
    }
    hdr->magic = 0;
    ref->magic = 0;
    return err;
}

OSStatus PageAllocator_NewFixed(PageAllocatorRef *ref, ByteCount inSize, LogicalAddress *outAddr) {
    if (!ref || !outAddr) return kParamErr;
    COPLAND_ASSERT(ref->magic == kPageAllocatorRefMagic, kSourceFile, 310);
    PageAllocatorHeader *hdr = ref->header;
    COPLAND_ASSERT(hdr->magic == kPageAllocatorHeaderMagic, kSourceFile, 311);
    COPLAND_ASSERT(inSize == kPageSize, kSourceFile, 312);
    COPLAND_ASSERT((hdr->attributes & kMemAllocatorAttribute_UsedAtSIH) ||
                   (CurrentExecutionLevel() < kSIHAcceptFunctionLevel), kSourceFile, 313);

    FreePageNode *page = (FreePageNode *)PopListElementAtomic((void *volatile *)&hdr->freeListHead);
    if (!page) {
        OSStatus err = Grow(hdr, hdr->growSize);
        if (err != noErr) return err;
        page = (FreePageNode *)PopListElementAtomic((void *volatile *)&hdr->freeListHead);
        if (!page) return kMemFullErr;
    }
    COPLAND_ASSERT(page->magic == kFreePageMagic, kSourceFile, 325);
    COPLAND_ASSERT(((uintptr_t)page & kPageMask) == 0, kSourceFile, 326);
    page->magic = 0;
    DecrementAtomicAligned(&hdr->freeCount);
    IncrementAtomicAligned(&hdr->allocatedCount);
    *outAddr = (LogicalAddress)page;
    return noErr;
}

OSStatus PageAllocator_NewFixedAligned(PageAllocatorRef *ref, ByteCount inSize,
                                       uint32_t inAlignment, LogicalAddress *outAddr) {
    COPLAND_ASSERT(inAlignment == kPageSizeShift, kSourceFile, 350);
    return PageAllocator_NewFixed(ref, inSize, outAddr);
}

OSStatus PageAllocator_DisposeFixed(PageAllocatorRef *ref, LogicalAddress pageAddr) {
    if (!ref || !pageAddr) return kParamErr;
    COPLAND_ASSERT(ref->magic == kPageAllocatorRefMagic, kSourceFile, 370);
    PageAllocatorHeader *hdr = ref->header;
    COPLAND_ASSERT(hdr->magic == kPageAllocatorHeaderMagic, kSourceFile, 371);
    COPLAND_ASSERT(((uintptr_t)pageAddr & kPageMask) == 0, kSourceFile, 372);

    FreePageNode *node = (FreePageNode *)pageAddr;
    node->magic = kFreePageMagic;
    PushListElementAtomic((void *volatile *)&hdr->freeListHead, node);
    DecrementAtomicAligned(&hdr->allocatedCount);
    IncrementAtomicAligned(&hdr->freeCount);
    return noErr;
}

OSStatus PageAllocator_AttachSparseArea(PageAllocatorRef *ref, AreaID areaID,
                                        LogicalAddress start, ByteCount size) {
    if (!ref) return kParamErr;
    PageAllocatorHeader *hdr = ref->header;
    COPLAND_ASSERT((hdr->flags & kFlag_SparseAreaAttached) == 0, kSourceFile, 400);
    COPLAND_ASSERT(((uintptr_t)start & kPageMask) == 0, kSourceFile, 401);
    COPLAND_ASSERT((size & kPageMask) == 0 && size > 0, kSourceFile, 402);

    hdr->flags |= kFlag_SparseAreaAttached;
    hdr->backingAreaID = areaID;
    hdr->areaBase = start;
    hdr->areaSize += size;
    PushRangeToFreeList(hdr, start, size);
    return noErr;
}

void PageAllocator_Dump(PageAllocatorRef *ref) {
    if (!ref || !ref->header) return;
    PageAllocatorHeader *hdr = ref->header;
    SerialLog("PageAllocator %lx header at %lx", (unsigned long)(uintptr_t)ref, (unsigned long)(uintptr_t)hdr);
    SerialLog("    Number of pages allocated = %ld", (long)hdr->allocatedCount);
    SerialLog("    Number of pages on free list = %ld", (long)hdr->freeCount);
}

const PageAllocatorPlugInExports PageAllocatorExports = {
    kPageAllocatorPlugInType,      /* +0x00: 'mema' */
    0U,                            /* +0x04: reserved/version */
    PageAllocator_Create,          /* +0x08 */
    PageAllocator_Clone,           /* +0x0c */
    NULL,                          /* +0x10 */
    PageAllocator_Destroy,         /* +0x14 */
    PageAllocator_NewFixed,        /* +0x18 */
    PageAllocator_NewFixedAligned, /* +0x1c */
    PageAllocator_DisposeFixed,    /* +0x20 */
    NULL,                          /* +0x24 */
    NULL,                          /* +0x28 */
    NULL,                          /* +0x2c */
    NULL,                          /* +0x30 */
    NULL,                          /* +0x34 */
    PageAllocator_Dump,            /* +0x38 */
    NULL                           /* +0x3c */
};
