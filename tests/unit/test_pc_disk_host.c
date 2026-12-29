/*
 * Host test of BSPCPar and BSPCSubStore (source/copland/drivers/bs_pc_par.c, bs_pc_substore.c), compiled as
 * they are against a made-up Block Storage, on disks from tools/host/mkpcdisk/pcdisk.h. The point that matters:
 * no write path reaches a PC partition. The disk image is compared with a copy at the end of every case, and
 * no write call of Block Storage exists here: a reference to one would not link.
 */
#ifdef _MSC_VER
/* function address as data pointer */
#pragma warning(disable : 4054 4152)
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coplandhost/buf.h"
#include "../../source/copland/drivers/bs_pc_par.c"
#define TheDriverDescription TheSubDescription
#define BlockStorageMappingPIOps TheSubOps
#include "../../source/copland/drivers/bs_pc_substore.c"
#include "../../tools/host/mkpcdisk/pcdisk.h"

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

/* ---- the made-up Block Storage -------------------------------------------------------------------- */
static uint8_t *gDisk;
static uint32_t gDiskSectors = PCD_SECTORS;
static int gBlockSize = 512, gReadFails;
static int gParentReads, gParentOther, gAlloc, gAllocFail;
static void *gPPrivate, *gMPrivate;
static uint32_t gNumPartitions;
static BSStoreMPIComponent gComponent;
static uint32_t gNumComponents = 1;
static int gWrapped, gDeleted;

void *PoolAllocateDefault(uint32_t n, uint8_t clear)
{
    (void)clear;
    if (gAllocFail)
        return NULL;
    gAlloc++;
    return calloc(1, n);
}
void *PoolAllocateResident(uint32_t n, uint8_t clear) { return PoolAllocateDefault(n, clear); }
BSOSStatus PoolDeallocate(void *p)
{
    gAlloc--;
    free(p);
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
    CHECK(connection == 77u);
    memset(i, 0, 0x208);
    /* as D11E4's SCSI disk reports it: the number of the last block, times the block size */
    be32(i + 0x0C, (gDiskSectors - 1u) >> 23);
    be32(i + 0x10, (gDiskSectors - 1u) << 9);
    be32(i + 0x18, (uint32_t)gBlockSize);
    return 0;
}
BSOSStatus BSStoreConnRead(uint32_t connection, uint32_t hi, uint32_t lo, uint32_t bytes, void *buffer)
{
    uint64_t at = ((uint64_t)hi << 32) | lo;
    CHECK(connection == 77u && bytes == 512u && (lo & 511u) == 0u);
    if (gReadFails || at + bytes > (uint64_t)PCD_SECTORS * 512u)
        return -36;
    memcpy(buffer, gDisk + at, bytes);
    return 0;
}
uint32_t BSStoreGetPPIConnection(BSStore *s) { (void)s; return 77u; }
void BSStoreSetNumPartitions(BSStore *s, uint32_t n) { (void)s; gNumPartitions = n; }
void BSSetPartitioningPIPrivateData(BSStore *s, void *p) { (void)s; gPPrivate = p; }
void *BSGetPartitioningPIPrivateData(BSStore *s) { (void)s; return gPPrivate; }
void BSSetMappingPIPrivateData(BSStore *s, void *p) { (void)s; gMPrivate = p; }
void *BSGetMappingPIPrivateData(BSStore *s) { (void)s; return gMPrivate; }
uint32_t BSStoreGetNumComponents(BSStore *s) { (void)s; return gNumComponents; }
BSOSStatus BSStoreGetComponent(BSStore *s, uint32_t n, BSStoreMPIComponent *c)
{
    (void)s;
    CHECK(n == 0u);
    *c = gComponent;
    return 0;
}
BSOSStatus BSBlockListDescriptorCheckBounds(void *d, uint32_t hi, uint32_t lo) { (void)hi; (void)lo; return d == NULL; }
BSOSStatus BSBlockListAddSimpleDescriptor(void *d, uint32_t lenHi, uint32_t lenLo, uint32_t biasHi, uint32_t biasLo,
                                          void **out)
{
    (void)d; (void)lenHi; (void)lenLo; (void)biasHi; (void)biasLo;
    gWrapped++;
    *out = malloc(1);
    return 0;
}
BSOSStatus BSBlockListDescriptorDelete(void *d) { gDeleted++; free(d); return 0; }
static BSOSStatus gRWResult = kBSIOStatusPending;
static void *gRequest;
BSIOStatus BSStoreRW(BSStore *store, void *blocks, void *memory, BSIORequestBlock *parent, void *privateData,
                     uint32_t options, BSErrorList **errors)
{
    (void)store; (void)blocks; (void)memory; (void)parent; (void)errors;
    if (options == 0u)
        gParentReads++;
    else
        gParentOther++; /* must never happen */
    gRequest = privateData;
    return (BSIOStatus)gRWResult;
}

