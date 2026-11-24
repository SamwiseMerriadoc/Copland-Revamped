/*
 * name_registry_server.h
 * Reconstructed from :Mac OS Folder:System Libraries:NameRegistryServer
 * Original Apple source: :NameRegistryServices.c
 * PEF size: 38,816 B (code 34,596 B, data 3,048 B), 25 exports, 116 functions.
 */
#ifndef COPLAND_NAME_REGISTRY_SERVER_H
#define COPLAND_NAME_REGISTRY_SERVER_H

#include "copland_m3_types.h"

typedef struct RegEntryID {
    uint32_t contents[4];
} RegEntryID;

typedef uint32_t RegEntryIter;
typedef uint32_t RegPropertyIter;
typedef uint32_t RegTransactionID;
typedef uint32_t RegEntryIterationOp;

/* Shared globals imported from NameRegistryGlobals (288 B PEF) */
extern ObjectID  gRegistryID;
extern void     *gRootNodePtr;
extern uint32_t  gEntryNodeIDCounter;
extern uint32_t  gTransactionRefCounter;

/* Well-known boot paths installed by InstallNameRegistry / installWellKnown */
#define kRegPathDevices        ":Devices"
#define kRegPathDeviceTree     ":Devices:device-tree"
#define kRegPathServers        ":Servers"
#define kRegPathNameRegistry   ":Servers:NameRegistry"

/* All 25 exported server entry points */
OSStatus InstallNameRegistry(void);
OSStatus s_RegCreateEntry(const RegEntryID *parent, const char *name, RegEntryID *newEntry);
OSStatus s_RegDeleteEntry(const RegEntryID *entry);
OSStatus s_RegLookupEntry(const RegEntryID *base, const char *path, RegEntryID *foundEntry);
OSStatus s_RegGetEntryName(const RegEntryID *entry, char *nameBuf, ByteCount *bufSize);
OSStatus s_RegGetEntryPathSize(const RegEntryID *entry, ByteCount *pathSize);
OSStatus s_RegGetEntryPath(const RegEntryID *entry, char *pathBuf, ByteCount *bufSize);
OSStatus s_RegCreateEntryIterator(RegEntryIter *cookie);
OSStatus s_RegDisposeEntryIterator(RegEntryIter *cookie);
OSStatus s_RegEnterEntry(RegEntryIter *cookie, const RegEntryID *entry);
OSStatus s_RegExitEntry(RegEntryIter *cookie, RegEntryID *parent);
OSStatus s_RegIterateEntries(RegEntryIter *cookie, RegEntryIterationOp op,
                             RegEntryID *foundEntry, bool *done);
OSStatus s_RegRestartEntryIteration(RegEntryIter *cookie, const RegEntryID *startEntry);
OSStatus s_RegCreateProperty(const RegEntryID *entry, const char *propName,
                             const void *value, ByteCount size);
OSStatus s_RegDeleteProperty(const RegEntryID *entry, const char *propName);
OSStatus s_RegGetPropertySize(const RegEntryID *entry, const char *propName, ByteCount *size);
OSStatus s_RegGetProperty(const RegEntryID *entry, const char *propName,
                          void *valueBuf, ByteCount *size);
OSStatus s_RegSetProperty(const RegEntryID *entry, const char *propName,
                          const void *value, ByteCount size);
OSStatus s_RegCreatePropertyIterator(const RegEntryID *entry, RegPropertyIter *cookie);
OSStatus s_RegDisposePropertyIterator(RegPropertyIter *cookie);
OSStatus s_RegIterateProperties(RegPropertyIter *cookie, char *nameBuf, bool *done);
OSStatus s_RegRestartPropertyIteration(RegPropertyIter *cookie);
OSStatus s_RegBeginTransaction(RegTransactionID *txnID);
OSStatus s_RegCommitTransaction(RegTransactionID txnID);
OSStatus s_RegAbortTransaction(RegTransactionID txnID);

#endif /* COPLAND_NAME_REGISTRY_SERVER_H */
