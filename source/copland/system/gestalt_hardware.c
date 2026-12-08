/* ---------------------------------------------------------------------------------------------------
 * GestaltHardware -- machine-identity Gestalt selectors derived from the running hardware.
 *
 * Copland D11E4's Gestalt installs a fixed table of 27 "orphan" selectors at boot (INIT_Gestalt ->
 * InstallOrphanSelectors; table in Gestalt's data section at +0xB60). Its machine-identity values are
 * constants -- 'mach' = 112 (a Power Macintosh 7100/66), 'cput' = 601, 'rom ' = 4 MB, 'hdwr' =
 * 0x80000, 'micn' = 0 -- whatever the machine (ledger D12). Owner decision 2026-12-03/04: fix the
 * hardware-truth selectors only, derive them at run time, and patch Gestalt's own table so native
 * processes see the corrected values from boot; leave absent managers absent.
 *
 * tools/image-analysis/b2s_golden_patcher.py gives Gestalt a weak import of this library and makes
 * InstallOrphanSelectors call GestaltHardware_OrphanTable(table) first; a non-nil result replaces the
 * table pointer for that one walk. Values come from:
 *   - Kernel GetSystemInformation: processorVersionNumber (PVR) -> 'cput'; pageSize -> 'pgsz';
 *   - the Name Registry (Devices:device-tree): the root "compatible" list and the cpu clock -> 'mach'
 *     (MachineFromTree; before the Power Surge machines Apple gave each clock speed its own code); the
 *     root "clock-frequency" -> 'bclk' (not on PDM machines, whose ROM leaves it 0xFFFFFFFF); the cpu
 *     node's "clock-frequency" -> 'pclk'.
 * Values that cannot be derived are only set where a native reference shows them for the same machine:
 * the Power Macintosh 7500 ('rom ' 3 MB, 'hdwr' 0x49680011, 'micn' -16396; PPC reference run
 * 20261203_200901). On any other machine those keep D11E4's values. Every step that fails leaves the
 * table entry unchanged.
 * --------------------------------------------------------------------------------------------------- */
#include <stddef.h>
#include <stdint.h>

typedef int32_t OSStatus;

typedef struct {                        /* D11E4 Kernel.h SystemInformation (version 1) */
    uint32_t numPhysicalRAMPages;
    uint32_t numFreeRAMPages;
    uint32_t numEligibleRAMPages;
    uint32_t numResidentRAMPages;
    uint32_t numInMemoryGlobalPages;
    uint32_t numLogicalPages;
    uint32_t pageSize;
    uint32_t dataCacheBlockSize;
    uint32_t processorVersionNumber;
    uint32_t numCPUs;
    uint32_t systemKernelProcessID;
    uint32_t globalAddressSpaceID;
    uint32_t dataCacheSize;
    uint32_t instructionCacheSize;
    uint8_t cachesAreUnified;
    int8_t filler[3];
} SystemInformation;

typedef struct {                        /* D11E4 NameRegistry.h RegEntryRef */
    uint32_t contents[4];
} RegEntryRef;
typedef struct OpaqueRegEntryIterator *RegEntryIterator;

extern OSStatus GetSystemInformation(uint32_t version, SystemInformation *systemInfo);           /* Kernel */
extern OSStatus RegLookupEntry(uint32_t transaction, const RegEntryRef *searchPointRef, const char *pathName,
                               RegEntryRef *foundEntry);                                        /* NameRegistryLib */
extern OSStatus RegGetProperty(uint32_t transaction, const RegEntryRef *entryRef, const char *propertyName,
                               uint32_t propertyInstance, void *propertyValue, uint32_t *propertySize);
extern OSStatus RegCreateEntryIterator(uint32_t transaction, const RegEntryRef *startEntry, uint32_t options,
                                       const char *propertyName, const void *propertyValue, uint32_t propertySize,
                                       RegEntryIterator *iterator);
extern OSStatus RegIterateEntries(uint32_t transaction, RegEntryIterator iterator, RegEntryRef *nextEntry,
                                  uint8_t *changed);
extern OSStatus RegDisposeEntryIterator(uint32_t transaction, RegEntryIterator iterator);

typedef struct {
    uint32_t selector;
    uint32_t value;
} OrphanEntry;

enum {
    kTableCapacity = 48,                /* D11E4's table has 27 entries; this adds at most 3 */
    kSystemInformationVersion = 1,      /* as Gestalt's own InstallOrphanSelectors */
    kRegNilTransaction = 0,
    kRegNilPropertyInstance = 0,
    kRegIterateEmbeddedEntries = 2,
    kMaxRegistryEntries = 1024,         /* bound on the cpu-node search */

