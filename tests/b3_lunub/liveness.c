/*
 * liveness.c — Copland 3.2 Step-0 R2-R5 LIVENESS second-program app — POLLING build.
 *
 * Claude's 19:05 R2 design: "LIVENESS ... polls for the CRASH NOW marker, waits 10-15 s
 * more, then ... writes LIVENESS OK. A LIVENESS that runs before the crash proves
 * nothing." This app is the liveness witness. It is installed in "Mac OS Folder:Startup
 * Items" alongside LNUB OFF and CRASH TEST and is launched with them. It does NOT touch
 * the debug gate and imports no Debugger; it only proves the machine is still executing
 * tasks some time AFTER the crash probe has fired.
 *
 * Deterministic ordering (no reliance on launch order): LIVENESS POLLS for the "CRASH
 * NOW" marker that CRASH TEST writes immediately before the illegal instruction. Only
 * once it sees CRASH NOW does it wait ~12 s more (yielding in WaitNextEvent) and then
 * write "LIVENESS OK" (FlushVol). Reaching the ~12 s deadline after CRASH NOW means the
 * machine was still advancing TickCount / executing tasks AFTER the crash — it did not
 * freeze. If CRASH NOW never appears (e.g. the R1 control writes LNUB MISSING instead),
 * LIVENESS times out (~90 s) and writes no marker: the absence of LIVENESS OK is the
 * signal.
 *
 * Discrimination:
 *   - Nub gate LIVE (freeze): the crash routes the exception to the nub and the machine
 *     stops. CRASH NOW was flushed before the fault, so LIVENESS still sees it, then its
 *     ~12 s TickCount deadline NEVER advances (the clock is stopped) -> "LIVENESS OK" is
 *     NEVER written. OK absent == machine stopped at the crash.
 *   - Nub gate cleared (R2 treatment): the crash is handled cleanly and the machine keeps
 *     running tasks. LIVENESS sees CRASH NOW, its deadline advances, and it writes
 *     "LIVENESS OK". OK present == system still alive ~12 s after the crash fired.
 *
 * NOTE (window): Claude's pass criterion also asks for a visible LIVENESS window in a
 * screenshot. The guest CFM surface declared in cst.h exposes no Window Manager /
 * QuickDraw calls, no guest code in this repo creates a window, and the app's resource
 * fork (built by mkcfmapp) holds only cfrg/SIZE — a window would need a WDEF/DLOG
 * resource plus unverified Window Manager imports, and a failed window call could kill
 * this witness before it records liveness. R2 therefore proves liveness via the LIVENESS
 * OK marker + a changing frame + a moving cursor (host-side probe); a true window is
 * flagged to Claude as a follow-up rather than risked blind.
 *
 * API provenance: every imported symbol is declared in cst.h and present in D11E4's
 * export tables (same set the CST Runner and CRASH TEST import; TickCount/WaitNextEvent
 * from InterfaceLib exactly as in crash_test.c).
 */
#include "cst.h"

/* Marker file (Pascal name), created in the app's current folder (Startup Items) via
 * FSMakeFSSpec(0,0,...) — the same folder the other LNUB apps' markers land in. */
static const uint8_t kMarkerOkName[] = "\x0B" "LIVENESS OK";          /* 11 chars */
static const char    kMarkerOkBody[] = "LIVENESS: OK - system still executing tasks ~12 s after CRASH NOW\r\n";

/* The CRASH TEST marker we wait for before proving liveness. */
static const uint8_t kMarkerCrashNowName[] = "\x09" "CRASH NOW";      /* 9 chars */

/* Budgets (60 Hz): ~90 s to see CRASH NOW; ~12 s post-crash liveness deadline. */
#define CRASHNOW_POLL_TICKS 5400u   /* ~90 s @ 60 Hz */
#define LIVENESS_WAIT_TICKS  720u   /* ~12 s @ 60 Hz */

static int32_t liveness_cstr_len(const char *s) {
    int32_t n = 0;
    while (s[n] != '\0') { n++; }
    return n;
}

/* Create/overwrite a marker file and flush it to the volume before returning. */
static void liveness_write_marker(const uint8_t *pascal_name, const char *body) {
    FSSpec spec;
    OSErr err = FSMakeFSSpec(0, 0, pascal_name, &spec);
    if (err != noErr && err != fnfErr) { return; }
    err = FSpCreate(&spec, CST_OSTYPE('C','S','T','X'), CST_OSTYPE('T','E','X','T'), 0);
    if (err != noErr && err != dupFNErr) { return; }
    int16_t ref = 0;
    err = FSpOpenDF(&spec, fsRdWrPerm, &ref);
    if (err != noErr) { return; }
    (void)SetEOF(ref, 0);                                   /* truncate any stale marker */
    int32_t n = liveness_cstr_len(body);
    (void)FSWrite(ref, &n, body);
    (void)FlushVol(0, spec.vRefNum);                        /* force to disk */
    (void)FSClose(ref);
}

void LivenessMain(void) {
    EventRecord ev;
    FSSpec spec;

    /* 1) Poll for "CRASH NOW" (the crash probe's last flush before the fault). Yield in
     *    WaitNextEvent throughout. If it never appears, exit with no marker. */
    uint32_t t0 = TickCount();
    int crash_now_seen = 0;
    while (TickCount() - t0 < CRASHNOW_POLL_TICKS) {       /* ~90 s @ 60 Hz */
        if (FSMakeFSSpec(0, 0, kMarkerCrashNowName, &spec) == noErr) {
            crash_now_seen = 1;
            break;
        }
        WaitNextEvent(0, &ev, 30, 0);
    }
    if (!crash_now_seen) {
        return;   /* no crash to witness (e.g. R1 control wrote LNUB MISSING); no marker */
    }

    /* 2) Wait ~12 s MORE (chunked WaitNextEvent against a TickCount deadline) so the
     *    witness covers time AFTER the crash. If the machine froze at the crash, the
     *    clock stops, this never completes, and OK is never written. */
    uint32_t t1 = TickCount();
    while (TickCount() - t1 < LIVENESS_WAIT_TICKS) {       /* ~12 s @ 60 Hz */
        WaitNextEvent(0, &ev, 30, 0);
    }

    /* 3) Deadline reached => the system was still running tasks ~12 s after CRASH NOW. */
    liveness_write_marker(kMarkerOkName, kMarkerOkBody);
    /* Terminate; the marker is the evidence. */
}