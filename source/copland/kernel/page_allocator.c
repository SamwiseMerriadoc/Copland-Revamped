/*
 * page_allocator.c
 * Reconstructed implementation of :Allocators:Page:PageAllocator.c
 * Lock-free atomic page freelist backed by NuKernel Areas.
 */
#include "page_allocator.h"
#include <stdarg.h>
#if defined(__STDC_HOSTED__) && (__STDC_HOSTED__ == 1) && !defined(__powerpc__)
#include <stdio.h>
#include <string.h>
#else
/* Imported at CFM runtime from Copland BootUtilities (config/pef/page_allocator.json).
 * BootUtilities is MrC-compiled, so its vsprintf takes an Apple PowerPC (AIX-style) va_list:
 * a plain pointer to the argument words laid out contiguously. That is not the SysV PPC32
 * va_list (a pointer to a __va_list_tag register-save descriptor), so SerialLog() builds an
 * Apple-style argument block instead of forwarding its own va_list. */
extern int vsprintf(char *buf, const char *fmt, const void *cfmArgs);
extern void *memset(void *dst, int c, size_t len);
#define COPLAND_CFM_VSPRINTF 1
#endif

static const char kSourceFile[] = ":Allocators:Page:PageAllocator.c";

#if defined(COPLAND_CFM_VSPRINTF)
/* Number of word-sized conversions in fmt ("%%" excluded). Every SerialLog() format in this
 * file uses only one-word conversions (%lx, %ld, %s). */
static unsigned CountFormatArgs(const char *fmt) {
    unsigned n = 0U;
    for (const char *p = fmt; *p != '\0'; p++) {
        if (*p == '%') {
            if (p[1] == '%') { p++; continue; }
            n++;
        }
    }
    return n;
}
#endif

static void SerialLog(const char *fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
#if defined(COPLAND_CFM_VSPRINTF)
    enum { kSerialLogMaxArgs = 8 };
    uint32_t cfmArgs[kSerialLogMaxArgs];
    unsigned nargs = CountFormatArgs(fmt);
    if (nargs > kSerialLogMaxArgs) nargs = kSerialLogMaxArgs;
    for (unsigned i = 0U; i < nargs; i++) {
        cfmArgs[i] = va_arg(ap, uint32_t);
    }
    vsprintf(buf, fmt, cfmArgs);
#else
    vsprintf(buf, fmt, ap);
#endif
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
    if (((uintptr_t)start & kPageMask) != 0 || (size & kPageMask) != 0) {
        COPLAND_ASSERT(false, kSourceFile, 120);
        return;
    }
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
    if (!hdr || hdr->magic != kPageAllocatorHeaderMagic ||
        (growSize & kPageMask) != 0 || growSize == 0) {
        return kParamErr;
    }
    if (hdr->backingAreaID != 0 && hdr->grownAreaCount >= kPageAllocatorMaxGrowAreas) {
        return kMemFullErr;
    }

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
    } else {
        hdr->grownAreaIDs[hdr->grownAreaCount++] = areaID;
    }
    hdr->areaSize += growSize;
    PushRangeToFreeList(hdr, base, growSize);
    return noErr;
}

OSStatus PageAllocator_Create(const PageAllocatorCreateArgs *args, PageAllocatorRef **outRef) {
    if (!args || !outRef || args->staticStorage == NULL ||
        (args->minSize & kPageMask) != 0 || (args->maxSize & kPageMask) != 0) {
        return kParamErr;
    }

    uintptr_t raw = (uintptr_t)args->staticStorage;
    uintptr_t pageAlignedStart = (raw + kPageMask) & ~(uintptr_t)kPageMask;
    ByteCount delta = (ByteCount)(pageAlignedStart - raw);
    if (args->staticStorageSize <= delta + sizeof(PageAllocatorHeader) + sizeof(PageAllocatorRef)) {
        return kMemFullErr;
    }
    ByteCount pageAlignedSize = (args->staticStorageSize - delta) & ~kPageMask;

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
    if (!srcRef || !outRef || srcRef->magic != kPageAllocatorRefMagic ||
        !srcRef->header || srcRef->header->magic != kPageAllocatorHeaderMagic) {
        return kParamErr;
    }
    *outRef = srcRef;
    return noErr;
}

