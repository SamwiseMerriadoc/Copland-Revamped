/*
 * block_storage_server_d11e4.h — D11E4-matching reconstruction of the Block Storage family server
 * (Mac OS Folder:Hardware Support:BlockStorageServer).
 *
 * Reference binary: D11E4 BlockStorageServer PEF, 53,648 B, SHA-256 2fceaa22... (pristine D11E4 hash
 * manifest), an MrC debug build (".debug::" traceback names, DebugAssert with source line numbers).
 * Original sources, from its assert strings: BSExpert.c, BSNavigationServer.c, BSNotification.c,
 * BSServer.c, BSServerStoreConnGoToState.c, BSServerStoreConnRW.c, BSServerStoreLib.c, BSServerStoreRW.c,
 * BSStoreAccess.c.
 *
 * Public types follow the D11E4-era DDK 0.4 headers (assets/reference/d11e4_headers/BlockStorage.h,
 * BlockStoragePlugin.h); every structure the server lays out itself has its size and field offsets
 * checked below against the offsets the D11E4 code uses (VERIFIED by disassembly, 2026-12-06).
 * Where D11E4 departs from the DDK 0.4 header this file follows D11E4 and says so.
 *
 * Reconstruction notes and evidence: documentation/research/findings/BlockStorageServer_D11E4_Rebuild.md
 */
#ifndef COPLAND_BLOCK_STORAGE_SERVER_D11E4_H
#define COPLAND_BLOCK_STORAGE_SERVER_D11E4_H

#include <stddef.h>
#include <stdint.h>

/* C99 compile-time layout check. The layouts are D11E4's 32-bit PowerPC ones; on a host with wider
 * pointers (editor analysis, host tools) the checks are skipped. */
#if defined(UINTPTR_MAX) && UINTPTR_MAX == 0xFFFFFFFFu
#define BSD_STATIC_ASSERT(cond, tag) typedef char bsd_static_assert_##tag[(cond) ? 1 : -1]
#else
#define BSD_STATIC_ASSERT(cond, tag) typedef char bsd_static_assert_##tag[1]
#endif

typedef int32_t  BSOSStatus;
typedef uint32_t BSObjectID;
typedef uint32_t BSPortID;
typedef uint32_t BSTaskID;
typedef uint32_t BSKernelQueueID;
typedef uint32_t BSAccessibilityState;
typedef uint32_t BSIOStatus;            /* 1 = finished now, 2 = pending (queued), else failed */
typedef uint8_t  BSBoolean;

enum {
    kBSIOStatusDone    = 1,
    kBSIOStatusPending = 2,
    kBSIOStatusError   = 3
};

/* Block Storage result codes as D11E4's server returns them (values VERIFIED from the binary). */
enum {
    kBSErrStoreNotFound      = 0x2CF00001,
    kBSErrNoPartitioningPI   = 0x2CF08002,
    kBSErrStoreBusy          = 0x34F00001,
    kBSErrStoreInUse         = 0x34F10002,
    kBSErrUnimplemented      = 0x44F00001,
    kBSErrNoMemory           = 0x54F00001,
    kBSErrBadMessage         = 0x64F00001,
    kBSErrConnNotFound       = 0x64F00002,
    kBSErrBadComponent       = 0x64F10002,
    kBSErrBadState           = 0x64F10005,
    kBSErrIOFailed           = 0x6CF10002,
    kBSErrNotPartitioned     = 0x6CF18001
};

/* Accessibility states (D11E4 values used by ServerBSStoreConnGoToAccessibilityState). */
enum {
    kBSStateOffline   = 0x00000000,
    kBSState01        = 0x01000000,
    kBSState0A        = 0x0A000000,
    kBSStateOnline    = 0x0FFFFFFF
};

typedef struct BSRegEntryID {            /* NameRegistry RegEntryID / RegEntryRef: 16 bytes */
    uint32_t contents[4];
} BSRegEntryID;

typedef char BSStoreID[12];

typedef struct BSUInt64 {                /* Apple UInt64/UnsignedWide: two words, 4-byte aligned */
    uint32_t hi;
    uint32_t lo;
} BSUInt64;

typedef struct BSStoreFormatInfo {
    uint32_t formatType;
    BSUInt64 formatSize;
    uint32_t formatNum;
} BSStoreFormatInfo;
BSD_STATIC_ASSERT(sizeof(BSStoreFormatInfo) == 16, fmtinfo);

/* BSStoreMPIInfo (DDK 0.4). D11E4 copies byte 34 ("reserved1" in DDK 0.4) into the client's
 * BSStoreInfo.isBootDevice. */
