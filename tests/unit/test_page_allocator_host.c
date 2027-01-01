/*
 * test_page_allocator_host.c
 * Host unit test for source/copland/kernel/page_allocator.c (review A1-08, findings 1-3).
 * The allocator is compiled as is; the kernel calls it imports are stubbed below, and pages come from
 * mmap(MAP_32BIT) because the allocator keeps page addresses in 32-bit fields. Skipped (exit 0) where
 * MAP_32BIT is not available (not Linux).
 */
#include "page_allocator.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__linux__)
#include <sys/mman.h>
#endif

#define CHECK(cond)                                                                    \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            fprintf(stderr, "CHECK FAILED (%s:%d): %s\n", __FILE__, __LINE__, #cond);  \
            return 1;                                                                  \
        }                                                                              \
    } while (0)

#if defined(__linux__) && defined(MAP_32BIT)

/* ---- stubs for the kernel/MemAllocators/Debugger imports ---------------------------------------- */
CFMTransitionVector xKernelControlPagingForRange = 0;
static int gAsserts = 0;
static int gAreasMade = 0;
static int gAreasDeleted = 0;
static int gParentLive = 0;          /* MemNewFixed minus MemDisposeFixed */
static int gParentFailAt = 0;        /* fail the Nth MemNewFixed call (1-based); 0 = never */
static int gParentCalls = 0;
static OSStatus gPagingResult = noErr;

AddressSpaceID  CurrentAddressSpaceID(void) { return 1u; }
KernelProcessID CurrentKernelProcessID(void) { return 1u; }
uint32_t        CurrentExecutionLevel(void) { return 0u; }
OSStatus ControlPagingForRange(AddressSpaceID s, LogicalAddress a, ByteCount l, OptionBits op)
{
    (void)s; (void)a; (void)l; (void)op;
    return gPagingResult;
}
OSStatus CreateArea(KernelProcessID owner, uint32_t a1, uint32_t a2, ByteCount size, uint32_t ua,
                    uint32_t pa, ByteCount alignment, OptionBits options, LogicalAddress *outBase,
                    AreaID *outArea)
{
    (void)owner; (void)a1; (void)a2; (void)ua; (void)pa; (void)alignment; (void)options;
    void *p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    if (p == MAP_FAILED) {
        return kMemFullErr;
    }
    *outBase = p;
    *outArea = (AreaID)(++gAreasMade);
    return noErr;
}
OSStatus DeleteArea(AreaID area) { (void)area; gAreasDeleted++; return noErr; }
void *PopListElementAtomic(void *volatile *list, ByteCount off)
{
    void *node = *list;
    (void)off;
    if (node != 0) {
        *list = *(void **)node;
    }
    return node;
}
void PushListElementAtomic(void *volatile *list, void *element, ByteCount off)
{
    (void)off;
    *(void **)element = *list;
    *list = element;
}
int32_t IncrementAtomicAligned(volatile int32_t *v) { return (*v)++; }
int32_t DecrementAtomicAligned(volatile int32_t *v) { return (*v)--; }
bool CompareAndSwapAligned(uint32_t o, uint32_t n, volatile uint32_t *addr)
{
    if (*addr != o) {
        return false;
    }
    *addr = n;
    return true;
}
OSStatus MemNewFixed(MemAllocatorRef allocator, ByteCount size, LogicalAddress *out)
{
    (void)allocator;
    gParentCalls++;
    if (gParentFailAt != 0 && gParentCalls == gParentFailAt) {
        return kMemFullErr;
    }
    *out = calloc(1, size);
    gParentLive++;
    return *out ? noErr : kMemFullErr;
}
OSStatus MemDisposeFixed(MemAllocatorRef allocator, ByteCount size, LogicalAddress *p)
{
    (void)allocator; (void)size;
    free(*p);
    gParentLive--;
    return noErr;
}
void DebugAssert(uint32_t c, uint32_t o, const char *a, const char *l, const char *e, const char *f,
                 int32_t line, uint32_t v)
{
    (void)c; (void)o; (void)a; (void)l; (void)e; (void)f; (void)line; (void)v;
    gAsserts++;
}
void SerialPutStr(const char *msg) { (void)msg; }
OSStatus PA_CallTVector(CFMTransitionVector tv, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    (void)tv; (void)a; (void)b; (void)c; (void)d;
    return noErr;
}

static void *map32(size_t bytes)
{
    void *p = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
    return p == MAP_FAILED ? NULL : p;
}