OSStatus PageAllocator_Destroy(PageAllocatorRef *ref) {
    if (!ref || ref->magic != kPageAllocatorRefMagic ||
        !ref->header || ref->header->magic != kPageAllocatorHeaderMagic) {
        return kParamErr;
    }
    PageAllocatorHeader *hdr = ref->header;
    OSStatus err = noErr;
    for (uint32_t i = 0; i < hdr->grownAreaCount && i < kPageAllocatorMaxGrowAreas; ++i) {
        if (hdr->grownAreaIDs[i] != 0) {
            OSStatus delErr = DeleteArea(hdr->grownAreaIDs[i]);
            if (err == noErr && delErr != noErr) err = delErr;
            hdr->grownAreaIDs[i] = 0;
        }
    }
    hdr->grownAreaCount = 0;
    if (hdr->backingAreaID != 0) {
        OSStatus delErr = DeleteArea(hdr->backingAreaID);
        if (err == noErr && delErr != noErr) err = delErr;
        hdr->backingAreaID = 0;
    }
    hdr->magic = 0;
    ref->magic = 0;
    return err;
}

OSStatus PageAllocator_NewFixed(PageAllocatorRef *ref, ByteCount inSize, LogicalAddress *outAddr) {
    if (!ref || !outAddr || ref->magic != kPageAllocatorRefMagic ||
        !ref->header || ref->header->magic != kPageAllocatorHeaderMagic ||
        inSize != kPageSize) {
        return kParamErr;
    }
    PageAllocatorHeader *hdr = ref->header;
    COPLAND_ASSERT((hdr->attributes & kMemAllocatorAttribute_UsedAtSIH) ||
                   (CurrentExecutionLevel() < kSIHAcceptFunctionLevel), kSourceFile, 313);

    FreePageNode *page = (FreePageNode *)PopListElementAtomic((void *volatile *)&hdr->freeListHead);
    if (!page) {
        OSStatus err = Grow(hdr, hdr->growSize);
        if (err != noErr) return err;
        page = (FreePageNode *)PopListElementAtomic((void *volatile *)&hdr->freeListHead);
        if (!page) return kMemFullErr;
    }
    if (page->magic != kFreePageMagic || ((uintptr_t)page & kPageMask) != 0) {
        COPLAND_ASSERT(false, kSourceFile, 325);
        return kMemFullErr;
    }
    page->magic = 0;
    DecrementAtomicAligned(&hdr->freeCount);
    IncrementAtomicAligned(&hdr->allocatedCount);
    *outAddr = (LogicalAddress)page;
    return noErr;
}

OSStatus PageAllocator_NewFixedAligned(PageAllocatorRef *ref, ByteCount inSize,
                                       uint32_t inAlignment, LogicalAddress *outAddr) {
    if (inAlignment != kPageSizeShift) {
        return kParamErr;
    }
    return PageAllocator_NewFixed(ref, inSize, outAddr);
}

OSStatus PageAllocator_DisposeFixed(PageAllocatorRef *ref, LogicalAddress pageAddr) {
    if (!ref || !pageAddr || ref->magic != kPageAllocatorRefMagic ||
        !ref->header || ref->header->magic != kPageAllocatorHeaderMagic ||
        ((uintptr_t)pageAddr & kPageMask) != 0) {
        return kParamErr;
    }
    PageAllocatorHeader *hdr = ref->header;

    FreePageNode *node = (FreePageNode *)pageAddr;
    node->magic = kFreePageMagic;
    PushListElementAtomic((void *volatile *)&hdr->freeListHead, node);
    DecrementAtomicAligned(&hdr->allocatedCount);
    IncrementAtomicAligned(&hdr->freeCount);
    return noErr;
}

OSStatus PageAllocator_AttachSparseArea(PageAllocatorRef *ref, AreaID areaID,
                                        LogicalAddress start, ByteCount size) {
    if (!ref || !ref->header || ref->header->magic != kPageAllocatorHeaderMagic ||
        (ref->header->flags & kFlag_SparseAreaAttached) != 0 ||
        ((uintptr_t)start & kPageMask) != 0 || (size & kPageMask) != 0 || size == 0) {
        return kParamErr;
    }
    PageAllocatorHeader *hdr = ref->header;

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