typedef struct BSStoreMPIInfo {
    BSAccessibilityState curState;           /* +0  */
    BSUInt64             storeSize;          /* +4  */
    BSUInt64             readBlockSize;      /* +12 */
    BSUInt64             writeBlockSize;     /* +20 */
    BSBoolean            isEjectable;        /* +28 */
    BSBoolean            isWriteable;        /* +29 */
    BSBoolean            hasAutoEjectHardware;/* +30 */
    BSBoolean            isFormattable;      /* +31 */
    BSBoolean            isPartitionable;    /* +32 */
    BSBoolean            isFilesystem;       /* +33 */
    BSBoolean            isBootDevice;       /* +34 (DDK 0.4: reserved1) */
    BSBoolean            reserved2;          /* +35 */
    BSStoreFormatInfo    curFormat;          /* +36 */
    BSStoreFormatInfo    possibleFormats[8]; /* +52 */
    char                 name[48];           /* +180 */
} BSStoreMPIInfo;
BSD_STATIC_ASSERT(sizeof(BSStoreMPIInfo) == 0xE4, mpiinfo);
BSD_STATIC_ASSERT(offsetof(BSStoreMPIInfo, name) == 180, mpiinfo_name);

typedef struct BSStorePPIInfo {
    uint32_t numPartitions;
    uint32_t maxPartitions;
} BSStorePPIInfo;

/* BSPartitionDescriptor (DDK 0.4). D11E4 treats the low nibble of reserved2 as the number of
 * components the destination Store needs (GetReadyStoreForPartition). */
typedef struct BSPartitionDescriptor {
    uint32_t  entryNum;          /* +0  */
    BSUInt64  start;             /* +4  */
    BSUInt64  len;               /* +12 */
    BSStoreID destStoreID;       /* +20 */
    BSBoolean isPartitionable;   /* +32 */
    BSBoolean isFilesystem;      /* +33 */
    BSBoolean reserved1;         /* +34 */
    BSBoolean reserved2;         /* +35 */
    uint8_t   name[256];         /* +36  Str255 */
    uint8_t   typeName[33];      /* +292 Str32 */
} BSPartitionDescriptor;
BSD_STATIC_ASSERT(sizeof(BSPartitionDescriptor) == 0x148, partdesc);

enum { kBSComponentPhysical = 1, kBSComponentLogical = 2 };

typedef struct BSStoreMPIComponent {
    uint32_t              componentType;  /* +0  */
    BSUInt64              startingOffset; /* +4  */
    BSRegEntryID          sourceNode;     /* +12 */
    struct BSStore       *srcStore;       /* +28 */
    BSPartitionDescriptor partitionInfo;  /* +32 */
} BSStoreMPIComponent;
BSD_STATIC_ASSERT(sizeof(BSStoreMPIComponent) == 0x168, component);

typedef struct BSErrorList {
    BSUInt64            startingBlock; /* +0  */
    BSUInt64            length;        /* +8  */
    uint32_t            status;        /* +16 */
    BSOSStatus          error;         /* +20 */
    uint32_t            xferID;        /* +24 */
    struct BSErrorList *next;          /* +28 */
} BSErrorList;
BSD_STATIC_ASSERT(sizeof(BSErrorList) == 0x20, errlist);

/* Plug-in operation tables: a 16-byte BlockStoragePlugInInfo header, then CFM TVector pointers. */
typedef struct BSStoreMappingOps {
    uint32_t    header[4];
    const void *DeviceExamine; /* +16 (store, *confidence) */
    const void *Init;          /* +20 (store) */
    const void *Cleanup;       /* +24 (store) */
    const void *IO;            /* +28 (store, blocks, memory, request, options, **errors) */
    const void *Flush;         /* +32 (store, request, **errors) */
    const void *AddComponent;  /* +36 */
    const void *GotoState;     /* +40 (store, state) */
    const void *Format;        /* +44 */
    const void *GetInfo;       /* +48 (store, *BSStoreMPIInfo) */
    const void *ioCompletion;  /* +52 (store, privateData, errors, status, **newErrors) */
} BSStoreMappingOps;
BSD_STATIC_ASSERT(sizeof(BSStoreMappingOps) == 0x38, mapops);

