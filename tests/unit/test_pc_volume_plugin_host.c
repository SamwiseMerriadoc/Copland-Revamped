/*
 * Host test of the Block Storage side of "PC disks and CDs": BSPCPar's volume mark, BSPCVolPar and
 * BSPCVolStore (source/copland/drivers), compiled as they are against a made-up Block Storage and kernel, on
 * the images of tools/host/mkpcdisk and with the real reader core.
 *
 * The plug-in's task is run by the test: a WaitOnKernelQueue on an empty queue of work leaves it (longjmp),
 * and Cleanup's wait for it runs it. No threads: "two clients at once" is two requests that wait together.
 *
 * What matters: no write reaches the disk (no write call of Block Storage exists here, so a reference to one
 * would not link), every tracked request is completed exactly once, and nothing is left allocated.
 *
 * argv[1], when given: the directory with the built BSPCVolPar.pef and BSPCVolStore.pef, whose imports are
 * checked.
 */
#ifdef _MSC_VER
/* function address as data pointer */
#pragma warning(disable : 4054 4055 4152 4611)
#endif
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coplandhost/buf.h"
#include "pc_volume_test_dev.h"

#define TheDriverDescription TheParDescription
#define BlockStoragePartitioningPIOps TheParOps
#include "../../source/copland/drivers/bs_pc_par.c"
#undef TheDriverDescription
#undef BlockStoragePartitioningPIOps
#define TheDriverDescription TheSubDescription
#define BlockStorageMappingPIOps TheSubOps
#include "../../source/copland/drivers/bs_pc_substore.c"
#undef TheDriverDescription
#undef BlockStorageMappingPIOps
#define TheDriverDescription TheVolParDescription
#define BlockStoragePartitioningPIOps TheVolParOps
#include "../../source/copland/drivers/bs_pcvol_par.c"
#undef TheDriverDescription
#undef BlockStoragePartitioningPIOps
#include "../../source/copland/drivers/bs_pcvol.c"
#include "../../tools/host/mkpcdisk/pcdisk.h"
#include "../../tools/host/mkpcdisk/pcfs_sample.h"

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

/* ---- the disk -------------------------------------------------------------------------------------- */
enum { CONNECTION = 77 };
static uint8_t *gDisk;
static uint64_t gDiskBytes;
static uint32_t gBlockSize = 512;
static uint32_t gReads, gReadFailAt; /* 0: never; n: the n-th read and all after it fail */
static int gPulled;
static void (*gOnRead)(void);

BSOSStatus BSStoreConnRead(uint32_t connection, uint32_t hi, uint32_t lo, uint32_t bytes, void *buffer)
{
    uint64_t at = ((uint64_t)hi << 32) | lo;

    CHECK(connection == CONNECTION && bytes != 0 && (bytes % gBlockSize) == 0u && (at % gBlockSize) == 0u);
    gReads++;
    if (gOnRead != NULL)
        gOnRead();
    if (gPulled || (gReadFailAt != 0 && gReads >= gReadFailAt) || at + bytes > gDiskBytes)
        return -36;
    memcpy(buffer, gDisk + at, bytes);
    return 0;
}

static void be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

BSOSStatus BSStoreConnGetInfo(uint32_t connection, void *info)
{
    uint8_t *i = (uint8_t *)info;

    CHECK(connection == CONNECTION);
    be32(i + 0x0C, (uint32_t)(gDiskBytes >> 32));
    be32(i + 0x10, (uint32_t)gDiskBytes);
    be32(i + 0x18, gBlockSize);
    return 0;
}

/* ---- memory and locks ------------------------------------------------------------------------------ */
static int gAlloc, gAllocFailAt, gAllocCount;

static void *take(uint32_t n)
{
    gAllocCount++;
    if (gAllocFailAt != 0 && gAllocCount >= gAllocFailAt)
        return NULL;
    gAlloc++;
    return calloc(1, n != 0 ? n : 1u);
}
void *PoolAllocateDefault(uint32_t n, uint8_t clear) { (void)clear; return take(n); }
void *PoolAllocateResident(uint32_t n, uint8_t clear) { (void)clear; return take(n); }
BSOSStatus PoolDeallocate(void *p)
{
    gAlloc--;
    free(p);
    return 0;
}

static int gLocks, gHeld;
OSStatus CreateLock(Lock *l, uint32_t options) { (void)l; (void)options; gLocks++; return 0; }
OSStatus DeleteLock(Lock *l) { (void)l; gLocks--; return 0; }
OSStatus BeginLockedSection(Lock *l) { (void)l; CHECK(gHeld == 0); gHeld++; return 0; }
OSStatus EndLockedSection(Lock *l) { (void)l; CHECK(gHeld == 1); gHeld--; return 0; }

/* ---- kernel queues and the task -------------------------------------------------------------------- */
enum { QUEUES = 16, DEPTH = 256, CLIENT_A = 100, CLIENT_B = 101 };

typedef struct {
    int used, head, n;
    void *m[DEPTH][3];
} Queue;

static Queue gQueue[QUEUES];
static int gQueueFail;

typedef struct {
    int done;
    int32_t status;
    uint32_t queue;
    int order; /* which completion it was: 1 for the first */
} Request; /* what a client's BSIORequestBlock stands for */

static int gCompletions;

OSStatus CreateKernelQueue(uint32_t options, uint32_t *queue)
{
    uint32_t i;

    (void)options;
    if (gQueueFail)
        return -1;
    for (i = 1; i < QUEUES; i++) {
        if (!gQueue[i].used) {
            memset(&gQueue[i], 0, sizeof gQueue[i]);
            gQueue[i].used = 1;
            *queue = i;
            return 0;
        }
    }
    return -1;
}

