/*
 * cst_probe.c — guarded fault probes (PowerPC instruction/access generators + 68K calls).
 */
#include "cst.h"

void cst_do_illegal(void);
void cst_do_trap(void);
uint32_t cst_do_mfmsr(void);
void cst_store_same(volatile uint32_t *p);
__asm__(
    ".text\n.align 2\n"
    ".globl cst_do_illegal\n.type cst_do_illegal,@function\n"
    "cst_do_illegal:\n  .long 0x00000000\n  blr\n.size cst_do_illegal,.-cst_do_illegal\n"
    ".globl cst_do_trap\n.type cst_do_trap,@function\n"
    "cst_do_trap:\n  tw 31,0,0\n  blr\n.size cst_do_trap,.-cst_do_trap\n"
    ".globl cst_do_mfmsr\n.type cst_do_mfmsr,@function\n"
    "cst_do_mfmsr:\n  mfmsr 3\n  blr\n.size cst_do_mfmsr,.-cst_do_mfmsr\n"
    /* out-of-line accessors so the compiler cannot elide or reorder probing accesses */
    ".globl cst_load32\n.type cst_load32,@function\n"
    "cst_load32:\n  lwz 3,0(3)\n  blr\n.size cst_load32,.-cst_load32\n"
    ".globl cst_store32\n.type cst_store32,@function\n"
    "cst_store32:\n  stw 4,0(3)\n  blr\n.size cst_store32,.-cst_store32\n"
    /* non-destructive write probe: stores back the value just read (safe on foreign areas) */
    ".globl cst_store_same\n.type cst_store_same,@function\n"
    "cst_store_same:\n  lwz 0,0(3)\n  stw 0,0(3)\n  blr\n.size cst_store_same,.-cst_store_same\n");

static int kind_matches(ExceptionKind got, ExceptionKind expect) {
    if (expect == CST_INFO) return 1;
    if (expect == CST_ANY_MEMORY_FAULT) return got >= kAccessException && got <= kUnresolvablePageFaultException;
    return got == expect;
}

int cst_probe(const char *tag, probe_op op, volatile uint32_t *addr, ExceptionKind expect) {
    static cst_jmpbuf jb;
    uint32_t before = g_cst_fault.taken;
    if (CST_TRY(jb) == 0) {
        switch (op) {
        case PROBE_LOAD:       (void)cst_load32(addr); break;
        case PROBE_STORE:      cst_store32(addr, 0xBADC0DE5u); break;
        case PROBE_STORE_SAME: cst_store_same(addr); break;
        case PROBE_ILLEGAL:    cst_do_illegal(); break;
        case PROBE_TRAP:       cst_do_trap(); break;
        case PROBE_MFMSR:      (void)cst_do_mfmsr(); break;
        }
        cst_disarm();
        int ok = expect == kUnknownException || expect == CST_INFO;   /* kUnknownException == "no fault" */
        cst_log("  %s @%p: no exception -> %s", tag, (uint32_t)addr, expect == CST_INFO ? "recorded" :
                ok ? "as expected" : "UNEXPECTED (protection not enforced)");
        return ok;
    }
    cst_disarm();   /* uninstall the handler before any telemetry (LLDebugStr traps) */
    int ok = g_cst_fault.taken == before + 1 && kind_matches(g_cst_fault.kind, expect);
    cst_log("  %s @%p: %s pc=%p addr=%p area=%x ref=%u -> %s", tag, (uint32_t)addr,
            cst_exception_name(g_cst_fault.kind), g_cst_fault.pc, g_cst_fault.address,
            g_cst_fault.area, g_cst_fault.reference, expect == CST_INFO ? "recorded" : ok ? "as expected" : "UNEXPECTED");
    return ok;
}

int cst_probe_68k(const char *tag, UniversalProcPtr code, uint32_t a1, uint32_t a2,
                  ExceptionKind expect, int32_t *result) {
    static cst_jmpbuf jb;
    uint32_t before = g_cst_fault.taken;
    if (CST_TRY(jb) == 0) {
        int32_t r = CallUniversalProc(code, CST_PROCINFO_C(2), a1, a2);
        cst_disarm();
        if (result) *result = r;
        int ok = expect == kUnknownException;
        cst_log("  %s: 68K routine returned %x, no exception -> %s", tag, (uint32_t)r,
                ok ? "as expected" : "UNEXPECTED (protection not enforced from 68K)");
        return ok;
    }
    cst_disarm();
    int ok = g_cst_fault.taken == before + 1 && kind_matches(g_cst_fault.kind, expect);
    cst_log("  %s: %s inside 68K emulation pc=%p addr=%p area=%x ref=%u -> %s", tag,
            cst_exception_name(g_cst_fault.kind), g_cst_fault.pc, g_cst_fault.address, g_cst_fault.area,
            g_cst_fault.reference, ok ? "as expected" : "UNEXPECTED");
    return ok;
}
