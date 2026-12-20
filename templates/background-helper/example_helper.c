/* ---------------------------------------------------------------------------------------------------
 * Example Helper -- template for a background helper on Copland D11E4 (B4 developer template, owner
 * decision 2026-12-02; modelled on source/copland/system/debugger_switch.c).
 *
 * A background helper is a faceless program: file type 'appe', SIZE flags 0x1480 (background only,
 * like D11E4's own NotificationServer), kept in "Mac OS Folder:Extensions". SystemProcess's
 * LaunchBackgroundApps starts every 'appe' there at start-up. It has no windows and no menus.
 *
 * It shows the two halves such a helper usually needs, and the rule that joins them:
 *   - A kernel task (CreateTask) for work that must run without the cooperative scheduler, for example
 *     waiting on a kernel queue or answering kernel messages. Here it only counts seconds.
 *   - The cooperative side (WaitNextEvent loop) for everything that uses the Toolbox or the File
 *     Manager. Here it writes one line to "Example Helper Log" in the Preferences folder every ten
 *     seconds, with the kernel task's count.
 *   - The rule: never call the Toolbox or the File Manager from the kernel task, and never make the
 *     kernel wait for the cooperative side (Debugger Switch, run 20261218_163133_pm7500_clprobe: a
 *     debugger answered from the cooperative side stopped every program launch). The two halves share
 *     plain variables; the task writes, the cooperative side reads.
 *
 * It reads the setting "enabled=" from "Example Panel Preferences" (templates/control-panel-program):
 * with "enabled=0" it returns at once, which ends it. The log stops growing at 16 KB.
 *
 * To make your own helper, change the lines marked CHANGE. Build: `make templates`, then package it:
 *   build/Release/tools/host/mkcfmapp build/pef/templates/ExampleHelper.pef --name "Example Helper" \
 *       --type appe --creator XHlp --size-kb 256 --size-flags 0x1480 --out ExampleHelper.bin
 * and copy ExampleHelper.bin (MacBinary) into "Mac OS Folder:Extensions" of a scratch image.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

typedef int16_t OSErr;
typedef int32_t OSStatus;
typedef uint8_t Boolean;
typedef uint32_t KernelID;
typedef KernelID TaskID, KernelProcessID;
typedef int32_t Duration;
typedef OSStatus (*TaskProc)(void *parameter);

/* FSSpec is mac68k-aligned (70 bytes: vRefNum 0, parID 2, name 6); only passed through, vRefNum read. */
typedef struct {
    int16_t vRefNum;
    uint8_t rest[68];
} FSSpec;

typedef struct {
    uint16_t what;
    uint32_t message;
    uint32_t when;
    int16_t v, h;
    uint16_t modifiers;
} EventRecord;

enum { noErr = 0, fnfErr = -43, dupFNErr = -48 };
enum { fsRdPerm = 1, fsRdWrPerm = 3, fsFromLEOF = 2 };
enum { kOnSystemDisk = -32768 };

/* ---- imports: InterfaceLib unless noted ---- */
extern OSStatus CreateTask(uint32_t name, KernelProcessID owner, TaskProc entry, void *parameter,
                           void *stackBase, uint32_t stackSize, const void *notification, uint32_t options,
                           TaskID *task); /* Kernel; 9th argument on the stack: "import_stack_words" */
extern KernelProcessID CurrentKernelProcessID(void); /* Kernel */
extern OSStatus DelayFor(Duration d);                 /* Kernel; > 0: milliseconds */
extern Boolean WaitNextEvent(uint16_t mask, void *event, uint32_t sleep, void *mouseRgn);
extern OSErr FindFolder(int16_t vRefNum, uint32_t folderType, Boolean createFolder, int16_t *foundVRefNum,
                        int32_t *foundDirID);
extern OSErr FSMakeFSSpec(int16_t vRefNum, int32_t dirID, const uint8_t *fileName, FSSpec *spec);
extern OSErr FSpCreate(const FSSpec *spec, uint32_t creator, uint32_t fileType, int16_t scriptTag);
extern OSErr FSpOpenDF(const FSSpec *spec, int8_t permission, int16_t *refNum);
extern OSErr FSRead(int16_t refNum, int32_t *count, void *buffer);
extern OSErr FSWrite(int16_t refNum, int32_t *count, const void *buffer);
extern OSErr SetFPos(int16_t refNum, int16_t posMode, int32_t posOff);
extern OSErr GetEOF(int16_t refNum, int32_t *logEOF);
extern OSErr FSClose(int16_t refNum);
extern OSErr FlushVol(const uint8_t *volName, int16_t vRefNum);

#define FOURCC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