int main(void)
{
    /* ---- Finding 1: popping an empty free list must not underflow any count -------------------- */
    {
        PageAllocatorStaticStorage st;
        PageAllocatorRef *ref = 0;
        LogicalAddress pages[8];
        int n = 0;
        st.staticStorage = map32(4u * kPageSize);
        st.staticStorageSize = 4u * kPageSize;
        CHECK(st.staticStorage != NULL);
        CHECK(PageAllocator_Create(0, 0, 0, 0, 0, 0, &st, &ref) == noErr);
        CHECK(ref->header->freeList == 0 && ref->header->freeCount == 0);
        for (;;) {
            LogicalAddress p = 0;
            if (PageAllocator_NewFixed(ref, kPageSize, &p) != noErr) {
                CHECK(p == 0);
                break;
            }
            CHECK(n < 8);
            pages[n++] = p;
            CHECK(ref->header->freeCount == 0);          /* never popped from the (empty) list */
        }
        CHECK(n >= 1 && ref->header->allocatedCount == n);
        CHECK(ref->header->freeCount >= 0 && ref->header->allocatedCount >= 0);
        /* Dispose then reuse: free list pops exactly what was pushed, counts return to zero. */
        CHECK(PageAllocator_DisposeFixed(ref, kPageSize, pages[0]) == noErr);
        CHECK(ref->header->freeCount == 1 && ref->header->allocatedCount == n - 1);
        {
            LogicalAddress again = 0;
            CHECK(PageAllocator_NewFixed(ref, kPageSize, &again) == noErr && again == pages[0]);
            CHECK(ref->header->freeCount == 0 && ref->header->allocatedCount == n);
        }
        CHECK(PageAllocator_Destroy(ref) == noErr);
    }

    /* ---- Finding 2: a failed Create gives back the header (and the area) it already took ------- */
    {
        PageAllocatorRef *ref = 0;
        int areasBefore = gAreasDeleted;
        gParentLive = 0;
        gParentCalls = 0;
        gParentFailAt = 2;                                /* header allocates, ref fails */
        CHECK(PageAllocator_Create((MemAllocatorRef)&gParentLive, 0, 0, 0, 0, 0, 0, &ref) == kMemFullErr);
        CHECK(gParentLive == 0);                          /* header disposed: nothing leaked */
        gParentCalls = 0;
        gParentFailAt = 2;
        CHECK(PageAllocator_Create((MemAllocatorRef)&gParentLive, 0, 0, 2u * kPageSize, 2u * kPageSize, 0, 0,
                                   &ref) == kMemFullErr);
        CHECK(gParentLive == 0);
        CHECK(gAreasDeleted == areasBefore + 1);          /* the area made for the first range is deleted */
        gParentFailAt = 1;                                /* header itself fails: only the area to undo */
        gParentCalls = 0;
        CHECK(PageAllocator_Create((MemAllocatorRef)&gParentLive, 0, 0, 2u * kPageSize, 2u * kPageSize, 0, 0,
                                   &ref) == kMemFullErr);
        CHECK(gParentLive == 0 && gAreasDeleted == areasBefore + 2);
        gParentFailAt = 0;
    }

    /* ---- a failed page-in of a sparse area deletes the area (Create and AttachSparseArea) ----- */
    {
        PageAllocatorRef *ref = 0;
        PageAllocatorStaticStorage st;
        int live = gAreasMade - gAreasDeleted;
        gPagingResult = kMemFullErr;
        CHECK(PageAllocator_Create(0, kPageAttr_Sparse, 0, 2u * kPageSize, 8u * kPageSize, kPageSize, 0, &ref) ==
              kMemFullErr);
        CHECK(gAreasMade - gAreasDeleted == live);
        st.staticStorage = map32(kPageSize);
        st.staticStorageSize = kPageSize;
        CHECK(st.staticStorage != NULL);
        CHECK(PageAllocator_Create(0, kPageAttr_Sparse, 0, 0, 4u * kPageSize, kPageSize, &st, &ref) == noErr);
        CHECK(PageAllocator_AttachSparseArea(ref) == kMemFullErr);
        CHECK(gAreasMade - gAreasDeleted == live);
        CHECK((ref->header->flags & kFlag_SparseAreaAttached) == 0);
        gPagingResult = noErr;
        CHECK(PageAllocator_Destroy(ref) == noErr);
    }

    /* ---- Finding 3: sparseUsed/sparseSize keep Grow inside the sparse area --------------------- */
    {
        PageAllocatorRef *ref = 0;
        const ByteCount maxSize = 8u * kPageSize;
        int n = 0;
        uint32_t lowest = 0xFFFFFFFFu, highest = 0;
        CHECK(PageAllocator_Create(0, kPageAttr_Sparse, 0, 2u * kPageSize, maxSize, kPageSize, 0, &ref) == noErr);
        PageAllocatorHeader *hdr = ref->header;
        uint32_t areaStart = (uint32_t)(uintptr_t)hdr;    /* records sit at the front of the area */
        CHECK((hdr->flags & kFlag_SparseAreaAttached) != 0);
        CHECK(hdr->sparseBase + hdr->sparseSize <= areaStart + maxSize);   /* the bound itself */
        CHECK(hdr->sparseUsed == hdr->initialSize);
        for (;;) {
            LogicalAddress p = 0;
            if (PageAllocator_NewFixed(ref, kPageSize, &p) != noErr) {
                break;
            }
            uint32_t a = (uint32_t)(uintptr_t)p;
            if (a < lowest) lowest = a;
            if (a > highest) highest = a;
            n++;
            CHECK(n <= 16);
        }
        CHECK(highest + kPageSize <= areaStart + maxSize);                 /* no page past the area's end */
        CHECK(lowest >= areaStart + kPageSize);
        CHECK(n == 7);                                    /* 8 pages minus the one holding the records */
        CHECK(hdr->sparseUsed <= hdr->sparseSize);
        CHECK(PageAllocator_Destroy(ref) == noErr);
    }

    (void)gAsserts;                                       /* exhaustion asserts are expected */
    printf("[HOST UNIT TEST PASS] PageAllocator (free-list pop, Create failure cleanup, sparse bounds)\n");
    return 0;
}

#else
int main(void)
{
    printf("[HOST UNIT TEST SKIP] PageAllocator: needs Linux mmap(MAP_32BIT)\n");
    return 0;
}
#endif
