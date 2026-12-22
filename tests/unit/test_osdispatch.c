/* test_osdispatch.c -- host test of the completed _OSDispatch descriptor (2026-12-22; asset-free, Rule 17).
 *
 * osdispatch_install.inc is the text of blue_box_68k_exception_vectors.c from the enum of its trap index to
 * the end of InstallOSDispatchFrontEnd() (CMakeLists.txt), run here against a fake toolbox trap table and a
 * synthetic descriptor with D11E4's selector numbers. The two record searches are modelled in C: the 68K
 * emulator's (pm7500 ROM 0x6806DC6C: linear below a count field of 15, else by halving) and MixedMode's
 * (linear). Only records with one routine per selector are modelled, and no default routine. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if defined(_MSC_VER)
#define __attribute__(x)
#endif

enum { kMixedModeMagic = 0xAAFE, kRoutineDescriptorVersion = 7, kPowerPCISA = 1, kUseNativeISA = 0x04,
       kDontPassSelector = 0x08, kEntries = 1024 };

static void *gTable[kEntries];
static int gNoTable;

static void **GetTrapTableBase(uint8_t toolboxTable)
{
    return (gNoTable || toolboxTable != 1) ? 0 : gTable;
}

#include "osdispatch_install.inc"

static int gFailures;

#define CHECK(cond, ...)                                   \
    do {                                                   \
        if (!(cond)) {                                     \
            printf("FAIL line %d: ", __LINE__);            \
            printf(__VA_ARGS__);                           \
            printf("\n");                                  \
            gFailures++;                                   \
        }                                                  \
    } while (0)

enum { kNotFound = -1, kOverrun = -2 };

#define SEL(i) ((int32_t)d->records[(i)].selector)

/* The ROM's search, instruction for instruction (0x6806DE20-0x6806DED0). */
static int RomSearch(const OSDispatchDescriptor *d, int32_t target)
{
    const uint32_t field = d->routineCount, count = field + 1;
    uint32_t i = 0, ctr = field;
    if (SEL(0) == target) {
        return 0;
    }
    if (field >= 15) {
        unsigned k = 0;
        while ((2u << k) <= count) {
            k++;                                   /* 1 << k: largest power of two <= count */
        }
        const uint32_t low = count - (1u << k);
        uint32_t step = 1u << (k - 1);
        uint32_t rest = field;
        int32_t value = SEL(low);                  /* first probe */
        ctr = k - 2;
        if (value < target) {
            i = low;
            rest = field - low;
        }
        rest <<= 16;
        for (;;) {
            value = SEL(i + step);
            step >>= 1;
            ctr--;
            if (ctr != 0 && !(value < target)) {
                continue;                          /* bdnzf: same base, half the step */
            }
            if (!(value < target)) {
                break;
            }
            i += 2 * step;
            rest = ((rest >> ctr) - 0x40000u) << ctr;
            if (ctr == 0) {
                break;
            }
        }
        ctr = rest >> 16;
        if (SEL(i) == target) {
            return (int)i;
        }
    }
    int32_t value;
    do {                                           /* lwzu / cmpw / bdnzt */
        if (++i >= count) {
            return kOverrun;
        }
        value = SEL(i);
        ctr--;
    } while (ctr != 0 && value < target);
    return value == target ? (int)i : kNotFound;
}

/* MixedMode's search for PowerPC callers (code +0x31C4): every record, in turn. */
static int MixedModeSearch(const OSDispatchDescriptor *d, int32_t target)
{
    for (uint32_t i = 0; i <= d->routineCount; i++) {
        if (SEL(i) == target) {
            return (int)i;
        }
    }
    return kNotFound;
}

static const uint8_t kD11E4Selectors[kOSDispatchRecords] = {
    0x12, 0x14, 0x15, 0x18, 0x19, 0x1A, 0x1D, 0x27, 0x2C, 0x2D, 0x2E, 0x2F, 0x30, 0x31, 0x32, 0x33, 0x34,
    0x35, 0x36, 0x37, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45,
    0x46, 0x47, 0x48, 0x49, 0x4A, 0x4B, 0x4C, 0x4D, 0x4E, 0x4F, 0x51, 0x52, 0x53, 0x56, 0x69, 0x6A
};

