/* "Power Debugger" (source/copland/system/power_debugger.c) with fake calls: its own event loop in both
 * dialogs, above all the quit event, which ends it from either without saving. Asset-free. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "power_debugger.c"

/* ---- the fake Toolbox: a script of events, one per WaitNextEvent ---- */
enum { kNone, kQuit, kClickItem, kClickOutside, kKey, kUpdate };
typedef struct {
    int kind, value;
} Step;

static const Step *g_script;
static int g_at, g_steps, g_dialogs, g_beeps, g_writes, g_installed, g_overrun;
static int16_t g_control[8];
static char g_written[64];
static char g_item_bytes[2048], *g_item_ptr = g_item_bytes;
static uint8_t g_dialog[3];
static HandlerProc g_quit_handler;

static uint8_t *front(void) { return &g_dialog[g_dialogs]; }

Boolean WaitNextEvent(uint16_t mask, EventRecord *ev, uint32_t sleep, void *rgn)
{
    Step s = {kNone, 0};
    (void)sleep, (void)rgn;
    memset(ev, 0, sizeof *ev);
    if (g_at < g_steps)
        s = g_script[g_at];
    else if (++g_overrun > 100) {
        printf("FAIL the program did not end\n");
        exit(1);
    }
    g_at++;
    if (s.kind == kQuit && (mask & 0x0400u))
        ev->what = 23;
    else if (s.kind == kClickItem || s.kind == kClickOutside) {
        ev->what = 1;
        ev->message = (uint32_t)s.value;
        ev->where = s.kind == kClickOutside;
    } else if (s.kind == kKey) {
        ev->what = 3;
        ev->message = (uint32_t)s.value;
    } else if (s.kind == kUpdate)
        ev->what = 6;
    return ev->what != 0;
}
OSErr AEProcessAppleEvent(const EventRecord *ev)
{
    (void)ev;
    return g_quit_handler ? g_quit_handler(0, 0, 0) : -1708;
}
OSErr AEInstallEventHandler(uint32_t c, uint32_t id, void *handler, int32_t refcon, uint8_t sys)
{
    (void)c, (void)refcon, (void)sys;
    if (id == FOURCC('q', 'u', 'i', 't') && handler)
        g_quit_handler = quit_proc;
    g_installed++;
    return noErr;
}
UniversalProcPtr NewRoutineDescriptor(void *proc, uint32_t info, int8_t isa)
{
    (void)info, (void)isa;
    return proc;
}
static int g_clicked_item;
Boolean IsDialogEvent(const EventRecord *ev)
{
    g_clicked_item = ev->what == 1 ? (int)ev->message : 0;
    return 1;
}
Boolean DialogSelect(const EventRecord *ev, DialogRef *d, int16_t *item)
{
    (void)ev;
    *d = front();
    *item = (int16_t)g_clicked_item;
    return g_clicked_item != 0;
}
int16_t FindWindow(uint32_t where, WindowRef *w)
{
    *w = where ? 0 : front();
    return where ? 0 : 3;
}
void DragWindow(WindowRef w, uint32_t where, const Rect *limit) { (void)w, (void)where, (void)limit; }
int32_t MenuSelect(uint32_t where) { (void)where; return 0; }
void HiliteMenu(int16_t menu) { (void)menu; }
void SysBeep(int16_t d) { (void)d; g_beeps++; }
void InitGraf(void *p) { (void)p; }
void InitFonts(void) {}
void InitWindows(void) {}
void InitMenus(void) {}
void TEInit(void) {}
void InitDialogs(void *p) { (void)p; }
void InitCursor(void) {}
void FlushEvents(uint16_t a, uint16_t b) { (void)a, (void)b; }
Handle NewHandle(int32_t size) { return size <= (int32_t)sizeof g_item_bytes ? &g_item_ptr : 0; }
DialogRef NewDialog(void *s, const Rect *b, ConstStr255Param t, Boolean v, int16_t proc, WindowRef behind,
                    Boolean away, int32_t refcon, Handle items)
{
    (void)s, (void)b, (void)t, (void)v, (void)proc, (void)behind, (void)away, (void)refcon, (void)items;
    g_dialogs++;
    return front();
}
OSErr SetDialogDefaultItem(DialogRef d, int16_t i) { (void)d, (void)i; return noErr; }
OSErr SetDialogCancelItem(DialogRef d, int16_t i) { (void)d, (void)i; return noErr; }
void GetDialogItem(DialogRef d, int16_t item, int16_t *type, Handle *h, Rect *box)
{
    (void)d, (void)box;
    *type = 0;
    *h = (Handle)(void *)&g_control[item];
}
void DisposeDialog(DialogRef d) { (void)d; g_dialogs--; }
int16_t GetControlValue(ControlRef c) { return *(int16_t *)(void *)c; }
void SetControlValue(ControlRef c, int16_t v) { *(int16_t *)(void *)c = v; }
OSErr FindFolder(int16_t v, uint32_t t, Boolean create, int16_t *vref, int32_t *dir)
{
    (void)v, (void)t, (void)create;
    *vref = -1;
    *dir = 2;
    return noErr;
}
OSErr FSMakeFSSpec(int16_t v, int32_t dir, const uint8_t *name, FSSpec *spec)
{
    (void)dir, (void)name;
    spec->vRefNum = v;
    return noErr;
}
OSErr FSpCreate(const FSSpec *s, uint32_t c, uint32_t t, int16_t script) { (void)s, (void)c, (void)t, (void)script; return noErr; }
OSErr FSpOpenDF(const FSSpec *s, int8_t perm, int16_t *ref) { (void)s; *ref = 5; return perm == fsRdPerm ? fnfErr : noErr; }
OSErr FSRead(int16_t ref, int32_t *n, void *buf) { (void)ref, (void)buf; *n = 0; return noErr; }
OSErr FSWrite(int16_t ref, int32_t *n, const void *buf)
{
    (void)ref;
    if (*n < (int32_t)sizeof g_written) {
        memcpy(g_written, buf, (size_t)*n);
        g_written[*n] = 0;
        g_writes++;
    }
    return noErr;
}
OSErr SetEOF(int16_t ref, int32_t eof) { (void)ref, (void)eof; return noErr; }
OSErr FSClose(int16_t ref) { (void)ref; return noErr; }
OSErr FlushVol(const uint8_t *name, int16_t v) { (void)name, (void)v; return noErr; }

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static void run(const Step *script, int steps)
{
    g_script = script;
    g_steps = steps;
    g_at = g_dialogs = g_beeps = g_writes = g_installed = g_overrun = g_quit = 0;
    g_quit_handler = 0;
    PowerDebuggerMain();
}
#define RUN(s) run(s, (int)(sizeof s / sizeof s[0]))

