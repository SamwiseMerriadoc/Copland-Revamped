/*
 * cst_bluebox.c — "Blue Box" (cooperative Mac OS / 68K emulation) tests CST-14 and CST-15.
 *
 * CST-15 was revised on 2026-12-01 (owner-approved F-24 re-scope, §4): a 68K fault belongs to the 68K world,
 * so the 68K code installs its own bus-error handler, as a native System 7.5.5 program does, and an
 * unhandled 68K fault is exercised in a separate helper application that must die alone.
 *
 * 68K routines use the C calling convention (arguments at 4(sp), 8(sp); result in D0; D0-D1/A0-A1
 * scratch) and live in the .s files of guest68k/. They are copied into a non-relocatable heap
 * block with BlockMove (which flushes the emulator's code cache) and invoked with
 * CallUniversalProc; a plain code pointer (no routine-descriptor trap word) is treated as 68K.
 */
#include "cst.h"

#define KB 1024u

/* The 68K routines are assembled from the .s files in tests/b3_stress_suite/guest68k/ at build time (GNU as and
 * tools/mac68k/stub2h --const, `make m68k-guest-headers`; 68K toolchain, B4). */
#include "cst14_lin.h"       /* f(a, b) = 3a + b */
#include "cst14_sum.h"       /* f(n) = n + ... + 1 */
#include "cst14_call.h"      /* f(upp, x) = upp(x) + 1 */
#include "cst14_ticks.h"     /* f() = TickCount() */
#include "cst15_guarded.h"   /* guarded access with its own bus-error handler */

static Ptr s_code;
static UniversalProcPtr lin, sum, call, ticks, guarded;

static UniversalProcPtr place(uint32_t *off, const uint16_t *code, uint32_t bytes) {
    UniversalProcPtr p = s_code + *off;
    BlockMove(code, s_code + *off, (Size)bytes);
    *off += (bytes + 15u) & ~15u;
    return p;
}

static int setup_68k(void) {
    if (s_code) return 1;
    s_code = NewPtr(1024);
    if (!s_code) return 0;
    uint32_t off = 0;
    lin = place(&off, k68_lin, sizeof k68_lin);
    sum = place(&off, k68_sum, sizeof k68_sum);
    call = place(&off, k68_call, sizeof k68_call);
    ticks = place(&off, k68_ticks, sizeof k68_ticks);
    guarded = place(&off, k68_guarded, sizeof k68_guarded);
    return 1;
}

static uint32_t lin_errors(uint32_t calls, uint32_t seed) {
    uint32_t bad = 0;
    for (uint32_t i = 0; i < calls; i++) {
        uint32_t a = cst_rand(&seed), b = cst_rand(&seed);
        if ((uint32_t)CallUniversalProc(lin, CST_PROCINFO_C(2), a, b) != 3u * a + b) bad++;
    }
    return bad;
}

/* ------------------------------------------------------------------ CST-14 */
cst_result cst14_mixed_mode(void) {
    int ok = 1;
    CST_CHECK(setup_68k(), "  NewPtr for 68K code failed: %d", MemError());
    cst_log("  68K code block at %p", (uint32_t)s_code);

    AbsoluteTime t0 = UpTime();
    uint32_t bad = lin_errors(2000, 0x14141414u);
    cst_log("  PPC->68K: 2000 x f(a,b)=3a+b, wrong results=%u, %u ms", bad, cst_elapsed_us(t0) / 1000u);
    ok &= bad == 0;

    t0 = UpTime();
    uint32_t sbad = 0;
    for (uint32_t n = 100000; n < 100010; n++) {
        uint32_t expect = 0;
        for (uint32_t k = 1; k <= n; k++) expect += k;
        if ((uint32_t)CallUniversalProc(sum, CST_PROCINFO_C(1), n) != expect) sbad++;
    }
    cst_log("  68K loop: 10 x sum(1..~100000) (~1M emulated iterations), wrong=%u, %u ms", sbad, cst_elapsed_us(t0) / 1000u);
    ok &= sbad == 0;

    UniversalProcPtr upp = NewRoutineDescriptor(g_tv_ppc_callback, CST_PROCINFO_C(1), kPowerPCISA);
    CST_CHECK(upp, "  NewRoutineDescriptor(PPC callback) failed");
    t0 = UpTime();
    uint32_t cbad = 0;
    for (int32_t x = -250; x < 250; x++)
        if (CallUniversalProc(call, CST_PROCINFO_C(2), (uint32_t)upp, (uint32_t)x) != x * 7 + 1) cbad++;
    cst_log("  PPC->68K->PPC: 500 x (upp(x)=7x)+1 round trips, wrong=%u, %u ms", cbad, cst_elapsed_us(t0) / 1000u);
    ok &= cbad == 0;
    DisposeRoutineDescriptor(upp);

    uint32_t tbad = 0;
    for (int i = 0; i < 100; i++) {
        uint32_t before = TickCount();
        uint32_t t68 = (uint32_t)CallUniversalProc(ticks, CST_PROCINFO_C(0));
        uint32_t after = TickCount();
        if (t68 < before || t68 > after) tbad++;
    }
    cst_log("  68K A-trap: 100 x _TickCount from emulated code bracketed by native TickCount: out of range=%u", tbad);
    ok &= tbad == 0;
    return ok ? CST_PASS : CST_FAIL;
}

