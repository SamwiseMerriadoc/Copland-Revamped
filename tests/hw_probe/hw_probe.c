/*
 * hw_probe.c — machine-identity probe for Copland D11E4 (research, Beta B3, 2026-12-07).
 *
 * Runs inside the CST in-guest runtime (tests/b3_stress_suite/guest/cst_runtime.c supplies
 * CST_Main, telemetry and the results file); this file replaces cst_suite.c. It records what the
 * running system believes about the machine, so each emulated model profile (CPU clock, bus clock,
 * machine type, RAM) can be checked from inside Copland:
 *
 *   HWP-01  Gestalt machine-identity selectors ('mach' 'cput' 'pclk' 'bclk' 'ram ' 'lram' 'sysv'
 *           'romv' 'rom ' 'hdwr' 'micn' 'pgsz' 'vm  ')                    [Gestalt.h]
 *   HWP-02  kernel GetSystemInformation: RAM pages, page size, PVR, caches  [Kernel.h]
 *   HWP-03  Name Registry device tree: root name/model/compatible/clock-frequency and the cpu
 *           node's name/clock-frequency/timebase-frequency                [NameRegistry.h]
 *
 * Read-only: it only calls Gestalt, GetSystemInformation and Name Registry getters.
 */
#include "../b3_stress_suite/guest/cst.h"

extern OSErr Gestalt(OSType selector, long *response);

typedef struct {
    ItemCount numPhysicalRAMPages;
    ItemCount numFreeRAMPages;
    ItemCount numEligibleRAMPages;
    ItemCount numResidentRAMPages;
    ItemCount numInMemoryGlobalPages;
    ItemCount numLogicalPages;
    ByteCount pageSize;
    ByteCount dataCacheBlockSize;
    uint32_t  processorVersionNumber;
    ItemCount numCPUs;
    uint32_t  systemKernelProcessID;
    uint32_t  globalAddressSpaceID;
    ByteCount dataCacheSize;
    ByteCount instructionCacheSize;
    uint8_t   cachesAreUnified;
    uint8_t   filler[3];
    uint32_t  pad[8];            /* over-allocated in case D11E4's record is longer */
} SystemInformationT;
extern OSStatus GetSystemInformation(uint32_t version, SystemInformationT *info);

typedef struct { uint32_t contents[4]; } RegEntryRef;            /* NameRegistry.h */
typedef struct OpaqueRegEntryIterator *RegEntryIterator;
extern OSStatus RegLookupEntry(uint32_t transaction, const RegEntryRef *searchPointRef, const char *pathName,
                               RegEntryRef *foundEntry);
extern OSStatus RegGetProperty(uint32_t transaction, const RegEntryRef *entryRef, const char *propertyName,
                               uint32_t propertyInstance, void *propertyValue, uint32_t *propertySize);
extern OSStatus RegCreateEntryIterator(uint32_t transaction, const RegEntryRef *startEntry, uint32_t options,
                                       const char *propertyName, const void *propertyValue, uint32_t propertySize,
                                       RegEntryIterator *iterator);
extern OSStatus RegIterateEntries(uint32_t transaction, RegEntryIterator iterator, RegEntryRef *nextEntry,
                                  uint8_t *changed);
extern OSStatus RegDisposeEntryIterator(uint32_t transaction, RegEntryIterator iterator);
enum { kRegIterateEmbeddedEntries = 2 };

/* Log a property: as a word if it is 4 bytes, else as printable text (NULs between strings -> '|'). */
static void log_prop(const char *tag, const RegEntryRef *e, const char *name) {
    static char buf[256];
    uint32_t size = sizeof buf - 1;
    OSStatus err = RegGetProperty(0, e, name, 0, buf, &size);
    if (err != 0) { cst_log("HW-03 %s %s err=%d", tag, name, (int)err); return; }
    if (size == 4) {
        uint32_t w = ((uint32_t)(uint8_t)buf[0] << 24) | ((uint32_t)(uint8_t)buf[1] << 16) |
                     ((uint32_t)(uint8_t)buf[2] << 8) | (uint8_t)buf[3];
        cst_log("HW-03 %s %s = %u (0x%x)", tag, name, w, w);
        return;
    }
    for (uint32_t i = 0; i < size; i++)
        if (buf[i] == 0) buf[i] = '|'; else if (buf[i] < 32 || buf[i] > 126) buf[i] = '.';
    buf[size] = 0;
    cst_log("HW-03 %s %s = \"%s\"", tag, name, buf);
}

