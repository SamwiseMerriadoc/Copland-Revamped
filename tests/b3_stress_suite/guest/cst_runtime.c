/*
 * cst_runtime.c — CST in-guest runtime: telemetry, fault recovery, timing, plan/results files and
 * the test runner (CST_Main, the PEF main entry point).
 */
#include "cst.h"

/* ------------------------------------------------------------------ libc subset */
/* GCC may emit calls to memset/memcpy for aggregate initialisation and copies even with
 * -fno-builtin; elf2pef (strict since v3.1) rejects unresolved symbols, so provide them here. */
void *memset(void *d, int c, uint32_t n) {
    unsigned char *p = d;
    while (n--) *p++ = (unsigned char)c;
    return d;
}
void *memcpy(void *d, const void *s, uint32_t n) {
    unsigned char *p = d;
    const unsigned char *q = s;
    while (n--) *p++ = *q++;
    return d;
}

/* ------------------------------------------------------------------ telemetry */
static void put(char *out, int cap, int *n, char c) {
    if (*n < cap - 1) out[(*n)++] = c;
}

int cst_vfmt(char *out, int cap, const char *fmt, va_list ap) {
    static const char hexd[] = "0123456789ABCDEF";
    int n = 0;
    for (const char *p = fmt; *p; p++) {
        if (*p != '%') { put(out, cap, &n, *p); continue; }
        p++;
        int zero = 0, width = 0;
        if (*p == '0') { zero = 1; p++; }
        while (*p >= '0' && *p <= '9') { width = width * 10 + (*p - '0'); p++; }
        char tmp[12]; int t = 0;
        switch (*p) {
        case 's': { const char *s = va_arg(ap, const char *); if (!s) s = "(null)"; while (*s) put(out, cap, &n, *s++); break; }
        case 'c': put(out, cap, &n, (char)va_arg(ap, int)); break;
        case 'd': case 'u': {
            int32_t v = va_arg(ap, int32_t);
            uint32_t u = (*p == 'd' && v < 0) ? (uint32_t)(-(int64_t)v) : (uint32_t)v;
            if (*p == 'd' && v < 0) put(out, cap, &n, '-');
            do { tmp[t++] = (char)('0' + u % 10u); u /= 10u; } while (u);
            while (t < width) tmp[t++] = zero ? '0' : ' ';
            while (t) put(out, cap, &n, tmp[--t]);
            break;
        }
        case 'p': put(out, cap, &n, '0'); put(out, cap, &n, 'x'); width = 8; zero = 1; /* fall through */
        case 'x': {
            uint32_t u = va_arg(ap, uint32_t);
            do { tmp[t++] = hexd[u & 0xFu]; u >>= 4; } while (u);
            while (t < width) tmp[t++] = zero ? '0' : ' ';
            while (t) put(out, cap, &n, tmp[--t]);
            break;
        }
        case '%': put(out, cap, &n, '%'); break;
        default: put(out, cap, &n, '%'); if (*p) put(out, cap, &n, *p); else p--; break;
        }
    }
    out[n] = '\0';
    return n;
}

void cst_log(const char *fmt, ...) {
    unsigned char pstr[256];
    static const char prefix[] = "[CST] ";
    int n = 0;
    while (prefix[n]) { pstr[1 + n] = (unsigned char)prefix[n]; n++; }
    va_list ap;
    va_start(ap, fmt);
    n += cst_vfmt((char *)pstr + 1 + n, 254 - n, fmt, ap);
    va_end(ap);
    pstr[0] = (unsigned char)n;
    LLDebugStr(pstr);
}

const char *cst_exception_name(ExceptionKind k) {
    static const char *const names[] = {
        "Unknown", "IllegalInstruction", "Trap", "Access", "UnmappedMemory", "ExcludedMemory",
        "ReadOnlyMemory", "UnresolvablePageFault", "PrivilegeViolation", "Trace",
        "InstructionBreakpoint", "DataBreakpoint", "Integer", "FloatingPoint", "StackOverflow" };
    if (k == CST_ANY_MEMORY_FAULT) return "any-memory-fault";
    return k < sizeof names / sizeof names[0] ? names[k] : "Other";
}

/* ------------------------------------------------------------------ fault recovery */
/* cst_setjmp(jb): saves LR (return address), r1, r2, CR and r13..r31; returns 0. A recovered
 * exception "returns" 1 from the same call site (the handler rewrites the exception image). */
