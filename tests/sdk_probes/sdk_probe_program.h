/*
 * sdk_probe_program.h -- for the step 0 test programs with a window: the Toolbox calls they share, the
 * log file in the folder "SDK" of the start disk, and a plain window. Every call is in InterfaceLib.
 */
#ifndef SDK_PROBE_PROGRAM_H
#define SDK_PROBE_PROGRAM_H

#include "sdk_probe.h"

typedef uint8_t *WindowRef;
typedef struct {
    int16_t top, left, bottom, right;
} Rect;
/* FSSpec is mac68k-aligned (70 bytes); only passed through, vRefNum read. */
typedef struct {
    int16_t vRefNum;
    uint8_t rest[68];
} FSSpec;
/* EventRecord is mac68k-aligned (16 bytes): what 0, message 2, when 6, where.v 10, where.h 12. */
typedef struct {
    int16_t what;
    uint8_t rest[14];
} EventRecord;
typedef struct {
    int16_t v, h;
} Point;

enum { noErr = 0, fnfErr = -43, dupFNErr = -48, fsRdWrPerm = 3, fsFromLEOF = 2 };
enum { kOnSystemDisk = -32768, fsRtDirID = 2 };
enum { mouseDown = 1, updateEvt = 6, everyEvent = 0xFFFF };

extern void InitGraf(void *thePortField);
extern void InitFonts(void);
extern void InitWindows(void);
extern void InitMenus(void);
extern void TEInit(void);
extern void InitDialogs(void *resumeProc);
extern void InitCursor(void);
extern void FlushEvents(uint16_t whichMask, uint16_t stopMask);
extern WindowRef NewCWindow(void *storage, const Rect *bounds, const uint8_t *title, Boolean visible, int16_t procID,
                            WindowRef behind, Boolean goAway, int32_t refCon);
extern void DisposeWindow(WindowRef w);
extern void SetPort(WindowRef w);
extern void BeginUpdate(WindowRef w);
extern void EndUpdate(WindowRef w);
extern void MoveTo(int16_t h, int16_t v);
extern void DrawString(const uint8_t *s);
extern Boolean WaitNextEvent(uint16_t mask, void *event, uint32_t sleep, void *mouseRgn);
extern uint32_t TickCount(void);
extern OSErr FindFolder(int16_t vRefNum, uint32_t folderType, Boolean createFolder, int16_t *foundVRefNum,
                        int32_t *foundDirID);
extern OSErr FSMakeFSSpec(int16_t vRefNum, int32_t dirID, const uint8_t *fileName, FSSpec *spec);
extern OSErr FSpCreate(const FSSpec *spec, uint32_t creator, uint32_t fileType, int16_t scriptTag);
extern OSErr FSpOpenDF(const FSSpec *spec, int8_t permission, int16_t *refNum);
extern OSErr FSWrite(int16_t refNum, int32_t *count, const void *buffer);
extern OSErr SetFPos(int16_t refNum, int16_t posMode, int32_t posOff);
extern OSErr FSClose(int16_t refNum);
extern OSErr FlushVol(const uint8_t *volName, int16_t vRefNum);

/* Appends the line to <start disk>:SDK:<name> and flushes the disk. name: Pascal string ":SDK:...". */
static inline void log_line(const uint8_t *name, Line *l)
{
    int16_t vref, ref;
    int32_t dir, n;
    FSSpec spec;
    OSErr err;
    l->text[l->len++] = '\r';
    n = (int32_t)l->len;
    l->len = 0;
    if (FindFolder(kOnSystemDisk, FOURCC('p', 'r', 'e', 'f'), 0, &vref, &dir) != noErr)
        return;
    err = FSMakeFSSpec(vref, fsRtDirID, name, &spec);
    if (err != noErr && err != fnfErr)
        return;
    err = FSpCreate(&spec, FOURCC('t', 't', 'x', 't'), FOURCC('T', 'E', 'X', 'T'), 0);
    if ((err != noErr && err != dupFNErr) || FSpOpenDF(&spec, fsRdWrPerm, &ref) != noErr)
        return;
    (void)SetFPos(ref, fsFromLEOF, 0);
    (void)FSWrite(ref, &n, l->text);
    (void)FSClose(ref);
    (void)FlushVol(0, vref);
}

static uint32_t g_qd[52]; /* QDGlobals (206 bytes, thePort at offset 202) */

static inline WindowRef open_window(const uint8_t *title, int16_t top, int16_t left, int16_t height, int16_t width)
{
    Rect bounds = {top, left, (int16_t)(top + height), (int16_t)(left + width)};
    InitGraf((uint8_t *)g_qd + 202);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    FlushEvents(everyEvent, 0);
    WindowRef w = NewCWindow(0, &bounds, title, 1, 0, (WindowRef)(intptr_t)-1, 0, 0);
    if (w)
        SetPort(w);
    return w;
}

#endif /* SDK_PROBE_PROGRAM_H */
