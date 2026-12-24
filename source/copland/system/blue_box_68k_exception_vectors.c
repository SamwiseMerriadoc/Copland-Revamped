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
 * The same init routine also completes _Pack7 (FBB-1, 2026-12-02): selectors 2-4 (PStr2Dec, Dec2Str,
 * CStr2Dec), missing from D11E4's trap table, are added through MathLib; adds _SoundDispatch
 * MACEVersion (FBB-2); replaces the four extended-format FixMath traps (FBB-3); and registers the
 * classic-application GX cleanup run by ExitToShell (D13); and mirrors the trap tables into low memory
 * for programs that read $0E00/$0400 directly (D3 remainder, HyperCard).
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
extern uint32_t CurrentKernelProcessID(void);                           /* Kernel */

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

static void HideApplicationLayer(void);   /* FBB-6, see the end of this file */
static void MarkReleasedStackForWindows(void);   /* FBB-11, see the end of this file */
static void LeaveDeadStackPort(void);   /* FBB-11 addendum, see the end of this file */
static void RepaintDeadStackWindows(uintptr_t layer);   /* FBB-13, see the end of this file */
static void DisposeProcessGXClients(void); /* D13, see below */
static void ForgetProcessWindows(void);    /* FBB-4 Windows lookups, see CallWindows1 */

/* FBB-12 (owner 2026-12-15): once per kernel process (each classic application is its own process).
 * Records the processes that have started an exit step. The 68K vectors in shared low memory are
 * installed by the first instance only (the Blue Box's own), so every application's exception exit runs
 * on that instance's data, not on its own: a plain flag here was set by the first exception exit of a boot
 * and made every later one skip its cleanup (VERIFIED, trace runs 20261215_055104 and 20261215_055458).
 * A process seen again is a nested exception inside its own cleanup and goes straight to ExitTask. A
 * process is removed again once its exception exit is complete (ForgetExitProcess). Eight slots, a free
 * one taken first, round robin when all are in use; process ID 0 (not seen in practice) gets a key of its
 * own so it is never mistaken for an empty slot. */
enum { kExitProcessSlots = 8 };
typedef struct ExitProcessSet {
    uint32_t process[kExitProcessSlots];    /* 0: free */
    uint32_t next;
} ExitProcessSet;

static uint32_t ExitProcessKey(void)
{
    uint32_t process = CurrentKernelProcessID();
    return process != 0 ? process : 0xFFFFFFFFu;
}

static int FirstTimeForProcess(volatile ExitProcessSet *set)
{
    uint32_t key = ExitProcessKey();
    uint32_t slot = kExitProcessSlots;
    for (uint32_t i = 0; i < kExitProcessSlots; i++) {
        if (set->process[i] == key) {
            return 0;
        }
        if (set->process[i] == 0 && slot == kExitProcessSlots) {
            slot = i;   /* first free slot, freed by ForgetExitProcess */
        }
    }
    if (slot == kExitProcessSlots) {
        slot = set->next++ % kExitProcessSlots;   /* all in use: reuse one, round robin */
    }
    set->process[slot] = key;
    return 1;
}

/* Removes the current process once its exit step is complete, so that a later process given the same ID
 * starts clean (FBB-12 follow-up, 2026-12-15). IDs rose within one boot in the FBB-12 traces (10004 ...
 * 1000c, no reuse seen), but reuse over a long session is UNKNOWN, and a stale entry would silently skip
 * that later process's cleanup -- the FBB-12 failure again. */
static void ForgetExitProcess(volatile ExitProcessSet *set)
{
    uint32_t key = ExitProcessKey();
    for (uint32_t i = 0; i < kExitProcessSlots; i++) {
        if (set->process[i] == key) {
            set->process[i] = 0;
        }
    }
}

static volatile ExitProcessSet gExceptionExitProcesses;
/* HideApplicationLayer's set. Each instance has its own: the ExitToShell hook uses the program's own
 * instance (gone when the program quits), the exception exit the Blue Box instance (lives all boot). */
static volatile ExitProcessSet gHiddenProcesses;

/* End the faulting application exactly once with its 7.5.5 error number as the exit status. First its
 * windows are hidden (FBB-6) and its QuickDraw GX clients are disposed, as ExitToShell does for a normal
 * quit (D13). If its A5 world is no longer usable, the termination routines that reach QuickDraw through A5
 * get private QuickDraw globals from the patched _eGetQDGlobals (FBB-6, image builder); this library
 * cannot repair A5 itself, because inside this exit MixedMode's current emulator context is not the
 * application's (GetEmulatorRegister(13) reads 0x01DFBFE0, run 20261205_120307). */