typedef struct BSStorePartitioningOps {
    uint32_t    header[4];
    const void *Examine;       /* +16 (connection, *certainty) */
    const void *Init;          /* +20 (store) */
    const void *Cleanup;       /* +24 (store) */
    const void *InitializeMap; /* +28 */
    const void *GetInfo;       /* +32 (store, *BSStorePPIInfo) */
    const void *GetEntry;      /* +36 (store, entryNum, *BSPartitionDescriptor) */
    const void *SetEntry;      /* +40 (store, entryNum, *BSPartitionDescriptor) */
} BSStorePartitioningOps;
BSD_STATIC_ASSERT(sizeof(BSStorePartitioningOps) == 0x2C, partops);

/* Loaded plug-in records (GetPlugInList; sizes 200 and 188 VERIFIED). */
typedef struct BSMappingPlugIn {
    BSStoreMappingOps       ops;                 /* +0   copy of BlockStorageMappingPIOps */
    uint32_t                prepareOut1;         /* +56  CFragPrepareFragment out-arg 1 */
    uint32_t                connectionID;        /* +60  CFragPrepareFragment out-arg 2 */
    uint8_t                 driverDescription[128]; /* +64 TheDriverDescription */
    struct BSMappingPlugIn *next;                /* +192 */
    BSBoolean               selected;            /* +196 */
    uint8_t                 pad[3];
} BSMappingPlugIn;
BSD_STATIC_ASSERT(sizeof(BSMappingPlugIn) == 200, mappi);

typedef struct BSPartitioningPlugIn {
    BSStorePartitioningOps       ops;            /* +0 */
    uint32_t                     prepareOut1;    /* +44 */
    uint32_t                     connectionID;   /* +48 */
    uint8_t                      driverDescription[128]; /* +52 */
    struct BSPartitioningPlugIn *next;           /* +180 */
    BSBoolean                    selected;       /* +184 */
    uint8_t                      pad[3];
} BSPartitioningPlugIn;
BSD_STATIC_ASSERT(sizeof(BSPartitioningPlugIn) == 188, partpi);

typedef struct BSPlugInList {
    uint32_t              numMapping;      /* +0 */
    uint32_t              numPartitioning; /* +4 */
    BSMappingPlugIn      *mapping;         /* +8 */
    BSPartitioningPlugIn *partitioning;    /* +12 */
} BSPlugInList;

/* The Store record, 0x308 bytes (CreateStore: PoolAllocateResident(0x308, clear)). */
typedef struct BSStore {
    BSStoreID              storeID;          /* +0x000 */
    BSRegEntryID           regEntry;         /* +0x00C NameRegistry entry of this Store */
    uint8_t                reserved01C[16];  /* +0x01C not referenced by D11E4's server */
    BSAccessibilityState   curState;         /* +0x02C */
    uint32_t               numComponents;    /* +0x030 */
    uint32_t               numParents;       /* +0x034 */
    uint32_t               numChildren;      /* +0x038 */
    uint32_t               numConnections;   /* +0x03C open connections */
    uint32_t               ioRequestCount;   /* +0x040 incremented per BSStoreRW/BSStoreFlush (PM usage) */
    BSBoolean              readOnly;         /* +0x044 !MPI isWriteable */
    uint8_t                openMode;         /* +0x045 exclusivity bits 4/8 of the open options */
    BSBoolean              partitioned;      /* +0x046 a partitioning plug-in is attached */
    BSBoolean              isPhysical;       /* +0x047 created for a device node */
    BSBoolean              isPartitionable;  /* +0x048 */
    BSBoolean              isFilesystem;     /* +0x049 */
    BSBoolean              isEjectable;      /* +0x04A */
    uint8_t                pad04B;
    BSStoreMPIComponent   *components[16];   /* +0x04C */
    struct BSStore        *parents[16];      /* +0x08C */
    struct BSStore        *children[32];     /* +0x0CC */
    struct BSStore        *next;             /* +0x14C master store list */
    struct BSStore        *nrNext;           /* +0x150 Name Registry (top-level) store list */
    uint32_t               flags;            /* +0x154 ours (unused by D11E4): kBSStore... bits, see the .c */
    uint32_t               readBlockSize;    /* +0x158 U32SetU(MPI readBlockSize) */
    uint32_t               writeBlockSize;   /* +0x15C U32SetU(MPI writeBlockSize) */
    uint16_t               storeSize[4];     /* +0x160 MPI storeSize, copied as halfwords */
    uint32_t               numPartitions;    /* +0x168 */
    uint32_t               ppiConnection;    /* +0x16C BSStoreConnID the partitioning PI reads through */
    BSObjectID             adminObject;      /* +0x170 BSNotificationObject */
    uint32_t               pmMonitorRef;     /* +0x174 */
    void                  *mappingPrivate;   /* +0x178 */
    uint32_t               busy;             /* +0x17C ours (unused by D11E4): tasks holding this record */
    void                  *partitioningPrivate; /* +0x180 */
    BSStoreMappingOps      mappingOps;       /* +0x184 */
    BSStorePartitioningOps partitioningOps;  /* +0x1BC */
    char                   name[256];        /* +0x1E8 */
    uint8_t                storeType[8];     /* +0x2E8 "BSStoreType" property; never written */
    uint8_t                reserved2F0[0x18];/* +0x2F0 */
} BSStore;
BSD_STATIC_ASSERT(sizeof(BSStore) == 0x308, store);
BSD_STATIC_ASSERT(offsetof(BSStore, curState) == 0x2C, store_state);
BSD_STATIC_ASSERT(offsetof(BSStore, components) == 0x4C, store_comp);
BSD_STATIC_ASSERT(offsetof(BSStore, children) == 0xCC, store_children);
BSD_STATIC_ASSERT(offsetof(BSStore, next) == 0x14C, store_next);
BSD_STATIC_ASSERT(offsetof(BSStore, storeSize) == 0x160, store_size);
BSD_STATIC_ASSERT(offsetof(BSStore, adminObject) == 0x170, store_admin);
BSD_STATIC_ASSERT(offsetof(BSStore, mappingPrivate) == 0x178, store_mpriv);
BSD_STATIC_ASSERT(offsetof(BSStore, partitioningPrivate) == 0x180, store_ppriv);
BSD_STATIC_ASSERT(offsetof(BSStore, mappingOps) == 0x184, store_mops);
BSD_STATIC_ASSERT(offsetof(BSStore, partitioningOps) == 0x1BC, store_pops);
BSD_STATIC_ASSERT(offsetof(BSStore, name) == 0x1E8, store_name);
BSD_STATIC_ASSERT(offsetof(BSStore, storeType) == 0x2E8, store_type);

