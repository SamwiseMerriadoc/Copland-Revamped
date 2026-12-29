/*
 * bs_pcvol.h: the mark that says "this partition holds a FAT or ISO 9660 volume: show it as a read-only Mac
 * volume". BSPCPar (PC partitions) and BSPCVolPar (disks and CDs without a partition table) set it; the
 * mapping plug-in BSPCVolStore takes a partition that has it.
 *
 * The mark sits in the partition's name behind the string "BSPCPar partition" (bs_pc.h), so that BSPCSubStore
 * still recognizes the partition: without BSPCVolStore it stays a read-only PC partition, and D11E4's
 * BSSubStore, which would write, never gets it.
 *   name[0..17]  "BSPCPar partition" and its NUL
 *   name[20..23] "PCV1"
 *   name[24..27] bytes of one block of the parent Store, big-endian (512 or 2,048)
 */
#ifndef COPLAND_BS_PCVOL_H
#define COPLAND_BS_PCVOL_H

#include "bs_pc.h"

enum {
    kBSPCVolTagAt = 20,
    kBSPCVolRecognized = 4 /* above BSPCSubStore's 3 */
};

static inline void bspcvol_mark(BSPartitionDescriptor *d, uint32_t blockSize)
{
    static const char name[] = BSPC_MARK_NAME;
    uint32_t i;

    d->reserved1 = BSPC_MARK_BYTE;
    for (i = 0; i < sizeof name; i++)
        d->name[i] = (uint8_t)name[i];
    d->name[kBSPCVolTagAt] = 'P';
    d->name[kBSPCVolTagAt + 1] = 'C';
    d->name[kBSPCVolTagAt + 2] = 'V';
    d->name[kBSPCVolTagAt + 3] = '1';
    for (i = 0; i < 4u; i++)
        d->name[kBSPCVolTagAt + 4u + i] = (uint8_t)(blockSize >> (24u - 8u * i));
}

/* The parent's block size of a marked partition, or 0 if the partition has no mark. */
static inline uint32_t bspcvol_marked(const BSPartitionDescriptor *d)
{
    const uint8_t *t = d->name + kBSPCVolTagAt;
    uint32_t bs;

    if (!bspc_marked(d) || t[0] != 'P' || t[1] != 'C' || t[2] != 'V' || t[3] != '1')
        return 0;
    bs = ((uint32_t)t[4] << 24) | ((uint32_t)t[5] << 16) | ((uint32_t)t[6] << 8) | t[7];
    return bs == 512u || bs == 2048u ? bs : 0u;
}

#endif /* COPLAND_BS_PCVOL_H */
