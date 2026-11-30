/*
 * cst_bluebox.c — "Blue Box" (cooperative Mac OS / 68K emulation) tests CST-14 and CST-15.
 *
 * 68K routines are hand-assembled (C calling convention: arguments at 4(sp), 8(sp); result in D0;
 * D0-D1/A0-A1 scratch). Each word is annotated with its source instruction; encodings were checked
 * field by field against the MC68000 opcode map. Routines are copied into a non-relocatable heap
 * block with BlockMove (which flushes the emulator's code cache) and invoked with
 * CallUniversalProc; a plain code pointer (no routine-descriptor trap word) is treated as 68K.
 */
#include "cst.h"

#define KB 1024u

static const uint16_t k68_lin[] = {     /* f(a, b) = 3a + b */
    0x202F, 0x0004,                     /* move.l  4(sp),d0   */
    0x222F, 0x0008,                     /* move.l  8(sp),d1   */
    0x2240,                             /* movea.l d0,a1      */
    0xD080,                             /* add.l   d0,d0      */
    0xD089,                             /* add.l   a1,d0      */
    0xD081,                             /* add.l   d1,d0      */
    0x4E75 };                           /* rts                */
static const uint16_t k68_sum[] = {     /* f(n) = n + (n-1) + ... + 1  (n > 0), mod 2^32 */
    0x222F, 0x0004,                     /* move.l  4(sp),d1   */
    0x7000,                             /* moveq   #0,d0      */
    0xD081,                             /* loop: add.l d1,d0  */
    0x5381,                             /* subq.l  #1,d1      */
    0x66FA,                             /* bne.s   loop       */
    0x4E75 };                           /* rts                */
static const uint16_t k68_call[] = {    /* f(upp, x) = upp(x) + 1  (68K -> Mixed Mode -> PPC) */
    0x2F2F, 0x0008,                     /* move.l  8(sp),-(sp)   push x      */
    0x206F, 0x0008,                     /* movea.l 8(sp),a0      upp         */
    0x4E90,                             /* jsr     (a0)                      */
    0x588F,                             /* addq.l  #4,sp                     */
    0x5280,                             /* addq.l  #1,d0                     */
    0x4E75 };                           /* rts                               */
static const uint16_t k68_ticks[] = {   /* f() = TickCount() through the A-trap dispatcher */
    0x42A7,                             /* clr.l   -(sp)      */
    0xA975,                             /* _TickCount         */
    0x201F,                             /* move.l  (sp)+,d0   */
    0x4E75 };                           /* rts                */
static const uint16_t k68_load[] = {    /* f(addr) = *addr */
    0x206F, 0x0004,                     /* movea.l 4(sp),a0   */
    0x2010,                             /* move.l  (a0),d0    */
    0x4E75 };                           /* rts                */
static const uint16_t k68_store[] = {   /* f(addr, v): *addr = v */
    0x206F, 0x0004,                     /* movea.l 4(sp),a0   */
    0x20AF, 0x0008,                     /* move.l  8(sp),(a0) */
    0x7000,                             /* moveq   #0,d0      */
    0x4E75 };                           /* rts                */
static const uint16_t k68_store_same[] = { /* f(addr): *addr = *addr (value-preserving write probe) */
    0x206F, 0x0004,                     /* movea.l 4(sp),a0   */
    0x2010,                             /* move.l  (a0),d0    */
    0x2080,                             /* move.l  d0,(a0)    */
    0x4E75 };                           /* rts                */

