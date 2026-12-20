/* ---------------------------------------------------------------------------------------------------
 * Example Panel -- template for a control-panel program on Copland D11E4 (B4 developer template,
 * owner decision 2026-12-02; modelled on source/copland/system/power_debugger.c).
 *
 * D11E4 has no control-panel shell: its Control Panels folder is empty and the Finder will not open a
 * classic 'cdev'. A control panel on D11E4 is therefore an ordinary native program (type 'APPL') kept in
 * "Mac OS Folder:Control Panels". This template shows the parts such a program needs:
 *   1. Toolbox start-up (InitGraf ... InitCursor) with its own QuickDraw globals.
 *   2. A dialog built in memory, so the program needs no resource file: a checkbox with an
 *      explanation, and Save / Cancel. Save asks for confirmation first.
 *   3. A settings file in the Preferences folder, plain text ("key=0|1" lines), which a background
 *      helper (templates/background-helper) or any other program can read.
 *
 * To make your own panel, change the lines marked CHANGE: the title, the settings file's name, the
 * keys, the dialog's texts and the creator code in the Makefile. Every call used here is exported by
 * D11E4's InterfaceLib; the manifest (example_panel.json) lists them.
 *
 * Build: `make templates` (PEF), then package it as a program with the C99 mkcfmapp, for example
 *   build/Release/tools/host/mkcfmapp build/pef/templates/ExamplePanel.pef --name "Example Panel" \
 *       --creator XPnl --out ExamplePanel.bin
 * and copy ExamplePanel.bin (MacBinary) into "Mac OS Folder:Control Panels" of a scratch image.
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
                           Handle items); /* 9th argument on the stack: "import_stack_words" in the manifest */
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

/* CHANGE: the panel's title and its settings file (Pascal strings: the first byte is the length). */
static const uint8_t kTitle[] = "\x0D" "Example Panel";
static const uint8_t kPrefsName[] = "\x19" "Example Panel Preferences";

/* ---- settings file: "Example Panel Preferences 1\renabled=0|1\r" ---- */
typedef struct {
    Boolean enabled; /* CHANGE: one field per setting */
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

/* Reads "enabled=" at the start of any line; a missing file or key keeps the default. */
static void read_settings(Settings *s)
{
    static const char kKey[] = "enabled="; /* CHANGE: the key(s) */
    FSSpec spec;
    int16_t ref;
    char buf[128];
    int32_t n = (int32_t)sizeof buf;
    s->enabled = 1; /* CHANGE: the default when the file is absent */
    if (prefs_spec(&spec, 0) != noErr || FSpOpenDF(&spec, fsRdPerm, &ref) != noErr)
        return;
    (void)FSRead(ref, &n, buf);
    (void)FSClose(ref);
    for (int32_t i = 0; i + 8 < n; i++) {
        if (i != 0 && buf[i - 1] != '\r' && buf[i - 1] != '\n')
            continue;
        int32_t k = 0;
        while (k < 8 && buf[i + k] == kKey[k])
            k++;
        if (k == 8)
            s->enabled = buf[i + 8] == '1';
    }
}

static void write_settings(const Settings *s)
{
    static char text[] = "Example Panel Preferences 1\renabled=1\r"; /* CHANGE with the keys */
    enum { kEnabledDigit = 36 };                                       /* index of the digit above */
    FSSpec spec;
    int16_t ref;
    OSErr err = prefs_spec(&spec, 1);
    if (err != noErr && err != fnfErr)
        return;
    err = FSpCreate(&spec, FOURCC('t', 't', 'x', 't'), FOURCC('T', 'E', 'X', 'T'), 0);
    if ((err != noErr && err != dupFNErr) || FSpOpenDF(&spec, fsRdWrPerm, &ref) != noErr)
        return;
    text[kEnabledDigit] = s->enabled ? '1' : '0';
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

/* A dialog from an in-memory item list; item 1 is the default button, item 2 the cancel button. */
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

enum { kSave = 1, kCancel = 2, kEnabledBox = 3 };
enum { kButton = 4, kCheckBox = 5, kStaticText = 8, kIcon = 32, kDisabled = 0x80 };

/* "Are you sure?" -- returns 1 for "Yes, Save", 0 for "Cancel". */
static int confirm_save(void)
{
    static uint8_t ditl[384];
    static const char kIconID[2] = {0, 2}; /* the system's caution icon */
    const int16_t W = 360, H = 120;
    uint32_t at = 2;
    at = text_item(ditl, at, H - 34, W - 104, H - 14, W - 20, kButton, "Yes, Save");
    at = text_item(ditl, at, H - 34, W - 188, H - 14, W - 116, kButton, "Cancel");
    at = text_item(ditl, at, 12, 74, H - 44, W - 16, kStaticText | kDisabled,
                   "Are you sure you want to save these settings?"); /* CHANGE */
    at = ditl_item(ditl, at, 12, 20, 44, 52, kIcon | kDisabled, kIconID, 2);
    DialogRef d = open_dialog(ditl, at, 4, 120, 140, W, H, 1 /* dBoxProc */);
    if (!d)
        return 0;
    int16_t hit = 0;
    do {
        ModalDialog(0, &hit);
    } while (hit != kSave && hit != kCancel);
    DisposeDialog(d);
    return hit == kSave;
}

static uint32_t g_qd[52]; /* QDGlobals (206 bytes, thePort at offset 202) */

/* The program's entry point ("main" in example_panel.json). */
void ExamplePanelMain(void)
{
    static uint8_t ditl[768];
    const int16_t W = 400, H = 160;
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

    /* CHANGE: the panel's items. Keep Save as item 1 and Cancel as item 2. */
    at = text_item(ditl, at, H - 34, W - 92, H - 14, W - 20, kButton, "Save");
    at = text_item(ditl, at, H - 34, W - 176, H - 14, W - 104, kButton, "Cancel");
    at = text_item(ditl, at, 14, 16, 32, W - 16, kCheckBox, "Enable the example helper");
    at = text_item(ditl, at, 34, 34, 98, W - 16, kStaticText | kDisabled,
                   "When this is on, the example helper writes a line to \"Example Helper Log\" in the "
                   "Preferences folder every ten seconds. Applies after the next restart.");
    DialogRef d = open_dialog(ditl, at, 4, 60, 120, W, H, 5 /* movableDBoxProc */);
    if (!d)
        return;

    int16_t type, hit = 0;
    Handle h;
    Rect box;
    GetDialogItem(d, kEnabledBox, &type, &h, &box);
    ControlRef enabled = (ControlRef)h;
    SetControlValue(enabled, s.enabled);

    for (;;) {
        ModalDialog(0, &hit);
        if (hit == kEnabledBox) {
            SetControlValue(enabled, (int16_t)!GetControlValue(enabled));
        } else if (hit == kCancel) {
            break;
        } else if (hit == kSave) {
            Settings n;
            n.enabled = GetControlValue(enabled) != 0;
            if (confirm_save()) {
                write_settings(&n);
                break;
            }
        }
    }
    DisposeDialog(d);
}
