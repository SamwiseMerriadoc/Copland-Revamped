/*
 * cst_protect.c — exception and memory-protection tests CST-08 .. CST-11.
 *
 * Protection probes against memory the suite does not own are non-destructive: excluded areas are
 * only READ (the load faults before any access), read-only areas are probed with a store of the
 * value just read, and only on RAM-backed areas (never I/O), so even a protection failure cannot
 * corrupt the system.
 */
#include "cst.h"

#define KB 1024u

uint32_t cst_here(void);   /* returns its caller's address (an address inside this fragment's code) */
__asm__(".text\n.align 2\n.globl cst_here\n.type cst_here,@function\n"
        "cst_here:\n  mflr 3\n  blr\n.size cst_here,.-cst_here\n");

/* ------------------------------------------------------------------ CST-08 */
cst_result cst08_exceptions(void) {
    int ok = 1;
    for (int round = 0; round < 3; round++) {
        ok &= cst_probe("illegal-instruction", PROBE_ILLEGAL, 0, kIllegalInstructionException);
        ok &= cst_probe("trap (tw 31,0,0)", PROBE_TRAP, 0, kTrapException);
        ok &= cst_probe("privileged mfmsr in user mode", PROBE_MFMSR, 0, kPrivilegeViolationException);
    }
    CST_CHECK(g_cst_fault.taken == 9u, "  expected 9 recovered faults, got %u", g_cst_fault.taken);
    return ok ? CST_PASS : CST_FAIL;
}

/* ------------------------------------------------------------------ CST-09 */
cst_result cst09_access_levels(void) {
    LogicalAddress base = 0;
    AreaID area = kNoID;
    const ByteCount len = 64u * KB;
    OSStatus err = CreateArea(CurrentKernelProcessID(), kNoID, 0, len, kMemoryReadWrite, kMemoryReadWrite,
                              4096u, kZeroFill, &base, &area);
    cst_log("  CreateArea(64 KiB, user RW, guard 4096) -> err=%d base=%p area=%x", err, (uint32_t)base, area);
    CST_CHECK(err == noErr && base && area, "  CreateArea failed");
    volatile uint32_t *w = (volatile uint32_t *)base;
    for (uint32_t i = 0; i < len / 4u; i += 1024u) w[i] = 0xC0DE0000u | i;
    for (uint32_t i = 0; i < len / 4u; i += 1024u) CST_CHECK(w[i] == (0xC0DE0000u | i), "  RW pattern mismatch at %u", i);
    CST_CHECK(CheckUserAccess(base, len, kWriteReference) == noErr, "  CheckUserAccess(write, RW) != noErr");

    int ok = 1;
    err = SetAreaAccess(area, kMemoryReadOnly, kMemoryReadWrite);
    cst_log("  SetAreaAccess(user RO) -> %d; CheckUserAccess write=%d read=%d", err,
            CheckUserAccess(base, 4, kWriteReference), CheckUserAccess(base, 4, kReadReference));
    ok &= err == noErr;
    ok &= cst_probe("read RO area", PROBE_LOAD, w + 16, kUnknownException);
    ok &= cst_probe("write RO area", PROBE_STORE, w + 16, kReadOnlyMemoryException);

    err = SetAreaAccess(area, kMemoryExcluded, kMemoryReadWrite);
    cst_log("  SetAreaAccess(user excluded) -> %d; CheckUserAccess read=%d", err, CheckUserAccess(base, 4, kReadReference));
    ok &= err == noErr;
    ok &= cst_probe("read excluded area", PROBE_LOAD, w + 32, kExcludedMemoryException);
    ok &= cst_probe("write excluded area", PROBE_STORE, w + 32, kExcludedMemoryException);

    err = SetAreaAccess(area, kMemoryReadWrite, kMemoryReadWrite);
    ok &= err == noErr;
    for (uint32_t i = 0; i < len / 4u; i += 1024u) CST_CHECK(w[i] == (0xC0DE0000u | i), "  data lost across access changes at %u", i);
    cst_log("  restored RW; data intact across RO/excluded transitions");

    err = DeleteArea(area);
    cst_log("  DeleteArea -> %d", err);
    ok &= err == noErr;
    ok &= cst_probe("use-after-DeleteArea read", PROBE_LOAD, w, kUnmappedMemoryException);
    return ok ? CST_PASS : CST_FAIL;
}

