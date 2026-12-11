/*
 * copland_m3_types.h
 * Shared NuKernel / Mac OS Copland D11E4 types for Pre-Alpha Milestone M3
 * Priority Kernel Support Libraries Reconstruction.
 */
#ifndef COPLAND_M3_TYPES_H
#define COPLAND_M3_TYPES_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#ifndef COPLAND_OSSTATUS_DEFINED   /* also declared by the other Copland headers; C99 forbids a repeated typedef */
#define COPLAND_OSSTATUS_DEFINED
typedef int32_t   OSStatus;
#endif
typedef uint32_t  OptionBits;
typedef uint32_t  ByteCount;
typedef uint32_t  ByteOffset;
typedef uint32_t  ItemCount;
typedef uint32_t  FourCharCode;
typedef void     *LogicalAddress;
typedef const void *ConstLogicalAddress;

typedef uint32_t  KernelID;
typedef KernelID  AddressSpaceID;
typedef KernelID  KernelProcessID;
typedef KernelID  TaskID;
typedef KernelID  AreaID;
typedef KernelID  PortID;
typedef KernelID  ObjectID;
typedef KernelID  LockID;
typedef KernelID  ReadWriteLockID;
typedef KernelID  EventGroupID;

enum {
    noErr                 = 0,
    kParamErr             = -50,
    kMemFullErr           = -108,
    kUnimpErr             = -4,
    kKernelInvalidIDErr   = -24999,
    kSIHAcceptFunctionLevel = 2
};

/* Kernel & Synchronization primitives imported by M3 libraries. These are early guesses; a translation
 * unit that defines COPLAND_D11E4_KERNEL_ABI uses the call-site-verified signatures in
 * d11e4_kernel_abi.h instead (PageAllocator, G1 2026-12-05). */
#ifndef COPLAND_D11E4_KERNEL_ABI
extern AddressSpaceID  CurrentAddressSpaceID(void);
extern KernelProcessID CurrentKernelProcessID(void);
extern uint32_t        CurrentExecutionLevel(void);
extern OSStatus        CreateArea(AddressSpaceID spaceID, LogicalAddress *baseAddr,
                                  ByteCount length, OptionBits options,
                                  OptionBits protection, AreaID *areaID);
extern OSStatus        DeleteArea(AreaID areaID);
extern OSStatus        ControlPagingForRange(LogicalAddress addr, ByteCount length,
                                             OptionBits options);
extern OSStatus        GetAreaFromAddress(AddressSpaceID spaceID, LogicalAddress addr,
                                          AreaID *areaID);
extern OSStatus        GetAreaInformation(AreaID areaID, void *infoBuf, ByteCount infoSize);
extern void            BlockMoveData(ConstLogicalAddress src, LogicalAddress dst, ByteCount len);
extern void            BlockZero(LogicalAddress dst, ByteCount len);
extern void            BlockZeroUncached(LogicalAddress dst, ByteCount len);

extern OSStatus        CreatePort(PortID *portID);
extern OSStatus        CreateObject(PortID portID, void *refCon, ObjectID *objID);
extern OSStatus        AcceptMessage(PortID portID, void *msgBuf, ByteCount *msgSize);

extern OSStatus        CreateLock(LockID *lockID);
extern OSStatus        BeginLockedSection(LockID lockID);
extern OSStatus        EndLockedSection(LockID lockID);
extern OSStatus        CreateReadWriteLock(ReadWriteLockID *rwLockID);
extern OSStatus        DeleteReadWriteLock(ReadWriteLockID rwLockID);
extern OSStatus        BeginWriteLockedSection(ReadWriteLockID rwLockID);
extern OSStatus        EndWriteLockedSection(ReadWriteLockID rwLockID);
extern uint32_t        DisableInterrupts(void);
extern void            RestoreInterrupts(uint32_t prevState);

extern void           *PopListElementAtomic(void *volatile *head);
extern void            PushListElementAtomic(void *volatile *head, void *elem);
extern int32_t         IncrementAtomicAligned(volatile int32_t *val);
extern int32_t         DecrementAtomicAligned(volatile int32_t *val);
extern bool            CompareAndSwapAligned(uint32_t oldVal, uint32_t newVal,
                                             volatile uint32_t *addr);

extern void            DebugAssert(const char *expr, const char *file, int32_t line);
extern void            DebugStr(const char *msg);
extern void            SerialPutStr(const char *msg);

#define COPLAND_ASSERT(expr, file, line) \
    do { if (!(expr)) { DebugAssert(#expr, (file), (line)); } } while (0)
#endif /* COPLAND_D11E4_KERNEL_ABI */

#endif /* COPLAND_M3_TYPES_H */
