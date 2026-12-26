/* The required Apple events of our window programs (source/copland/system/required_events.h): what is
 * installed, and what each handler does. Fake Toolbox calls; no assets. */
#ifdef _MSC_VER
#pragma warning(disable : 4127) /* constant CHECK()s are meant */
#endif
#include <stdint.h>
#include <stdio.h>

typedef int16_t OSErr;
typedef struct {
    uint16_t what;
} EventRecord;
enum { noErr = 0 };
#define FOURCC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

static void *g_proc;
static uint32_t g_info;
static int g_no_descriptor;
static char g_descriptor;
static void *NewRoutineDescriptor(void *proc, uint32_t procInfo, int8_t isa)
{
    g_proc = proc;
    g_info = procInfo + (uint32_t)isa * 0x10000u;
    return g_no_descriptor ? NULL : &g_descriptor;
}

static int g_quit;
#include "../../source/copland/system/required_events.h"

static uint32_t g_class, g_id;
static int g_installs;
OSErr AEInstallEventHandler(uint32_t eventClass, uint32_t eventID, void *handler, int32_t refcon,
                            uint8_t isSysHandler)
{
    g_class = eventClass;
    g_id = eventID;
    g_installs += handler == &g_descriptor && !refcon && !isSysHandler;
    return noErr;
}

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

int main(void)
{
    AEDesc event = {0, 0}, reply = {0, 0};

    install_handler(FOURCC('o', 'a', 'p', 'p'), open_proc);
    CHECK(g_installs == 1 && g_class == FOURCC('a', 'e', 'v', 't') && g_id == FOURCC('o', 'a', 'p', 'p'));
    CHECK(g_proc == (void *)(uintptr_t)open_proc && g_info == 0x10FE0u);
    install_handler(FOURCC('q', 'u', 'i', 't'), quit_proc);
    CHECK(g_installs == 2 && g_class == FOURCC('a', 'e', 'v', 't') && g_id == FOURCC('q', 'u', 'i', 't'));
    CHECK(g_proc == (void *)(uintptr_t)quit_proc);

    CHECK(open_proc(&event, &reply, 0) == noErr && g_quit == 0);
    CHECK(quit_proc(&event, &reply, 0) == noErr && g_quit == 1);
    CHECK(kHighLevelEvent == 23);

    g_no_descriptor = 1; /* no memory for the descriptor: nothing is installed */
    install_handler(FOURCC('q', 'u', 'i', 't'), quit_proc);
    CHECK(g_installs == 2);

    printf("required_events: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