__asm__(
    ".text\n"
    ".align 2\n"
    ".globl cst_setjmp\n"
    ".type cst_setjmp,@function\n"
    "cst_setjmp:\n"
    "  mflr 0\n"
    "  stw 0,0(3)\n"
    "  stw 1,4(3)\n"
    "  stw 2,8(3)\n"
    "  mfcr 0\n"
    "  stw 0,12(3)\n"
    "  stmw 13,16(3)\n"
    "  li 3,0\n"
    "  blr\n"
    ".size cst_setjmp,.-cst_setjmp\n");

volatile cst_fault_record g_cst_fault;
static cst_jmpbuf *volatile g_armed;

/* The handler is installed only while a probe is armed. On D11E4 LLDebugStr enters the
 * Low-Level Nub through `tw 28,r1,r1` (Debugger library code+0x150), and a task-installed
 * exception handler receives that trap first (VERIFIED 2026-11-30: handler invoked with
 * kTrapException at system PC 0xC010C450). Telemetry must never run while it is installed. */
OSStatus CST_ExceptionHandler(ExceptionInformationPowerPC *e, void *refcon);
/* Data-section pointers to exported callbacks: elf2pef rewrites these R_PPC_ADDR32 words to the
 * callbacks' transition vectors (a code address would not be callable through CFM). */
static ExceptionHandler volatile g_handler_tvect = CST_ExceptionHandler;
TaskProc volatile g_tv_task_entry = CST_TaskEntry;
SoftwareInterruptHandler volatile g_tv_swi_handler = CST_SwiHandler;
void *volatile g_tv_ppc_callback = (void *)CST_PPCCallback;
static ExceptionHandler g_prev_handler;
static volatile int g_installed;

ExceptionHandler cst_handler_tvect(void) { return g_handler_tvect; }

/* Read the task's installed exception handler without changing it (install-and-restore). */
ExceptionHandler cst_peek_handler(void) {
    ExceptionHandler h = InstallExceptionHandler(0, 0);
    (void)InstallExceptionHandler(h, 0);
    return h;
}

/* Name the exported symbol nearest below `addr` among the system libraries loaded in this process
 * (CFM CountSymbols/GetIndSymbol over kFindCFrag connections). Diagnostic only. */
void cst_locate_code(const char *what, uint32_t addr) {
    static const char *const libs[] = { "MixedMode", "68kEnvironment", "Emulator", "InterfaceLib", "PrivateInterfaceLib",
                                        "Kernel", "KernelFramework", "Processes", "Memory", "Debugger", "CodeFragments" };
    uint8_t best_lib = 0xFF, best_name[256], name[256], lname[64], msg[256];
    uint32_t best = 0;
    best_name[0] = 0;
    for (uint8_t li = 0; li < sizeof libs / sizeof libs[0]; li++) {
        uint32_t n = 0;
        while (libs[li][n]) { lname[1 + n] = (uint8_t)libs[li][n]; n++; }
        lname[0] = (uint8_t)n;
        ConnectionID c;
        Ptr main;
        int32_t count = 0;
        if (GetSharedLibrary(lname, CST_OSTYPE('p', 'w', 'p', 'c'), kFindCFrag, &c, &main, msg) != noErr) continue;
        if (CountSymbols(c, &count) != noErr) continue;
        uint32_t lo = 0xFFFFFFFFu, hi = 0;
        for (int32_t i = 0; i < count; i++) {
            Ptr a = 0;
            uint8_t cls = 0xFF;
            if (GetIndSymbol(c, i, name, &a, &cls) != noErr || !a || cls != 2) continue;
            uint32_t code = *(volatile uint32_t *)a;
            if (code < lo) lo = code;
            if (code > hi) hi = code;
            if (code <= addr && code > best) {
                best = code; best_lib = li;
                for (int k = 0; k <= name[0]; k++) best_name[k] = name[k];
            }
        }
        cst_log("    CFM %s: %d symbols, exported code %p..%p", libs[li], count, lo, hi);
    }
    best_name[best_name[0] + 1 < 256 ? best_name[0] + 1 : 255] = 0;
    cst_log("  %s %p: nearest exported code below is %s:%s at %p (+%x)", what, addr,
            best_lib == 0xFF ? "?" : libs[best_lib], (const char *)best_name + 1, best, best ? addr - best : 0);
}

void cst_arm(cst_jmpbuf *jb) {
    g_armed = jb;
    if (!g_installed) { g_prev_handler = InstallExceptionHandler(g_handler_tvect, 0); g_installed = 1; }
}
void cst_disarm(void) {
    g_armed = 0;
    if (g_installed) { (void)InstallExceptionHandler(g_prev_handler, 0); g_installed = 0; }
}

