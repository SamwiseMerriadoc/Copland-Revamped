/*
 * bs_pc_par.c: Block Storage partitioning plug-in for disks with a PC (MBR) partition table
 * (Mac OS Folder:Hardware Support:BSPCPar). Project-authored C99; no Apple code.
 *
 * READ ONLY. It reads the table through BSStoreConnRead and imports no call that writes; InitializeMap and
 * SetEntry refuse. Every partition is published with isFilesystem = 0 (the File Manager is told nothing, so it
 * never offers to initialize one) and marked for BSPCSubStore, which refuses every write.
 *
 * The plug-in interface follows D11E4's BSApplePar (VERIFIED by decompilation, 2026-12-24): certainty from
 * Examine(connection), GetInfo {number, maximum}, GetEntry giving start and length in BYTES. BSApplePar answers
 * 4 for a valid Apple map; this one answers 2 and never on a disk that looks like an Apple one.
 */
#include <stddef.h>
#include <stdint.h>

#include "bs_pcvol.h"
#include "pc_partition.h"
#include "pc_volume_probe.h"

/* BlockStorage */
extern BSOSStatus BSStoreConnRead(uint32_t connection, uint32_t offsetHi, uint32_t offsetLo, uint32_t bytes,
                                  void *buffer);
extern BSOSStatus BSStoreConnGetInfo(uint32_t connection, void *info);
/* Pools / Kernel */
extern void *PoolAllocateDefault(uint32_t byteSize, uint8_t clear);
extern BSOSStatus PoolDeallocate(void *address);

/* BSStoreInfo as the client library fills it: storeSize at +0x0C, readBlockSize at +0x14 (both UInt64). */
enum { kBSPCInfoBytes = 0x400, kBSPCSizeAt = 0x0C, kBSPCBlockAt = 0x14 };

typedef struct {
    int count;
    PcpPart parts[PCP_MAX];
    uint32_t volumes; /* bit n: partition n holds a FAT volume */
} BSPCTable;

/* The last Examine, for the Init that follows it on the same task, so that the disk is read once. */
static struct {
    uint32_t connection;
    BSPCTable *table;
} gBSPCLast;

typedef struct {
    uint32_t connection;
    uint32_t sectors;
    uint8_t *bounce; /* 512 bytes the read call fills */
} BSPCDisk;

static uint32_t bspc_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

static int bspc_read(void *ctx, uint32_t sector, uint8_t *buf)
{
    BSPCDisk *d = (BSPCDisk *)ctx;
    uint32_t i;

    if (sector >= d->sectors ||
        BSStoreConnRead(d->connection, sector >> 23, sector << 9, PCP_SECTOR, d->bounce) != 0)
        return 1;
    for (i = 0; i < PCP_SECTOR; i++)
        buf[i] = d->bounce[i];
    return 0;
}

/* Sectors of the disk behind the connection; 0 if it cannot be used (no 512-byte sectors, or above 2 TB). */
static uint32_t bspc_disk_sectors(uint32_t connection)
{
    uint8_t *info = (uint8_t *)PoolAllocateDefault(kBSPCInfoBytes, 1);
    uint32_t sectors = 0;

    if (info == NULL)
        return 0;
    if (BSStoreConnGetInfo(connection, info) == 0 && bspc_be32(info + kBSPCBlockAt) == 0 &&
        bspc_be32(info + kBSPCBlockAt + 4) == PCP_SECTOR && bspc_be32(info + kBSPCSizeAt) < 512u) {
        uint32_t hi = bspc_be32(info + kBSPCSizeAt), lo = bspc_be32(info + kBSPCSizeAt + 4);
        sectors = (hi << 23) | (lo >> 9);
    }
    PoolDeallocate(info);
    return sectors;
}

static int bspc_fat_type(uint8_t type)
{
    type &= 0xEFu; /* the hidden forms */
    return type == 0x01 || type == 0x04 || type == 0x06 || type == 0x0B || type == 0x0C || type == 0x0E;
}

/* The partitions of a FAT type whose first sector is a FAT boot sector: one read for each. */
static void bspc_find_volumes(uint32_t connection, BSPCTable *t)
{
    uint8_t *head = (uint8_t *)PoolAllocateDefault(PCP_SECTOR, 1);
    int i;

    t->volumes = 0;
    if (head == NULL)
        return;
    for (i = 0; i < t->count; i++) {
        uint32_t start = t->parts[i].start;

        if (bspc_fat_type(t->parts[i].type) &&
            BSStoreConnRead(connection, start >> 23, start << 9, PCP_SECTOR, head) == 0 && pcvp_fat_boot(head))
            t->volumes |= 1u << i;
    }
    PoolDeallocate(head);
}

/*
 * D11E4's SCSI disk (BSSCSIDisk, GetInfo) reports a Store of "number of the last block" times the block size: one
 * block less than READ CAPACITY means (VERIFIED by decompilation; on a machine, 2026-12-25, a disk whose partition
 * ran to its last sector was not taken). So a table may end one sector behind what is reported. What is published
 * ends inside the Store all the same, because the server has nothing behind it: partitions are cut to the reported
 * size, and one that would be empty is left out.
 */
static void bspc_cut(BSPCTable *t, uint32_t sectors)
{
    int i, n = 0;

    for (i = 0; i < t->count; i++) {
        PcpPart part = t->parts[i];

        if (part.start >= sectors)
            continue;
        if (part.len > sectors - part.start)
            part.len = sectors - part.start;
        t->parts[n++] = part;
    }
    t->count = n;
}

