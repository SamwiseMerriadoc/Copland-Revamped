/*
 * block_storage_server_d11e4.c — D11E4-matching reconstruction of BlockStorageServer
 * (Mac OS Folder:Hardware Support:BlockStorageServer; reference PEF 53,648 B, SHA-256 2fceaa22...).
 *
 * Function set, names, control flow, constants, Name Registry paths/properties, message formats,
 * object/port/task layout and assert line numbers follow the D11E4 binary (MrC debug build; read
 * with the pef-analysis toolchain, 2026-12-06). Sections below are in the binary's code order and
 * carry the original source file names from its assert strings. Where this file deliberately
 * differs from D11E4 the line is marked "DEVIATION" with the reason.
 *
 * Calling conventions: exported functions and the internal task/accept entry points are reached
 * through CFM TVectors (elf2pef entry thunks; internal TVectors since elf2pef v3.5). Plug-in
 * operations are CFM TVectors owned by other fragments and are called with BSCallTVector.
 */
#include "block_storage_server_d11e4.h"

/* ------------------------------------------------------------------------------------------------
 * D11E4 imports (the 60 imports of the reference PEF; prototypes per the DDK 0.4 headers, with
 * struct-by-value arguments split into words as MrC passes them).
 * ---------------------------------------------------------------------------------------------- */
typedef struct BSMessageControlBlock {
    uint32_t message;              /* +0  MessageID */
    uint32_t addressSpace;         /* +4  */
    uint32_t sendingKernelProcess; /* +8  */
    uint32_t sendingTask;          /* +12 */
    void    *refcon;               /* +16 object refcon (iterator / connection) */
    uint32_t options;              /* +20 SendOptions; bit 3: sender shares our address space */
    uint32_t theType;              /* +24 */
    void    *messageContents;      /* +28 */
    uint32_t messageContentsSize;  /* +32 */
    void    *replyBuffer;          /* +36 */
    uint32_t replyBufferSize;      /* +40 */
    int32_t  currentStatus;        /* +44 */
    uint32_t reserved[4];          /* +48 */
} BSMessageControlBlock;
BSD_STATIC_ASSERT(sizeof(BSMessageControlBlock) == 0x40, mcb);

typedef struct { uint32_t theInfo[2]; } BSLock;

extern void       DebugAssert(uint32_t componentSignature, uint32_t options, const char *assertionString,
                              const char *exceptionString, const char *errorString, const char *fileName,
                              int32_t lineNumber, void *value);
extern void       DebugStr(const unsigned char *debuggerMsg);
extern BSOSStatus DeleteKernelQueue(BSKernelQueueID queue);
extern void       BlockZero(void *dest, int32_t byteCount);
extern BSOSStatus CreateTask(uint32_t name, uint32_t owningKernelProcess, const void *entryPoint, void *parameter,
                             void *stackBase, uint32_t stackSize, const void *notification, uint32_t options,
                             BSTaskID *theTask);
extern BSOSStatus AcceptMessage(BSPortID port, uint32_t theTypes, const void *acceptProc,
                                const void *exceptionHandler, uint32_t options, void *acceptRefcon);
extern BSOSStatus ReceiveMessageSync(BSPortID port, uint32_t theTypes, BSMessageControlBlock *controlBlock,
                                     void *buffer, uint32_t bufferSize, uint32_t options, int32_t timeOut);
extern BSOSStatus InterspaceBlockCopy(uint32_t sourceSpace, uint32_t targetSpace, const void *sourceBase,
                                      void *targetBase, uint32_t length, uint32_t options);
extern BSOSStatus DelayFor(int32_t delayDuration);
extern uint32_t   CurrentAddressSpaceID(void);
extern uint32_t   CurrentKernelProcessID(void);
extern BSOSStatus CreatePort(uint32_t options, BSPortID *thePort);
extern BSOSStatus GetObjectInformation(BSObjectID object, BSPortID *port, void **refcon);
extern void       BlockMove(const void *src, void *dst, int32_t byteCount);
extern BSOSStatus DeleteObject(BSObjectID object);
extern BSOSStatus CreateObject(BSPortID port, void *refcon, uint32_t options, BSObjectID *theObject);
extern BSOSStatus SendMessageSync(BSObjectID object, uint32_t theType, const void *contents, uint32_t contentsSize,
                                  void *replyBuffer, uint32_t *replyBufferSize, uint32_t options, int32_t timeOut);
extern BSOSStatus CreateKernelQueue(uint32_t options, BSKernelQueueID *theQueue);
extern BSOSStatus ReplyToMessage(uint32_t message, BSOSStatus status, const void *replyBuffer, uint32_t replySize);
extern void       BlockMoveData(const void *src, void *dst, int32_t byteCount);
extern BSOSStatus WaitOnKernelQueue(BSKernelQueueID queue, void **p1, void **p2, void **p3, int32_t timeOut);
extern BSOSStatus DeletePort(BSPortID port);
extern BSUInt64   U64Set(int32_t value);                    /* MrC: 8-byte struct returned via hidden pointer */
extern uint32_t   U32SetU(uint32_t valueHi, uint32_t valueLo); /* UInt64 by value: two GPR words */
extern BSOSStatus BeginLockedSection(BSLock *lock);
extern BSOSStatus EndLockedSection(BSLock *lock);
extern BSOSStatus CreateLock(BSLock *lock, uint32_t options);
extern BSOSStatus DeleteLock(BSLock *lock);
extern BSUInt64   UpTime(void);
extern BSOSStatus RegistryPropertyCreate(const BSRegEntryID *entry, const char *name, const void *value,
                                         uint32_t size);
extern BSOSStatus RegistryPropertyGetSize(const BSRegEntryID *entry, const char *name, uint32_t *size);
extern BSOSStatus RegistryPropertyGet(const BSRegEntryID *entry, const char *name, void *value, uint32_t *size);
extern BSOSStatus RegistryPropertyDelete(const BSRegEntryID *entry, const char *name);
extern BSOSStatus RegCreateProperty(uint32_t transaction, const BSRegEntryID *entry, const char *name,
                                    const void *value, uint32_t size, uint32_t options, void *newInstance);
extern BSOSStatus RegDeleteEntry(uint32_t transaction, const BSRegEntryID *entry, uint32_t options);
extern BSOSStatus RegCreateEntry(uint32_t transaction, const BSRegEntryID *parent, const char *path,
                                 uint32_t options, BSRegEntryID *newEntry);
extern BSBoolean  RegistryEntryIDCompare(const BSRegEntryID *id1, const BSRegEntryID *id2);
extern BSOSStatus RegistryCStrEntryCreate(const BSRegEntryID *parent, const char *path, BSRegEntryID *newEntry);
extern BSBoolean  RegEntryRefIsEqual(const BSRegEntryID *ref1, const BSRegEntryID *ref2);
extern BSOSStatus BSBlockListDescriptorDelete(void *descriptor);
extern BSOSStatus BSBlockListDescriptorCopy(void *descriptor, uint32_t sourceSpace, void **newDescriptor);
extern BSOSStatus BSStoreOpen(BSRegEntryID *store, uint32_t options, uint32_t *newConnection);
extern BSOSStatus BSStoreConnClose(uint32_t connection);
extern BSOSStatus MemListPrepareDescriptorForIO(void *descriptor, uint32_t requestedLen, uint32_t granularity,
                                                uint32_t options, void **newDescriptor, uint32_t *mappedLen);
extern BSOSStatus MemListDeleteDescriptor(void *descriptor);
extern BSOSStatus MemListDescriptorCopy(void *descriptor, uint32_t sourceSpace, void **newDescriptor);
extern BSOSStatus DevNRegisterInterestIn(uint32_t family, uint32_t eventCount, const uint32_t *events,
                                         BSObjectID adminObject, uint32_t *registration, void *parm);
extern uint32_t   DevNNotifyEvents(uint32_t whatHappened, BSRegEntryID *device, BSObjectID adminObject,
                                   uint32_t *notRef, void *parm);
extern uint32_t   DevNNotifyThatThisChanged(uint32_t serviceCategory, uint32_t whatHappened, BSRegEntryID *device,
                                            BSObjectID adminObject, uint32_t *notRef, void *parm);
/* CFragPrepareFragment is not in the DDK 0.4 headers. Argument positions VERIFIED from the D11E4
 * call (GetPlugInList); names are HYPOTHESIS. */
extern BSOSStatus CFragFindNamedSymbol(uint32_t connID, const unsigned char *symName, void **symAddr,
                                       uint8_t *symClass);
extern BSOSStatus CFragPrepareFragment(void *locator, const unsigned char *fragName, uint32_t loadFlags,
                                       uint32_t *outContext, uint32_t *outConnection, void **outMain,
                                       void *errName, uint32_t *outExtra);
extern BSOSStatus PoolDeallocate(void *address);
extern void      *PoolAllocateResident(uint32_t byteSize, BSBoolean clear);
extern void      *PoolAllocateDefault(uint32_t byteSize, BSBoolean clear);
extern char      *CStrCat(char *dst, const char *src);
extern uint32_t   CStrLen(const char *src);
extern char      *CStrCopy(char *dst, const char *src);
extern char      *CStrNCopy(char *dst, const char *src, uint32_t max);
extern uint32_t   DFMReportInitStatus(uint32_t serviceCategory, uint32_t status);
extern void       AMPGetMessageType(void *messageContents, uint32_t *messageType);
extern BSOSStatus PMMonitorUsage(BSRegEntryID *device, BSObjectID adminObject, void *refCon, uint32_t *newRef);
extern BSOSStatus PMStopMonitoring(void *ref);      /* not among D11E4's 60: a device that goes away */

/* ------------------------------------------------------------------------------------------------
 * Helpers
 * ---------------------------------------------------------------------------------------------- */
#define kBSAssertSignature 0x3F2A3F2AU   /* '?*?*' as D11E4's DebugAssert calls pass it */
#define kBSForever         0x7FFFFFFF
#define BS_FOURCC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

static const char kBSExpertFile[]       = ":BSExpert.c";
static const char kBSNavigationFile[]   = ":BSNavigationServer.c";
static const char kBSNotificationFile[] = ":BSNotification.c";
static const char kBSServerFile[]       = ":BSServer.c";
static const char kBSConnRWFile[]       = ":BSServerStoreConnRW.c";
static const char kBSStoreLibFile[]     = ":BSServerStoreLib.c";
static const char kBSStoreRWFile[]      = ":BSServerStoreRW.c";
static const char kBSStoreAccessFile[]  = ":BSStoreAccess.c";
static const char kBSNoErr[]            = "retVal == noErr";

static void BSAssert(const char *cond, const char *label, const char *file, int32_t line)
{
    DebugAssert(kBSAssertSignature, 0U, cond, label, 0, file, line, 0);
}

/* DebugStr takes a Pascal string; D11E4 stores its messages that way. */
static void BSDebugMsg(const char *msg)
{
    unsigned char p[256];
    uint32_t n = 0;
    while (msg[n] != '\0' && n < 255U) {
        p[n + 1U] = (unsigned char)msg[n];
        n++;
    }
    p[0] = (unsigned char)n;
    DebugStr(p);
}

/* Call a CFM TVector (another fragment's routine) with up to seven argument words: r2 is switched
 * to the callee's TOC and restored. 64-byte frame: linkage 0..23, parameter area 24..55, LR at 56. */
#ifdef BS_HOST_TEST
typedef uintptr_t BSWord;              /* the host test calls its made-up plug-ins with host pointers */
#else
typedef uint32_t BSWord;
#endif
uint32_t BSCallTVector(const void *tv, BSWord a, BSWord b, BSWord c, BSWord d, BSWord e, BSWord f, BSWord g);
#ifndef BS_HOST_TEST
__asm__(
    "    .text\n"
    "    .align 2\n"
    "    .globl BSCallTVector\n"
    "    .type BSCallTVector,@function\n"
    "BSCallTVector:\n"
    "    mflr  0\n"
    "    stwu  1,-64(1)\n"
    "    stw   0,56(1)\n"
    "    stw   2,20(1)\n"
    "    mr    12,3\n"
    "    mr    3,4\n"
    "    mr    4,5\n"
    "    mr    5,6\n"
    "    mr    6,7\n"
    "    mr    7,8\n"
    "    mr    8,9\n"
    "    mr    9,10\n"
    "    lwz   0,0(12)\n"
    "    lwz   2,4(12)\n"
    "    mtctr 0\n"
    "    bctrl\n"
    "    lwz   2,20(1)\n"
    "    lwz   0,56(1)\n"
    "    addi  1,1,64\n"
    "    mtlr  0\n"
    "    blr\n"
    "    .size BSCallTVector,.-BSCallTVector\n");
#endif

#define BS_W(x) ((BSWord)(uintptr_t)(x))
#define BSCALL0(tv)                      BSCallTVector((tv), 0, 0, 0, 0, 0, 0, 0)
#define BSCALL1(tv, a)                   BSCallTVector((tv), BS_W(a), 0, 0, 0, 0, 0, 0)
#define BSCALL2(tv, a, b)                BSCallTVector((tv), BS_W(a), BS_W(b), 0, 0, 0, 0, 0)
#define BSCALL3(tv, a, b, c)             BSCallTVector((tv), BS_W(a), BS_W(b), BS_W(c), 0, 0, 0, 0)
#define BSCALL5(tv, a, b, c, d, e)       BSCallTVector((tv), BS_W(a), BS_W(b), BS_W(c), BS_W(d), BS_W(e), 0, 0)
#define BSCALL6(tv, a, b, c, d, e, f)    BSCallTVector((tv), BS_W(a), BS_W(b), BS_W(c), BS_W(d), BS_W(e), BS_W(f), 0)

/* ------------------------------------------------------------------------------------------------
 * Globals (D11E4 data+0x30E8..0x3240, TOC at data+0x180)
 * ---------------------------------------------------------------------------------------------- */
typedef struct BSStoreListHead {        /* data+0x3108: Lock, master list, Name Registry list */
    BSLock   lock;
    BSStore *head;                      /* +8  */
    BSStore *nrHead;                    /* +12 */
} BSStoreListHead;

typedef struct BSConnListHead {         /* data+0x3128 */
    BSLock             lock;
    BSStoreConnection *head;            /* +8 */
} BSConnListHead;

static BSStoreIterator *gBSIterators;          /* data+0x30E8 */
static uint32_t         gBSIteratorCount;      /* data+0x30EC */
static uint32_t         gBSRequestBlockCount;  /* data+0x30F0 */
static BSPortID         gBSMasterPort;         /* data+0x30F4 family port */
static BSPortID         gBSStorePort;          /* data+0x30F8 store-connection port */
static BSPortID         gBSNotificationPort;   /* data+0x30FC expert port */
static BSObjectID       gBSNotificationObject; /* data+0x3100 */
static BSStoreListHead  gBSStores;             /* data+0x3108 BSMasterStoreList */
static uint32_t         gBSStoreCount;         /* data+0x311C */
static uint32_t         gBSStoreIDCounter;     /* data+0x3120 */
static BSConnListHead   gBSConnections;        /* data+0x3128 BSMasterStoreConnectionList */
static uint32_t         gBSConnectionCount;    /* data+0x3138 */
/* A device that goes away (DEVIATION, plug and play: D11E4 has no handler for "removed"). */
static uint32_t         gBSActive;             /* tasks inside a connection request; atomic, no lock */
static uint32_t         gBSSweeper;            /* 1 while the 'BSGN' task runs */
static uint32_t         gBSGoneCount;          /* gone Stores whose record is still on the master list */
static BSStore         *gBSDead;               /* deleted records; the family server frees them */
static struct {                                /* data+0x3140 BSSC receive buffer */
    BSMessageControlBlock mcb;
    uint8_t               body[0x100];
} gBSStoreConnMessage;

static const char kBSStoreIDPrefix[6] = { 'D', 'A', 'V', 'E', 'B', 'G' };  /* data+0x2458 */
static const char kBSHexDigits[] = "0123456789ABCDEF";                      /* data+0x2460 */

/* Pascal symbol names looked up in plug-in fragments (data+0x59C, +0x674, +0x68C). */
static const unsigned char kBSMappingOpsName[]      = "\x18" "BlockStorageMappingPIOps";
static const unsigned char kBSDriverDescName[]      = "\x14" "TheDriverDescription";
static const unsigned char kBSPartitioningOpsName[] = "\x1D" "BlockStoragePartitioningPIOps";

/* FamilyDescription exported as TheFamilyDescription (data+0x1688), byte-identical to D11E4's. */
const BSFamilyDescription TheFamilyDescription = {
    BS_FOURCC('f', 'd', 'e', 's'), 0U,          /* kFamilyDescriptionSignature, kInitialFamilyDescriptor */
    1U, BS_FOURCC('b', 'l', 'o', 'k'), 0x01000000U, 0U, /* kFamilyIsLowLevel, 'blok', 1.0.0 */
    1U,                                          /* kFamilyIsLoadedAtBoot */
    "\x0D" "Block Storage",
    { 0U, 0U, 0U, 0U, 0U, 0U, 0U, 0U },
    0U, { 0 }
};

/* DevN event word and answers (Apple's DeviceNotify.h), and our bits in BSStore.flags. */
#define kBSEventRemoved     0x00000001U
#define kBSEventSoftRequest 0x80000000U
#define kBSAnswerGranted    0U
#define kBSAnswerDenied     2U
#define kBSStoreGone        0x01U      /* the device has left: no I/O, no plug-in call except Cleanup */
#define kBSStoreInNR        0x02U      /* regEntry is a live Name Registry entry */
#define kBSStoreMapped      0x04U      /* the mapping plug-in's Init succeeded */
#define kBSStoreDying       0x08U      /* one task has claimed the record for deletion */
#define kBSStoreAsked       0x10U      /* scratch mark while answering "may I remove this?" */
#define kBSStoreIdleSeen    0x20U      /* gone and idle at the last sweep */
#define kBSTimeoutErr       (-2415)    /* kernelTimeoutErr (Errors.h of the DDK 0.4) */
#define kBSTickMs           1000       /* how often a waiting request looks for a gone device */
#define kBSGoneTicks        10U        /* ticks the real completion still has before we give up on it */