/* I/O notification queue (BSInitNotifyQueue: 5 words) and request block (0x30 bytes). */
typedef struct BSIORequestBlock BSIORequestBlock;
typedef struct BSNotifyQueue {
    uint32_t          count;        /* +0  outstanding requests */
    BSKernelQueueID   kernelQueue;  /* +4  completions from other families arrive here */
    BSIORequestBlock *head;         /* +8  pending list ("curQueue->head") */
    BSIORequestBlock *doneHead;     /* +12 finished list */
    BSIORequestBlock *doneTail;     /* +16 */
} BSNotifyQueue;
BSD_STATIC_ASSERT(sizeof(BSNotifyQueue) == 0x14, queue);

struct BSIORequestBlock {
    uint32_t          flags;         /* +0x00 bit 0 cleared on completion */
    BSStore          *store;         /* +0x04 Store this request was issued to */
    BSStore          *parentStore;   /* +0x08 Store of the parent request (0 = top level) */
    uint32_t          outstanding;   /* +0x0C child requests not yet finished */
    BSOSStatus        status;        /* +0x10 */
    BSErrorList      *errors;        /* +0x14 */
    void             *privateData;   /* +0x18 */
    uint32_t          reserved1C;    /* +0x1C */
    BSNotifyQueue    *queue;         /* +0x20 */
    BSIORequestBlock *parentRequest; /* +0x24 */
    BSIORequestBlock *next;          /* +0x28 */
    BSIORequestBlock *prev;          /* +0x2C */
};
BSD_STATIC_ASSERT(sizeof(BSIORequestBlock) == 0x30, request);

/* KernelNotification filled in by BSTrackOtherFamilyRequest (5 words). */
typedef struct BSKernelNotification {
    uint32_t        word0;
    uint32_t        word1;
    uint32_t        word2;
    BSKernelQueueID kernelQueue;
    void           *queueP1;     /* the tracked request block */
} BSKernelNotification;

/* Store iterator (family-port object refcon, 0x28 bytes) and its Enter/Exit stack frame. */
typedef struct BSIteratorFrame {
    uint16_t                timestamp[4]; /* +0  */
    BSStore                *parent;       /* +8  */
    uint32_t                parentIndex;  /* +12 */
    struct BSIteratorFrame *prev;         /* +16 */
} BSIteratorFrame;

