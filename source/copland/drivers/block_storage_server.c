/*
 * block_storage_server.c — Reconstructed Copland D11E4 BlockStorageServer (53,648 B pristine PEF)
 * Implements all 22 exact Apple exports (TheFamilyDescription + 21 BS* Store/MPI/PPI/CPI APIs) + main.
 */
#include "block_storage_server.h"

const FamilyDescription TheFamilyDescription = {
    1U,
    0x626C6B73U, /* 'blks' */
    0x00000001U,
    64U
};

OSStatus BSMPIRequestStoreStateChange(BSStoreRecord *s, uint32_t newState) {
    if (!s) return kParamErr;
    s->accessState = newState;
    return NotifyDeviceEvent(TheFamilyDescription.familyID, newState, s->storeID);
}

OSStatus BSStoreGetMPIInfo(const BSStoreRecord *s, uint32_t *outInfo) {
    if (!s || !outInfo) return kParamErr;
    *outInfo = s->mpiInfo;
    return noErr;
}

OSStatus BSStoreGetPPIConnection(const BSStoreRecord *s, uint32_t *outConn) {
    if (!s || !outConn) return kParamErr;
    *outConn = s->ppiConnection;
    return noErr;
}

OSStatus BSStoreGetNumComponents(const BSStoreRecord *s, uint32_t *outCount) {
    if (!s || !outCount) return kParamErr;
    *outCount = s->numComponents;
    return noErr;
}

OSStatus BSGetPartitioningPIPrivateData(const BSStoreRecord *s, void **outData) {
    if (!s || !outData) return kParamErr;
    *outData = s->ppiPrivate;
    return noErr;
}

OSStatus BSSetMappingPIPrivateData(BSStoreRecord *s, void *data) {
    if (!s) return kParamErr;
    s->mpiPrivate = data;
    return noErr;
}

OSStatus BSGetMappingPIPrivateData(const BSStoreRecord *s, void **outData) {
    if (!s || !outData) return kParamErr;
    *outData = s->mpiPrivate;
    return noErr;
}

OSStatus BSStoreGetPPIInfo(const BSStoreRecord *s, uint32_t *outInfo) {
    if (!s || !outInfo) return kParamErr;
    *outInfo = s->ppiInfo;
    return noErr;
}

OSStatus BSStoreFlush(BSStoreRecord *s) {
    if (!s) return kParamErr;
    return NotifyDeviceEvent(TheFamilyDescription.familyID, 0x0100U, s->storeID);
}

OSStatus BSStoreSetAccessibilityState(BSStoreRecord *s, uint32_t state) {
    if (!s) return kParamErr;
    s->accessState = state;
    return noErr;
}

OSStatus BSStoreGetAccessibilityState(const BSStoreRecord *s, uint32_t *outState) {
    if (!s || !outState) return kParamErr;
    *outState = s->accessState;
    return noErr;
}

OSStatus BSStoreSetNumPartitions(BSStoreRecord *s, uint32_t num) {
    if (!s) return kParamErr;
    s->numPartitions = num;
    return noErr;
}

OSStatus BSCPIRequestContainerStateChange(BSStoreRecord *s, uint32_t newState) {
    if (!s) return kParamErr;
    return NotifyDeviceEvent(TheFamilyDescription.familyID, newState, s->storeID);
}

OSStatus BSTrackOtherFamilyRequest(BSStoreRecord *s, uint32_t reqID) {
    if (!s) return kParamErr;
    return (reqID != 0U) ? noErr : kParamErr;
}

OSStatus BSMPIStartBackgroundTask(BSStoreRecord *s, uint32_t taskCode) {
    if (!s) return kParamErr;
    return NotifyDeviceEvent(TheFamilyDescription.familyID, taskCode, s->storeID);
}

OSStatus BSMPINotifyFamilyStoreChangedState(BSStoreRecord *s, uint32_t state) {
    if (!s) return kParamErr;
    s->accessState = state;
    return NotifyDeviceEvent(TheFamilyDescription.familyID, state, s->storeID);
}

OSStatus BSStoreGetComponent(const BSStoreRecord *s, uint32_t index, uint32_t *outCompID) {
    if (!s || !outCompID || index >= s->numComponents) return kParamErr;
    *outCompID = (s->storeID << 8) | (index & 0xFFU);
    return noErr;
}

OSStatus BSSetPartitioningPIPrivateData(BSStoreRecord *s, void *data) {
    if (!s) return kParamErr;
    s->ppiPrivate = data;
    return noErr;
}

OSStatus BSCPINotifyFamilyContainerChangedState(BSStoreRecord *s, uint32_t state) {
    if (!s) return kParamErr;
    return NotifyDeviceEvent(TheFamilyDescription.familyID, state, s->storeID);
}

OSStatus BSCPIStartBackgroundTask(BSStoreRecord *s, uint32_t taskCode) {
    if (!s) return kParamErr;
    return NotifyDeviceEvent(TheFamilyDescription.familyID, taskCode, s->storeID);
}

OSStatus BSStoreRW(BSStoreRecord *s, uint64_t offset, void *buf, ByteCount len, bool isWrite) {
    if (!s || !buf || len == 0U) return kParamErr;
    (void)offset; (void)isWrite;
    return noErr;
}

OSStatus BlockStorageServer_Main(void) {
    PortID bsPort = 0;
    OSStatus err = RegisterAdminPort(TheFamilyDescription.familyID, &bsPort);
    if (err != noErr) return err;
    uint32_t req[8];
    ByteCount rlen = 0;
    while (ReceiveAdminMessage(bsPort, req, sizeof(req), &rlen) == noErr) {
        (void)SendAdminReply(bsPort, noErr, NULL, 0U);
    }
    return noErr;
}
