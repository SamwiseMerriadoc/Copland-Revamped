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
 * CStr2Dec), missing from D11E4's trap table, are added through MathLib; see the second half of this file.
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
static void InstallPack7DecimalSelectors(void);

OSStatus BlueBox68K_InitializeVectors(void *initBlock)
{
    (void)initBlock;
    InstallPack7DecimalSelectors();     /* FBB-1, see below */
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
 * f (4 bytes) arrives by value: style in the high byte, digits in the low word. */
void BlueBox68K_Dec2Str(uint32_t f, const Decimal68K *d, uint8_t *s)
{
    DecForm form = { (int8_t)(f >> 24), 0, (int16_t)(f & 0xFFFFu) };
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
 *     jmp     <D11E4 RD>      4EF9 bbbb bbbb                                                       */
static uint16_t gPack7Stub[10] = { 0x0C6F, 0x0002, 0x0004, 0x6506, 0x4EF9, 0, 0, 0x4EF9, 0, 0 };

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
    gPack7Stub[5] = (uint16_t)(ours >> 16);
    gPack7Stub[6] = (uint16_t)ours;
    gPack7Stub[8] = (uint16_t)(theirs >> 16);
    gPack7Stub[9] = (uint16_t)theirs;
    toolboxTable[kPack7TrapIndex] = (void *)gPack7Stub;
}

/* Diagnostic export: the installed _Pack7 stub and descriptor. */
void *BlueBox68K_GetPack7Stub(void)
{
    return gPack7Stub;
}
