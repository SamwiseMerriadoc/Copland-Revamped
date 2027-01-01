/*
 * page_allocator.c
 * Reconstructed implementation of :Allocators:Page:PageAllocator.c (D11E4).
 *
 * Rebuilt to D11E4's ABI for B3 gate G1 (2026-12-05); see page_allocator.h. Each function follows
 * the pristine binary (sha256 5c736f96...0a87, code-section offsets in the comments): same
 * arguments, same record layouts, same kernel calls in the same order, same assertion lines.
 * Pages come from three places, in this order: the free list (disposed pages), the current range
 * (nextPage..lastPage, claimed with compare-and-swap), and Grow (a new area, or more of the
 * sparse area paged in).
 */
#include "page_allocator.h"

static const char kSourceFile[] = ":Allocators:Page:PageAllocator.c";
static const char kExit[] = "exit";

#define PA_ASSERT(cond, text, label, line)                                                   \
    do {                                                                                     \
        if (!(cond)) {                                                                       \
            DebugAssert(kD11E4AssertComponent, 0U, (text), (label), 0, kSourceFile, (line), 0U); \
        }                                                                                    \
    } while (0)

/* Call a CFM transition vector with up to four argument words (D11E4 reaches xKernelControlPagingForRange
 * and Dump's print procedure through MrC pointer glue). 64-byte frame: linkage 0..23, a parameter area
 * at 24..55 that the callee may home r3..r10 into (MrC varargs callees do), LR at 56; r2 (our TOC) is
 * saved at the CFM TOC slot 20(r1) and restored after the call. */
OSStatus PA_CallTVector(CFMTransitionVector tv, uint32_t a, uint32_t b, uint32_t c, uint32_t d);
#if defined(__powerpc__) || defined(__PPC__)   /* the host unit test supplies its own PA_CallTVector */
__asm__(
    "    .text\n"
    "    .align 2\n"
    "    .type PA_CallTVector,@function\n"
    "PA_CallTVector:\n"
    "    mflr  0\n"
    "    stwu  1,-64(1)\n"
    "    stw   0,56(1)\n"
    "    stw   2,20(1)\n"
    "    mr    12,3\n"
    "    mr    3,4\n"
    "    mr    4,5\n"
    "    mr    5,6\n"
    "    mr    6,7\n"
    "    lwz   0,0(12)\n"
    "    lwz   2,4(12)\n"
    "    mtctr 0\n"
    "    bctrl\n"
    "    lwz   2,20(1)\n"
    "    lwz   0,56(1)\n"
    "    addi  1,1,64\n"
    "    mtlr  0\n"
    "    blr\n"
    "    .size PA_CallTVector,.-PA_CallTVector\n");
#endif

/* Page in [start, start+length) of the calling address space: through the kernel-level routine when the
 * allocator was created with kPageAttr_KernelPaging, otherwise ControlPagingForRange (operation 3). */
static OSStatus PageInRange(const PageAllocatorRef *ref, LogicalAddress start, ByteCount length, int32_t line)
{
    if (ref == 0 || ref->kernelPaging == 0) {
        return ControlPagingForRange(CurrentAddressSpaceID(), start, length, 3U);
    }
    PA_ASSERT(xKernelControlPagingForRange != 0, "xKernelControlPagingForRange != 0", 0, line);
    return PA_CallTVector(xKernelControlPagingForRange, (uint32_t)CurrentAddressSpaceID(),
                          (uint32_t)(uintptr_t)start, length, 3U);
}