/* Who meets whom: the expert alone sets kBSStoreGone; one 'BSGN' task alone deletes gone records; the
 * family server frees their memory (only it uses iterators). gBSStores.lock guards flags, numConnections,
 * busy and the Store lists. The accept proc path takes no lock (page-ins come through it: a lock holder
 * that faults would wait for ever; D11E4 locks nothing there): gBSActive is atomic, raised first. A client
 * connection is counted off only after DeleteObject, so no new message can arrive for it. An accept proc
 * entered before that and not yet counted is waited out: a record is deleted only when two sweeps, a
 * DelayFor(1000) apart, both find it idle with gBSActive 0. This rests on an accept proc needing less than
 * a second from its entry to raising the count. Completions have no task of their own: each waiting task
 * runs its own queue. */

/* Forward declarations (internal routines keep D11E4's names). */
static BSOSStatus      BSMPIStartTask(void *param);
static BSOSStatus      ExpertHandleStoreStateChange(void *param);
static BSOSStatus      BSExpertTask(void *param);
static BSOSStatus      SetupStoreTask(void *param);
static void            ReinitializeStore(BSStore *store);
static BSStore        *CreateStore(const char *storeID);
static BSStore        *FindStoreByID(const char *storeID);
static BSStore        *FindStoreByRef(const BSRegEntryID *ref);
static void            BSSetStoreFlags(BSStore *store, uint32_t set);
static uint32_t        BSStoreGone(const BSStore *store);
static void            BSAdd(uint32_t *count, uint32_t delta);
static void            BSActiveAdd(uint32_t delta);
static BSOSStatus      BSSweeperTask(void *param);
static void            BSStartSweeper(void);
static void            BSStopMonitoringStore(BSStore *store, uint32_t onlyIfGone);
static void            BSSweepGoneStores(void);
static void            BSReapDeadStores(void);
static BSOSStatus      RemoveMappingPlugIn(BSStore *store);
static void            RemoveChildFromParents(BSStore *store);
static BSOSStatus      RemoveStore(BSStore *store);
static void            BSCreateStoreID(char *outID);
static BSOSStatus      BSNameRegistryStoreInsert(BSStore *store);
static BSOSStatus      BSNameRegistryStoreRemove(BSStore *store);
static BSIORequestBlock *BSAllocateRequestBlock(void);
static void            BSDeallocateRequestBlock(BSIORequestBlock *block);
static BSOSStatus      BSProcessQueue(BSNotifyQueue *queue);
static BSOSStatus      ServerBSStoreConnFlush(BSStore *store);
static BSOSStatus      ServerBSStoreConnClose(BSStoreConnection *conn);
static BSOSStatus      RemoveStoreConnection(BSStoreConnection *conn);
static void            DeleteQuiescentStore(BSStore *store);
static BSOSStatus      DoFamilyServer(void *param);
static BSOSStatus      DoStoreConnServer(void *param);
static BSOSStatus      BSStoreConnAccept(BSMessageControlBlock *mcb, void *acceptRefcon);
static BSOSStatus      BSStoreConnAcceptException(void *exceptionInfo, void *refcon);
extern const void *BSD11E4EntryPoints[];

/* TVector table for the kernel: elf2pef v3.5 gives each of these an internal TVector, which is
 * what D11E4 passes to CreateTask/AcceptMessage (its TVectors at data+0x180..0x258). Writable and
 * externally linked (not exported) so GCC cannot fold the entries into direct code addresses. */
const void *BSD11E4EntryPoints[] = {
    (const void *)BSMPIStartTask,               /* 0 'BSMB' */
    (const void *)ExpertHandleStoreStateChange, /* 1 'BSST' */
    (const void *)BSExpertTask,                 /* 2 'BSEX' */
    (const void *)SetupStoreTask,               /* 3 'BSDX' */
    (const void *)DoFamilyServer,               /* 4 'BSFS' */
    (const void *)DoStoreConnServer,            /* 5 'BSSC' */
    (const void *)BSStoreConnAccept,            /* 6 accept proc */
    (const void *)BSStoreConnAcceptException,   /* 7 accept exception handler */
    (const void *)BSSweeperTask                 /* 8 'BSGN' (ours) */
};
enum { kTV_MPIStartTask, kTV_StoreStateChange, kTV_ExpertTask, kTV_SetupStoreTask, kTV_FamilyServer,
       kTV_StoreConnServer, kTV_StoreConnAccept, kTV_StoreConnAcceptException, kTV_SweepTask };

/* ================================================================================================
 * BSExpert.c (code+0x0000..0x2128)
 * ============================================================================================== */
typedef struct BSBackgroundTaskRecord { const void *task; BSStore *store; void *arg; } BSBackgroundTaskRecord;

static BSOSStatus BSMPIStartTask(void *param)
{
    BSBackgroundTaskRecord *rec = (BSBackgroundTaskRecord *)param;
    BSCALL2(rec->task, rec->store, rec->arg);
    PoolDeallocate(rec);
    return 0;
}

BSOSStatus BSMPIStartBackgroundTask(BSStore *store, const void *backgroundTask, void *arg, BSTaskID *taskID)
{
    BSBackgroundTaskRecord *rec = (BSBackgroundTaskRecord *)PoolAllocateResident(sizeof(*rec), 0);
    rec->task = backgroundTask;
    rec->store = store;
    rec->arg = arg;
    return CreateTask(BS_FOURCC('B', 'S', 'M', 'B'), CurrentKernelProcessID(), BSD11E4EntryPoints[kTV_MPIStartTask],
                      rec, 0, 0x2000U, 0, 0x00400000U, taskID);
}

/* driver-ptr property element (DriverFamilyMatching.h DriverPtrProperty) */
typedef struct BSDriverPtr { void *pluginLocator; uint32_t length; } BSDriverPtr;

/* DEVIATION (plug and play): D11E4 never frees a plug-in list or a setup task's parameters. With devices that
 * come and go that is memory lost at every "added". The list has one user for the expert task and one for each
 * setup task it starts; the last one frees it. */
typedef struct BSPlugInListRecord { BSPlugInList list; uint32_t users; } BSPlugInListRecord;

static void BSHoldPlugInList(BSPlugInList *list)
{
    BSAdd(&((BSPlugInListRecord *)(void *)list)->users, 1U);
}

static void BSReleasePlugInList(BSPlugInList *list)
{
    BSPlugInListRecord   *record = (BSPlugInListRecord *)(void *)list;
    BSMappingPlugIn      *map, *nextMap;
    BSPartitioningPlugIn *part, *nextPart;
    uint32_t              left = 1;

    if (BeginLockedSection(&gBSStores.lock) == 0) {
        left = --record->users;
        EndLockedSection(&gBSStores.lock);
    }
    if (left != 0U) {
        return;
    }
    for (map = list->mapping; map != 0; map = nextMap) {
        nextMap = map->next;
        PoolDeallocate(map);
    }
    for (part = list->partitioning; part != 0; part = nextPart) {
        nextPart = part->next;
        PoolDeallocate(part);
    }
    PoolDeallocate(record);
}

static BSPlugInList *GetPlugInList(BSRegEntryID *device)
{
    uint32_t              count = 0, size, i;
    BSOSStatus            err;
    BSPlugInList         *list;
    BSDriverPtr          *locators;
    BSMappingPlugIn     **mapTail;
    BSPartitioningPlugIn **partTail;

    err = RegistryPropertyGetSize(device, "driver-ptr", &size);
    if (err != 0) {
        BSAssert(kBSNoErr, 0, kBSExpertFile, 175);
        BSDebugMsg("BSExpert:GetPlugInList - retrieve of plugInCFMLocators size failed error");
    }
    if (err != 0) {
        BSAssert(kBSNoErr, "no_driver_property", kBSExpertFile, 175);
        /* DEVIATION: D11E4 then branches to a cleanup that frees the not-yet-allocated list. */
        return 0;
    }
    count = size / (uint32_t)sizeof(BSDriverPtr);     /* 8, as D11E4 divides (more on a test host) */
    list = (BSPlugInList *)PoolAllocateDefault(sizeof(BSPlugInListRecord), 1);
    if (list == 0) {
        BSAssert("thePlugInList != 0", 0, kBSExpertFile, 181);
        BSDebugMsg("BSExpert:GetPlugInList - PoolAllocateDefault failed on thePlugInList");
        BSAssert("thePlugInList != 0", "no_thePlugInList_allocated", kBSExpertFile, 181);
        return 0;
    }
    ((BSPlugInListRecord *)(void *)list)->users = 1;
    locators = (BSDriverPtr *)PoolAllocateDefault(size, 1);
    if (locators == 0) {
        BSAssert("plugInCFMLocators != 0", 0, kBSExpertFile, 185);
        BSDebugMsg("BSExpert:GetPlugInList - PoolAllocateDefault failed on plugInCFMLocators");
        BSAssert("plugInCFMLocators != 0", "no_plugInCFMLocators_allocated", kBSExpertFile, 185);
        PoolDeallocate(list);
        return 0;
    }
    err = RegistryPropertyGet(device, "driver-ptr", locators, &size);
    if (err != 0) {
        BSAssert(kBSNoErr, 0, kBSExpertFile, 189);
        BSDebugMsg("BSExpert:GetPlugInList - retrieve of plugInCFMLocators failed");
        BSAssert(kBSNoErr, "failed_retrieve_driver_property", kBSExpertFile, 189);
        PoolDeallocate(locators);
        PoolDeallocate(list);
        return 0;
    }
    mapTail = &list->mapping;
    partTail = &list->partitioning;
    for (i = 0; i < count; i++) {
        uint32_t  ctx = 0, conn = 0, extra = 0;
        void     *mainAddr = 0, *sym = 0;
        uint8_t   symClass = 0;
        BSBoolean found = 0;

        err = CFragPrepareFragment(locators[i].pluginLocator, 0, 3U, &ctx, &conn, &mainAddr, 0, &extra);
        if (err != 0) {
            BSAssert(kBSNoErr, 0, kBSExpertFile, 212);
            BSDebugMsg("BSExpert:GetPlugInList - CFragPrepareFragment failed");
            BSAssert(kBSNoErr, "failed_CFragPrepareFragment", kBSExpertFile, 212);
            continue;
        }
        if (CFragFindNamedSymbol(conn, kBSMappingOpsName, &sym, &symClass) == 0) {
            list->numMapping++;
            *mapTail = (BSMappingPlugIn *)PoolAllocateDefault(sizeof(BSMappingPlugIn), 1);
            if (*mapTail == 0) {
                BSAssert("(*currentMPTail) != 0", 0, kBSExpertFile, 233);
                BSDebugMsg("BSExpert:GetPlugInList - PoolAllocateDefault failed on BSMappingPlugIn allocate");
                BSAssert("(*currentMPTail) != 0", "failed_BSMappingPlugIn_allocate", kBSExpertFile, 233);
                break;
            }
            BlockMoveData(sym, &(*mapTail)->ops, sizeof(BSStoreMappingOps));
            (*mapTail)->prepareOut1 = ctx;
            (*mapTail)->connectionID = conn;
            if (CFragFindNamedSymbol(conn, kBSDriverDescName, &sym, &symClass) == 0) {
                BlockMoveData(sym, (*mapTail)->driverDescription, 128);
            }
            mapTail = &(*mapTail)->next;
            found = 1;
        }
        if (CFragFindNamedSymbol(conn, kBSPartitioningOpsName, &sym, &symClass) == 0) {
            list->numPartitioning++;
            *partTail = (BSPartitioningPlugIn *)PoolAllocateDefault(sizeof(BSPartitioningPlugIn), 1);
            if (*partTail == 0) {
                BSAssert("(*currentPPTail) != 0", 0, kBSExpertFile, 268);
                BSDebugMsg("BSExpert:GetPlugInList - PoolAllocateDefault failed on BSPartitioningPlugIn allocate");
                BSAssert("(*currentPPTail) != 0", "failed_BSPartitioningPlugIn_allocate", kBSExpertFile, 268);
                break;
            }
            BlockMoveData(sym, &(*partTail)->ops, sizeof(BSStorePartitioningOps));
            (*partTail)->prepareOut1 = ctx;
            (*partTail)->connectionID = conn;
            if (CFragFindNamedSymbol(conn, kBSDriverDescName, &sym, &symClass) == 0) {
                BlockMoveData(sym, (*partTail)->driverDescription, 128);
            }
            partTail = &(*partTail)->next;
            found = 1;
        }
        (void)found;     /* D11E4 records it and ignores it */
        (void)mainAddr;
        (void)extra;
    }
    PoolDeallocate(locators);
    return list;
}

static BSOSStatus AttachMappingPlugIn(BSStore *store, BSMappingPlugIn *plugIn)
{
    BSOSStatus err;
    BlockMoveData(&plugIn->ops, &store->mappingOps, sizeof(BSStoreMappingOps));
    err = (BSOSStatus)BSCALL1(store->mappingOps.Init, store);
    if (err == 0) {
        BSSetStoreFlags(store, kBSStoreMapped);
        ReinitializeStore(store);
        err = 0;
    }
    return err;
}

static BSOSStatus AttachPartitioningPlugIn(BSStore *store, BSPartitioningPlugIn *plugIn)
{
    BSOSStatus err;
    BlockMoveData(&plugIn->ops, &store->partitioningOps, sizeof(BSStorePartitioningOps));
    err = (BSOSStatus)BSCALL1(store->partitioningOps.Init, store);
    if (err == 0) {
        err = 0;
    }
    return err;
}

/* Find or create the Store a partition entry describes; returns it once all of its components
 * are present (reserved2 & 0xF components, D11E4 behaviour). */
static BSStore *GetReadyStoreForPartition(BSStore *parent, uint32_t entryNum)
{
    BSStore              *store = 0;
    BSPartitionDescriptor desc;
    char                  newID[16];
    const char           *id;
    uint32_t              comp, par;
    BSOSStatus            err;

    err = (BSOSStatus)BSCALL3(parent->partitioningOps.GetEntry, parent, entryNum, &desc);
    if (err != 0) {
        BSAssert(kBSNoErr, 0, kBSExpertFile, 0x196);
        BSAssert(kBSNoErr, "failed_GetEntry", kBSExpertFile, 0x196);
        return 0;
    }
    if (desc.destStoreID[0] == '\0') {
        BlockZero(newID, sizeof(newID));      /* DEVIATION: D11E4 leaves bytes 10..11 of the ID unset */
        BSCreateStoreID(newID);
        id = newID;
    } else {
        id = desc.destStoreID;
        store = FindStoreByID(id);
    }
    if (store == 0) {
        store = CreateStore(id);
        if (store == 0) {                     /* DEVIATION: D11E4 does not check (writes +0x170 of 0) */
            return 0;
        }
        store->adminObject = gBSNotificationObject;
    }
    /* DEVIATION (site 9, owner decision 2026-12-19, B4 batch 3): D11E4 appends to components[16] and
     * parents[16] with no bound and does not test the component allocation. We refuse a 17th
     * component or parent and a failed allocation, returning 0 as the other failure paths do. */
    if (store->numComponents >= 16U || store->numParents >= 16U) {
        return 0;
    }
    comp = store->numComponents;
    store->components[comp] = (BSStoreMPIComponent *)PoolAllocateResident(sizeof(BSStoreMPIComponent), 1);
    if (store->components[comp] == 0) {
        return 0;
    }
    store->numComponents++;
    par = store->numParents;
    store->numParents++;
    store->parents[par] = parent;
    store->components[comp]->componentType = kBSComponentLogical;
    BlockMoveData(&parent->regEntry, &store->components[comp]->sourceNode, sizeof(BSRegEntryID));
    store->components[comp]->srcStore = parent;
    BlockMoveData(&desc, &store->components[comp]->partitionInfo, sizeof(BSPartitionDescriptor));
    if ((uint32_t)(desc.reserved2 & 0x0F) == store->numComponents) {
        return store;
    }
    return 0;
}

typedef struct BSSetupStoreParam {
    BSStore      *store;
    BSPlugInList *plugIns;
    BSRegEntryID  device;
} BSSetupStoreParam;

static BSOSStatus ExpertHandleInternalNode(BSRegEntryID *device, BSPlugInList *plugIns);
static BSOSStatus SelectAndAttachPartitioningPlugIn(BSRegEntryID *device, BSPartitioningPlugIn *list);

