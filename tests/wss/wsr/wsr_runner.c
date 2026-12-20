/*
 * wsr_runner.c — WS-R in-guest runner: resource fuzzing on file open (Whole-System Suite, ADR-0012;
 * design §4.2; built 2026-12-20).
 *
 * Takes the place of cst_suite.c in the CST runner framework (tests/b3_stress_suite/guest/), as
 * tests/mt_probe does: the runtime (CST_Main) supplies logging through the Low-Level Nub, the
 * "CST Results" file and the fault catcher; this file supplies three tests.
 *
 *   WSR-01  the control file (":WSR Cases:control") opens, its 'STR ' 128 reads back, it closes.
 *   WSR-02  every file named in ":WSR Cases:WSR List" (written by tools/host/wssrsrc): HOpenResFile
 *           read-only, then every resource loaded with Get1IndResource (at most 32 types x 16 each),
 *           then CloseResFile. One "BEGIN-FILE" line before the open, so a run that dies names the
 *           file; one "FILE" line after it.
 *   WSR-03  the control file again: the Resource Manager still works after the cases.
 *
 * A fault in this task (for example inside the Resources library) is caught, logged with its kind and
 * addresses, and the file is FAIL; the loop goes on. A fault in another task (the resource server)
 * cannot be caught here: the host sees it as a nub halt or an unhandled-exception message, and
 * `wssrsrc verdict` fails the run. Any return code from the open is acceptable (design §4.2: the open
 * returns noErr or an error code); only a fault, or a control file that no longer reads, fails.
 */
#include "../../b3_stress_suite/guest/cst.h"

typedef uint32_t ResType;

extern int16_t HOpenResFile(int16_t vRefNum, int32_t dirID, const uint8_t *fileName, int8_t permission);
extern void    CloseResFile(int16_t refNum);
extern OSErr   ResError(void);
extern int16_t CurResFile(void);
extern void    UseResFile(int16_t refNum);
extern int16_t Count1Types(void);
extern void    Get1IndType(ResType *theType, int16_t index);
extern int16_t Count1Resources(ResType theType);
extern Handle  Get1IndResource(ResType theType, int16_t index);
extern Handle  Get1Resource(ResType theType, int16_t theID);
extern void    ReleaseResource(Handle theResource);

#define WSR_ROOT_DIR 2 /* the volume's root folder */
#define WSR_MAX_TYPES 32
#define WSR_MAX_PER_TYPE 16

static int16_t g_vref;

/* ":WSR Cases:" + name as a Pascal string. */
static void case_path(uint8_t *p, const char *name)
{
    static const char dir[] = ":WSR Cases:";
    int n = 0;
    for (int i = 0; dir[i]; i++)
        p[1 + n++] = (uint8_t)dir[i];
    for (int i = 0; name[i] && n < 62; i++)
        p[1 + n++] = (uint8_t)name[i];
    p[0] = (uint8_t)n;
}

/* The volume the runner sits on: from the runtime's own "CST Results" file in Startup Items. */
static void locate_volume(void)
{
    static const uint8_t rname[] = "\x0B" "CST Results";
    FSSpec spec;
    OSErr e = FSMakeFSSpec(0, 0, rname, &spec);
    g_vref = e == noErr ? spec.vRefNum : 0;
    cst_log("WSR volume vRefNum=%d (FSMakeFSSpec %d)", g_vref, e);
}

typedef struct {
    OSErr open_err, last_err;
    int16_t ref;
    int types, res, loaded;
    uint32_t bytes;
    int control_ok;
} wsr_out;

