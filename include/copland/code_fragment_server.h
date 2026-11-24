/*
 * code_fragment_server.h
 * Reconstructed from :Mac OS Folder:System Libraries:CodeFragmentServer
 * Original Apple build tree: 18 source files under :Sources: and :V0Stuff:
 * PEF size: 214,224 B (code 146,520 B, data 65,152 B), 21 exports, 231 functions.
 */
#ifndef COPLAND_CODE_FRAGMENT_SERVER_H
#define COPLAND_CODE_FRAGMENT_SERVER_H

#include "copland_m3_types.h"

#define kCFragContainerTagPEF   "cfm pef "
#define kCFragContainerTagWPEF  "cfm wpef"

typedef uint32_t CFragConnectionID;
typedef uint32_t CFragClosureID;
typedef uint32_t CFragContainerID;
typedef uint32_t CFragContextID;

typedef struct CFragBootHooks {
    OSStatus (*openContainer)(const void *loc, CFragContainerID *outID);
    OSStatus (*prepareBootClosure)(KernelProcessID procID, CFragClosureID *outClosure);
} CFragBootHooks;

extern CFragBootHooks gCFragBootHooks;

/* Initialization & Container Handler */
OSStatus CFragPrimaryInitialization(void);
OSStatus CFragSecondaryInitialization(void);
OSStatus PEF_OpenContainer(const void *containerData, ByteCount length, CFragContainerID *outID);

/* All 17 exported inspection & symbol resolution RPCs */
OSStatus _sCFragFindNamedSymbol(CFragConnectionID connID, const char *symName, LogicalAddress *symAddr, uint8_t *symClass);
OSStatus _sCFragGetIndexedSymbol(CFragConnectionID connID, ItemCount index, char *symName, LogicalAddress *symAddr, uint8_t *symClass);
OSStatus _sCFragGetContainersInSystem(ItemCount *count, CFragContainerID *ids);
OSStatus _sCFragGetPartialContainersInSystem(ItemCount start, ItemCount maxCount, ItemCount *actual, CFragContainerID *ids);
OSStatus _sCFragGetClosuresInProcess(KernelProcessID procID, ItemCount *count, CFragClosureID *ids);
OSStatus _sCFragGetPartialClosuresInProcess(KernelProcessID procID, ItemCount start, ItemCount maxCount, ItemCount *actual, CFragClosureID *ids);
OSStatus _sCFragGetConnectionsInProcess(KernelProcessID procID, ItemCount *count, CFragConnectionID *ids);
OSStatus _sCFragGetPartialConnectionsInProcess(KernelProcessID procID, ItemCount start, ItemCount maxCount, ItemCount *actual, CFragConnectionID *ids);
OSStatus _sCFragGetConnectionsInClosure(CFragClosureID closureID, ItemCount *count, CFragConnectionID *ids);
OSStatus _sCFragGetPartialConnectionsInClosure(CFragClosureID closureID, ItemCount start, ItemCount maxCount, ItemCount *actual, CFragConnectionID *ids);
OSStatus _sCFragGetConnectionsToContainer(CFragContainerID contID, ItemCount *count, CFragConnectionID *ids);
OSStatus _sCFragGetPartialConnectionsToContainer(CFragContainerID contID, ItemCount start, ItemCount maxCount, ItemCount *actual, CFragConnectionID *ids);
OSStatus _sCFragGetContainerInfo(CFragContainerID contID, void *infoBuf, ByteCount infoSize);
OSStatus _sCFragGetProcessInfo(KernelProcessID procID, void *infoBuf, ByteCount infoSize);
OSStatus _sCFragGetClosureInfo(CFragClosureID closureID, void *infoBuf, ByteCount infoSize);
OSStatus _sCFragGetConnectionInfo(CFragConnectionID connID, void *infoBuf, ByteCount infoSize);
OSStatus _sCFragGetSectionInfo(CFragConnectionID connID, ItemCount secIndex, void *infoBuf, ByteCount infoSize);

#endif /* COPLAND_CODE_FRAGMENT_SERVER_H */
