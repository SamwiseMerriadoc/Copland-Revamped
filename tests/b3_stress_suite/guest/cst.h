/*
 * cst.h — Copland Stress Suite (CST) in-guest runtime for Copland D11E4 (Beta B3 "Piedmont").
 *
 * All guest tests are freestanding C99 (+ a little PowerPC and 68K machine code) compiled with the
 * copland-os PPC flags and converted to PEF with elf2pef (>= v3.2). They run inside D11E4 as a
 * PowerPC application launched from "Mac OS Folder:Startup Items" (a cooperative, "Blue Box"
 * process in the shared cooperative address space).
 *
 * API provenance (every imported symbol is present in D11E4's own export tables, checked with
 * tools/binary-analysis/pef_dump.py; see documentation/testing/CST_Suite_Specification.md):
 *   [IM8]  "Inside Macintosh: Microkernel and Core System Services", Apple draft 1996-04-19 (D11E4 CD)
 *   [D9]   "Microkernel White Paper", Apple 1995-10-24 (D9 CD) — used only where [IM8] is silent
 *   [ASM]  VERIFIED against D11E4 machine code (call sites / implementation), 2026-11-30
 *   [TB]   Classic Mac OS Toolbox API (Inside Macintosh), exported by D11E4 InterfaceLib
 *   [DSL]  "Designing PCI Cards and Drivers for Power Macintosh Computers", ch. 11 Driver Services
 *          Library (Apple; local copy assets/reference/apple_developer/, SHA-256 acea8da63fd2...)
 */
#ifndef CST_H
#define CST_H

#include <stdint.h>
#include <stdarg.h>

typedef int32_t  OSStatus;
typedef int16_t  OSErr;
typedef uint32_t OSType;
typedef uint32_t ByteCount;
typedef uint32_t ItemCount;
typedef uint32_t OptionBits;
typedef void    *LogicalAddress;
typedef uint32_t KernelID;
typedef KernelID KernelProcessID, AddressSpaceID, AreaID, TaskID, PortID, ObjectID, MessageID,
                 EventGroupID, KernelQueueID, TimerID, SoftwareInterruptID, BackingObjectID;
typedef int32_t  Duration;               /* > 0 milliseconds, < 0 microseconds */
typedef struct { uint32_t hi, lo; } UnsignedWide;
typedef UnsignedWide AbsoluteTime;
typedef uint32_t PBVersion;
typedef uint8_t  Boolean;

enum { noErr = 0 };
#define kNoID 0u
enum { kDurationImmediate = 0, kDurationForever = 0x7FFFFFFF, kDurationMillisecond = 1 };
enum { kernelTimeoutErr = -2415 };

/* ------------------------------------------------------------------ memory [IM8 ch.4] */
typedef uint32_t MemoryAccessLevel;
enum { kMemoryExcluded = 0, kMemoryReadOnly = 1, kMemoryReadWrite = 2 };
typedef uint32_t AreaOptions;
enum { kZeroFill = 0x01, kResidentArea = 0x02, kSparseArea = 0x04, kPlacedArea = 0x08,
       kGlobalArea = 0x10, kPhysicallyContiguousArea = 0x20 };
typedef uint32_t MemoryReferenceKind;
enum { kWriteReference = 0, kReadReference = 1, kFetchReference = 2 };
typedef uint32_t AreaUsage;
enum { kUsageRAM = 1 };
enum { kAreaInformationVersion = 1 };
/* [IM8 4-31]. backingBase is "BackingAddress"; its D11E4 width is UNKNOWN, so the struct is
 * over-allocated by the caller (cst_area_info) and only fields before it are trusted. */
typedef struct {
    AddressSpaceID    addressSpace;
    LogicalAddress    base;
    ByteCount         length;
    MemoryAccessLevel userAccessLevel;
    MemoryAccessLevel privilegedAccessLevel;
    AreaUsage         usage;
    BackingObjectID   backingObject;
    uint32_t          backingBase[2];
    AreaOptions       options;
    KernelProcessID   owningKernelProcess;
    uint32_t          pad[8];
} AreaInformation;
typedef uint32_t InterspaceCopyOptions;
enum { kCheckSourceUserRights = 1, kCheckDestinationUserRights = 2 };

extern KernelProcessID CurrentKernelProcessID(void);
extern AddressSpaceID  CurrentAddressSpaceID(void);
/* [ASM] 10 arguments (D11E4 PageAllocator call site): args 9/10 on the stack ->
 * manifest "import_stack_words": {"CreateArea": 2}. Guard ranges flank BOTH ends [IM8 4-35]. */
