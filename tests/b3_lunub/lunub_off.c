/*
 * lunub_off.c — Copland 3.2 Step-0 R2–R5 LNUB_OFF startup app.
 *
 * Clears the Low-Level Nub debug gate by calling the Kernel library's
 * KernelDebugUtil entry point with the 'LNUB' selector-0 block, so a later
 * unhandled exception in a TASK is handled cleanly (returns an error to the
 * task) instead of being routed to the nub — which would block forever trying
 * to connect to a debugger host that never answers (the R1 freeze).
 *
 * Calling convention / block layout — VERIFIED from _scKernelDebugUtil
 * (kc_sec0 offset 0xa6c8, Ghidra 0x1000C A6C8; see kc_sec0_full.dis line 10674):
 *   - arg1 (r3) = selector; MUST be 0, else the routine returns -50.
 *   - arg2 (r4) = pointer to the block; the kernel copies it with its helper
 *     at 0x4414 entered on the WORD path (bl 0x4414 with li r5,6) = 6 words
 *     = 24 bytes, so the block must be >= 24 bytes and 4-aligned.
 *   - word 0 of the copy must equal 'LNUB' (0x4C4E5542; built in-register as
 *     li r6,21826 + addis r6,r6,19534), else an error path is taken.
 *   - word 1 (lwz r3,4(r7)) is the flags value handed to
 *     ConfigureLowLevelNub (bl 0x54a34); bit 0 = nub enable, so 0 clears it.
 *   - returns 0 on success.
 * Per the 2026-12-16 15:05 ruling the block is 24 bytes, 4-aligned:
 *   { 'LNUB', 0x00000000, 0, 0, 0, 0 }
 *
 * This app is installed in "Mac OS Folder:Startup Items" and is launched
 * concurrently with the crash probe. It runs once: it clears the gate, writes
 * a marker (host-side evidence that the call was issued and its result), then
 * terminates. The gate byte is kernel-global, so the nub stays off afterwards.
 *
 * There is intentionally NO Debugger import here (marker-only, like the clean
 * crash probe) so this app cannot itself confound crash detection.
 */
#include "cst.h"

/* 24-byte, 4-aligned Low-Level Nub configuration block (see header comment). */
typedef struct {
    uint32_t magic;        /* 'LNUB' = 0x4C4E5542 */
    uint32_t flags;        /* bit 0 = nub enable; 0 = OFF */
    uint32_t reserved[4];  /* must be 0 */
} LNUBBlock;

/* Kernel library entry point. NOT declared in cst.h: it is exported by the
 * "Kernel" library (tvect sec1 KernelDebugUtil), not InterfaceLib. */
extern OSErr KernelDebugUtil(int selector, LNUBBlock *block);

/* Marker so the host can prove this app ran and whether the gate-clear call
 * succeeded. Created in the app's current folder (Startup Items) via
 * FSMakeFSSpec(0,0,...), exactly as the crash probe does. The body carries the
 * NUMERIC return code (Claude's 18:05 pass criterion: "return code 0").
 *
 * The marker name is "LNUB OFF RC", deliberately DIFFERENT from the app's own
 * HFS name "LNUB OFF": the app and its marker share the Startup Items folder,
 * so an identical name would make FSpCreate hit the app's own file (dupFNErr)
 * and FSpOpenDF would then try to overwrite the running app — a busy-file race
 * that could silently lose the rc evidence. A distinct name keeps the app file
 * intact and the marker write unambiguous. (CRASH TEST / LIVENESS already use
 * distinct marker names; this matches that convention.) */
static const uint8_t kLunubOffName[] = "\x0B" "LNUB OFF RC";   /* 11 chars */
static const char kLunubOffPrefix[]     = "LNUB_OFF: KernelDebugUtil(0,{'LNUB',0,..}) -> rc=";
static const char kLunubOffCleared[]    = "; nub gate cleared\r\n";
static const char kLunubOffNotCleared[] = "; nub gate NOT cleared\r\n";

static int32_t lunub_cstr_len(const char *s) {
    int32_t n = 0;
    while (s[n] != '\0') { n++; }
    return n;
}

/* Copy src into dst (NUL-terminated); returns bytes copied. */
static int32_t lunub_copy(char *dst, const char *src) {
    int32_t n = 0;
    while (src[n] != '\0') { dst[n] = src[n]; n++; }
    dst[n] = '\0';
    return n;
}

/* Format signed 32-bit v as decimal into out (NUL-terminated); freestanding,
 * no printf. Returns number of characters written. */
static int32_t lunub_fmt_s32(int32_t v, char *out) {
    char tmp[12];              /* digits, least-significant first */
    int32_t ndig = 0;
    int32_t pos = 0;
    uint32_t u;
    if (v < 0) {
        u = (uint32_t)(-(v + 1)) + 1u;   /* magnitude; safe for INT32_MIN */
        out[pos++] = '-';
    } else {
        u = (uint32_t)v;
    }
    if (u == 0u) { tmp[ndig++] = '0'; }
    while (u > 0u) { tmp[ndig++] = (char)('0' + (u % 10u)); u /= 10u; }
    while (ndig > 0) { out[pos++] = tmp[--ndig]; }
    out[pos] = '\0';
    return pos;
}

/* Create/overwrite a marker file and flush it to the volume before returning. */
static void lunub_write_marker(const uint8_t *pascal_name, const char *body) {
    FSSpec spec;
    OSErr err = FSMakeFSSpec(0, 0, pascal_name, &spec);
    if (err != noErr && err != fnfErr) { return; }
    err = FSpCreate(&spec, CST_OSTYPE('C','S','T','X'), CST_OSTYPE('T','E','X','T'), 0);
    if (err != noErr && err != dupFNErr) { return; }
    int16_t ref = 0;
    err = FSpOpenDF(&spec, fsRdWrPerm, &ref);
    if (err != noErr) { return; }
    (void)SetEOF(ref, 0);                                   /* truncate any stale marker */
    int32_t n = lunub_cstr_len(body);
    (void)FSWrite(ref, &n, body);
    (void)FlushVol(0, spec.vRefNum);                        /* force to disk */
    (void)FSClose(ref);
}

void LNUBOFFMain(void) {
    LNUBBlock block;
    block.magic       = 0x4C4E5542u;   /* 'LNUB' */
    block.flags       = 0x00000000u;   /* nub OFF (bit 0 clear) */
    block.reserved[0] = 0;
    block.reserved[1] = 0;
    block.reserved[2] = 0;
    block.reserved[3] = 0;

    OSErr err = KernelDebugUtil(0, &block);

    /* Build the marker body: fixed prefix + NUMERIC return code + outcome,
     * e.g. "LNUB_OFF: KernelDebugUtil(0,{'LNUB',0,..}) -> rc=0; nub gate
     * cleared". The numeric rc is what the host reads as the pass signal. */
    char body[128];
    int32_t n = lunub_copy(body, kLunubOffPrefix);
    n += lunub_fmt_s32((int32_t)err, body + n);
    lunub_copy(body + n, (err == 0) ? kLunubOffCleared : kLunubOffNotCleared);

    /* Record the outcome (host-side evidence the gate-clear was issued). */
    lunub_write_marker(kLunubOffName, body);
    /* Terminate; the gate byte is kernel-global so the nub stays off. */
}