/* test_r1_exit.c -- host test of R1's two ways out of a classic program (FBB-11 addendum, 2026-12-23;
 * asset-free, Rule 17).
 *
 * r1_exit.inc and r1_leave_port.inc are the text of blue_box_68k_exception_vectors.c (r1_exit_extract.cmake):
 * the 68K exception exit, BlueBox68K_ExitToShellCleanup() and LeaveDeadStackPort(). Everything they call is a
 * stand-in that records its name, so the order of the calls and the current port can be checked. */
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if defined(_MSC_VER)
#define __attribute__(x)
#endif

typedef int32_t OSStatus;
typedef uint32_t TerminateOptions;
typedef uint32_t ConnectionID;

enum { kPowerPCCFragArch = 0x70777063, kReferenceCFrag = 1, kWinGetWMgrPort = 4, kDSErrCode = 0x0AF0 };
enum { kLow = 0x01FB0000, kHigh = 0x01FD0000, kWMgr = 0x00345678, kDeadPort = 0x01FC54E0 };

static const int kGetPortTV = 1, kSetPortTV = 2, kWMgrPortTV = 3;

static char gLog[256];
static uint32_t gPort, gLive, gLowBound, gHighBound;
static int gNoLibrary, gNoExport;
static int16_t gDSErr;
static jmp_buf gExit;
static volatile uintptr_t gLowMemoryBase;

static void Log(const char *what)
{
    size_t used = strlen(gLog); /* snprintf, not strncat: MSVC's C4996 */
    snprintf(gLog + used, sizeof gLog - used, "%s ", what);
}

static uint32_t CurrentKernelProcessID(void) { return 0x10004; }

static OSStatus ExitTask(TerminateOptions options, OSStatus status)
{
    (void)options;
    (void)status;
    Log("exittask");
    longjmp(gExit, 1);
}

static int DeadStackRange(uint32_t *low, uint32_t *high)
{
    *low = gLowBound;
    *high = gHighBound;
    return gLowBound != 0 || gHighBound != 0;
}

static int16_t GetSharedLibrary(const uint8_t *name, uint32_t arch, uint32_t flags, ConnectionID *conn,
                                void **mainAddr, void *errName)
{
    (void)arch;
    (void)flags;
    (void)mainAddr;
    (void)errName;
    *conn = 1;
    return (int16_t)((gNoLibrary || memcmp(name, "\x09Quickdraw", 10) != 0) ? -2804 : 0);
}

static const void *LookUp(ConnectionID conn, const uint8_t *name)
{
    (void)conn;
    if (gNoExport) {
        return 0;
    }
    if (memcmp(name, "\x07GetPort", 8) == 0) {
        return &kGetPortTV;
    }
    return memcmp(name, "\x07SetPort", 8) == 0 ? &kSetPortTV : 0;
}

static const void *WindowsRoutine(int which) { return which == kWinGetWMgrPort ? &kWMgrPortTV : 0; }

static void CallForPort(const void *tv, uint32_t *port)
{
    if (tv == &kGetPortTV) {
        Log("getport");
        *port = gPort;
    } else if (tv == &kWMgrPortTV) {
        Log("wmgrport");
        *port = gLive;
    }
}

static int32_t CallTVector1(const void *tv, uint32_t arg)
{
    if (tv == &kSetPortTV) {
        Log("setport");
        gPort = arg;
    }
    return 0;
}

#define LeaveDeadStackPort RealLeaveDeadStackPort
#include "r1_leave_port.inc"
#undef LeaveDeadStackPort

static void MarkReleasedStackForWindows(void) { Log("mark"); }
static void LeaveDeadStackPort(void)
{
    Log("port[");
    RealLeaveDeadStackPort();
    Log("]");
}
/* The first window walk: it must see the port already replaced. */
static uint32_t gPortAtHide;
static void HideApplicationLayer(void)
{
    gPortAtHide = gPort;
    Log("hide");
}
static void DisposeProcessGXClients(void) { Log("gx"); }
static void ForgetProcessWindows(void) { Log("forget"); }

void BlueBox68K_ExitToShellCleanup(void);
#include "r1_exit.inc"

static int gFailures;

#define CHECK(cond, what)                                  \
    do {                                                   \
        if (!(cond)) {                                     \
            printf("FAIL line %d: %s [%s]\n", __LINE__, what, gLog); \
            gFailures++;                                   \
        }                                                  \
    } while (0)

static void Reset(uint32_t port)
{
    gLog[0] = 0;
    gPort = port;
    gPortAtHide = 0;
    gLive = kWMgr;
    gLowBound = kLow;
    gHighBound = kHigh;
    gNoLibrary = 0;
    gNoExport = 0;
}

static void Run(int exception)
{
    if (!exception) {
        BlueBox68K_ExitToShellCleanup();
    } else if (setjmp(gExit) == 0) {
        BlueBox68KExceptionExit(3);
    }
}

int main(void)
{
    gLowMemoryBase = (uintptr_t)&gDSErr - kDSErrCode;
    for (int exception = 0; exception < 2; exception++) {
        static const struct {
            uint32_t port;
            const char *what;
        } kept[] = { { kLow - 2, "below" }, { kHigh, "at the upper bound" }, { 0x00200000, "in the heap" },
                     { 0, "nil" } };
        const char *tail = exception ? "hide gx forget exittask " : "hide gx forget ";
        char want[256];

        Reset(kDeadPort);
        Run(exception);
        snprintf(want, sizeof want, "mark port[ getport wmgrport setport ] %s", tail);
        CHECK(strcmp(gLog, want) == 0, "dead port: order of the calls");
        CHECK(gPort == kWMgr && gPortAtHide == kWMgr, "dead port: replaced before the first window walk");

        Reset(kLow);
        Run(exception);
        CHECK(gPort == kWMgr, "port at the lower bound: replaced");

        for (size_t i = 0; i < sizeof kept / sizeof kept[0]; i++) {
            Reset(kept[i].port);
            Run(exception);
            snprintf(want, sizeof want, "mark port[ getport ] %s", tail);
            CHECK(strcmp(gLog, want) == 0, kept[i].what);
            CHECK(gPort == kept[i].port, kept[i].what);
        }

        snprintf(want, sizeof want, "mark port[ ] %s", tail);
        Reset(kDeadPort);
        gLowBound = gHighBound = 0;
        Run(exception);
        CHECK(strcmp(gLog, want) == 0 && gPort == kDeadPort, "range unknown: untouched");

        Reset(kDeadPort);
        gLowBound = kHigh;
        gHighBound = kLow;
        Run(exception);
        CHECK(strcmp(gLog, want) == 0 && gPort == kDeadPort, "range empty: untouched");

        Reset(kDeadPort);
        gNoLibrary = 1;
        Run(exception);
        CHECK(strcmp(gLog, want) == 0 && gPort == kDeadPort, "no QuickDraw connection: untouched");

        Reset(kDeadPort);
        gNoExport = 1;
        Run(exception);
        CHECK(strcmp(gLog, want) == 0 && gPort == kDeadPort, "no export: untouched");

        Reset(kDeadPort);
        gLive = 0;
        Run(exception);
        CHECK(gPort == kDeadPort, "nil Window Manager port: untouched");
    }
    if (gFailures == 0) {
        printf("test_r1_exit: PASS\n");
    }
    return gFailures != 0;
}
