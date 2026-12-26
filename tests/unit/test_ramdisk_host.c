/*
 * Host test of the RAM disk's volume formatter (ramdisk_format.h) and its plug-in BSRAMDisk (bs_ram_disk.c),
 * compiled as they are against a made-up system. With an argument it also writes formatted volumes of several
 * sizes into that folder, for hfscheck. The library "RAMDisk" has its own test (test_ramdisk_library_host.c).
 */
#ifdef _MSC_VER
#pragma warning(disable : 4054 4152)
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coplandhost/buf.h"
#include "../../source/copland/drivers/bs_ram_disk.c"

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

/* ---- the made-up system ---------------------------------------------------------------------------- */
static void *gPrivate;
static int gAllocs, gFailAt = -1, gCount;
static BSStoreMPIComponent gComponent;

void *PoolAllocateResident(uint32_t n, uint8_t clear)
{
    (void)clear;
    if (gFailAt >= 0 && gCount++ >= gFailAt)
        return NULL;
    gAllocs++;
    return calloc(1, n);
}
OSStatus PoolDeallocate(void *p) { gAllocs--; free(p); return 0; }
OSStatus CreateLock(Lock *l, uint32_t o) { (void)l; (void)o; return 0; }
OSStatus DeleteLock(Lock *l) { (void)l; return 0; }
OSStatus BeginLockedSection(Lock *l) { (void)l; return 0; }
OSStatus EndLockedSection(Lock *l) { (void)l; return 0; }
uint32_t BSStoreGetNumComponents(BSStore *s) { (void)s; return 1; }
BSOSStatus BSStoreGetComponent(BSStore *s, uint32_t n, BSStoreMPIComponent *c)
{
    (void)s; (void)n;
    *c = gComponent;
    return 0;
}
void BSSetMappingPIPrivateData(BSStore *s, void *p) { (void)s; gPrivate = p; }
void *BSGetMappingPIPrivateData(BSStore *s) { (void)s; return gPrivate; }

/* a block list of one extent, and a memory list that is a buffer */
typedef struct { uint32_t start, len; int done; } Blocks;
typedef struct { uint8_t *p; } Mem;
BSOSStatus BSBlockListDescriptorGetExtent(void *d, uint32_t want, BSUInt64 *start, uint32_t *len)
{
    Blocks *b = (Blocks *)d;
    (void)want;
    if (b->done)
        return 0x14F28001;
    b->done = 1;
    start->hi = 0;
    start->lo = b->start;
    *len = b->len;
    return 0;
}
OSStatus MemListDescriptorDataCopyToMemory(void *src, void *dst, uint32_t n)
{
    Mem *m = (Mem *)src;
    memcpy(dst, m->p, n);
    m->p += n;
    return 0;
}
OSStatus MemListDescriptorDataCopyFromMemory(const void *src, void *dst, uint32_t n)
{
    Mem *m = (Mem *)dst;
    memcpy(m->p, src, n);
    m->p += n;
    return 0;
}

/* the node's properties */
static struct { char name[32]; uint32_t value; int set; } gProps[8];
static uint32_t gNow = 0xB0000000u;
static int prop(const char *name)
{
    int i;
    for (i = 0; i < 8; i++)
        if (gProps[i].set && strcmp(gProps[i].name, name) == 0)
            return i;
    return -1;
}
OSStatus RegistryPropertyCreate(const BSRegEntryID *id, const char *name, const void *value, uint32_t size)
{
    int i;
    (void)id;
    CHECK(size == 4u);
    if (prop(name) >= 0)
        return -2553;
    for (i = 0; i < 8 && gProps[i].set; i++)
        ;
    snprintf(gProps[i].name, sizeof gProps[i].name, "%s", name);
    memcpy(&gProps[i].value, value, 4);
    gProps[i].set = 1;
    return 0;
}
OSStatus RegistryPropertyGet(const BSRegEntryID *id, const char *name, void *value, uint32_t *size)
{
    int i = prop(name);
    (void)id;
    if (i < 0)
        return -2541;
    memcpy(value, &gProps[i].value, 4);
    *size = 4;
    return 0;
}