extern OSStatus CreateArea(KernelProcessID owningKernelProcess, BackingObjectID backingObject,
                           const void *backingBase, ByteCount backingLength,
                           MemoryAccessLevel userAccessLevel, MemoryAccessLevel privilegedAccessLevel,
                           ByteCount guardLength, AreaOptions options,
                           LogicalAddress *areaBase, AreaID *theArea);
extern OSStatus DeleteArea(AreaID theArea);
extern OSStatus SetAreaAccess(AreaID theArea, MemoryAccessLevel userAccessLevel,
                              MemoryAccessLevel privilegedAccessLevel);
extern OSStatus CheckUserAccess(const void *address, ByteCount length, MemoryReferenceKind referenceKind);
extern OSStatus GetAreaInformation(AreaID theArea, PBVersion version, AreaInformation *areaInfo);
extern OSStatus GetAreasInAddressSpace(AddressSpaceID addressSpace, ItemCount requestedAreas,
                                       ItemCount *totalAreas, AreaID *theAreas);
extern OSStatus GetAddressSpacesInSystem(ItemCount requestedAddressSpaces, ItemCount *totalAddressSpaces,
                                         AddressSpaceID *theAddressSpaces);
extern OSStatus CreateAddressSpace(AddressSpaceID *theAddressSpace);
extern OSStatus DeleteAddressSpace(AddressSpaceID theAddressSpace);
extern OSStatus InterspaceBlockCopy(AddressSpaceID sourceAddressSpace, AddressSpaceID targetAddressSpace,
                                    LogicalAddress sourceBase, LogicalAddress targetBase,
                                    ByteCount length, InterspaceCopyOptions options);

/* ------------------------------------------------------------------ exceptions [IM8 ch.8] */
typedef uint32_t ExceptionKind;
enum { kUnknownException = 0, kIllegalInstructionException = 1, kTrapException = 2,
       kAccessException = 3, kUnmappedMemoryException = 4, kExcludedMemoryException = 5,
       kReadOnlyMemoryException = 6, kUnresolvablePageFaultException = 7,
       kPrivilegeViolationException = 8, kTraceException = 9, kInstructionBreakpointException = 10,
       kDataBreakpointException = 11, kIntegerException = 12, kFloatingPointException = 13,
       kStackOverflowException = 14 };
#define CST_ANY_MEMORY_FAULT 0xFFFFFFFEu   /* probe expectation: any of kinds 3..7 */
#define CST_INFO             0xFFFFFFFDu   /* informational probe: any outcome is recorded, none judged */
typedef struct {
    UnsignedWide CTR, LR, PC;
    uint32_t CR, XER, MSR, ExceptKind, DSISR;
    UnsignedWide DAR, Reserved;
} MachineInformationPowerPC;
typedef struct { UnsignedWide R[32]; } RegisterInformationPowerPC;
typedef struct {
    AreaID theArea;
    LogicalAddress theAddress;
    OSStatus theError;
    MemoryReferenceKind theReference;
} MemoryExceptionInformation;
typedef struct {
    ExceptionKind theKind;
    MachineInformationPowerPC *machineState;
    RegisterInformationPowerPC *registerImage;
    void *FPUImage;
    MemoryExceptionInformation *memoryInfo;   /* ExceptionInfo union: memory-related kinds */
} ExceptionInformationPowerPC;
typedef OSStatus (*ExceptionHandler)(ExceptionInformationPowerPC *theException, void *refcon);
extern ExceptionHandler InstallExceptionHandler(ExceptionHandler theHandler, void *refcon);

/* ------------------------------------------------------------------ tasks [IM8 ch.2] */
typedef OSType TaskName;
typedef OSStatus (*TaskProc)(void *parameter);
typedef uint32_t TaskOptions;
enum { kTaskIsOrphan = 0x00400000, kTaskIsResident = 0x00004000 };
/* [D9 p.82] layout; D11E4 delivery order eventGroup/eventMask, swi(+8), kernelQueue(+12),
 * p1(+16), p2(+20) STRONGLY SUPPORTED by KernelCore DeliverAsyncReceiveNotification. */
