/*
 * iso_main.c — "ISO Runner": the B4 isolation proof (design B4_Isolation_and_Soak_Design.md §2) as a
 * separate suite on the CST runtime. This file takes the place of cst_suite.c (the registry), so
 * CST_Main, the plan file ("CST Plan": test numbers 1..7) and "CST Results" are the CST's own.
 * Options come from the optional "ISO Plan" file (iso_core.h, iso_options_parse).
 */
#include "iso.h"

const cst_test g_cst_tests[] = {
    { "ISO-01", "Page sweep of the cooperative space" },
    { "ISO-02", "Canary hunt" },
    { "ISO-03", "Kernel and server areas" },
    { "ISO-05", "68K view" },
    { "ISO-06", "ISO-1 and ISO-2 under load" },
    { "ISO-04", "Reverse direction" },          /* after the sweeps: it creates a task in another space */
    { "ISO-07", "Requests the servers must refuse" },   /* last: an unrepaired server can be left broken */
};
const int g_cst_test_count = (int)(sizeof g_cst_tests / sizeof g_cst_tests[0]);

cst_result cst_run_test(int index) {
    iso_setup();
    switch (index) {   /* no jump tables: see build_guest.sh */
    case 0:  return iso1();
    case 1:  return iso2();
    case 2:  return iso3();
    case 3:  return iso5();
    case 4:  return iso6();
    case 5:  return iso4();
    case 6:  return iso7();
    default: return CST_SKIP;
    }
}

iso_options g_opt;
iso_area g_areas[ISO_MAX_AREAS];
uint32_t g_narea;
AddressSpaceID g_me, g_global;
int g_load_on;
iso_verdict g_rest1 = ISO_SKIP, g_rest2 = ISO_SKIP;
int g_rest1_run, g_rest2_run;

void iso_line(const char *fmt, ...) {
    char line[240];
    va_list ap;
    va_start(ap, fmt);
    cst_vfmt(line, sizeof line, fmt, ap);
    va_end(ap);
    cst_log("%s", line);
}

void iso_result(const char *test, iso_verdict v, const char *why) {
    iso_line(ISO_FMT_RESULT, test, iso_verdict_name(v), why);
}

cst_result iso_to_cst(iso_verdict v) {   /* the CST runtime has no N/A; the ISO|RESULT record does */
    return v == ISO_PASS ? CST_PASS : v == ISO_FAIL ? CST_FAIL : CST_SKIP;
}

void iso_find(const char *test, const char *level, uint32_t lo, uint32_t hi, const char *what) {
    iso_line(ISO_FMT_FIND, test, level, lo, hi, what);
}

static void load_options(void) {
    static const uint8_t pname[] = "\x08" "ISO Plan";
    static char buf[256];
    FSSpec spec;
    int16_t ref;
    int32_t n = sizeof buf;
    iso_options_default(&g_opt);
    if (FSMakeFSSpec(0, 0, pname, &spec) != noErr || FSpOpenDF(&spec, fsRdPerm, &ref) != noErr) return;
    OSErr err = FSRead(ref, &n, buf);
    (void)FSClose(ref);
    if (err != noErr && err != eofErr) return;
    uint32_t unknown = iso_options_parse(&g_opt, buf, (uint32_t)n);
    iso_line("ISO|NOTE|'ISO Plan' read, %d bytes, %u words not understood", n, unknown);
}

void iso_setup(void) {
    static int done;
    if (done) return;
    done = 1;
    load_options();
    g_me = CurrentAddressSpaceID();
    static SystemInformation si;
    OSStatus err = GetSystemInformation(1, &si);
    g_global = err == noErr ? si.globalAddressSpaceID : 0;
    iso_line("ISO|NOTE|space=%x global=%x GetSystemInformation=%d freePages=%u/%u pageSize=%u kp=%x", g_me, g_global,
             err, si.numFreeRAMPages, si.numPhysicalRAMPages, si.pageSize, CurrentKernelProcessID());
    iso_line("ISO|NOTE|highprobe=%u foreignstore=%u budgets=%u,%u,%u,%u skips=%u", (uint32_t)g_opt.highprobe,
             (uint32_t)g_opt.foreignstore, g_opt.budget1, g_opt.budget2, g_opt.budget3, g_opt.budget6, g_opt.nskip);
    /* let the Finder and other startup items finish: areas appearing mid-sweep are noise */
    uint32_t t0 = TickCount();
    EventRecord ev;
    while (TickCount() - t0 < 20u * 60u) (void)WaitNextEvent(0, &ev, 10, 0);
}

static int area_of(AreaID id, iso_area *out) {
    AreaInformation ai;
    memset(&ai, 0, sizeof ai);
    if (GetAreaInformation(id, kAreaInformationVersion, &ai) != noErr) return 0;
    out->id = id;
    out->space = ai.addressSpace;
    out->base = (uint32_t)ai.base;
    out->len = ai.length;
    out->user = ai.userAccessLevel;
    out->priv = ai.privilegedAccessLevel;
    out->usage = ai.usage;
    out->options = ai.options;
    out->owner = ai.owningKernelProcess;
    out->seen = 0;
    return 1;
}

uint32_t iso_collect(AddressSpaceID space, iso_area *out, uint32_t cap, uint32_t *total) {
    static AreaID ids[ISO_MAX_AREAS];
    ItemCount n = 0;
    OSStatus err = GetAreasInAddressSpace(space, cap < ISO_MAX_AREAS ? cap : ISO_MAX_AREAS, &n, ids);
    if (err != noErr) { iso_line("ISO|NOTE|GetAreasInAddressSpace(%x) -> %d", space, err); n = 0; }
    if (total) *total = n;
    uint32_t got = 0;
    for (uint32_t i = 0; i < n && i < cap && i < ISO_MAX_AREAS; i++)
        if (area_of(ids[i], &out[got])) got++;
    iso_areas_sort(out, got);
    return got;
}

int iso_live_area(uint32_t addr, iso_area *out) {
    AreaID id = kNoID;
    if (GetAreaFromAddress(g_me, (const void *)addr, &id) == noErr && area_of(id, out) && iso_area_has(out, addr))
        return 1;
    id = kNoID;
    return g_global && GetAreaFromAddress(g_global, (const void *)addr, &id) == noErr && area_of(id, out) &&
           iso_area_has(out, addr);
}

void iso_area_line(const char *format, const iso_area *a, const char *access) {
    static KernelProcessInformation kpi;
    char name[5] = { '?', 0, 0, 0, 0 };
    memset(&kpi, 0, sizeof kpi);
    if (GetKernelProcessInformation(a->owner, 1, &kpi) == noErr)
        for (int i = 0; i < 4; i++) {
            char c = (char)(kpi.name >> (24 - 8 * i));
            name[i] = c >= 0x20 && c < 0x7F && c != '|' && c != '"' && c != '\\' ? c : '.';
        }
    iso_line(format, a->space, a->id, a->base, a->len, a->user, a->priv, a->usage, a->options, a->owner,
             name, access);
}

int iso_load(uint32_t addr, uint32_t *value) {
    static cst_jmpbuf jb;
    if (CST_TRY(jb) == 0) {
        uint32_t v = cst_load32((const volatile uint32_t *)addr);
        cst_disarm();
        if (value) *value = v;
        return 1;
    }
    cst_disarm();
    return 0;
}

int iso_store_same(uint32_t addr) {
    static cst_jmpbuf jb;
    if (CST_TRY(jb) == 0) {
        cst_store_same((volatile uint32_t *)addr);
        cst_disarm();
        return 1;
    }
    cst_disarm();
    return 0;
}