static Ptr s_code;
static UniversalProcPtr lin, sum, call, ticks, load, store, store_same;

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
    load = place(&off, k68_load, sizeof k68_load);
    store = place(&off, k68_store, sizeof k68_store);
    store_same = place(&off, k68_store_same, sizeof k68_store_same);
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
static uint32_t sys_code(void) {
    uint8_t lib[] = "\x08" "Debugger", sym[] = "\x0A" "LLDebugStr", msg[256], cls = 0;
    ConnectionID c;
    Ptr main, addr = 0;
    if (GetSharedLibrary(lib, CST_OSTYPE('p', 'w', 'p', 'c'), kFindCFrag, &c, &main, msg) != noErr) return 0;
    if (FindSymbol(c, sym, &addr, &cls) != noErr || !addr) return 0;
    return cls == 2 ? *(volatile uint32_t *)addr : (uint32_t)addr;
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
    int32_t r = 0;

    /* Diagnostic (informational): which task exception handler is installed while 68K code runs,
     * unarmed and with the CST handler armed? (First full run: a 68K protection fault recursed in a
     * handler at 0x6F306E44 that was not the CST handler.) */
    UniversalProcPtr upp = NewRoutineDescriptor(g_tv_ppc_callback, CST_PROCINFO_C(1), kPowerPCISA);
    if (upp) {
        uint32_t native = (uint32_t)cst_peek_handler();
        (void)CallUniversalProc(call, CST_PROCINFO_C(2), (uint32_t)upp, CST_PEEK_MAGIC);
        uint32_t in68k = g_peek_handler, in68k_code = g_peek_code;
        static cst_jmpbuf jb;
        g_peek_handler = g_peek_code = 0;
        if (CST_TRY(jb) == 0) (void)CallUniversalProc(call, CST_PROCINFO_C(2), (uint32_t)upp, CST_PEEK_MAGIC);
        cst_disarm();
        uint32_t ours = (uint32_t)cst_handler_tvect();
        cst_log("  handler: native=%p; inside 68K unarmed=%p (code %p); inside 68K armed=%p (code %p); CST handler=%p (code %p)",
                native, in68k, in68k_code, g_peek_handler, g_peek_code, ours, *(volatile uint32_t *)ours);
        if (in68k_code) cst_locate_code("handler installed during 68K emulation", in68k_code);
        if (g_peek_code && g_peek_code != *(volatile uint32_t *)ours) cst_locate_code("armed handler during 68K emulation", g_peek_code);
        DisposeRoutineDescriptor(upp);
    }
    /* Diagnostic (informational): code at the PCs seen when a protected 68K store faults (candidate
     * F-24): the emulator core store at 0x68061034 (same on pm7500 and pmg3dt) and the recursive
     * kIllegalInstructionException at Emulator:RunEmulator+0x43C (0x6F306E44 on pm7500, 0x7B2BCE44 on
     * pmg3dt), located through CFM so the dump is valid on any machine. */
    uint32_t seen[2] = { 0x68061034u, 0 };
    {
        uint8_t lib[] = "\x08" "Emulator", sym[] = "\x0B" "RunEmulator", msg[256], cls = 0;
        ConnectionID c;
        Ptr main, a = 0;
        if (GetSharedLibrary(lib, CST_OSTYPE('p', 'w', 'p', 'c'), kFindCFrag, &c, &main, msg) == noErr &&
            FindSymbol(c, sym, &a, &cls) == noErr && a)
            seen[1] = (cls == 2 ? *(volatile uint32_t *)a : (uint32_t)a) + 0x43Cu;
    }
    for (unsigned i = 0; i < 2; i++) {
        if (!seen[i]) continue;
        volatile uint32_t *pc = (volatile uint32_t *)(seen[i] - 16u);
        if (CheckUserAccess((const void *)pc, 32, kReadReference) == noErr)
            cst_log("  code @%p: %x %x %x %x [%x] %x %x %x", seen[i] - 16u, pc[0], pc[1], pc[2], pc[3], pc[4], pc[5], pc[6], pc[7]);
        else
            cst_log("  code @%p: not user-readable (CheckUserAccess)", seen[i]);
    }
    if (seen[1]) cst_log("  Emulator:RunEmulator+0x43C = %p", seen[1]);

    ok &= cst_probe_68k("68K store into RW area", store, (uint32_t)(w + 4), 0x6800CAFEu, kUnknownException, &r);
    cst_log("  native view after 68K store: %x (expect 6800CAFE)", w[4]);
    ok &= w[4] == 0x6800CAFEu;
    w[5] = 0x0BB0BB0Bu;
    ok &= cst_probe_68k("68K load of native store", load, (uint32_t)(w + 5), 0, kUnknownException, &r);
    ok &= (uint32_t)r == 0x0BB0BB0Bu;

    ok &= SetAreaAccess(area, kMemoryReadOnly, kMemoryReadWrite) == noErr;
    ok &= cst_probe_68k("68K load from user-RO area", load, (uint32_t)(w + 4), 0, kUnknownException, &r);
    ok &= cst_probe_68k("68K store into user-RO area", store, (uint32_t)(w + 4), 0xDEADDEADu, CST_ANY_MEMORY_FAULT, &r);
    cst_log("  RO area word after faulting 68K store: %x (expect unchanged 6800CAFE)", w[4]);
    ok &= w[4] == 0x6800CAFEu;

    /* Mixed Mode must survive an exception taken inside 68K emulation and recovered natively. */
    uint32_t bad = lin_errors(200, 0x15151515u);
    cst_log("  post-fault sanity: 200 x 68K f(a,b) wrong=%u", bad);
    ok &= bad == 0;

    ok &= SetAreaAccess(area, kMemoryExcluded, kMemoryReadWrite) == noErr;
    ok &= cst_probe_68k("68K load from user-excluded area", load, (uint32_t)(w + 4), 0, CST_ANY_MEMORY_FAULT, &r);
    ok &= cst_probe_68k("68K store into user-excluded area", store, (uint32_t)(w + 4), 1, CST_ANY_MEMORY_FAULT, &r);
    ok &= SetAreaAccess(area, kMemoryReadWrite, kMemoryReadWrite) == noErr;
    ok &= w[4] == 0x6800CAFEu;
    ok &= DeleteArea(area) == noErr;

    uint32_t sys = sys_code();
    cst_log("  system code Debugger:LLDebugStr at %p", sys);
    if (sys) ok &= cst_probe_68k("68K value-preserving write to system code", store_same, sys, 0, CST_ANY_MEMORY_FAULT, &r);
    else ok = 0;

    /* A supervisor-only area: user excluded, privileged RW. */
    err = CreateArea(CurrentKernelProcessID(), kNoID, 0, 16u * KB, kMemoryExcluded, kMemoryReadWrite, 4096u, kZeroFill,
                     &base, &area);
    if (err == noErr) {
        ok &= cst_probe_68k("68K load from supervisor-only area", load, (uint32_t)base, 0, CST_ANY_MEMORY_FAULT, &r);
        ok &= DeleteArea(area) == noErr;
    } else ok = 0;

    bad = lin_errors(200, 0x15150000u);
    Ptr p = NewPtr(64 * KB);
    cst_log("  final sanity: 200 x 68K f(a,b) wrong=%u; NewPtr(64 KiB) %s", bad, p ? "ok" : "FAILED");
    ok &= bad == 0 && p;
    if (p) DisposePtr(p);
    return ok ? CST_PASS : CST_FAIL;
}