/* ------------------------------------------------------------------ CST-15 */
/* (i) Handled 68K faults. k68_guarded performs one access with its own handler at vector 0x8, as a native
 * 7.5.5 program does (tests/b3_native_reference/busprobe/BusErrProbe.s). No native handler is armed: the
 * fault must reach the 68K program as a bus error with a format-$B frame (vector offset 8) whose data
 * fault address is the accessed address, and the program must resume normally afterwards. */
typedef struct { uint32_t hits, fv, fa, pc, sr, saved_vec, scratch; } cst68_rec;
enum { G68_LOAD = 0, G68_STORE = 1, G68_STORE_SAME = 2 };

static volatile uintptr_t s_low_mem = 0;   /* Blue Box 68K low memory (logical 0); volatile: no NULL folding */
static uint32_t vector8(void) { return *(volatile uint32_t *)(s_low_mem + 8u); }

static int probe68(const char *tag, uint32_t op, uint32_t addr, uint32_t value, int expect_fault, int32_t *result) {
    static cst68_rec rec;
    uint32_t vec_before = vector8();
    rec.hits = rec.fv = rec.fa = rec.pc = rec.sr = rec.saved_vec = rec.scratch = 0;
    int32_t r = CallUniversalProc(guarded, CST_PROCINFO_C(4), op, addr, value, (uint32_t)&rec);
    if (result) *result = r;
    uint32_t vec_after = vector8();
    int vec_ok = vec_after == vec_before && rec.saved_vec == vec_before;
    if (!rec.hits) {
        int ok = !expect_fault && vec_ok;
        cst_log("  %s @%p: 68K routine returned %x, no fault -> %s", tag, addr, (uint32_t)r,
                ok ? "as expected" : expect_fault ? "UNEXPECTED (protection not enforced from 68K)" : "UNEXPECTED (vector 0x8 not restored)");
        return ok;
    }
    int frame_ok = (rec.fv & 0xF000u) == 0xB000u && (rec.fv & 0x0FFFu) == 0x0008u;
    int ok = expect_fault && rec.hits == 1 && frame_ok && rec.fa == addr && vec_ok;
    cst_log("  %s @%p: 68K bus error delivered to the program's own handler: hits=%u fv=%x fa=%p pc=%p sr=%x -> %s",
            tag, addr, rec.hits, rec.fv, rec.fa, rec.pc, rec.sr, ok ? "as expected" :
            !expect_fault ? "UNEXPECTED (fault)" : !frame_ok ? "UNEXPECTED (frame is not format $B, vector 8)" :
            rec.fa != addr ? "UNEXPECTED (fault address)" : "UNEXPECTED");
    return ok;
}

static uint32_t sys_code(void) {
    uint8_t lib[] = "\x08" "Debugger", sym[] = "\x0A" "LLDebugStr", msg[256], cls = 0;
    ConnectionID c;
    Ptr main, addr = 0;
    if (GetSharedLibrary(lib, CST_OSTYPE('p', 'w', 'p', 'c'), kFindCFrag, &c, &main, msg) != noErr) return 0;
    if (FindSymbol(c, sym, &addr, &cls) != noErr || !addr) return 0;
    return cls == 2 ? *(volatile uint32_t *)addr : (uint32_t)addr;
}

/* (ii) Unhandled 68K fault in a separate application: "CST Fault Helper" (APPL/CSTF,
 * tests/b3_stress_suite/guest68k/cst15_fault_helper.s), installed in Startup Items next to CST Runner. The Finder
 * launches it at startup, so the Finder is its launcher and receives Copland's 'obit', as for any application
 * a user opens. (A Finder 'odoc' Apple event from CST Runner was tried first, 2026-12-01: the D11E4 Finder
 * replies errn 0 for an alias or FSSpec direct object but launches nothing.) The helper idles in
 * WaitNextEvent until CST Runner creates "CST Go" in Startup Items, then takes one unhandled 68K bus error.
 * Expected, as on native 7.5.5: the helper alone ends; the Finder says it "has unexpectedly quit, because an
 * error of type 1 occurred" (checked by the host harness on the screen at the ALERT-CHECK marker); CST
 * Runner and the system carry on. */