static void BlueBox68KExceptionExit(OSStatus errorNumber)
{
    *(volatile int16_t *)(gLowMemoryBase + kDSErrCode) = (int16_t)errorNumber;
    if (FirstTimeForProcess(&gExceptionExitProcesses)) {
        MarkReleasedStackForWindows();
        LeaveDeadStackPort();
        HideApplicationLayer();
        DisposeProcessGXClients();
        ForgetProcessWindows();
        /* Cleanup is complete: forget this process only now, so that a nested exception during the
         * cleanup above still finds it and goes straight to ExitTask. */
        ForgetExitProcess(&gHiddenProcesses);
        ForgetExitProcess(&gExceptionExitProcesses);
    }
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
static void InstallPack7DecimalSelectors(void);
static void InstallSoundDispatchMACEVersion(void);
static void InstallFixMathExtendedTraps(void);
static void InstallExitToShellCleanup(void);
static void InstallNilTarget(void);
static void InstallTrapTableMirror(void);
static void InstallQuickTimeTrapsUnimplemented(void);
static void InstallStandardFileFolder(void);
static void InstallClassicDialogFocus(void);
static void InstallLayerDispatchFrontEnd(void);
static void InstallResourceRefNumIO(void);
static void InstallOSDispatchFrontEnd(void);

OSStatus BlueBox68K_InitializeVectors(void *initBlock)
{
    (void)initBlock;
    InstallPack7DecimalSelectors();     /* FBB-1, see below */
    InstallSoundDispatchMACEVersion();  /* FBB-2, see below */
    InstallFixMathExtendedTraps();      /* FBB-3, see below */
    InstallExitToShellCleanup();        /* D13, see below */
    InstallNilTarget();                 /* D4, see below */
    InstallQuickTimeTrapsUnimplemented();   /* QuickTimeLibDIL, see below (before the mirror copies) */
    InstallLayerDispatchFrontEnd();     /* FBB-4, see the end of this file (before the mirror copies) */
    InstallResourceRefNumIO();          /* ResEdit refNum shim, see below (before the mirror copies) */
    InstallOSDispatchFrontEnd();        /* _OSDispatch $40/$41/$54/$55, see the end (before the mirror copies) */
    InstallTrapTableMirror();           /* D3 remainder (HyperCard), see the end of this file */
    InstallStandardFileFolder();        /* D8, see below */
    InstallClassicDialogFocus();        /* classic dialog keyboard focus, see the end of this file */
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

/* ===================================================================================================
 * FBB-1 (owner-approved 2026-12-02, option A): _Pack7 selectors 2-4 (PStr2Dec, Dec2Str, CStr2Dec).
 *
 * D11E4's toolbox trap table (68kEnvironment:TrapTable, GetTrapTableBase(1), entry 0x1EE) points _Pack7
 * at a routine descriptor with two records only: selector 0 NumToString and 1 StringToNum. A 68K program
 * calling the SANE decimal conversions (selectors 2-4) stops with "Mixed Mode fatal error: selector not
 * found in RD" (TattleTech 2.84). On System 7.5.5 all five selectors work.
 *
 * At init this library points entry 0x1EE at a 20-byte 68K stub: selectors 0-1 jump to D11E4's original
 * descriptor (unchanged), selectors 2-4 jump to the descriptor below, whose native routines convert the
 * 68K SANE records and strings and call D11E4 MathLib's str2dec / dec2str. The descriptor uses the same
 * selector convention as D11E4's own _Pack6/_Pack7 descriptors (selectorInfo 0x8E: Mixed Mode removes the
 * selector word; the procInfo describes the remaining Pascal parameters).
 * =================================================================================================== */

typedef struct Decimal68K {          /* SANE decimal on 68K (fp.h, SIGDIGLEN 20): 26 bytes */
    int8_t sgn;
    int8_t unused;
    int16_t exp;
    uint8_t length;
    uint8_t text[20];
    uint8_t unused2;
} Decimal68K;

typedef struct DecimalPPC {          /* MathLib decimal on PowerPC (fp.h, SIGDIGLEN 36): 42 bytes */
    int8_t sgn;
    int8_t unused;
    int16_t exp;
    uint8_t length;
    uint8_t text[36];
    uint8_t unused2;
} DecimalPPC;

typedef struct DecForm {
    int8_t style;
    int8_t unused;
    int16_t digits;
} DecForm;

#if UINTPTR_MAX == 0xFFFFFFFFu
_Static_assert(sizeof(Decimal68K) == 26, "68K decimal is 26 bytes");
_Static_assert(sizeof(DecimalPPC) == 42, "PowerPC decimal is 42 bytes");
_Static_assert(sizeof(DecForm) == 4, "decform is 4 bytes");
#endif

extern void str2dec(const char *s, int16_t *ix, DecimalPPC *d, int16_t *vp);   /* MathLib */
extern void dec2str(const DecForm *f, const DecimalPPC *d, char *s);            /* MathLib */
extern void **GetTrapTableBase(uint8_t toolboxTable);                           /* TrapTable */

enum {
    kSigDigits68K = 20,
    kDecStrOutLen = 80,
    kPack7TrapIndex = 0x1EE,        /* _Pack7 = 0xA9EE */
    kPack7Trap = 0xA9EE,
    kDontPassSelector = 0x08,
    kPack7SelectorInfo = 0x8E,      /* as in D11E4's _Pack6 / _Pack7 descriptors */
    /* procInfo: kPascalStackBased, no result; stack parameters (4-byte code 3) from bit 6, 2 bits each */
    kProcInfo3Longs = (3 << 6) | (3 << 8) | (3 << 10),
    kProcInfo4Longs = (3 << 6) | (3 << 8) | (3 << 10) | (3 << 12)
};

static void ToPPCDecimal(const Decimal68K *in, DecimalPPC *out)
{
    unsigned n = in->length > kSigDigits68K ? kSigDigits68K : in->length;
    out->sgn = in->sgn;
    out->unused = 0;
    out->exp = in->exp;
    out->length = (uint8_t)n;
    for (unsigned i = 0; i < n; i++) {
        out->text[i] = in->text[i];
    }
    /* MathLib's dec2str reads sig.text up to a NUL, not up to sig.length (LaunchProbe L13, 2026-12-02:
     * unterminated text gave garbage characters; '0' padding gave 36 significant digits, e.g.
     * Dec2Str(fixed, 2) of 314159e-5 = 31 integer digits + 5 decimals). Terminate after the digits. */
    for (unsigned i = n; i < sizeof out->text; i++) {
        out->text[i] = 0;
    }
    out->unused2 = 0;
}

/* MathLib may return up to 36 digits; the 68K record holds 20. Keep the first 20 and scale the exponent
 * (value = digits x 10^exp), so the magnitude is kept; NaN/infinity/zero strings are copied as they are. */
static void To68KDecimal(const DecimalPPC *in, Decimal68K *out)
{
    unsigned n = in->length;
    int dropped = 0;
    if (n > kSigDigits68K) {
        uint8_t c = in->text[0];
        dropped = (c >= '0' && c <= '9') ? (int)(n - kSigDigits68K) : 0;
        n = kSigDigits68K;
    }
    out->sgn = in->sgn;
    out->unused = 0;
    out->exp = (int16_t)(in->exp + dropped);
    out->length = (uint8_t)n;
    for (unsigned i = 0; i < n; i++) {
        out->text[i] = in->text[i];
    }
    out->unused2 = 0;
}

static void ScanC(const char *s, int16_t *cIndex, Decimal68K *d, uint8_t *validPrefix)
{
    DecimalPPC wide;
    int16_t vp = 0;
    str2dec(s, cIndex, &wide, &vp);
    To68KDecimal(&wide, d);
    *validPrefix = vp ? 1 : 0;
}

/* Selector 2: PROCEDURE PStr2Dec(s: Str255; VAR index: INTEGER; VAR d: decimal; VAR validPrefix: BOOLEAN)
 * index is 1-based in the Pascal string (position of the first character to scan / not scanned). */
void BlueBox68K_PStr2Dec(const uint8_t *s, int16_t *index, Decimal68K *d, uint8_t *validPrefix)
{
    char c[256];
    unsigned len = s[0];
    for (unsigned i = 0; i < len; i++) {
        c[i] = (char)s[1 + i];
    }
    c[len] = '\0';
    int16_t ix = (int16_t)(*index - 1);
    if (ix < 0) {
        ix = 0;
    }
    ScanC(c, &ix, d, validPrefix);
    *index = (int16_t)(ix + 1);
}

/* Selector 3: PROCEDURE Dec2Str(f: decform; d: decimal; VAR s: DecStr)
 * Like every SANE record parameter, f arrives by address (LaunchProbe L13 on both System 7.5.5 references,
 * 2026-12-02: with f passed by address, Dec2Str(float, 10) of 314159e-5 is " 3.141590000e+0" and
 * Dec2Str(fixed, 2) of -25e2 is "-2500.00"; MathLib dec2str gives the same once the digits are
 * NUL-terminated). */
void BlueBox68K_Dec2Str(const DecForm *f, const Decimal68K *d, uint8_t *s)
{
    DecForm form = *f;
    DecimalPPC wide;
    char c[kDecStrOutLen + 16];
    ToPPCDecimal(d, &wide);
    c[0] = '\0';
    dec2str(&form, &wide, c);
    unsigned n = 0;
    while (n < kDecStrOutLen && c[n] != '\0') {
        s[1 + n] = (uint8_t)c[n];
        n++;
    }
    s[0] = (uint8_t)n;
}

/* Selector 4: PROCEDURE CStr2Dec(s: CStringPtr; VAR index: INTEGER; VAR d: decimal; VAR validPrefix: BOOLEAN)
 * index is 0-based in the C string. */
void BlueBox68K_CStr2Dec(const char *s, int16_t *index, Decimal68K *d, uint8_t *validPrefix)
{
    ScanC(s, index, d, validPrefix);
}

#define PACK7_RECORD(info, fn, sel) \
    { info, 0, kPowerPCISA, kUseNativeISA | kDontPassSelector, (void (*)(void))(fn), kPack7Trap, sel }

typedef struct Pack7Descriptor {     /* RoutineDescriptor with three routine records */
    uint16_t goMixedModeTrap;
    int8_t version;
    uint8_t routineDescriptorFlags;
    uint32_t reserved1;
    uint8_t reserved2;
    uint8_t selectorInfo;
    uint16_t routineCount;
    RoutineRecord routineRecords[3];
} Pack7Descriptor;

static Pack7Descriptor gPack7Decimal = {
    kMixedModeMagic, kRoutineDescriptorVersion, 0, 0, 0, kPack7SelectorInfo, 2,
    {
        PACK7_RECORD(kProcInfo4Longs, BlueBox68K_PStr2Dec, 2),
        PACK7_RECORD(kProcInfo3Longs, BlueBox68K_Dec2Str, 3),
        PACK7_RECORD(kProcInfo4Longs, BlueBox68K_CStr2Dec, 4),
    }
};

/* 68K stub installed as the _Pack7 trap address (the selector word is at 4(sp) on entry):
 *     cmpi.w  #2,4(sp)        0C6F 0002 0004
 *     bcs.s   original        6506
 *     jmp     gPack7Decimal   4EF9 aaaa aaaa
 * original:
 *     jmp     <D11E4 RD>      4EF9 bbbb bbbb
 * Assembled from m68k/pack7_stub.s at build time: the Makefile runs the host's m68k binutils and
 * tools/mac68k/stub2h into build/gen/m68k/pack7_stub.h (68K toolchain Phase 2; owner decision
 * 2026-12-19, option (a): generated, never committed). The header defines gPack7Stub[10] and
 * kPack7StubPatch_ours_WordOffset / kPack7StubPatch_theirs_WordOffset (the aaaa / bbbb words). */
#include "pack7_stub.h"

/* Install once: only over a Mixed Mode descriptor (D11E4's), never over a program's own patch. */
static void InstallPack7DecimalSelectors(void)
{
    void **toolboxTable = GetTrapTableBase(1);
    if (toolboxTable == 0) {
        return;
    }
    void *original = toolboxTable[kPack7TrapIndex];
    if (original == 0 || original == (void *)gPack7Stub || *(volatile uint16_t *)original != kMixedModeMagic) {
        return;
    }
    uint32_t ours = (uint32_t)(uintptr_t)&gPack7Decimal;
    uint32_t theirs = (uint32_t)(uintptr_t)original;
    gPack7Stub[kPack7StubPatch_ours_WordOffset] = (uint16_t)(ours >> 16);
    gPack7Stub[kPack7StubPatch_ours_WordOffset + 1] = (uint16_t)ours;
    gPack7Stub[kPack7StubPatch_theirs_WordOffset] = (uint16_t)(theirs >> 16);
    gPack7Stub[kPack7StubPatch_theirs_WordOffset + 1] = (uint16_t)theirs;
    toolboxTable[kPack7TrapIndex] = (void *)gPack7Stub;
}

/* Diagnostic export: the installed _Pack7 stub and descriptor. */
void *BlueBox68K_GetPack7Stub(void)
{
    return gPack7Stub;
}

/* ===================================================================================================
 * FBB-2 (owner-approved 2026-12-02: extend the _Pack7 mechanism): _SoundDispatch MACEVersion.
 *
 * D11E4's _SoundDispatch descriptor (TrapTable data +0x3B10, 72 records, selector in D0) has no record
 * for selector 0x00000010, MACEVersion; TattleTech 2.84 stops there with "selector not found in RD".
 * FUNCTION MACEVersion: NumVersion is called as  CLR.L -(SP); MOVE.L #$10,D0; _SoundDispatch, so on
 * entry the result slot is at 4(SP). The stub answers it with the value System 7.5.5 returns on the PPC
 * reference (0x01028000, LaunchProbe L14) and passes every other selector to D11E4's descriptor:
 *     cmpi.l  #$00000010,d0           0C80 0000 0010
 *     bne.s   original                660A
 *     move.l  #$01028000,4(sp)        2F7C 0102 8000 0004
 *     rts                             4E75
 * original:
 *     jmp     <D11E4 RD>              4EF9 bbbb bbbb
 * =================================================================================================== */
enum {
    kSoundDispatchTrapIndex = 0x000,    /* _SoundDispatch = 0xA800 */
    kMACEVersion755PPC = 0x01028000
};

static uint16_t gSoundDispatchStub[12] = {
    0x0C80, 0x0000, 0x0010, 0x660A, 0x2F7C,
    (uint16_t)(kMACEVersion755PPC >> 16), (uint16_t)kMACEVersion755PPC, 0x0004, 0x4E75,
    0x4EF9, 0, 0
};

static void InstallSoundDispatchMACEVersion(void)
{
    void **toolboxTable = GetTrapTableBase(1);
    if (toolboxTable == 0) {
        return;
    }
    void *original = toolboxTable[kSoundDispatchTrapIndex];
    if (original == 0 || original == (void *)gSoundDispatchStub ||
        *(volatile uint16_t *)original != kMixedModeMagic) {
        return;
    }
    uint32_t theirs = (uint32_t)(uintptr_t)original;
    gSoundDispatchStub[10] = (uint16_t)(theirs >> 16);
    gSoundDispatchStub[11] = (uint16_t)theirs;
    toolboxTable[kSoundDispatchTrapIndex] = (void *)gSoundDispatchStub;
}

/* Diagnostic export: the installed _SoundDispatch stub. */
void *BlueBox68K_GetSoundDispatchStub(void)
{
    return gSoundDispatchStub;
}

/* ===================================================================================================
 * FBB-3 (owner-approved 2026-12-03: R1 library glue): the 68K FixMath traps that take or return an
 * 80-bit SANE extended: _Fix2X (0xA843), _X2Fix (0xA844), _Frac2X (0xA845), _X2Frac (0xA846).
 *
 * D11E4's trap table (TrapTable data +0x8CC8..+0x8D28) sends them straight to native FixMath through
 * IntermediateLibsBundle:FixMathDIL. Native FixMath passes the value as a double in f1, which a Mixed
 * Mode procInfo cannot describe:
 *     _X2Fix / _X2Frac have procInfo 0x30 (result only). The extended's address is never passed, so
 *       the native routine converts whatever is in f1 (MacDraw Pro: 0.5 gave 0x80000000 or 0, not 0x8000).
 *     _Fix2X / _Frac2X have procInfo 0xC0 (one long, no result). The 68K result is never written.
 *   Both pop one long too few.
 * This section replaces the four trap-table entries, each with a small 68K stub that reaches a native
 * routine through a routine descriptor. Stubs, not the descriptors themselves, go in the trap table, as
 * for _Pack7 and _SoundDispatch. A test build that put descriptors there directly (procDescriptor an
 * absolute transition vector, not D11E4's library/entry index) crashed MacDraw Pro before the glue
 * ran (68K bus error, runs 20261203_185303 and 20261203_185940).
 *
 * 68K calls (MacDraw Pro CODE 89 +0x89C, CODE 1 +0x24E4):
 *     X2Fix:  CLR.L -(SP); PEA x; _X2Fix; MOVE.L (SP)+,result
 *       A Pascal function with one pointer parameter, which the callee pops. procInfo 0xF0 describes it;
 *       the stub is only  jmp <descriptor>  (4EF9 aaaa aaaa).
 *     Fix2X:  PEA result; MOVE.L x,-(SP); _Fix2X; ADDQ.L #4,SP
 *       The callee pops only x; the result address stays for the caller. Mixed Mode cannot read that
 *       stack slot without popping it, so a 68K stub passes both to the native routine as a Pascal
 *       procedure (result, x), then pops x and returns:
 *     move.l  8(sp),-(sp)        2F2F 0008      ; result address
 *     move.l  8(sp),-(sp)        2F2F 0008      ; x
 *     jsr     <descriptor>       4EB9 aaaa aaaa
 *     movea.l (sp)+,a0           205F           ; return address (A0 is scratch for Toolbox traps)
 *     addq.l  #4,sp              588F           ; pop x
 *     jmp     (a0)               4ED0
 *
 * The conversions are exact integer code (this library is built soft-float). They give the same results
 * as D11E4's native FixMath, read from its code: X2Fix = floor(v * 2^16 + 0.5) and X2Frac =
 * floor(v * 2^30 + 0.5), saturating to 0x7FFFFFFF / 0x80000000, with NaN giving 0x80000000. Fix2X and
 * Frac2X are exact (v = x * 2^-16 or x * 2^-30).
 * =================================================================================================== */
enum {
    kFix2XTrap = 0xA843,
    kX2FixTrap = 0xA844,
    kFrac2XTrap = 0xA845,
    kX2FracTrap = 0xA846,
    kFixFractionBits = 16,
    kFracFractionBits = 30,
    kExtendedBias = 16383,
    /* procInfo: kPascalStackBased; result size at bits 4-5, parameter sizes from bit 6 (4 bytes = 3) */
    kProcInfoLongFromLong = (3 << 4) | (3 << 6),
    kProcInfo2Longs = (3 << 6) | (3 << 8)
};

static int32_t ExtendedToFixedPoint(const uint8_t *x, int fractionBits)
{
    uint32_t signExponent = ((uint32_t)x[0] << 8) | x[1];
    uint64_t mantissa = 0;
    for (int i = 2; i < 10; i++) {
        mantissa = (mantissa << 8) | x[i];
    }
    int negative = (signExponent & 0x8000u) != 0;
    int exponent = (int)(signExponent & 0x7FFFu);
    if (exponent == 0x7FFF) {                           /* infinity or NaN (fraction bits 62..0) */
        if ((mantissa << 1) != 0) {
            return (int32_t)0x80000000u;
        }
        return negative ? (int32_t)0x80000000u : 0x7FFFFFFF;
    }
    if (mantissa == 0) {
        return 0;
    }
    if (exponent == 0) {                                /* denormal: same scale as exponent 1 */
        exponent = 1;
    }
    /* |value| * 2^fractionBits = mantissa * 2^shift */
    int shift = exponent - kExtendedBias - 63 + fractionBits;
    uint64_t magnitude;
    if (shift >= 0) {
        if (shift > 32 || mantissa > (UINT64_C(0xFFFFFFFF) >> shift)) {
            magnitude = UINT64_C(0x100000000);          /* too large: saturate below */
        } else {
            magnitude = mantissa << shift;
        }
    } else if (shift < -64) {
        magnitude = 0;                                  /* below a quarter: rounds to zero */
    } else {
        int s = -shift;
        uint64_t integerPart = (s == 64) ? 0 : (mantissa >> s);
        uint64_t remainder = (s == 64) ? mantissa : (mantissa & ((UINT64_C(1) << s) - 1));
        uint64_t half = UINT64_C(1) << (s - 1);
        /* floor(v + 0.5): ties go up for positive values and toward zero for negative ones */
        magnitude = integerPart + ((negative ? remainder > half : remainder >= half) ? 1 : 0);
    }
    if (negative) {
        if (magnitude >= UINT64_C(0x80000000)) {
            return (int32_t)0x80000000u;
        }
        return (int32_t)(0u - (uint32_t)magnitude);
    }
    if (magnitude > UINT64_C(0x7FFFFFFF)) {
        return 0x7FFFFFFF;
    }
    return (int32_t)magnitude;
}

static void FixedPointToExtended(uint8_t *result, int32_t value, int fractionBits)
{
    uint32_t signExponent = 0;
    uint64_t mantissa = 0;
    if (value != 0) {
        uint32_t magnitude = value < 0 ? 0u - (uint32_t)value : (uint32_t)value;
        int top = 31;
        while ((magnitude & (1u << top)) == 0) {
            top--;
        }
        mantissa = (uint64_t)magnitude << (63 - top);
        signExponent = (uint32_t)(kExtendedBias + top - fractionBits) | (value < 0 ? 0x8000u : 0u);
    }
    result[0] = (uint8_t)(signExponent >> 8);
    result[1] = (uint8_t)signExponent;
    for (int i = 9; i >= 2; i--) {
        result[i] = (uint8_t)mantissa;
        mantissa >>= 8;
    }
}

int32_t BlueBox68K_X2Fix(const uint8_t *x)                 { return ExtendedToFixedPoint(x, kFixFractionBits); }
int32_t BlueBox68K_X2Frac(const uint8_t *x)                { return ExtendedToFixedPoint(x, kFracFractionBits); }
void BlueBox68K_Fix2X(uint8_t *result, int32_t x)          { FixedPointToExtended(result, x, kFixFractionBits); }
void BlueBox68K_Frac2X(uint8_t *result, int32_t x)         { FixedPointToExtended(result, x, kFracFractionBits); }

#define FIXMATH_RD(info, fn, trap) { kMixedModeMagic, kRoutineDescriptorVersion, 0, 0, 0, 0, 0, \
                 { { info, 0, kPowerPCISA, kUseNativeISA, (void (*)(void))(fn), trap, 0 } } }

static RoutineDescriptor gFixMathDescriptors[4] = {
    FIXMATH_RD(kProcInfo2Longs, BlueBox68K_Fix2X, kFix2XTrap),
    FIXMATH_RD(kProcInfoLongFromLong, BlueBox68K_X2Fix, kX2FixTrap),
    FIXMATH_RD(kProcInfo2Longs, BlueBox68K_Frac2X, kFrac2XTrap),
    FIXMATH_RD(kProcInfoLongFromLong, BlueBox68K_X2Frac, kX2FracTrap),
};

/* 68K stubs, in trap order (see above). The descriptor address goes into words 5-6 (_Fix2X, _Frac2X)
 * or words 1-2 (_X2Fix, _X2Frac). */
static uint16_t gFixMathStubs[4][10] = {
    { 0x2F2F, 0x0008, 0x2F2F, 0x0008, 0x4EB9, 0, 0, 0x205F, 0x588F, 0x4ED0 },
    { 0x4EF9, 0, 0 },
    { 0x2F2F, 0x0008, 0x2F2F, 0x0008, 0x4EB9, 0, 0, 0x205F, 0x588F, 0x4ED0 },
    { 0x4EF9, 0, 0 },
};

/* Install over D11E4's own descriptors only, never over a program's patch. */
static void InstallFixMathExtendedTraps(void)
{
    void **toolboxTable = GetTrapTableBase(1);
    if (toolboxTable == 0) {
        return;
    }
    for (int i = 0; i < 4; i++) {
        uint32_t index = (uint32_t)(kFix2XTrap + i) & 0x3FFu;
        int addressWord = (i & 1) == 0 ? 5 : 1;         /* _Fix2X, _Frac2X : _X2Fix, _X2Frac */
        void *ours = (void *)gFixMathStubs[i];
        void *original = toolboxTable[index];
        if (original == 0 || original == ours || *(volatile uint16_t *)original != kMixedModeMagic) {
            continue;
        }
        uint32_t rd = (uint32_t)(uintptr_t)&gFixMathDescriptors[i];
        gFixMathStubs[i][addressWord] = (uint16_t)(rd >> 16);
        gFixMathStubs[i][addressWord + 1] = (uint16_t)rd;
        toolboxTable[index] = ours;
    }
}

/* ---------------------------------------------------------------------------------------------------
 * QuickTime traps (owner decision 2026-12-04, together with the patcher making QuickTimeLibDIL's
 * QuickTimeLib import weak). D11E4's trap table routes _A2A3, _A2AA and _A3C2 (trap words $AAA3, $AAAA,
 * $ABC2) to QuickTimeLibDIL (LibraryNames index $3A), which can never load: it imports 430 QuickTimeLib
 * symbols D11E4 does not export. Calling one, or even _GetToolTrapAddress on one, ends in "Mixed Mode
 * fatal error: failed to load DIL" and a SysError -2526 loop. Gestalt reports no QuickTime ('qtim' absent),
 * so the entries become _Unimplemented's, as on 7.5.5 without QuickTime. Only an entry whose every routine
 * record targets library $3A is changed.
 * --------------------------------------------------------------------------------------------------- */
enum { kQuickTimeDILIndex = 0x3A, kUnimplementedToolTrap = 0x9F };

static int DescriptorTargetsLibrary(const uint8_t *rd, uint32_t library)
{
    if (rd == 0 || ((uintptr_t)rd & 1u) != 0 || *(const volatile uint16_t *)rd != kMixedModeMagic) {
        return 0;
    }
    uint32_t records = (uint32_t)*(const volatile uint16_t *)(rd + 10) + 1u;   /* routineCount is count - 1 */
    for (uint32_t r = 0; r < records; r++) {
        uint32_t procDescriptor = *(const volatile uint32_t *)(rd + 12 + 20 * r + 8);
        if ((procDescriptor >> 16) != library) {
            return 0;
        }
    }
    return 1;
}

static void InstallQuickTimeTrapsUnimplemented(void)
{
    static const uint16_t kQuickTimeTraps[] = { 0x2A3, 0x2AA, 0x3C2 };
    void **toolboxTable = GetTrapTableBase(1);
    if (toolboxTable == 0) {
        return;
    }
    for (unsigned i = 0; i < sizeof kQuickTimeTraps / sizeof kQuickTimeTraps[0]; i++) {
        if (DescriptorTargetsLibrary((const uint8_t *)toolboxTable[kQuickTimeTraps[i]], kQuickTimeDILIndex)) {
            toolboxTable[kQuickTimeTraps[i]] = toolboxTable[kUnimplementedToolTrap];
        }
    }
}

/* ---------------------------------------------------------------------------------------------------
 * D8, Standard File start folder (owner decision 2026-12-04: set it from this library at each launch).
 * Copland's Navigation reads the classic globals SFSaveDisk ($214, minus the vRefNum) and CurDirStore
 * ($398, a directory ID) directly. On 7.5.5 a launched application finds them pointing at its own folder
 * (68K reference, GestaltProbe 1.4: CurDirStore $6CE = the application's parID), so its first Open/Save
 * dialog starts there; nothing on Copland sets them (they hold 0 or 2, the root), so dialogs start at the
 * Desktop. Each classic application's instance of this library sets both from PBGetFCBInfo on the
 * application's resource file (CurApRefNum, $900). The Blue Box's own instance has no application file:
 * the call fails or CurApRefNum is 0, and nothing is written.
 * --------------------------------------------------------------------------------------------------- */
enum { kSFSaveDisk = 0x214, kCurDirStore = 0x398, kCurApRefNum = 0x900,
       kFCBPBSize = 64, kIORefNum = 24, kIOFCBVRefNum = 52, kIOFCBParID = 58 };
extern int16_t PBGetFCBInfoSync(void *paramBlock);

static void InstallStandardFileFolder(void)
{
    int16_t refNum = *(volatile int16_t *)(gLowMemoryBase + kCurApRefNum);
    if (refNum <= 0) {
        return;
    }
    uint32_t pbWords[kFCBPBSize / 4];
    for (int i = 0; i < kFCBPBSize / 4; i++) {     /* no memset in this freestanding library */
        ((volatile uint32_t *)pbWords)[i] = 0;
    }
    uint8_t *pb = (uint8_t *)pbWords;
    pb[kIORefNum] = (uint8_t)((uint16_t)refNum >> 8);
    pb[kIORefNum + 1] = (uint8_t)refNum;
    if (PBGetFCBInfoSync(pb) != 0) {
        return;
    }
    int16_t vRefNum = (int16_t)((pb[kIOFCBVRefNum] << 8) | pb[kIOFCBVRefNum + 1]);
    uint32_t parID = ((uint32_t)pb[kIOFCBParID] << 24) | ((uint32_t)pb[kIOFCBParID + 1] << 16) |
                     ((uint32_t)pb[kIOFCBParID + 2] << 8) | pb[kIOFCBParID + 3];
    if (vRefNum >= 0 || parID == 0) {
        return;
    }
    *(volatile int16_t *)(gLowMemoryBase + kSFSaveDisk) = (int16_t)-vRefNum;
    *(volatile uint32_t *)(gLowMemoryBase + kCurDirStore) = parID;
}

/* ---------------------------------------------------------------------------------------------------
 * Resource Manager refNums in 68K File Manager calls (owner decision 2026-12-06: option 1, Blue Box
 * read-only shim).
 *
 * On System 7.5.5 the refNum that OpenResFile/CurResFile return is an ordinary file control block refNum,
 * so a program may pass it to _GetEOF, _GetFPos, _SetFPos and _Read. ResEdit does: it opens a file with
 * OpenResFile and calls _GetEOF on the refNum it got (trace, run 20261206_234056: _eOpenResFile returns
 * 0x000B, PBGetEOFSync(0x000B) = -51, then CloseResFile(0x000B)) and reports "Error getting/setting end
 * of file. [-51]". In D11E4 resource forks belong to CoreResources and have no file control block, so
 * Files rejects such a refNum with rfNumErr (-51).
 *
 * Where the file is found: Files and Resources have one data instance per classic application, and a
 * 68K trap runs in the current application's instances. This library's native code runs in the instance
 * that installed the stubs, whose Resources does not know the application's files (run 20261207_002330:
 * ResEdit's OpenResFile ran with Resources r2 = 039F0CC0, a native PBGetFCBInfo from here reached
 * Resources r2 = 0144ACC0 and RsrcFile_FindByRefNum(0x000B) returned -193). So the 68K stub itself issues
 * _GetFCBInfo (MOVEQ #8,D0; _HFSDispatch) for the refNum, in the application's context, and passes the
 * result to the native routine. (Stubs on the Resource Manager's open traps, to record files when they are
 * opened, break D11E4 even when they only jump on to D11E4's routine: builds p45-p48.)
 *
 * Each of the four traps gets a 68K stub that calls D11E4's own routine first. Only when that returns
 * rfNumErr on a synchronous call (trap word in D1 without the async bit) does the stub look the refNum up
 * and hand its result to the native routine here. If the lookup found a resource fork, the native routine
 * opens the same resource fork read-only (fsRdPerm), performs the one operation there and closes it
 * again, so no file stays open across calls. The file mark of each such refNum is kept here (16 slots,
 * keyed by kernel process, refNum and file), starting at 0. Writes (_Write, _SetEOF) on these refNums
 * still fail, and native programs are untouched. D10 is not covered.
 *     move.l  a0,-(sp)            2F08
 *     move.w  d1,-(sp)            3F01
 *     jsr     <D11E4 RD>          4EB9 hhhh llll
 *     move.w  (sp)+,d1            321F
 *     movea.l (sp)+,a0            205F
 *     cmpi.w  #-51,d0             0C40 FFCD
 *     bne.s   done                6642
 *     btst    #10,d1              0801 000A     (async bit of the trap word)
 *     bne.s   done                663C
 *     movem.l d1-d2/a0-a1,-(sp)   48E7 60C0     (an OS trap preserves D1, D2, A0 and A1)
 *     lea     -148(sp),sp         4FEF FF6C     (block: caller PB pointer, FCB PB [80], name [64])
 *     move.l  a0,(sp)             2E88
 *     lea     4(sp),a0            41EF 0004
 *     moveq   #19,d2              7413
 *     movea.l a0,a1               2248
 * clear:
 *     clr.l   (a1)+               4299
 *     dbra    d2,clear            51CA FFFC
 *     lea     80(a0),a1           43E8 0050
 *     move.l  a1,18(a0)           2149 0012     (ioNamePtr)
 *     movea.l (sp),a1             2257
 *     move.w  24(a1),24(a0)       3169 0018 0018 (ioRefNum; ioFCBIndx and ioVRefNum stay 0)
 *     moveq   #8,d0               7008
 *     _HFSDispatch                A260          (PBGetFCBInfoSync)
 *     movea.l sp,a0               204F
 *     jsr     <our RD>            4EB9 hhhh llll
 *     lea     148(sp),sp          4FEF 0094
 *     movem.l (sp)+,d1-d2/a0-a1   4CDF 0306
 * done:
 *     tst.w   d0                  4A40
 *     rts                         4E75
 * --------------------------------------------------------------------------------------------------- */
extern int16_t PBHOpenRFSync(void *paramBlock);   /* Files */
extern int16_t PBGetEOFSync(void *paramBlock);    /* Files */
extern int16_t PBReadSync(void *paramBlock);      /* Devices */
extern int16_t PBCloseSync(void *paramBlock);     /* Devices */

enum {
    kResForkTraps = 4,
    kReadTrapIndex = 0x02, kGetEOFTrapIndex = 0x11, kGetFPosTrapIndex = 0x18, kSetFPosTrapIndex = 0x44,
    kRfNumErr = -51, kEofErr = -39, kPosErr = -40,
    kIOResult = 16, kIONamePtr = 18, kIOVRefNum = 22, kIOPermssn = 27, kIOMisc = 28, kIOBuffer = 32,
    kIOReqCount = 36, kIOActCount = 40, kIOPosMode = 44, kIOPosOffset = 46, kIODirID = 48,
    kIOFCBFlags = 36, kFCBResourceFork = 0x0200,
    kHPBSize = 108, kFsRdPerm = 1,
    kFsAtMark = 0, kFsFromStart = 1, kFsFromLEOF = 2, kFsFromMark = 3,
    kResForkMarkSlots = 16, kResForkNameSize = 64,
    kResForkBlockFCB = 4, kResForkBlockName = 84,          /* offsets in the stub's stack block */
    /* kRegisterBased; 4-byte result in D0; one 4-byte parameter in A0 (MixedMode.h encoding) */
    kProcInfoRegA0ToD0 = 2 | (3 << 4) | (0 << 6) | (3 << 11) | (4 << 13),
    kResForkStubWords = 45, kResForkTheirs = 3, kResForkOurs = 37
};

static uint32_t Get32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static int16_t Get16(const uint8_t *p) { return (int16_t)((p[0] << 8) | p[1]); }
static void Put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void Put16(uint8_t *p, int16_t v) { p[0] = (uint8_t)((uint16_t)v >> 8); p[1] = (uint8_t)v; }
static void ZeroBytes(uint8_t *p, unsigned n) { for (unsigned i = 0; i < n; i++) { ((volatile uint8_t *)p)[i] = 0; } }

static struct {
    uint32_t process;
    int16_t refNum, vRefNum;
    uint32_t parID, mark;
    uint8_t name[kResForkNameSize];
} gResForkMarks[kResForkMarkSlots];
static uint32_t gResForkNext;

static int NamesEqual(const uint8_t *a, const uint8_t *b)
{
    for (unsigned k = 0; k <= a[0]; k++) {
        if (a[k] != b[k]) {
            return 0;
        }
    }
    return 1;
}

/* The mark of (refNum, file); a new entry starts at 0. */
static uint32_t *ResForkMark(int16_t refNum, const uint8_t *name, int16_t vRefNum, uint32_t parID)
{
    const uint32_t process = CurrentKernelProcessID();
    for (unsigned i = 0; i < kResForkMarkSlots; i++) {
        if (gResForkMarks[i].process == process && gResForkMarks[i].refNum == refNum &&
            gResForkMarks[i].vRefNum == vRefNum && gResForkMarks[i].parID == parID &&
            NamesEqual(name, gResForkMarks[i].name)) {
            return &gResForkMarks[i].mark;
        }
    }
    unsigned slot = gResForkNext++ % kResForkMarkSlots;
    gResForkMarks[slot].process = process;
    gResForkMarks[slot].refNum = refNum;
    gResForkMarks[slot].vRefNum = vRefNum;
    gResForkMarks[slot].parID = parID;
    gResForkMarks[slot].mark = 0;
    for (unsigned k = 0; k <= name[0]; k++) {
        gResForkMarks[slot].name[k] = name[k];
    }
    return &gResForkMarks[slot].mark;
}

/* Serve one call (trap index) on a Resource Manager refNum through a read-only path to the same fork.
 * block: the 68K stub's stack block (caller's PB pointer, then the PBGetFCBInfo result and its name). */
static int32_t ResForkIO(uint8_t *block, unsigned trap)
{
    uint8_t *callerPB = (uint8_t *)(uintptr_t)Get32(block);
    const uint8_t *fcb = block + kResForkBlockFCB;
    uint8_t name[kResForkNameSize];
    for (unsigned k = 0; k < kResForkNameSize; k++) {
        name[k] = block[kResForkBlockName + k];
    }
    const int16_t vRefNum = Get16(fcb + kIOFCBVRefNum);
    const uint32_t parID = Get32(fcb + kIOFCBParID);
    if (Get16(fcb + kIOResult) != 0 || (Get16(fcb + kIOFCBFlags) & kFCBResourceFork) == 0 ||
        name[0] == 0 || name[0] >= kResForkNameSize || vRefNum >= 0 || parID == 0) {
        return kRfNumErr;               /* not a resource fork we can find: the original result stands */
    }
    uint32_t *mark = ResForkMark(Get16(callerPB + kIORefNum), name, vRefNum, parID);
    uint32_t pbWords[kHPBSize / 4];
    uint8_t *pb = (uint8_t *)pbWords;
    ZeroBytes(pb, kHPBSize);
    Put32(pb + kIONamePtr, (uint32_t)(uintptr_t)name);
    Put16(pb + kIOVRefNum, vRefNum);
    pb[kIOPermssn] = kFsRdPerm;
    Put32(pb + kIODirID, parID);
    if (PBHOpenRFSync(pb) != 0) {
        return kRfNumErr;
    }
    const int16_t path = Get16(pb + kIORefNum);
    ZeroBytes(pb, kHPBSize);
    Put16(pb + kIORefNum, path);
    int16_t err = PBGetEOFSync(pb);
    const uint32_t eof = Get32(pb + kIOMisc);
    if (err == 0) {
        const uint16_t posMode = (uint16_t)Get16(callerPB + kIOPosMode);
        const int32_t offset = (int32_t)Get32(callerPB + kIOPosOffset);
        int32_t base = 0;
        switch (posMode & 3u) {
        case kFsAtMark:    base = (int32_t)*mark; break;
        case kFsFromStart: base = 0; break;
        case kFsFromLEOF:  base = (int32_t)eof; break;
        default:           base = (int32_t)*mark; break;   /* kFsFromMark */
        }
        const int32_t position = (posMode & 3u) == kFsAtMark ? base : base + offset;
        if (trap == kGetEOFTrapIndex) {
            Put32(callerPB + kIOMisc, eof);
        } else if (trap == kGetFPosTrapIndex) {
            Put32(callerPB + kIOPosOffset, *mark);   /* Inside Macintosh: Files, PBGetFPos */
            Put16(callerPB + kIOPosMode, 0);
            Put32(callerPB + kIOReqCount, 0);
            Put32(callerPB + kIOActCount, 0);
        } else if (position < 0) {
            err = kPosErr;                              /* mark unchanged */
            if (trap == kReadTrapIndex) {
                Put32(callerPB + kIOActCount, 0);
            }
        } else if (trap == kSetFPosTrapIndex) {
            if ((uint32_t)position > eof) {
                *mark = eof;
                err = kEofErr;
            } else {
                *mark = (uint32_t)position;
            }
            Put32(callerPB + kIOPosOffset, *mark);
        } else {                                        /* _Read: newline-mode bits pass through */
            ZeroBytes(pb, kHPBSize);
            Put16(pb + kIORefNum, path);
            Put32(pb + kIOBuffer, Get32(callerPB + kIOBuffer));
            Put32(pb + kIOReqCount, Get32(callerPB + kIOReqCount));
            Put16(pb + kIOPosMode, (int16_t)((posMode & ~3u) | kFsFromStart));
            Put32(pb + kIOPosOffset, (uint32_t)position);
            err = PBReadSync(pb);
            const uint32_t actual = Get32(pb + kIOActCount);
            *mark = (uint32_t)position + actual;
            Put32(callerPB + kIOActCount, actual);
            Put32(callerPB + kIOPosOffset, *mark);
        }
    }
    ZeroBytes(pb, kHPBSize);
    Put16(pb + kIORefNum, path);
    (void)PBCloseSync(pb);
    Put16(callerPB + kIOResult, err);
    return err;
}

int32_t BlueBox68K_ResForkRead(uint8_t *block)    { return ResForkIO(block, kReadTrapIndex); }
int32_t BlueBox68K_ResForkGetEOF(uint8_t *block)  { return ResForkIO(block, kGetEOFTrapIndex); }
int32_t BlueBox68K_ResForkGetFPos(uint8_t *block) { return ResForkIO(block, kGetFPosTrapIndex); }
int32_t BlueBox68K_ResForkSetFPos(uint8_t *block) { return ResForkIO(block, kSetFPosTrapIndex); }

#define RESFORK_RD(fn, trap) { kMixedModeMagic, kRoutineDescriptorVersion, 0, 0, 0, 0, 0, \
                 { { kProcInfoRegA0ToD0, 0, kPowerPCISA, kUseNativeISA, (void (*)(void))(fn), 0xA000 | (trap), 0 } } }

