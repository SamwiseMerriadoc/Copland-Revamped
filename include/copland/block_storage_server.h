#ifndef COPLAND_BLOCK_STORAGE_SERVER_H
#define COPLAND_BLOCK_STORAGE_SERVER_H
#include "a3_common.h"

#define kBSBlockBackingMagic 0x4253494FU /* 'BSIO' */

typedef OSStatus (*BSBlockIOFn)(void *ctx, uint64_t offset, void *buf, ByteCount len, bool isWrite);

typedef struct BSBlockBackingOps {
    uint32_t    magic;
    uint32_t    sectorSize;
    uint64_t    totalBytes;
    void       *ctx;
    BSBlockIOFn ioFn;
} BSBlockBackingOps;

typedef struct BSStoreRecord {
    uint32_t storeID;
    uint32_t accessState;
    uint32_t numPartitions;
    uint32_t numComponents;
    void    *mpiPrivate;
    void    *ppiPrivate;
    uint32_t ppiConnection;
    uint32_t mpiInfo;
    uint32_t ppiInfo;
} BSStoreRecord;

extern const FamilyDescription TheFamilyDescription;

OSStatus BSMPIRequestStoreStateChange(BSStoreRecord *s, uint32_t newState);
OSStatus BSStoreGetMPIInfo(const BSStoreRecord *s, uint32_t *outInfo);
OSStatus BSStoreGetPPIConnection(const BSStoreRecord *s, uint32_t *outConn);
OSStatus BSStoreGetNumComponents(const BSStoreRecord *s, uint32_t *outCount);
OSStatus BSGetPartitioningPIPrivateData(const BSStoreRecord *s, void **outData);
OSStatus BSSetMappingPIPrivateData(BSStoreRecord *s, void *data);
OSStatus BSGetMappingPIPrivateData(const BSStoreRecord *s, void **outData);
OSStatus BSStoreGetPPIInfo(const BSStoreRecord *s, uint32_t *outInfo);
OSStatus BSStoreFlush(BSStoreRecord *s);
OSStatus BSStoreSetAccessibilityState(BSStoreRecord *s, uint32_t state);
OSStatus BSStoreGetAccessibilityState(const BSStoreRecord *s, uint32_t *outState);
OSStatus BSStoreSetNumPartitions(BSStoreRecord *s, uint32_t num);
OSStatus BSCPIRequestContainerStateChange(BSStoreRecord *s, uint32_t newState);
OSStatus BSTrackOtherFamilyRequest(BSStoreRecord *s, uint32_t reqID);
OSStatus BSMPIStartBackgroundTask(BSStoreRecord *s, uint32_t taskCode);
OSStatus BSMPINotifyFamilyStoreChangedState(BSStoreRecord *s, uint32_t state);
OSStatus BSStoreGetComponent(const BSStoreRecord *s, uint32_t index, uint32_t *outCompID);
OSStatus BSSetPartitioningPIPrivateData(BSStoreRecord *s, void *data);
OSStatus BSCPINotifyFamilyContainerChangedState(BSStoreRecord *s, uint32_t state);
OSStatus BSCPIStartBackgroundTask(BSStoreRecord *s, uint32_t taskCode);
OSStatus BSStoreRW(BSStoreRecord *s, uint64_t offset, void *buf, ByteCount len, bool isWrite);
/* Freestanding 64-by-32-bit unsigned remainder. Used instead of the C '%' operator on uint64_t,
 * which GCC lowers to libgcc's __umoddi3 on PPC32; no Copland D11E4 CFM library exports that. */
uint32_t BSUInt64ModUInt32(uint64_t n, uint32_t d);
OSStatus BlockStorageServer_Main(void);
#endif