/* ---- cases ----------------------------------------------------------------------------------------- */
static int scan(enum PcdKind kind, BSPCTable *t)
{
    uint32_t certainty = 99;
    pcd_build(gDisk, kind);
    CHECK(BSPCExamine(77u, &certainty) == 0);
    t->count = 0;
    if (certainty != 0) {
        CHECK(BSPCInit(NULL) == 0);
        *t = *(BSPCTable *)gPPrivate;
        CHECK(gNumPartitions == (uint32_t)t->count);
        CHECK(BSPCCleanup(NULL) == 0 && gPPrivate == NULL);
    } else {
        CHECK(BSPCInit(NULL) != 0);
    }
    CHECK(gAlloc == 0);
    return (int)certainty;
}

static void tables(void)
{
    BSPCTable t;
    CHECK(scan(PCD_FAT, &t) == 2 && t.count == 1 && t.parts[0].start == 63 && t.parts[0].len == 8000);
    CHECK(scan(PCD_FOUR, &t) == 2 && t.count == 4 && t.parts[3].type == 0x42);
    CHECK(scan(PCD_MIX, &t) == 2 && t.count == 3 && t.parts[1].start == 8255 && t.parts[2].start == 12351 &&
          t.parts[2].type == 0x83);
    CHECK(scan(PCD_LOOP, &t) == 2 && t.count == 2);    /* stops at the first record */
    CHECK(scan(PCD_SELF, &t) == 2 && t.count == 3);    /* a record that links to itself */
    CHECK(scan(PCD_BADLOG, &t) == 2 && t.count == 2);  /* the good part of the chain stays */
    CHECK(scan(PCD_MAC, &t) == 2 && t.count == 1 && t.parts[0].type == 0xAF);
    CHECK(scan(PCD_LONG, &t) == 2 && t.count == 29);   /* one primary and 28 logicals */
    CHECK(scan(PCD_DEEP, &t) == 2 && t.count == 1);    /* at most 64 records are read */
    CHECK(scan(PCD_BEYOND, &t) == 0);
    CHECK(scan(PCD_WRAP, &t) == 0);
    CHECK(scan(PCD_OVERLAP, &t) == 0);
    CHECK(scan(PCD_GPT, &t) == 0);
    CHECK(scan(PCD_BOOT_FAT, &t) == 0);
    CHECK(scan(PCD_HYBRID, &t) == 0);                  /* the Apple map is BSApplePar's */
    CHECK(scan(PCD_HFS_BARE, &t) == 0);
    CHECK(scan(PCD_EMPTY, &t) == 0);

    pcd_build(gDisk, PCD_FAT);
    gBlockSize = 2048; /* a CD */
    { uint32_t c = 99; CHECK(BSPCExamine(77u, &c) == 0 && c == 0); }
    gBlockSize = 512;
    gReadFails = 1;
    { uint32_t c = 99; CHECK(BSPCExamine(77u, &c) == 0 && c == 0); }
    gReadFails = 0;
    gAllocFail = 1;
    { uint32_t c = 99; CHECK(BSPCExamine(77u, &c) != 0 && c == 0); }
    gAllocFail = 0;
    gDiskSectors = 100; /* the table points past what the disk says */
    { uint32_t c = 99; CHECK(BSPCExamine(77u, &c) == 0 && c == 0); }
    gDiskSectors = PCD_SECTORS;
}

/* A table that uses the disk up to its last sector, which is one more than D11E4 reports for a SCSI disk. The
 * partition is taken, and published no longer than the Store: the server has no sector beyond that. */
static void to_the_end(void)
{
    uint32_t certainty = 0;
    BSPCTable t;

    pcd_build(gDisk, PCD_EMPTY);
    pcd_entry(gDisk, 0, 0, 0x06, 63, PCD_SECTORS - 63u);
    CHECK(BSPCExamine(77u, &certainty) == 0 && certainty == 2);
    CHECK(BSPCInit(NULL) == 0 && gNumPartitions == 1u);
    if (gPPrivate != NULL) {
        t = *(BSPCTable *)gPPrivate;
        CHECK(t.count == 1 && t.parts[0].start == 63u && t.parts[0].len == PCD_SECTORS - 64u);
        CHECK(BSPCCleanup(NULL) == 0);
    }
    /* two sectors past what is reported is no such disk */
    gDiskSectors = PCD_SECTORS - 1u;
    CHECK(BSPCExamine(77u, &certainty) == 0 && certainty == 0);
    gDiskSectors = PCD_SECTORS;
    /* a partition of the last sector alone has nothing the Store can give: it is left out */
    pcd_build(gDisk, PCD_EMPTY);
    pcd_entry(gDisk, 0, 0, 0x06, 63, 100);
    pcd_entry(gDisk, 0, 1, 0x83, PCD_SECTORS - 1u, 1);
    CHECK(BSPCExamine(77u, &certainty) == 0 && certainty == 2);
    CHECK(BSPCInit(NULL) == 0 && gNumPartitions == 1u);
    CHECK(BSPCCleanup(NULL) == 0);
    CHECK(gAlloc == 0);
}