static RoutineDescriptor gResForkDescriptors[kResForkTraps] = {
    RESFORK_RD(BlueBox68K_ResForkRead, kReadTrapIndex),
    RESFORK_RD(BlueBox68K_ResForkGetEOF, kGetEOFTrapIndex),
    RESFORK_RD(BlueBox68K_ResForkGetFPos, kGetFPosTrapIndex),
    RESFORK_RD(BlueBox68K_ResForkSetFPos, kSetFPosTrapIndex),
};
static const uint8_t kResForkTrapIndex[kResForkTraps] = {
    kReadTrapIndex, kGetEOFTrapIndex, kGetFPosTrapIndex, kSetFPosTrapIndex
};
static uint16_t gResForkStubs[kResForkTraps][kResForkStubWords] = {
#define RESFORK_STUB { 0x2F08, 0x3F01, 0x4EB9, 0, 0, 0x321F, 0x205F, 0x0C40, 0xFFCD, 0x6642, \
                       0x0801, 0x000A, 0x663C, 0x48E7, 0x60C0, 0x4FEF, 0xFF6C, 0x2E88, 0x41EF, 0x0004, \
                       0x7413, 0x2248, 0x4299, 0x51CA, 0xFFFC, 0x43E8, 0x0050, 0x2149, 0x0012, 0x2257, \
                       0x3169, 0x0018, 0x0018, 0x7008, 0xA260, 0x204F, 0x4EB9, 0, 0, 0x4FEF, \
                       0x0094, 0x4CDF, 0x0306, 0x4A40, 0x4E75 }
    RESFORK_STUB, RESFORK_STUB, RESFORK_STUB, RESFORK_STUB