/* Reads the table through the connection into *t; returns the certainty. */
static int bspc_load(uint32_t connection, BSPCTable *t)
{
    BSPCDisk d;
    uint8_t *work;
    int certainty = 0;

    t->count = 0;
    t->volumes = 0;
    d.connection = connection;
    d.sectors = bspc_disk_sectors(connection);
    if (d.sectors == 0)
        return 0;
    work = (uint8_t *)PoolAllocateDefault(2u * PCP_SECTOR, 1);
    if (work == NULL)
        return 0;
    d.bounce = work + PCP_SECTOR;
    certainty = pcp_scan(bspc_read, &d, d.sectors == 0xFFFFFFFFu ? d.sectors : d.sectors + 1u, t->parts, &t->count,
                         work);
    PoolDeallocate(work);
    if (certainty != 0) {
        bspc_cut(t, d.sectors);
        if (t->count == 0)
            return 0;
        bspc_find_volumes(connection, t);
    }
    return certainty;
}

static void bspc_forget(void)
{
    if (gBSPCLast.table != NULL) {
        PoolDeallocate(gBSPCLast.table);
        gBSPCLast.table = NULL;
    }
}

BSOSStatus BSPCExamine(uint32_t connection, uint32_t *certainty)
{
    BSPCTable *t;

    bspc_forget();
    *certainty = 0;
    t = (BSPCTable *)PoolAllocateDefault(sizeof(BSPCTable), 1);
    if (t == NULL)
        return kBSErrNoMemory;
    *certainty = (uint32_t)bspc_load(connection, t);
    if (*certainty == 0) {
        PoolDeallocate(t);
    } else {
        /* kept until the Init of this connection, or the next Examine */
        gBSPCLast.connection = connection;
        gBSPCLast.table = t;
    }
    return 0;
}

BSOSStatus BSPCInit(BSStore *store)
{
    uint32_t connection = BSStoreGetPPIConnection(store);
    BSPCTable *t;

    if (gBSPCLast.table != NULL && gBSPCLast.connection == connection) {
        t = gBSPCLast.table;
        gBSPCLast.table = NULL;
    } else {
        t = (BSPCTable *)PoolAllocateDefault(sizeof(BSPCTable), 1);
        if (t == NULL)
            return kBSErrNoMemory;
        if (bspc_load(connection, t) == 0) {
            PoolDeallocate(t);
            return kBSErrIOFailed;
        }
    }
    BSSetPartitioningPIPrivateData(store, t);
    BSStoreSetNumPartitions(store, (uint32_t)t->count);
    return 0;
}

BSOSStatus BSPCCleanup(BSStore *store)
{
    BSPCTable *t = (BSPCTable *)BSGetPartitioningPIPrivateData(store);

    if (t != NULL) {
        BSSetPartitioningPIPrivateData(store, NULL);
        PoolDeallocate(t);
    }
    return 0;
}

BSOSStatus BSPCInitializeMap(BSStore *store)
{
    (void)store;
    return kBSPCWriteProtected; /* a PC table is never written */
}

BSOSStatus BSPCGetInfo(BSStore *store, BSStorePPIInfo *info)
{
    BSPCTable *t = (BSPCTable *)BSGetPartitioningPIPrivateData(store);

    if (t == NULL || info == NULL)
        return kBSPCParamErr;
    info->numPartitions = (uint32_t)t->count;
    info->maxPartitions = PCP_MAX;
    return 0;
}

static void bspc_u64(BSUInt64 *out, uint32_t sectors)
{
    out->hi = sectors >> 23;
    out->lo = sectors << 9;
}

BSOSStatus BSPCGetEntry(BSStore *store, uint32_t entryNum, BSPartitionDescriptor *desc)
{
    static const char mark[] = BSPC_MARK_NAME;
    BSPCTable *t = (BSPCTable *)BSGetPartitioningPIPrivateData(store);
    const char *type;
    uint8_t *raw = (uint8_t *)desc;
    uint32_t i;

    if (t == NULL || desc == NULL || entryNum >= (uint32_t)t->count)
        return kBSPCParamErr;
    for (i = 0; i < sizeof *desc; i++)
        raw[i] = 0;
    desc->entryNum = entryNum;
    bspc_u64(&desc->start, t->parts[entryNum].start);
    bspc_u64(&desc->len, t->parts[entryNum].len);
    desc->reserved1 = BSPC_MARK_BYTE;
    desc->reserved2 = 0x11; /* one component, as BSApplePar sets it */
    for (i = 0; i < sizeof mark; i++)
        desc->name[i] = (uint8_t)mark[i];
    if ((t->volumes & (1u << entryNum)) != 0)
        bspcvol_mark(desc, PCP_SECTOR); /* for BSPCVolStore */
    type = pcp_type_name(t->parts[entryNum].type);
    for (i = 0; type[i] != 0; i++)
        desc->typeName[i] = (uint8_t)type[i];
    return 0;
}

BSOSStatus BSPCSetEntry(BSStore *store, uint32_t entryNum, BSPartitionDescriptor *desc)
{
    (void)store;
    (void)entryNum;
    (void)desc;
    return kBSPCWriteProtected;
}

/* Writable data, so the function pointers stay relocations that elf2pef turns into TVectors. */
BSStorePartitioningOps BlockStoragePartitioningPIOps = {
    { kBSPCInterface, 0u, 0u, 0u },
    (const void *)BSPCExamine,
    (const void *)BSPCInit,
    (const void *)BSPCCleanup,
    (const void *)BSPCInitializeMap,
    (const void *)BSPCGetInfo,
    (const void *)BSPCGetEntry,
    (const void *)BSPCSetEntry
};

const BSPCDescription TheDriverDescription = BSPC_DESCRIPTION("\x14" "PCPartitioningFormat", "\x07" "RawDisk");
