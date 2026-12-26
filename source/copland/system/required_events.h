/* ---------------------------------------------------------------------------------------------------
 * required_events.h: the required Apple events of our programs that run their own window, shared by
 * small_panel_program.h, "Sounds & Monitors", "Energy" and the placeholder panels. A program with the
 * 'SIZE' flag "high-level event aware" that does not answer them never ends at Shut Down.
 *
 * Included once, after OSErr, FOURCC, EventRecord and NewRoutineDescriptor are declared and after
 * "static int g_quit". The includer installs the handlers before its event loop
 * (install_handler 'oapp' open_proc and 'quit' quit_proc), passes every event with what ==
 * kHighLevelEvent to AEProcessAppleEvent, also in any other loop that takes events, and ends its main
 * loop when g_quit is set, the way closing the window does.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_REQUIRED_EVENTS_H
#define COPLAND_REQUIRED_EVENTS_H

typedef struct {
    uint32_t descriptorType;
    void *dataHandle;
} AEDesc;
typedef OSErr (*HandlerProc)(const AEDesc *event, AEDesc *reply, int32_t refcon);
extern OSErr AEInstallEventHandler(uint32_t eventClass, uint32_t eventID, void *handler, int32_t refcon,
                                   uint8_t isSysHandler);
extern OSErr AEProcessAppleEvent(const EventRecord *event);

enum { kHighLevelEvent = 23, kPowerPCISA = 1 };

static OSErr handle_quit(const AEDesc *event, AEDesc *reply, int32_t refcon)
{
    (void)event;
    (void)reply;
    (void)refcon;
    g_quit = 1;
    return noErr;
}

static OSErr handle_open(const AEDesc *event, AEDesc *reply, int32_t refcon)
{
    (void)event;
    (void)reply;
    (void)refcon;
    return noErr;
}

/* elf2pef gives a function's address through a data word only (a TVector). */
static const HandlerProc volatile quit_proc = handle_quit;
static const HandlerProc volatile open_proc = handle_open;

static void install_handler(uint32_t eventID, HandlerProc proc)
{
    void *handler = NewRoutineDescriptor((void *)(uintptr_t)proc, 0x0FE0u /* uppAEEventHandlerProcInfo */, kPowerPCISA);
    if (handler)
        (void)AEInstallEventHandler(FOURCC('a', 'e', 'v', 't'), eventID, handler, 0, 0);
}

#endif