OSStatus DeleteKernelQueue(uint32_t queue)
{
    CHECK(queue < QUEUES && gQueue[queue].used);
    gQueue[queue].used = 0;
    return 0;
}

static int gNotifyWorkFails;

OSStatus NotifyKernelQueue(uint32_t queue, void *p1, void *p2, void *p3)
{
    Queue *q;
    int at;

    if (queue == CLIENT_A || queue == CLIENT_B) { /* a completion */
        Request *r = (Request *)p1;
        CHECK(r->queue == queue && r->done == 0);
        r->done = 1;
        r->status = (int32_t)(uintptr_t)p3;
        r->order = ++gCompletions;
        return 0;
    }
    CHECK(queue < QUEUES && gQueue[queue].used);
    if (gNotifyWorkFails)
        return -1;
    q = &gQueue[queue];
    CHECK(q->n < DEPTH);
    at = (q->head + q->n++) % DEPTH;
    q->m[at][0] = p1;
    q->m[at][1] = p2;
    q->m[at][2] = p3;
    return 0;
}

static const void *gEntry;
static void *gEntryArg;
static int gTaskFails, gTaskHung, gTaskRunning;
static uint32_t gWorkQueue;
static jmp_buf gBlocked;

static void run_task(void)
{
    if (gEntry == NULL || gTaskHung || gTaskRunning)
        return;
    gTaskRunning = 1;
    if (setjmp(gBlocked) == 0) {
        ((void (*)(void *))(uintptr_t)gEntry)(gEntryArg);
        gEntry = NULL; /* it returned: the task is gone */
    }
    gTaskRunning = 0;
}

OSStatus CreateTask(uint32_t name, uint32_t process, const void *entry, void *parameter, void *stackBase,
                    uint32_t stackSize, void *notification, uint32_t options, uint32_t *task)
{
    (void)name; (void)stackBase; (void)notification; (void)options;
    CHECK(process == 9u && stackSize >= 0x4000u);
    if (gTaskFails)
        return -1;
    gEntry = entry;
    gEntryArg = parameter;
    gWorkQueue = ((PVPrivate *)parameter)->work;
    *task = 5;
    return 0;
}
uint32_t CurrentKernelProcessID(void) { return 9u; }

OSStatus WaitOnKernelQueue(uint32_t queue, void **p1, void **p2, void **p3, int32_t duration)
{
    Queue *q = &gQueue[queue];

    (void)duration;
    CHECK(queue < QUEUES && q->used);
    if (q->n == 0) {
        if (queue == gWorkQueue && gTaskRunning)
            longjmp(gBlocked, 1);
        run_task(); /* Cleanup waits for the task */
        if (q->n == 0)
            return -30000; /* timed out */
    }
    *p1 = q->m[q->head][0];
    *p2 = q->m[q->head][1];
    *p3 = q->m[q->head][2];
    q->head = (q->head + 1) % DEPTH;
    q->n--;
    return 0;
}

/* ---- the Store calls ------------------------------------------------------------------------------- */
static void *gPPrivate, *gMPrivate;
static uint32_t gNumPartitions, gNumComponents = 1;
static BSStoreMPIComponent gComponent;
static char gParent, gStore;
static int gTrackFails;

#define PARENT ((BSStore *)(void *)&gParent)
#define STORE ((BSStore *)(void *)&gStore)

uint32_t BSStoreGetPPIConnection(BSStore *s) { CHECK(s == PARENT); return CONNECTION; }
void BSStoreSetNumPartitions(BSStore *s, uint32_t n) { CHECK(s == PARENT); gNumPartitions = n; }
void BSSetPartitioningPIPrivateData(BSStore *s, void *p) { (void)s; gPPrivate = p; }
void *BSGetPartitioningPIPrivateData(BSStore *s) { (void)s; return gPPrivate; }
void BSSetMappingPIPrivateData(BSStore *s, void *p) { (void)s; gMPrivate = p; }
void *BSGetMappingPIPrivateData(BSStore *s) { (void)s; return gMPrivate; }
uint32_t BSStoreGetNumComponents(BSStore *s) { (void)s; return gNumComponents; }
static uint8_t gParentEjectable = 1;
static int gParentInfoFails;
BSOSStatus BSStoreGetMPIInfo(BSStore *s, BSStoreMPIInfo *info)
{
    CHECK(s == PARENT);
    if (gParentInfoFails)
        return -36;
    memset(info, 0xA5, sizeof *info); /* all of it is the parent's: none of it may stay */
    info->isEjectable = gParentEjectable;
    return 0;
}
BSOSStatus BSStoreGetComponent(BSStore *s, uint32_t n, BSStoreMPIComponent *c)
{
    (void)s;
    CHECK(n == 0u);
    *c = gComponent;
    return 0;
}
BSOSStatus BSTrackOtherFamilyRequest(BSStore *s, BSIORequestBlock *request, void *privateData,
                                     BSKernelNotification *notify)
{
    Request *r = (Request *)(void *)request;

    (void)privateData;
    CHECK(s == STORE && r != NULL);
    if (gTrackFails)
        return kBSErrNoMemory;
    notify->kernelQueue = r->queue;
    notify->queueP1 = r;
    return 0;
}
/* BSPCSubStore is compiled in for its Examine only */
BSOSStatus BSBlockListDescriptorCheckBounds(void *d, uint32_t hi, uint32_t lo) { (void)d; (void)hi; (void)lo; return 1; }
BSOSStatus BSBlockListAddSimpleDescriptor(void *d, uint32_t a, uint32_t b, uint32_t c, uint32_t e, void **o)
{
    (void)d; (void)a; (void)b; (void)c; (void)e; (void)o;
    return 1;
}
BSOSStatus BSBlockListDescriptorDelete(void *d) { (void)d; return 0; }
BSIOStatus BSStoreRW(BSStore *s, void *b, void *m, BSIORequestBlock *p, void *priv, uint32_t o, BSErrorList **e)
{
    (void)s; (void)b; (void)m; (void)p; (void)priv; (void)o; (void)e;
    gFailures++; /* never called here */
    return kBSPCStatusError;
}