/* ---- cases ----------------------------------------------------------------------------------------- */
static void formatter(const char *dir)
{
    static const uint32_t sizes[] = { 1, 2, 4, 8, 9, 16, 32, 64 };
    size_t i;
    for (i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        uint32_t sectors = sizes[i] * 2048u;
        RdfGeometry g = {0};
        CHECK(rdf_geometry(sectors, &g));
        CHECK(g.nAl <= 65535u && g.alStart + g.nAl * g.spab + 2u <= sectors);
        CHECK(g.bitmapSecs * 4096u >= g.nAl);
        if (dir != NULL) {
            RDPrivate p;
            uint8_t *image = (uint8_t *)calloc(sectors, 512);
            uint8_t work[512];
            char path[1024];
            uint32_t c;
            memset(&p, 0, sizeof p);
            p.sectors = sectors;
            for (c = 0; c < sizes[i] * 16u; c++)
                p.chunks[c] = image + (size_t)c * RD_CHUNK;
            CHECK(rdf_format(rd_put, &p, sectors, (const uint8_t *)RD_VOLUME_NAME, RD_VOLUME_NAME_LEN, 0xB0000000u,
                             work) == 0);
            snprintf(path, sizeof path, "%s/rd%u.img", dir, (unsigned)sizes[i]);
            CHECK(ch_write_file(path, image, (size_t)sectors * 512u) == 0);
            free(image);
        }
    }
    { RdfGeometry g; CHECK(!rdf_geometry(100, &g)); CHECK(!rdf_geometry(RDF_MAX_SECTORS + 1u, &g)); }
    CHECK(rd_max_mb(32u << 20) == 8 && rd_max_mb(64u << 20) == 16 && rd_max_mb(128u << 20) == 32 &&
          rd_max_mb(1024u << 20) == 64 && rd_max_mb(3u << 20) == 0);
}

static void node_for_plugin(uint32_t mb)
{
    BSRegEntryID id = { { 0, 0, 0, 0 } };
    memset(gProps, 0, sizeof gProps);
    RegistryPropertyCreate(&id, RD_PROP_MB, &mb, 4);
    RegistryPropertyCreate(&id, RD_PROP_STAMP, &gNow, 4);
}

static void plugin(void)
{
    uint32_t confidence, state = 0, size = 4;
    uint8_t *data = (uint8_t *)malloc(256 * 512), *back = (uint8_t *)malloc(256 * 512);
    Blocks blocks;
    Mem mem;
    BSStoreMPIInfo info;
    BSErrorList *errors;
    BSRegEntryID id = { { 0, 0, 0, 0 } };
    uint32_t i;

    memset(&gComponent, 0, sizeof gComponent);
    gComponent.componentType = kBSComponentPhysical;
    node_for_plugin(65);
    CHECK(RDExamine(NULL, &confidence) == 0 && confidence == 0);
    node_for_plugin(2);
    CHECK(RDExamine(NULL, &confidence) == 0 && confidence == 3);
    CHECK(RDInit(NULL) == 0 && gPrivate != NULL);
    CHECK(RegistryPropertyGet(&id, RD_PROP_STATE, &state, &size) == 0 && state == RD_STATE_READY);
    CHECK(RDGetStoreInfo(NULL, &info) == 0 && info.isFilesystem == 1 && info.isPartitionable == 0 &&
          info.isWriteable == 1 && info.storeSize.lo == 2u << 20);
    /* a write across two chunks and its read back */
    for (i = 0; i < 256 * 512; i++)
        data[i] = (uint8_t)(i * 7 + (i >> 9));
    blocks.start = 65536u - 512u * 4u;
    blocks.len = 200u * 512u;
    blocks.done = 0;
    mem.p = data;
    CHECK(RDIO(NULL, &blocks, &mem, NULL, 1, &errors) == kBSIOCompleted);
    blocks.done = 0;
    mem.p = back;
    CHECK(RDIO(NULL, &blocks, &mem, NULL, 0, &errors) == kBSIOCompleted);
    CHECK(memcmp(data, back, 200u * 512u) == 0);
    /* bounds, alignment, unknown request */
    blocks.start = (2u << 20) - 512u;
    blocks.len = 1024u;
    blocks.done = 0;
    mem.p = back;
    CHECK(RDIO(NULL, &blocks, &mem, NULL, 0, &errors) == kBSIOFailed);
    blocks.start = 100;
    blocks.len = 512;
    blocks.done = 0;
    CHECK(RDIO(NULL, &blocks, &mem, NULL, 0, &errors) == kBSIOFailed);
    CHECK(RDIO(NULL, &blocks, &mem, NULL, 2, &errors) == kBSIONotStarted);
    CHECK(RDFormat(NULL, 0) != 0);
    CHECK(RDCleanup(NULL) == 0 && gPrivate == NULL && gAllocs == 0);

    /* memory runs out: nothing is kept and the node says why */
    for (i = 0; i < 4; i++) {
        static const int at[] = { 0, 1, 2, 20 };
        node_for_plugin(2);
        gFailAt = at[i];
        gCount = 0;
        CHECK(RDInit(NULL) != 0 && gPrivate == NULL);
        CHECK(gAllocs == 0);
        if (at[i] > 0) {
            CHECK(RegistryPropertyGet(&id, RD_PROP_STATE, &state, &size) == 0 && state == (uint32_t)kBSErrNoMemory);
        }
        gFailAt = -1;
    }
    free(data);
    free(back);
}

int main(int argc, char **argv)
{
    formatter(argc > 1 ? argv[1] : NULL);
    plugin();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
