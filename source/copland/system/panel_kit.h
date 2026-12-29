/* ---------------------------------------------------------------------------------------------------
 * panel_kit.h: what the project's control panels share ("Sounds & Monitors", "Energy"), so that no code is
 * copied between them. Every function is static, or static inline where the includer defines PK_FN so (a
 * small program then carries only what it calls). Three parts:
 *   1. plain text helpers, also for host tests;
 *   2. with PANEL_KIT_TOOLBOX defined: the Toolbox types and calls every panel uses;
 *   3. with PANEL_KIT_DRAW defined: the drawing and the menus. The includer has g_mono (fewer than 4 bits)
 *      and g_one (a 1-bit screen) before it. A window's face and the words on it follow the theme
 *      (face_back, face_ink, face_box): such a program also imports from the "Appearance" library.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_PANEL_KIT_H
#define COPLAND_PANEL_KIT_H

#include <stdint.h>

#ifndef PK_FN
#define PK_FN static
#endif

PK_FN int sm_put(char *out, int at, const char *s)
{
    while (*s)
        out[at++] = *s++;
    return at;
}

PK_FN int sm_put_dec(char *out, int at, uint32_t v)
{
    char digits[10];
    int n = 0;
    do {
        digits[n++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v);
    while (n)
        out[at++] = digits[--n];
    return at;
}

/* The number of a line "key=N" that starts at buf[at], or -1. Digits stop once the value is at `limit`. */
PK_FN int pk_line_number(const char *buf, int n, int at, const char *key, int limit)
{
    int value = -1;
    while (*key) {
        if (at >= n || buf[at] != *key)
            return -1;
        at++, key++;
    }
    while (at < n && buf[at] >= '0' && buf[at] <= '9' && value < limit)
        value = (value < 0 ? 0 : value * 10) + (buf[at++] - '0');
    return value;
}

/* found: the call that makes `spec`. n: left as it was without a file, else the bytes read into buf; 0 if
 * the read failed (end of file, -39, is how a short file is reported). Outside the Toolbox part so that a
 * host test can give it its own file calls. */
#define PK_PREFS_READ(found, spec, ref, buf, n) \
    do { \
        if ((found) == noErr && FSpOpenDF(&spec, fsRdPerm, &ref) == noErr) { \
            n = (int32_t)sizeof buf; \
            int pk_read = FSRead(ref, &n, buf); \
            if (pk_read != noErr && pk_read != -39) \
                n = 0; \
            (void)FSClose(ref); \
        } \
    } while (0)

#endif /* COPLAND_PANEL_KIT_H */

#if defined(PANEL_KIT_TOOLBOX) && !defined(COPLAND_PANEL_KIT_TOOLBOX_H)
#define COPLAND_PANEL_KIT_TOOLBOX_H

typedef int16_t OSErr;
typedef uint8_t Boolean;
typedef char **Handle;
typedef uint8_t *DialogRef;
typedef Handle MenuRef;
typedef uint8_t *WindowRef;
typedef Handle ControlRef;
typedef void *UniversalProcPtr;
#define PACK68K __attribute__((packed, aligned(2)))
typedef struct PACK68K {
    int16_t top, left, bottom, right;
} Rect;
typedef struct PACK68K {
    uint16_t red, green, blue;
} RGBColor;
typedef struct PACK68K {
    int16_t v, h;
} Point;
typedef struct PACK68K {
    uint16_t what;
    uint32_t message, when, where;
    uint16_t modifiers;
} EventRecord;
typedef struct PACK68K {
    int16_t vRefNum;
    int32_t parID;
    uint8_t name[64];
} FSSpec;

enum { noErr = 0, fnfErr = -43, dupFNErr = -48 };
enum { fsRdPerm = 1, fsRdWrPerm = 3 };
enum { kOnSystemDisk = -32768 };
#define FOURCC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))
enum { kAppleMenu = 128, kFileMenu = 129, kEditMenu = 130 };

extern void InitGraf(void *thePortField);
extern void InitFonts(void);
extern void InitWindows(void);
extern void InitMenus(void);
extern void TEInit(void);
extern void InitDialogs(void *resumeProc);
extern void InitCursor(void);
extern void FlushEvents(uint16_t whichMask, uint16_t stopMask);
extern uint32_t TickCount(void);
extern Boolean WaitNextEvent(uint16_t mask, EventRecord *event, uint32_t sleep, void *mouseRgn);
extern Boolean StillDown(void);
extern void GetMouse(Point *where);
extern WindowRef NewCWindow(void *storage, const Rect *bounds, const uint8_t *title, Boolean visible,
                            int16_t procID, WindowRef behind, Boolean goAway, int32_t refCon);