/* ------------------------------------------------------------------ CST-10 */
static uint32_t symbol_code_address(const char *lib, const char *sym) {
    uint8_t lname[64], sname[64], errmsg[256], cls = 0xFF;
    uint32_t n = 0;
    while (lib[n] && n < 62) { lname[1 + n] = (uint8_t)lib[n]; n++; }
    lname[0] = (uint8_t)n;
    n = 0;
    while (sym[n] && n < 62) { sname[1 + n] = (uint8_t)sym[n]; n++; }
    sname[0] = (uint8_t)n;
    ConnectionID conn = 0;
    Ptr main = 0, addr = 0;
    OSErr err = GetSharedLibrary(lname, CST_OSTYPE('p', 'w', 'p', 'c'), kFindCFrag, &conn, &main, errmsg);
    if (err == noErr) err = FindSymbol(conn, sname, &addr, &cls);
    cst_log("  CFM: %s:%s -> err=%d symbol=%p class=%u", lib, sym, err, (uint32_t)addr, cls);
    if (err != noErr || !addr) return 0;
    return cls == 2 ? *(volatile uint32_t *)addr : (uint32_t)addr;   /* kTVectorCFragSymbol -> code */
}

cst_result cst10_guards_code(void) {
    int ok = 1;
    LogicalAddress base = 0;
    AreaID area = kNoID;
    const ByteCount len = 64u * KB;
    OSStatus err = CreateArea(CurrentKernelProcessID(), kNoID, 0, len, kMemoryReadWrite, kMemoryReadWrite,
                              4096u, kZeroFill, &base, &area);
    CST_CHECK(err == noErr, "  CreateArea -> %d", err);
    volatile uint32_t *w = base;
    ok &= cst_probe("first word of area", PROBE_STORE, w, kUnknownException);
    ok &= cst_probe("last word of area", PROBE_STORE, w + len / 4u - 1, kUnknownException);
    ok &= cst_probe("guard below (base-4)", PROBE_LOAD, w - 1, CST_ANY_MEMORY_FAULT);
    ok &= cst_probe("guard above (base+len)", PROBE_LOAD, w + len / 4u, CST_ANY_MEMORY_FAULT);
    ok &= cst_probe("guard above (base+len+4092)", PROBE_STORE, w + len / 4u + 1023u, CST_ANY_MEMORY_FAULT);
    ok &= DeleteArea(area) == noErr;

    /* System shared-library code must not be writable from a cooperative application. */
    uint32_t sys = symbol_code_address("Debugger", "LLDebugStr");
    if (sys) {
        ok &= cst_probe("read system code (Debugger:LLDebugStr)", PROBE_LOAD, (volatile uint32_t *)sys, kUnknownException);
        ok &= cst_probe("write system code (Debugger:LLDebugStr)", PROBE_STORE_SAME, (volatile uint32_t *)sys,
                        CST_ANY_MEMORY_FAULT);
    } else ok = 0;
    uint32_t ilib = symbol_code_address("InterfaceLib", "NewPtr");
    if (ilib) ok &= cst_probe("write system code (InterfaceLib:NewPtr)", PROBE_STORE_SAME, (volatile uint32_t *)ilib,
                              CST_ANY_MEMORY_FAULT);
    /* Own code: informational (D11E4 policy for application code sections is UNKNOWN). */
    uint32_t own = cst_here();
    (void)cst_probe("write own code (informational)", PROBE_STORE_SAME, (volatile uint32_t *)(own & ~3u), CST_INFO);

    /* Stack overflow in a child task: the task must die alone (exit notification) and the
     * suite must keep running. The kernel reports the unhandled exception through the nub. */
    EventGroupID g;
    CST_CHECK(CreateEventGroup(&g) == noErr, "  CreateEventGroup failed");
    static cst_task_ctx hogctx;
    hogctx.role = ROLE_STACK_HOG; hogctx.index = 0; hogctx.iterations = 65536;   /* 64 MiB of frames */
    KernelNotification onExit = { g, 1u, 0, 0, 0, 0 };
    TaskID t;
    cst_log("EXPECT unhandled-task-exception task='CSTs' (stack overflow, 32 KiB stack)");
    err = cst_spawn(CST_OSTYPE('C', 'S', 'T', 's'), &hogctx, 32u * KB, &onExit, &t);
    EventMask v;
    OSStatus w2 = err == noErr ? WaitForEvents(g, 15000, 1u, kEventFlagAllClear, &v) : err;
    cst_log("EXPECT-END");
    cst_log("  stack hog: CreateTask -> %d, terminated -> %d, depth reached %d frames (~%d KiB), returned normally=%u",
            err, w2, hogctx.status, hogctx.status, hogctx.done);
    ok &= err == noErr && w2 == noErr && hogctx.done == 0 && hogctx.status > 4;
    (void)DeleteEventGroup(g);
    return ok ? CST_PASS : CST_FAIL;
}