int main(void)
{
    static const Step quit_at_once[] = {{kUpdate, 0}, {kQuit, 0}};
    static const Step quit_after_a_box[] = {{kClickItem, 3}, {kQuit, 0}};
    static const Step quit_in_the_question[] = {{kClickItem, 1}, {kUpdate, 0}, {kQuit, 0}};
    static const Step save[] = {{kClickItem, 3}, {kKey, 13}, {kClickItem, 1}};
    static const Step cancel_question_then_panel[] = {{kClickItem, 1}, {kKey, 27}, {kClickItem, 2}};
    static const Step outside[] = {{kClickOutside, 0}, {kKey, 'x'}, {kKey, 27}};

    RUN(quit_at_once);
    CHECK(g_installed == 2 && g_quit == 1 && g_dialogs == 0 && g_writes == 0 && g_at == 2);
    RUN(quit_after_a_box); /* a changed box is not saved, as with Cancel */
    CHECK(g_quit == 1 && g_dialogs == 0 && g_writes == 0 && g_control[3] == 1);
    RUN(quit_in_the_question); /* the unanswered question saves nothing and both dialogs close */
    CHECK(g_quit == 1 && g_dialogs == 0 && g_writes == 0 && g_at == 3);
    RUN(save);
    CHECK(g_quit == 0 && g_dialogs == 0 && g_writes == 1 && strstr(g_written, "nub=1\rlog=1") != 0);
    RUN(cancel_question_then_panel);
    CHECK(g_dialogs == 0 && g_writes == 0 && g_at == 3);
    RUN(outside);
    CHECK(g_beeps == 1 && g_dialogs == 0 && g_writes == 0 && g_at == 3);

    printf("power_debugger: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