#undef RESFORK_STUB
};

static void InstallResourceRefNumIO(void)
{
    void **osTable = GetTrapTableBase(0);
    if (osTable == 0) {
        return;
    }
    for (unsigned i = 0; i < kResForkTraps; i++) {
        void *original = osTable[kResForkTrapIndex[i]];
        if (original == 0 || original == (void *)gResForkStubs[i] || ((uintptr_t)original & 1u) != 0 ||
            *(volatile uint16_t *)original != kMixedModeMagic) {
            continue;                   /* already installed (a later instance) or not D11E4's descriptor */
        }
        uint32_t theirs = (uint32_t)(uintptr_t)original;
        uint32_t ours = (uint32_t)(uintptr_t)&gResForkDescriptors[i];
        gResForkStubs[i][kResForkTheirs] = (uint16_t)(theirs >> 16);
        gResForkStubs[i][kResForkTheirs + 1] = (uint16_t)theirs;
        gResForkStubs[i][kResForkOurs] = (uint16_t)(ours >> 16);
        gResForkStubs[i][kResForkOurs + 1] = (uint16_t)ours;
        osTable[kResForkTrapIndex[i]] = (void *)gResForkStubs[i];
    }
}

/* Diagnostic export: the four 68K stubs (_Read, _GetEOF, _GetFPos, _SetFPos). */
void *BlueBox68K_GetResForkStubs(void)
{
    return gResForkStubs;
}

/* Diagnostic export: the FixMath descriptors (Fix2X, X2Fix, Frac2X, X2Frac). */
RoutineDescriptor *BlueBox68K_GetFixMathDescriptors(void)
{
    return gFixMathDescriptors;
}

/* ---------------------------------------------------------------------------------------------------
 * D13 (owner-approved 2026-12-02): QuickDraw GX cleanup when a classic application quits.
 *
 * GXCoreGraphics, GXMemory and Printing keep their data per Copland process. Every classic application
 * runs in the one Blue Box process, so they all share one GX instance that is never terminated between
 * applications. Nothing in D11E4 disposes a quitting application's GX graphics clients, so a client and
 * its heap stay on GX's global lists (agClientList, GXMemory's heap chain) after the application's
 * memory is gone, and the next NewHeap walks into them (ClarisWorks' second launch: unmapped access in
 * GXMemory:NewHeap). GXNewGraphicsClient records the creating process's serial number in the client at
 * +0x1C; GXDisposeGraphicsClient unlinks the client and disposes its heap.
 *
 * tools/image-analysis/b2s_golden_patcher.py gives Processes one zero-filled data word (the "cleanup
 * hook", at r2 + kExitHookTocDisp) and makes _eExitToShell call through it, if non-zero, before it
 * does anything else, in the quitting application's own context. This init routine (Blue Box only)
 * stores BlueBox68K_ExitToShellCleanup's transition vector there. Native processes keep a zero hook.
 * --------------------------------------------------------------------------------------------------- */
typedef uint32_t ConnectionID;
extern int32_t GetSharedLibrary(const uint8_t *libName, uint32_t archType, uint32_t loadFlags,
                                ConnectionID *connID, void **mainAddr, uint8_t *errName);   /* CodeFragments */
/* errName is passed as nil: nothing here uses the failing library's name.  (2026-12-02: a nil errName
 * was first tried against the Lemmings-quit "textObjectListH != 0" / MoreTypes.cp:1704 asserts; it did
 * not change them -- their backtraces are the Finder's 'obit' AlertErr path, not this code.) */
extern int32_t FindSymbol(ConnectionID connID, const uint8_t *symName, void **symAddr,
                          uint8_t *symClass);                                               /* CodeFragments */

enum {
    kPowerPCCFragArch = 0x70777063,     /* 'pwpc' */
    kReferenceCFrag = 1,                /* use the existing connection (kLoadLib in older headers) */
    kExitHookTocDisp = 0x24C4,          /* Processes data+0x262C - TOC data+0x168 (patcher asserts it) */
    kClientPSNOffset = 0x1C             /* GXNewGraphicsClient: creator's ProcessSerialNumber */
};