/* Random tables: whatever is accepted stays inside the disk and does not overlap. */
static void random_tables(void)
{
    uint32_t seed = 12345, i, n;
    BSPCTable t;
    for (n = 0; n < 3000; n++) {
        uint32_t j;
        pcd_build(gDisk, PCD_EMPTY);
        for (i = 0; i < 4; i++) {
            uint32_t v[3];
            for (j = 0; j < 3; j++) {
                seed = seed * 1103515245u + 12345u;
                v[j] = seed >> 8;
            }
            if (v[0] & 1u)
                pcd_entry(gDisk, 0, (int)i, (uint8_t)((v[0] & 2u) ? 0x05u : v[0] >> 4), v[1] % 20000u, v[2] % 20000u);
        }
        for (i = 0; i < 30; i++) {
            uint32_t at;
            seed = seed * 1103515245u + 12345u;
            at = (seed >> 8) % PCD_SECTORS;
            if (at > 2) {
                pcd_entry(gDisk, at, 0, 0x06, (seed >> 3) % 100u, (seed >> 5) % 100u);
                pcd_entry(gDisk, at, 1, 0x05, (seed >> 7) % 16000u, 10);
            }
        }
        {
            uint32_t c = 0;
            CHECK(BSPCExamine(77u, &c) == 0);
            if (c != 0 && BSPCInit(NULL) == 0) {
                t = *(BSPCTable *)gPPrivate;
                CHECK(t.count <= PCP_MAX);
                for (i = 0; i < (uint32_t)t.count; i++) {
                    CHECK(t.parts[i].start >= 1 && t.parts[i].len >= 1 &&
                          (uint64_t)t.parts[i].start + t.parts[i].len <= PCD_SECTORS - 1u);
                    for (j = 0; j < i; j++)
                        CHECK((uint64_t)t.parts[i].start >= (uint64_t)t.parts[j].start + t.parts[j].len ||
                              (uint64_t)t.parts[j].start >= (uint64_t)t.parts[i].start + t.parts[i].len);
                }
                BSPCCleanup(NULL);
            }
        }
    }
    CHECK(gAlloc == 0);
}