static OSDispatchDescriptor gOriginal;

static void MakeOriginal(void)
{
    memset(&gOriginal, 0, sizeof gOriginal);
    gOriginal.goMixedModeTrap = kMixedModeMagic;
    gOriginal.version = kRoutineDescriptorVersion;
    gOriginal.selectorInfo = 0x8E;
    gOriginal.routineCount = kOSDispatchRecords - 1;
    for (int i = 0; i < kOSDispatchRecords; i++) {
        OSDispatchRecord *r = &gOriginal.records[i];
        const uint32_t s = kD11E4Selectors[i];
        r->procInfo = (s == 0x40 || s == 0x41) ? 6u : 0x1000u + s;    /* distinct per record */
        r->ISA = 1;
        r->routineFlags = 0x2C;
        r->procDescriptor = 0x00010000u + s;
        r->reserved2 = 0;
        r->selector = s;
    }
}

/* A change to the original that must be refused: nothing written anywhere. */
static void Refused(const char *what)
{
    static OSDispatchDescriptor before, ours;
    before = gOriginal;
    ours = gOSDispatch;
    gTable[0x8F] = &gOriginal;
    InstallOSDispatchFrontEnd();
    CHECK(gTable[0x8F] == &gOriginal, "%s: installed", what);
    CHECK(memcmp(&before, &gOriginal, sizeof before) == 0, "%s: original written", what);
    CHECK(memcmp(&ours, &gOSDispatch, sizeof ours) == 0, "%s: buffer written", what);
    MakeOriginal();
}

/* Checked at compile time: a constant CHECK() is C4127 under MSVC /W4 /WX. A negative array size is the failure. */
typedef char osdispatch_layout_check[(sizeof(OSDispatchRecord) == 20 &&
                                      sizeof(OSDispatchDescriptor) == 12 + 52 * 20) ? 1 : -1];
typedef char osdispatch_trap_index_check[(kOSDispatchTrapIndex == (0xA88F & 0x3FF)) ? 1 : -1];

