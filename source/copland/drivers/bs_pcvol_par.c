/*
 * bs_pcvol_par.c: the Block Storage partitioning plug-in of a PC disk or CD that has no partition table
 * (Mac OS Folder:Hardware Support:BSPCVolPar): a FAT "super floppy" (a USB stick or a card formatted as one
 * volume) and a CD in ISO 9660 form. Project-authored C99; no Apple code.
 *
 * It publishes one partition, the whole Store, marked for BSPCVolStore (bs_pcvol.h). Its certainty is 1,
 * below every plug-in that reads a partition table, and it answers 0 for every disk of the Mac's own.
 *
 * Examine and Init run on the server's expert task, where a long wait holds up every other device: at most two
 * reads of the disk, done once (Examine keeps its answer for the Init of the same connection).
 *
 * READ ONLY: no call that writes a Store is imported.
 */
#include <stddef.h>
#include <stdint.h>

#include "bs_pcvol.h"
#include "pc_volume_probe.h"

/* BlockStorage */
extern BSOSStatus BSStoreConnRead(uint32_t connection, uint32_t offsetHi, uint32_t offsetLo, uint32_t bytes,
                                  void *buffer);
extern BSOSStatus BSStoreConnGetInfo(uint32_t connection, void *info);
/* Pools */
extern void *PoolAllocateDefault(uint32_t byteSize, uint8_t clear);
extern BSOSStatus PoolDeallocate(void *address);

/* BSStoreInfo as the client library fills it: storeSize at +0x0C, readBlockSize at +0x14 (both UInt64). */
enum { kVPInfoBytes = 0x400, kVPSizeAt = 0x0C, kVPBlockAt = 0x14, kVPCertainty = 1 };

typedef struct {
    BSUInt64 bytes;
    uint32_t blockSize;
} VPVolume;

/* The last Examine, for the Init that follows it on the same task. */
static struct {
    uint32_t connection, valid;
    VPVolume volume;
} gLast;

static uint32_t vp_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

/* 1 if the Store behind the connection is one PC volume. */
static int vp_look(uint32_t connection, VPVolume *v)
{
    uint8_t *work = (uint8_t *)PoolAllocateDefault(kVPInfoBytes + PCVP_HEAD_BYTES, 1);
    uint8_t *info = work, *data;
    int found = 0;

    if (work == NULL)
        return 0;
    data = work + kVPInfoBytes;
    if (BSStoreConnGetInfo(connection, info) == 0 && vp_be32(info + kVPBlockAt) == 0) {
        uint32_t bs = vp_be32(info + kVPBlockAt + 4);

        v->blockSize = bs;
        v->bytes.hi = vp_be32(info + kVPSizeAt);
        v->bytes.lo = vp_be32(info + kVPSizeAt + 4);
        /* at least the head, at most 2 TB */
        if ((bs == 512u || bs == 2048u) && v->bytes.hi < 512u && (v->bytes.hi != 0 || v->bytes.lo >= PCVP_HEAD_BYTES) &&
            BSStoreConnRead(connection, 0, 0, PCVP_HEAD_BYTES, data) == 0 && !pcvp_mac(data)) {
            if (pcvp_fat_boot(data))
                found = 1;
            else if ((v->bytes.hi != 0 || v->bytes.lo >= PCVP_ISO_AT + PCVP_ISO_BYTES) &&
                     BSStoreConnRead(connection, 0, PCVP_ISO_AT, PCVP_ISO_BYTES, data) == 0)
                found = pcvp_iso(data);
        }
    }
    (void)PoolDeallocate(work);
    return found;
}

BSOSStatus VPExamine(uint32_t connection, uint32_t *certainty)
{
    gLast.valid = 0;
    *certainty = 0;
    if (vp_look(connection, &gLast.volume)) {
        gLast.connection = connection;
        gLast.valid = 1;
        *certainty = kVPCertainty;
    }
    return 0;
}

BSOSStatus VPInit(BSStore *store)
{
    uint32_t connection = BSStoreGetPPIConnection(store);
    VPVolume *v = (VPVolume *)PoolAllocateDefault(sizeof *v, 1);

    if (v == NULL)
        return kBSErrNoMemory;
    if (gLast.valid != 0 && gLast.connection == connection)
        *v = gLast.volume;
    else if (!vp_look(connection, v)) {
        (void)PoolDeallocate(v);
        return kBSErrIOFailed;
    }
    gLast.valid = 0;
    BSSetPartitioningPIPrivateData(store, v);
    BSStoreSetNumPartitions(store, 1u);
    return 0;
}

BSOSStatus VPCleanup(BSStore *store)
{
    VPVolume *v = (VPVolume *)BSGetPartitioningPIPrivateData(store);

    if (v != NULL) {
        BSSetPartitioningPIPrivateData(store, NULL);
        (void)PoolDeallocate(v);
    }
    return 0;
}

BSOSStatus VPInitializeMap(BSStore *store)
{
    (void)store;
    return kBSPCWriteProtected;
}

BSOSStatus VPGetInfo(BSStore *store, BSStorePPIInfo *info)
{
    if (BSGetPartitioningPIPrivateData(store) == NULL || info == NULL)
        return kBSPCParamErr;
    info->numPartitions = 1;
    info->maxPartitions = 1;
    return 0;
}

BSOSStatus VPGetEntry(BSStore *store, uint32_t entryNum, BSPartitionDescriptor *desc)
{
    static const char type[] = "PC_Volume";
    VPVolume *v = (VPVolume *)BSGetPartitioningPIPrivateData(store);
    uint8_t *raw = (uint8_t *)desc;
    uint32_t i;

    if (v == NULL || desc == NULL || entryNum != 0)
        return kBSPCParamErr;
    for (i = 0; i < sizeof *desc; i++)
        raw[i] = 0;
    desc->len = v->bytes;
    desc->reserved2 = 0x11; /* one component */
    bspcvol_mark(desc, v->blockSize);
    for (i = 0; i < sizeof type; i++)
        desc->typeName[i] = (uint8_t)type[i];
    return 0;
}

BSOSStatus VPSetEntry(BSStore *store, uint32_t entryNum, BSPartitionDescriptor *desc)
{
    (void)store;
    (void)entryNum;
    (void)desc;
    return kBSPCWriteProtected;
}

/* Writable data, so the function pointers stay relocations that elf2pef turns into TVectors. */
BSStorePartitioningOps BlockStoragePartitioningPIOps = {
    { kBSPCInterface, 0u, 0u, 0u },
    (const void *)VPExamine,
    (const void *)VPInit,
    (const void *)VPCleanup,
    (const void *)VPInitializeMap,
    (const void *)VPGetInfo,
    (const void *)VPGetEntry,
    (const void *)VPSetEntry
};

const BSPCDescription TheDriverDescription = BSPC_DESCRIPTION("\x0E" "PCVolumeFormat", "\x07" "RawDisk");