    kSelMachine = 0x6D616368,           /* 'mach' */
    kSelCPUType = 0x63707574,           /* 'cput' */
    kSelPageSize = 0x7067737A,          /* 'pgsz' */
    kSelROMSize = 0x726F6D20,           /* 'rom ' */
    kSelHardware = 0x68647772,          /* 'hdwr' */
    kSelMachineIcon = 0x6D69636E,       /* 'micn' */
    kSelBusClock = 0x62636C6B,          /* 'bclk' */
    kSelProcClock = 0x70636C6B,         /* 'pclk' */

    /* machine types, from D11E4's Gestalt.h; the Performa 611x report gestaltPowerMac6100_60 */
    kMachinePowerMac6100_60 = 75,
    kMachinePowerMac6100_66 = 100,
    kMachinePowerMac7100_66 = 112,
    kMachinePowerMac7100_80 = 47,
    kMachinePowerMac8100_80 = 65,
    kMachinePowerMac8100_100 = 55,
    kMachinePowerMac8100_110 = 40,
    kMachinePowerMac7200 = 108,
    kMachinePowerMac7500 = 68,
    kMachinePowerMac8500 = 69,
    kMachinePowerMac9500 = 67,
    kMachinePowerMacG3 = 510            /* gestaltPowerMacG3 (Beige G3, "AAPL,Gossamer") */
};

#define kUnknownClock 0xFFFFFFFFu       /* PDM ROMs leave the root clock-frequency at -1 */

static OrphanEntry gTable[kTableCapacity];
static uint32_t gCount;

static void SetValue(uint32_t selector, uint32_t value)
{
    for (uint32_t i = 0; i < gCount; i++) {
        if (gTable[i].selector == selector) {
            gTable[i].value = value;
            return;
        }
    }
    if (gCount + 1 < kTableCapacity) {  /* keep the terminating zero entry */
        gTable[gCount].selector = selector;
        gTable[gCount].value = value;
        gCount++;
        gTable[gCount].selector = 0;
        gTable[gCount].value = 0;
    }
}

/* gestaltCPU601 0x101, 603 0x103, 604 0x104, 603e 0x106, 603ev 0x107, 750 0x108, 604e 0x109,
 * 604ev 0x10A: the gestalt value is 0x100 + the PVR version field for these processors. */
static uint32_t CPUTypeFromPVR(uint32_t pvr)
{
    uint32_t version = pvr >> 16;
    switch (version) {
    case 1: case 3: case 4: case 6: case 7: case 8: case 9: case 10:
        return 0x100u + version;
    default:
        return 0;
    }
}

static int StringListContains(const char *list, uint32_t size, const char *key)
{
    uint32_t i = 0;
    while (i < size) {
        uint32_t k = 0;
        while (key[k] != 0 && i + k < size && list[i + k] == key[k]) {
            k++;
        }
        if (key[k] == 0 && (i + k == size || list[i + k] == 0)) {
            return 1;
        }
        while (i < size && list[i] != 0) {
            i++;
        }
        i++;
    }
    return 0;
}

static int GetWord(const RegEntryRef *entry, const char *name, uint32_t *value)
{
    uint32_t word = 0;
    uint32_t size = sizeof word;
    if (RegGetProperty(kRegNilTransaction, entry, name, kRegNilPropertyInstance, &word, &size) != 0 ||
        size != sizeof word) {
        return 0;
    }
    *value = word;
    return 1;
}

static int IsCPUNode(const RegEntryRef *entry)
{
    char type[8];
    uint32_t size = sizeof type;
    if (RegGetProperty(kRegNilTransaction, entry, "device_type", kRegNilPropertyInstance, type, &size) != 0) {
        return 0;
    }
    return size >= 3 && type[0] == 'c' && type[1] == 'p' && type[2] == 'u' && (size == 3 || type[3] == 0);
}

/* Machine type for a root "compatible" list and a cpu clock in Hz (0 if unknown); 0 = not known here.
 * Speed bins sit between the shipped clocks (6100 60/66, 7100 66/80, 8100 80/100/110 MHz). */
