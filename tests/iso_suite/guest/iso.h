/* iso.h — ISO suite guest declarations: the CST runtime (tests/b3_stress_suite/guest) plus the few
 * microkernel calls the CST does not use. Signatures: Apple's D11E4 Kernel.h; every symbol is exported
 * by the D11E4 Kernel library (tools/host/pefdump). */
#ifndef ISO_H
#define ISO_H

#include "cst.h"
#include "iso_core.h"

typedef struct {
    OSType name;
    AddressSpaceID addressSpace;
    OptionBits options;
    uint32_t pad[5];
} KernelProcessInformation;
/* Kernel.h SystemInformation, version 1; over-allocated */
typedef struct {
    uint32_t numPhysicalRAMPages, numFreeRAMPages, numEligibleRAMPages, numResidentRAMPages,
             numInMemoryGlobalPages, numLogicalPages, pageSize, dataCacheBlockSize, processorVersionNumber,
             numCPUs;
    KernelProcessID systemKernelProcessID;
    AddressSpaceID globalAddressSpaceID;
    uint32_t pad[8];
} SystemInformation;

extern OSStatus CreateKernelProcess(OSType name, AddressSpaceID addressSpace, OptionBits options,
                                    KernelProcessID *theKernelProcess);
extern OSStatus DeleteKernelProcess(KernelProcessID theKernelProcess, OptionBits options, OSStatus deleteStatus);
extern OSStatus GetKernelProcessInformation(KernelProcessID theKernelProcess, PBVersion version,
                                            KernelProcessInformation *info);
extern OSStatus GetAreaFromAddress(AddressSpaceID addressSpace, const void *address, AreaID *theArea);
extern OSStatus GetSystemInformation(PBVersion version, SystemInformation *info);
extern OSStatus DataToCode(AddressSpaceID addressSpace, const void *base, ByteCount length);

void cst_store_same(volatile uint32_t *p);   /* cst_probe.c */

#define ISO_MAX_AREAS 2048u
#define ISO_CANARY_LEN 64u

/* shared state (iso_main.c) */
extern iso_options g_opt;
extern iso_area g_areas[ISO_MAX_AREAS];      /* current (cooperative) space, sorted by base */
extern uint32_t g_narea;
extern AddressSpaceID g_me, g_global;
extern int g_load_on;                        /* ISO-6: keep the load running */
extern iso_verdict g_rest1, g_rest2;         /* ISO-1 / ISO-2 results at rest */
extern int g_rest1_run, g_rest2_run;

void iso_setup(void);
void iso_load_tick(void);
void iso_line(const char *fmt, ...);         /* one "[CST] ISO|..." record */
void iso_result(const char *test, iso_verdict v, const char *why);
cst_result iso_to_cst(iso_verdict v);
void iso_find(const char *test, const char *level, uint32_t lo, uint32_t hi, const char *what);
/* snapshot of one address space's areas, sorted; returns the count, *total = how many exist */
uint32_t iso_collect(AddressSpaceID space, iso_area *out, uint32_t cap, uint32_t *total);
int iso_live_area(uint32_t addr, iso_area *out);   /* GetAreaFromAddress + information */
void iso_area_line(const char *format, const iso_area *a, const char *access);   /* ISO_FMT_AREA or _LAREA */
int iso_load(uint32_t addr, uint32_t *value);      /* 1 loaded, 0 faulted (g_cst_fault) */
int iso_store_same(uint32_t addr);                 /* value-preserving store: 1 stored, 0 faulted */

iso_verdict iso_sweep(const char *test, uint32_t budget_s, int table);
iso_verdict iso_canary(const char *test, uint32_t budget_s);

cst_result iso1(void);
cst_result iso2(void);
cst_result iso3(void);
cst_result iso4(void);
cst_result iso5(void);
cst_result iso6(void);
cst_result iso7(void);       /* iso_srv.c: requests the servers must refuse */

#endif /* ISO_H */