typedef uint32_t EventMask;
typedef struct {
    EventGroupID        eventGroup;
    EventMask           eventMask;
    SoftwareInterruptID swi;
    KernelQueueID       kernelQueue;
    void               *p1;
    void               *p2;
} KernelNotification;
/* [ASM] 9 arguments (KernelFramework call site): &theTask at caller SP+56 ->
 * "import_stack_words": {"CreateTask": 1}; stackBase 0 + stackSize 0 = microkernel default. */
extern OSStatus CreateTask(TaskName name, KernelProcessID owningKernelProcess, TaskProc entryPoint,
                           void *parameter, LogicalAddress stackBase, ByteCount stackSize,
                           const KernelNotification *notification, TaskOptions options, TaskID *theTask);
extern TaskID   CurrentTaskID(void);
extern uint32_t RemainingStackSpace(void);

/* ------------------------------------------------------------------ synchronization */
enum { kEventFlagAll = 0, kEventFlagAny = 1, kEventFlagAllClear = 2, kEventFlagAnyClear = 3,
       kEventFlagSharedClear = 4 };
extern OSStatus CreateEventGroup(EventGroupID *theGroup);                       /* [D9] */
extern OSStatus DeleteEventGroup(EventGroupID theGroup);                        /* [D9] */
extern OSStatus SetEvents(EventGroupID theGroup, EventMask mask);               /* [D9][ASM] */
extern OSStatus ClearEvents(EventGroupID theGroup, EventMask mask);             /* [D9] */
extern OSStatus ReadEvents(EventGroupID theGroup, EventMask *currentValue);     /* [D9] */
/* [D9][ASM] KernelFramework passes (group, 0x7FFFFFFF, 1, kEventFlagAllClear, NULL). */
extern OSStatus WaitForEvents(EventGroupID theGroup, Duration timeout, EventMask mask,
                              uint32_t operation, EventMask *value);
extern OSStatus CreateKernelQueue(OptionBits options, KernelQueueID *theQueue);
extern OSStatus DeleteKernelQueue(KernelQueueID theQueue);
extern OSStatus NotifyKernelQueue(KernelQueueID theQueue, void *p1, void *p2, void *p3);
extern OSStatus WaitOnKernelQueue(KernelQueueID theQueue, void **p1, void **p2, void **p3, Duration timeOut);
/* DriverSynchronization [DSL][ASM]: CompareAndSwap(old, new, addr) — D11E4 checks alignment of r5 (addr). */
extern Boolean  CompareAndSwap(uint32_t oldValue, uint32_t newValue, uint32_t *oldValuePtr);
extern int32_t  IncrementAtomic(int32_t *value);
extern int32_t  AddAtomic(int32_t amount, int32_t *value);

/* ------------------------------------------------------------------ timing / interrupts */
extern OSStatus DelayFor(Duration delayDuration);
extern OSStatus SetTimer(const AbsoluteTime *expirationTime, const KernelNotification *notification,
                         OptionBits options, TimerID *theTimer);
extern OSStatus CancelTimer(TimerID theTimer, AbsoluteTime *timeRemaining);
/* Timing library. Struct returns use the hidden-pointer convention on both sides
 * (build with -maix-struct-return). Struct-by-value PARAMETERS are never used (SysV passes them
 * by reference, the Apple ABI by value), so conversions go through DurationToAbsolute only. */
extern AbsoluteTime UpTime(void);                                 /* [DSL] */
extern AbsoluteTime DurationToAbsolute(Duration duration);        /* [DSL] */
typedef void (*SoftwareInterruptHandler)(void *p1, void *p2);     /* [IM8][DSL] */
extern OSStatus CreateSoftwareInterrupt(SoftwareInterruptHandler handler, TaskID task, void *p1,
                                        Boolean persistent, SoftwareInterruptID *theSoftwareInterrupt);
extern OSStatus SendSoftwareInterrupt(SoftwareInterruptID theSoftwareInterrupt, void *p2);
extern OSStatus DeleteSoftwareInterrupt(SoftwareInterruptID theSoftwareInterrupt);