/* CHANGE: the settings file this helper reads and the log it writes (Pascal strings). */
static const uint8_t kPrefsName[] = "\x19" "Example Panel Preferences";
static const uint8_t kLogName[] = "\x12" "Example Helper Log";
enum { kLogLimit = 16 * 1024, kLogEverySeconds = 10 };

static OSErr prefs_folder_spec(const uint8_t *name, Boolean create, FSSpec *spec)
{
    int16_t vref;
    int32_t dir;
    OSErr err = FindFolder(kOnSystemDisk, FOURCC('p', 'r', 'e', 'f'), create, &vref, &dir);
    if (err != noErr)
        return err;
    return FSMakeFSSpec(vref, dir, name, spec);
}

/* "enabled=0" at the start of a line turns the helper off; no file or no key means on. */
static Boolean read_enabled(void)
{
    static const char kKey[] = "enabled=";
    FSSpec spec;
    int16_t ref;
    char buf[128];
    int32_t n = (int32_t)sizeof buf;
    Boolean on = 1;
    if (prefs_folder_spec(kPrefsName, 0, &spec) != noErr || FSpOpenDF(&spec, fsRdPerm, &ref) != noErr)
        return on;
    (void)FSRead(ref, &n, buf);
    (void)FSClose(ref);
    for (int32_t i = 0; i + 8 < n; i++) {
        if (i != 0 && buf[i - 1] != '\r' && buf[i - 1] != '\n')
            continue;
        int32_t k = 0;
        while (k < 8 && buf[i + k] == kKey[k])
            k++;
        if (k == 8)
            on = buf[i + 8] == '1';
    }
    return on;
}

/* ---- the kernel task: counts seconds; shares only g_seconds with the cooperative side ---- */
static volatile uint32_t g_seconds;

OSStatus ExampleHelperTask(void *parameter); /* exported (manifest "exports") */
TaskProc volatile g_tv_task = ExampleHelperTask; /* elf2pef turns this into a TVect address */

OSStatus ExampleHelperTask(void *parameter)
{
    (void)parameter;
    for (;;) {
        (void)DelayFor(1000); /* CHANGE: the task's real work, e.g. waiting on a kernel queue */
        g_seconds = g_seconds + 1;
    }
    return 0;
}

/* ---- the cooperative side ---- */
static char g_line[64];
static uint32_t g_len;

static void put(const char *s)
{
    while (*s && g_len < sizeof g_line - 1)
        g_line[g_len++] = *s++;
}

static void put_dec(uint32_t v)
{
    char d[10];
    int n = 0;
    do {
        d[n++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v && n < 10);
    while (n && g_len < sizeof g_line - 1)
        g_line[g_len++] = d[--n];
}

/* Appends g_line to the log; returns 0 once the log has reached kLogLimit. */
static int append_line(void)
{
    FSSpec spec;
    int16_t ref;
    int32_t eof = 0, n = (int32_t)g_len;
    OSErr err = prefs_folder_spec(kLogName, 1, &spec);
    if (err != noErr && err != fnfErr)
        return 1;
    err = FSpCreate(&spec, FOURCC('t', 't', 'x', 't'), FOURCC('T', 'E', 'X', 'T'), 0);
    if ((err != noErr && err != dupFNErr) || FSpOpenDF(&spec, fsRdWrPerm, &ref) != noErr)
        return 1;
    (void)GetEOF(ref, &eof);
    if (eof + n <= kLogLimit) {
        (void)SetFPos(ref, fsFromLEOF, 0);
        (void)FSWrite(ref, &n, g_line);
    }
    (void)FSClose(ref);
    (void)FlushVol(0, spec.vRefNum);
    return eof + n <= kLogLimit;
}

/* The program's entry point ("main" in example_helper.json); returning ends the helper. */
void ExampleHelperMain(void)
{
    EventRecord ev;
    TaskID task;
    uint32_t written = 0;
    if (!read_enabled())
        return;
    if (CreateTask(FOURCC('X', 'H', 'l', 'p'), CurrentKernelProcessID(), g_tv_task, 0, 0, 0, 0, 0, &task) !=
        noErr)
        return;
    g_len = 0;
    put("Example Helper started\r");
    (void)append_line();
    for (;;) {
        (void)WaitNextEvent(0, &ev, 60, 0); /* null events only; about once a second */
        uint32_t now = g_seconds;
        if (now - written >= kLogEverySeconds) { /* CHANGE: the helper's own work */
            written = now;
            g_len = 0;
            put("kernel task seconds: ");
            put_dec(now);
            put("\r");
            if (!append_line())
                return; /* the log is full: stop */
        }
    }
}