/* ---- a client's buffers ---------------------------------------------------------------------------- */
typedef struct {
    uint64_t at[4];
    uint32_t len[4];
    uint32_t n, next;
} Blocks;

typedef struct {
    uint8_t *p;
    size_t at, cap;
} Memory;

BSOSStatus BSBlockListDescriptorGetExtent(void *descriptor, uint32_t requested, BSUInt64 *start, uint32_t *len)
{
    Blocks *b = (Blocks *)descriptor;

    CHECK(requested == 0u);
    if (b->next >= b->n)
        return -1;
    start->hi = (uint32_t)(b->at[b->next] >> 32);
    start->lo = (uint32_t)b->at[b->next];
    *len = b->len[b->next];
    b->next++;
    return 0;
}

OSStatus MemListDescriptorDataCopyFromMemory(const void *src, void *descriptor, uint32_t bytes)
{
    Memory *m = (Memory *)descriptor;

    CHECK(m->at + bytes <= m->cap);
    if (m->at + bytes > m->cap)
        return -1;
    memcpy(m->p + m->at, src, bytes);
    m->at += bytes;
    return 0;
}

/* One read of one client: `count` sectors at `sector`. */
typedef struct {
    Request request;
    Blocks blocks;
    Memory memory;
    BSErrorList *errors;
    BSIOStatus result;
} Client;

static void ask(Client *c, uint32_t queue, uint32_t sector, uint32_t count, uint32_t options)
{
    memset(c, 0, sizeof *c);
    c->request.queue = queue;
    c->blocks.n = 1;
    c->blocks.at[0] = (uint64_t)sector * 512u;
    c->blocks.len[0] = count * 512u;
    c->memory.cap = (size_t)count * 512u;
    c->memory.p = (uint8_t *)calloc(count != 0 ? count : 1u, 512u);
    c->result = PVIO(STORE, &c->blocks, &c->memory, &c->request, options, &c->errors);
}

static void drop(Client *c)
{
    free(c->memory.p);
    if (c->errors != NULL)
        PoolDeallocate(c->errors);
    c->errors = NULL;
}

/* What the server does when a completion arrives. */
static uint32_t finish(Client *c)
{
    BSErrorList *out = NULL;
    uint32_t r = (uint32_t)PVIOCompletion(STORE, NULL, NULL, c->request.status, &out);

    if (out != NULL) {
        CHECK(out->error == c->request.status);
        PoolDeallocate(out);
    }
    return r;
}

/* A read that goes through: pending, run, completed. Returns the completion's status. */
static int32_t read_now(uint32_t sector, uint32_t count, uint8_t *out)
{
    Client c;
    int32_t status;

    ask(&c, CLIENT_A, sector, count, 0);
    if (c.result != kBSIOStatusPending) {
        status = c.errors != NULL ? c.errors->error : -1;
        drop(&c);
        return status;
    }
    run_task();
    CHECK(c.request.done == 1);
    status = c.request.status;
    CHECK(finish(&c) == (status == 0 ? (uint32_t)kBSPCStatusDone : (uint32_t)kBSPCStatusError));
    if (status == 0) {
        CHECK(c.memory.at == c.memory.cap);
        if (out != NULL)
            memcpy(out, c.memory.p, c.memory.cap);
    }
    drop(&c);
    return status;
}

/* ---- images ---------------------------------------------------------------------------------------- */
static pfs_tree gTree;
static pfs_layout gLayout;
static uint8_t *gImage;

static void disk_is(const uint8_t *image, uint64_t bytes, uint32_t blockSize)
{
    memcpy(gDisk, image, (size_t)bytes);
    gDiskBytes = bytes;
    gBlockSize = blockSize;
    gReads = gReadFailAt = 0;
    gPulled = 0;
    gOnRead = NULL;
}

static uint32_t make(enum pfs_kind k)
{
    memset(gImage, 0, PFS_IMAGE_MAX);
    memset(&gLayout, 0, sizeof gLayout);
    pfs_sample(&gTree);
    return pfs_make(gImage, k, &gTree, &gLayout);
}

/* The mapping plug-in on a partition of `len` bytes at `start` of the disk. */
static void component(uint64_t start, uint64_t len, uint32_t blockSize)
{
    memset(&gComponent, 0, sizeof gComponent);
    gComponent.componentType = kBSComponentLogical;
    gComponent.srcStore = PARENT;
    gComponent.partitionInfo.start.hi = (uint32_t)(start >> 32);
    gComponent.partitionInfo.start.lo = (uint32_t)start;
    gComponent.partitionInfo.len.hi = (uint32_t)(len >> 32);
    gComponent.partitionInfo.len.lo = (uint32_t)len;
    bspcvol_mark(&gComponent.partitionInfo, blockSize);
}

static void unload(void)
{
    CHECK(PVCleanup(STORE) == 0 && gMPrivate == NULL);
    CHECK(gAlloc == 0 && gLocks == 0 && gHeld == 0 && gEntry == NULL);
}

/* The volume the core itself makes of the same bytes. */
static void *ref_alloc(void *ctx, uint32_t n) { (void)ctx; return malloc(n); }
static void ref_free(void *ctx, void *p) { (void)ctx; free(p); }