/* ------------------------------------------------------------------ messaging [IM8 ch.9] */
typedef uint32_t MessageType;
enum { kSendByChoice = 0, kSendByReference = 1, kSendByValue = 2 };
#define kAllMessages 0xFFFFFFFFu
typedef struct {
    MessageID       message;
    AddressSpaceID  addressSpace;
    KernelProcessID sendingKernelProcess;
    TaskID          sendingTask;
    void           *refcon;
    OptionBits      options;
    MessageType     theType;
    LogicalAddress  messageContents;
    ByteCount       messageContentsSize;
    LogicalAddress  replyBuffer;
    ByteCount       replyBufferSize;
    OSStatus        currentStatus;
    uint32_t        reserved[4];
} MessageControlBlock;
extern OSStatus CreatePort(OptionBits options, PortID *thePort);
extern OSStatus DeletePort(PortID thePort);
extern OSStatus CreateObject(PortID port, void *refcon, OptionBits options, ObjectID *theObject);
extern OSStatus DeleteObject(ObjectID theObject);
extern OSStatus SendMessageSync(ObjectID object, MessageType theType, const void *messageContents,
                                ByteCount messageContentsSize, LogicalAddress replyBuffer,
                                ByteCount *replyBufferSize, OptionBits options, Duration timeout);
extern OSStatus ReceiveMessageSync(PortID port, MessageType theTypes, MessageControlBlock *theControlBlock,
                                   LogicalAddress buffer, ByteCount bufferSize, OptionBits options,
                                   Duration timeout);
extern OSStatus ReplyToMessage(MessageID theMessage, OSStatus status, const void *replyBuffer,
                               ByteCount replyBufferSize);

/* ------------------------------------------------------------------ pools [ASM] */
extern LogicalAddress PoolAllocateDefault(ByteCount byteSize, Boolean clear);
extern OSStatus       PoolDeallocate(LogicalAddress address);

/* ------------------------------------------------------------------ Toolbox [TB] (InterfaceLib) */
typedef char  *Ptr;
typedef Ptr   *Handle;
typedef int32_t Size;
extern Ptr    NewPtr(Size byteCount);
extern void   DisposePtr(Ptr p);
extern OSErr  MemError(void);
extern int32_t FreeMem(void);
extern Size   MaxBlock(void);
extern Handle NewHandle(Size byteCount);
extern void   DisposeHandle(Handle h);
extern void   SetHandleSize(Handle h, Size newSize);
extern Size   GetHandleSize(Handle h);
extern void   HLock(Handle h);
extern void   HUnlock(Handle h);
extern Size   CompactMem(Size cbNeeded);
extern Handle TempNewHandle(Size logicalSize, OSErr *resultCode);
extern void   BlockMove(const void *src, void *dst, Size byteCount);
extern uint32_t TickCount(void);

/* File Manager. FSSpec uses 68K alignment (#pragma options align=mac68k in Apple headers). */
typedef struct __attribute__((packed, aligned(2))) {
    int16_t vRefNum;
    int32_t parID;
    uint8_t name[64];
} FSSpec;
_Static_assert(sizeof(FSSpec) == 70, "FSSpec must be 70 bytes (mac68k alignment)");
enum { fsCurPerm = 0, fsRdPerm = 1, fsWrPerm = 2, fsRdWrPerm = 3, fsFromStart = 1 };
enum { fnfErr = -43, dupFNErr = -48, eofErr = -39, memFullErr = -108 };
extern OSErr FSMakeFSSpec(int16_t vRefNum, int32_t dirID, const uint8_t *fileName, FSSpec *spec);
extern OSErr FSpCreate(const FSSpec *spec, OSType creator, OSType fileType, int16_t scriptTag);
extern OSErr FSpOpenDF(const FSSpec *spec, int8_t permission, int16_t *refNum);
extern OSErr FSpDelete(const FSSpec *spec);
extern OSErr FSWrite(int16_t refNum, int32_t *count, const void *buffPtr);
extern OSErr FSRead(int16_t refNum, int32_t *count, void *buffPtr);
extern OSErr SetFPos(int16_t refNum, int16_t posMode, int32_t posOff);
extern OSErr GetEOF(int16_t refNum, int32_t *logEOF);
extern OSErr SetEOF(int16_t refNum, int32_t logEOF);
extern OSErr FSClose(int16_t refNum);
extern OSErr FlushVol(const uint8_t *volName, int16_t vRefNum);

/* Process Manager (InterfaceLib), for CST-15's helper application.
 * Records use 68K alignment like FSSpec. */