static BSOSStatus ExpertHandleInternalNode(BSRegEntryID *device, BSPlugInList *plugIns)
{
    char           idBuf[16];
    uint32_t       idSize = 12;
    BSOSStatus     err;
    BSStore       *byID, *byRef, *child, *parent;
    BSStorePPIInfo ppi;
    uint32_t       n, i, numPartitions;
    BSTaskID       task;

    err = RegistryPropertyGet(device, "Id", idBuf, &idSize);
    if (err != 0 || idSize != 12) {
        BSAssert("(retVal == noErr) && (propSize == sizeof(BSStoreID))", 0, kBSExpertFile, 0x1F5);
        BSAssert("(retVal == noErr) && (propSize == sizeof(BSStoreID))", "failed_get_ID", kBSExpertFile, 0x1F5);
        return err;
    }
    byID = FindStoreByID(idBuf);
    byRef = FindStoreByRef(device);
    if (byID != byRef) {
        BSAssert("theStore == theStore2", 0, kBSExpertFile, 0x1FB);
    }
    err = SelectAndAttachPartitioningPlugIn(device, plugIns->partitioning);
    if (err != 0) {
        return err;
    }
    /* DEVIATION (site 10, owner decision 2026-12-19, B4 batch 3): D11E4 writes through FindStoreByID's
     * result with no NIL test (only the assert above). We keep the assert and return when it is NIL. */
    if (byID == 0) {
        return kBSErrNoMemory;
    }
    byID->partitioned = 1;
    err = (BSOSStatus)BSCALL2(byID->partitioningOps.GetInfo, byID, &ppi);
    if (err != 0) {
        BSAssert(kBSNoErr, 0, kBSExpertFile, 0x210);
    }
    numPartitions = ppi.numPartitions;
    for (n = 0; n < numPartitions; n++) {
        BSSetupStoreParam *p;
        child = GetReadyStoreForPartition(byID, n);
        if (child == 0) {
            continue;
        }
        p = (BSSetupStoreParam *)PoolAllocateDefault(sizeof(BSSetupStoreParam), 1);
        p->store = child;
        p->plugIns = plugIns;
        BSHoldPlugInList(plugIns);
        p->device = *device;
        for (i = 0; i < child->numParents; i++) {
            parent = child->parents[i];
            parent->children[parent->numChildren] = child;
            parent->numChildren++;
        }
        BSAdd(&child->busy, 1U);
        err = CreateTask(BS_FOURCC('B', 'S', 'D', 'X'), CurrentKernelProcessID(), BSD11E4EntryPoints[kTV_SetupStoreTask],
                         p, 0, 0x2000U, 0, 0U, &task);
        if (err != 0) {
            BSAdd(&child->busy, 0xFFFFFFFFU);
            BSReleasePlugInList(plugIns);
            PoolDeallocate(p);
            BSAssert(kBSNoErr, 0, kBSExpertFile, 0x239);
            BSAssert(kBSNoErr, "failed_CreateTask", kBSExpertFile, 0x239);
            return err;
        }
    }
    return err;
}

static BSOSStatus ExpertHandleNewDeviceNode(BSRegEntryID *device, BSPlugInList *plugIns)
{
    BSOSStatus         err = 0;
    char               id[16];
    BSStore           *store;
    BSSetupStoreParam *p;
    BSTaskID           task;

    BlockZero(id, sizeof(id));                /* DEVIATION: D11E4 leaves bytes 10..11 unset */
    BSCreateStoreID(id);
    store = CreateStore(id);
    if (store == 0) {
        BSAssert("theStore != 0", 0, kBSExpertFile, 0x259);
        BSAssert("theStore != 0", "failed_CreateStore", kBSExpertFile, 0x259);
        return err;
    }
    store->adminObject = gBSNotificationObject;
    store->numComponents = 1;
    store->components[0] = (BSStoreMPIComponent *)PoolAllocateResident(sizeof(BSStoreMPIComponent), 1);
    store->components[0]->componentType = kBSComponentPhysical;
    BlockMoveData(device, &store->components[0]->sourceNode, sizeof(BSRegEntryID));
    store->isPhysical = 1;
    p = (BSSetupStoreParam *)PoolAllocateDefault(sizeof(BSSetupStoreParam), 1);
    p->store = store;
    p->plugIns = plugIns;
    BSHoldPlugInList(plugIns);
    p->device = *device;
    BSAdd(&store->busy, 1U);
    err = CreateTask(BS_FOURCC('B', 'S', 'D', 'X'), CurrentKernelProcessID(), BSD11E4EntryPoints[kTV_SetupStoreTask],
                     p, 0, 0x2000U, 0, 0U, &task);
    if (err != 0) {
        BSAdd(&store->busy, 0xFFFFFFFFU);
        BSReleasePlugInList(plugIns);
        PoolDeallocate(p);
        BSAssert(kBSNoErr, 0, kBSExpertFile, 0x270);
        BSAssert(kBSNoErr, "failed_CreateTask", kBSExpertFile, 0x270);
    }
    return err;
}

typedef struct BSStateMessage { BSStore *store; uint32_t selector; BSAccessibilityState state; } BSStateMessage;

static BSOSStatus ExpertHandleStoreStateChange(void *param)
{
    BSStateMessage *msg = (BSStateMessage *)param;
    BSStore        *store = msg->store;
    uint32_t        ref = 0, result;

    if (store->curState == kBSStateOffline && msg->state != 0 && !BSStoreGone(store)) {
        ReinitializeStore(store);
        BSNameRegistryStoreInsert(store);
        if (BSStoreGone(store)) {
            BSNameRegistryStoreRemove(store);
        } else if (store->isFilesystem) {
            result = DevNNotifyThatThisChanged(BS_FOURCC('f', 'i', 'l', 'e'), 0U, &store->regEntry,
                                               gBSNotificationObject, &ref, 0);
            while (result == 1U && !BSStoreGone(store)) {
                DelayFor(1000);
                result = DevNNotifyThatThisChanged(BS_FOURCC('f', 'i', 'l', 'e'), 0U, &store->regEntry,
                                                   gBSNotificationObject, &ref, 0);
            }
        } else {
            DevNNotifyEvents(0U, &msg->store->regEntry, gBSNotificationObject, &ref, 0);
        }
    }
    PoolDeallocate(msg);
    BSAdd(&store->busy, 0xFFFFFFFFU);
    return 0;
}

static void ExpertHandleStoreStateChangeRequest(BSStateMessage *msg)
{
    (void)msg;                                 /* empty in D11E4 (the message block is not freed) */
}

/* AdminMessagePort message words the expert reads (offsets VERIFIED; names HYPOTHESIS). */
typedef struct BSAdminMessage {
    uint32_t      header0;      /* +0  */
    uint32_t      subType;      /* +4  PM usage message: 1 = report usage */
    void         *refCon;       /* +8  PM usage message: the Store (PMMonitorUsage refCon) */
    uint32_t      event;        /* +12 DevN notification: 0 = new device */
    BSRegEntryID *device;       /* +16 */
    uint32_t      pad[2];
    uint32_t      result;       /* +28 cleared before the reply */
} BSAdminMessage;
BSD_STATIC_ASSERT(sizeof(BSAdminMessage) == 0x20, adminmsg);   /* DeviceNotify.h's DevNMessage */

/* The record of a live (not gone) Store that is on the master list; lock held. */
static BSStore *BSLiveStoreLocked(const BSStore *store)
{
    BSStore *s;

    for (s = gBSStores.head; s != 0; s = s->next) {
        if (s == store) {
            return (s->flags & kBSStoreGone) == 0U ? s : 0;
        }
    }
    return 0;
}

/* Is this the Name Registry entry of a Store that has gone? */
static BSBoolean BSEntryGone(const BSRegEntryID *device)
{
    BSStore  *s;
    BSBoolean gone = 0;

    if (BeginLockedSection(&gBSStores.lock) == 0) {
        for (s = gBSStores.head; s != 0; s = s->next) {
            if ((s->flags & kBSStoreGone) != 0U && RegEntryRefIsEqual(&s->regEntry, device) == 1) {
                gone = 1;
            }
        }
        EndLockedSection(&gBSStores.lock);
    }
    return gone;
}

/* The live Store a DevN event names: its own Name Registry entry, or (a hardware node, as "added" names
 * one) the physical Store built on it. Lock held. */
static BSStore *BSFindDeviceLocked(const BSRegEntryID *device)
{
    BSStore *s;

    for (s = gBSStores.head; s != 0; s = s->next) {
        if ((s->flags & kBSStoreGone) == 0U && RegEntryRefIsEqual(&s->regEntry, device) == 1) {
            return s;
        }
    }
    for (s = gBSStores.head; s != 0; s = s->next) {
        if ((s->flags & kBSStoreGone) == 0U && s->isPhysical && s->numComponents != 0U &&
            RegEntryRefIsEqual(&s->components[0]->sourceNode, device) == 1) {
            return s;
        }
    }
    return 0;
}

/* Set `bit` on a Store and on every Store that has a parent with it. The master list and parents[] are
 * used, not children[]: a Store that still waits for a component is in no child list. Lock held. */
static void BSSpreadLocked(BSStore *top, uint32_t bit)
{
    BSStore *s;
    uint32_t i, changed = 1;

    top->flags |= bit;
    while (changed != 0U) {
        changed = 0;
        for (s = gBSStores.head; s != 0; s = s->next) {
            for (i = 0; i < s->numParents && (s->flags & bit) == 0U; i++) {
                if ((s->parents[i]->flags & bit) != 0U) {
                    s->flags |= bit;
                    changed = 1;
                }
            }
        }
    }
}

/* "May I remove this?": denied while the Store or a descendant has a client. */
static uint32_t ExpertHandleRemovalQuestion(const BSRegEntryID *device)
{
    BSStore *store, *s;
    uint32_t answer = kBSAnswerGranted;

    if (BeginLockedSection(&gBSStores.lock) != 0) {
        return kBSAnswerDenied;
    }
    store = BSFindDeviceLocked(device);
    if (store != 0) {
        BSSpreadLocked(store, kBSStoreAsked);
        for (s = gBSStores.head; s != 0; s = s->next) {
            if ((s->flags & kBSStoreAsked) != 0U) {
                if (s->numConnections > (s->partitioned ? 1U : 0U)) {
                    answer = kBSAnswerDenied;
                }
                s->flags &= ~kBSStoreAsked;
            }
        }
    }
    EndLockedSection(&gBSStores.lock);
    return answer;
}

static void BSUnlinkGoneLocked(BSStore *store)
{
    BSStore **link;
    uint32_t  p, c;

    for (link = &gBSStores.nrHead; *link != 0; link = &(*link)->nrNext) {
        if (*link == store) {
            *link = store->nrNext;
            store->nrNext = 0;
            break;
        }
    }
    for (p = 0; p < store->numParents; p++) {
        BSStore *parent = store->parents[p];
        if ((parent->flags & kBSStoreGone) != 0U) {
            continue;                              /* goes with it */
        }
        for (c = 0; c < parent->numChildren; c++) {
            if (parent->children[c] == store) {
                parent->numChildren--;
                for (; c < parent->numChildren; c++) {
                    parent->children[c] = parent->children[c + 1U];
                }
                parent->children[c] = 0;
                break;
            }
        }
    }
}

/* "Removed": the device is gone. Nothing is sent to the file system ('file'): D11E4's FileManagerCore
 * only understands "added". */
static void ExpertHandleRemoval(const BSRegEntryID *device)
{
    BSStore     *store, *s;
    BSRegEntryID entry;

    if (BeginLockedSection(&gBSStores.lock) != 0) {
        return;
    }
    store = BSFindDeviceLocked(device);
    if (store != 0) {
        BSSpreadLocked(store, kBSStoreGone);
        gBSGoneCount = 0;
        for (s = gBSStores.head; s != 0; s = s->next) {
            if ((s->flags & kBSStoreGone) != 0U) {
                gBSGoneCount++;
                BSUnlinkGoneLocked(s);
            }
        }
    }
    EndLockedSection(&gBSStores.lock);
    if (store == 0) {
        BSStartSweeper();                          /* unknown, or removed before */
        return;
    }
    /* Out of the Name Registry at once. No record pointer is used outside the lock: a record may be
     * deleted by another task meanwhile. A setup task that is still inserting removes its own entry. */
    for (;;) {
        if (BeginLockedSection(&gBSStores.lock) != 0) {
            break;
        }
        for (s = gBSStores.head; s != 0; s = s->next) {
            if ((s->flags & (kBSStoreGone | kBSStoreInNR)) == (kBSStoreGone | kBSStoreInNR)) {
                s->flags &= ~kBSStoreInNR;
                BlockMoveData(&s->regEntry, &entry, sizeof(BSRegEntryID));
                break;
            }
        }
        EndLockedSection(&gBSStores.lock);
        if (s == 0) {
            break;
        }
        RegDeleteEntry(0U, &entry, 0U);
    }
    BSStopMonitoringStore(0, 1U);
    BSStartSweeper();
}

/* A node whose device left keeps what DriverFamilyMatching wrote at "added", and DFM cannot write it twice.
 * We delete the three properties ourselves. Never DFMRemovePlugIns: it frees plug-in locators that DFM still
 * caches. This runs on the expert task before "removed" is answered, so the node's next "added" cannot overtake
 * it, and it does not wait for the record, which a client may hold long after the device has gone. On a node
 * that its bus deletes, the properties go with the node and these calls only fail. */
static void BSForgetDriverProperties(const BSRegEntryID *device)
{
    (void)RegistryPropertyDelete(device, "driver-ptr");
    (void)RegistryPropertyDelete(device, "driver-description");
    (void)RegistryPropertyDelete(device, "AAPL,DFMServiceCategories");
}

static BSOSStatus BSExpertTask(void *param)
{
    BSMessageControlBlock mcb;
    BSOSStatus            err;
    uint32_t              type;
    BSTaskID              task;

    (void)param;
    for (;;) {
        while ((err = ReceiveMessageSync(gBSNotificationPort, 0x0C000000U, &mcb, 0, 0, 0, kBSForever)) != 0) {
            DelayFor(1000);
        }
        if (mcb.theType & 0x08000000U) {
            BSAdminMessage *am = (BSAdminMessage *)mcb.messageContents;
            /* DEVIATION (server hardening): the sizes are checked before the message is read. This task
             * receives into no buffer, so a message sent by value arrives as a nil pointer. A usage request
             * is read up to refCon, a DevN notification up to result. */
            if (am == 0 || mcb.messageContentsSize < offsetof(BSAdminMessage, event)) {
                ReplyToMessage(mcb.message, kBSErrBadMessage, 0, 0);
                continue;
            }
            AMPGetMessageType(am, &type);
            if (err != 0) {
                continue;
            }
            if (type == 1U && mcb.messageContentsSize >= sizeof(BSAdminMessage)) {
                /* DEVIATION (plug and play): a Store's own "added" may be handled after its device has
                 * gone; its entry is no longer there to be read. */
                if (am->event == 0U && !BSEntryGone(am->device)) {
                    BSPlugInList *plugIns = GetPlugInList(am->device);
                    if (plugIns != 0) {
                        if (plugIns->numPartitioning == 0U) {
                            ExpertHandleNewDeviceNode(am->device, plugIns);
                        } else {
                            ExpertHandleInternalNode(am->device, plugIns);
                        }
                        BSReleasePlugInList(plugIns);
                    }
                }
                /* DEVIATION (plug and play): D11E4 and the rebuild until now answered "granted" to
                 * everything and did nothing on "removed". */
                am->result = 0;
                if (am->event == (kBSEventRemoved | kBSEventSoftRequest)) {
                    am->result = ExpertHandleRemovalQuestion(am->device);
                } else if (am->event == kBSEventRemoved) {
                    ExpertHandleRemoval(am->device);
                    BSForgetDriverProperties(am->device);
                }
                ReplyToMessage(mcb.message, 0, 0, 0);
                DFMReportInitStatus(BS_FOURCC('b', 'l', 'o', 'k'), 0U);
            } else if (type == 2U && am->subType == 1U) {
                BSStore *store = (BSStore *)am->refCon;
                BSStore *live = 0;
                uint32_t count = 0;
                /* DEVIATION (plug and play): a poll may name a record that has been deleted. */
                if (BeginLockedSection(&gBSStores.lock) == 0) {
                    live = BSLiveStoreLocked(store);
                    if (live != 0) {
                        count = live->ioRequestCount;
                    }
                    EndLockedSection(&gBSStores.lock);
                }
                if (live != 0) {
                    ReplyToMessage(mcb.message, 0, &count, 4U);
                } else {
                    ReplyToMessage(mcb.message, kBSErrIOFailed, 0, 0);
                }
            } else {
                /* DEVIATION (server hardening): D11E4 never answers these, so the sender waits for ever. */
                ReplyToMessage(mcb.message, kBSErrBadMessage, 0, 0);
            }
        } else {
            const BSStateMessage *sent = (const BSStateMessage *)mcb.messageContents;
            BSStateMessage       *copy;
            /* DEVIATION (server hardening): D11E4 copies a whole message without looking at its size. */
            if (sent == 0 || mcb.messageContentsSize < sizeof(BSStateMessage) ||
                (sent->selector != 1U && sent->selector != 2U)) {
                ReplyToMessage(mcb.message, kBSErrBadMessage, 0, 0);
                continue;
            }
            copy = (BSStateMessage *)PoolAllocateDefault(sizeof(BSStateMessage), 0);
            BlockMoveData(sent, copy, sizeof(BSStateMessage));
            ReplyToMessage(mcb.message, 0, 0, 0);
            if (copy->selector == 1U) {
                ExpertHandleStoreStateChangeRequest(copy);
            } else if (copy->selector == 2U) {
                BSStore *live = 0;
                /* DEVIATION (plug and play): no task for a Store that is gone; hold it for the task. */
                if (BeginLockedSection(&gBSStores.lock) == 0) {
                    live = BSLiveStoreLocked(copy->store);
                    if (live != 0) {
                        live->busy++;
                    }
                    EndLockedSection(&gBSStores.lock);
                }
                if (live == 0) {
                    PoolDeallocate(copy);
                } else if (CreateTask(BS_FOURCC('B', 'S', 'S', 'T'), CurrentKernelProcessID(),
                                      BSD11E4EntryPoints[kTV_StoreStateChange], copy, 0, 0x2000U, 0, 0U,
                                      &task) != 0) {
                    BSAdd(&live->busy, 0xFFFFFFFFU);
                }
            }
        }
    }
    return 0;
}

static BSMappingPlugIn *SelectMappingPlugIn(BSStore *store, BSMappingPlugIn *list)
{
    BSMappingPlugIn *best = 0;
    uint32_t         bestConfidence = 0;

    for (; list != 0; list = list->next) {
        uint32_t   confidence = 0;
        BSOSStatus err = (BSOSStatus)BSCALL2(list->ops.DeviceExamine, store, &confidence);
        if (err == 0 && bestConfidence < confidence) {
            bestConfidence = confidence;
            best = list;
        }
    }
    if (best != 0) {
        best->selected = 1;
    }
    return best;
}