static uint32_t MachineFromTree(const char *compatible, uint32_t size, uint32_t cpuHz)
{
    uint32_t mhz = cpuHz / 1000000u;
    if (StringListContains(compatible, size, "AAPL,6100")) {
        return mhz != 0 && mhz > 63 ? kMachinePowerMac6100_66 : kMachinePowerMac6100_60;
    }
    if (StringListContains(compatible, size, "AAPL,7100")) {
        return mhz != 0 && mhz > 73 ? kMachinePowerMac7100_80 : kMachinePowerMac7100_66;
    }
    if (StringListContains(compatible, size, "AAPL,8100")) {
        if (mhz != 0 && mhz > 105) {
            return kMachinePowerMac8100_110;
        }
        return mhz != 0 && mhz > 90 ? kMachinePowerMac8100_100 : kMachinePowerMac8100_80;
    }
    /* The 1995-08 7200/7500/8500/9500 ROM (9630C68B) names a Catalyst (7200) board "AAPL,7300"; it
     * has no "AAPL,7200" string (VERIFIED, ROM string table). D11E4's Gestalt.h has no 7300 code. */
    if (StringListContains(compatible, size, "AAPL,7200") ||
        StringListContains(compatible, size, "AAPL,7300")) {
        return kMachinePowerMac7200;
    }
    if (StringListContains(compatible, size, "AAPL,7500")) {
        return kMachinePowerMac7500;
    }
    if (StringListContains(compatible, size, "AAPL,8500")) {
        return kMachinePowerMac8500;
    }
    if (StringListContains(compatible, size, "AAPL,9500")) {
        return kMachinePowerMac9500;
    }
    if (StringListContains(compatible, size, "AAPL,Gossamer")) {
        return kMachinePowerMacG3;
    }
    return 0;
}

static void ApplyDeviceTree(void)
{
    static char compatible[256];
    RegEntryRef root;
    if (RegLookupEntry(kRegNilTransaction, 0, "Devices:device-tree", &root) != 0) {
        return;
    }
    uint32_t clock = 0;
    if (GetWord(&root, "clock-frequency", &clock) && clock != 0 && clock != kUnknownClock) {
        SetValue(kSelBusClock, clock);
    }
    uint32_t cpuHz = 0;
    RegEntryIterator it = 0;
    if (RegCreateEntryIterator(kRegNilTransaction, &root, kRegIterateEmbeddedEntries, 0, 0, 0, &it) == 0) {
        RegEntryRef entry;
        uint8_t changed = 0;
        for (int n = 0; n < kMaxRegistryEntries; n++) {
            if (RegIterateEntries(kRegNilTransaction, it, &entry, &changed) != 0) {
                break;
            }
            if (IsCPUNode(&entry)) {
                if (GetWord(&entry, "clock-frequency", &clock) && clock != 0) {
                    cpuHz = clock;
                    SetValue(kSelProcClock, clock);
                }
                break;
            }
        }
        RegDisposeEntryIterator(kRegNilTransaction, it);
    }
    uint32_t size = sizeof compatible;
    if (RegGetProperty(kRegNilTransaction, &root, "compatible", kRegNilPropertyInstance, compatible, &size) == 0 &&
        size <= sizeof compatible) {
        uint32_t machine = MachineFromTree(compatible, size, cpuHz);
        if (machine != 0) {
            SetValue(kSelMachine, machine);
        }
        if (machine == kMachinePowerMac7500) {      /* native 7.5.5 reference values (run 20261203_200901) */
            SetValue(kSelROMSize, 0x00300000u);
            SetValue(kSelHardware, 0x49680011u);
            SetValue(kSelMachineIcon, 0xFFFFBFF4u);
        }
    }
}

/* Called by Gestalt's InstallOrphanSelectors (patched entry) with D11E4's table; returns the table to
 * install, or nil to keep the original. */
const OrphanEntry *GestaltHardware_OrphanTable(const OrphanEntry *original)
{
    if (original == 0) {
        return 0;
    }
    gCount = 0;
    while (original[gCount].selector != 0) {
        if (gCount + 1 >= kTableCapacity) {
            return 0;
        }
        gTable[gCount] = original[gCount];
        gCount++;
    }
    gTable[gCount].selector = 0;
    gTable[gCount].value = 0;

    SystemInformation info;
    for (uint32_t i = 0; i < sizeof info; i++) {
        ((volatile uint8_t *)&info)[i] = 0;
    }
    if (GetSystemInformation(kSystemInformationVersion, &info) == 0) {
        uint32_t cpu = CPUTypeFromPVR(info.processorVersionNumber);
        if (cpu != 0) {
            SetValue(kSelCPUType, cpu);
        }
        if (info.pageSize != 0) {
            SetValue(kSelPageSize, info.pageSize);
        }
    }
    ApplyDeviceTree();
    return gTable;
}