static uint8_t *reference(const uint8_t *image, uint32_t bytes, uint32_t blockSize, uint32_t *sectors)
{
    test_dev t;
    pcv_device dev;
    pcv_allocator al = { NULL, ref_alloc, ref_free };
    pcv_info info;
    pcv_volume *v = NULL;
    uint8_t *out;

    test_dev_init(&t, image, bytes, blockSize);
    test_device(&t, &dev);
    CHECK(pcv_mount(&dev, &al, NULL, &v) == PCV_OK);
    pcv_get_info(v, &info);
    out = (uint8_t *)malloc((size_t)info.sectors * 512u);
    CHECK(pcv_read(v, 0, info.sectors, out) == PCV_OK);
    pcv_unmount(v);
    *sectors = info.sectors;
    return out;
}

/* ---- the partitioning side ------------------------------------------------------------------------- */
static uint32_t examine_volume(void)
{
    uint32_t certainty = 99, reads = gReads;

    CHECK(VPExamine(CONNECTION, &certainty) == 0);
    CHECK(gReads - reads <= 2u);
    CHECK(gAlloc == 0);
    return certainty;
}

static void mac_disks_are_left_alone(void)
{
    static const enum PcdKind kinds[] = { PCD_HYBRID, PCD_HFS_BARE, PCD_EMPTY, PCD_MAC, PCD_MIX, PCD_GPT, PCD_FOUR };
    uint8_t *img = (uint8_t *)calloc(PCD_SECTORS, 512u);
    uint32_t i, n;

    for (i = 0; i < sizeof kinds / sizeof kinds[0]; i++) {
        pcd_build(img, kinds[i]);
        disk_is(img, (uint64_t)PCD_SECTORS * 512u, 512);
        CHECK(examine_volume() == 0);
    }
    /* each mark of the Mac's on top of a FAT boot sector: still the Mac's */
    n = make(PFS_FAT16);
    for (i = 0; i < 6; i++) {
        static const struct { uint32_t at; const char *tag; } marks[6] = {
            { 0, "ER" }, { 0, "LK" }, { 512, "PM" }, { 1024, "BD" }, { 1024, "H+" }, { 1024, "HX" } };
        disk_is(gImage, n, 512);
        memcpy(gDisk + marks[i].at, marks[i].tag, 2);
        CHECK(examine_volume() == 0);
    }
    n = make(PFS_ISO); /* a hybrid CD: the Apple map is BSAppleCDPar's */
    disk_is(gImage, n, 2048);
    gDisk[0] = 'E';
    gDisk[1] = 'R';
    CHECK(examine_volume() == 0);
    CHECK(gReads == 1);
    free(img);
}

static void unpartitioned(void)
{
    static const struct { enum pfs_kind k; uint32_t bs; } cases[] = {
        { PFS_FAT12, 512 }, { PFS_FAT16, 512 }, { PFS_FAT32, 512 },
        { PFS_ISO, 2048 }, { PFS_JOLIET, 2048 }, { PFS_JOLIET, 512 } };
    size_t i;

    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        uint32_t n = make(cases[i].k), reads, certainty = 0, sectors, confidence = 0;
        BSPartitionDescriptor d;
        BSStorePPIInfo ppi;
        
        uint8_t *want, *got;

        memset(&d, 0, sizeof d);
        disk_is(gImage, n, cases[i].bs);
        CHECK(VPExamine(CONNECTION, &certainty) == 0 && certainty == 1);
        reads = gReads;
        CHECK(reads <= 2u);
        CHECK(VPInit(PARENT) == 0 && gNumPartitions == 1);
        CHECK(gReads == reads); /* read once */
        CHECK(VPGetInfo(PARENT, &ppi) == 0 && ppi.numPartitions == 1);
        CHECK(VPGetEntry(PARENT, 1, &d) != 0);
        CHECK(VPGetEntry(PARENT, 0, &d) == 0);
        CHECK(d.start.lo == 0 && d.len.lo == n && (d.reserved2 & 0x0F) == 1 && d.isFilesystem == 0);
        CHECK(VPInitializeMap(PARENT) == -44 && VPSetEntry(PARENT, 0, &d) == -44);
        CHECK(VPCleanup(PARENT) == 0 && gPPrivate == NULL && gAlloc == 0);
        /* who takes the partition */
        CHECK(bspcvol_marked(&d) == cases[i].bs && bspc_marked(&d));
        memset(&gComponent, 0, sizeof gComponent);
        gComponent.componentType = kBSComponentLogical;
        gComponent.srcStore = PARENT;
        gComponent.partitionInfo = d;
        CHECK(PVExamine(STORE, &confidence) == 0 && confidence == 4);
        CHECK(BSPCSubExamine(STORE, &confidence) == 0 && confidence == 3);
        /* and the volume is the core's own */
        want = reference(gImage, n, cases[i].bs, &sectors);
        CHECK(PVInit(STORE) == 0);
        got = (uint8_t *)malloc((size_t)sectors * 512u);
        CHECK(gReads == reads); /* Init reads nothing */
        CHECK(read_now(0, sectors, got) == 0);
        CHECK(memcmp(got, want, (size_t)sectors * 512u) == 0);
        unload();
        CHECK(memcmp(gDisk, gImage, n) == 0);
        free(want);
        free(got);
    }
    /* an Init without its Examine reads for itself; the disk gone by then */
    {
        uint32_t n = make(PFS_FAT16);
        disk_is(gImage, n, 512);
        CHECK(VPInit(PARENT) == 0 && gReads >= 1u);
        CHECK(VPCleanup(PARENT) == 0);
        gPulled = 1;
        CHECK(VPInit(PARENT) != 0 && gPPrivate == NULL && gAlloc == 0);
        CHECK(examine_volume() == 0);
        disk_is(gImage, n, 512);
        gReadFailAt = 1;
        CHECK(examine_volume() == 0);
        disk_is(gImage, 1024, 512); /* smaller than the head */
        CHECK(examine_volume() == 0 && gReads == 0);
    }
}