static int is_cpu(const RegEntryRef *e) {
    char t[8]; uint32_t size = sizeof t;
    if (RegGetProperty(0, e, "device_type", 0, t, &size) != 0) return 0;
    return size >= 3 && t[0] == 'c' && t[1] == 'p' && t[2] == 'u' && (size == 3 || t[3] == 0);
}

static cst_result hw03_devtree(void) {
    RegEntryRef root;
    OSStatus e = RegLookupEntry(0, 0, "Devices:device-tree", &root);
    CST_CHECK(e == 0, "HW-03 RegLookupEntry err=%d", (int)e);
    log_prop("root", &root, "name");
    log_prop("root", &root, "model");
    log_prop("root", &root, "compatible");
    log_prop("root", &root, "clock-frequency");
    RegEntryIterator it = 0;
    if (RegCreateEntryIterator(0, &root, kRegIterateEmbeddedEntries, 0, 0, 0, &it) == 0) {
        RegEntryRef ent; uint8_t changed = 0;
        for (int n = 0; n < 1024; n++) {
            if (RegIterateEntries(0, it, &ent, &changed) != 0) break;
            if (is_cpu(&ent)) {
                log_prop("cpu", &ent, "name");
                log_prop("cpu", &ent, "clock-frequency");
                log_prop("cpu", &ent, "timebase-frequency");
                log_prop("cpu", &ent, "bus-frequency");
                break;
            }
        }
        RegDisposeEntryIterator(0, it);
    }
    return CST_PASS;
}

static cst_result hw01_gestalt(void) {
    static const OSType sel[] = {
        0x6D616368, /* 'mach' */ 0x63707574, /* 'cput' */ 0x70636C6B, /* 'pclk' */
        0x62636C6B, /* 'bclk' */ 0x72616D20, /* 'ram ' */ 0x6C72616D, /* 'lram' */
        0x73797376, /* 'sysv' */ 0x726F6D76, /* 'romv' */ 0x726F6D20, /* 'rom ' */
        0x68647772, /* 'hdwr' */ 0x6D69636E, /* 'micn' */ 0x7067737A, /* 'pgsz' */
        0x766D2020, /* 'vm  ' */
    };
    int ok = 0;
    for (unsigned i = 0; i < sizeof sel / sizeof sel[0]; i++) {
        long v = 0;
        OSErr e = Gestalt(sel[i], &v);
        char s[5] = { (char)(sel[i] >> 24), (char)(sel[i] >> 16), (char)(sel[i] >> 8), (char)sel[i], 0 };
        if (e == 0) {
            cst_log("HW-01 '%s' = %u (0x%x)", s, (uint32_t)v, (uint32_t)v);
            ok++;
        } else {
            cst_log("HW-01 '%s' err=%d", s, (int)e);
        }
    }
    return ok > 0 ? CST_PASS : CST_FAIL;
}

static cst_result hw02_sysinfo(void) {
    SystemInformationT si;
    memset(&si, 0, sizeof si);
    OSStatus e = GetSystemInformation(1, &si);
    CST_CHECK(e == 0, "HW-02 GetSystemInformation err=%d", (int)e);
    uint32_t ram_kb = (uint32_t)(si.numPhysicalRAMPages * (si.pageSize / 1024u));
    cst_log("HW-02 physical_pages=%u page=%u physical_MB=%u free_pages=%u logical_pages=%u",
            (uint32_t)si.numPhysicalRAMPages, (uint32_t)si.pageSize, ram_kb / 1024u,
            (uint32_t)si.numFreeRAMPages, (uint32_t)si.numLogicalPages);
    cst_log("HW-02 pvr=0x%x cpus=%u dcache=%u icache=%u block=%u unified=%u",
            si.processorVersionNumber, (uint32_t)si.numCPUs, (uint32_t)si.dataCacheSize,
            (uint32_t)si.instructionCacheSize, (uint32_t)si.dataCacheBlockSize,
            (uint32_t)si.cachesAreUnified);
    return CST_PASS;
}

const cst_test g_cst_tests[] = {
    { "HWP-01", "Gestalt machine-identity selectors" },
    { "HWP-02", "Kernel GetSystemInformation (RAM, PVR, caches)" },
    { "HWP-03", "Name Registry device tree: root and cpu node identity" },
};
const int g_cst_test_count = (int)(sizeof g_cst_tests / sizeof g_cst_tests[0]);

cst_result cst_run_test(int index) {
    switch (index) {
    case 0: return hw01_gestalt();
    case 1: return hw02_sysinfo();
    case 2: return hw03_devtree();
    default: return CST_SKIP;
    }
}
