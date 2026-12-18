/*
 * crash_test.c — Copland 3.2 Step-0 crash probe (LNUB experiment) — POLLING build.
 *
 * Standalone CFM application installed in "Mac OS Folder:Startup Items". It is the
 * PowerPC C99 analogue of the 68K CST-15(ii) fault helper, but self-contained (no
 * CST Runner, no "CST Go" trigger) and MARKER-ONLY: no Debugger import, no LLDebugStr.
 *
 * Launch order is made DETERMINISTIC (Claude 19:05), not left to timing: after writing
 * the "CRASH STARTED" marker this probe POLLS for the LNUB OFF app's "LNUB OFF RC"
 * marker — that app's proof it cleared the Low-Level Nub debug gate. Only once that
 * marker exists does it write "CRASH NOW" (flushed to the volume) and execute an illegal
 * instruction to take an unhandled exception. If the LNUB OFF marker does not appear
 * within ~60 s, it writes "LNUB MISSING" and crashes anyway, so the verdict shows the
 * gate was never cleared in time.
 *
 *   R1  (control, NO LNUB_OFF): polls ~60 s, writes LNUB MISSING, then crashes with the
 *       nub gate live -> the exception is routed to the nub, which blocks forever ->
 *       machine freeze. (The clean R1 already ran with the older grace-period build;
 *       Claude 19:05: no need to re-run R1.)
 *   R2-R4 (LNUB_OFF): the concurrently-launched LNUB OFF app clears the nub gate and
 *       writes "LNUB OFF RC" first; this probe detects it, writes "CRASH NOW", and the
 *       same crash is handled cleanly (the task gets an error per Study C §2.3; the
 *       system stays responsive).
 *
 * Because there is no LLDebugStr, the only host-visible signals are the marker files and
 * the resulting freeze / frame behaviour. "CRASH NOW" is flushed immediately before the
 * fault, so its presence proves execution reached the crash point AFTER the gate was
 * cleared (and "LNUB MISSING" proves it was not).
 *
 * Illegal-instruction encoding is pinned from tests/b3_stress_suite/guest/cst_probe.c
 * (cst_do_illegal) and the F-24 deep dive: reserved opcode 0x00000000 ->
 * kIllegalInstructionException. It is kept out-of-line in assembly so the compiler
 * cannot elide, reorder, or "optimise" it away.
 *
 * API provenance: every imported symbol is declared in cst.h and present in D11E4's
 * export tables (the CST Runner manifest cst_runner.json imports the same set; this
 * build simply drops LLDebugStr/Debugger entirely).
 */
#include "cst.h"

/* Reserved opcode 0x00000000 (illegal instruction), same idiom as cst_probe.c's cst_do_illegal. */
__asm__(
    ".text\n.align 2\n"
    ".globl crash_do_illegal\n.type crash_do_illegal,@function\n"
    "crash_do_illegal:\n  .long 0x00000000\n  blr\n.size crash_do_illegal,.-crash_do_illegal\n"
);
void crash_do_illegal(void);

/* Marker files (Pascal names), created in the app's current folder (Startup Items) via
 * FSMakeFSSpec(0,0,...) — the same folder the CST results file lands in. */
static const uint8_t kMarkerStartName[]   = "\x0D" "CRASH STARTED";   /* 13 chars */
static const char    kMarkerStartBody[]   = "CRASH_TEST: CRASH STARTED marker; polling for LNUB OFF\r\n";
static const uint8_t kMarkerNowName[]     = "\x09" "CRASH NOW";       /* 9 chars */
static const char    kMarkerNowBody[]     = "CRASH_TEST: CRASH NOW - LNUB OFF detected, executing illegal instruction\r\n";
static const uint8_t kMarkerMissingName[] = "\x0C" "LNUB MISSING";    /* 12 chars */
static const char    kMarkerMissingBody[] = "CRASH_TEST: LNUB MISSING - 60 s timeout, LNUB OFF never ran, crashing anyway\r\n";

/* The LNUB OFF app's proof marker (written after it clears the nub gate). We poll for
 * its EXISTENCE to make the launch order deterministic: crash only after the gate is
 * cleared. The numeric return code inside that marker is checked host-side by the runner.
 * Name kept distinct from the app's own "LNUB OFF" file (dupFNErr / busy-file race). */
static const uint8_t kLunubOffMarkerName[] = "\x0B" "LNUB OFF RC";    /* 11 chars */

/* Poll budget for the LNUB OFF marker: 3600 ticks ~ 60 s @ 60 Hz (Claude: "~60 s"). */
#define LNUB_POLL_TICKS 3600u

static int32_t crash_cstr_len(const char *s) {
    int32_t n = 0;
    while (s[n] != '\0') { n++; }
    return n;
}

/* Create/overwrite a marker file and flush it to the volume before returning. */
static void crash_write_marker(const uint8_t *pascal_name, const char *body) {
    FSSpec spec;
    OSErr err = FSMakeFSSpec(0, 0, pascal_name, &spec);
    if (err != noErr && err != fnfErr) { return; }
    err = FSpCreate(&spec, CST_OSTYPE('C','S','T','X'), CST_OSTYPE('T','E','X','T'), 0);
    if (err != noErr && err != dupFNErr) { return; }
    int16_t ref = 0;
    err = FSpOpenDF(&spec, fsRdWrPerm, &ref);
    if (err != noErr) { return; }
    (void)SetEOF(ref, 0);                                   /* truncate any stale marker */
    int32_t n = crash_cstr_len(body);
    (void)FSWrite(ref, &n, body);
    (void)FlushVol(0, spec.vRefNum);                        /* force to disk before we crash */
    (void)FSClose(ref);
}

void CrashTestMain(void) {
    EventRecord ev;
    FSSpec spec;

    crash_write_marker(kMarkerStartName, kMarkerStartBody);

    /* DETERMINISTIC launch order (Claude 19:05): poll for the LNUB OFF app's marker
     * (proof the nub gate was cleared) before crashing. Yield in WaitNextEvent so the
     * concurrently-launched LNUB OFF and LIVENESS keep running. Unsigned arithmetic makes
     * the TickCount wrap-around safe. FSMakeFSSpec == noErr means the marker exists. */
    uint32_t t0 = TickCount();
    int lunub_off_seen = 0;
    while (TickCount() - t0 < LNUB_POLL_TICKS) {            /* ~60 s @ 60 Hz */
        if (FSMakeFSSpec(0, 0, kLunubOffMarkerName, &spec) == noErr) {
            lunub_off_seen = 1;
            break;
        }
        WaitNextEvent(0, &ev, 30, 0);
    }

    if (lunub_off_seen) {
        /* Gate cleared first -> the crash will be handled cleanly. Flush before the fault
         * so its presence on the volume proves execution reached the crash point. */
        crash_write_marker(kMarkerNowName, kMarkerNowBody);
    } else {
        /* LNUB OFF never appeared within the budget -> record it and crash anyway so the
         * verdict shows the gate was never cleared (R1 control behaviour). */
        crash_write_marker(kMarkerMissingName, kMarkerMissingBody);
    }

    crash_do_illegal();                                     /* unhandled illegal instruction */

    /* Unreachable while the exception path works. If we get here, no exception was taken. */
    for (;;) { WaitNextEvent(0, &ev, 30, 0); }
}