/* +0x0000. A sparse area reserves maximumSize and pages in only `size` bytes. */
static OSStatus CreateAreaLocal(const PageAllocatorRef *ref, KernelProcessID owner, OptionBits attributes,
                                ByteCount size, ByteCount maximumSize, LogicalAddress *outBase, AreaID *outArea)
{
    OptionBits options = 0;
    ByteCount areaSize = size;
    if (attributes & kPageAttr_Sparse) {
        options = 0x4U;
        areaSize = maximumSize;
    }
    if (attributes & kPageAttr_Resident) {
        options |= 0x10U;
    }
    if (attributes & kPageAttr_Option8) {
        options |= 0x2U;
    }
    uint32_t access = (attributes & kPageAttr_ReadOnlyUser) ? 1U : 2U;
    OSStatus err = CreateArea(owner, 0, 0, areaSize, access, 2U, kPageSize, options, outBase, outArea);
    if (err != noErr) {
        PA_ASSERT(false, "err == noErr", kExit, 195);
        return err;
    }
    if (attributes & kPageAttr_Sparse) {
        err = PageInRange(ref, *outBase, size, 202);
        if (err != noErr) {
            (void)DeleteArea(*outArea);     /* DEVIATION: D11E4 leaves the area when paging in fails */
        }
    }
    return err;
}

/* +0x08AC. */
OSStatus PageAllocator_Create(MemAllocatorRef parent, OptionBits attributes, KernelProcessID owner,
                              ByteCount inMinimumSize, ByteCount inMaximumSize, ByteCount growSize,
                              const PageAllocatorStaticStorage *args, PageAllocatorRef **outRef)
{
    OSStatus err = noErr;
    uint32_t base = 0;
    ByteCount size = 0;
    AreaID area = 0;
    PageAllocatorHeader *hdr = 0;
    PageAllocatorRef *ref = 0;
    uint32_t areaStart = 0;

    PA_ASSERT((inMinimumSize & kPageMask) == 0, "(inMinimumSize & ((1 << (12)) - 1)) == 0", 0, 313);
    PA_ASSERT((inMaximumSize & kPageMask) == 0, "(inMaximumSize & ((1 << (12)) - 1)) == 0", 0, 314);

    if (args == 0) {
        size = inMinimumSize;
        if (size != 0) {
            LogicalAddress areaBase = 0;
            err = CreateAreaLocal(0, owner, attributes, inMinimumSize, inMaximumSize, &areaBase, &area);
            if (err != noErr) {
                PA_ASSERT(false, "err == noErr", kExit, 320);
                return err;
            }
            base = (uint32_t)(uintptr_t)areaBase;
            areaStart = base;
        }
    } else {
        PA_ASSERT(args->staticStorage != 0, "args->staticStorage != 0", 0, 323);
        uint32_t raw = (uint32_t)(uintptr_t)args->staticStorage;
        base = (raw + 3U) & ~3U;
        size = (args->staticStorageSize - (base - raw)) & ~3U;
    }

    if (parent == 0) {
        /* Records at the front of the area or storage: header, ref, then pages. */
        PA_ASSERT(size != 0, "size != 0", 0, 336);
        hdr = (PageAllocatorHeader *)(uintptr_t)base;
        ref = (PageAllocatorRef *)(uintptr_t)(base + sizeof(PageAllocatorHeader));
        base += (uint32_t)(sizeof(PageAllocatorHeader) + sizeof(PageAllocatorRef));
        size -= (ByteCount)(sizeof(PageAllocatorHeader) + sizeof(PageAllocatorRef));
    } else {
        LogicalAddress p = 0;
        err = MemNewFixed(parent, sizeof(PageAllocatorHeader), &p);
        if (err != noErr) {
            PA_ASSERT(false, "err == noErr", kExit, 330);
            if (area != 0) {
                (void)DeleteArea(area);     /* DEVIATION: see the leak note below at line 333 */
            }
            return err;
        }
        hdr = (PageAllocatorHeader *)p;
        err = MemNewFixed(parent, sizeof(PageAllocatorRef), &p);
        if (err != noErr) {
            PA_ASSERT(false, "err == noErr", kExit, 333);
            /* DEVIATION: D11E4 returns here with the header (and any area made above) still allocated;
             * we give them back so a failed Create leaks nothing (review A1-08, finding 2). */
            LogicalAddress hdrPtr = hdr;
            (void)MemDisposeFixed(parent, sizeof(PageAllocatorHeader), &hdrPtr);
            if (area != 0) {
                (void)DeleteArea(area);
            }
            return err;
        }
        ref = (PageAllocatorRef *)p;
    }

    /* D11E4 leaves `base` unset when there is neither storage nor a minimum size; its page count then
     * depends on stack contents. Here that case gives an empty first range (pages come from Grow). */
    uint32_t pageAlignedStart = (base + kPageMask) & ~kPageMask;
    ByteCount pageAlignedSize = (size > pageAlignedStart - base) ? ((size - (pageAlignedStart - base)) & ~kPageMask) : 0U;

    ref->magic = kPageAllocatorRefMagic;
    ref->header = hdr;
    ref->kernelPaging = attributes & kPageAttr_KernelPaging;

    hdr->magic = kPageAllocatorHeaderMagic;
    hdr->parent = parent;
    hdr->attributes = attributes;
    hdr->owner = owner;
    hdr->flags = 0;
    hdr->growSize = growSize;
    if (pageAlignedSize == 0) {
        hdr->nextPage = kPageSize;          /* nextPage > lastPage: the range is empty */
        hdr->lastPage = 0;
    } else {
        hdr->nextPage = pageAlignedStart;
        hdr->lastPage = pageAlignedStart + pageAlignedSize - kPageSize;
    }
    hdr->freeList = 0;
    hdr->initialSize = pageAlignedSize;
    hdr->maximumSize = inMaximumSize;
    if (args == 0 && (attributes & kPageAttr_Sparse) && size != 0) {
        hdr->flags |= kFlag_SparseAreaAttached;
        hdr->sparseBase = pageAlignedStart;
        hdr->sparseArea = area;
        /* DEVIATION: the area spans [areaStart, areaStart + inMaximumSize), but the records at its front
         * (parent == 0) and page alignment move the first page up. Counting the full inMaximumSize from
         * sparseBase let Grow page in addresses past the end of the area; bound it to what is left. */
        ByteCount frontBytes = (ByteCount)(pageAlignedStart - areaStart);
        hdr->sparseSize = (inMaximumSize > frontBytes + pageAlignedSize) ? (inMaximumSize - frontBytes)
                                                                         : pageAlignedSize;
        hdr->sparseUsed = pageAlignedSize;
    }
    hdr->freeCount = 0;
    hdr->allocatedCount = 0;
    *outRef = ref;
    return err;
}

