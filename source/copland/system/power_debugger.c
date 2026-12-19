/* ---------------------------------------------------------------------------------------------------
 * Power Debugger -- a control panel for testers: the low-level debugger and the crash log.
 *
 * Owner decisions 2026-12-18: "produce the control panel for test users who may not be using our exact
 * harness set-up", together with a crash log; the panel is titled "Power Debugger"; both options take
 * effect only after a restart; Save asks for confirmation ("Yes, Save" / "Cancel"). D11E4 ships no
 * control panels (its Control Panels folder is empty) and no control-panel shell, so this is an
 * ordinary program kept in "Control Panels".
 *
 * Two settings, saved in "Power Debugger Preferences" (Preferences folder, plain text, readable by
 * testers). The panel only writes the file; the Debugger Switch (debugger_switch.c, a hidden background
 * program in Extensions) reads it at every start-up and applies it:
 *   - Low-level debugger (nub). On: a crashing program stops in the nub, which waits for a debugger
 *     host on the serial (modem) port; with no host connected the whole machine stops. Off: the crash
 *     ends with the standard "unexpectedly quit" alert and the machine keeps running.
 *   - Crash log. On: the Debugger Switch stays running in the background and records each program
 *     crash (program, exception, address) in "Crash Log" in the Preferences folder.
 *
 * Defaults when the file is absent: debugger off, crash log on (end-user images). The file format is
 * shared with debugger_switch.c: lines "nub=0|1" and "log=0|1"; anything else is ignored.
 * Cancel in the confirmation returns to the panel without saving; Cancel in the panel quits.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

typedef int16_t OSErr;
typedef uint8_t Boolean;
typedef char **Handle;
typedef uint8_t *DialogRef;
typedef uint8_t *WindowRef;
typedef Handle ControlRef;
typedef void *UniversalProcPtr;
typedef const uint8_t *ConstStr255Param;
typedef struct {
    int16_t top, left, bottom, right;
} Rect;
/* FSSpec is mac68k-aligned (70 bytes: vRefNum 0, parID 2, name 6); only passed through, vRefNum read. */
typedef struct {
    int16_t vRefNum;
    uint8_t rest[68];
} FSSpec;

enum { noErr = 0, fnfErr = -43, dupFNErr = -48 };
enum { fsRdPerm = 1, fsRdWrPerm = 3 };
enum { kOnSystemDisk = -32768 };

/* ---- D11E4 imports (InterfaceLib) ---- */
extern void InitGraf(void *thePortField);
extern void InitFonts(void);
extern void InitWindows(void);
extern void InitMenus(void);
extern void TEInit(void);
extern void InitDialogs(void *resumeProc);
extern void InitCursor(void);
extern void FlushEvents(uint16_t whichMask, uint16_t stopMask);
extern Handle NewHandle(int32_t size);
extern DialogRef NewDialog(void *storage, const Rect *bounds, ConstStr255Param title, Boolean visible,
                           int16_t procID, WindowRef behind, Boolean goAway, int32_t refCon,
                           Handle items); /* 9th argument on the stack: "import_stack_words" */
extern OSErr SetDialogDefaultItem(DialogRef d, int16_t item);
extern OSErr SetDialogCancelItem(DialogRef d, int16_t item);
extern void ModalDialog(UniversalProcPtr filter, int16_t *itemHit);
extern void GetDialogItem(DialogRef d, int16_t item, int16_t *type, Handle *h, Rect *box);
extern void DisposeDialog(DialogRef d);
extern int16_t GetControlValue(ControlRef c);
extern void SetControlValue(ControlRef c, int16_t value);
extern OSErr FindFolder(int16_t vRefNum, uint32_t folderType, Boolean createFolder, int16_t *foundVRefNum,
                        int32_t *foundDirID);
extern OSErr FSMakeFSSpec(int16_t vRefNum, int32_t dirID, const uint8_t *fileName, FSSpec *spec);
extern OSErr FSpCreate(const FSSpec *spec, uint32_t creator, uint32_t fileType, int16_t scriptTag);
extern OSErr FSpOpenDF(const FSSpec *spec, int8_t permission, int16_t *refNum);
extern OSErr FSRead(int16_t refNum, int32_t *count, void *buffer);
extern OSErr FSWrite(int16_t refNum, int32_t *count, const void *buffer);
extern OSErr SetEOF(int16_t refNum, int32_t logEOF);
extern OSErr FSClose(int16_t refNum);
extern OSErr FlushVol(const uint8_t *volName, int16_t vRefNum);

#define FOURCC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