/* A partition table with a FAT volume, an empty partition of a FAT type and a Linux one. */
static void partitioned(void)
{
    uint32_t n = make(PFS_FAT16), part = n / 512u, certainty = 0, reads, sectors, confidence, k;
    uint64_t total = (uint64_t)(63u + part + 2000u) * 512u;
    uint8_t *disk = (uint8_t *)calloc((size_t)total, 1), *want, got[512];
    BSPartitionDescriptor d;

    memset(&d, 0, sizeof d);
    pcd_entry(disk, 0, 0, 0x06, 63, part);
    pcd_entry(disk, 0, 1, 0x0B, 63 + part, 1000);
    pcd_entry(disk, 0, 2, 0x83, 63 + part + 1000, 1000);
    memcpy(disk + 63u * 512u, gImage, n);
    disk_is(disk, total, 512);
    CHECK(BSPCExamine(CONNECTION, &certainty) == 0 && certainty == 2);
    reads = gReads;
    CHECK(BSPCInit(PARENT) == 0 && gNumPartitions == 3);
    CHECK(gReads == reads); /* the table and the boot sectors once */
    CHECK(reads <= 6u);
    for (k = 1; k < 3; k++) {
        CHECK(BSPCGetEntry(PARENT, k, &d) == 0);
        CHECK(bspc_marked(&d) && bspcvol_marked(&d) == 0);
    }
    CHECK(BSPCGetEntry(PARENT, 0, &d) == 0);
    CHECK(bspc_marked(&d) && bspcvol_marked(&d) == 512);
    CHECK(BSPCCleanup(PARENT) == 0 && gAlloc == 0);
    /* BSPCVolPar does not claim a disk with a table */
    CHECK(examine_volume() == 0);
    memset(&gComponent, 0, sizeof gComponent);
    gComponent.componentType = kBSComponentLogical;
    gComponent.srcStore = PARENT;
    gComponent.partitionInfo = d;
    CHECK(PVExamine(STORE, &confidence) == 0 && confidence == 4);
    want = reference(gImage, n, 512, &sectors);
    CHECK(PVInit(STORE) == 0);
    for (k = 0; k < sectors; k += sectors / 17u + 1u) {
        CHECK(read_now(k, 1, got) == 0);
        CHECK(memcmp(got, want + (size_t)k * 512u, 512) == 0);
    }
    unload();
    /* a table that wins nothing later: the Examine's table is dropped by the next one */
    CHECK(BSPCExamine(CONNECTION, &certainty) == 0 && certainty == 2 && gAlloc == 1);
    memset(disk, 0, 512);
    disk_is(disk, total, 512);
    CHECK(BSPCExamine(CONNECTION, &certainty) == 0 && certainty == 0 && gAlloc == 0);
    free(want);
    free(disk);

    /* partitions that the mapping plug-in must not take */
    memset(&gComponent, 0, sizeof gComponent);
    gComponent.componentType = kBSComponentLogical;
    gComponent.srcStore = PARENT;
    CHECK(PVExamine(STORE, &confidence) == 0 && confidence == 0); /* Apple's */
    CHECK(PVInit(STORE) != 0);
    component(0, n, 512);
    gComponent.partitionInfo.name[kBSPCVolTagAt + 7] = 1; /* a block size we do not know */
    CHECK(PVExamine(STORE, &confidence) == 0 && confidence == 0);
    component(0, n, 512);
    gComponent.componentType = kBSComponentPhysical;
    CHECK(PVExamine(STORE, &confidence) == 0 && confidence == 0);
    component(0, n, 512);
    gNumComponents = 2;
    CHECK(PVExamine(STORE, &confidence) == 0 && confidence == 0);
    gNumComponents = 1;
    CHECK(gAlloc == 0);
}

/* ---- the mapping plug-in --------------------------------------------------------------------------- */
static uint32_t mounted_image(enum pfs_kind k)
{
    uint32_t n = make(k);

    disk_is(gImage, n, 512);
    component(0, n, 512);
    CHECK(PVInit(STORE) == 0);
    return n;
}