/* +0x1A50. Reserve the rest of maximumSize as one sparse area; Grow pages it in. */
OSStatus PageAllocator_AttachSparseArea(PageAllocatorRef *ref)
{
    PA_ASSERT(ref->magic == kPageAllocatorRefMagic, "pageAllocatorRef->magic == 'pgrf'", 0, 582);
    PageAllocatorHeader *hdr = ref->header;
    PA_ASSERT(hdr->magic == kPageAllocatorHeaderMagic, "pageAllocatorHeader->magic == 'pghr'", 0, 585);
    PA_ASSERT((hdr->flags & kFlag_SparseAreaAttached) == 0,
              "(pageAllocatorHeader->flags & kFlag_SparseAreaAttached) == 0", 0, 587);
    ByteCount reserve = hdr->maximumSize - hdr->initialSize;
    if ((hdr->attributes & kPageAttr_KernelProcess) && hdr->owner == 0) {
        hdr->owner = CurrentKernelProcessID();
    }
    LogicalAddress base = 0;
    AreaID area = 0;
    OSStatus err = CreateAreaLocal(ref, hdr->owner, hdr->attributes, 0, reserve, &base, &area);
    if (err != noErr) {
        PA_ASSERT(false, "err == noErr", kExit, 596);
        return err;
    }
    hdr->flags |= kFlag_SparseAreaAttached;
    hdr->sparseBase = (uint32_t)(uintptr_t)base;
    hdr->sparseArea = area;
    hdr->sparseSize = reserve;
    hdr->sparseUsed = 0;
    return noErr;
}