static BSOSStatus SelectAndAttachPartitioningPlugIn(BSRegEntryID *device, BSPartitioningPlugIn *list)
{
    BSPartitioningPlugIn *best = 0;
    uint32_t              bestCertainty = 0, idSize = 12, conn = 0;
    char                  idBuf[16];
    BSStore              *store;
    BSOSStatus            err;

    err = RegistryPropertyGet(device, "Id", idBuf, &idSize);
    if (err != 0 || idSize != 12) {
        BSAssert("(retVal == noErr) && (propSize == sizeof(BSStoreID))", 0, kBSExpertFile, 0x3B0);
        BSAssert("(retVal == noErr) && (propSize == sizeof(BSStoreID))", "failed_get_ID", kBSExpertFile, 0x3B0);
        return err;
    }
    store = FindStoreByRef(device);
    if (store == 0) {
        BSAssert("theStore != 0", 0, kBSExpertFile, 0x3B5);
        BSAssert("theStore != 0", "failed_FindStore", kBSExpertFile, 0x3B5);
        return err;
    }
    err = BSStoreOpen(device, 7U, &conn);
    if (err != 0) {
        BSAssert(kBSNoErr, 0, kBSExpertFile, 0x3B9);
        BSAssert(kBSNoErr, "failed_BSStoreOpen", kBSExpertFile, 0x3B9);
        return err;
    }
    store->ppiConnection = conn;
    err = 0;
    for (; list != 0; list = list->next) {
        uint32_t certainty = 0;
        err = (BSOSStatus)BSCALL2(list->ops.Examine, conn, &certainty);
        if (err == 0 && bestCertainty < certainty) {
            bestCertainty = certainty;
            best = list;
        }
    }
    if (best == 0) {
        BSStoreConnClose(conn);
        err = kBSErrNoPartitioningPI;
    } else {
        best->selected = 1;
        err = AttachPartitioningPlugIn(store, best);
    }
    return err;
}

static BSOSStatus SetupStore(BSSetupStoreParam *p);

static BSOSStatus SetupStoreTask(void *param)
{
    BSSetupStoreParam *p = (BSSetupStoreParam *)param;
    BSStore           *store = p->store;
    BSOSStatus         err = SetupStore(p);

    BSStopMonitoringStore(store, 1U);          /* gone while it was being registered */
    BSReleasePlugInList(p->plugIns);
    PoolDeallocate(p);
    BSAdd(&store->busy, 0xFFFFFFFFU);
    return err;
}

/* D11E4's SetupStoreTask, which now also gives up when the device goes. */
static BSOSStatus SetupStore(BSSetupStoreParam *p)
{
    BSStore           *store = p->store;
    BSMappingPlugIn   *plugIn;
    uint32_t           ref = 0, result, i;
    BSOSStatus         err = 0;

    if (BSStoreGone(store)) {
        return 0;
    }
    plugIn = SelectMappingPlugIn(store, p->plugIns->mapping);
    if (plugIn == 0 || BSStoreGone(store)) {
        return 0;
    }
    if (AttachMappingPlugIn(store, plugIn) != 0) {
        BSAssert(kBSNoErr, 0, kBSExpertFile, 0x447);
        BSAssert(kBSNoErr, "failed_AttachMappingPlugIn", kBSExpertFile, 0x447);
        return 0;
    }
    if (p->store->curState == kBSStateOffline || BSStoreGone(store)) {
        return 0;
    }
    BSNameRegistryStoreInsert(p->store);
    if (BSStoreGone(store)) {
        BSNameRegistryStoreRemove(store);
        return 0;
    }
    if (p->store->isFilesystem) {
        result = DevNNotifyThatThisChanged(BS_FOURCC('f', 'i', 'l', 'e'), 0U, &p->store->regEntry,
                                           gBSNotificationObject, &ref, 0);
        while (result == 1U && !BSStoreGone(store)) {
            DelayFor(1000);
            result = DevNNotifyThatThisChanged(BS_FOURCC('f', 'i', 'l', 'e'), 0U, &p->store->regEntry,
                                               gBSNotificationObject, &ref, 0);
        }
    } else {
        DevNNotifyEvents(0U, &p->store->regEntry, gBSNotificationObject, &ref, 0);
    }
    if (store->isPhysical && !BSStoreGone(store)) {
        for (i = 0; i < p->store->numComponents; i++) {
            err = PMMonitorUsage(&p->store->components[i]->sourceNode, gBSNotificationObject, p->store,
                                 &p->store->pmMonitorRef);
        }
        if (err != 0) {
            BSAssert(kBSNoErr, 0, kBSExpertFile, 0x486);
        }
    }
    return 0;    /* D11E4 keeps the parameter block and plug-in list */
}

static void ReinitializeStore(BSStore *store)
{
    BSStoreMPIInfo info;

    if (BSStoreGone(store)) {
        return;
    }
    BSCALL2(store->mappingOps.GetInfo, store, &info);
    store->curState = info.curState;
    BlockMoveData(&info.storeSize, store->storeSize, 8);
    store->readBlockSize = U32SetU(info.readBlockSize.hi, info.readBlockSize.lo);
    store->writeBlockSize = U32SetU(info.writeBlockSize.hi, info.writeBlockSize.lo);
    store->readOnly = (BSBoolean)(info.isWriteable == 0);
    CStrNCopy(store->name, info.name, 0x100U);
    store->isPartitionable = info.isPartitionable;
    store->isFilesystem = info.isFilesystem;
    store->isEjectable = info.isEjectable;
    store->partitioned = 0;
    store->numPartitions = 0;
}

/* ================================================================================================
 * BSNavigationServer.c — Store iterators (code+0x214C..0x2FB0)
 * ============================================================================================== */
#define kBSIterNoMore   (-2554)    /* 0xFFFFF606 */
#define kBSIterNoFrame  (-2555)    /* 0xFFFFF605 */
#define kBSIterNoStore  (-2539)
#define kBSIterNoMemory (-2537)

static void BSIteratorStamp(BSStoreIterator *it)
{
    BSUInt64 now = UpTime();
    BlockMoveData(&now, it->timestamp, 8);
}

static BSOSStatus BSStoreIteratorCreateFunc(BSRegEntryID *start, BSPortID port, BSStoreIterator **out)
{
    BSStore         *store;
    BSStoreIterator *it;
    BSOSStatus       err;

    if (RegistryEntryIDCompare(0, start) == 1) {
        store = 0;
    } else {
        store = FindStoreByRef(start);
        if (store == 0) {
            return kBSIterNoStore;
        }
    }
    it = (BSStoreIterator *)PoolAllocateDefault(sizeof(BSStoreIterator), 1);
    if (it == 0) {
        BSAssert("newIterator != 0", 0, kBSNavigationFile, 0x4E);
        BSAssert("newIterator != 0", "failed_allocate", kBSNavigationFile, 0x4E);
        return kBSIterNoMemory;
    }
    it->store = store;
    if (store != 0) {
        it->child = 0;
        it->parent = 0;
        it->parentIndex = 0xFFFFFFFFU;
    }
    err = CreateObject(port, it, 0U, &it->object);
    if (err == 0) {
        BSIteratorStamp(it);
        it->next = gBSIterators;
        gBSIterators = it;
        gBSIteratorCount++;
        *out = it;
        err = 0;
    } else {
        BSAssert(kBSNoErr, 0, kBSNavigationFile, 0x5B);
        BSAssert(kBSNoErr, "failed_CreateObject", kBSNavigationFile, 0x5B);
        PoolDeallocate(it);
    }
    return err;
}

static void BSStoreIteratorDisposeFunc(BSStoreIterator *it)
{
    BSStoreIterator *cur;
    BSIteratorFrame *f, *nf;

    if (it == 0) {
        BSAssert("theIterator != 0", 0, kBSNavigationFile, 0x73);
        BSAssert("theIterator != 0", "bad_iterator", kBSNavigationFile, 0x73);
        return;
    }
    DeleteObject(it->object);
    cur = gBSIterators;
    if (cur == 0) {
        BSAssert("gIteratorList != 0", 0, kBSNavigationFile, 0x79);
        BSAssert("gIteratorList != 0", "empty_list", kBSNavigationFile, 0x79);
        return;
    }
    if (cur == it) {
        gBSIterators = it->next;
    } else {
        while (cur->next != it) {
            cur = cur->next;
            if (cur == 0) {
                BSAssert("curIterator != 0", 0, kBSNavigationFile, 0x84);
                BSAssert("curIterator != 0", "not_on_list", kBSNavigationFile, 0x84);
                return;
            }
        }
        cur->next = it->next;
    }
    gBSIteratorCount--;
    for (f = it->stack; f != 0; f = nf) {
        nf = f->prev;
        PoolDeallocate(f);
    }
    PoolDeallocate(it);
}

static BSOSStatus BSStoreIteratorNextChildFunc(BSStoreIterator *it, BSRegEntryID *out, BSBoolean *done)
{
    BSStore *prev;

    *done = 0;
    if (gBSStores.nrHead == 0) {
        return kBSIterNoMore;
    }
    BSIteratorStamp(it);
    prev = it->child;
    it->child = 0;
    if (prev == 0) {
        if (it->store == 0) {
            it->child = gBSStores.nrHead;
        } else {
            it->child = it->store->children[0];
            it->childIndex = 0;
        }
    } else if (it->store == 0) {
        if (prev->nrNext != 0) {
            it->child = prev->nrNext;
        }
    } else if (it->childIndex + 1U < it->store->numChildren) {
        it->childIndex++;
        it->child = it->store->children[it->childIndex];
    }
    *done = 0;
    if (it->child == 0 || BSStoreGone(it->child)) {
        it->child = 0;
        return kBSIterNoMore;
    }
    BlockMoveData(&it->child->regEntry, out, sizeof(BSRegEntryID));
    return 0;
}

static BSOSStatus BSStoreIteratorNextParentFunc(BSStoreIterator *it, BSRegEntryID *out, BSBoolean *done)
{
    BSIteratorFrame *f, *nf;

    *done = 0;
    if (it->parent == 0) {
        if (it->store == 0) {
            return kBSIterNoMore;
        }
        it->parent = it->store->parents[0];
        it->parentIndex = 0;
    } else {
        if (it->store->numParents <= it->parentIndex + 1U) {
            return kBSIterNoMore;
        }
        it->parentIndex++;
        it->parent = it->store->parents[it->parentIndex];
    }
    if (BSStoreGone(it->parent)) {
        return kBSIterNoMore;
    }
    BSIteratorStamp(it);
    BlockMoveData(&it->parent->regEntry, out, sizeof(BSRegEntryID));
    for (f = it->stack; f != 0; f = nf) {
        nf = f->prev;
        PoolDeallocate(f);
    }
    it->stack = 0;        /* DEVIATION: D11E4 frees the frames but keeps the stale pointer */
    return 0;
}

static BSOSStatus BSStoreIteratorEnterFunc(BSStoreIterator *it, BSRegEntryID *out)
{
    BSIteratorFrame *f;
    uint32_t         i;

    if (it->child == 0 || it->child->numChildren == 0 || BSStoreGone(it->child)) {
        return kBSIterNoMore;
    }
    f = (BSIteratorFrame *)PoolAllocateDefault(sizeof(BSIteratorFrame), 0);
    f->timestamp[0] = it->timestamp[0];
    f->timestamp[1] = it->timestamp[1];
    f->timestamp[2] = it->timestamp[2];
    f->timestamp[3] = it->timestamp[3];
    f->parent = it->parent;
    f->parentIndex = it->parentIndex;
    f->prev = it->stack;
    it->stack = f;
    it->parent = it->store;
    it->parentIndex = 0xFFFFFFFFU;
    for (i = 0; i < it->child->numParents; i++) {
        if (it->child->parents[i] == it->parent) {
            it->parentIndex = i;
            break;
        }
    }
    it->store = it->child;
    it->child = it->store->children[0];
    BlockMoveData(&it->child->regEntry, out, sizeof(BSRegEntryID));
    return 0;
}

static BSOSStatus BSStoreIteratorExitFunc(BSStoreIterator *it, BSRegEntryID *out)
{
    BSIteratorFrame *f;

    if (it->stack == 0) {
        return kBSIterNoFrame;
    }
    if (it->store == 0) {
        return kBSIterNoMore;
    }
    f = it->stack;
    it->stack = f->prev;
    it->child = it->store;
    it->store = it->parent;
    it->parent = f->parent;
    BlockMoveData(&it->child->regEntry, out, sizeof(BSRegEntryID));
    PoolDeallocate(f);
    return 0;
}

static BSOSStatus BSStoreIteratorRestartChildrenFunc(BSStoreIterator *it, BSRegEntryID *out)
{
    if (it->store == 0) {
        it->child = gBSStores.nrHead;
    } else {
        if (it->store->numChildren == 0) {
            return kBSIterNoMore;
        }
        it->child = it->store->children[0];
        it->childIndex = 0;
    }
    if (it->child == 0 || BSStoreGone(it->child)) {
        it->child = 0;
        return kBSIterNoMore;
    }
    BlockMoveData(&it->child->regEntry, out, sizeof(BSRegEntryID));
    return 0;
}

static BSOSStatus BSStoreIteratorRestartParentsFunc(BSStoreIterator *it, BSRegEntryID *out)
{
    if (it->store == 0 || it->store->numParents == 0) {
        return kBSIterNoMore;
    }
    it->parent = it->store->parents[0];
    it->parentIndex = 0;
    if (BSStoreGone(it->parent)) {
        return kBSIterNoMore;
    }
    BlockMoveData(&it->parent->regEntry, out, sizeof(BSRegEntryID));
    return 0;
}

/* ================================================================================================
 * BSNotification.c — request tracking (code+0x2FE4..0x3988)
 * ============================================================================================== */
static BSOSStatus BSInitNotifyQueue(BSNotifyQueue *q)
{
    BSOSStatus err = CreateKernelQueue(0U, &q->kernelQueue);
    q->count = 0;
    q->doneHead = 0;
    q->doneTail = 0;
    q->head = 0;
    return err;
}

static BSOSStatus BSCleanupNotifyQueue(BSNotifyQueue *q)
{
    BSOSStatus err = DeleteKernelQueue(q->kernelQueue);
    if (err == 0) {
        q->kernelQueue = 0;
    } else {
        BSAssert(kBSNoErr, 0, kBSNotificationFile, 0x69);
        BSDebugMsg("DeleteKernelQueue failed in BSCleanupNotifyQueue");
        BSAssert(kBSNoErr, "failed_DeleteKernelQueue", kBSNotificationFile, 0x69);
    }
    return err;
}

static BSIORequestBlock *BSTrackPlugInRequest(BSStore *store, BSIORequestBlock *parentRequest, void *privateData)
{
    BSNotifyQueue    *q = parentRequest->queue;
    BSIORequestBlock *b = BSAllocateRequestBlock();

    if (b == 0) {
        BSAssert("newBlock != 0", 0, kBSNotificationFile, 0x8E);
        BSDebugMsg("BSAllocateRequestBlock returned NULL");
        BSAssert("newBlock != 0", "failed_BSAllocateRequestBlock", kBSNotificationFile, 0x8E);
        return 0;
    }
    b->flags = 0;
    b->queue = q;
    b->store = store;
    b->parentStore = parentRequest->store;
    b->privateData = privateData;
    if (q->head == 0) {
        q->head = b;
        b->prev = 0;
    } else {
        b->next = q->head;
        q->head->prev = b;
        q->head = b;
    }
    q->count++;
    b->parentRequest = parentRequest;
    parentRequest->outstanding++;
    return b;
}

BSOSStatus BSTrackOtherFamilyRequest(BSStore *ioStore, BSIORequestBlock *curRequest, void *privateData,
                                     BSKernelNotification *retNotify)
{
    BSIORequestBlock *b = BSTrackPlugInRequest(ioStore, curRequest, privateData);
    if (b == 0) {
        BSAssert("curBlock != 0", 0, kBSNotificationFile, 0xCE);
        BSDebugMsg("BSTrackOtherFamilyRequest - BSTrackPlugInRequest failed");
        BSAssert("curBlock != 0", "failed_BSTrackPlugInRequest", kBSNotificationFile, 0xCE);
        return kBSErrNoMemory;
    }
    retNotify->word0 = 0;
    retNotify->word1 = 0;
    retNotify->word2 = 0;
    retNotify->kernelQueue = curRequest->queue->kernelQueue;
    retNotify->queueP1 = b;
    return 0;
}

static void BSReqFinished(BSIORequestBlock *req, BSOSStatus status, BSErrorList *errors)
{
    BSNotifyQueue *q;

    req->status = status;
    req->errors = errors;
    q = req->queue;
    if (req->prev == 0) {
        if (req != q->head) {
            BSAssert("finishedRequest == curQueue->head", 0, kBSNotificationFile, 0xFC);
            BSDebugMsg("BSReqFinished called with a BSIORequestBlock not on its own queue");
            BSAssert("finishedRequest == curQueue->head", "requestNotOnQueue", kBSNotificationFile, 0xFC);
            return;
        }
        q->head = q->head->next;
        if (q->head != 0) {
            q->head->prev = 0;
        }
    } else {
        req->prev->next = req->next;
        /* DEVIATION (site 1, owner decision 2026-12-19, B4 batch 3): D11E4 does
         * req->next->prev = req->prev with no test of next (BSWaitForNotification, site 2, tests it).
         * We test next first, as site 2 does. */
        if (req->next != 0) {
            req->next->prev = req->prev;
        }
    }
    req->next = 0;
    if (q->doneTail == 0) {
        req->prev = 0;
        q->doneHead = req;
        q->doneTail = req;
    } else {
        req->prev = q->doneTail;
        req->prev->next = req;
        q->doneTail = req;
    }
}