typedef struct { uint32_t highLongOfPSN, lowLongOfPSN; } ProcessSerialNumber;
typedef struct __attribute__((packed, aligned(2))) {
    uint32_t processInfoLength;
    uint8_t *processName;
    ProcessSerialNumber processNumber;
    uint32_t processType;
    OSType processSignature;
    uint32_t processMode;
    Ptr processLocation;
    uint32_t processSize;
    uint32_t processFreeMem;
    ProcessSerialNumber processLauncher;
    uint32_t processLaunchDate;
    uint32_t processActiveTime;
    FSSpec *processAppSpec;
} ProcessInfoRec;
_Static_assert(sizeof(ProcessInfoRec) == 60, "ProcessInfoRec must be 60 bytes");
enum { kNoProcess = 0 };
extern OSErr GetNextProcess(ProcessSerialNumber *psn);
extern OSErr GetCurrentProcess(ProcessSerialNumber *psn);
extern OSErr GetProcessInformation(const ProcessSerialNumber *psn, ProcessInfoRec *info);
/* Event Manager: CST-15 (ii) yields the cooperative Blue Box with null-event-only WaitNextEvent calls. */
typedef struct __attribute__((packed, aligned(2))) {
    uint16_t what;
    uint32_t message, when;
    int16_t whereV, whereH;
    uint16_t modifiers;
} EventRecord;
_Static_assert(sizeof(EventRecord) == 16, "EventRecord must be 16 bytes");
extern uint8_t WaitNextEvent(uint16_t eventMask, EventRecord *theEvent, uint32_t sleep, void *mouseRgn);

/* Mixed Mode [TB]: ProcInfo for C-convention routines with 0..4 four-byte arguments. */
typedef void *UniversalProcPtr;
typedef uint32_t ProcInfoType;
enum { kPascalStackBased = 0, kCStackBased = 1, kM68kISA = 0, kPowerPCISA = 1, kFourByteCode = 3 };
#define CST_PROCINFO_C(nargs) (kCStackBased | (kFourByteCode << 4) | \
    ((nargs) >= 1 ? kFourByteCode << 6 : 0) | ((nargs) >= 2 ? kFourByteCode << 8 : 0) | \
    ((nargs) >= 3 ? kFourByteCode << 10 : 0) | ((nargs) >= 4 ? kFourByteCode << 12 : 0))
extern UniversalProcPtr NewRoutineDescriptor(void *theProc, ProcInfoType theProcInfo, uint8_t theISA);
extern void DisposeRoutineDescriptor(UniversalProcPtr theUPP);
extern int32_t CallUniversalProc(UniversalProcPtr theProcPtr, ProcInfoType procInfo, ...);

/* Code Fragment Manager [TB]: runtime lookup of system code addresses (CST-10, CST-15). */
typedef uint32_t ConnectionID;
enum { kReferenceCFrag = 1, kFindCFrag = 2 };
extern OSErr GetSharedLibrary(const uint8_t *libName, OSType archType, int32_t loadFlags,
                              ConnectionID *connID, Ptr *mainAddr, uint8_t *errMessage);
extern OSErr FindSymbol(ConnectionID connID, const uint8_t *symName, Ptr *symAddr, uint8_t *symClass);
extern OSErr CountSymbols(ConnectionID connID, int32_t *symCount);
extern OSErr GetIndSymbol(ConnectionID connID, int32_t symIndex, uint8_t *symName, Ptr *symAddr, uint8_t *symClass);
/* Diagnostics (cst_runtime.c / cst_tasks.c): name the exported symbol nearest below a code address
 * among the loaded system libraries, and peek the task's installed exception handler. */
void cst_locate_code(const char *what, uint32_t addr);
ExceptionHandler cst_handler_tvect(void);
ExceptionHandler cst_peek_handler(void);
extern volatile uint32_t g_peek_handler, g_peek_code;

/* ------------------------------------------------------------------ Low-Level Nub telemetry */
extern void LLDebugStr(const unsigned char *debuggerMsg);

/* ------------------------------------------------------------------ CST runtime */
typedef struct { uint32_t lr, r1, r2, cr, gpr13_31[19]; } cst_jmpbuf;
int cst_setjmp(cst_jmpbuf *jb) __attribute__((returns_twice));

typedef struct {
    uint32_t taken;            /* number of expected faults recovered so far */
    ExceptionKind kind;
    uint32_t pc, address, area, reference;
    OSStatus error;
} cst_fault_record;

/* Arm a recovery point (installs the CST exception handler): returns 0 now, or 1 after an
 * exception was taken inside the guarded region (details in g_cst_fault). Call cst_disarm() on
 * BOTH paths before logging: LLDebugStr reaches the LL Nub via a trap that an installed task
 * exception handler would intercept. Only the suite's main task may use CST_TRY. */
#define CST_TRY(jbuf) (cst_arm(&(jbuf)), cst_setjmp(&(jbuf)))
void cst_arm(cst_jmpbuf *jb);
void cst_disarm(void);
extern volatile cst_fault_record g_cst_fault;