/* +0x0278. Give the allocator a new current range of up to growSize bytes. */
static OSStatus Grow(PageAllocatorRef *ref, ByteCount growSize)
{
    OSStatus err = noErr;
    uint32_t start = 0;
    ByteCount bytes = 0;

    PA_ASSERT(ref->magic == kPageAllocatorRefMagic, "pageAllocatorRef->magic == 'pgrf'", 0, 223);
    PageAllocatorHeader *hdr = ref->header;
    PA_ASSERT(hdr->magic == kPageAllocatorHeaderMagic, "pageAllocatorHeader->magic == 'pghr'", 0, 226);
    PA_ASSERT((growSize & kPageMask) == 0, "(growSize & ((1 << (12)) - 1)) == 0", 0, 228);
    PA_ASSERT(growSize > 0, "growSize > 0", 0, 229);

    if ((hdr->attributes & kPageAttr_Sparse) == 0) {
        /* D11E4 does not add the new area to initialSize, so every Grow sees the same remaining bytes. */
        ByteCount bytesRemaining = hdr->maximumSize - hdr->initialSize;
        if (bytesRemaining == 0) {
            PA_ASSERT(false, "bytesRemaining > 0", kExit, 271);
            return kMemFullErr;
        }
        bytes = (growSize < bytesRemaining) ? growSize : bytesRemaining;
        LogicalAddress base = 0;
        AreaID area = 0;
        err = CreateAreaLocal(ref, hdr->owner, hdr->attributes, bytes, bytes, &base, &area);
        if (err != noErr) {
            PA_ASSERT(false, "err == noErr", kExit, 276);
            return err;
        }
        start = (uint32_t)(uintptr_t)base;
    } else {
        if ((hdr->flags & kFlag_SparseAreaAttached) == 0) {
            err = PageAllocator_AttachSparseArea(ref);
            if (err != noErr) {
                PA_ASSERT(false, "err == noErr", kExit, 235);
                return err;
            }
        }
        PA_ASSERT(hdr->flags & kFlag_SparseAreaAttached,
                  "pageAllocatorHeader->flags & kFlag_SparseAreaAttached", 0, 238);
        uint32_t used = hdr->sparseUsed;
        ByteCount bytesRemaining = hdr->sparseSize - used;
        (void)CurrentAddressSpaceID();          /* D11E4 reads it here; PageInRange reads it again */
        if (bytesRemaining == 0) {
            PA_ASSERT(false, "bytesRemaining > 0", kExit, 245);
            return kMemFullErr;
        }
        bytes = (bytesRemaining < growSize) ? bytesRemaining : growSize;
        PA_ASSERT((bytes & kPageMask) == 0, "(size & ((1 << (12)) - 1)) == 0", 0, 248);
        if (!CompareAndSwapAligned(used, used + bytes, &hdr->sparseUsed)) {
            return noErr;                       /* another caller grew it; NewFixed tries again */
        }
        start = hdr->sparseBase + used;
        PA_ASSERT((start & kPageMask) == 0, "((UInt32) start & ((1 << (12)) - 1)) == 0", 0, 254);
        err = PageInRange(ref, (LogicalAddress)(uintptr_t)start, bytes, 257);
        if (err != noErr) {
            PA_ASSERT(false, "err == noErr", kExit, 262);
            return err;
        }
    }
    PA_ASSERT((start & kPageMask) == 0, "((ByteCount) start & ((1 << (12)) - 1)) == 0", 0, 280);
    hdr->nextPage = start;
    hdr->lastPage = start + bytes - kPageSize;
    return err;
}