/* Exported (manifest "exports") so CFM can call it through its transition vector. */
OSStatus CST_ExceptionHandler(ExceptionInformationPowerPC *e, void *refcon) {
    (void)refcon;
    MachineInformationPowerPC *m = e->machineState;
    cst_jmpbuf *jb = g_armed;
    uint32_t addr = m ? m->DAR.lo : 0u, area = 0u, ref = 0u;
    OSStatus err = 0;
    if (e->theKind >= kAccessException && e->theKind <= kUnresolvablePageFaultException && e->memoryInfo) {
        addr = (uint32_t)e->memoryInfo->theAddress;
        area = e->memoryInfo->theArea;
        ref = e->memoryInfo->theReference;
        err = e->memoryInfo->theError;
    }
    if (!jb) {
        /* Not an expected probe fault: record it (no telemetry here, see cst_arm) and decline,
         * so the microkernel applies its default policy and the real failure stays visible. */
        g_cst_fault.kind = e->theKind;
        g_cst_fault.pc = m ? m->PC.lo : 0u;
        g_cst_fault.address = addr;
        return -1;
    }
    g_cst_fault.taken++;
    g_cst_fault.kind = e->theKind;
    g_cst_fault.pc = m ? m->PC.lo : 0u;
    g_cst_fault.address = addr;
    g_cst_fault.area = area;
    g_cst_fault.reference = ref;
    g_cst_fault.error = err;
    /* resume as if cst_setjmp(jb) returned 1 */
    RegisterInformationPowerPC *r = e->registerImage;
    r->R[1].hi = 0; r->R[1].lo = jb->r1;
    r->R[2].hi = 0; r->R[2].lo = jb->r2;
    r->R[3].hi = 0; r->R[3].lo = 1;
    for (int i = 0; i < 19; i++) { r->R[13 + i].hi = 0; r->R[13 + i].lo = jb->gpr13_31[i]; }
    m->PC.hi = 0; m->PC.lo = jb->lr;
    m->LR.hi = 0; m->LR.lo = jb->lr;
    m->CR = jb->cr;
    g_armed = 0;
    return noErr;
}

/* ------------------------------------------------------------------ timing, PRNG */
static uint32_t g_ticks_per_ms = 1;

void cst_time_init(void) {
    AbsoluteTime one_second = DurationToAbsolute(1000);
    g_ticks_per_ms = one_second.hi ? 0xFFFFFFFFu : one_second.lo / 1000u;
    if (!g_ticks_per_ms) g_ticks_per_ms = 1;
}

uint32_t cst_elapsed_us(AbsoluteTime since) {
    AbsoluteTime now = UpTime();
    uint32_t lo = now.lo - since.lo;
    uint32_t hi = now.hi - since.hi - (now.lo < since.lo ? 1u : 0u);
    if (!hi) return (lo / g_ticks_per_ms) * 1000u + ((lo % g_ticks_per_ms) * 1000u) / g_ticks_per_ms;
    /* Beyond 2^32 time-base units (4.29 s if the unit is 1 ns): 64/32 shift-subtract division, no libgcc. */
    uint32_t per_us = g_ticks_per_ms / 1000u ? g_ticks_per_ms / 1000u : 1u, q = 0, r = 0;
    for (int i = 63; i >= 0; i--) {
        uint32_t carry = r >> 31;
        r = (r << 1) | ((i >= 32 ? hi >> (i - 32) : lo >> i) & 1u);
        if (carry || r >= per_us) {
            r -= per_us;
            if (i >= 32) return 0xFFFFFFFFu;   /* quotient >= 2^32 us */
            q |= 1u << i;
        }
    }
    return q;
}

AbsoluteTime cst_deadline_ms(uint32_t ms) {
    AbsoluteTime now = UpTime(), d = DurationToAbsolute((Duration)ms), r;
    r.lo = now.lo + d.lo;
    r.hi = now.hi + d.hi + (r.lo < now.lo ? 1u : 0u);
    return r;
}

uint32_t cst_rand(uint32_t *state) {
    uint32_t x = *state ? *state : 0x9E3779B9u;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    return *state = x;
}

/* ------------------------------------------------------------------ plan / results files */
/* "CST Plan" (optional, in the runner's folder): whitespace-separated test numbers (3..15) to run;
 * absent = run everything. "CST Results" (written): one line per BEGIN/RESULT, flushed after each
 * test, so a run can be audited from the disk image even without the debugger link. */
static unsigned char g_plan[16];
static int16_t g_results_ref;
static int16_t g_results_vref;