void BlueBox68K_ExitToShellCleanup(void);
static void (*volatile gExitCleanupTVector)(void) = BlueBox68K_ExitToShellCleanup;   /* data word: CFM transition vector */

static const void *gGetCurrentProcess;      /* Processes:GetCurrentProcess transition vector */

/* Call a CFM transition vector from this SysV-compiled code with one argument: a 64-byte Apple frame
 * (linkage area + parameter area the callee may use), caller TOC saved at 20(r1). */
static int32_t CallTVector1(const void *tvector, uint32_t arg)
{
    register uint32_t r3 __asm__("r3") = arg;
    register const void *r12 __asm__("r12") = tvector;
    __asm__ volatile("stwu 1,-64(1)\n\t"
                     "stw 2,20(1)\n\t"
                     "lwz 0,0(12)\n\t"
                     "lwz 2,4(12)\n\t"
                     "mtctr 0\n\t"
                     "bctrl\n\t"
                     "lwz 2,20(1)\n\t"
                     "addi 1,1,64"
                     : "+r"(r3), "+r"(r12)
                     :
                     : "r0", "r4", "r5", "r6", "r7", "r8", "r9", "r10", "r11", "ctr", "lr",
                       "cr0", "cr1", "cr5", "cr6", "cr7", "xer", "memory");
    return (int32_t)r3;
}

static const void *LookUp(ConnectionID conn, const uint8_t *name)
{
    void *addr = 0;
    uint8_t cls = 0;
    return (int16_t)FindSymbol(conn, name, &addr, &cls) == 0 ? addr : 0;
}

static void InstallExitToShellCleanup(void)
{
    static const uint8_t kProcesses[] = "\x09" "Processes";
    static const uint8_t kExitToShell[] = "\x0B" "ExitToShell";
    static const uint8_t kGetCurrentProcess[] = "\x11" "GetCurrentProcess";
    ConnectionID conn = 0;
    void *mainAddr = 0;
    if ((int16_t)GetSharedLibrary(kProcesses, kPowerPCCFragArch, kReferenceCFrag, &conn, &mainAddr, 0) != 0) {
        return;
    }
    const uint32_t *exitTV = LookUp(conn, kExitToShell);
    gGetCurrentProcess = LookUp(conn, kGetCurrentProcess);
    if (exitTV == 0 || gGetCurrentProcess == 0) {
        return;
    }
    /* Only a Processes patched by the image builder: entry "b stub", stub word 3 "lwz r12,disp(r2)". */
    const uint32_t *entry = (const uint32_t *)(uintptr_t)exitTV[0];
    if ((entry[0] & 0xFC000003u) != 0x48000000u) {
        return;
    }
    int32_t off = (int32_t)(entry[0] & 0x03FFFFFCu);
    if (off & 0x02000000) {
        off -= 0x04000000;
    }
    const uint32_t *stub = (const uint32_t *)((uintptr_t)entry + off);
    if (stub[3] != (0x81820000u | kExitHookTocDisp)) {
        return;
    }
    volatile uint32_t *hook = (volatile uint32_t *)(uintptr_t)(exitTV[1] + kExitHookTocDisp);
    if (*hook == 0) {
        *hook = (uint32_t)(uintptr_t)gExitCleanupTVector;
    }
}

/* Called by Processes:_eExitToShell (through the hook) in the quitting application's context. */
void BlueBox68K_ExitToShellCleanup(void)
{
    MarkReleasedStackForWindows();   /* FBB-11: before any Windows walk of the quitting application */
    LeaveDeadStackPort();     /* FBB-11 addendum: the current port may lie in that stack too */
    HideApplicationLayer();   /* FBB-6: before GX is cleaned up, while the application's A5 is valid */
    DisposeProcessGXClients();
    ForgetProcessWindows();   /* the process's cached Windows lookups (see CallWindows1) */
}

/* Dispose every GX graphics client that the current (quitting or faulting) process created. Called from
 * ExitToShell's hook and from the 68K exception exit (FBB-6, owner 2026-12-05: an application that dies
 * skips ExitToShell, and its client was left on agClientList). GX is looked up through CFM; it is part of
 * the Blue Box process, so this only references the existing connection. */
static void DisposeProcessGXClients(void)
{
    static const uint8_t kGX[] = "\x0E" "GXCoreGraphics";
    static const uint8_t kClientList[] = "\x0C" "agClientList";
    static const uint8_t kDispose[] = "\x17" "GXDisposeGraphicsClient";
    ConnectionID conn = 0;
    void *mainAddr = 0;
    uint32_t psn[2] = { 0, 0 };
    if (gGetCurrentProcess == 0 || (int16_t)CallTVector1(gGetCurrentProcess, (uint32_t)(uintptr_t)psn) != 0) {
        return;
    }
    if ((int16_t)GetSharedLibrary(kGX, kPowerPCCFragArch, kReferenceCFrag, &conn, &mainAddr, 0) != 0) {
        return;
    }
    uint32_t *const *clientList = LookUp(conn, kClientList);
    const void *dispose = LookUp(conn, kDispose);
    if (clientList == 0 || dispose == 0) {
        return;
    }
    uint32_t *client = *clientList;
    while (client != 0) {
        uint32_t *next = (uint32_t *)(uintptr_t)client[0];
        const uint32_t *owner = (const uint32_t *)((uintptr_t)client + kClientPSNOffset);
        if (owner[0] == psn[0] && owner[1] == psn[1]) {
            CallTVector1(dispose, (uint32_t)(uintptr_t)client);
        }
        client = next;
    }
}

/* ---------------------------------------------------------------------------------------------------
 * D4 (owner-approved 2026-12-03): what a NIL handle or NIL pointer reads.
 *
 * Classic programs routinely read through NIL: *h with h == NIL reads the long at $0000, and a NIL Rect
 * pointer reads $0000-$0007. On System 7.5.5 (PPC reference, VERIFIED by GestaltProbe 1.3) $0000 and
 * $0004 both hold FFC10000, a ROM address (the 68K Quadra has 40810000 in both), so **NIL reads ROM (the
 * word there is 0x0202) and a NIL Rect is empty with zero size. On Copland, LowMem's InitLowMemForSys puts
 * PowerPC traps there instead (7C631A78 = xor r3,r3,r3; 7F810808 = tw), and NIL writes in D11E4 code then
 * changed them. MacDraw Pro dereferences a NIL record handle at start-up, and its MDEFs copy the menuRect
 * that the Menu Manager passes as NIL with mSizeMsg; with $0000 != $0004 that Rect was 25,000+ pixels wide
 * ("the document size cannot be expanded"). $0000 and $0004 now both point at this block: its first word
 * matches the ROM word, the rest is zero, and stray writes through a NIL handle land here rather than in
 * low memory. Jumping to address 0 still traps: the pointer's top six bits are zero, which is not a valid
 * PowerPC opcode. (The patcher stops the D11E4 code that wrote through NIL onto $0000/$0004: TextCommon,
 * Menus, AppleEventsLib and PatchesServer.)
 * --------------------------------------------------------------------------------------------------- */
enum { kLowMemNilTrap = 0x7C631A78u };   /* LowMem:InitLowMemForSys: xor r3,r3,r3 */
static uint16_t gNilTarget[2048] = { 0x0202 };

/* CFM gives every classic application its own instance of this library, and its init runs in each; low
 * memory is shared. Only the first instance -- the Blue Box's own, which lives as long as the Blue Box --
 * installs the block: later ones find $0000 no longer holding LowMem's value (or a high-half-cleared
 * copy of it) and leave it alone. */
static void InstallNilTarget(void)
{
    volatile uint32_t *nil = (volatile uint32_t *)(gLowMemoryBase + 0);
    if (*nil == kLowMemNilTrap || (*nil & 0xFFFF0000u) == 0) {
        nil[0] = (uint32_t)(uintptr_t)gNilTarget;
        nil[1] = (uint32_t)(uintptr_t)gNilTarget;   /* $0004 = $0000, as in ROM: a NIL Rect has zero size */
    }
}

/* ---------------------------------------------------------------------------------------------------
 * D3 remainder, HyperCard 2.3 'WILD' crash (owner-approved 2026-12-03: mirror the trap tables into low
 * memory and keep them in sync on SetTrapAddress; do not relocate dispatch).
 *
 * HyperCard's PowerPC glue reads the classic trap tables directly (lwz r3,0xEA4(0) = Toolbox entry 0x29,
 * then CallUniversalProc). On System 7.5.5 the Toolbox table is at $0E00 (1,024 entries) and the OS table
 * at $0400 (256); on D11E4 both areas hold LowMem's 0xFFFFFFFF fill, because the 68K emulator dispatches
 * through TrapTable's gToolboxTrapTable/gOSTrapTable (GetTrapTableBase(1)/(0)). The first instance copies
 * both tables into low memory and re-copies them whenever NormalizedSetTrapAddress returns: the patcher
 * gives RuntimeBundle:Patches a hook word (at its TOC + kTrapHookTocDisp, process-wide data) that
 * NormalizedSetTrapAddress's epilogue calls if non-zero. Only slots that held the 0xFFFFFFFF fill at the
 * first copy are written (gMirrorSlots), so any low-memory global D11E4 keeps inside those areas is left
 * alone. The low-memory copy is read-only for dispatch: a program that writes $0E00 directly does not
 * patch anything (on 7.5.5 it would).
 *
 * What a slot holds (owner decision 2026-12-04, "68K trap stubs"): D11E4's table entries are index-form
 * routine descriptors that only the 68K trap dispatcher resolves, so a native CallUniversalProc on a raw
 * entry faults (HyperCard, run 20261203_195903). On 7.5.5 the slots hold 68K code. So a slot whose entry is
 * a descriptor ($AAFE) points at a 68K stub that executes the trap itself: for Toolbox trap n the auto-pop
 * trap word $AC00|n (the dispatcher drops the stub's return address, so the routine returns straight to
 * the caller, as if the caller had jumped to the routine); for OS trap n, "_Trap $A000|n; RTS". Every entry
 * equal to the Toolbox $9F (_Unimplemented) entry points at the $9F stub, so programs that compare slots
 * with _Unimplemented's still see "not implemented". An entry that is 68K code (a SetTrapAddress patch)
 * is copied as it is.
 * --------------------------------------------------------------------------------------------------- */
enum {
    kToolboxTableLowMem = 0x0E00,
    kToolboxTableCount = 1024,
    kOSTableLowMem = 0x0400,
    kOSTableCount = 256,
    kNSetTrapAddressEntry = 0x180C,     /* Patches code: _eNSetTrapAddress */
    kSetTrapEpilogue = 0x13D8,          /* Patches code: NormalizedSetTrapAddress epilogue (b stub) */
    kTrapHookTocDisp = 0x0C70           /* Patches data+0xD24 - TOC data+0xB4 (patcher asserts it) */
};

void BlueBox68K_TrapTableChanged(void);
static void (*volatile gTrapTableChangedTVector)(void) = BlueBox68K_TrapTableChanged;
static uint32_t gMirrorSlots[(kToolboxTableCount + kOSTableCount) / 32];   /* 1 = mirrored slot */
static int gMirrorOwner;
enum { kUnimplementedTrap = 0x9F, kAutoPopToolTrap = 0xAC00, kOSTrap = 0xA000, kRTS = 0x4E75 };
static uint16_t gToolboxTrapStubs[kToolboxTableCount] = { 1 };   /* $AC00|n; data, filled at init */
static uint16_t gOSTrapStubs[kOSTableCount][2] = { { 1 } };        /* $A000|n, RTS */

/* The value a 7.5.5 program expects in a slot: 68K code it can jump to or pass to CallUniversalProc. */
static uint32_t MirrorValue(uint32_t entry, uint32_t unimplemented, const uint16_t *stub, const uint16_t *unimplementedStub)
{
    if (entry == unimplemented) {
        return (uint32_t)(uintptr_t)unimplementedStub;
    }
    if (entry != 0 && (entry & 1u) == 0 && *(const volatile uint16_t *)(uintptr_t)entry == kMixedModeMagic) {
        return (uint32_t)(uintptr_t)stub;
    }
    return entry;                       /* 68K code: a SetTrapAddress patch */
}

static void CopyTrapTables(void)
{
    void **tables[2] = { GetTrapTableBase(1), GetTrapTableBase(0) };
    const uintptr_t lowMem[2] = { kToolboxTableLowMem, kOSTableLowMem };
    const uint32_t count[2] = { kToolboxTableCount, kOSTableCount };
    if (tables[0] == 0 || tables[1] == 0) {
        return;
    }
    const uint32_t unimplemented = (uint32_t)(uintptr_t)tables[0][kUnimplementedTrap];
    const uint16_t *unimplementedStub = &gToolboxTrapStubs[kUnimplementedTrap];
    uint32_t slot = 0;
    for (int t = 0; t < 2; t++) {
        volatile uint32_t *mirror = (volatile uint32_t *)(gLowMemoryBase + lowMem[t]);
        for (uint32_t i = 0; i < count[t]; i++, slot++) {
            if ((gMirrorSlots[slot / 32] & (1u << (slot % 32))) != 0) {
                const uint16_t *stub = t == 0 ? &gToolboxTrapStubs[i] : gOSTrapStubs[i];
                mirror[i] = MirrorValue((uint32_t)(uintptr_t)tables[t][i], unimplemented, stub, unimplementedStub);
            }
        }
    }
}

