/*
 * sample_program.h -- what the samples' programs share: the Toolbox set-up, one window, and a log file in
 * the folder "SDK" of the start disk (the folder must exist).
 */
#ifndef SDK_SAMPLE_PROGRAM_H
#define SDK_SAMPLE_PROGRAM_H

#include <Dialogs.h>
#include <Events.h>
#include <Files.h>
#include <Folders.h>
#include <Fonts.h>
#include <Menus.h>
#include <Quickdraw.h>
#include <TextEdit.h>
#include <Windows.h>

/* One log line under construction. */
typedef struct {
    char text[192];
    long len;
} LogText;

static inline void text_str(LogText *l, const char *s)
{
    while (*s && l->len < (long)sizeof l->text - 1)
        l->text[l->len++] = *s++;
}

static inline void text_dec(LogText *l, long v)
{
    char digits[12];
    int n = 0;
    unsigned long u = v < 0 ? 0UL - (unsigned long)v : (unsigned long)v;
    do {
        digits[n++] = (char)('0' + u % 10UL);
        u /= 10UL;
    } while (u && n < 11);
    if (v < 0)
        digits[n++] = '-';
    while (n && l->len < (long)sizeof l->text - 1)
        l->text[l->len++] = digits[--n];
}

/* Appends the line to the file (a Pascal string ":SDK:..."), flushes the disk and empties the line. */
static inline void log_line(const unsigned char *name, LogText *l)
{
    short volume, file;
    long folder, count;
    FSSpec spec;
    OSErr err;
    l->text[l->len++] = '\r';
    count = l->len;
    l->len = 0;
    if (FindFolder(kOnSystemDisk, 'pref', false, &volume, &folder) != noErr)
        return;
    err = FSMakeFSSpec(volume, fsRtDirID, name, &spec);
    if (err != noErr && err != fnfErr)
        return;
    err = FSpCreate(&spec, 'ttxt', 'TEXT', 0);
    if ((err != noErr && err != dupFNErr) || FSpOpenDF(&spec, fsRdWrPerm, &file) != noErr)
        return;
    (void)SetFPos(file, fsFromLEOF, 0);
    (void)FSWrite(file, &count, l->text);
    (void)FSClose(file);
    (void)FlushVol(0, volume);
}

static inline void init_toolbox(void)
{
    static QDGlobals qd;
    InitGraf(&qd.thePort);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    FlushEvents(everyEvent, 0);
}

/* A window of the old kind (NewCWindow). Copland's own controls need the other kind: see the button sample. */
static inline WindowRef open_window(const unsigned char *title, short top, short left, short height, short width)
{
    Rect bounds;
    WindowRef w;
    init_toolbox();
    bounds.top = top;
    bounds.left = left;
    bounds.bottom = (short)(top + height);
    bounds.right = (short)(left + width);
    w = NewCWindow(0, &bounds, title, true, noGrowDocProc, (WindowRef)-1, true, 0);
    if (w)
        SetPort(w);
    return w;
}

#endif /* SDK_SAMPLE_PROGRAM_H */