/* Probe helpers (cst_probe.c): run one access/instruction under CST_TRY. `expect` is an
 * ExceptionKind, kUnknownException for "must not fault", or CST_ANY_MEMORY_FAULT. */
typedef enum { PROBE_LOAD, PROBE_STORE, PROBE_STORE_SAME, PROBE_ILLEGAL, PROBE_TRAP, PROBE_MFMSR } probe_op;
int cst_probe(const char *tag, probe_op op, volatile uint32_t *addr, ExceptionKind expect);
int cst_probe_68k(const char *tag, UniversalProcPtr code, uint32_t a1, uint32_t a2,
                  ExceptionKind expect, int32_t *result);
uint32_t cst_load32(const volatile uint32_t *p);
void cst_store32(volatile uint32_t *p, uint32_t v);

void cst_log(const char *fmt, ...);           /* "%s %d %u %x %p %c %%" -> "[CST] ..." line */
int  cst_vfmt(char *out, int cap, const char *fmt, va_list ap);
const char *cst_exception_name(ExceptionKind k);
void *memset(void *d, int c, uint32_t n);
void *memcpy(void *d, const void *s, uint32_t n);

/* Time helpers (cst_runtime.c): microseconds elapsed since a UpTime() stamp (32-bit window). */
void     cst_time_init(void);
uint32_t cst_elapsed_us(AbsoluteTime since);
AbsoluteTime cst_deadline_ms(uint32_t ms);
/* Deterministic PRNG (xorshift32) so every run of the suite performs identical work. */
uint32_t cst_rand(uint32_t *state);

/* Worker tasks: one exported entry point; the role selects behaviour (cst_tasks.c). */
typedef enum { ROLE_ATOMIC = 1, ROLE_IPC_SERVER, ROLE_QUEUE_PRODUCER, ROLE_SPINLOCK, ROLE_STACK_HOG } cst_role;
typedef struct {
    cst_role role;
    int index;
    uint32_t iterations;
    uint32_t param;          /* role-specific (port, queue, ...) */
    volatile uint32_t done;  /* set by the task when it finishes its work */
    volatile int32_t status; /* role-specific result */
} cst_task_ctx;
OSStatus CST_TaskEntry(void *parameter);
#define CST_PEEK_MAGIC 0x7EE7
OSStatus cst_spawn(TaskName name, cst_task_ctx *ctx, ByteCount stackSize,
                   const KernelNotification *onExit, TaskID *task);
void CST_SwiHandler(void *p1, void *p2);
int32_t CST_PPCCallback(int32_t x);
extern volatile int32_t g_swi_count;
extern EventGroupID volatile g_swi_group;

typedef enum { CST_PASS = 0, CST_FAIL = 1, CST_SKIP = 2 } cst_result;
/* Tests are dispatched by index through direct calls (cst_run_test): a C function pointer in a
 * data table would be rewritten by elf2pef into a CFM transition-vector address, which SysV
 * indirect calls cannot use. Only kernel-invoked callbacks (exception handler, task entry,
 * software interrupt handler, Mixed Mode callback) are exported and referenced through data
 * pointers (g_tv_* below), which elf2pef turns into TVect addresses. */
typedef struct { const char *id; const char *title; } cst_test;
cst_result cst_run_test(int index);
extern const cst_test g_cst_tests[];
extern const int g_cst_test_count;
extern TaskProc volatile g_tv_task_entry;
extern SoftwareInterruptHandler volatile g_tv_swi_handler;
extern void *volatile g_tv_ppc_callback;

/* Assertion helper used by tests: logs and returns CST_FAIL from the calling test. */
#define CST_CHECK(cond, ...) do { if (!(cond)) { cst_log(__VA_ARGS__); return CST_FAIL; } } while (0)
#define CST_OSTYPE(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

/* Individual tests (one translation unit per layer). */
cst_result cst03_area_churn(void);
cst_result cst04_task_storm(void);
cst_result cst05_ipc(void);
cst_result cst06_sync(void);
cst_result cst07_timers_swi(void);
cst_result cst08_exceptions(void);
cst_result cst09_access_levels(void);
cst_result cst10_guards_code(void);
cst_result cst11_isolation(void);
cst_result cst12_memory_manager(void);
cst_result cst13_file_system(void);
cst_result cst14_mixed_mode(void);
cst_result cst15_bluebox_protection(void);

#endif /* CST_H */