/* Called through the Patches hook after every NormalizedSetTrapAddress, in the caller's context (a
 * classic application or the Blue Box itself). */
void BlueBox68K_TrapTableChanged(void)
{
    if (gMirrorOwner) {
        CopyTrapTables();
    }
}

static void InstallTrapTableMirror(void)
{
    static const uint8_t kPatches[] = "\x07" "Patches";
    static const uint8_t kNSetTrapAddress[] = "\x0F" "NSetTrapAddress";
    ConnectionID conn = 0;
    void *mainAddr = 0;
    if (GetTrapTableBase(1) == 0 || GetTrapTableBase(0) == 0 ||
        (int16_t)GetSharedLibrary(kPatches, kPowerPCCFragArch, kReferenceCFrag, &conn, &mainAddr, 0) != 0) {
        return;
    }
    const uint32_t *setTV = LookUp(conn, kNSetTrapAddress);
    if (setTV == 0) {
        return;
    }
    /* Only a Patches changed by the image builder: epilogue "b stub", stub word 0 "lwz r12,disp(r2)". */
    const uint32_t *epilogue = (const uint32_t *)((uintptr_t)setTV[0] - kNSetTrapAddressEntry + kSetTrapEpilogue);
    if ((epilogue[0] & 0xFC000003u) != 0x48000000u) {
        return;
    }
    int32_t off = (int32_t)(epilogue[0] & 0x03FFFFFCu);
    if (off & 0x02000000) {
        off -= 0x04000000;
    }
    const uint32_t *stub = (const uint32_t *)((uintptr_t)epilogue + off);
    if (stub[0] != (0x81820000u | kTrapHookTocDisp)) {
        return;
    }
    volatile uint32_t *hook = (volatile uint32_t *)(uintptr_t)(setTV[1] + kTrapHookTocDisp);
    if (*hook != 0) {
        return;                         /* a later instance: the Blue Box's own instance keeps the mirror */
    }
    const uintptr_t lowMem[2] = { kToolboxTableLowMem, kOSTableLowMem };
    const uint32_t count[2] = { kToolboxTableCount, kOSTableCount };
    uint32_t slot = 0;
    for (int t = 0; t < 2; t++) {
        volatile const uint32_t *mirror = (volatile const uint32_t *)(gLowMemoryBase + lowMem[t]);
        for (uint32_t i = 0; i < count[t]; i++, slot++) {
            if (mirror[i] == 0xFFFFFFFFu) {
                gMirrorSlots[slot / 32] |= 1u << (slot % 32);
            }
        }
    }
    for (uint32_t i = 0; i < kToolboxTableCount; i++) {
        gToolboxTrapStubs[i] = (uint16_t)(kAutoPopToolTrap | i);
    }
    for (uint32_t i = 0; i < kOSTableCount; i++) {
        gOSTrapStubs[i][0] = (uint16_t)(kOSTrap | i);
        gOSTrapStubs[i][1] = kRTS;
    }
    gMirrorOwner = 1;
    CopyTrapTables();
    *hook = (uint32_t)(uintptr_t)gTrapTableChangedTVector;
}

/* Diagnostic export: the mirrored-slot mask (Toolbox entries 0-1023, then OS entries 0-255). */
uint32_t *BlueBox68K_GetTrapMirrorSlots(void)
{
    return gMirrorSlots;
}

/* ---------------------------------------------------------------------------------------------------
 * Classic dialog keyboard focus (owner decision 2026-12-04: "7.5.5 rules for classic apps").
 *
 * Copland's Dialogs decides keyboard selectability per item by asking the item's SOM object
 * (IsKeyboardSelectableItem), so buttons and other controls take the focus. A classic dialog then
 * starts with the focus on its first keyboard-selectable item instead of its first editText item (no
 * initial caret, e.g. MacDraw Pro's registration dialog), and Tab or typed keys move a button focus.
 * On 7.5.5 only editText items take the keyboard focus.
 *
 * tools/image-analysis/b2s_golden_patcher.py gives Dialogs one zero-filled data word (r2 +
 * kDialogFocusTocDisp) and makes IsKeyboardSelectableItem, when that word is non-zero, apply the 7.5.5
 * rule to the classic item types (editText yes; controls, statText, iconItem, picItem no) and keep the
 * SOM answer for every other type, so Copland's native Standard File, which runs inside the classic
 * application, can still focus its own file list. Dialogs' data is per process; this routine (Blue Box
 * only) sets the word in the Blue Box's instance, so native applications keep Copland's behaviour.
 * --------------------------------------------------------------------------------------------------- */
enum {
    kDialogFocusTocDisp = 0x3000,       /* Dialogs data+0x33F4 - TOC data+0x3F4 (patcher asserts it) */
    kGetDialogItemTypeEntry = 0x350,    /* Dialogs code offset of _eGetDialogItemType (exported TVector) */
    kKeyboardSelectableSite = 0xA68     /* Dialogs code offset of the patched IsKeyboardSelectableItem word */
};

static void InstallClassicDialogFocus(void)
{
    static const uint8_t kDialogs[] = "\x07" "Dialogs";
    static const uint8_t kGetDialogItemType[] = "\x11" "GetDialogItemType";
    ConnectionID conn = 0;
    void *mainAddr = 0;
    if ((int16_t)GetSharedLibrary(kDialogs, kPowerPCCFragArch, kReferenceCFrag, &conn, &mainAddr, 0) != 0) {
        return;
    }
    const uint32_t *typeTV = LookUp(conn, kGetDialogItemType);
    if (typeTV == 0) {
        return;
    }
    /* Only a Dialogs patched by the image builder: site "b stub", stub word 0 "lwz r12,disp(r2)". */
    const uint32_t *site = (const uint32_t *)((uintptr_t)typeTV[0] - kGetDialogItemTypeEntry + kKeyboardSelectableSite);
    if ((site[0] & 0xFC000003u) != 0x48000000u) {
        return;
    }
    int32_t off = (int32_t)(site[0] & 0x03FFFFFCu);
    if (off & 0x02000000) {
        off -= 0x04000000;
    }
    const uint32_t *stub = (const uint32_t *)((uintptr_t)site + off);
    if (stub[0] != (0x81820000u | kDialogFocusTocDisp)) {
        return;
    }
    *(volatile uint32_t *)(uintptr_t)(typeTV[1] + kDialogFocusTocDisp) = 1;
}

/* ===================================================================================================
 * FBB-4 (owner 2026-12-04: "R1 front end"): _LayerDispatch (0xA829) selectors 3 and 6.
 *
 * D11E4's trap table has 19 selector records for _LayerDispatch (selector in D0: -8..-1, 0-7, 10, 11, 13,
 * 21). Only selector 2 (IsLayer, WindowsDIL) is wired; every other record is a placeholder (procInfo 6,
 * library 1, entry 0), and calling one ends in "Mixed Mode fatal error: bad calling convention" and a
 * SysError -2526 loop for the whole Blue Box. HyperCard 2.3 calls, at start-up and afterwards:
 *     selector 3  FUNCTION GetCurLayer: LayerPtr                          procInfo 0xF8
 *     selector 6  FUNCTION GetSubWindows(parent: WindowPtr): WindowPtr    procInfo 0x3F8
 * (it walks the result of selector 6 as a window list through nextWindow, +0x90). D11E4's Windows has
 * no working equivalent under those names (its GetCurLayer/SwapCurLayer are DebugAssert(false) stubs),
 * but its layer model gives both: the context's primary layer (GetContextPrimaryLayer) and a layer's
 * first window (GetLayerWindowList). This front end answers selectors 3 and 6 with them and sends
 * every other selector to D11E4's descriptor:
 *     cmpi.w  #3,d0               0C40 0003
 *     beq.s   getCurLayer         670C
 *     cmpi.w  #6,d0               0C40 0006
 *     beq.s   getSubWindows       670C
 *     jmp     <D11E4 RD>          4EF9 bbbb bbbb
 * getCurLayer:
 *     jmp     gLayerDescriptors[0] 4EF9 aaaa aaaa
 * getSubWindows:
 *     jmp     gLayerDescriptors[1] 4EF9 aaaa aaaa
 * The stub is ordinary 68K code, so the trap-table mirror (D3 remainder) puts its address at $0EA4,
 * where HyperCard's native glue calls it with CallUniversalProc(..., 0xF8 / 0x3F8, selector).
 * Windows is looked up through CFM at call time, in the calling application's context.
 * =================================================================================================== */
enum {
    kLayerDispatchTrapIndex = 0x029,    /* _LayerDispatch = 0xA829 */
    kLayerSignature = 0x4A454320,       /* 'JEC ' at +0x40 of a Windows LayerRef (GetLayerWindowList asserts) */
    kProcInfoPtrFromVoid = 3 << 4,      /* Pascal function, 4-byte result, no parameters */
    kProcInfoPtrFromPtr = (3 << 4) | (3 << 6)
};

/* Windows lookups, one per kernel process (2026-12-06, HyperCard quit delay). On D11E4 every
 * GetSharedLibrary(kReferenceCFrag) prepares a new closure for the calling process, and nothing here
 * closed it. HyperCard calls selectors 3 and 6 from its idle loop (about 85 calls/s), so it collected
 * one closure per call. At quit, ProcessInit's StartApplication calls CFragReleaseProcess, which
 * terminates them one by one (TerminateConnections -> SendHighLevelNotifications -> Frank's
 * MyCFMNotifyProc). That took about 10 s after a short session (run 20261206_144516). Closing each
 * connection after the call would cost a prepare and a terminate per call, so each process keeps one
 * connection and its transition vectors. CFM releases that connection with the process. The table
 * is keyed by kernel process ID, because which instance of this library a trap-table routine descriptor
 * reaches does not decide which process's Windows instance the call needs. A process's entry is dropped
 * when it quits (ExitToShell hook) or dies (68K exception exit). */

enum {
    kWindowsCacheSlots = 8,
    kWinPrimaryLayer = 0,               /* Windows:GetContextPrimaryLayer */
    kWinLayerWindowList,                /* Windows:GetLayerWindowList */
    kWinHideLayer,                      /* Windows:HideLayer */
    kWinRedrawAll,                      /* Windows:RedrawAll (FBB-13); optional, see WindowsRoutine */
    kWinGetWMgrPort,                    /* Windows:GetWMgrPort (FBB-11 addendum); optional too */
    kWinRoutineCount,
    kWinRequiredCount = kWinHideLayer + 1   /* the routines whose absence disables the cache */
};
static struct {
    uint32_t process;                   /* 0: free */
    const void *tv[kWinRoutineCount];
} gWindowsCache[kWindowsCacheSlots];
static uint32_t gWindowsCacheNext;

static void ForgetProcessWindows(void)
{
    uint32_t process = CurrentKernelProcessID();
    for (uint32_t i = 0; i < kWindowsCacheSlots; i++) {
        if (gWindowsCache[i].process == process) {
            gWindowsCache[i].process = 0;
        }
    }
}

/* Look the Windows routines up (once per process); CallWindows1 calls routine `which` with one argument.
 * Kept out of line: the exported glue below is entered through elf2pef's CFM thunk, whose build check rejects any
 * r1-relative access above the function's own frame, which CallTVector1's inline nested frame would look
 * like. */
__attribute__((noinline)) static const void *WindowsRoutine(int which)
{
    static const uint8_t kWindows[] = "\x07" "Windows";
    static const uint8_t kGetContextPrimaryLayer[] = "\x16" "GetContextPrimaryLayer";
    static const uint8_t kGetLayerWindowList[] = "\x12" "GetLayerWindowList";
    static const uint8_t kHideLayer[] = "\x09" "HideLayer";
    static const uint8_t kRedrawAll[] = "\x09" "RedrawAll";
    static const uint8_t kGetWMgrPort[] = "\x0B" "GetWMgrPort";
    uint32_t process = CurrentKernelProcessID();
    uint32_t slot = kWindowsCacheSlots;
    for (uint32_t i = 0; process != 0 && i < kWindowsCacheSlots; i++) {
        if (gWindowsCache[i].process == process) {
            slot = i;
            break;
        }
    }
    if (slot == kWindowsCacheSlots) {
        ConnectionID conn = 0;
        void *mainAddr = 0;
        const void *tv[kWinRoutineCount];
        int complete = 1;
        if ((int16_t)GetSharedLibrary(kWindows, kPowerPCCFragArch, kReferenceCFrag, &conn, &mainAddr, 0) != 0) {
            return 0;
        }
        for (int r = 0; r < kWinRoutineCount; r++) {
            tv[r] = LookUp(conn, r == kWinPrimaryLayer ? kGetContextPrimaryLayer
                                 : r == kWinLayerWindowList ? kGetLayerWindowList
                                 : r == kWinHideLayer ? kHideLayer
                                 : r == kWinRedrawAll ? kRedrawAll : kGetWMgrPort);
            if (r < kWinRequiredCount) {   /* a missing optional export must not disable the others */
                complete &= tv[r] != 0;
            }
        }
        if (!complete || process == 0) {
            return tv[which];                                                     /* not cached */
        }
        for (slot = 0; slot < kWindowsCacheSlots && gWindowsCache[slot].process != 0; slot++) {
        }
        if (slot == kWindowsCacheSlots) {
            slot = gWindowsCacheNext++ % kWindowsCacheSlots;
        }
        for (int r = 0; r < kWinRoutineCount; r++) {
            gWindowsCache[slot].tv[r] = tv[r];
        }
        gWindowsCache[slot].process = process;
    }
    return gWindowsCache[slot].tv[which];
}