/* +0x0EBC. */
OSStatus PageAllocator_Clone(uint32_t unused1, uint32_t unused2, PageAllocatorRef *ref, PageAllocatorRef **outRef)
{
    (void)unused1;
    (void)unused2;
    PA_ASSERT(ref->magic == kPageAllocatorRefMagic, "pageAllocatorRef->magic == 'pgrf'", 0, 404);
    *outRef = ref;
    return noErr;
}

/* +0x103C. Areas made by Grow (non-sparse) are not deleted, as in D11E4. */
OSStatus PageAllocator_Destroy(PageAllocatorRef *ref)
{
    OSStatus err = noErr;
    LogicalAddress refPtr = ref;
    PA_ASSERT(ref->magic == kPageAllocatorRefMagic, "pageAllocatorRef->magic == 'pgrf'", 0, 430);
    LogicalAddress hdrPtr = ref->header;
    PageAllocatorHeader *hdr = ref->header;
    PA_ASSERT(hdr->magic == kPageAllocatorHeaderMagic, "pageAllocatorHeader->magic == 'pghr'", 0, 433);
    /* DEVIATION: D11E4 reads hdr->parent after DeleteArea. With parent == 0 the header lies at the front of the
     * sparse area, so that read is of memory that is gone; it is read here, before the area is deleted. */
    MemAllocatorRef parent = hdr->parent;
    if (hdr->flags & kFlag_SparseAreaAttached) {
        err = DeleteArea(hdr->sparseArea);
        if (err != noErr) {
            PA_ASSERT(false, "err == noErr", kExit, 437);
            return err;
        }
    }
    if (parent != 0) {
        err = MemDisposeFixed(parent, sizeof(PageAllocatorRef), &refPtr);
        if (err != noErr) {
            PA_ASSERT(false, "err == noErr", kExit, 443);
            return err;
        }
        err = MemDisposeFixed(parent, sizeof(PageAllocatorHeader), &hdrPtr);
        if (err != noErr) {
            PA_ASSERT(false, "err == noErr", kExit, 446);
        }
    }
    return err;
}

static void CheckLevel(const PageAllocatorHeader *hdr, int32_t line)
{
    if ((hdr->attributes & kMemAllocatorAttribute_UsedAtSIH) == 0 &&
        CurrentExecutionLevel() >= kD11E4SIHAcceptFunctionLevel) {
        PA_ASSERT(false, "(pageAllocatorHeader->attributes & kMemAllocatorAttribute_UsedAtSIH) || "
                         "(CurrentExecutionLevel() < kSIHAcceptFunctionLevel)", 0, line);
    }
}

/* +0x1288. One page per call. */
OSStatus PageAllocator_NewFixed(PageAllocatorRef *ref, ByteCount inSize, LogicalAddress *outPage)
{
    OSStatus err = noErr;
    uint32_t page = 0;
    PA_ASSERT(ref->magic == kPageAllocatorRefMagic, "pageAllocatorRef->magic == 'pgrf'", 0, 467);
    PageAllocatorHeader *hdr = ref->header;
    PA_ASSERT(hdr->magic == kPageAllocatorHeaderMagic, "pageAllocatorHeader->magic == 'pghr'", 0, 470);
    PA_ASSERT(inSize == kPageSize, "inSize == (1 << (12))", 0, 472);
    CheckLevel(hdr, 473);

    for (;;) {
        if (hdr->freeList != 0) {
            FreePageNode *node = PopListElementAtomic(&hdr->freeList, 0);
            if (node != 0) {
                PA_ASSERT(node->magic == kFreePageMagic, "page->magic == 'frpg'", 0, 482);
                page = (uint32_t)(uintptr_t)node;
                PA_ASSERT((page & kPageMask) == 0, "((UInt32) page & ((1 << (12)) - 1)) == 0", 0, 483);
                DecrementAtomicAligned(&hdr->freeCount);
                break;
            }
        }
        bool claimed = false;
        while (hdr->nextPage <= hdr->lastPage) {
            page = hdr->nextPage;
            PA_ASSERT((page & kPageMask) == 0, "((UInt32) page & ((1 << (12)) - 1)) == 0", 0, 493);
            if (CompareAndSwapAligned(page, page + kPageSize, &hdr->nextPage)) {
                claimed = true;
                break;
            }
        }
        if (claimed) {
            break;
        }
        err = Grow(ref, hdr->growSize);
        if (err != noErr) {
            PA_ASSERT(false, "err == noErr", kExit, 501);
            *outPage = 0;
            return err;
        }
    }
    PA_ASSERT((page & kPageMask) == 0, "((UInt32) page & ((1 << (12)) - 1)) == 0", 0, 507);
    IncrementAtomicAligned(&hdr->allocatedCount);
    *outPage = (LogicalAddress)(uintptr_t)page;
    return noErr;
}

