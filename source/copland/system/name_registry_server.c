/*
 * name_registry_server.c
 * Core server bootstrap and transaction coordinator for :NameRegistryServices.c
 */
#include "name_registry_server.h"

static LockID gRegistryLock = 0;
static PortID gRegistryPort = 0;

OSStatus InstallNameRegistry(void) {
    OSStatus err = CreateLock(&gRegistryLock);
    if (err != noErr) return err;
    err = CreatePort(&gRegistryPort);
    if (err != noErr) return err;
    err = CreateObject(gRegistryPort, NULL, &gRegistryID);
    if (err != noErr) return err;
    gEntryNodeIDCounter = 1;
    gTransactionRefCounter = 1;
    return noErr;
}

OSStatus s_RegBeginTransaction(RegTransactionID *txnID) {
    if (!txnID) return kParamErr;
    BeginLockedSection(gRegistryLock);
    *txnID = gTransactionRefCounter++;
    EndLockedSection(gRegistryLock);
    return noErr;
}

OSStatus s_RegCommitTransaction(RegTransactionID txnID) {
    if (txnID == 0) return kParamErr;
    BeginLockedSection(gRegistryLock);
    EndLockedSection(gRegistryLock);
    return noErr;
}

OSStatus s_RegAbortTransaction(RegTransactionID txnID) {
    if (txnID == 0) return kParamErr;
    BeginLockedSection(gRegistryLock);
    EndLockedSection(gRegistryLock);
    return noErr;
}