static void store_and_writes(void)
{
    static const uint32_t options[] = { 1u, 2u, 3u, 0x100u, 0x80000000u, 0xFFFFFFFFu };
    uint32_t n = mounted_image(PFS_FAT16), i, sectors;
    uint32_t published = n / 512u * 4u + PV_SPARE_SECTORS;
    BSStoreMPIInfo info;
    uint8_t *want, mdb[512], got[512 * 3], zero[512];
    Client c;

    memset(&info, 0, sizeof info);
    CHECK(PVGetInfo(STORE, &info) == 0);
    CHECK(info.isWriteable == 0 && info.isFilesystem == 1 && info.isPartitionable == 0 && info.isEjectable == 1);
    CHECK(info.storeSize.hi == 0 && info.storeSize.lo == published * 512u && info.readBlockSize.lo == 512);
    CHECK(info.hasAutoEjectHardware == 0 && info.isFormattable == 0 && info.isBootDevice == 0);
    /* "ejectable" is the parent's answer (a fixed disk gets the hard disk's icon); yes if it gives none */
    gParentEjectable = 0;
    CHECK(PVGetInfo(STORE, &info) == 0 && info.isEjectable == 0 && info.isFilesystem == 1 && info.isWriteable == 0);
    gParentInfoFails = 1;
    CHECK(PVGetInfo(STORE, &info) == 0 && info.isEjectable == 1);
    gParentInfoFails = 0;
    gParentEjectable = 1;
    for (i = 0; i < sizeof options / sizeof options[0]; i++) {
        ask(&c, CLIENT_A, 2, 1, options[i]);
        CHECK(c.result == kBSPCStatusError && c.errors != NULL && c.errors->error == -44);
        CHECK(c.request.done == 0);
        drop(&c);
    }
    CHECK(PVFormat(STORE, 1) == -44);
    {
        BSErrorList *errors = (BSErrorList *)(void *)mdb;
        CHECK(PVFlush(STORE, NULL, &errors) == kBSPCStatusDone && errors == NULL);
    }
    CHECK(PVAddComponent(STORE, NULL, NULL) == 0 && PVGotoState(STORE, kBSStateOffline) == 0);
    CHECK(gReads == 0); /* nothing of all that reads the disk */

    want = reference(gImage, n, 512, &sectors);
    CHECK(sectors + 2 < published);
    memset(zero, 0, sizeof zero);
    CHECK(read_now(2, 1, mdb) == 0 && memcmp(mdb, want + 1024, 512) == 0);
    CHECK(read_now(published - 2, 1, got) == 0 && memcmp(got, mdb, 512) == 0); /* the alternate block */
    CHECK(read_now(published - 1, 1, got) == 0 && memcmp(got, zero, 512) == 0);
    CHECK(read_now(published - 3, 3, got) == 0 && memcmp(got, zero, 512) == 0 &&
          memcmp(got + 512, mdb, 512) == 0 && memcmp(got + 1024, zero, 512) == 0);
    CHECK(read_now(sectors - 1, 3, got) == 0 && memcmp(got, want + (size_t)(sectors - 1) * 512u, 512) == 0 &&
          memcmp(got + 512, zero, 512) == 0);
    /* outside the Store, and requests that are not whole sectors */
    CHECK(read_now(published, 1, got) == kBSPCParamErr);
    CHECK(read_now(published - 1, 2, got) == kBSPCParamErr);
    {
        ask(&c, CLIENT_A, 0, 1, 0);
        c.blocks.at[0] = 7; /* changed before the task looks */
        run_task();
        CHECK(c.request.done == 1 && c.request.status == kBSPCParamErr);
        drop(&c);
    }
    /* two extents */
    ask(&c, CLIENT_A, 0, 2, 0);
    c.blocks.n = 2;
    c.blocks.len[0] = 512;
    c.blocks.at[1] = 1024;
    c.blocks.len[1] = 512;
    run_task();
    CHECK(c.request.done == 1 && c.request.status == 0 && memcmp(c.memory.p + 512, mdb, 512) == 0);
    drop(&c);
    CHECK(memcmp(gDisk, gImage, n) == 0);
    unload();
    free(want);
}

static void two_clients(void)
{
    uint32_t n = mounted_image(PFS_FAT32), sectors;
    uint8_t *want = reference(gImage, n, 512, &sectors);
    Client a, b;

    gCompletions = 0;
    ask(&a, CLIENT_A, sectors - 100, 90, 0);
    ask(&b, CLIENT_B, 0, 70, 0);
    CHECK(a.result == kBSIOStatusPending && b.result == kBSIOStatusPending && gReads == 0);
    run_task();
    CHECK(gCompletions == 2 && a.request.status == 0 && b.request.status == 0);
    CHECK(memcmp(a.memory.p, want + (size_t)(sectors - 100) * 512u, 90u * 512u) == 0);
    CHECK(memcmp(b.memory.p, want, 70u * 512u) == 0);
    drop(&a);
    drop(&b);
    unload();
    free(want);
}

static void queue_bounds(void)
{
    static Client c[PV_SLOTS + 1];
    int i;

    mounted_image(PFS_FAT16);
    gCompletions = 0;
    for (i = 0; i < PV_SLOTS; i++) {
        ask(&c[i], CLIENT_A, 2, 1, 0);
        CHECK(c[i].result == kBSIOStatusPending);
    }
    ask(&c[PV_SLOTS], CLIENT_B, 2, 1, 0);
    CHECK(c[PV_SLOTS].result == kBSPCStatusError && c[PV_SLOTS].errors->error == kBSErrStoreBusy);
    drop(&c[PV_SLOTS]);
    run_task();
    CHECK(gCompletions == PV_SLOTS);
    for (i = 0; i < PV_SLOTS; i++) {
        CHECK(c[i].request.status == 0);
        drop(&c[i]);
    }
    CHECK(read_now(2, 1, NULL) == 0); /* the slots are free again */
    gTrackFails = 1;
    ask(&c[0], CLIENT_A, 2, 1, 0);
    CHECK(c[0].result == kBSPCStatusError && c[0].request.done == 0);
    drop(&c[0]);
    gTrackFails = 0;
    gNotifyWorkFails = 1; /* tracked but not queued: completed at once */
    ask(&c[0], CLIENT_A, 2, 1, 0);
    CHECK(c[0].result == kBSIOStatusPending && c[0].request.done == 1 && c[0].request.status == kBSErrIOFailed);
    drop(&c[0]);
    gNotifyWorkFails = 0;
    CHECK(read_now(2, 1, NULL) == 0);
    unload();
}

static void mount_failures(void)
{
    uint32_t n, confidence, reads;
    Client a, b;

    /* a boot sector that the probes accept and the mount does not */
    n = make(PFS_FAT16);
    pfs_damage_fat(gImage, PFS_BPB_FATSZ, &gTree, &gLayout);
    CHECK(pcvp_fat_boot(gImage));
    disk_is(gImage, n, 512);
    component(0, n, 512);
    CHECK(PVExamine(STORE, &confidence) == 0 && confidence == 4 && PVInit(STORE) == 0);
    gCompletions = 0;
    ask(&a, CLIENT_A, 2, 1, 0);
    ask(&b, CLIENT_B, 2, 1, 0);
    run_task();
    CHECK(gCompletions == 2 && a.request.status == kBSErrIOFailed && b.request.status == kBSErrIOFailed);
    drop(&a);
    drop(&b);
    reads = gReads;
    ask(&a, CLIENT_A, 2, 1, 0); /* from now on at once */
    CHECK(a.result == kBSPCStatusError && a.errors->error == kBSErrIOFailed && gReads == reads);
    drop(&a);
    unload();

    /* a read error during the mount */
    mounted_image(PFS_FAT16);
    gReadFailAt = 2;
    CHECK(read_now(2, 1, NULL) == kBSErrIOFailed);
    gReadFailAt = 0;
    CHECK(read_now(2, 1, NULL) == kBSErrIOFailed);
    unload();

    /* a partition too small for what its boot sector says: a volume larger than the Store is not mounted */
    n = make(PFS_FAT16);
    disk_is(gImage, n, 512);
    component(0, 4096, 512);
    CHECK(PVInit(STORE) == 0);
    CHECK(read_now(2, 1, NULL) == kBSErrIOFailed);
    unload();
}

