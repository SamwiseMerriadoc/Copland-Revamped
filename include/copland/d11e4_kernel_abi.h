/*
 * d11e4_kernel_abi.h
 * Import signatures as D11E4's own code calls them (G1, 2026-12-05).
 *
 * Every signature here is read from the call sites in the pristine D11E4 PageAllocator
 * (":Mac OS Folder:System Libraries:PageAllocator", 13,424 B, sha256 5c736f96...0a87; MrC build,
 * Apple PowerPC calling convention): argument count and order are VERIFIED from the registers and
 * stack words each call loads. Parameter names are descriptive only (HYPOTHESIS where Apple's are
 * not known). copland_m3_types.h carries earlier guessed prototypes for some of the same names
 * (CreateArea with 6 arguments, a 3-argument DebugAssert, list routines without the link offset);
 * a translation unit opts into these instead by defining COPLAND_D11E4_KERNEL_ABI before including
 * copland_m3_types.h.
 */
#ifndef COPLAND_D11E4_KERNEL_ABI_H
#define COPLAND_D11E4_KERNEL_ABI_H

#include "copland_m3_types.h"

typedef void *MemAllocatorRef;          /* a MemAllocators allocator reference */
typedef void *CFMTransitionVector;      /* pointer to a CFM transition vector {code, TOC} */

/* Kernel */
extern AddressSpaceID  CurrentAddressSpaceID(void);
extern KernelProcessID CurrentKernelProcessID(void);
extern uint32_t        CurrentExecutionLevel(void);
/* 10 argument words; words 9 and 10 go on the stack (manifest "import_stack_words": 2).
 * PageAllocator passes (owner, 0, 0, size, access 1|2, 2, 4096, options, &base, &area). */
extern OSStatus        CreateArea(KernelProcessID owner, uint32_t arg1, uint32_t arg2, ByteCount size,
                                  uint32_t userAccess, uint32_t privilegedAccess, ByteCount alignment,
                                  OptionBits options, LogicalAddress *outBase, AreaID *outArea);
extern OSStatus        DeleteArea(AreaID area);
extern OSStatus        ControlPagingForRange(AddressSpaceID space, LogicalAddress start, ByteCount length,
                                             OptionBits operation);

/* Synchronization: list routines take the byte offset of the link word in each element. */
extern void           *PopListElementAtomic(void *volatile *list, ByteCount linkOffset);
extern void            PushListElementAtomic(void *volatile *list, void *element, ByteCount linkOffset);
extern int32_t         IncrementAtomicAligned(volatile int32_t *value);
extern int32_t         DecrementAtomicAligned(volatile int32_t *value);
extern bool            CompareAndSwapAligned(uint32_t oldValue, uint32_t newValue, volatile uint32_t *address);

/* MemAllocators */
extern OSStatus        MemNewFixed(MemAllocatorRef allocator, ByteCount size, LogicalAddress *outAddress);
extern OSStatus        MemDisposeFixed(MemAllocatorRef allocator, ByteCount size, LogicalAddress *addressPtr);
/* Data export of MemAllocators: a variable holding the transition vector of the kernel-level
 * ControlPagingForRange (same arguments), or 0. Manifest "data_imports". */
extern CFMTransitionVector xKernelControlPagingForRange;

/* Debugger: Apple's DebugAssert (AssertMacros), 8 argument words. */
extern void            DebugAssert(uint32_t componentSignature, uint32_t options, const char *assertionString,
                                   const char *exceptionLabelString, const char *errorString,
                                   const char *fileName, int32_t lineNumber, uint32_t value);

/* BootUtilities */
extern void           *memset(void *dst, int c, size_t len);
extern void            SerialPutStr(const char *msg);

#define kD11E4AssertComponent      0x3F2A3F2AU      /* '?*?*' */
#define kD11E4SIHAcceptFunctionLevel 4U             /* asserts fire above execution level 3 */

#endif /* COPLAND_D11E4_KERNEL_ABI_H */