/* Open, load, close one file. 1 = no fault; 0 = a fault was caught (details in g_cst_fault). */
static int open_one(const char *name, int is_control, wsr_out *o, volatile int *stage)
{
    static cst_jmpbuf jb;
    uint8_t path[64];
    case_path(path, name);
    memset(o, 0, sizeof *o);
    o->ref = -1;
    int16_t saved = CurResFile();
    *stage = 0;
    if (CST_TRY(jb) == 0) {
        *stage = 1;
        int16_t ref = HOpenResFile(g_vref, WSR_ROOT_DIR, path, fsRdPerm);
        o->open_err = ResError();
        o->ref = ref;
        if (ref > 0) {
            *stage = 2;
            UseResFile(ref);
            int nt = Count1Types();
            o->types = nt;
            for (int t = 1; t <= nt && t <= WSR_MAX_TYPES; t++) {
                ResType ty = 0;
                Get1IndType(&ty, (int16_t)t);
                int nr = Count1Resources(ty);
                for (int k = 1; k <= nr && k <= WSR_MAX_PER_TYPE; k++) {
                    o->res++;
                    Handle h = Get1IndResource(ty, (int16_t)k);
                    if (h) {
                        o->loaded++;
                        o->bytes += (uint32_t)GetHandleSize(h);
                        ReleaseResource(h);
                    } else {
                        o->last_err = ResError();
                    }
                }
            }
            if (is_control) {
                static const char want[] = "WS-R control";
                Handle h = Get1Resource(CST_OSTYPE('S', 'T', 'R', ' '), 128);
                int ok = h && *h && GetHandleSize(h) == 13 && (uint8_t)(*h)[0] == 12;
                for (int i = 0; ok && i < 12; i++)
                    ok = (*h)[1 + i] == want[i];
                o->control_ok = ok;
                if (h)
                    ReleaseResource(h);
            }
            *stage = 3;
            CloseResFile(ref);
        }
        UseResFile(saved);
        cst_disarm();
        return 1;
    }
    cst_disarm(); /* before any telemetry (LLDebugStr traps) */
    UseResFile(saved);
    return 0;
}

static const char *const k_stage[] = {"before-open", "HOpenResFile", "loading", "CloseResFile"};

/* One file, logged. Returns 1 when it passes (no fault; for the control, also reads back). */
static int run_file(const char *id, const char *name, int is_control)
{
    wsr_out o;
    volatile int stage = 0;
    cst_log("%s BEGIN-FILE %s", id, name);
    if (!open_one(name, is_control, &o, &stage)) {
        cst_log("%s FILE %s fault=%s stage=%s pc=%p addr=%p -> FAIL", id, name,
                cst_exception_name(g_cst_fault.kind), k_stage[stage & 3], g_cst_fault.pc, g_cst_fault.address);
        return 0;
    }
    int pass = !is_control || (o.open_err == noErr && o.ref > 0 && o.control_ok);
    cst_log("%s FILE %s open=%d ref=%d types=%d res=%d loaded=%d bytes=%u lasterr=%d%s -> %s", id, name,
            o.open_err, o.ref, o.types, o.res, o.loaded, o.bytes, o.last_err,
            is_control ? (o.control_ok ? " control=ok" : " control=BAD") : "", pass ? "PASS" : "FAIL");
    return pass;
}

static cst_result wsr_control(const char *id)
{
    locate_volume();
    return run_file(id, "control", 1) ? CST_PASS : CST_FAIL;
}

static char g_list[8192];

static cst_result wsr_cases(void)
{
    static const uint8_t lname[] = "\x13" ":WSR Cases:WSR List";
    FSSpec spec;
    int16_t ref;
    OSErr e = FSMakeFSSpec(g_vref, WSR_ROOT_DIR, lname, &spec);
    if (e != noErr || FSpOpenDF(&spec, fsRdPerm, &ref) != noErr) {
        cst_log("WSR-02 cannot open the list ':WSR Cases:WSR List' (FSMakeFSSpec %d)", e);
        return CST_FAIL;
    }
    int32_t n = sizeof g_list - 1;
    e = FSRead(ref, &n, g_list);
    (void)FSClose(ref);
    if (e != noErr && e != eofErr)
        n = 0;
    g_list[n < 0 ? 0 : n] = 0;
    int32_t free0 = FreeMem();
    int files = 0, faults = 0;
    for (char *s = g_list; *s;) {
        char *end = s;
        while (*end && *end != '\r' && *end != '\n')
            end++;
        char c = *end;
        *end = 0;
        if (*s) {
            files++;
            faults += !run_file("WSR-02", s, 0);
        }
        if (!c)
            break;
        s = end + 1;
    }
    cst_log("WSR-02 files=%d faults=%d FreeMem before=%d after=%d", files, faults, free0, FreeMem());
    return files > 0 && faults == 0 ? CST_PASS : CST_FAIL;
}

const cst_test g_cst_tests[] = {
    {"WSR-01", "Control resource fork opens and reads back"},
    {"WSR-02", "Every case: open read-only, load each resource, close"},
    {"WSR-03", "Control resource fork still opens and reads back"},
};
const int g_cst_test_count = (int)(sizeof g_cst_tests / sizeof g_cst_tests[0]);

cst_result cst_run_test(int index)
{
    switch (index) {
    case 0: return wsr_control("WSR-01");
    case 1: return wsr_cases();
    case 2: return wsr_control("WSR-03");
    }
    return CST_SKIP;
}