typedef union { ProcessInfoRec r; uint8_t pad[256]; } cst_pinfo;   /* room in case the record is longer */

static int find_process(OSType sig, ProcessSerialNumber *psn, cst_pinfo *info) {
    ProcessSerialNumber p = { 0, kNoProcess };
    while (GetNextProcess(&p) == noErr) {
        for (unsigned i = 0; i < sizeof info->pad; i++) info->pad[i] = 0;
        info->r.processInfoLength = sizeof info->r;
        if (GetProcessInformation(&p, &info->r) == noErr && info->r.processSignature == sig) {
            *psn = p;
            return 1;
        }
    }
    return 0;
}

/* Wait while letting other cooperative (Blue Box) applications run: the kernel's DelayFor blocks CST Runner's
 * task but does not give up the Blue Box, so a waiting 68K application would never be scheduled. */
static void yield_ticks(uint32_t ticks) {
    EventRecord ev;
    (void)WaitNextEvent(0 /* null events only: no user events are consumed */, &ev, ticks, 0);
}

static int helper_alert_probe(void) {
    static const uint8_t go_name[] = "\x06" "CST Go";
    const OSType kHelperSig = CST_OSTYPE('C', 'S', 'T', 'F'), kFinderSig = CST_OSTYPE('M', 'A', 'C', 'S');
    ProcessSerialNumber finder, self, helper;
    cst_pinfo info;
    FSSpec app, go;
    int ok = 1;

    CST_CHECK(find_process(kFinderSig, &finder, &info), "  helper: the Finder ('MACS') is not in the process list");
    /* Startup Items may still be launching when CST-15 starts on a fast run: allow 20 s. */
    uint32_t t0 = TickCount(), seen = 0;
    while (!(seen = find_process(kHelperSig, &helper, &info)) && TickCount() - t0 < 20u * 60u)
        yield_ticks(6);
    ProcessSerialNumber launcher = seen ? info.r.processLauncher : (ProcessSerialNumber){ 0, 0 };
    int launched_by_finder = seen && launcher.highLongOfPSN == finder.highLongOfPSN &&
                             launcher.lowLongOfPSN == finder.lowLongOfPSN;
    cst_log("  helper: CST Fault Helper %s; launcher %x.%x (Finder %x.%x) -> %s", seen ? "running" : "NOT running",
            launcher.highLongOfPSN, launcher.lowLongOfPSN, finder.highLongOfPSN, finder.lowLongOfPSN,
            launched_by_finder ? "launched by the Finder" : "UNEXPECTED");
    CST_CHECK(launched_by_finder, "  helper: cannot run sub-probe (ii)");

    CST_CHECK(GetCurrentProcess(&self) == noErr, "  helper: GetCurrentProcess failed");
    for (unsigned i = 0; i < sizeof info.pad; i++) info.pad[i] = 0;
    info.r.processInfoLength = sizeof info.r;
    info.r.processAppSpec = &app;
    CST_CHECK(GetProcessInformation(&self, &info.r) == noErr, "  helper: GetProcessInformation(self) failed");
    OSErr err = FSMakeFSSpec(app.vRefNum, app.parID, go_name, &go);
    if (err == noErr || err == fnfErr) err = FSpCreate(&go, CST_OSTYPE('C', 'S', 'T', 'S'), CST_OSTYPE('T', 'E', 'X', 'T'), 0);
    cst_log("  helper: created Startup Items:CST Go -> %d", err);
    CST_CHECK(err == noErr, "  helper: cannot signal the helper");

    uint32_t gone = 0;
    t0 = TickCount();
    while (TickCount() - t0 < 30u * 60u) {
        if (!find_process(kHelperSig, &helper, &info)) {
            gone = TickCount() - t0 + 1;
            break;
        }
        yield_ticks(3);
    }
    int finder_alive = find_process(kFinderSig, &finder, &info);
    cst_log("  helper: %s (%u ticks after CST Go); Finder still running: %s", gone ? "ended" : "did NOT end within 30 s",
            gone, finder_alive ? "yes" : "NO");
    ok &= gone && finder_alive;
    (void)FSpDelete(&go);

    /* Give the Finder time to draw its alert, then let the host check the screen. */
    for (t0 = TickCount(); TickCount() - t0 < 180u;) yield_ticks(10);
    cst_log("CST-15 ALERT-CHECK app='CST Fault Helper' type=1");
    for (t0 = TickCount(); TickCount() - t0 < 120u;) yield_ticks(10);
    return ok;
}

