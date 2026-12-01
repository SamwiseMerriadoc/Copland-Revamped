/*
 * blue_box_68k_exception_vectors.c -- "68kExceptionVectors" shared library for Copland D11E4 (Beta B3).
 *
 * F-24 re-scope R1 (owner-approved 2026-12-01). D11E4's Blue Box never installs system handlers for the
 * 68K exception vectors 2-9: 68kEnvironment:Initialize68KEnvironment sets only the interrupt
 * autovectors and Line-A, and LowMem fills the rest with 0xFFFFFFFF. An unhandled 68K bus error
 * therefore runs the 68K emulator into its double-fault trap, and the application dies with no alert.
 *
 * Native System 7.5.5 points those vectors at a stub table whose dispatcher records the error number in
 * DSErrCode and, for an application, ends just that application. The Finder then says "The application
 * "X" has unexpectedly quit, because an error of type N occurred." (dispatcher disassembled on the 68K
 * reference machine). Copland already has the second half of that path (VERIFIED by RE):
 * an application's task termination status reaches ProcessServer as the 'dead' notification's p3,
 * becomes the 'errn' of the 'obit' Apple event, and the Finder's TProcessList::Command shows
 * AlertErr(4000, ...) for any non-zero status.
 *
 * This library supplies the first half. Its CFM init routine points vectors 2-9 at Mixed Mode routine
 * descriptors (0xAAFE) for small native handlers. Each handler stores the 7.5.5 error number in
 * DSErrCode (0x0AF0) and ends the faulting application's task with ExitTask(0, error number).
 * A program that installs its own vector handler is unaffected (it simply replaces the vector).
 *
 * It is loaded because 68kEnvironment lists it as a weak import library (added by
 * tools/image-analysis/b2s_golden_patcher.py); CFM initializes it before 68kEnvironment's own init.
 *
 * C99, freestanding; built by `make pef` into build/pef/68kExceptionVectors.pef
 * (config/pef/blue_box_68k_exception_vectors.json).
 */
#include <stdint.h>

typedef int32_t OSStatus;
typedef uint32_t TerminateOptions;

extern OSStatus ExitTask(TerminateOptions options, OSStatus exitStatus); /* Kernel */

/* Mixed Mode routine descriptor (D11E4 MixedMode.h layout; 32 bytes, natural alignment matches). */
typedef struct RoutineRecord {
    uint32_t procInfo;          /* calling convention: kPascalStackBased, no parameters, no result */
    int8_t reserved1;
    int8_t ISA;                 /* kPowerPCISA | kPowerPCRTA */
    uint16_t routineFlags;      /* kProcDescriptorIsAbsolute | kFragmentIsPrepared | kUseNativeISA */
    void (*procDescriptor)(void);
    uint32_t reserved2;
    uint32_t selector;
} RoutineRecord;

typedef struct RoutineDescriptor {
    uint16_t goMixedModeTrap;   /* _MixedModeMagic 0xAAFE */
    int8_t version;             /* kRoutineDescriptorVersion 7 */
    uint8_t routineDescriptorFlags;
    uint32_t reserved1;
    uint8_t reserved2;
    uint8_t selectorInfo;
    uint16_t routineCount;      /* number of routines - 1 */
    RoutineRecord routineRecords[1];
} RoutineDescriptor;

#if UINTPTR_MAX == 0xFFFFFFFFu   /* the PowerPC 601 target (32-bit pointers) */
_Static_assert(sizeof(RoutineRecord) == 20, "RoutineRecord must match MixedMode.h");
_Static_assert(sizeof(RoutineDescriptor) == 32, "RoutineDescriptor must match MixedMode.h");
#endif

enum {
    kMixedModeMagic = 0xAAFE,
    kRoutineDescriptorVersion = 7,
    kPowerPCISA = 1,
    kUseNativeISA = 0x04,
    kFirstVector = 2,           /* bus error */
    kLastVector = 9,            /* trace */
    kVectorCount = kLastVector - kFirstVector + 1,
    kDSErrCode = 0x0AF0         /* low-memory word: last system error number */
};

/* Base of the Blue Box's 68K low memory (logical 0). Read through a volatile so the compiler does not
 * treat these deliberate low-memory accesses as NULL-pointer arithmetic. */
static volatile uintptr_t gLowMemoryBase = 0;

/* End the faulting application exactly once with its 7.5.5 error number as the exit status. */
static void BlueBox68KExceptionExit(OSStatus errorNumber)
{
    *(volatile int16_t *)(gLowMemoryBase + kDSErrCode) = (int16_t)errorNumber;
    for (;;) {
        (void)ExitTask(0, errorNumber);   /* does not return for the current task */
    }
}

/* One native entry per vector (vector n -> System 7.5.5 error number n - 1). Exported so that elf2pef
 * relocates the descriptor pointers below to their transition vectors. */
void BlueBox68K_BusError(void)            { BlueBox68KExceptionExit(1); }
void BlueBox68K_AddressError(void)        { BlueBox68KExceptionExit(2); }
void BlueBox68K_IllegalInstruction(void)  { BlueBox68KExceptionExit(3); }
void BlueBox68K_ZeroDivide(void)          { BlueBox68KExceptionExit(4); }
void BlueBox68K_CheckTrap(void)           { BlueBox68KExceptionExit(5); }
void BlueBox68K_TrapV(void)               { BlueBox68KExceptionExit(6); }
void BlueBox68K_PrivilegeViolation(void)  { BlueBox68KExceptionExit(7); }
void BlueBox68K_Trace(void)               { BlueBox68KExceptionExit(8); }

#define RD(fn) { kMixedModeMagic, kRoutineDescriptorVersion, 0, 0, 0, 0, 0, \
                 { { 0, 0, kPowerPCISA, kUseNativeISA, fn, 0, 0 } } }

static RoutineDescriptor gVectorDescriptors[kVectorCount] = {
    RD(BlueBox68K_BusError),
    RD(BlueBox68K_AddressError),
    RD(BlueBox68K_IllegalInstruction),
    RD(BlueBox68K_ZeroDivide),
    RD(BlueBox68K_CheckTrap),
    RD(BlueBox68K_TrapV),
    RD(BlueBox68K_PrivilegeViolation),
    RD(BlueBox68K_Trace),
};

/* CFM initialization routine: install the vectors in this context's 68K low memory. Vectors that
 * already hold something other than LowMem's 0xFFFFFFFF fill are left alone. */
OSStatus BlueBox68K_InitializeVectors(void *initBlock)
{
    (void)initBlock;
    for (int i = 0; i < kVectorCount; i++) {
        volatile uint32_t *vector = (volatile uint32_t *)(gLowMemoryBase + (uintptr_t)(kFirstVector + i) * 4u);
        if (*vector == 0xFFFFFFFFu || *vector == 0u) {
            *vector = (uint32_t)(uintptr_t)&gVectorDescriptors[i];
        }
    }
    return 0;
}

/* Diagnostic export: address of the descriptor table (lets tests confirm the installed vectors). */
RoutineDescriptor *BlueBox68K_GetVectorDescriptors(void)
{
    return gVectorDescriptors;
}