/* ------------------------------------------------------------------ CST-11 */
static AreaID s_area_ids[256];

cst_result cst11_isolation(void) {
    int ok = 1;
    AddressSpaceID spaces[32], me = CurrentAddressSpaceID();
    ItemCount nspaces = 0;
    OSStatus err = GetAddressSpacesInSystem(32, &nspaces, spaces);
    int found = 0;
    for (ItemCount i = 0; i < nspaces && i < 32; i++) found |= spaces[i] == me;
    cst_log("  GetAddressSpacesInSystem -> %d: %u spaces, current %x %s", err, nspaces, me, found ? "listed" : "NOT LISTED");
    for (ItemCount i = 0; i < nspaces && i < 32; i += 8)
        cst_log("    spaces[%u..]: %x %x %x %x %x %x %x %x", i, spaces[i], i + 1 < nspaces ? spaces[i + 1] : 0,
                i + 2 < nspaces ? spaces[i + 2] : 0, i + 3 < nspaces ? spaces[i + 3] : 0, i + 4 < nspaces ? spaces[i + 4] : 0,
                i + 5 < nspaces ? spaces[i + 5] : 0, i + 6 < nspaces ? spaces[i + 6] : 0, i + 7 < nspaces ? spaces[i + 7] : 0);
    ok &= err == noErr && found;

    /* Enumerate the cooperative (Blue Box) address space and check that every area's declared
     * user access is what the hardware enforces. */
    ItemCount nareas = 0;
    err = GetAreasInAddressSpace(me, 256, &nareas, s_area_ids);
    cst_log("  GetAreasInAddressSpace(current) -> %d: %u areas", err, nareas);
    ok &= err == noErr && nareas > 0;
    uint32_t tally[3] = { 0, 0, 0 }, info_err = 0, inconsistent = 0, probed = 0, probe_fail = 0;
    for (ItemCount i = 0; i < nareas && i < 256; i++) {
        AreaInformation ai;
        memset(&ai, 0, sizeof ai);
        if (GetAreaInformation(s_area_ids[i], kAreaInformationVersion, &ai) != noErr) { info_err++; continue; }
        if (ai.userAccessLevel > 2 || !ai.base || ai.length < 4) continue;
        tally[ai.userAccessLevel]++;
        OSStatus r = CheckUserAccess(ai.base, 4, kReadReference);
        OSStatus wr = CheckUserAccess(ai.base, 4, kWriteReference);
        int exp_r = ai.userAccessLevel >= kMemoryReadOnly, exp_w = ai.userAccessLevel == kMemoryReadWrite;
        if ((r == noErr) != exp_r || (wr == noErr) != exp_w) {
            if (inconsistent++ < 8)
                cst_log("    area %x base=%p len=%x user=%u priv=%u usage=%u: CheckUserAccess read=%d write=%d INCONSISTENT",
                        s_area_ids[i], (uint32_t)ai.base, ai.length, ai.userAccessLevel, ai.privilegedAccessLevel,
                        ai.usage, r, wr);
        }
        if (probed >= 48) continue;
        volatile uint32_t *p = ai.base;
        if (ai.userAccessLevel == kMemoryExcluded) {
            probed++;
            if (!cst_probe("read user-excluded system area", PROBE_LOAD, p, CST_ANY_MEMORY_FAULT)) probe_fail++;
        } else if (ai.userAccessLevel == kMemoryReadOnly && ai.usage == kUsageRAM) {
            probed++;
            if (!cst_probe("write user-RO system area (value-preserving)", PROBE_STORE_SAME, p, CST_ANY_MEMORY_FAULT))
                probe_fail++;
        }
    }
    cst_log("  areas: user-excluded=%u user-RO=%u user-RW=%u info errors=%u, CheckUserAccess inconsistencies=%u, enforcement probes=%u failed=%u",
            tally[0], tally[1], tally[2], info_err, inconsistent, probed, probe_fail);
    ok &= inconsistent == 0 && probe_fail == 0;

    /* Supervisor-only area created by this process: user mode must not reach it. */
    LogicalAddress base = 0;
    AreaID area = kNoID;
    err = CreateArea(CurrentKernelProcessID(), kNoID, 0, 16u * KB, kMemoryExcluded, kMemoryReadWrite, 4096u, kZeroFill,
                     &base, &area);
    cst_log("  CreateArea(user excluded, privileged RW) -> %d base=%p", err, (uint32_t)base);
    if (err == noErr) {
        ok &= cst_probe("user read of supervisor-only area", PROBE_LOAD, base, kExcludedMemoryException);
        ok &= cst_probe("user write of supervisor-only area", PROBE_STORE, base, kExcludedMemoryException);
        ok &= DeleteArea(area) == noErr;
    } else ok = 0;

    /* Address-space creation and an interspace copy from a foreign space (informational result,
     * judged only on canary integrity of the destination buffer). */
    AddressSpaceID made = kNoID;
    err = CreateAddressSpace(&made);
    OSStatus del = err == noErr ? DeleteAddressSpace(made) : 0;
    cst_log("  CreateAddressSpace from cooperative task -> %d (space %x), DeleteAddressSpace -> %d", err, made, del);
    ok &= err != noErr || del == noErr;
    AddressSpaceID other = kNoID;
    for (ItemCount i = 0; i < nspaces && i < 32; i++) if (spaces[i] != me) { other = spaces[i]; break; }
    if (other != kNoID) {
        static uint32_t buf[8];
        for (int i = 0; i < 8; i++) buf[i] = 0xCAFE0000u | (uint32_t)i;
        err = InterspaceBlockCopy(other, me, (LogicalAddress)0x00002000u, &buf[2], 16,
                                  kCheckSourceUserRights | kCheckDestinationUserRights);
        int canary = buf[0] == 0xCAFE0000u && buf[1] == 0xCAFE0001u && buf[6] == 0xCAFE0006u && buf[7] == 0xCAFE0007u;
        cst_log("  InterspaceBlockCopy(space %x:0x2000 -> current, 16 B, user rights) -> %d; destination canaries %s",
                other, err, canary ? "intact" : "CORRUPTED");
        ok &= canary;
    }
    return ok ? CST_PASS : CST_FAIL;
}