__attribute__((noinline)) static uint32_t CallWindows1(int which, uint32_t arg)
{
    const void *tv = WindowsRoutine(which);
    return tv == 0 ? 0 : (uint32_t)CallTVector1(tv, arg);
}

/* A routine whose one parameter is a result pointer (GetPort, GetWMgrPort). */
__attribute__((noinline)) static void CallForPort(const void *tv, uint32_t *port)
{
    (void)CallTVector1(tv, (uint32_t)(uintptr_t)port);
}

void *BlueBox68K_GetCurLayer(void)
{
    return (void *)(uintptr_t)CallWindows1(kWinPrimaryLayer, 0);
}

void *BlueBox68K_GetSubWindows(void *parent)
{
    uintptr_t p = (uintptr_t)parent;
    /* Only a Windows layer (what selector 3 returns); anything else would assert in GetLayerWindowList. */
    if (p == 0 || (p & 3u) != 0 || p < 0x10000u || *(const volatile uint32_t *)(p + 0x40) != kLayerSignature) {
        return 0;
    }
    return (void *)(uintptr_t)CallWindows1(kWinLayerWindowList, (uint32_t)p);
}

#define LAYER_RD(info, fn) { kMixedModeMagic, kRoutineDescriptorVersion, 0, 0, 0, 0, 0, \
                 { { info, 0, kPowerPCISA, kUseNativeISA, (void (*)(void))(fn), 0xA829, 0 } } }

static RoutineDescriptor gLayerDescriptors[2] = {
    LAYER_RD(kProcInfoPtrFromVoid, BlueBox68K_GetCurLayer),
    LAYER_RD(kProcInfoPtrFromPtr, BlueBox68K_GetSubWindows),
};

static uint16_t gLayerDispatchStub[15] = {
    0x0C40, 0x0003, 0x670C, 0x0C40, 0x0006, 0x670C, 0x4EF9, 0, 0, 0x4EF9, 0, 0, 0x4EF9, 0, 0
};

static void InstallLayerDispatchFrontEnd(void)
{
    void **toolboxTable = GetTrapTableBase(1);
    if (toolboxTable == 0) {
        return;
    }
    void *original = toolboxTable[kLayerDispatchTrapIndex];
    if (original == 0 || original == (void *)gLayerDispatchStub || *(volatile uint16_t *)original != kMixedModeMagic) {
        return;
    }
    uint32_t theirs = (uint32_t)(uintptr_t)original;
    uint32_t getCur = (uint32_t)(uintptr_t)&gLayerDescriptors[0];
    uint32_t getSub = (uint32_t)(uintptr_t)&gLayerDescriptors[1];
    gLayerDispatchStub[7] = (uint16_t)(theirs >> 16);
    gLayerDispatchStub[8] = (uint16_t)theirs;
    gLayerDispatchStub[10] = (uint16_t)(getCur >> 16);
    gLayerDispatchStub[11] = (uint16_t)getCur;
    gLayerDispatchStub[13] = (uint16_t)(getSub >> 16);
    gLayerDispatchStub[14] = (uint16_t)getSub;
    toolboxTable[kLayerDispatchTrapIndex] = (void *)gLayerDispatchStub;
}

/* ===================================================================================================
 * FBB-6 (owner 2026-12-05: option A): hide a quitting application's windows while its A5 is still valid.
 *
 * When a classic application quits, CFM releases its context (CFragReleaseProcess ->
 * ReleaseCurrentClosures -> TerminateConnections) and runs Windows' TERM_Windows. At code +0x560 that
 * routine calls DisposeLayerRef on the context's primary layer (data TOC+0x7E0, what
 * GetContextPrimaryLayer returns). DisposeSingleLayer starts with ShowHideLayer(layer, false); if the
 * layer is still visible, the activation that follows (AdjustToNewWindowActivation -> ActivatePalette ->
 * FindIntersectingDevices -> EachWindow) reaches LocalToGlobal, which reads the QuickDraw globals
 * through the application's 68K A5. By then the A5 world is gone, and the read faults (TattleTech 2.84,
 * run 20261204_160323), followed by a CFMx and Finder fault cascade.
 *
 * ShowHideLayer does nothing when the layer already has the requested visibility (byte +0x25). So the
 * application's primary layer is hidden here, on the two ways out of a classic application that this
 * library sees -- ExitToShell (through the D13 hook) and the 68K exception exit -- while the application's
 * context, A5 included, is still intact. The activation then happens at this point, and TERM_Windows
 * later disposes a hidden layer without activating anything. To the user, the application's windows go
 * away as it quits, as on System 7.5.5. Once per process (FBB-12, 2026-12-15: was once per instance, which
 * on the exception exit meant once per boot). Windows is looked up through CFM in the quitting
 * application's context (as for FBB-4). A context without a primary layer is left alone.
 * =================================================================================================== */
static void HideApplicationLayer(void)
{
    /* Once per process, not once per instance: the ExitToShell hook runs in the application's own instance,
     * but the exception exit runs in the Blue Box's (see FirstTimeForProcess and gHiddenProcesses). */
    if (!FirstTimeForProcess(&gHiddenProcesses)) {
        return;
    }
    uintptr_t layer = (uintptr_t)CallWindows1(kWinPrimaryLayer, 0);
    if (layer == 0 || (layer & 3u) != 0 || layer < 0x10000u ||
        *(const volatile uint32_t *)(layer + 0x40) != kLayerSignature) {
        return;
    }
    (void)CallWindows1(kWinHideLayer, (uint32_t)layer);
    RepaintDeadStackWindows(layer);   /* FBB-13: after the hide, once per process (same guard) */
}

/* ===================================================================================================
 * FBB-11 (owner 2026-12-08: option B): windows whose record lies in the quitting application's stack.
 *
 * MacDraw Pro keeps its first-launch personalization DialogRecord in a 68K stack frame and calls
 * ExitToShell with the dialog still linked. Before this library's hook runs, the native ExitToShell
 * path has already reused that stack memory, so the record holds native frames: the FBB-6 hide
 * (ShowHideLayer -> SetEmptyRgn of the record's visRgn) and D11E4's own TERM_Windows (TerminateAction,
 * UnlinkWindow -> SET_NextWindowData writing record+0x90) read and write it. On System 7.5.5 the record
 * is still intact when the Window Manager closes the window.
 *
 * The image builder (install_windows_dead_stack_windows) gives Windows two zero-filled data words, a
 * [low, high) address range, and makes ShowHideLayer's hide loop, CalculateLayerAggregate,
 * TerminateAction, SET_NextWindowData and the validated GET_NextWindowData skip every window whose port
 * lies in that range. While the range is zero nothing is skipped. Here, on the two ways out of a classic
 * application (ExitToShell and the 68K exception exit), the range is set to the current task's stack:
 * the application is ending, its stack frames are released or about to be, and a record in them is no
 * longer the application's to give. Windows' data is per context, so only this application's instance
 * is marked. Nothing is written unless Windows carries the patch (a branch at ShowHideLayer's loop,
 * HideLayer + 0x1C0) and the current stack pointer lies inside the range the kernel reports.
 * =================================================================================================== */
typedef uint32_t TaskID;
typedef struct TaskInformation {      /* Kernel.h (D11E4), kTaskInformationVersion 1 */
    uint32_t name;
    uint32_t owningKernelProcess;
    uint32_t options;
    uint32_t priority;
    uint32_t taskState;
    uint32_t swiState;
    uint8_t isTerminating;
    uint8_t reserved2[3];
    uint32_t softwareInterrupts;
    uint32_t stackLimit;
    uint32_t stackSize;
    uint32_t creationTime[2];
    uint32_t cpuTime[2];
    void *reserved;
} TaskInformation;
extern TaskID CurrentTaskID(void);                                                   /* Kernel */
extern OSStatus GetTaskInformation(TaskID theTask, uint32_t version, TaskInformation *taskInfo);   /* Kernel */

enum {
    kWindowsDeadRangeTocDisp = 0x8E90,  /* Windows data+0x94D4 (zero-filled words) - TOC data+0x644 */
    kShowHideLoopFromHideLayer = 0x1C0  /* ShowHideLayer +0xBC (code +0x36AC) - HideLayer (code +0x34EC) */
};

static void MarkReleasedStackForWindows(void)
{
    const uint32_t *hideLayer = (const uint32_t *)WindowsRoutine(kWinHideLayer);
    if (hideLayer == 0) {
        return;
    }
    uint32_t loopWord = *(const volatile uint32_t *)(uintptr_t)(hideLayer[0] + kShowHideLoopFromHideLayer);
    if ((loopWord >> 26) != 18) {       /* not a branch: this Windows has no FBB-11 patch */
        return;
    }
    TaskInformation info;
    if (GetTaskInformation(CurrentTaskID(), 1, &info) != 0 || info.stackSize == 0) {
        return;
    }
    uint32_t low = info.stackLimit, high = info.stackLimit + info.stackSize;
    uint32_t sp = (uint32_t)(uintptr_t)__builtin_frame_address(0);
    if (sp < low || sp >= high || high < low) {
        return;
    }
    volatile uint32_t *range = (volatile uint32_t *)(uintptr_t)(hideLayer[1] + kWindowsDeadRangeTocDisp);
    range[0] = low;
    range[1] = high;
}

/* ===================================================================================================
 * FBB-13 (owner decision 2026-12-20: our code calls RedrawAll, Apple's Windows bytes stay untouched).
 *
 * A program that dies with a window whose record lies in its own stack (the FBB-11 case, reached here
 * through the 68K exception exit) leaves that window's pixels on the screen. ShowHideLayer's hide
 * repaints only the layer's aggregate region (layer+0x20), and CalculateLayerAggregate, patched by
 * FBB-11, no longer counts a window whose port lies in the dead range, so nothing is painted over it.
 * Its bounds cannot be recovered safely: WindowData (+0 ref, +8 port, +0xC next, +0x14 owner, +0x18
 * layer) holds no rectangle, and the port record holding the regions is the memory that is gone. So,
 * after the hide, when a window of the hidden layer is positively found to be one of the dead ones,
 * Windows' exported RedrawAll (PaintFromLayerToDesktop of the first layer over the whole desktop) is
 * called once. Hidden layers are skipped before any window is looked at (PaintWindowRangeInContext tests
 * layer+0x25), so the dead port is never touched by the repaint either.
 *
 * Detection reads only WindowData fields, which are Windows' own heap objects and outlive the program
 * until TERM_Windows: +8 (port) is compared as a value against [low, high) and never dereferenced, +0xC
 * is the next window, +0x18 the layer. The first window is *(layer + 0), and a layer with a validated
 * chain (layer+0x33 != 0) is not walked. The call is made only when Windows has the layout this was
 * written against: the FBB-11 branch (DeadStackRange), RedrawAll in the same TOC as HideLayer, its
 * transition vector 0xBC94 bytes of code after HideLayer's (RedrawAll +0xF180, HideLayer +0x34EC) and
 * its first two code words (mflr r0; stw r0,8(r1)). Any other Windows: nothing happens, silently.
 * Cost: when it fires, every visible window is redrawn once and the other programs get update events.
 * Build with -DFBB13_TRACE (scratch only, never committed) for dprintf traces.
 * =================================================================================================== */
#ifdef FBB13_TRACE
extern void dprintf(uint32_t unused, const char *format, ...);   /* Debugger */
#define FBB13_LOG(...) dprintf(0, __VA_ARGS__)
#else
#define FBB13_LOG(...) ((void)0)
#endif

enum {
    kRedrawAllFromHideLayer = 0xBC94,   /* RedrawAll +0xF180 - HideLayer +0x34EC */
    kRedrawAllWord0 = 0x7C0802A6,       /* mflr r0 */
    kRedrawAllWord1 = 0x90010008,       /* stw r0,8(r1) */
    kMaxDeadWindowWalk = 64
};

/* The range MarkReleasedStackForWindows stored in Windows, or 0 when Windows has no FBB-11 patch or the
 * range is empty. */
__attribute__((noinline)) static int DeadStackRange(uint32_t *low, uint32_t *high)
{
    const uint32_t *hideLayer = (const uint32_t *)WindowsRoutine(kWinHideLayer);
    if (hideLayer == 0) {
        return 0;
    }
    uint32_t loopWord = *(const volatile uint32_t *)(uintptr_t)(hideLayer[0] + kShowHideLoopFromHideLayer);
    if ((loopWord >> 26) != 18) {
        return 0;
    }
    const volatile uint32_t *range = (const volatile uint32_t *)(uintptr_t)(hideLayer[1] + kWindowsDeadRangeTocDisp);
    *low = range[0];
    *high = range[1];
    return *low != 0 || *high != 0;
}