static const uint8_t kPrefsName[] = "\x1A" "Power Debugger Preferences";
static const uint8_t kTitle[] = "\x0E" "Power Debugger";

/* ---- settings file (shared format with debugger_switch.c) ---- */
typedef struct {
    Boolean nub;
    Boolean log;
} Settings;

static OSErr prefs_spec(FSSpec *spec, Boolean create)
{
    int16_t vref;
    int32_t dir;
    OSErr err = FindFolder(kOnSystemDisk, FOURCC('p', 'r', 'e', 'f'), create, &vref, &dir);
    if (err != noErr)
        return err;
    return FSMakeFSSpec(vref, dir, kPrefsName, spec);
}

static void read_settings(Settings *s)
{
    FSSpec spec;
    int16_t ref;
    char buf[128];
    int32_t n = (int32_t)sizeof buf;
    s->nub = 0;
    s->log = 1;
    if (prefs_spec(&spec, 0) != noErr || FSpOpenDF(&spec, fsRdPerm, &ref) != noErr)
        return;
    (void)FSRead(ref, &n, buf);
    (void)FSClose(ref);
    for (int32_t i = 0; i + 4 < n; i++) {
        if ((i == 0 || buf[i - 1] == '\r' || buf[i - 1] == '\n') && buf[i + 3] == '=') {
            Boolean on = buf[i + 4] == '1';
            if (buf[i] == 'n' && buf[i + 1] == 'u' && buf[i + 2] == 'b')
                s->nub = on;
            else if (buf[i] == 'l' && buf[i + 1] == 'o' && buf[i + 2] == 'g')
                s->log = on;
        }
    }
}

static void write_settings(const Settings *s)
{
    static char text[] = "Power Debugger Preferences 1\rnub=0\rlog=1\r";
    enum { kNubDigit = 33, kLogDigit = 39 }; /* "Power Debugger Preferences 1\r" is 29 bytes */
    FSSpec spec;
    int16_t ref;
    OSErr err = prefs_spec(&spec, 1);
    if (err != noErr && err != fnfErr)
        return;
    err = FSpCreate(&spec, FOURCC('t', 't', 'x', 't'), FOURCC('T', 'E', 'X', 'T'), 0);
    if ((err != noErr && err != dupFNErr) || FSpOpenDF(&spec, fsRdWrPerm, &ref) != noErr)
        return;
    text[kNubDigit] = s->nub ? '1' : '0';
    text[kLogDigit] = s->log ? '1' : '0';
    int32_t n = (int32_t)(sizeof text - 1);
    (void)SetEOF(ref, 0);
    (void)FSWrite(ref, &n, text);
    (void)FSClose(ref);
    (void)FlushVol(0, spec.vRefNum);
}

/* ---- dialogs, built in memory (no resources needed) ---- */
static void wr16(uint8_t *p, int16_t v)
{
    p[0] = (uint8_t)((uint16_t)v >> 8);
    p[1] = (uint8_t)v;
}

static uint32_t cstr_len(const char *s)
{
    uint32_t n = 0;
    while (s[n])
        n++;
    return n;
}

/* Append one DITL item: placeholder 4, rect 8, type 1, length-prefixed data padded to even. */
static uint32_t ditl_item(uint8_t *buf, uint32_t at, int16_t t, int16_t l, int16_t b, int16_t r, uint8_t type,
                          const char *data, uint32_t len)
{
    uint8_t *p = buf + at;
    for (int k = 0; k < 4; k++)
        p[k] = 0;
    wr16(p + 4, t), wr16(p + 6, l), wr16(p + 8, b), wr16(p + 10, r);
    p[12] = type;
    p[13] = (uint8_t)len;
    for (volatile uint32_t k = 0; k < len; k++) /* volatile: keep GCC from calling memcpy */
        p[14 + k] = (uint8_t)data[k];
    uint32_t n = 14u + len;
    if (n & 1u)
        p[n++] = 0;
    return at + n;
}

static uint32_t text_item(uint8_t *buf, uint32_t at, int16_t t, int16_t l, int16_t b, int16_t r, uint8_t type,
                          const char *text)
{
    return ditl_item(buf, at, t, l, b, r, type, text, cstr_len(text));
}