/* +0x1708. Pages are always page-aligned, so this is NewFixed. */
OSStatus PageAllocator_NewFixedAligned(PageAllocatorRef *ref, ByteCount inSize, uint32_t inAlignment,
                                       LogicalAddress *outPage)
{
    PA_ASSERT(inSize == kPageSize, "inSize == (1 << (12))", 0, 528);
    PA_ASSERT(inAlignment == kPageSizeShift, "inAlignment == (12)", 0, 529);
    return PageAllocator_NewFixed(ref, inSize, outPage);
}

/* +0x1800. */
OSStatus PageAllocator_DisposeFixed(PageAllocatorRef *ref, ByteCount inSize, LogicalAddress page)
{
    PA_ASSERT(ref->magic == kPageAllocatorRefMagic, "pageAllocatorRef->magic == 'pgrf'", 0, 547);
    PageAllocatorHeader *hdr = ref->header;
    PA_ASSERT(hdr->magic == kPageAllocatorHeaderMagic, "pageAllocatorHeader->magic == 'pghr'", 0, 550);
    PA_ASSERT(inSize == kPageSize, "inSize == (1 << (12))", 0, 552);
    CheckLevel(hdr, 553);
    DecrementAtomicAligned(&hdr->allocatedCount);
    ((FreePageNode *)page)->magic = kFreePageMagic;
    PushListElementAtomic(&hdr->freeList, page, 0);
    IncrementAtomicAligned(&hdr->freeCount);
    return noErr;
}

/* +0x1CA4. printProc is a printf-like procedure (transition vector) supplied by MemAllocators. */
OSStatus PageAllocator_Dump(PageAllocatorRef *ref, CFMTransitionVector printProc)
{
    PA_ASSERT(ref->magic == kPageAllocatorRefMagic, "pageAllocatorRef->magic == 'pgrf'", 0, 618);
    PageAllocatorHeader *hdr = ref->header;
    PA_ASSERT(hdr->magic == kPageAllocatorHeaderMagic, "pageAllocatorHeader->magic == 'pghr'", 0, 621);
    PA_CallTVector(printProc, (uint32_t)(uintptr_t)"PageAllocator %lx header at %lx",
                   (uint32_t)(uintptr_t)ref, (uint32_t)(uintptr_t)hdr, 0);
    PA_CallTVector(printProc, (uint32_t)(uintptr_t)"    Number of pages allocated = %ld",
                   (uint32_t)hdr->allocatedCount, 0, 0);
    PA_CallTVector(printProc, (uint32_t)(uintptr_t)"    Number of pages on free list = %ld",
                   (uint32_t)hdr->freeCount, 0, 0);
    return noErr;
}

/* Exact 64-byte (16-word) MemAllocatorPlugInExports table, as in the pristine data section. */
const PageAllocatorPlugInExports PageAllocatorExports = {
    kPageAllocatorPlugInType,      /* +0x00 */
    0,                             /* +0x04 */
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