cst_result cst15_bluebox_protection(void) {
    int ok = 1;
    CST_CHECK(setup_68k(), "  NewPtr for 68K code failed: %d", MemError());
    LogicalAddress base = 0;
    AreaID area = kNoID;
    OSStatus err = CreateArea(CurrentKernelProcessID(), kNoID, 0, 16u * KB, kMemoryReadWrite, kMemoryReadWrite, 4096u,
                              kZeroFill, &base, &area);
    CST_CHECK(err == noErr, "  CreateArea -> %d", err);
    volatile uint32_t *w = base;
    uint32_t w4 = (uint32_t)(w + 4), w5 = (uint32_t)(w + 5);
    int32_t r = 0;
    cst_log("  (i) handled 68K faults: the 68K routine installs its own vector 0x8 (system vector %p)", vector8());

    ok &= probe68("68K store into RW area", G68_STORE, w4, 0x6800CAFEu, 0, &r);
    cst_log("  native view after 68K store: %x (expect 6800CAFE)", w[4]);
    ok &= w[4] == 0x6800CAFEu;
    w[5] = 0x0BB0BB0Bu;
    ok &= probe68("68K load of native store", G68_LOAD, w5, 0, 0, &r);
    ok &= (uint32_t)r == 0x0BB0BB0Bu;

    ok &= SetAreaAccess(area, kMemoryReadOnly, kMemoryReadWrite) == noErr;
    ok &= probe68("68K load from user-RO area", G68_LOAD, w4, 0, 0, &r);
    ok &= (uint32_t)r == 0x6800CAFEu;
    ok &= probe68("68K store into user-RO area", G68_STORE, w4, 0xDEADDEADu, 1, &r);
    cst_log("  RO area word after faulting 68K store: %x (expect unchanged 6800CAFE)", w[4]);
    ok &= w[4] == 0x6800CAFEu;

    /* Mixed Mode must stay exact after a fault handled inside 68K emulation. */
    uint32_t bad = lin_errors(200, 0x15151515u);
    cst_log("  post-fault sanity: 200 x 68K f(a,b) wrong=%u", bad);
    ok &= bad == 0;

    ok &= SetAreaAccess(area, kMemoryExcluded, kMemoryReadWrite) == noErr;
    ok &= probe68("68K load from user-excluded area", G68_LOAD, w4, 0, 1, &r);
    ok &= probe68("68K store into user-excluded area", G68_STORE, w4, 1, 1, &r);
    ok &= SetAreaAccess(area, kMemoryReadWrite, kMemoryReadWrite) == noErr;
    cst_log("  excluded area word after faulting 68K store: %x (expect unchanged 6800CAFE)", w[4]);
    ok &= w[4] == 0x6800CAFEu;
    ok &= DeleteArea(area) == noErr;

    uint32_t sys = sys_code();
    cst_log("  system code Debugger:LLDebugStr at %p", sys);
    if (sys) ok &= probe68("68K value-preserving write to system code", G68_STORE_SAME, sys, 0, 1, &r);
    else ok = 0;

    /* A supervisor-only area: user excluded, privileged RW. */
    err = CreateArea(CurrentKernelProcessID(), kNoID, 0, 16u * KB, kMemoryExcluded, kMemoryReadWrite, 4096u, kZeroFill,
                     &base, &area);
    if (err == noErr) {
        ok &= probe68("68K load from supervisor-only area", G68_LOAD, (uint32_t)base, 0, 1, &r);
        ok &= DeleteArea(area) == noErr;
    } else ok = 0;

    bad = lin_errors(200, 0x15150000u);
    cst_log("  (i) sanity: 200 x 68K f(a,b) wrong=%u", bad);
    ok &= bad == 0;

    cst_log("  (ii) unhandled 68K fault in a separate application");
    int helper_ok = helper_alert_probe();
    ok &= helper_ok;

    bad = lin_errors(200, 0x15150001u);
    Ptr p = NewPtr(64 * KB);
    cst_log("  final sanity: 200 x 68K f(a,b) wrong=%u; NewPtr(64 KiB) %s", bad, p ? "ok" : "FAILED");
    ok &= bad == 0 && p;
    if (p) DisposePtr(p);
    return ok ? CST_PASS : CST_FAIL;
}