static BSOSStatus BSWaitForNotification(BSNotifyQueue *q, int32_t timeout, BSIORequestBlock **out,
                                        BSOSStatus *status)
{
    BSIORequestBlock *req;

    if (q->doneHead == 0) {
        void      *p1 = 0, *p2 = 0, *p3 = 0;
        BSOSStatus err = WaitOnKernelQueue(q->kernelQueue, &p1, &p2, &p3, timeout);
        /* DEVIATION (plug and play): D11E4 compares -0x961 (-2401), which is kernelIncompleteErr ("the
         * queue was deleted"), not the time-out; it never passes a time-out, so it did not matter there. */
        if (err == kBSTimeoutErr && timeout != kBSForever) {
            return kBSTimeoutErr;
        }
        if (err != 0) {
            BSAssert(kBSNoErr, 0, kBSNotificationFile, 0x14E);
            BSDebugMsg("WaitOnKernelQueue failed");
            BSAssert(kBSNoErr, "failed_WaitOnKernelQueue", kBSNotificationFile, 0x14E);
            return err;
        }
        req = (BSIORequestBlock *)p1;
        /* DEVIATION (plug and play): a completion may still arrive for a request that was finished
         * with an error because its device had gone (BSAbandonGone). Only a request that is still
         * pending on this queue is taken; a late one counts as a tick. */
        {
            BSIORequestBlock *b = q->head;
            while (b != 0 && b != req) {
                b = b->next;
            }
            if (b == 0) {
                return kBSTimeoutErr;
            }
        }
        if (status != 0) {
            *status = (BSOSStatus)(uintptr_t)p3;
        }
        if (req->prev == 0) {
            q->head = req->next;
        } else {
            req->prev->next = req->next;
        }
        if (req->next != 0) {
            req->next->prev = req->prev;
        }
    } else {
        req = q->doneHead;
        q->doneHead = req->next;
        if (req->next == 0) {
            q->doneTail = 0;
        } else {
            req->next->prev = 0;
        }
        req->next = 0;
        /* DEVIATION (site 3, owner decision 2026-12-19, B4 batch 3): D11E4 writes *status here with no
         * NIL test (the other branch tests it). We test it as the other branch does. */
        if (status != 0) {
            *status = req->status;
        }
    }
    req->flags &= ~1U;
    req->parentRequest->outstanding--;
    *out = req;
    return 0;
}

static BSIORequestBlock *BSAllocateRequestBlock(void)
{
    BSIORequestBlock *b = (BSIORequestBlock *)PoolAllocateResident(sizeof(BSIORequestBlock), 1);

    /* DEVIATION (site 7, owner decision 2026-12-19, B4 batch 3): D11E4 counts the block even when the
     * allocation fails and its caller then calls BSDeallocateRequestBlock(0). We count only a block
     * we got (see BSDeallocateRequestBlock, which now ignores NIL). */
    if (b != 0) {
        gBSRequestBlockCount++;
    }
    return b;
}

static void BSDeallocateRequestBlock(BSIORequestBlock *block)
{
    /* DEVIATION (site 7, owner decision 2026-12-19, B4 batch 3): D11E4 decrements the block count and
     * passes NIL to PoolDeallocate. We ignore NIL. */
    if (block == 0) {
        return;
    }
    gBSRequestBlockCount--;
    PoolDeallocate(block);
}

/* ================================================================================================
 * BSServer.c — main, family server (code+0x39B4..0x4998)
 * ============================================================================================== */
static BSOSStatus RegisterBlockStorage(BSObjectID *familyObject)
{
    BSRegEntryID entry;
    BSOSStatus   err;

    err = RegistryCStrEntryCreate(0, ":Servers:BlockStorage", &entry);
    if (err != 0) {
        BSAssert(kBSNoErr, 0, kBSServerFile, 0x16D);
        BSDebugMsg("Couldn't insert root of Block Storage tree in Name Registry");
        BSAssert(kBSNoErr, "failed_RegistryCStrEntryCreate", kBSServerFile, 0x16D);
        return err;
    }
    err = RegistryPropertyCreate(&entry, "Object", familyObject, 4U);
    if (err != 0) {
        BSAssert(kBSNoErr, 0, kBSServerFile, 0x172);
        BSDebugMsg("Couldn't create property for Block Storage message object");
        BSAssert(kBSNoErr, "failed_RegistryPropertyCreate", kBSServerFile, 0x172);
        return err;
    }
    err = RegistryCStrEntryCreate(0, ":Servers:BlockStorage:Stores", &entry);
    if (err != 0) {
        BSAssert(kBSNoErr, 0, kBSServerFile, 0x176);
        BSDebugMsg("Couldn't create root of Stores tree");
        BSAssert(kBSNoErr, "failed_RegistryCStrEntryCreate_Stores", kBSServerFile, 0x176);
    }
    return err;
}