/*
 * The work queue's ordering while the first request mounts the volume. The task is inside the mount when the
 * stand-in disk is read, so a request made from that read is one that another program makes during the mount:
 * it has to wait in the queue and be answered after the outcome.
 */
static Client gLate;
static int gLateAsked, gCloseDuringMount;
static PVPrivate *gClosing;

static void ask_during_mount(void)
{
    if (gLateAsked)
        return;
    gLateAsked = 1;
    CHECK(gHeld == 0); /* no lock is held over the mount */
    ask(&gLate, CLIENT_B, 2, 1, 0);
    CHECK(gLate.result == kBSIOStatusPending && gLate.request.done == 0);
    if (gCloseDuringMount) {
        /* Cleanup on the server's task; the stand-in's wait for the running task times out */
        gClosing = (PVPrivate *)gMPrivate;
        CHECK(PVCleanup(STORE) == 0 && gMPrivate == NULL);
        CHECK(gLate.request.done == 0);
    }
}

static void asked_during_the_mount(void)
{
    uint32_t n = mounted_image(PFS_FAT16), sectors, reads;
    uint8_t *want = reference(gImage, n, 512, &sectors);
    Client a, after;

    /* a good disk: both are served, in the order asked */
    gCompletions = gLateAsked = gCloseDuringMount = 0;
    gOnRead = ask_during_mount;
    ask(&a, CLIENT_A, 2, 1, 0);
    run_task();
    CHECK(gLateAsked && gCompletions == 2);
    CHECK(a.request.order == 1 && gLate.request.order == 2);
    CHECK(a.request.status == 0 && gLate.request.status == 0);
    CHECK(gLate.result == kBSIOStatusPending && gLate.memory.at == 512u &&
          memcmp(gLate.memory.p, want + 1024, 512) == 0);
    drop(&a);
    drop(&gLate);
    unload();

    /* the mount fails: the waiting request fails with it, and only then are requests refused at once */
    mounted_image(PFS_FAT16);
    gCompletions = gLateAsked = 0;
    gOnRead = ask_during_mount;
    gReadFailAt = 2;
    ask(&a, CLIENT_A, 2, 1, 0);
    run_task();
    CHECK(gLateAsked && gCompletions == 2 && a.request.status == kBSErrIOFailed);
    CHECK(gLate.result == kBSIOStatusPending && gLate.request.status == kBSErrIOFailed);
    reads = gReads;
    ask(&after, CLIENT_A, 2, 1, 0);
    CHECK(after.result == kBSPCStatusError && after.request.done == 0 && gReads == reads);
    drop(&a);
    drop(&after);
    drop(&gLate);
    unload();

    /* the Store is put away during the mount: the mount stops, both fail, the task ends */
    mounted_image(PFS_FAT16);
    gCompletions = gLateAsked = 0;
    gCloseDuringMount = 1;
    gOnRead = ask_during_mount;
    ask(&a, CLIENT_A, 2, 1, 0);
    run_task();
    CHECK(gLateAsked && gCompletions == 2 && gReads == 1 && gEntry == NULL);
    CHECK(a.request.status == kBSErrIOFailed && gLate.request.status == kBSErrIOFailed);
    drop(&a);
    drop(&gLate);
    if (gClosing != NULL && gMPrivate == NULL) {
        CHECK(gQueue[gClosing->done].n == 1); /* what a waiting Cleanup is woken by */
        pv_release(gClosing);
        gClosing = NULL;
    }
    CHECK(gAlloc == 0 && gLocks == 0 && gHeld == 0);
    gCloseDuringMount = 0;
    gOnRead = NULL;
    free(want);
}

static uint32_t gPullAt;
static void pull_later(void)
{
    if (gReads >= gPullAt)
        gPulled = 1;
}

static void removal(void)
{
    uint32_t n = mounted_image(PFS_FAT16), sectors, total, k;
    uint8_t *want = reference(gImage, n, 512, &sectors), *got = (uint8_t *)malloc((size_t)sectors * 512u);
    Client a, b;

    CHECK(read_now(0, sectors, got) == 0);
    total = gReads;
    unload();
    /* pulled at each read in turn: an error or the right bytes, and never anything left behind */
    for (k = 1; k <= total + 1u; k++) {
        int32_t status;

        disk_is(gImage, n, 512);
        component(0, n, 512);
        CHECK(PVInit(STORE) == 0);
        gPullAt = k;
        gOnRead = pull_later;
        status = read_now(0, sectors, got);
        if (k <= total && status == 0) {
            /* pulled during the mount with part of the tree read: a partial volume, never an empty one */
            pcv_info part;
            pcv_get_info(((PVPrivate *)gMPrivate)->volume, &part);
            CHECK(part.damaged > 0 && part.files + part.folders > 0);
        } else if (k <= total)
            CHECK(status == kBSErrIOFailed);
        else
            CHECK(status == 0 && memcmp(got, want, (size_t)sectors * 512u) == 0);
        unload();
    }
    /* two clients, the disk pulled between them */
    mounted_image(PFS_FAT16);
    CHECK(read_now(2, 1, NULL) == 0);
    gCompletions = 0;
    ask(&a, CLIENT_A, 0, sectors, 0);
    ask(&b, CLIENT_B, 0, sectors, 0);
    gPulled = 1;
    run_task();
    CHECK(gCompletions == 2 && a.request.status == kBSErrIOFailed && b.request.status == kBSErrIOFailed);
    drop(&a);
    drop(&b);
    unload();
    free(want);
    free(got);
}