int main(void)
{
    MakeOriginal();

    gNoTable = 1;
    InstallOSDispatchFrontEnd();
    gNoTable = 0;
    InstallOSDispatchFrontEnd();                             /* empty entry */
    CHECK(gTable[0x8F] == 0, "empty entry: installed");

    gOriginal.goMixedModeTrap = 0x4E75;       Refused("no AAFE");
    gOriginal.version = 6;                    Refused("version");
    gOriginal.routineDescriptorFlags = 1;     Refused("indexable flag");
    gOriginal.selectorInfo = 0x8C;            Refused("selectorInfo");
    gOriginal.routineCount = 48;              Refused("count 48");
    gOriginal.routineCount = 50;              Refused("count 50");
    gOriginal.records[28].procInfo = 0x20;    Refused("0x40 not turned off");
    gOriginal.records[29].procInfo = 0x20;    Refused("0x41 not turned off");
    gOriginal.records[28].selector = 0x3F;    Refused("no 0x40 (and twice 0x3F)");
    gOriginal.records[47].selector = 0x54;    Refused("has 0x54");
    gOriginal.records[47].selector = 0x55;    Refused("has 0x55");
    gOriginal.records[5].selector = 0x19;     Refused("equal selectors");
    OSDispatchRecord swap = gOriginal.records[10];
    gOriginal.records[10] = gOriginal.records[11];
    gOriginal.records[11] = swap;             Refused("out of order");

    /* install */
    static OSDispatchDescriptor snapshot;
    snapshot = gOriginal;
    gTable[0x8F] = &gOriginal;
    InstallOSDispatchFrontEnd();
    CHECK(gTable[0x8F] == &gOSDispatch, "not installed");
    CHECK(memcmp(&snapshot, &gOriginal, sizeof snapshot) == 0, "original written");
    CHECK(memcmp(&gOSDispatch, &gOriginal, offsetof(OSDispatchDescriptor, routineCount)) == 0, "header");
    CHECK(gOSDispatch.routineCount == 51, "count field %u", gOSDispatch.routineCount);

    static const struct { uint32_t selector, procInfo; } kOurs[4] = {
        { 0x40, 0x20 }, { 0x41, 0x20 }, { 0x54, 0x30 }, { 0x55, 0xE0 }
    };
    const uint32_t vector = (uint32_t)(uintptr_t)BlueBox68K_OSDispatch;
    int copied = 0, ours = 0;
    for (int i = 0; i < kOSDispatchCompleted; i++) {
        const OSDispatchRecord *r = &gOSDispatch.records[i];
        CHECK(i == 0 || r->selector > gOSDispatch.records[i - 1].selector, "record %d out of order", i);
        int a = 0;
        while (a < 4 && kOurs[a].selector != r->selector) {
            a++;
        }
        if (a < 4) {
            /* marked: the patched Patches copies the shared transition vector instead of patching it */
            CHECK(r->procInfo == kOurs[a].procInfo && r->reserved1 == kOSDispatchSharedVector && r->ISA == 1 &&
                  r->routineFlags == 0x0C && r->procDescriptor == vector && r->reserved2 == 0, "record %02X wrong",
                  (unsigned)r->selector);
            ours++;
            continue;
        }
        CHECK(r->reserved1 == 0, "D11E4 record %02X marked", (unsigned)r->selector);
        for (int j = 0; j < kOSDispatchRecords; j++) {
            if (memcmp(r, &gOriginal.records[j], sizeof *r) == 0) {
                copied++;
                break;
            }
        }
    }
    CHECK(copied == 48 && ours == 4, "%d copied, %d of ours", copied, ours);
    CHECK(kOSDispatchSharedVector != 0 && BlueBox68K_OSDispatch() == 0, "mark or routine");

    /* second call, and a second instance's view of a completed copy */
    static OSDispatchDescriptor installed;
    installed = gOSDispatch;
    InstallOSDispatchFrontEnd();
    CHECK(gTable[0x8F] == &gOSDispatch && memcmp(&installed, &gOSDispatch, sizeof installed) == 0, "second call");
    gTable[0x8F] = &installed;
    InstallOSDispatchFrontEnd();
    CHECK(gTable[0x8F] == &installed, "installed over a completed copy");
    for (int i = 0; i < kEntries; i++) {
        CHECK(i == 0x8F || gTable[i] == 0, "entry %X written", i);
    }

    /* both searches, every selector word (the ROM sign-extends the two bytes) */
    int found = 0;
    for (uint32_t word = 0; word <= 0xFFFF && gFailures == 0; word++) {
        const int32_t target = (int16_t)(uint16_t)word;
        int want = kNotFound;
        for (int i = 0; i < kOSDispatchCompleted; i++) {
            if (gOSDispatch.records[i].selector == word) {
                want = i;
            }
        }
        const int rom = RomSearch(&gOSDispatch, target), mm = MixedModeSearch(&gOSDispatch, target);
        CHECK(rom == want || (want == kNotFound && rom < 0), "ROM search, %04X: %d, want %d", word, rom, want);
        CHECK(mm == want, "MixedMode search, %04X: %d, want %d", word, mm, want);
        found += want != kNotFound;
    }
    CHECK(found == kOSDispatchCompleted, "found %d", found);

    /* the model tells a wrong order apart: the same records with 0x54 and 0x55 at the end */
    static OSDispatchDescriptor appended;
    appended = gOSDispatch;
    int n = 0;
    for (int i = 0; i < kOSDispatchCompleted; i++) {
        if (gOSDispatch.records[i].selector != 0x54 && gOSDispatch.records[i].selector != 0x55) {
            appended.records[n++] = gOSDispatch.records[i];
        }
    }
    for (int i = 0; i < kOSDispatchCompleted; i++) {
        if (gOSDispatch.records[i].selector == 0x54 || gOSDispatch.records[i].selector == 0x55) {
            appended.records[n++] = gOSDispatch.records[i];
        }
    }
    CHECK(RomSearch(&appended, 0x54) < 0 && RomSearch(&appended, 0x55) < 0, "appended records found by the ROM model");
    CHECK(MixedModeSearch(&appended, 0x55) >= 0, "appended record not found linearly");

    printf("%d failure(s)\n", gFailures);
    return gFailures == 0 ? 0 : 1;
}