static void plan_load(void) {
    static const uint8_t pname[] = "\x08" "CST Plan";
    FSSpec spec;
    int16_t ref;
    for (int i = 0; i < 16; i++) g_plan[i] = 1;
    if (FSMakeFSSpec(0, 0, pname, &spec) != noErr || FSpOpenDF(&spec, fsRdPerm, &ref) != noErr) {
        cst_log("PLAN none (running all tests)");
        return;
    }
    char buf[128];
    int32_t n = sizeof buf - 1;
    OSErr err = FSRead(ref, &n, buf);
    (void)FSClose(ref);
    if (err != noErr && err != eofErr) n = 0;
    buf[n < 0 ? 0 : n] = 0;
    for (int i = 0; i < 16; i++) g_plan[i] = 0;
    for (int i = 0, v = -1; i <= n; i++) {
        char c = buf[i];
        if (c >= '0' && c <= '9') v = (v < 0 ? 0 : v * 10) + (c - '0');
        else { if (v >= 0 && v < 16) g_plan[v] = 1; v = -1; }
    }
    cst_log("PLAN loaded from 'CST Plan' (%d bytes)", n);
}

static void results_open(void) {
    static const uint8_t rname[] = "\x0B" "CST Results";
    FSSpec spec;
    OSErr err = FSMakeFSSpec(0, 0, rname, &spec);
    if (err != noErr && err != fnfErr) { cst_log("RESULTS file unavailable: FSMakeFSSpec %d", err); return; }
    err = FSpCreate(&spec, CST_OSTYPE('C', 'S', 'T', 'S'), CST_OSTYPE('T', 'E', 'X', 'T'), 0);
    if (err != noErr && err != dupFNErr) { cst_log("RESULTS FSpCreate %d", err); return; }
    err = FSpOpenDF(&spec, fsRdWrPerm, &g_results_ref);
    if (err != noErr) { cst_log("RESULTS FSpOpenDF %d", err); g_results_ref = 0; return; }
    (void)SetEOF(g_results_ref, 0);
    g_results_vref = spec.vRefNum;
    cst_log("RESULTS file 'CST Results' vRefNum=%d parID=%d", spec.vRefNum, spec.parID);
}

static void results_line(const char *fmt, ...) {
    if (!g_results_ref) return;
    char line[200];
    va_list ap;
    va_start(ap, fmt);
    int32_t n = cst_vfmt(line, sizeof line - 1, fmt, ap);
    va_end(ap);
    line[n++] = '\r';
    (void)FSWrite(g_results_ref, &n, line);
    (void)FlushVol(0, g_results_vref);
}

/* ------------------------------------------------------------------ runner */
void CST_Main(void) {
    int pass = 0, fail = 0, skip = 0;
    cst_time_init();
    AbsoluteTime t_suite = UpTime();
    cst_log("SUITE BEGIN tests=%d kp=%x space=%x task=%x stack=%u", g_cst_test_count,
            CurrentKernelProcessID(), CurrentAddressSpaceID(), CurrentTaskID(), RemainingStackSpace());
    plan_load();
    results_open();
    results_line("SUITE BEGIN tests=%d", g_cst_test_count);
    for (int i = 0; i < g_cst_test_count; i++) {
        const cst_test *t = &g_cst_tests[i];
        int num = (t->id[4] - '0') * 10 + (t->id[5] - '0');
        if (num < 16 && !g_plan[num]) {
            cst_log("%s RESULT SKIP not in plan", t->id);
            results_line("%s RESULT SKIP not in plan", t->id);
            skip++;
            continue;
        }
        cst_log("%s BEGIN %s", t->id, t->title);
        results_line("%s BEGIN", t->id);
        g_cst_fault.taken = 0;
        AbsoluteTime t0 = UpTime();
        cst_result r = cst_run_test(i);
        cst_disarm();
        uint32_t us = cst_elapsed_us(t0);
        const char *v = r == CST_PASS ? "PASS" : r == CST_SKIP ? "SKIP" : "FAIL";
        cst_log("%s RESULT %s faults_recovered=%u ms=%u", t->id, v, g_cst_fault.taken, us / 1000u);
        results_line("%s RESULT %s faults_recovered=%u ms=%u", t->id, v, g_cst_fault.taken, us / 1000u);
        if (r == CST_PASS) pass++; else if (r == CST_SKIP) skip++; else fail++;
    }
    uint32_t total_ms = cst_elapsed_us(t_suite) / 1000u;
    cst_log("SUITE END pass=%d fail=%d skip=%d ms=%u", pass, fail, skip, total_ms);
    results_line("SUITE END pass=%d fail=%d skip=%d ms=%u", pass, fail, skip, total_ms);
    if (g_results_ref) (void)FSClose(g_results_ref);
    (void)FlushVol(0, g_results_vref);
}