extern void DisposeWindow(WindowRef window);
extern int16_t FindWindow(uint32_t point, WindowRef *window);
extern WindowRef FrontWindow(void);
extern void SelectWindow(WindowRef window);
extern void DragWindow(WindowRef window, uint32_t point, const Rect *limit);
extern Boolean TrackGoAway(WindowRef window, uint32_t point);
extern void BeginUpdate(WindowRef window);
extern void EndUpdate(WindowRef window);
extern MenuRef NewMenu(int16_t id, const uint8_t *title);
extern void AppendMenu(MenuRef menu, const uint8_t *data);
extern void InsertMenu(MenuRef menu, int16_t before);
extern void DrawMenuBar(void);
extern void DisableItem(MenuRef menu, int16_t item);
extern int32_t MenuSelect(uint32_t point);
extern int32_t MenuKey(int16_t ch);
extern void HiliteMenu(int16_t id);
extern void SetPort(void *port);
extern void InvalRect(const Rect *r);
extern void GlobalToLocal(uint32_t *point);
extern void RGBForeColor(const RGBColor *color);
extern void RGBBackColor(const RGBColor *color);
extern void PaintRect(const Rect *r);
extern void EraseRect(const Rect *r);
extern void FrameRect(const Rect *r);
extern void FrameRoundRect(const Rect *r, int16_t ovalWidth, int16_t ovalHeight);
extern void MoveTo(int16_t h, int16_t v);
extern void LineTo(int16_t h, int16_t v);
extern void TextFont(int16_t font);
extern void TextSize(int16_t size);
extern void DrawString(const uint8_t *s);
extern int16_t StringWidth(const uint8_t *s);
extern ControlRef NewControl(WindowRef window, const Rect *bounds, const uint8_t *title, Boolean visible,
                             int16_t value, int16_t min, int16_t max, int16_t procID,
                             int32_t refCon); /* 9th argument on the stack: "import_stack_words" */
extern void DrawControls(WindowRef window);
extern int16_t FindControl(uint32_t point, WindowRef window, ControlRef *control);
extern int16_t TrackControl(ControlRef control, uint32_t point, UniversalProcPtr action);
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
extern OSErr GetSharedLibrary(const uint8_t *libName, uint32_t arch, uint32_t loadFlags, uint32_t *connID,
                              void **mainAddr, uint8_t *errName);
extern OSErr FindSymbol(uint32_t connID, const uint8_t *symName, void **symAddr, uint8_t *symClass);
extern int32_t CallUniversalProc(UniversalProcPtr upp, uint32_t procInfo, ...);
extern UniversalProcPtr NewRoutineDescriptor(void *proc, uint32_t procInfo, int8_t isa);
extern void DisposeRoutineDescriptor(UniversalProcPtr upp);
/* A panel's preferences file in the Preferences folder, plain text. Macros, so that each program compiles
 * them for its own file name and buffers. PK_PREFS_SPEC is the body of a function that returns OSErr and
 * makes the FSSpec; `name` is a Pascal string. */
#define PK_PREFS_SPEC(name, spec, create) \
    int16_t vref; \
    int32_t dir; \
    OSErr err = FindFolder(kOnSystemDisk, FOURCC('p', 'r', 'e', 'f'), create, &vref, &dir); \
    if (err != noErr) \
        return err; \
    return FSMakeFSSpec(vref, dir, name, spec)

/* err: what making `spec` returned. Ends the function that uses it when the file cannot be written. */
#define PK_PREFS_WRITE(err, spec, ref, buf, n) \
    do { \
        if (err != noErr && err != fnfErr) \
            return; \
        err = FSpCreate(&spec, FOURCC('t', 't', 'x', 't'), FOURCC('T', 'E', 'X', 'T'), 0); \
        if ((err != noErr && err != dupFNErr) || FSpOpenDF(&spec, fsRdWrPerm, &ref) != noErr) \
            return; \
        (void)SetEOF(ref, 0); \
        (void)FSWrite(ref, &n, buf); \
        (void)FSClose(ref); \
        (void)FlushVol(0, spec.vRefNum); \
    } while (0)

#endif /* COPLAND_PANEL_KIT_TOOLBOX_H */