static DialogRef open_dialog(const uint8_t *ditl, uint32_t len, int16_t count, int16_t top, int16_t left,
                             int16_t w, int16_t h, int16_t procID)
{
    Handle items = NewHandle((int32_t)len);
    if (!items)
        return 0;
    for (volatile uint32_t k = 0; k < len; k++)
        (*items)[k] = (char)ditl[k];
    wr16((uint8_t *)*items, (int16_t)(count - 1));
    Rect bounds = {top, left, (int16_t)(top + h), (int16_t)(left + w)};
    DialogRef d = NewDialog(0, &bounds, kTitle, 1, procID, (WindowRef)(intptr_t)-1, 0, 0, items);
    if (d) {
        SetDialogDefaultItem(d, 1);
        SetDialogCancelItem(d, 2);
    }
    return d;
}

enum { kSave = 1, kCancel = 2, kNubBox = 3, kLogBox = 5 };
enum { kButton = 4, kCheckBox = 5, kStaticText = 8, kIcon = 32, kDisabled = 0x80 };

/* "Are you sure?" -- returns 1 for "Yes, Save", 0 for "Cancel". */
static int confirm_save(Boolean nubOn)
{
    static uint8_t ditl[512];
    static const char kIconID[2] = {0, 2}; /* system caution icon */
    const int16_t W = 380, H = 150;
    uint32_t at = 2;
    at = text_item(ditl, at, H - 34, W - 104, H - 14, W - 20, kButton, "Yes, Save");
    at = text_item(ditl, at, H - 34, W - 188, H - 14, W - 116, kButton, "Cancel");
    at = text_item(ditl, at, 12, 74, H - 44, W - 16, kStaticText | kDisabled,
                   nubOn ? "Are you sure you want to save these settings? They take effect after you restart. "
                           "The low-level debugger will be on: unless a debugger host is connected to the "
                           "modem port, the computer will stop at the next crash."
                         : "Are you sure you want to save these settings? They take effect after you "
                           "restart.");
    at = ditl_item(ditl, at, 12, 20, 44, 52, kIcon | kDisabled, kIconID, 2);
    DialogRef d = open_dialog(ditl, at, 4, 120, 130, W, H, 1 /* dBoxProc */);
    if (!d)
        return 0;
    int16_t hit = 0;
    do {
        ModalDialog(0, &hit);
    } while (hit != kSave && hit != kCancel);
    DisposeDialog(d);
    return hit == kSave;
}

static uint32_t g_qd[52]; /* QDGlobals (206 bytes, thePort at 202) */

void PowerDebuggerMain(void)
{
    static uint8_t ditl[1024];
    const int16_t W = 440, H = 238;
    Settings s;
    uint32_t at = 2;

    InitGraf((uint8_t *)g_qd + 202);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    FlushEvents(0xFFFF, 0);
    read_settings(&s);

    at = text_item(ditl, at, H - 34, W - 92, H - 14, W - 20, kButton, "Save");
    at = text_item(ditl, at, H - 34, W - 176, H - 14, W - 104, kButton, "Cancel");
    at = text_item(ditl, at, 14, 16, 32, W - 16, kCheckBox, "Low-level debugger");
    at = text_item(ditl, at, 34, 34, 98, W - 16, kStaticText | kDisabled,
                   "Sends each crash to a debugger host on the modem port. With no host connected, the "
                   "computer stops at the next crash. Leave it off unless a host is connected. Applies "
                   "after the next restart.");
    at = text_item(ditl, at, 110, 16, 128, W - 16, kCheckBox, "Crash log");
    at = text_item(ditl, at, 130, 34, 194, W - 16, kStaticText | kDisabled,
                   "Records the program, the error and the address of each crash in \"Crash Log\" in the "
                   "Preferences folder. Applies after the next restart.");
    DialogRef d = open_dialog(ditl, at, 6, 60, 100, W, H, 5 /* movableDBoxProc */);
    if (!d)
        return;

    int16_t type, hit = 0;
    Handle h;
    Rect box;
    ControlRef nub, log;
    GetDialogItem(d, kNubBox, &type, &h, &box);
    nub = (ControlRef)h;
    GetDialogItem(d, kLogBox, &type, &h, &box);
    log = (ControlRef)h;
    SetControlValue(nub, s.nub);
    SetControlValue(log, s.log);

    for (;;) {
        ModalDialog(0, &hit);
        if (hit == kNubBox || hit == kLogBox) {
            ControlRef c = hit == kNubBox ? nub : log;
            SetControlValue(c, (int16_t)!GetControlValue(c));
        } else if (hit == kCancel) {
            break;
        } else if (hit == kSave) {
            Settings n;
            n.nub = GetControlValue(nub) != 0;
            n.log = GetControlValue(log) != 0;
            if (confirm_save(n.nub)) {
                write_settings(&n);
                break;
            }
        }
    }
    DisposeDialog(d);
}