__attribute__((noinline)) static void RepaintDeadStackWindows(uintptr_t layer)
{
    uint32_t low = 0, high = 0;
    if (!DeadStackRange(&low, &high) || high <= low) {
        return;
    }
    if (*(const volatile uint8_t *)(layer + 0x33) != 0) {
        return;                                   /* validated chain: not conclusive, do nothing */
    }
    uintptr_t w = *(const volatile uint32_t *)layer;
    int found = 0;
    for (int n = 0; w != 0 && n < (int)kMaxDeadWindowWalk; n++) {
        if ((w & 3u) != 0 || w < 0x10000u || *(const volatile uint32_t *)(w + 0x18) != layer) {
            break;
        }
        uint32_t port = *(const volatile uint32_t *)(w + 8);   /* a value only: never dereferenced */
        if (port >= low && port < high) {
            FBB13_LOG("FBB13 dead window %x port %x range %x..%x\n", (uint32_t)w, port, low, high);
            found = 1;
            break;
        }
        w = *(const volatile uint32_t *)(w + 0xC);
    }
    if (!found) {
        return;
    }
    const uint32_t *hideLayer = (const uint32_t *)WindowsRoutine(kWinHideLayer);
    const volatile uint32_t *redraw = (const volatile uint32_t *)WindowsRoutine(kWinRedrawAll);
    int ok = hideLayer != 0 && redraw != 0 && redraw[1] == hideLayer[1] &&
             redraw[0] - hideLayer[0] == kRedrawAllFromHideLayer &&
             ((const volatile uint32_t *)(uintptr_t)redraw[0])[0] == kRedrawAllWord0 &&
             ((const volatile uint32_t *)(uintptr_t)redraw[0])[1] == kRedrawAllWord1;
    FBB13_LOG("FBB13 layout guards %d\n", ok);
    if (!ok) {
        return;
    }
    (void)CallWindows1(kWinRedrawAll, 0);
    FBB13_LOG("FBB13 RedrawAll returned\n");
}

/* ===================================================================================================
 * FBB-11 addendum (2026-12-23): the current port can lie in the released stack too.
 *
 * MacDraw Pro's dead dialog is not only in the window list: it is also still the current port (thePort)
 * at ExitToShell. The hide below activates the next, live window (ShowHideLayer ->
 * AdjustToNewWindowActivation -> ActivatePalette -> FindIntersectingDevices -> EachWindow), and
 * LocalToGlobal there reads &thePort->portBits -- reused stack. LocalToGlobal saves its TOC pointer in
 * that memory, so the port's rowBytes can be the TOC's low half; when that has bits 15 and 14 set the
 * port looks like a colour port and QuickDraw follows a garbage handle (data access exception).
 * Otherwise LocalToGlobal only computes garbage, which nothing shows.
 *
 * So before any window walk: if thePort lies in the range MarkReleasedStackForWindows stored (the one
 * source of truth, DeadStackRange), make the Window Manager port current. GetPort and SetPort are
 * QuickDraw's own, so this reads and writes the word LocalToGlobal reads (*(*A5), qd.thePort). The
 * Window Manager port because: it exists already (nothing is allocated, unlike OpenPort, so a full heap
 * cannot make it fail), it is not the program's and TERM_Windows does not close it, INIT_Windows and
 * Windows' own drawing (GetSetWMgrPort) make it current, and it does not depend on a live window of the
 * program. Windows' routines that save and restore the current port (FBB-13's RedrawAll among them) then
 * restore this one, not the dead one. SetPort only stores the new pointer; the old port is not read.
 * A current port outside the range, or an unknown range: nothing happens.
 * =================================================================================================== */
__attribute__((noinline)) static void LeaveDeadStackPort(void)
{
    static const uint8_t kQuickdraw[] = "\x09" "Quickdraw";
    static const uint8_t kGetPort[] = "\x07" "GetPort";
    static const uint8_t kSetPort[] = "\x07" "SetPort";
    uint32_t low = 0, high = 0;
    if (!DeadStackRange(&low, &high) || high <= low) {
        return;
    }
    ConnectionID conn = 0;
    void *mainAddr = 0;
    if ((int16_t)GetSharedLibrary(kQuickdraw, kPowerPCCFragArch, kReferenceCFrag, &conn, &mainAddr, 0) != 0) {
        return;
    }
    const void *getPort = LookUp(conn, kGetPort);
    const void *setPort = LookUp(conn, kSetPort);
    const void *getWMgrPort = WindowsRoutine(kWinGetWMgrPort);
    if (getPort == 0 || setPort == 0 || getWMgrPort == 0) {
        return;
    }
    uint32_t port = 0;
    CallForPort(getPort, &port);
    if (port < low || port >= high) {
        return;
    }
    uint32_t live = 0;
    CallForPort(getWMgrPort, &live);
    if (live == 0 || (live >= low && live < high)) {
        return;
    }
    (void)CallTVector1(setPort, live);
}

/* ===================================================================================================
 * _OSDispatch completed descriptor (FBB-22, 2026-12-22): selectors $40, $41, $54, $55.
 *
 * D11E4's _OSDispatch ($A88F) descriptor (TrapTable data +0x9958: selectorInfo 0x8E, 50 records) has 16
 * wired selectors. $40 and $41 are "turned off" (procInfo 6) and $54 and $55 have no record. A 68K call
 * of any of these is a Mixed Mode fatal error followed by an endless SysError(-2526) loop. The QuickTime
 * 5.0.5 installer calls $40 and $41 around its resource-file work and ignores the result; native libraries
 * that call it through Mixed Mode, and 7.5.5's Note Pad, call $55 and ignore the result. No caller of $54
 * (the getter of $55) is known.
 *
 * System 7.5.5: $40 adds 1 to and $41 subtracts 1 from (not below 0) a word in the current process entry
 * (+0x82), noErr; what reads that word is not known. $55 stores a ProcPtr in the process entry (+0x15C),
 * noErr; $54 returns it.
 *
 * At init this library copies D11E4's descriptor into its own buffer, puts native records for $40 and $41
 * in place of the turned-off ones, inserts records for $54 and $55 between $53 and $56, and points toolbox
 * entry 0x8F at the copy. The other 48 records are copied byte for byte and D11E4's descriptor is not
 * written. The order matters: the 68K emulator in the ROM searches the records by halving from 15 records
 * on (routineCount field >= 15), so they must stay in ascending selector order; a record appended at the
 * end is not found. (MixedMode's own search, for PowerPC callers, is linear.)
 *
 * Why a descriptor and not a 68K stub: NGetTrapAddress($A88F) expects a routine descriptor there and
 * asserts (TrapAddress.c:649) on 68K code, and many programs ask for that address.
 *
 * The four records are marked (reserved1 = kOSDispatchSharedVector) and share one routine. A D11E4 record
 * names its code by an index that MixedMode resolves to a different transition vector in every program.
 * Ours holds the address of one transition vector in this library, the same for every program and alive
 * for the whole session. NGetTrapAddress makes Patches install a patch on every record's vector, with
 * blocks from the calling program's pool: left in a shared vector, the patch points into freed memory once
 * that program quits, and the next program's NGetTrapAddress faults. The goldenpatch op
 * patches_shared_record_copy makes Patches copy a marked record's vector for the program instead of
 * patching it. The goldenpatch op list always contains both halves; a marked record must never meet an
 * unpatched Patches. So a program's own patch on _OSDispatch does not see these four selectors when they
 * are called through the shared table (the same holds for D11E4's 34 unimplemented selectors).
 *
 * DEVIATION from 7.5.5: $55 does not keep the routine and $54 always answers nil. The descriptor belongs
 * to the Blue Box's own library instance and is shared by all programs, so one stored value could give
 * program B a routine of program A. Copland never asks such a routine, so "none is set" is the true
 * answer. There is no counter for $40/$41: nothing in Copland reads it. The other selectors that 7.5.5
 * has and Copland lacks are deliberately left alone: answering an unknown call with noErr could hide a
 * real failure.
 * =================================================================================================== */
enum {
    kOSDispatchTrapIndex = 0x08F,        /* _OSDispatch = 0xA88F */
    kOSDispatchSelectorInfo = 0x8E,      /* selector on the stack, two bytes */
    kOSDispatchRecords = 50,             /* D11E4's */
    kOSDispatchAnswers = 4,              /* $40, $41 replaced; $54, $55 added */
    kOSDispatchSharedVector = 1,         /* record reserved1: Patches copies this vector, never patches it */
    kOSDispatchCompleted = kOSDispatchRecords + 2,
    kProcInfoTurnedOff = 6,
    /* kPascalStackBased without the selector: result size at bits 4-5, parameter sizes from bit 6 */
    kProcInfoWordFromVoid = 2 << 4,                 /* OSErr */
    kProcInfoLongResultFromVoid = 3 << 4,           /* ProcPtr */
    kProcInfoWordFromLong = (2 << 4) | (3 << 6)     /* OSErr f(ProcPtr) */
};

/* RoutineRecord and RoutineDescriptor with the address as a 32-bit word, for a table that is copied. */
typedef struct OSDispatchRecord {
    uint32_t procInfo;
    uint8_t reserved1;
    uint8_t ISA;
    uint16_t routineFlags;
    uint32_t procDescriptor;
    uint32_t reserved2;
    uint32_t selector;
} OSDispatchRecord;

typedef struct OSDispatchDescriptor {
    uint16_t goMixedModeTrap;
    uint8_t version;
    uint8_t routineDescriptorFlags;
    uint32_t reserved1;
    uint8_t reserved2;
    uint8_t selectorInfo;
    uint16_t routineCount;               /* number of records - 1 */
    OSDispatchRecord records[kOSDispatchCompleted];
} OSDispatchDescriptor;

/* Every one of the four selectors: noErr, or nil for $54. The argument of $55 is ignored. */
__attribute__((noinline)) int32_t BlueBox68K_OSDispatch(void) { return 0; }

static void (*volatile gOSDispatchRoutine)(void) = (void (*)(void))BlueBox68K_OSDispatch;  /* its transition vector */

#define OSDISPATCH_RECORD(info, sel) { info, kOSDispatchSharedVector, kPowerPCISA, kUseNativeISA | kDontPassSelector, 0, 0, sel }

/* In ascending selector order; procDescriptor is filled at install. */
static OSDispatchRecord gOSDispatchAnswers[kOSDispatchAnswers] = {
    OSDISPATCH_RECORD(kProcInfoWordFromVoid, 0x40),
    OSDISPATCH_RECORD(kProcInfoWordFromVoid, 0x41),
    OSDISPATCH_RECORD(kProcInfoLongResultFromVoid, 0x54),
    OSDISPATCH_RECORD(kProcInfoWordFromLong, 0x55),
};

static OSDispatchDescriptor gOSDispatch;

/* Only D11E4's shape: its header, 50 records in strictly ascending selector order, $40 and $41 turned
 * off, no $54 and no $55. */
static int OSDispatchIsD11E4(const OSDispatchDescriptor *d)
{
    if (d->goMixedModeTrap != kMixedModeMagic || d->version != kRoutineDescriptorVersion ||
        d->routineDescriptorFlags != 0 || d->selectorInfo != kOSDispatchSelectorInfo ||
        d->routineCount != kOSDispatchRecords - 1) {
        return 0;
    }
    int turnedOff = 0;
    for (int i = 0; i < kOSDispatchRecords; i++) {
        const uint32_t selector = d->records[i].selector;
        if ((i != 0 && (int32_t)selector <= (int32_t)d->records[i - 1].selector) || selector == 0x54 ||
            selector == 0x55) {
            return 0;
        }
        if (selector == 0x40 || selector == 0x41) {
            if (d->records[i].procInfo != kProcInfoTurnedOff) {
                return 0;
            }
            turnedOff++;
        }
    }
    return turnedOff == 2;
}

/* Install once: only over D11E4's descriptor, never over a program's patch or a completed copy. */
static void InstallOSDispatchFrontEnd(void)
{
    void **toolboxTable = GetTrapTableBase(1);
    if (toolboxTable == 0) {
        return;
    }
    const OSDispatchDescriptor *original = toolboxTable[kOSDispatchTrapIndex];
    if (original == 0 || original == &gOSDispatch || ((uintptr_t)original & 1u) != 0 || !OSDispatchIsD11E4(original)) {
        return;
    }
    for (int a = 0; a < kOSDispatchAnswers; a++) {
        gOSDispatchAnswers[a].procDescriptor = (uint32_t)(uintptr_t)gOSDispatchRoutine;
    }
    int out = 0;
    int a = 0;
    for (int i = 0; i < kOSDispatchRecords; i++) {
        const uint32_t selector = original->records[i].selector;
        while (a < kOSDispatchAnswers && gOSDispatchAnswers[a].selector < selector) {
            gOSDispatch.records[out++] = gOSDispatchAnswers[a++];
        }
        if (a < kOSDispatchAnswers && gOSDispatchAnswers[a].selector == selector) {
            gOSDispatch.records[out++] = gOSDispatchAnswers[a++];    /* in place of the turned-off record */
        } else {
            gOSDispatch.records[out++] = original->records[i];
        }
    }
    while (a < kOSDispatchAnswers) {
        gOSDispatch.records[out++] = gOSDispatchAnswers[a++];
    }
    gOSDispatch.goMixedModeTrap = original->goMixedModeTrap;
    gOSDispatch.version = original->version;
    gOSDispatch.routineDescriptorFlags = original->routineDescriptorFlags;
    gOSDispatch.reserved1 = original->reserved1;
    gOSDispatch.reserved2 = original->reserved2;
    gOSDispatch.selectorInfo = original->selectorInfo;
    gOSDispatch.routineCount = (uint16_t)(out - 1);
    toolboxTable[kOSDispatchTrapIndex] = &gOSDispatch;
}