#if defined(PANEL_KIT_DRAW) && !defined(COPLAND_PANEL_KIT_DRAW_H)
#define COPLAND_PANEL_KIT_DRAW_H

static const uint8_t kPalette[12][3] = {{0, 0, 0},       {0, 0, 0},       {255, 255, 255}, {221, 221, 221},
                                        {170, 170, 170}, {102, 102, 102}, {255, 238, 34},  {221, 153, 0},
                                        {204, 0, 0},     {51, 68, 187},   {153, 170, 238}, {34, 153, 68}};

/* Appearance (Appearance.h): the theme's pattern and colours. A pattern is the system's: it is never
 * disposed of and never changed. Its first word is patType. */
extern int32_t GetThemePixPat(int16_t index, int16_t ***pixPat);
extern int32_t GetThemeColor(int16_t index, RGBColor *color);
extern void BackPixPat(int16_t **pixPat);
extern void BackPat(const uint8_t *pattern);
enum { kPkFacePattern = 24, kPkFaceTextColor = 27 }; /* the active modeless dialog's background and text */

static RGBColor g_fore;                                   /* the colour box() and frame() paint with */
static RGBColor g_back = {0xFFFF, 0xFFFF, 0xFFFF};        /* the background: erasing, text, controls */

static void set_fore(const RGBColor *c)
{
    g_fore = *c;
    RGBForeColor(c);
}

static void fore(int r, int g, int b) /* 0..255 */
{
    RGBColor c = {(uint16_t)(r * 257), (uint16_t)(g * 257), (uint16_t)(b * 257)};
    set_fore(&c);
}

/* A grey; with fewer than 4 bits a light one is white and a dark one black. */
static void grey(int level)
{
    if (g_mono)
        level = level >= 0x80 ? 255 : 0;
    fore(level, level, level);
}

static void set_back(int level)
{
    if (g_mono)
        level = 255;
    g_back.red = g_back.green = g_back.blue = (uint16_t)(level * 257);
    RGBBackColor(&g_back);
}

/* The background of the window's face, for the current port: what EraseRect paints and the controls erase
 * with. With at least 4 bits it is the theme's pattern and the background colour is white, so that the system
 * draws its controls (CopyBits, which colourizes) in their own colours; else, and if the theme gives no
 * pattern, plain grey DDDDDD. A pattern of patType 0 is not taken: QuickDraw disposes of such a one when the
 * port's pattern is replaced or the port is closed, and BackPat writes over it. The fore colour is left
 * black, since CopyBits colourizes with that one too. */
static void face_back(void)
{
    static const uint8_t plain[8] = {0};
    int16_t **pattern = 0;
    grey(0);
    if (!g_mono && GetThemePixPat(kPkFacePattern, &pattern) == 0 && pattern && *pattern && **pattern != 0) {
        BackPixPat(pattern);
        set_back(0xFF);
        return;
    }
    BackPat(plain);
    set_back(0xDD);
}

/* The colour of words written straight on the window's face: the theme's, else black. */
static void face_ink(void)
{
    RGBColor c;
    if (!g_mono && GetThemeColor(kPkFaceTextColor, &c) == 0)
        set_fore(&c);
    else
        grey(0);
}

/* Shows the window's face again in part of the window. */
static inline void face_box(int top, int left, int bottom, int right)
{
    Rect r = {(int16_t)top, (int16_t)left, (int16_t)bottom, (int16_t)right};
    face_back();
    EraseRect(&r);
}

/* Solid painting is done with the background set to the same colour. With 4 grays or 4 colours QuickDraw
 * otherwise turns a light colour on a white background into black: two different colours that give the
 * same pixel value. The pattern is solid, so the background colour paints nothing itself. */
static void box(int top, int left, int bottom, int right)
{
    Rect r = {(int16_t)top, (int16_t)left, (int16_t)bottom, (int16_t)right};
    RGBBackColor(&g_fore);
    PaintRect(&r);
    RGBBackColor(&g_back);
}

static void frame(int top, int left, int bottom, int right)
{
    Rect r = {(int16_t)top, (int16_t)left, (int16_t)bottom, (int16_t)right};
    RGBBackColor(&g_fore);
    FrameRect(&r);
    RGBBackColor(&g_back);
}