static void unload_cases(void)
{
    Client c[3];
    uint32_t i;

    /* requests still wait, the volume not yet mounted: all completed with an error, the disk not read */
    mounted_image(PFS_FAT16);
    gCompletions = 0;
    for (i = 0; i < 3; i++)
        ask(&c[i], CLIENT_A, 2, 1, 0);
    CHECK(PVCleanup(STORE) == 0 && gMPrivate == NULL);
    CHECK(gCompletions == 3 && gReads == 0 && gAlloc == 0 && gLocks == 0 && gEntry == NULL);
    for (i = 0; i < 3; i++) {
        CHECK(c[i].request.status == kBSErrIOFailed);
        drop(&c[i]);
    }
    /* the same with a mounted volume */
    mounted_image(PFS_FAT16);
    CHECK(read_now(2, 1, NULL) == 0);
    gCompletions = 0;
    ask(&c[0], CLIENT_A, 2, 1, 0);
    CHECK(PVCleanup(STORE) == 0);
    CHECK(gCompletions == 1 && c[0].request.status == kBSErrIOFailed && gAlloc == 0 && gEntry == NULL);
    drop(&c[0]);
    /* after Cleanup the Store answers "not started" or refuses */
    ask(&c[0], CLIENT_A, 2, 1, 0);
    CHECK(c[0].result == kBSPCStatusError && c[0].request.done == 0);
    drop(&c[0]);
    CHECK(PVCleanup(STORE) == 0);
    CHECK(PVGetInfo(STORE, (BSStoreMPIInfo *)NULL) != 0);
    /* a task that does not answer keeps its memory */
    mounted_image(PFS_FAT16);
    {
        PVPrivate *p = (PVPrivate *)gMPrivate;
        int held = gAlloc;

        gTaskHung = 1;
        CHECK(PVCleanup(STORE) == 0 && gMPrivate == NULL && gAlloc == held && gLocks == 1);
        gTaskHung = 0;
        run_task(); /* and frees it itself as far as the volume goes when it comes back */
        CHECK(gEntry == NULL);
        CHECK(gQueue[p->done].n == 1);
        pv_release(p);
        CHECK(gAlloc == 0);
    }
}

static void init_failures(void)
{
    uint32_t n = make(PFS_FAT16);
    int k;

    disk_is(gImage, n, 512);
    component(0, n, 512);
    for (k = 1; k <= 2; k++) {
        gAllocCount = 0;
        gAllocFailAt = k;
        CHECK(PVInit(STORE) != 0 && gMPrivate == NULL && gAlloc == 0 && gLocks == 0);
    }
    gAllocFailAt = 0;
    gQueueFail = 1;
    CHECK(PVInit(STORE) != 0 && gAlloc == 0 && gLocks == 0);
    gQueueFail = 0;
    gTaskFails = 1;
    CHECK(PVInit(STORE) != 0 && gAlloc == 0 && gLocks == 0);
    for (k = 1; k < QUEUES; k++)
        CHECK(!gQueue[k].used);
    gTaskFails = 0;
    /* memory running out at each step of the mount */
    for (k = 1; k < 200; k++) {
        int32_t status;

        disk_is(gImage, n, 512);
        CHECK(PVInit(STORE) == 0);
        gAllocCount = 0;
        gAllocFailAt = k;
        {
            Client c;
            ask(&c, CLIENT_A, 2, 1, 0);
            run_task();
            CHECK(c.request.done == 1);
            status = c.request.status;
            drop(&c);
        }
        gAllocFailAt = 0;
        unload();
        if (status == 0)
            break;
    }
    CHECK(k > 3 && k < 200);
}

/* The built plug-ins import no call that writes a Store. */
static void no_write_imports(const char *dir)
{
    static const char *const pefs[] = { "BSPCVolPar.pef", "BSPCVolStore.pef", "BSPCPar.pef" };
    static const char *const banned[] = { "BSStoreConnWrite", "BSStoreConnFormat", "BSStoreConnSetPartitionInfo",
                                          "BSStoreRW", "BSStoreConnFlush" };
    size_t i, k, at;

    for (i = 0; i < 3; i++) {
        char path[1024];
        ch_buf pef;

        snprintf(path, sizeof path, "%s/%s", dir, pefs[i]);
        ch_buf_init(&pef);
        CHECK(ch_read_file(path, &pef) == 0);
        CHECK(pef.len > 500);
        for (k = 0; k < sizeof banned / sizeof banned[0]; k++) {
            size_t len = strlen(banned[k]);
            for (at = 0; at + len <= pef.len; at++)
                CHECK(memcmp(pef.p + at, banned[k], len) != 0);
        }
        ch_buf_free(&pef);
    }
}

int main(int argc, char **argv)
{
    gDisk = (uint8_t *)malloc(PFS_IMAGE_MAX);
    gImage = (uint8_t *)malloc(PFS_IMAGE_MAX);
    if (gDisk == NULL || gImage == NULL)
        return 1;
    mac_disks_are_left_alone();
    unpartitioned();
    partitioned();
    store_and_writes();
    two_clients();
    queue_bounds();
    mount_failures();
    asked_during_the_mount();
    removal();
    unload_cases();
    init_failures();
    if (argc > 1)
        no_write_imports(argv[1]);
    free(gDisk);
    free(gImage);
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
