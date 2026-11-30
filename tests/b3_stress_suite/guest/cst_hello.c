/*
 * cst_hello.c — Copland Stress Suite (CST) pipeline probe.
 * Smallest possible in-guest PowerPC application: reports one line to the host through the
 * D11E4 Low-Level Nub (LLDebugStr, Debugger library) and returns, which ends the process.
 */
extern void LLDebugStr(const unsigned char *debuggerMsg);

static const unsigned char kHello[] = "\x1b[CST] HELLO cst_hello alive";

void CST_HelloMain(void) {
    LLDebugStr(kHello);
}