static void no_write_path(void)
{
    static const uint32_t options[] = { 1u, 2u, 3u, 0x80000000u, 0xFFFFFFFFu, 0x100u };
    uint8_t *before;
    BSPartitionDescriptor d;
    BSStorePPIInfo ppi;
    BSStoreMPIInfo info;
    uint32_t certainty, i, k, confidence;
    char fake;

    pcd_build(gDisk, PCD_MIX);
    before = (uint8_t *)malloc((size_t)PCD_SECTORS * 512u);
    memcpy(before, gDisk, (size_t)PCD_SECTORS * 512u);
    CHECK(BSPCExamine(77u, &certainty) == 0 && certainty == 2);
    CHECK(BSPCInit(NULL) == 0);
    CHECK(BSPCInitializeMap(NULL) == -44);
    CHECK(BSPCSetEntry(NULL, 0, &d) == -44);
    CHECK(BSPCGetInfo(NULL, &ppi) == 0 && ppi.numPartitions == 3 && ppi.maxPartitions == 32);
    CHECK(BSPCGetEntry(NULL, 3, &d) != 0);
    for (k = 0; k < 3; k++) {
        CHECK(BSPCGetEntry(NULL, k, &d) == 0);
        CHECK(d.isFilesystem == 0 && d.isPartitionable == 0 && (d.reserved2 & 0x0F) == 1 && d.destStoreID[0] == 0);
        CHECK(bspc_marked(&d));
        CHECK(d.start.hi == 0 && (d.start.lo % 512u) == 0 && d.len.lo > 0);

        memset(&gComponent, 0, sizeof gComponent);
        gComponent.componentType = kBSComponentLogical;
        gComponent.srcStore = (BSStore *)(void *)&fake;
        gComponent.partitionInfo = d;
        CHECK(BSPCSubExamine(NULL, &confidence) == 0 && confidence == 3);
        CHECK(BSPCSubInit(NULL) == 0);
        CHECK(BSPCSubGetInfo(NULL, &info) == 0);
        CHECK(info.isWriteable == 0 && info.isFilesystem == 0 && info.isPartitionable == 0 &&
              info.storeSize.lo == d.len.lo);
        for (i = 0; i < sizeof options / sizeof options[0]; i++) {
            BSErrorList *errors = NULL;
            CHECK(BSPCSubIO(NULL, &fake, &fake, NULL, options[i], &errors) == kBSPCStatusError);
            CHECK(errors != NULL && errors->error == -44);
            PoolDeallocate(errors);
            CHECK(BSPCSubIO(NULL, &fake, &fake, NULL, options[i], NULL) == kBSPCStatusError);
        }
        CHECK(BSPCSubFormat(NULL, 1) == -44);
        {
            BSErrorList *errors = (BSErrorList *)(void *)&fake;
            CHECK(BSPCSubFlush(NULL, NULL, &errors) == kBSPCStatusDone && errors == NULL);
        }
        CHECK(gParentOther == 0 && gParentReads == 0);

        /* a read goes on, and its record is freed by the completion */
        {
            BSErrorList *errors = NULL, *out = NULL, in;
            CHECK(BSPCSubIO(NULL, &fake, &fake, NULL, 0, &errors) == kBSIOStatusPending);
            CHECK(gParentReads == 1 && gParentOther == 0);
            memset(&in, 0, sizeof in);
            in.startingBlock.lo = d.start.lo + 1024u;
            in.error = -36;
            CHECK(BSPCSubIOCompletion(NULL, gRequest, &in, -36, &out) == kBSPCStatusDone);
            CHECK(out != NULL && out->startingBlock.lo == 1024u && out->startingBlock.hi == 0 && out->error == -36);
            PoolDeallocate(out);
            gParentReads = 0;
        }
        /* no request made: what was built is freed here */
        gRWResult = kBSErrNoMemory;
        {
            BSErrorList *errors = NULL;
            CHECK(BSPCSubIO(NULL, &fake, &fake, NULL, 0, &errors) == kBSPCStatusError);
            PoolDeallocate(errors);
        }
        gRWResult = kBSIOStatusPending;
        gParentReads = 0;
        CHECK(gWrapped == gDeleted);
        CHECK(BSPCSubCleanup(NULL) == 0 && gMPrivate == NULL);
    }
    BSPCCleanup(NULL);
    CHECK(memcmp(before, gDisk, (size_t)PCD_SECTORS * 512u) == 0);
    CHECK(gAlloc == 0);
    free(before);

    /* a partition that BSPCPar did not mark is left to BSSubStore */
    memset(&gComponent, 0, sizeof gComponent);
    gComponent.componentType = kBSComponentLogical;
    gComponent.srcStore = (BSStore *)(void *)&fake;
    CHECK(BSPCSubExamine(NULL, &confidence) == 0 && confidence == 0);
    CHECK(BSPCSubInit(NULL) != 0);
    gComponent.partitionInfo.reserved1 = BSPC_MARK_BYTE; /* the byte alone is not enough */
    CHECK(BSPCSubExamine(NULL, &confidence) == 0 && confidence == 0);
    memcpy(gComponent.partitionInfo.name, BSPC_MARK_NAME, sizeof BSPC_MARK_NAME);
    gComponent.partitionInfo.reserved1 = 1; /* a boot partition of an Apple map */
    CHECK(BSPCSubExamine(NULL, &confidence) == 0 && confidence == 0);
    gNumComponents = 2;
    CHECK(BSPCSubExamine(NULL, &confidence) == 0 && confidence == 0);
    gNumComponents = 1;
}

/* The built plug-ins import no call that writes a Store. */
static void no_write_imports(const char *dir)
{
    static const char *const pefs[] = { "BSPCPar.pef", "BSPCSubStore.pef" };
    size_t i;
    for (i = 0; i < 2; i++) {
        char path[1024];
        ch_buf pef;
        const uint8_t *buf;
        size_t n, at, k;
        static const char *const banned[] = { "BSStoreConnWrite", "BSStoreConnFormat", "BSStoreConnSetPartitionInfo" };
        snprintf(path, sizeof path, "%s/%s", dir, pefs[i]);
        ch_buf_init(&pef);
        CHECK(ch_read_file(path, &pef) == 0);
        buf = pef.p;
        n = pef.len;
        CHECK(n > 500);
        for (k = 0; k < 3; k++) {
            size_t len = strlen(banned[k]);
            for (at = 0; at + len <= n; at++)
                CHECK(memcmp(buf + at, banned[k], len) != 0);
        }
        ch_buf_free(&pef);
    }
}

int main(int argc, char **argv)
{
    gDisk = (uint8_t *)malloc((size_t)PCD_SECTORS * 512u);
    if (gDisk == NULL)
        return 1;
    tables();
    to_the_end();
    random_tables();
    no_write_path();
    if (argc > 1)
        no_write_imports(argv[1]);
    free(gDisk);
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
