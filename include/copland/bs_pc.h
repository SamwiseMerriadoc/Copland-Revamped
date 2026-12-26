/*
 * bs_pc.h: what the PC partitioning plug-in (BSPCPar) and its sub-store (BSPCSubStore) share: the mark that
 * tells a partition of a PC disk, the plug-in description and the Block Storage values both need.
 */
#ifndef COPLAND_BS_PC_H
#define COPLAND_BS_PC_H

#include "block_storage_server_d11e4.h"

/* BSPartitionDescriptor of a PC partition: reserved1 = 'P' (BSApplePar puts the boot byte there, 0 or 1) and
 * a name that starts "BSPCPar". BSPCSubStore takes a partition with both, and no other. */
#define BSPC_MARK_BYTE 0x50u
#define BSPC_MARK_NAME "BSPCPar partition"

enum {
    kBSPCParamErr = -50,
    kBSPCWriteProtected = -44 /* wPrErr */
};
enum { kBSPCStatusDone = 1, kBSPCStatusError = 3, kBSPCStatusNotStarted = 4 };
enum { kBSPCInterface = 0x02011996u };
enum { kBSPCModelRecognized = 3 }; /* above BSSubStore's 1 */

static inline int bspc_marked(const BSPartitionDescriptor *d)
{
    static const char name[] = BSPC_MARK_NAME;
    uint32_t i;

    if (d->reserved1 != BSPC_MARK_BYTE)
        return 0;
    for (i = 0; i < sizeof name; i++) {
        if (d->name[i] != (uint8_t)name[i])
            return 0;
    }
    return 1;
}

/* 'pdes' plug-in description, as D11E4's Block Storage plug-ins lay theirs out (BSSubStore and BSApplePar,
 * VERIFIED): the first name is the description's own, the second is what DriverFamilyMatching compares with
 * the node ("RawDisk" for a partitionable Store). */
typedef struct {
    uint32_t signature;
    uint32_t version;
    uint8_t nameInfoStr[32];
    uint32_t numVersion;
    uint32_t runtimeFlags;
    uint8_t driverName[32];
    uint32_t reserved[8];
    uint32_t nServices;
    uint32_t serviceCategory;
    uint32_t serviceType;
    uint32_t serviceVersion;
} BSPCDescription;
BSD_STATIC_ASSERT(sizeof(BSPCDescription) == 0x80, pc_desc);

#define BSPC_DESCRIPTION(info, match)                                                                          \
    { 0x70646573u, 1u, info, 0x01000000u, 0x24u, match, { 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u }, 1u, 0x626C6F6Bu,  \
      0u, 0u }

#endif /* COPLAND_BS_PC_H */