typedef struct BSStoreIterator {
    BSObjectID              object;       /* +0x00 */
    uint16_t                timestamp[4]; /* +0x04 UpTime of the last move */
    BSStore                *store;        /* +0x0C current position (0 = Name Registry root) */
    BSStore                *child;        /* +0x10 */
    uint32_t                childIndex;   /* +0x14 */
    BSStore                *parent;       /* +0x18 */
    uint32_t                parentIndex;  /* +0x1C */
    BSIteratorFrame        *stack;        /* +0x20 */
    struct BSStoreIterator *next;         /* +0x24 */
} BSStoreIterator;
BSD_STATIC_ASSERT(sizeof(BSStoreIterator) == 0x28, iterator);

/* Store connection (store-port object refcon, 0x10 bytes). */
typedef struct BSStoreConnection {
    BSObjectID                object;       /* +0  */
    BSStore                  *store;        /* +4  */
    struct BSStoreConnection *next;         /* +8  */
    uint32_t                  ownerProcess; /* +12 sending KernelProcessID */
} BSStoreConnection;

/* FamilyDescription (DriverFamilyMatching.h, DDK 0.4), 128 bytes. */
typedef struct BSFamilyDescription {
    uint32_t familyDescSignature;  /* 'fdes' */
    uint32_t familyDescVersion;
    uint32_t familyLevel;          /* FamilyType */
    uint32_t familyName;
    uint32_t familyVersion;        /* NumVersion */
    uint32_t familyTypeReserved;
    uint32_t familyRuntime;        /* FamilyOSRunTime */
    uint8_t  familyOSName[32];     /* Str31 */
    uint32_t familyDescReserved[8];
    uint32_t nrElements;           /* FamilyMatchingAndDependency */
    uint8_t  matchingInfo[32];
} BSFamilyDescription;
BSD_STATIC_ASSERT(sizeof(BSFamilyDescription) == 128, familydesc);

extern const BSFamilyDescription TheFamilyDescription;

/* ---- Exported API (BlockStoragePlugin.h prototypes; 22 exports with TheFamilyDescription) ---- */
typedef BSOSStatus (*BSBackgroundTaskProc)(void *storeOrContainer, void *arg);

BSIOStatus BSStoreRW(BSStore *rwStore, void *blocks, void *memory, BSIORequestBlock *parentRequest,
                     void *privateData, uint32_t options, BSErrorList **errors);
BSIOStatus BSStoreFlush(BSStore *flushStore, BSIORequestBlock *parentRequest, void *privateData,
                        BSErrorList **errors);
BSOSStatus BSTrackOtherFamilyRequest(BSStore *ioStore, BSIORequestBlock *curRequest, void *privateData,
                                     BSKernelNotification *retNotify);
BSOSStatus BSMPIStartBackgroundTask(BSStore *store, const void *backgroundTask, void *arg, BSTaskID *taskID);
BSOSStatus BSCPIStartBackgroundTask(void *container, const void *backgroundTask, void *arg, BSTaskID *taskID);
void      *BSGetMappingPIPrivateData(BSStore *accessStore);
void       BSSetMappingPIPrivateData(BSStore *accessStore, void *privateData);
void      *BSGetPartitioningPIPrivateData(BSStore *accessStore);
void       BSSetPartitioningPIPrivateData(BSStore *accessStore, void *privateData);
uint32_t   BSStoreGetNumComponents(BSStore *accessStore);
BSOSStatus BSStoreGetComponent(BSStore *accessStore, uint32_t componentNum, BSStoreMPIComponent *component);
void       BSStoreSetNumPartitions(BSStore *accessStore, uint32_t numPartitions);
uint32_t   BSStoreGetPPIConnection(BSStore *accessStore);
BSAccessibilityState BSStoreGetAccessibilityState(BSStore *accessStore);
void       BSStoreSetAccessibilityState(BSStore *accessStore, BSAccessibilityState setState);
BSOSStatus BSStoreGetMPIInfo(BSStore *accessStore, BSStoreMPIInfo *info);
BSOSStatus BSStoreGetPPIInfo(BSStore *accessStore, BSStorePPIInfo *info);
BSOSStatus BSMPINotifyFamilyStoreChangedState(BSStore *changedStore, BSAccessibilityState newState);
BSOSStatus BSMPIRequestStoreStateChange(BSStore *changeStore, BSAccessibilityState requestedState,
                                        BSBoolean *permission);
BSOSStatus BSCPINotifyFamilyContainerChangedState(void *changedContainer, BSAccessibilityState newState);
BSOSStatus BSCPIRequestContainerStateChange(BSStore *changeContainer, BSAccessibilityState requestedState,
                                            BSBoolean *permission);

/* Fragment main (PEF entry point). */
BSOSStatus BlockStorageServerD11E4_Main(void);

#endif