static void draw_art(const uint8_t *art, int size, int left, int top, int dim, int mirror)
{
    for (int y = 0; y < size; y++) {
        const uint8_t *row = art + y * (size / 2);
        for (int x = 0; x < size;) {
            int index = (row[x / 2] >> ((x & 1) ? 0 : 4)) & 15, end = x + 1;
            while (end < size && ((row[end / 2] >> ((end & 1) ? 0 : 4)) & 15) == index)
                end++;
            if (index) {
                const uint8_t *c = kPalette[index];
                if (g_one) { /* by brightness: QuickDraw alone makes every colour but white black */
                    int v = (c[0] * 30 + c[1] * 59 + c[2] * 11) / 100 >= 128 ? 255 : 0;
                    fore(v, v, v);
                } else {
                    fore(c[0] >> dim, c[1] >> dim, c[2] >> dim);
                }
                box(top + y, left + (mirror ? size - end : x), top + y + 1, left + (mirror ? size - x : end));
            }
            x = end;
        }
    }
}

/* A C string at (h, v), in the current font; centred on h if centre. */
static void text(int h, int v, const char *s, int centre)
{
    uint8_t p[64];
    int n = 0;
    while (s[n] && n < 63) {
        p[n + 1] = (uint8_t)s[n];
        n++;
    }
    p[0] = (uint8_t)n;
    MoveTo((int16_t)(centre ? h - StringWidth(p) / 2 : h), (int16_t)v);
    DrawString(p);
}

static void small_font(int small)
{
    TextFont(small ? 3 /* Geneva */ : 0 /* the system font */);
    TextSize(small ? 9 : 0);
}

/* An etched box with its title breaking the top line. */
static void group(int left, int top, int right, int bottom, const char *title)
{
    uint8_t p[32];
    int n = 0;
    top -= 3; /* as measured against the line under the strip */
    if (!g_mono) { /* in black and white one black line */
        grey(0xFF);
        frame(top + 1, left + 1, bottom + 1, right + 1);
    }
    grey(g_mono ? 0 : 0x88);
    frame(top, left, bottom, right);
    while (title[n]) {
        p[n + 1] = (uint8_t)title[n];
        n++;
    }
    p[0] = (uint8_t)n;
    Rect gap = {(int16_t)top, (int16_t)(left + 8), (int16_t)(top + 2), (int16_t)(left + 14 + StringWidth(p))};
    face_back();
    EraseRect(&gap);
    face_ink();
    MoveTo((int16_t)(left + 11), (int16_t)(top + 5));
    DrawString(p);
    grey(0);
}

static void make_menus(void)
{
    MenuRef m = NewMenu(kAppleMenu, (const uint8_t *)"\x01\x14");
    InsertMenu(m, 0);
    m = NewMenu(kFileMenu, (const uint8_t *)"\x04" "File");
#ifdef PK_FILE_ITEMS /* a program with more in its File menu */
    AppendMenu(m, PK_FILE_ITEMS);
#else
    AppendMenu(m, (const uint8_t *)"\x15" "Close Window/W;Quit/Q");
#endif
    InsertMenu(m, 0);
    m = NewMenu(kEditMenu, (const uint8_t *)"\x04" "Edit");
    AppendMenu(m, (const uint8_t *)"\x1E" "Undo/Z;(-;Cut/X;Copy/C;Paste/V");
    for (int16_t i = 1; i <= 5; i++)
        DisableItem(m, i);
    InsertMenu(m, 0);
    DrawMenuBar();
}

/* A slider's thumb, 13 x 14 and pointed at the bottom, centred on (cx, y). A macro, so that each panel
 * compiles it where it draws its slider. */
#define PK_THUMB(cx, y, outline, body, ridge) \
    do { \
        grey(outline); \
        box(y - 7, cx - 6, y + 2, cx + 7); \
        for (int i = 0; i < 5; i++) \
            box(y + 2 + i, cx - 5 + i, y + 3 + i, cx + 6 - i); \
        grey(body); \
        box(y - 6, cx - 5, y + 2, cx + 6); \
        for (int i = 0; i < 4; i++) \
            box(y + 2 + i, cx - 4 + i, y + 3 + i, cx + 5 - i); \
        grey(0xFF); \
        box(y - 6, cx - 5, y - 5, cx + 5); \
        box(y - 6, cx - 5, y + 2, cx - 4); \
        grey(ridge); \
        for (int i = -2; i <= 2; i += 2) \
            box(y - 4, cx + i, y + 1, cx + i + 1); \
    } while (0)

#endif /* COPLAND_PANEL_KIT_DRAW_H */