#define BS_REQUIRE_NOERR(err, line, msg, label)                     \
    do {                                                            \
        if ((err) != 0) {                                           \
            BSAssert(kBSNoErr, 0, kBSServerFile, (line));           \
            BSDebugMsg(msg);                                        \
            BSAssert(kBSNoErr, #label, kBSServerFile, (line));      \
            goto label;                                             \
        }                                                           \
    } while (0)

BSOSStatus BlockStorageServerD11E4_Main(void)
{
    BSOSStatus err;
    BSObjectID blockStorageObject = 0;
    BSTaskID   task;
    uint32_t   events[2];
    uint32_t   registration;

    err = CreateLock(&gBSStores.lock, 0U);
    BS_REQUIRE_NOERR(err, 197, "CreateLock for BSMasterStoreList failed", failed_CreateLock_Stores);
    err = CreateLock(&gBSConnections.lock, 0U);
    BS_REQUIRE_NOERR(err, 202, "CreateLock for BSMasterStoreConnectionList failed", failed_CreateLock_Connections);
    err = CreatePort(0U, &gBSMasterPort);
    BS_REQUIRE_NOERR(err, 210, "CreatePort for BSMasterPort failed", failed_CreatePort_BSMasterPort);
    err = CreateObject(gBSMasterPort, (void *)233, 0U, &blockStorageObject);   /* refcon 233 as in D11E4 */
    BS_REQUIRE_NOERR(err, 215, "CreateObject failed for blockStorageObject", failed_CreateObject_BlockStorageObject);
    err = RegisterBlockStorage(&blockStorageObject);
    if (err != 0) {
        BSAssert(kBSNoErr, "failed_RegisterBlockStorage", kBSServerFile, 218);
        goto failed_RegisterBlockStorage;
    }
    err = CreatePort(0U, &gBSStorePort);
    BS_REQUIRE_NOERR(err, 226, "CreateLock for BSMasterStoreConnectionList failed", failed_CreatePort_BSStorePort);
    err = CreatePort(0U, &gBSNotificationPort);
    BS_REQUIRE_NOERR(err, 236, "CreatePort failed for BSNotificationPort", failed_CreatePort_BSNotificationPort);
    err = CreateObject(gBSNotificationPort, 0, 0U, &gBSNotificationObject);
    BS_REQUIRE_NOERR(err, 241, "CreateObject failed for BSNotificationObject",
                     failed_CreateObject_BSNotificationObject);
    err = CreateTask(BS_FOURCC('B', 'S', 'S', 'C'), CurrentKernelProcessID(), BSD11E4EntryPoints[kTV_StoreConnServer],
                     0, 0, 0x2000U, 0, 0U, &task);
    BS_REQUIRE_NOERR(err, 252, "CreateTask failed for Block Storage Store Connection Server", failed_CreateTask_BSSC);
    err = AcceptMessage(gBSStorePort, 1U, BSD11E4EntryPoints[kTV_StoreConnAccept],
                        BSD11E4EntryPoints[kTV_StoreConnAcceptException], 0x00010000U, 0);
    BS_REQUIRE_NOERR(err, 261, "AcceptMessage failed for Block Storage Connections", failed_CreateTask_BSSC);
    err = CreateTask(BS_FOURCC('B', 'S', 'E', 'X'), CurrentKernelProcessID(), BSD11E4EntryPoints[kTV_ExpertTask],
                     0, 0, 0x2000U, 0, 0U, &task);
    BS_REQUIRE_NOERR(err, 273, "CreateTask failed for Block Storage Expert", failed_CreateTask_BSSC);
    err = CreateTask(BS_FOURCC('B', 'S', 'F', 'S'), CurrentKernelProcessID(), BSD11E4EntryPoints[kTV_FamilyServer],
                     0, 0, 0x2000U, 0, 0U, &task);
    BS_REQUIRE_NOERR(err, 285, "CreateTask failed for Block Storage Family Server", failed_CreateTask_BSSC);
    events[0] = 0U;
    events[1] = 1U;
    err = DevNRegisterInterestIn(BS_FOURCC('b', 'l', 'o', 'k'), 2U, events, gBSNotificationObject, &registration, 0);
    BS_REQUIRE_NOERR(err, 298, "DevNRegisterInterestIn failed when trying to register interest in new Block "
                     "Storage devices", failed_CreateTask_BSSC);
    return 0;

failed_CreateTask_BSSC:
    DeleteObject(gBSNotificationObject);
failed_CreateObject_BSNotificationObject:
    DeletePort(gBSNotificationPort);
failed_CreatePort_BSNotificationPort:
    DeletePort(gBSStorePort);
failed_CreatePort_BSStorePort:
failed_RegisterBlockStorage:
    DeleteObject(blockStorageObject);
failed_CreateObject_BlockStorageObject:
    DeletePort(gBSMasterPort);
failed_CreatePort_BSMasterPort:
    DeleteLock(&gBSConnections.lock);
failed_CreateLock_Connections:
    DeleteLock(&gBSStores.lock);
failed_CreateLock_Stores:
    return err;
}

/*
 * Requests are checked before their fields are used (server hardening). Every legal message is one the
 * BlockStorage library builds (selector, size): family port: 1 (0x18), 0x01000001 (0x14), 0x01000002..8
 * (4, to an iterator object); store connections: 1, 4, 0x12 (4), 0x13 (8), 8 (0x0C), 9 (0x150), and, as
 * type 1 messages, 2, 3, 5 (0x0C). The library sends by choice, so the kernel hands over its whole
 * message. A rejected request is answered with kBSErrBadMessage.
 */

/* DEVIATION (server hardening): D11E4 takes the refcon of any object on the family port as the iterator,
 * also the family object's own (233). Only this task touches the list. */
static BSBoolean BSIsIterator(const BSStoreIterator *it)
{
    const BSStoreIterator *cur;

    for (cur = gBSIterators; cur != 0; cur = cur->next) {
        if (cur == it) {
            return 1;
        }
    }
    return 0;
}

typedef struct BSFamilyReply { BSRegEntryID entry; BSBoolean done; uint8_t pad[3]; } BSFamilyReply;
static BSOSStatus ServerBSStoreOpen(BSMessageControlBlock *mcb, void *reply, uint32_t *replySize);

static void DispatchFamilyMessage(BSMessageControlBlock *mcb)
{
    uint32_t         replySize = 0;
    BSOSStatus       result = 0;
    uint8_t          replyBuf[0x400];
    BSFamilyReply   *r = (BSFamilyReply *)(void *)replyBuf;
    BSStoreIterator *it = (BSStoreIterator *)mcb->refcon;

    if (mcb->messageContentsSize > 3U) {
        uint32_t *c = (uint32_t *)mcb->messageContents;
        uint32_t  sel = c[0];
        if (sel >= 0x01000002U && sel <= 0x01000008U && !BSIsIterator(it)) {
            sel = 0U;                                   /* an iterator call on an object that is none */
        }
        switch (sel) {
        case 1U:                                        /* BSStoreOpen */
            if (mcb->messageContentsSize == 0x18U) {
                result = ServerBSStoreOpen(mcb, replyBuf, &replySize);
            } else {
                result = kBSErrBadMessage;
            }
            break;
        case 0x01000001U: {                             /* iterator create */
            BSStoreIterator *newIt = 0;
            if (mcb->messageContentsSize == 0x14U) {
                result = BSStoreIteratorCreateFunc((BSRegEntryID *)(void *)(c + 1), gBSMasterPort, &newIt);
                if (result == 0) {
                    replySize = 4;
                    BlockMoveData(newIt, replyBuf, 4);     /* the iterator's ObjectID */
                }
            } else {
                result = kBSErrBadMessage;
            }
            break;
        }
        case 0x01000002U: BSStoreIteratorDisposeFunc(it); break;
        case 0x01000003U: result = BSStoreIteratorEnterFunc(it, &r->entry); replySize = 0x14; break;
        case 0x01000004U: result = BSStoreIteratorExitFunc(it, &r->entry); replySize = 0x14; break;
        case 0x01000005U: result = BSStoreIteratorRestartChildrenFunc(it, &r->entry); replySize = 0x14; break;
        case 0x01000006U: result = BSStoreIteratorRestartParentsFunc(it, &r->entry); replySize = 0x14; break;
        case 0x01000007U: result = BSStoreIteratorNextChildFunc(it, &r->entry, &r->done); replySize = 0x14; break;
        case 0x01000008U: result = BSStoreIteratorNextParentFunc(it, &r->entry, &r->done); replySize = 0x14; break;
        /* DEVIATION (server hardening): D11E4 answers success to what it does not know. */
        default: result = kBSErrBadMessage; break;
        }
    } else {
        result = kBSErrBadMessage;
    }
    /* DEVIATION (site 13, owner decision 2026-12-19, B4 batch 3): D11E4 replies with 20 bytes of the
     * unset stack buffer when an iterator call failed, so stack bytes reach the client. We send the same
     * 20 bytes, zeroed, so the reply length the client expects is unchanged. */
    if (result != 0 && replySize == 0x14U) {
        BlockZero(replyBuf, 0x14U);
    }
    if (replySize == 0) {
        ReplyToMessage(mcb->message, result, 0, 0);
    } else {
        ReplyToMessage(mcb->message, result, replyBuf, replySize);
    }
}

/* Free the records deleted by BSDestroyGoneStore. Only this task uses iterators, and it does so between
 * two calls of this: an iterator that stood in a freed record goes back to the root. */
static void BSReapDeadStores(void)
{
    BSStore *dead, *next;

    if (gBSDead == 0 || BeginLockedSection(&gBSStores.lock) != 0) {
        return;
    }
    dead = gBSDead;
    gBSDead = 0;
    EndLockedSection(&gBSStores.lock);
    for (; dead != 0; dead = next) {
        BSStoreIterator *it;
        uint32_t         i;

        next = dead->next;
        for (it = gBSIterators; it != 0; it = it->next) {
            BSIteratorFrame *f;
            BSBoolean        inside = (BSBoolean)(it->store == dead || it->parent == dead);

            for (f = it->stack; f != 0; f = f->prev) {
                if (f->parent == dead) {
                    inside = 1;
                }
            }
            if (inside) {
                while (it->stack != 0) {
                    f = it->stack;
                    it->stack = f->prev;
                    PoolDeallocate(f);
                }
                it->store = 0;
                it->parent = 0;
                it->child = 0;
                it->parentIndex = 0xFFFFFFFFU;
            } else if (it->child == dead) {
                it->child = 0;
            }
        }
        for (i = 0; i < dead->numComponents; i++) {
            PoolDeallocate(dead->components[i]);
        }
        PoolDeallocate(dead);
    }
}

static BSOSStatus DoFamilyServer(void *param)
{
    BSMessageControlBlock mcb;
    uint8_t               buffer[0x100];
    BSOSStatus            err;

    (void)param;
    for (;;) {
        err = ReceiveMessageSync(gBSMasterPort, 0xFFFFFFFFU, &mcb, buffer, sizeof(buffer), 0, kBSForever);
        if (err != 0) {
            BSAssert(kBSNoErr, 0, kBSServerFile, 0x199);
            /* DEVIATION (site 4, owner decision 2026-12-19, B4 batch 3): D11E4 dispatches the message
             * after a failed receive. We skip it, as BSExpertTask does. There is no sender to answer: the
             * kernel writes the control block only when it has delivered the message. */
            continue;
        }
        BSReapDeadStores();
        DispatchFamilyMessage(&mcb);
    }
    return 0;
}

/* ================================================================================================
 * BSServerStoreConnGoToState.c (code+0x49C0..0x5BF8)
 * ============================================================================================== */
static BSOSStatus ServerBSStoreConnGetPartition(BSStore *store, uint32_t targetSpace, uint32_t entryNum,
                                                void *target)
{
    BSPartitionDescriptor desc;
    BSOSStatus            err;

    if (BSStoreGone(store)) {
        return kBSErrIOFailed;
    }
    if (store->partitioned != 1) {
        return kBSErrNotPartitioned;
    }
    err = (BSOSStatus)BSCALL3(store->partitioningOps.GetEntry, store, entryNum, &desc);
    if (err == 0) {
        err = InterspaceBlockCopy(CurrentAddressSpaceID(), targetSpace, &desc, target, sizeof(desc), 2U);
    }
    return err;
}

static BSOSStatus ServerBSStoreConnSetPartitionInfo(BSStore *store, uint32_t entryNum, BSPartitionDescriptor *desc)
{
    if (BSStoreGone(store)) {
        return kBSErrIOFailed;
    }
    if (store->partitioned != 1) {
        return kBSErrNotPartitioned;
    }
    return (BSOSStatus)BSCALL3(store->partitioningOps.SetEntry, store, entryNum, desc);
}

static BSOSStatus ServerBSStoreConnClose(BSStoreConnection *conn)
{
    BSStore *store;

    DeleteObject(conn->object);
    store = conn->store;
    BSAdd(&store->numConnections, 0xFFFFFFFFU);
    store->openMode = 0;
    RemoveStoreConnection(conn);
    ServerBSStoreConnFlush(store);
    return 0;
}

static BSOSStatus QuiesceStore(BSStore *store);

static BSOSStatus ServerBSStoreConnDeleteAndClose(BSStoreConnection *conn)
{
    BSStore *store = conn->store;
    uint32_t allowed = store->partitioned ? 2U : 1U;

    if (BSStoreGone(store)) {
        return kBSErrIOFailed;
    }
    if (store->numChildren != 0) {
        return kBSErrStoreInUse;
    }
    if (allowed < store->numConnections) {
        return kBSErrStoreBusy;
    }
    ServerBSStoreConnClose(conn);
    QuiesceStore(store);
    DeleteQuiescentStore(store);
    return 0;
}

/* Client BSStoreInfo as D11E4 fills it (reply 0x208 bytes; D11E4 layout, see header notes). */
static BSOSStatus ServerBSStoreConnGetInfo(BSStoreConnection *conn, uint8_t *out)
{
    BSStore       *store = conn->store;
    BSStoreMPIInfo info;
    BSUInt64       v;
    uint32_t       i;

    if (BSStoreGone(store)) {
        return kBSErrIOFailed;
    }
    BlockZero(&info, sizeof(info));
    BSCALL2(store->mappingOps.GetInfo, store, &info);
    BlockMoveData(store->storeID, out, 12);
    BlockMoveData(store->storeSize, out + 0x0C, 8);
    v = U64Set((int32_t)store->readBlockSize);
    BlockMoveData(&v, out + 0x14, 8);
    v = U64Set((int32_t)store->writeBlockSize);
    BlockMoveData(&v, out + 0x1C, 8);
    *(uint32_t *)(void *)(out + 0x34) = store->numChildren;
    *(uint32_t *)(void *)(out + 0x38) = store->numParents;
    *(uint32_t *)(void *)(out + 0x3C) = store->numPartitions;
    if (store->partitioned == 0) {
        *(uint32_t *)(void *)(out + 0x40) = 0;
    } else {
        BSStorePPIInfo ppi;
        BlockZero(&ppi, sizeof(ppi));
        BSCALL2(store->partitioningOps.GetInfo, store, &ppi);
        *(uint32_t *)(void *)(out + 0x40) = ppi.maxPartitions;
    }
    out[0x44] = store->partitioned;
    out[0x45] = store->isEjectable;
    out[0x47] = (uint8_t)(store->readOnly == 0);
    out[0x48] = info.hasAutoEjectHardware;
    out[0x49] = info.isFormattable;
    out[0x4A] = store->isPartitionable;
    out[0x4B] = store->isFilesystem;
    out[0x46] = info.isBootDevice;
    BlockMoveData(&info.curFormat, out + 0x54, 16);
    for (i = 0; i < 8U; i++) {
        BlockMoveData(&info.possibleFormats[i], out + 0x64 + i * 16U, 16);
    }
    BlockMoveData(store->name, out + 0xE4, 0xFE);
    out[0x1E2] = 0;
    return 0;
}

static BSOSStatus DoOffline(BSStoreConnection *conn);

static BSOSStatus ServerBSStoreConnGoToAccessibilityState(BSStoreConnection *conn, BSAccessibilityState state)
{
    BSAccessibilityState cur = conn->store->curState;

    if (BSStoreGone(conn->store)) {
        return kBSErrIOFailed;
    }
    if (state == kBSStateOffline) {
        return (cur == kBSStateOffline) ? 0 : DoOffline(conn);
    }
    if (state == kBSState01 || state == kBSState0A) {
        return kBSErrBadState;
    }
    if (state == kBSStateOnline) {
        if (cur == kBSStateOffline) {
            return kBSErrStoreInUse;
        }
        if (cur == kBSState01 || cur == kBSState0A || cur != kBSStateOnline) {
            return kBSErrBadState;
        }
        return 0;
    }
    return kBSErrBadState;
}

static BSBoolean PreflightParent(BSStore *parent, BSStore *origin);
static BSBoolean OfflineStore(BSStore *store);
static void      OfflineParent(BSStore *store);

static BSOSStatus DoOffline(BSStoreConnection *conn)
{
    BSStore *store = conn->store;
    BSStore *parent;
    uint32_t allowed = store->partitioned ? 2U : 1U;

    if (store->isEjectable == 0) {
        return kBSErrStoreInUse;
    }
    if (store->numChildren != 0) {
        return kBSErrStoreInUse;
    }
    if (allowed < store->numConnections) {
        return kBSErrStoreInUse;
    }
    if (store->numParents >= 2U) {
        return kBSErrStoreInUse;
    }
    parent = (store->numParents == 0) ? 0 : store->parents[0];
    if (!PreflightParent(parent, store)) {
        return kBSErrStoreInUse;
    }
    ServerBSStoreConnClose(conn);
    if (OfflineStore(store)) {
        OfflineParent(parent);
    }
    return 0;
}

static BSOSStatus QuiesceStore(BSStore *store)
{
    BSPortID port;
    void    *refcon = 0;

    if (store->partitioned == 0) {
        ServerBSStoreConnFlush(store);
    } else {
        BSCALL1(store->partitioningOps.Cleanup, store);
        store->partitioned = 0;
        GetObjectInformation(store->ppiConnection, &port, &refcon);
        ServerBSStoreConnClose((BSStoreConnection *)refcon);
    }
    return 0;
}

static BSOSStatus RemoveMappingPlugIn(BSStore *store)
{
    BSCALL1(store->mappingOps.Cleanup, store);
    return 0;
}

static void RemoveChildFromParents(BSStore *store)
{
    uint32_t p, c;

    for (p = 0; p < store->numParents; p++) {
        BSStore *parent = store->parents[p];
        for (c = 0; c < parent->numChildren; c++) {
            if (parent->children[c] == store) {
                parent->numChildren--;
                for (; c < parent->numChildren; c++) {
                    parent->children[c] = parent->children[c + 1U];
                }
                parent->children[c] = 0;
                break;
            }
        }
    }
}

static BSOSStatus BSNameRegistryStoreRemove(BSStore *store)
{
    BSOSStatus err = BeginLockedSection(&gBSStores.lock);
    BSBoolean  registered;

    if (err != 0) {
        BSAssert(kBSNoErr, 0, kBSStoreLibFile, 0xE1);
        BSAssert(kBSNoErr, "failed_BeginLockedSection", kBSStoreLibFile, 0xE1);
        return err;
    }
    if (gBSStores.nrHead == store) {
        gBSStores.nrHead = store->nrNext;
    } else {
        BSStore *cur = gBSStores.nrHead;
        /* DEVIATION (site 11, owner decision 2026-12-19, B4 batch 3): D11E4 reads head->next with no test
         * that the list is non-empty. We test it. */
        while (cur != 0 && cur->nrNext != 0) {
            if (cur->nrNext == store) {
                cur->nrNext = store->nrNext;
                break;
            }
            cur = cur->nrNext;
        }
    }
    store->nrNext = 0;
    /* DEVIATION (plug and play): D11E4 deletes the entry whether or not the Store has one. */
    registered = (BSBoolean)((store->flags & kBSStoreInNR) != 0U);
    store->flags &= ~kBSStoreInNR;
    EndLockedSection(&gBSStores.lock);
    return registered ? RegDeleteEntry(0U, &store->regEntry, 0U) : 0;
}

static void OfflineParent(BSStore *store)
{
    while (store != 0) {
        BSStore  *next = (store->numParents == 0) ? 0 : store->parents[0];
        BSBoolean gone = OfflineStore(store);
        store = next;
        if (!gone) {
            break;
        }
    }
}

/* Returns true when the Store record was deleted (logical Stores); physical ones only leave the
 * Name Registry. */
static BSBoolean OfflineStore(BSStore *store)
{
    uint32_t  i;
    BSBoolean physical;

    /* DEVIATION (plug and play): D11E4 (code+0x5848..0x589C) does i++ after every child although
     * deleting a logical child moves the next one down, so every second partition was skipped. */
    i = 0;
    while (i < store->numChildren) {
        uint32_t before = store->numChildren;
        OfflineStore(store->children[i]);
        if (store->numChildren == before) {
            i++;
        }
    }
    QuiesceStore(store);
    if (!BSStoreGone(store)) {
        BSCALL2(store->mappingOps.GotoState, store, 0);
    }
    store->curState = kBSStateOffline;
    physical = (BSBoolean)(store->isPhysical != 0);
    if (physical) {
        BSNameRegistryStoreRemove(store);
    } else {
        DeleteQuiescentStore(store);
    }
    return (BSBoolean)!physical;
}

/* 0 = refuse, 1 = can go offline, 2 = not ejectable (stop walking up) */
static uint32_t PreflightOffline(BSStore *store, BSStore *origin)
{
    uint32_t allowed = (store->partitioned != 0) ? 1U : 0U;
    uint32_t i;

    if (store == origin) {
        return 1;
    }
    if (store->isEjectable == 0) {
        return 2;
    }
    if (allowed < store->numConnections) {
        return 0;
    }
    if (store->numParents >= 2U) {
        return 0;
    }
    for (i = 0; i < store->numChildren; i++) {
        if (PreflightOffline(store->children[i], origin) == 0) {
            return 0;
        }
    }
    return 1;
}

static BSBoolean PreflightParent(BSStore *parent, BSStore *origin)
{
    BSStore *cur = parent;

    if (cur != 0) {
        uint32_t ok = PreflightOffline(cur, origin);
        BSStore *from = cur;
        while (ok != 0) {
            BSStore *up = (from->numParents == 0 || from->isPhysical) ? 0 : from->parents[0];
            cur = up;
            if (up == 0) {
                break;
            }
            ok = PreflightOffline(up, from);
            from = up;
        }
    }
    return (BSBoolean)(cur == 0);
}

static void DeleteQuiescentStore(BSStore *store)
{
    RemoveMappingPlugIn(store);
    RemoveChildFromParents(store);
    BSNameRegistryStoreRemove(store);
    RemoveStore(store);
}

/* ---- a device that has gone (DEVIATION, plug and play) ----------------------------------------- */
static uint32_t BSStoreGone(const BSStore *store)
{
    return store->flags & kBSStoreGone;
}

/* Add to a count that several tasks change (delta 0xFFFFFFFF takes one away). */
static void BSAdd(uint32_t *count, uint32_t delta)
{
    if (BeginLockedSection(&gBSStores.lock) == 0) {
        *count += delta;
        EndLockedSection(&gBSStores.lock);
    }
}

/* gBSActive without a lock: the accept proc may not take one. */
static void BSActiveAdd(uint32_t delta)
{
#ifdef BS_HOST_TEST
    gBSActive += delta;
#else
    uint32_t sum;
    __asm__ volatile("    sync\n"
                     "1:  lwarx  %0,0,%2\n"
                     "    add    %0,%0,%3\n"
                     "    stwcx. %0,0,%2\n"
                     "    bne-   1b\n"
                     "    isync"
                     : "=&r"(sum), "+m"(gBSActive)
                     : "r"(&gBSActive), "r"(delta)
                     : "cc");
#endif
}

static void BSSetStoreFlags(BSStore *store, uint32_t set)
{
    if (BeginLockedSection(&gBSStores.lock) == 0) {
        store->flags |= set;
        EndLockedSection(&gBSStores.lock);
    }
}

/* The PowerServer stops asking for the usage count: of one Store, or (store 0) of every gone one. A new
 * device at the same node can then be monitored. */
static void BSStopMonitoringStore(BSStore *store, uint32_t onlyIfGone)
{
    BSStore *s;
    uint32_t ref;

    for (;;) {
        ref = 0;
        if (BeginLockedSection(&gBSStores.lock) != 0) {
            return;
        }
        for (s = gBSStores.head; s != 0; s = s->next) {
            if ((store == 0 || s == store) && (onlyIfGone == 0U || (s->flags & kBSStoreGone) != 0U) &&
                s->pmMonitorRef != 0U) {
                ref = s->pmMonitorRef;
                s->pmMonitorRef = 0;
                break;
            }
        }
        EndLockedSection(&gBSStores.lock);
        if (ref == 0U) {
            return;
        }
        PMStopMonitoring((void *)(uintptr_t)ref);
    }
}

/* May the gone record be deleted now? Lock held. */
static BSBoolean BSGoneStoreIdle(const BSStore *store)
{
    const BSStore *s;
    uint32_t       i;

    if ((store->flags & (kBSStoreGone | kBSStoreDying)) != kBSStoreGone || store->busy != 0U ||
        store->numConnections != (store->partitioned ? 1U : 0U)) {
        return 0;
    }
    for (s = gBSStores.head; s != 0; s = s->next) {
        for (i = 0; i < s->numParents; i++) {
            if (s->parents[i] == store) {
                return 0;
            }
        }
    }
    return 1;
}

/* Delete one claimed record. The plug-ins' Cleanup is the one call still made into them: it frees their
 * memory and ends their tasks, which would otherwise keep a pointer to a deleted Store. */
static BSBoolean BSDestroyGoneStore(BSStore *store)
{
    BSPortID  port;
    void     *refcon = 0;
    BSStore **link;

    BSStopMonitoringStore(store, 1U);          /* if the expert has not yet */
    if (store->partitioned != 0) {
        BSCALL1(store->partitioningOps.Cleanup, store);
        store->partitioned = 0;
        if (GetObjectInformation(store->ppiConnection, &port, &refcon) == 0 && refcon != 0) {
            ServerBSStoreConnClose((BSStoreConnection *)refcon);
        }
    }
    if ((store->flags & kBSStoreMapped) != 0U) {
        RemoveMappingPlugIn(store);
    }
    BSNameRegistryStoreRemove(store);
    if (BeginLockedSection(&gBSStores.lock) != 0) {
        return 0;
    }
    RemoveChildFromParents(store);
    for (link = &gBSStores.head; *link != 0; link = &(*link)->next) {
        if (*link == store) {
            *link = store->next;
            break;
        }
    }
    gBSGoneCount--;
    store->next = gBSDead;
    gBSDead = store;
    EndLockedSection(&gBSStores.lock);
    return 1;
}

/* One sweep, the sweeper's only: delete the gone records that were idle at the last sweep and still are,
 * and mark those idle for the first time. A record that another one names as parent is not idle, so
 * descendants go first, a sweep or two before their parent. */
static void BSSweepGoneStores(void)
{
    BSStore *s;

    if (BeginLockedSection(&gBSStores.lock) != 0) {
        return;
    }
    for (s = gBSStores.head; s != 0; s = s->next) {
        if (gBSActive != 0U || !BSGoneStoreIdle(s)) {
            s->flags &= ~kBSStoreIdleSeen;
        } else if ((s->flags & kBSStoreIdleSeen) == 0U) {
            s->flags |= kBSStoreIdleSeen;
        } else {
            s->flags |= kBSStoreDying;
        }
    }
    EndLockedSection(&gBSStores.lock);
    /* the claimed ones; each leaves the list as it is deleted */
    for (;;) {
        if (BeginLockedSection(&gBSStores.lock) != 0) {
            return;
        }
        s = gBSStores.head;
        while (s != 0 && (s->flags & kBSStoreDying) == 0U) {
            s = s->next;
        }
        EndLockedSection(&gBSStores.lock);
        if (s == 0 || !BSDestroyGoneStore(s)) {
            return;
        }
    }
}

/* The one task that deletes gone records, so that a slow plug-in Cleanup (a resting disk: up to about
 * 30 s) holds up neither the expert nor a client. It ends when none is left; the flag is cleared in the
 * same locked section that sees the count 0, so a removal marked after it starts a new task. */
static BSOSStatus BSSweeperTask(void *param)
{
    (void)param;
    for (;;) {
        BSSweepGoneStores();
        if (BeginLockedSection(&gBSStores.lock) == 0) {
            if (gBSGoneCount == 0U) {
                gBSSweeper = 0;
                EndLockedSection(&gBSStores.lock);
                return 0;
            }
            EndLockedSection(&gBSStores.lock);
        }
        DelayFor(1000);
    }
}

/* If CreateTask fails, the gone records stay until the next "removed". */
static void BSStartSweeper(void)
{
    BSTaskID  task;
    BSBoolean start = 0;

    if (BeginLockedSection(&gBSStores.lock) != 0) {
        return;
    }
    if (gBSGoneCount != 0U && gBSSweeper == 0U) {
        gBSSweeper = 1;
        start = 1;
    }
    EndLockedSection(&gBSStores.lock);
    if (start && CreateTask(BS_FOURCC('B', 'S', 'G', 'N'), CurrentKernelProcessID(),
                            BSD11E4EntryPoints[kTV_SweepTask], 0, 0, 0x2000U, 0, 0U, &task) != 0) {
        BSAdd(&gBSSweeper, 0xFFFFFFFFU);
    }
}

/* ================================================================================================
 * BSServerStoreConnRW.c (code+0x5C20..0x6568)
 * ============================================================================================== */
static BSOSStatus ServerBSStoreConnRW(BSStore *store, void *blocks, void *memory, uint32_t isWrite)
{
    BSNotifyQueue     q;
    BSIORequestBlock *req;
    BSErrorList      *errors = 0;
    void             *prepared = 0;
    uint32_t          mapped = 0;
    BSOSStatus        result = 0;

    if (BSStoreGone(store)) {
        return kBSErrIOFailed;
    }
    BSInitNotifyQueue(&q);
    req = BSAllocateRequestBlock();
    if (req == 0) {
        BSAssert("theRequest != 0", 0, kBSConnRWFile, 0x66);
        BSAssert("theRequest != 0", "failed_allocate", kBSConnRWFile, 0x66);
        /* DEVIATION (site 7, owner decision 2026-12-19, B4 batch 3): D11E4 falls through to
         * BSDeallocateRequestBlock(0). We return here without calling it. */
        BSCleanupNotifyQueue(&q);
        return kBSErrNoMemory;
    } else {
        req->queue = &q;
        result = MemListPrepareDescriptorForIO(memory, 0U, 0x200U, (isWrite & 1U) ? 0x20U : 0x10U, &prepared,
                                               &mapped);
        if (result != 0) {
            BSAssert(kBSNoErr, 0, kBSConnRWFile, 0x73);
            BSAssert(kBSNoErr, "failed_MemListPrepareDescriptorForIO", kBSConnRWFile, 0x73);
            /* DEVIATION (site 6, owner decision 2026-12-19, B4 batch 3): D11E4 jumps past
             * BSDeallocateRequestBlock here and leaks the request block. We free it. */
            BSDeallocateRequestBlock(req);
            BSCleanupNotifyQueue(&q);
            return result;
        }
        result = (BSOSStatus)BSStoreRW(store, blocks, prepared, req, 0, isWrite, &errors);
        if (result == kBSIOStatusDone || result == kBSIOStatusPending) {
            result = BSProcessQueue(&q);
        } else {
            BSAssert("(retVal == 1) || (retVal == 2)", 0, kBSConnRWFile, 0x7A);
        }
        MemListDeleteDescriptor(prepared);
    }
    BSDeallocateRequestBlock(req);
    BSCleanupNotifyQueue(&q);
    return BSStoreGone(store) ? kBSErrIOFailed : result;
}

static BSOSStatus ServerBSStoreConnFlush(BSStore *store)
{
    BSNotifyQueue     q;
    BSIORequestBlock *req;
    BSErrorList      *errors = 0;
    BSOSStatus        result = 0;

    if (BSStoreGone(store)) {
        return kBSErrIOFailed;
    }
    BSInitNotifyQueue(&q);
    req = BSAllocateRequestBlock();
    if (req == 0) {
        BSAssert("theRequest != 0", 0, kBSConnRWFile, 0xA6);
        BSAssert("theRequest != 0", "failed_allocate", kBSConnRWFile, 0xA6);
    } else {
        req->queue = &q;
        result = (BSOSStatus)BSStoreFlush(store, req, 0, &errors);
        if (result != kBSIOStatusDone && result != kBSIOStatusPending) {
            BSAssert("(retVal == 1) || (retVal == 2)", 0, kBSConnRWFile, 0xAF);
            BSCleanupNotifyQueue(&q);
            return result;      /* as D11E4: request block kept on this path */
        }
        result = BSProcessQueue(&q);
    }
    BSDeallocateRequestBlock(req);
    BSCleanupNotifyQueue(&q);
    return BSStoreGone(store) ? kBSErrIOFailed : result;
}

static void DisposeErrorList(BSErrorList *list)
{
    while (list != 0) {
        BSErrorList *next = list->next;
        PoolDeallocate(list);
        list = next;
    }
}

/* A child request finished: if its parent has no other children outstanding, unlink the parent
 * and make it the current request, carrying the error list up. */
static void BSCascadeNotification(BSIORequestBlock **reqPtr, BSErrorList **errors)
{
    BSIORequestBlock *master = (*reqPtr)->parentRequest;

    if (master == 0) {
        BSAssert("masterBlock != 0", 0, kBSConnRWFile, 0xD1);
    } else if (master->outstanding == 0) {
        BSNotifyQueue *q = master->queue;
        if (master->prev == 0) {
            if (q->doneHead == master) {
                q->doneHead = master->next;
            } else {
                q->head = master->next;
            }
        } else {
            master->prev->next = master->next;
        }
        if (master->next == 0) {
            if (q->doneTail == master) {
                q->doneTail = master->prev;
            }
        } else {
            master->next->prev = master->prev;
        }
        if (*errors == 0) {
            *errors = master->errors;
        } else {
            DisposeErrorList(master->errors);
        }
        if (master->parentRequest == 0) {
            BSAssert("masterBlock->parentRequest != 0", 0, kBSConnRWFile, 0xF0);
        } else {
            master->parentRequest->outstanding--;
        }
    } else {
        BSAssert("masterBlock->outstanding == 0", 0, kBSConnRWFile, 0xD3);
        master = 0;
    }
    *reqPtr = master;
}

static BSErrorList *BSGoneError(void)
{
    BSErrorList *e = (BSErrorList *)PoolAllocateResident(sizeof(BSErrorList), 1);

    if (e != 0) {
        e->status = kBSIOStatusError;
        e->error = kBSErrIOFailed;
    }
    return e;
}

/* Is a pending request of this queue for a gone device? */
static BSBoolean BSRequestGone(const BSIORequestBlock *b)
{
    return (BSBoolean)((b->store != 0 && BSStoreGone(b->store)) ||
                       (b->parentStore != 0 && BSStoreGone(b->parentStore)));
}

static BSBoolean BSQueueHasGone(const BSNotifyQueue *q)
{
    const BSIORequestBlock *b;

    for (b = q->head; b != 0; b = b->next) {
        if (BSRequestGone(b)) {
            return 1;
        }
    }
    return 0;
}

/* Finish, with the error, every request for a gone device that waits for a completion (the ones with no
 * request below them). Each moves to the done list, so it is finished once. */
static void BSAbandonGone(BSNotifyQueue *q)
{
    BSIORequestBlock *b = q->head, *next;

    while (b != 0) {
        next = b->next;
        if (b->outstanding == 0U && BSRequestGone(b)) {
            BSReqFinished(b, kBSErrIOFailed, BSGoneError());
        }
        b = next;
    }
}

static BSOSStatus BSProcessQueue(BSNotifyQueue *q)
{
    BSOSStatus        err = 0;
    uint32_t          result = kBSIOStatusDone;
    BSIORequestBlock *req;
    BSOSStatus        status;
    BSErrorList      *errors;
    uint32_t          goneTicks = 0;

    while (q->count != 0) {
        /* DEVIATION (plug and play): D11E4 waits for ever, and a device that has gone may never
         * complete. We look once a second; the real completion still has kBSGoneTicks to arrive. */
        BSOSStatus w = BSWaitForNotification(q, kBSTickMs, &req, &status);
        if (w == kBSTimeoutErr) {
            if (BSQueueHasGone(q) && ++goneTicks >= kBSGoneTicks) {
                BSAbandonGone(q);
            }
            continue;
        }
        if (w != 0) {
            BSAssert(kBSNoErr, 0, kBSConnRWFile, 0x108);
            return w;
        }
        errors = req->errors;
        for (;;) {
            BSIORequestBlock *finished;
            BSErrorList      *newErrors = 0;

            err = 0;
            if (req == 0) {
                break;
            }
            if (req->parentStore == 0) {                  /* top-level request: done */
                if (errors != 0) {
                    err = errors->error;
                    result = kBSIOStatusError;
                } else if (req->status != 0) {   /* site 8: no error list could be allocated */
                    err = req->status;
                    result = kBSIOStatusError;
                }
                DisposeErrorList(errors);
                BSDeallocateRequestBlock(req);
                q->count--;
                break;
            }
            if (BSStoreGone(req->parentStore)) {   /* no call into its plug-in any more */
                newErrors = BSGoneError();
                result = kBSIOStatusError;
            } else {
                result = BSCALL5(req->parentStore->mappingOps.ioCompletion, req->parentStore,
                                 req->privateData, errors, status, &newErrors);
            }
            DisposeErrorList(errors);
            finished = req;
            if (result == kBSIOStatusPending) {
                DisposeErrorList(newErrors);
                req = 0;
            } else {
                errors = newErrors;
                BSCascadeNotification(&req, &errors);
                status = (errors == 0) ? 0 : errors->error;
            }
            BSDeallocateRequestBlock(finished);
            q->count--;
        }
    }
    if (result != kBSIOStatusDone && err == 0) {
        err = kBSErrIOFailed;
    }
    return err;
}

/* ================================================================================================
 * BSServerStoreLib.c — Store records, Name Registry, connections (code+0x6588..0x7C68)
 * ============================================================================================== */
static BSStore *CreateStore(const char *storeID)
{
    BSStore *store = (BSStore *)PoolAllocateResident(sizeof(BSStore), 1);

    if (BeginLockedSection(&gBSStores.lock) != 0) {
        return 0;
    }
    BlockMove(storeID, store->storeID, 12);
    if (gBSStores.head == 0) {
        gBSStores.head = store;
    } else {
        BSStore *cur = gBSStores.head;
        while (cur->next != 0) {
            cur = cur->next;
        }
        cur->next = store;
    }
    store->next = 0;
    if (EndLockedSection(&gBSStores.lock) != 0) {
        BSAssert(kBSNoErr, 0, kBSStoreLibFile, 0x90);
    }
    gBSStoreCount++;
    store->ppiConnection = 0;
    store->partitioned = 0;
    return store;
}

static uint32_t BSIDCompare(const char *a, const char *b)
{
    uint32_t i;
    for (i = 0; i < 12U; i++) {
        if (a[i] != b[i]) {
            return 1;
        }
    }
    return 0;
}

static BSStore *FindStoreByID(const char *storeID)
{
    BSStore *s;

    if (BeginLockedSection(&gBSStores.lock) != 0) {
        BSAssert(kBSNoErr, 0, kBSStoreLibFile, 0xC2);
        BSAssert(kBSNoErr, "failed_BeginLockedSection", kBSStoreLibFile, 0xC2);
        return 0;
    }
    for (s = gBSStores.head; s != 0; s = s->next) {
        if (BSIDCompare(s->storeID, storeID) == 0 && !BSStoreGone(s)) {
            if (EndLockedSection(&gBSStores.lock) != 0) {
                BSAssert(kBSNoErr, 0, kBSStoreLibFile, 0xCD);
            }
            return s;
        }
    }
    EndLockedSection(&gBSStores.lock);
    return 0;
}

static BSStore *FindStoreByRef(const BSRegEntryID *ref)
{
    BSStore *s;

    if (BeginLockedSection(&gBSStores.lock) != 0) {
        BSAssert(kBSNoErr, 0, kBSStoreLibFile, 0xF4);
        BSAssert(kBSNoErr, "failed_BeginLockedSection", kBSStoreLibFile, 0xF4);
        return 0;
    }
    for (s = gBSStores.head; s != 0; s = s->next) {
        if (!BSStoreGone(s) && RegEntryRefIsEqual(&s->regEntry, ref) == 1) {
            if (EndLockedSection(&gBSStores.lock) != 0) {
                BSAssert(kBSNoErr, 0, kBSStoreLibFile, 0xFF);
            }
            return s;
        }
    }
    EndLockedSection(&gBSStores.lock);
    return 0;
}

static BSOSStatus RemoveStore(BSStore *store)
{
    /* DEVIATION (plug and play): D11E4 looks the record up by its ID again; a gone Store and its
     * successor may carry the same ID, so the record itself is used. */
    BSStore   *s = store;
    BSOSStatus err;
    uint32_t   i;

    if (s->numConnections != 0 || s->numChildren != 0) {
        return kBSErrStoreBusy;
    }
    err = BeginLockedSection(&gBSStores.lock);
    if (err != 0) {
        BSAssert(kBSNoErr, 0, kBSStoreLibFile, 0x13F);
        BSAssert(kBSNoErr, "failed_BeginLockedSection", kBSStoreLibFile, 0x13F);
        return err;
    }
    if (gBSStores.head == s) {
        gBSStores.head = s->next;
    } else {
        BSStore *cur = gBSStores.head;
        while (cur != 0 && cur->next != s && cur->next != 0) {
            cur = cur->next;
        }
        if (cur == 0 || cur->next != s) {
            EndLockedSection(&gBSStores.lock);
            return kBSErrStoreNotFound;
        }
        cur->next = s->next;
    }
    EndLockedSection(&gBSStores.lock);
    for (i = 0; i < s->numComponents; i++) {
        PoolDeallocate(s->components[i]);
    }
    PoolDeallocate(s);
    return 0;
}

static void BSCreateStoreID(char *outID)
{
    BlockMoveData(kBSStoreIDPrefix, outID, 6);
    BlockMoveData(&gBSStoreIDCounter, outID + 6, 4);
    gBSStoreIDCounter++;
}

/* "STORE" + 24 hex digits of the 12-byte ID */
static void StoreIDToNRPathName(const char *storeID, char *out)
{
    uint32_t i, o = 5;

    BlockMoveData("STORE", out, 5);
    for (i = 0; i < 12U; i++) {
        out[o] = kBSHexDigits[((uint32_t)(int32_t)storeID[i] >> 4) & 0xFU];
        out[o + 1U] = kBSHexDigits[(uint32_t)(int32_t)storeID[i] & 0xFU];
        o += 2U;
    }
    out[o] = '\0';
}

static BSOSStatus BSNameRegistryStoreInsert(BSStore *store)
{
    char         path[0x400];
    char         leaf[32];
    BSRegEntryID entry;
    uint8_t      instance[12];
    BSOSStatus   err;

    if (store->numParents == 0) {
        err = BeginLockedSection(&gBSStores.lock);
        if (err != 0) {
            BSAssert(kBSNoErr, 0, kBSStoreLibFile, 0x1BD);
            BSAssert(kBSNoErr, "failed_BeginLockedSection", kBSStoreLibFile, 0x1BD);
            return err;
        }
        store->nrNext = gBSStores.nrHead;
        gBSStores.nrHead = store;
        EndLockedSection(&gBSStores.lock);
    }
    CStrCopy(path, ":Servers:BlockStorage:Stores");
    CStrCat(path, ":");
    StoreIDToNRPathName(store->storeID, leaf);
    CStrCat(path, leaf);
    err = RegCreateEntry(0U, 0, path, 0U, &entry);
    if (err != 0) {
        BSAssert(kBSNoErr, 0, kBSStoreLibFile, 0x1CF);
        BSAssert(kBSNoErr, "failed_RegCreateEntry", kBSStoreLibFile, 0x1CF);
        return err;
    }
    if (store->isFilesystem == 0) {
        err = RegCreateProperty(0U, &entry, "name", store->name, CStrLen(store->name) + 1U, 0U, instance);
    } else {
        err = RegCreateProperty(0U, &entry, "name", "Apple_HFS", 10U, 0U, instance);
    }
    if (err != 0) {
        BSAssert(kBSNoErr, 0, kBSStoreLibFile, 0x1E1);
        BSAssert(kBSNoErr, "failed_RegCreateProperty_name", kBSStoreLibFile, 0x1E1);
        return err;
    }
    err = RegCreateProperty(0U, &entry, "Id", store->storeID, 12U, 0U, instance);
    if (err != 0) {
        BSAssert(kBSNoErr, 0, kBSStoreLibFile, 0x1E7);
        BSAssert(kBSNoErr, "failed_RegCreateProperty_Id", kBSStoreLibFile, 0x1E7);
        return err;
    }
    err = RegCreateProperty(0U, &entry, "BSStoreSize", store->storeSize, 8U, 0U, instance);
    if (err != 0) {
        BSAssert(kBSNoErr, 0, kBSStoreLibFile, 0x1ED);
        BSAssert(kBSNoErr, "failed_RegCreateProperty_BSStoreSize", kBSStoreLibFile, 0x1ED);
        return err;
    }
    err = RegCreateProperty(0U, &entry, "BSStoreType", store->storeType, 8U, 0U, instance);
    if (err != 0) {
        BSAssert(kBSNoErr, 0, kBSStoreLibFile, 499);
        BSAssert(kBSNoErr, "failed_RegCreateProperty_BSStoreType", kBSStoreLibFile, 499);
        return err;
    }
    if (store->isPartitionable == 1) {
        err = RegCreateProperty(0U, &entry, "compatible", "RawDisk", 8U, 0U, instance);
        if (err != 0) {
            BSAssert(kBSNoErr, 0, kBSStoreLibFile, 0x1FA);
            BSAssert(kBSNoErr, "failed_RegCreateProperty_compatible", kBSStoreLibFile, 0x1FA);
            return err;
        }
    }
    BlockMove(&entry, &store->regEntry, sizeof(BSRegEntryID));
    BSSetStoreFlags(store, kBSStoreInNR);
    return err;
}

static BSStoreConnection *AllocateStoreConnection(void)
{
    BSStoreConnection *conn = (BSStoreConnection *)PoolAllocateResident(sizeof(BSStoreConnection), 1);

    if (conn == 0) {
        BSAssert("newConnection != 0", 0, kBSStoreLibFile, 0x223);
        BSAssert("newConnection != 0", "failed_allocate", kBSStoreLibFile, 0x223);
        return 0;
    }
    if (BeginLockedSection(&gBSConnections.lock) != 0) {
        BSAssert(kBSNoErr, 0, kBSStoreLibFile, 0x22B);
        BSAssert(kBSNoErr, "failed_BeginLockedSection", kBSStoreLibFile, 0x22B);
        PoolDeallocate(conn);
        return 0;
    }
    if (gBSConnections.head == 0) {
        gBSConnections.head = conn;
    } else {
        BSStoreConnection *cur = gBSConnections.head;
        while (cur->next != 0) {
            cur = cur->next;
        }
        cur->next = conn;
    }
    conn->next = 0;
    if (EndLockedSection(&gBSConnections.lock) != 0) {
        BSAssert(kBSNoErr, 0, kBSStoreLibFile, 0x23E);
        BSAssert(kBSNoErr, "failed_EndLockedSection", kBSStoreLibFile, 0x23E);
        PoolDeallocate(conn);
        return 0;
    }
    gBSConnectionCount++;
    return conn;
}

static BSOSStatus RemoveStoreConnection(BSStoreConnection *conn)
{
    BSOSStatus err = BeginLockedSection(&gBSConnections.lock);

    if (err != 0) {
        BSAssert(kBSNoErr, 0, kBSStoreLibFile, 0x263);
        BSAssert(kBSNoErr, "failed_BeginLockedSection", kBSStoreLibFile, 0x263);
        return err;
    }
    if (gBSConnections.head == conn) {
        gBSConnections.head = conn->next;
    } else {
        BSStoreConnection *cur = gBSConnections.head;
        BSBoolean          found = 0;
        while (cur->next != 0) {
            if (cur->next == conn) {
                cur->next = conn->next;
                found = 1;
                break;
            }
            cur = cur->next;
        }
        if (!found) {
            BSAssert("found", 0, kBSStoreLibFile, 0x277);
            BSDebugMsg("removeConnection not found on master connection list");
            BSAssert("found", "connectionNotFound", kBSStoreLibFile, 0x277);
            return kBSErrConnNotFound;      /* as D11E4: lock still held */
        }
    }
    if (EndLockedSection(&gBSConnections.lock) != 0) {
        BSAssert(kBSNoErr, 0, kBSStoreLibFile, 0x27E);
    }
    PoolDeallocate(conn);
    gBSConnectionCount--;
    return 0;
}

typedef struct BSOpenMessage { uint32_t selector; BSRegEntryID store; uint32_t options; } BSOpenMessage;

static BSOSStatus ServerBSStoreOpen(BSMessageControlBlock *mcb, void *reply, uint32_t *replySize)
{
    BSOpenMessage     *m = (BSOpenMessage *)mcb->messageContents;
    BSStore           *store = 0, *s;
    BSStoreConnection *conn;
    BSOSStatus         err = 0;

    /* DEVIATION (plug and play): found, checked and counted in one locked section, so that the record
     * cannot be deleted between the lookup and the new connection. D11E4 counts after CreateObject. */
    if (BeginLockedSection(&gBSStores.lock) != 0) {
        return kBSErrStoreNotFound;
    }
    for (s = gBSStores.head; s != 0; s = s->next) {
        if (RegEntryRefIsEqual(&s->regEntry, &m->store) == 1) {
            store = s;
            if (!BSStoreGone(s)) {
                break;
            }
        }
    }
    if (store == 0) {
        err = kBSErrStoreNotFound;
    } else if (BSStoreGone(store)) {
        err = kBSErrIOFailed;
    } else if (store->openMode != 0 && (((m->options & 0x20U) && (store->openMode & 8U)) ||
                                        ((m->options & 0x02U) && (store->openMode & 4U)))) {
        err = kBSErrStoreBusy;
    } else {
        store->numConnections++;
    }
    EndLockedSection(&gBSStores.lock);
    if (err != 0) {
        return err;
    }
    conn = AllocateStoreConnection();
    if (conn == 0) {
        BSAdd(&store->numConnections, 0xFFFFFFFFU);
        return kBSErrNoMemory;
    }
    conn->store = store;
    store->openMode = (uint8_t)(m->options & 0x0CU);
    conn->ownerProcess = mcb->sendingKernelProcess;
    err = CreateObject(gBSStorePort, conn, 0U, &conn->object);
    if (err == 0) {
        *(BSObjectID *)reply = conn->object;
        *replySize = 4;
        err = 0;
    } else {
        BSAdd(&store->numConnections, 0xFFFFFFFFU);
    }
    return err;
}

/* ================================================================================================
 * BSServerStoreRW.c — plug-in I/O entry points (code+0x7C8C..0x808C)
 * ============================================================================================== */
static BSIOStatus BSCompleteSync(BSIORequestBlock *req, BSIOStatus result, BSErrorList **errors)
{
    if (result == kBSIOStatusDone) {
        BSReqFinished(req, 0, 0);
    } else if (*errors == 0) {
        BSErrorList *e = (BSErrorList *)PoolAllocateResident(sizeof(BSErrorList), 1);
        /* DEVIATION (site 8, owner decision 2026-12-19, B4 batch 3): D11E4 (BSStoreRW, inline) uses the
         * PoolAllocateResident(0x20) result with no NIL test. We finish the request with kBSErrNoMemory
         * (the code used elsewhere in this file for no memory) and no error list; BSProcessQueue reports
         * that status for a top-level request. */
        if (e == 0) {
            BSReqFinished(req, kBSErrNoMemory, 0);
            return kBSIOStatusPending;
        }
        e->status = kBSIOStatusError;
        e->error = kBSErrIOFailed;
        BSReqFinished(req, kBSErrIOFailed, e);
    } else {
        BSReqFinished(req, (*errors)->error, *errors);
    }
    return kBSIOStatusPending;
}

BSIOStatus BSStoreRW(BSStore *rwStore, void *blocks, void *memory, BSIORequestBlock *parentRequest,
                     void *privateData, uint32_t options, BSErrorList **errors)
{
    BSIORequestBlock *req;
    BSIOStatus        result;

    rwStore->ioRequestCount++;
    req = BSTrackPlugInRequest(rwStore, parentRequest, privateData);
    if (req == 0) {
        BSAssert("newRequest != 0", 0, kBSStoreRWFile, 0x65);
        BSAssert("newRequest != 0", "failed_BSTrackPlugInRequest", kBSStoreRWFile, 0x65);
        return kBSErrNoMemory;
    }
    *errors = 0;
    if (BSStoreGone(rwStore)) {                  /* finished at once, the plug-in is not called */
        return BSCompleteSync(req, kBSIOStatusError, errors);
    }
    result = BSCALL6(rwStore->mappingOps.IO, rwStore, blocks, memory, req, options, errors);
    if (result != kBSIOStatusPending) {
        result = BSCompleteSync(req, result, errors);
    }
    return result;
}

BSIOStatus BSStoreFlush(BSStore *flushStore, BSIORequestBlock *parentRequest, void *privateData,
                        BSErrorList **errors)
{
    BSIORequestBlock *req;
    BSIOStatus        result;

    flushStore->ioRequestCount++;
    req = BSTrackPlugInRequest(flushStore, parentRequest, privateData);
    if (req == 0) {
        BSAssert("newRequest != 0", 0, kBSStoreRWFile, 0x97);
        BSAssert("newRequest != 0", "failed_BSTrackPlugInRequest", kBSStoreRWFile, 0x97);
        return kBSErrNoMemory;
    }
    *errors = 0;
    if (BSStoreGone(flushStore)) {
        return BSCompleteSync(req, kBSIOStatusError, errors);
    }
    result = BSCALL3(flushStore->mappingOps.Flush, flushStore, req, errors);
    if (result != kBSIOStatusPending) {
        result = BSCompleteSync(req, result, errors);
    }
    return result;
}

/* ================================================================================================
 * BSStoreAccess.c — accessors for plug-ins (code+0x80AC..0x88FC)
 * ============================================================================================== */
BSOSStatus BSCPIStartBackgroundTask(void *container, const void *backgroundTask, void *arg, BSTaskID *taskID)
{
    (void)container; (void)backgroundTask; (void)arg; (void)taskID;
    return kBSErrUnimplemented;
}

BSOSStatus BSStoreGetPPIInfo(BSStore *accessStore, BSStorePPIInfo *info)
{
    (void)accessStore; (void)info;
    return kBSErrUnimplemented;
}

BSOSStatus BSCPINotifyFamilyContainerChangedState(void *changedContainer, BSAccessibilityState newState)
{
    (void)changedContainer; (void)newState;
    return kBSErrUnimplemented;
}

BSOSStatus BSCPIRequestContainerStateChange(BSStore *changeContainer, BSAccessibilityState requestedState,
                                            BSBoolean *permission)
{
    (void)changeContainer; (void)requestedState; (void)permission;
    return kBSErrUnimplemented;
}

#define BS_ACCESS_CHECK(s, line)                                         \
    do {                                                                 \
        if ((s) == 0) {                                                  \
            BSAssert("accessStore != 0", 0, kBSStoreAccessFile, (line)); \
        }                                                                \
    } while (0)

void *BSGetMappingPIPrivateData(BSStore *accessStore)
{
    BS_ACCESS_CHECK(accessStore, 0x3F);
    return accessStore->mappingPrivate;
}

void BSSetMappingPIPrivateData(BSStore *accessStore, void *privateData)
{
    BS_ACCESS_CHECK(accessStore, 0x52);
    accessStore->mappingPrivate = privateData;
}

void *BSGetPartitioningPIPrivateData(BSStore *accessStore)
{
    BS_ACCESS_CHECK(accessStore, 100);
    return accessStore->partitioningPrivate;
}

void BSSetPartitioningPIPrivateData(BSStore *accessStore, void *privateData)
{
    BS_ACCESS_CHECK(accessStore, 0x77);
    accessStore->partitioningPrivate = privateData;
}

uint32_t BSStoreGetNumComponents(BSStore *accessStore)
{
    BS_ACCESS_CHECK(accessStore, 0x89);
    return accessStore->numComponents;
}

BSOSStatus BSStoreGetComponent(BSStore *accessStore, uint32_t componentNum, BSStoreMPIComponent *component)
{
    BS_ACCESS_CHECK(accessStore, 0x9F);
    if (componentNum < 16U) {
        BlockMoveData(accessStore->components[componentNum], component, sizeof(BSStoreMPIComponent));
        return 0;
    }
    return kBSErrBadComponent;
}

void BSStoreSetNumPartitions(BSStore *accessStore, uint32_t numPartitions)
{
    BS_ACCESS_CHECK(accessStore, 0xB9);
    accessStore->numPartitions = numPartitions;
}

uint32_t BSStoreGetPPIConnection(BSStore *accessStore)
{
    BS_ACCESS_CHECK(accessStore, 0xCD);
    return accessStore->ppiConnection;
}

BSAccessibilityState BSStoreGetAccessibilityState(BSStore *accessStore)
{
    BS_ACCESS_CHECK(accessStore, 0xE0);
    return accessStore->curState;
}

void BSStoreSetAccessibilityState(BSStore *accessStore, BSAccessibilityState setState)
{
    (void)accessStore; (void)setState;
    BSDebugMsg("Call to BSStoreSetAccessibilityState!");       /* D11E4: a stub that only says so */
}

BSOSStatus BSStoreGetMPIInfo(BSStore *accessStore, BSStoreMPIInfo *info)
{
    BS_ACCESS_CHECK(accessStore, 0x10D);
    if (BSStoreGone(accessStore)) {
        return kBSErrIOFailed;
    }
    return (BSOSStatus)BSCALL2(accessStore->mappingOps.GetInfo, accessStore, info);
}

/* ================================================================================================
 * Store-connection server (code+0x8920..0x9218)
 * ============================================================================================== */
static void DispatchStoreConnMessage(BSMessageControlBlock *mcb);

static BSOSStatus DoStoreConnServer(void *param)
{
    (void)param;
    for (;;) {
        BSOSStatus err = ReceiveMessageSync(gBSStorePort, 0xFFFFFFFFU, &gBSStoreConnMessage.mcb,
                                            gBSStoreConnMessage.body, sizeof(gBSStoreConnMessage.body), 0,
                                            kBSForever);
        /* DEVIATION (site 5, owner decision 2026-12-19, B4 batch 3): D11E4 ignores the receive result
         * and dispatches. We skip the dispatch after a failed receive, as BSExpertTask does. */
        if (err != 0) {
            continue;
        }
        BSActiveAdd(1U);
        DispatchStoreConnMessage(&gBSStoreConnMessage.mcb);
        BSActiveAdd(0xFFFFFFFFU);
    }
    return 0;
}

typedef struct BSRWMessage { uint32_t selector; void *blocks; void *memory; } BSRWMessage;

/* Selectors 2 and 3, size checked by the caller. A privileged sender (options bit 3, kSendIsPrivileged, set
 * by the kernel) is trusted with its own descriptors, as in D11E4; anyone else's are copied first.
 * DEVIATION (server hardening): D11E4 uses the copies without looking at the copy calls' results, and its
 * server task (a message that is not of type 1) passes every sender's pointers on uncopied. */
static BSOSStatus BSServerStoreConnRWRequest(const BSMessageControlBlock *mcb, BSStore *store, uint32_t isWrite)
{
    const BSRWMessage *m = (const BSRWMessage *)mcb->messageContents;
    void              *blocks = 0, *memory = 0;
    BSOSStatus         result;

    if (m->blocks == 0 || m->memory == 0) {
        return kBSErrBadMessage;
    }
    if ((mcb->options & 8U) != 0) {
        return ServerBSStoreConnRW(store, m->blocks, m->memory, isWrite);
    }
    result = BSBlockListDescriptorCopy(m->blocks, mcb->addressSpace, &blocks);
    if (result != 0) {
        return result;
    }
    if (blocks == 0) {
        return kBSErrNoMemory;
    }
    result = MemListDescriptorCopy(m->memory, mcb->addressSpace, &memory);
    if (result == 0) {
        if (memory == 0) {
            result = kBSErrNoMemory;
        } else {
            result = ServerBSStoreConnRW(store, blocks, memory, isWrite);
            MemListDeleteDescriptor(memory);
        }
    }
    BSBlockListDescriptorDelete(blocks);
    return result;
}

/* Accept proc (runs in the sender's context): 2 = read, 3 = write, 5 = flush. */
static BSOSStatus BSStoreConnAccept(BSMessageControlBlock *mcb, void *acceptRefcon)
{
    /* DEVIATION (server hardening): D11E4 answers success to a short message and to a selector it does
     * not know, and flushes whatever the size. */
    BSOSStatus result = kBSErrBadMessage;

    (void)acceptRefcon;
    BSActiveAdd(1U);                           /* before the connection or its Store is touched */
    if (mcb->messageContentsSize == 0x0CU) {
        uint32_t           sel = *(uint32_t *)mcb->messageContents;
        BSStoreConnection *conn = (BSStoreConnection *)mcb->refcon;
        if (sel == 2U || sel == 3U) {
            result = BSServerStoreConnRWRequest(mcb, conn->store, (sel == 3U) ? 1U : 0U);
        } else if (sel == 5U) {
            result = ServerBSStoreConnFlush(conn->store);
        }
    }
    ReplyToMessage(mcb->message, result, 0, 0);
    BSActiveAdd(0xFFFFFFFFU);
    return result;
}

static BSOSStatus BSStoreConnAcceptException(void *exceptionInfo, void *refcon)
{
    (void)exceptionInfo; (void)refcon;
    return 0;
}

typedef struct BSGetPartitionMessage { uint32_t selector; void *target; uint32_t entryNum; } BSGetPartitionMessage;
typedef struct BSSetPartitionMessage { uint32_t selector; uint32_t entryNum; BSPartitionDescriptor desc; } BSSetPartitionMessage;
typedef struct BSGoToStateMessage { uint32_t selector; BSAccessibilityState state; } BSGoToStateMessage;

static void DispatchStoreConnMessage(BSMessageControlBlock *mcb)
{
    uint32_t           replySize = 0;
    BSOSStatus         result = 0;
    uint8_t            replyBuf[0x400];
    BSStoreConnection *conn = (BSStoreConnection *)mcb->refcon;

    /* DEVIATION (server hardening): a message sent by value and longer than the receive buffer arrives cut
     * off, its size unchanged; D11E4 reads on past the buffer (selector 9 is 0x150 bytes). */
    if (mcb->messageContentsSize > 3U &&
        !(mcb->messageContents == (void *)gBSStoreConnMessage.body &&
          mcb->messageContentsSize > sizeof(gBSStoreConnMessage.body))) {
        uint32_t sel = *(uint32_t *)mcb->messageContents;
        switch (sel) {
        case 1U:
            result = (mcb->messageContentsSize == 4U) ? ServerBSStoreConnClose(conn) : kBSErrBadMessage;
            break;
        case 2U:
        case 3U:
            if (mcb->messageContentsSize == 0x0CU) {
                result = BSServerStoreConnRWRequest(mcb, conn->store, (sel == 3U) ? 1U : 0U);
            } else {
                result = kBSErrBadMessage;
            }
            break;
        case 4U:
            if (mcb->messageContentsSize == 4U) {
                result = ServerBSStoreConnGetInfo(conn, replyBuf);
                if (result == 0) {
                    replySize = 0x208;
                }
            } else {
                result = kBSErrBadMessage;
            }
            break;
        case 8U:
            if (mcb->messageContentsSize == 0x0CU) {
                BSGetPartitionMessage *m = (BSGetPartitionMessage *)mcb->messageContents;
                result = ServerBSStoreConnGetPartition(conn->store, mcb->addressSpace, m->entryNum, m->target);
            } else {
                result = kBSErrBadMessage;
            }
            break;
        case 9U:
            if (mcb->messageContentsSize == 0x150U) {
                BSSetPartitionMessage *m = (BSSetPartitionMessage *)mcb->messageContents;
                result = ServerBSStoreConnSetPartitionInfo(conn->store, m->entryNum, &m->desc);
            } else {
                result = kBSErrBadMessage;
            }
            break;
        case 0x12U:
            result = (mcb->messageContentsSize == 4U) ? ServerBSStoreConnDeleteAndClose(conn) : kBSErrBadMessage;
            break;
        case 0x13U:
            if (mcb->messageContentsSize == 8U) {
                BSGoToStateMessage *m = (BSGoToStateMessage *)mcb->messageContents;
                result = ServerBSStoreConnGoToAccessibilityState(conn, m->state);
            } else {
                result = kBSErrBadMessage;
            }
            break;
        default:                                        /* DEVIATION (server hardening): D11E4: success */
            result = kBSErrBadMessage;
            break;
        }
    } else {
        result = kBSErrBadMessage;
    }
    if (replySize == 0) {
        ReplyToMessage(mcb->message, result, 0, 0);
    } else {
        ReplyToMessage(mcb->message, result, replyBuf, replySize);
    }
}

BSOSStatus BSMPINotifyFamilyStoreChangedState(BSStore *changedStore, BSAccessibilityState newState)
{
    BSStateMessage m;
    m.store = changedStore;
    m.selector = 2U;
    m.state = newState;
    return SendMessageSync(changedStore->adminObject, 0x04000002U, &m, sizeof(m), 0, 0, 0U, kBSForever);
}

BSOSStatus BSMPIRequestStoreStateChange(BSStore *changeStore, BSAccessibilityState requestedState,
                                        BSBoolean *permission)
{
    BSStateMessage m;
    BSOSStatus     err;
    m.store = changeStore;
    m.selector = 1U;
    m.state = requestedState;
    err = SendMessageSync(changeStore->adminObject, 0x04000001U, &m, sizeof(m), 0, 0, 0U, kBSForever);
    /* DEVIATION (site 12, owner decision 2026-12-19, B4 batch 3): D11E4 writes through permission with
     * no NIL test. We test it. */
    if (permission != 0) {
        *permission = 1;
    }
    return err;
}
