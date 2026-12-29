/* ---------------------------------------------------------------------------------------------------
 * Viewer -- shows texts and pictures, plays sounds and movies. It only reads: every file is opened for
 * reading, nothing is created, written or remembered. Full programs for each kind come later (GD3); this
 * one is meant to stay small.
 *
 * One window per file, at most kMaxDocs; a message about a file is shown in that file's window. Files come
 * from the Finder ('odoc', also by dropping them on the program) and from File > Open.
 *
 * Every file is untrusted: its structure is checked (viewer_formats.h, viewer_gif.h) before QuickDraw or
 * QuickTime sees it. Texts are converted in memory (viewer_text.h). GIF has no decoder in D11E4, so it is
 * ours; JPEG goes to QuickTime's Photo - JPEG decompressor, PICT to DrawPicture, sounds and movies to
 * QuickTime with its movie controller (a Play button if the controller cannot be made).
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "viewer_formats.h"
#include "viewer_gif.h"
#include "viewer_name.h"
#include "viewer_text.h"

/* GCC copies structures with it; there is no C library here. */
void *memcpy(void *to, const void *from, __SIZE_TYPE__ n);
void *memcpy(void *to, const void *from, __SIZE_TYPE__ n)
{
    uint8_t *d = (uint8_t *)to;
    const uint8_t *s = (const uint8_t *)from;
    while (n--)
        *d++ = *s++;
    return to;
}

/* ---- InterfaceLib ---- */
extern void *NewPtr(int32_t byteCount);
extern void DisposePtr(void *p);
extern Handle NewHandle(int32_t byteCount);
extern void DisposeHandle(Handle h);
extern void HLock(Handle h);
extern OSErr GetEOF(int16_t refNum, int32_t *logEOF);
extern OSErr SetFPos(int16_t refNum, int16_t posMode, int32_t posOff);
extern OSErr FSpOpenRF(const FSSpec *spec, int8_t permission, int16_t *refNum);
extern OSErr NewAlias(const FSSpec *fromFile, const FSSpec *target, Handle *alias);
typedef struct PACK68K {
    uint32_t type, creator;
    uint16_t flags;
    int16_t v, h, folder;
} FInfo;
extern OSErr FSpGetFInfo(const FSSpec *spec, FInfo *info);
typedef struct PACK68K {
    Boolean sfGood, sfReplacing;
    uint32_t sfType;
    FSSpec sfFile;
    int16_t sfScript;
    uint16_t sfFlags;
    Boolean sfIsFolder, sfIsVolume;
    int32_t sfReserved1;
    int16_t sfReserved2;
} StandardFileReply;
extern void StandardGetFile(void *fileFilter, int16_t numTypes, const uint32_t *typeList, StandardFileReply *reply);
extern void SetWTitle(WindowRef window, const uint8_t *title);
extern void ShowWindow(WindowRef window);
extern void SizeWindow(WindowRef window, int16_t w, int16_t h, Boolean update);
extern int32_t GrowWindow(WindowRef window, uint32_t startPt, const Rect *sizeRect);
extern void DrawGrowIcon(WindowRef window);
extern void ClipRect(const Rect *r);
extern void DrawText(const void *textBuf, int16_t firstByte, int16_t byteCount);
extern int16_t CharWidth(int16_t ch);
extern void SetControlMaximum(ControlRef c, int16_t value);
extern void MoveControl(ControlRef c, int16_t h, int16_t v);
extern void SizeControl(ControlRef c, int16_t w, int16_t h);
extern void HiliteControl(ControlRef c, int16_t state);
extern void CopyBits(const void *srcBits, const void *dstBits, const Rect *srcRect, const Rect *dstRect, int16_t mode,
                     void *maskRgn);
extern int32_t GetCTSeed(void);
extern void DrawPicture(Handle picture, const Rect *dstRect);
extern int16_t NewGWorld(void **gworld, int16_t depth, const Rect *bounds, void *ctab, void *gdh, uint32_t flags);
extern void DisposeGWorld(void *gworld);
extern void GetGWorld(void **port, void **gdh);
extern void SetGWorld(void *port, void *gdh);
extern Handle GetGWorldPixMap(void *gworld);
extern Boolean LockPixels(Handle pixMap);
extern int32_t OpenDefaultComponent(uint32_t type, uint32_t subType);
extern int32_t CloseComponent(int32_t instance);

/* ---- QuickTimeLib ---- */
typedef void *Movie;
extern OSErr EnterMovies(void);
extern void ExitMovies(void);
extern OSErr GetMoviesError(void);
extern OSErr OpenMovieFile(const FSSpec *spec, int16_t *resRefNum, int8_t permission);
extern OSErr NewMovieFromFile(Movie *movie, int16_t resRefNum, int16_t *resId, uint8_t *resName, int16_t flags,
                              Boolean *dataRefWasChanged);
extern OSErr CloseMovieFile(int16_t resRefNum);
extern Movie NewMovie(int32_t flags);
extern void DisposeMovie(Movie m);
extern void GetMovieBox(Movie m, Rect *box);
extern void SetMovieBox(Movie m, const Rect *box);
extern void SetMovieGWorld(Movie m, void *port, void *gdh);
extern void MoviesTask(Movie m, int32_t maxMilliseconds);
extern void StartMovie(Movie m);
extern void StopMovie(Movie m);
extern void GoToBeginningOfMovie(Movie m);
extern Boolean IsMovieDone(Movie m);
extern int32_t GetMovieRate(Movie m);
extern int32_t MCDraw(int32_t mc, WindowRef window);
extern void *NewMovieTrack(Movie m, int32_t width, int32_t height, int16_t volume);
extern void *NewTrackMedia(void *track, uint32_t mediaType, int32_t timeScale, Handle dataRef, uint32_t dataRefType);
extern OSErr AddMediaSampleReference(void *media, int32_t dataOffset, int32_t size, int32_t durationPerSample,
                                     Handle description, int32_t numberOfSamples, int16_t sampleFlags,
                                     int32_t *sampleTime);
extern int32_t GetMediaDuration(void *media);
extern OSErr InsertMediaIntoTrack(void *track, int32_t trackStart, int32_t mediaTime, int32_t mediaDuration,
                                  int32_t mediaRate);
/* nine arguments, the ninth on the stack: "import_stack_words" */
extern int32_t MovieImportFile(int32_t component, const FSSpec *file, Movie movie, void *targetTrack,
                               void **usedTrack, int32_t atTime, int32_t *addedDuration, int32_t inFlags,
                               int32_t *outFlags);
extern int32_t NewMovieController(Movie m, const Rect *movieRect, int32_t flags);
extern void DisposeMovieController(int32_t mc);
extern int32_t MCIsPlayerEvent(int32_t mc, const EventRecord *event);
extern int32_t MCGetControllerBoundsRect(int32_t mc, Rect *bounds);
extern int32_t MCDoAction(int32_t mc, int16_t action, void *params);
extern int16_t DecompressImage(void *data, Handle description, Handle destination, const Rect *srcRect,
                               const Rect *dstRect, int16_t mode, void *mask);

_Static_assert(sizeof(FInfo) == 16 && sizeof(FSSpec) == 70 && sizeof(EventRecord) == 16, "68K layouts");
_Static_assert(sizeof(StandardFileReply) == 88, "StandardFileReply");

/* A PixMap for the GIF dots, and its colors. */
typedef struct PACK68K {
    uint8_t *baseAddr;
    uint16_t rowBytes;
    Rect bounds;
    int16_t pmVersion, packType;
    int32_t packSize, hRes, vRes;
    int16_t pixelType, pixelSize, cmpCount, cmpSize;
    int32_t planeBytes;
    Handle pmTable;
    int32_t pmReserved;
} PixMapRec;
_Static_assert(sizeof(PixMapRec) == 50, "PixMap");

typedef struct PACK68K {
    int32_t idSize;
    uint32_t cType;
    int32_t resvd1;
    int16_t resvd2, dataRefIndex, version, revisionLevel;
    uint32_t vendor, temporalQuality, spatialQuality;
    int16_t width, height;
    int32_t hRes, vRes, dataSize;
    int16_t frameCount;
    uint8_t name[32];
    int16_t depth, clutID;
} ImageDescription;
_Static_assert(sizeof(ImageDescription) == 86, "ImageDescription");

typedef struct PACK68K {
    int32_t descSize;
    uint32_t dataFormat;
    int32_t resvd1;
    int16_t resvd2, dataRefIndex, version, revlevel;
    int32_t vendor;
    int16_t numChannels, sampleSize, compressionID, packetSize;
    uint32_t sampleRate; /* 16.16 */
} SoundDescription;
_Static_assert(sizeof(SoundDescription) == 36, "SoundDescription");

enum { kMaxDocs = 8, kNotice = 16, kBar = 15, kLineHeight = 13, kAscent = 10, kMargin = 4, kTextFont = 3,
       kTextSize = 10, kTab = 24 };
enum { kMaxText = 1024 * 1024, kMaxLines = 100000, kMaxImageFile = 4 * 1024 * 1024, kMaxPict = 2 * 1024 * 1024 };
enum { kDocNone, kDocMessage, kDocAbout, kDocText, kDocGif, kDocJpeg, kDocPict, kDocMovie };
enum { kMsgNone, kMsgKind, kMsgDamaged, kMsgRead, kMsgMemory, kMsgAvi, kMsgJpeg, kMsgLarge, kMsgQuickTime };
enum { kNoteNone, kNoteCut, kNoteLines, kNoteGif };

static const char *const kMessages[] = {
    "",
    VIEWER_NAME " cannot open this kind of file.",
    "This file is damaged. " VIEWER_NAME " cannot show it.",
    "This file could not be read.",
    "There is not enough memory to open this file.",
    VIEWER_NAME " cannot play AVI movies.",
    VIEWER_NAME " cannot show this kind of JPEG picture.",
    "This picture is too large for " VIEWER_NAME ".",
    "QuickTime could not play this file.",
};
static const char *const kNotes[] = {
    "",
    "Only the first 1 MB of this file is shown.",
    "Only the first 100,000 lines are shown.",
    "Only the first picture of this GIF is shown.",
};
static const char *const kAboutLines[] = {
    VIEWER_NAME,
    "Shows texts and pictures.",
    "Plays sounds and movies.",
    "It never changes a file.",
};

typedef struct {
    int kind, message, note;
    WindowRef window;
    FSSpec spec;
    int w, h; /* the content */
    /* text */
    uint8_t *text;
    size_t length;
    uint32_t *lines;
    size_t count;
    int32_t top;
    ControlRef bar;
    /* pictures: the dots and their size */
    uint8_t *dots;
    Handle table;
    void *world;
    Handle picture;
    int image_w, image_h;
    /* sounds and movies */
    Movie movie;
    int32_t controller;
    int16_t movie_file;
    int playing;
} Doc;

static uint32_t g_qd[52]; /* QDGlobals (206 bytes, thePort at 202, screenBits.bounds at 86) */
static int g_quit;
static Doc g_docs[kMaxDocs + 1]; /* the last one is for "About" and "Close a window first." */
static uint8_t g_widths[256];
static int g_quicktime; /* EnterMovies has worked */
static FSSpec g_pending[kMaxDocs];
static int g_pending_count;
static Doc *g_scrolling;
static UniversalProcPtr g_scroll_upp;
static int g_cascade;

#include "required_events.h"

/* ---- small things ---- */
static int screen_width(void)
{
    const int16_t *s = (const int16_t *)(const void *)g_qd;
    return s[46] - s[44];
}
static int screen_height(void)
{
    const int16_t *s = (const int16_t *)(const void *)g_qd;
    return s[45] - s[43];
}

static void set_rect(Rect *r, int top, int left, int bottom, int right)
{
    r->top = (int16_t)top;
    r->left = (int16_t)left;
    r->bottom = (int16_t)bottom;
    r->right = (int16_t)right;
}

static void black_on_white(void)
{
    static const RGBColor black = {0, 0, 0}, white = {0xFFFF, 0xFFFF, 0xFFFF};
    RGBForeColor(&black);
    RGBBackColor(&white);
}

static void fill(const Rect *r, uint16_t level)
{
    RGBColor c = {level, level, level};
    RGBForeColor(&c);
    PaintRect(r);
    black_on_white();
}

static void draw_string(int x, int y, const char *s, int centre_in)
{
    uint8_t p[80];
    int n = 0;
    while (s[n] && n < 79) {
        p[n + 1] = (uint8_t)s[n];
        n++;
    }
    p[0] = (uint8_t)n;
    if (centre_in) {
        x += (centre_in - StringWidth(p)) / 2;
        if (x < 4)
            x = 4;
    }
    MoveTo((int16_t)x, (int16_t)y);
    DrawString(p);
}

static void use_text_font(void)
{
    TextFont(kTextFont);
    TextSize(kTextSize);
}

static void invalidate(Doc *d)
{
    Rect all;
    set_rect(&all, 0, 0, d->h, d->w);
    SetPort(d->window);
    InvalRect(&all);
}

/* ---- reading ---- */
typedef struct {
    int16_t ref;
} FileSource;

static int file_read(void *ctx, uint32_t off, void *buf, uint32_t n)
{
    FileSource *f = (FileSource *)ctx;
    int32_t got = (int32_t)n;
    if (SetFPos(f->ref, 1 /* fsFromStart */, (int32_t)off) != noErr || FSRead(f->ref, &got, buf) != noErr)
        return -1;
    return got == (int32_t)n ? 0 : -1;
}

/* The whole data fork (or its first `limit` bytes) in a new block; 0 with *message set. */
static uint8_t *load(FileSource *f, uint32_t size, uint32_t limit, uint32_t *got, int *message)
{
    uint32_t n = size < limit ? size : limit;
    uint8_t *p = (uint8_t *)NewPtr((int32_t)(n ? n : 1u));
    *got = n;
    if (!p) {
        *message = kMsgMemory;
    } else if (n && file_read(f, 0, p, n)) {
        DisposePtr(p);
        p = 0;
        *message = kMsgRead;
    }
    return p;
}

static int message_of(int result)
{
    return result == kVwTooLarge ? kMsgLarge : result == kVwUnsupported ? kMsgKind : kMsgDamaged;
}

/* ---- the window ---- */
static int notice_height(const Doc *d)
{
    return d->note ? kNotice : 0;
}

static int new_window(Doc *d, int w, int h, int resizable)
{
    VIEWER_PSTR(about_title, "About " VIEWER_NAME);
    Rect bounds;
    int left = 24 + 18 * g_cascade, top = 42 + 18 * g_cascade;

    if (left + w > screen_width())
        left = screen_width() - w - 2 > 2 ? screen_width() - w - 2 : 2;
    if (top + h > screen_height())
        top = screen_height() - h - 2 > 40 ? screen_height() - h - 2 : 40;
    g_cascade = (g_cascade + 1) % 6;
    set_rect(&bounds, top, left, top + h, left + w);
    d->w = w;
    d->h = h;
    d->window = NewCWindow(0, &bounds, d->kind == kDocAbout ? (const uint8_t *)&about_title : d->spec.name, 0,
                           resizable ? 0 /* documentProc */ : 4 /* noGrowDocProc */, (WindowRef)(intptr_t)-1, 1, 0);
    if (!d->window)
        return 0;
    SetPort(d->window);
    use_text_font();
    black_on_white();
    return 1;
}

/* ---- text ---- */
static int text_bottom(const Doc *d)
{
    return d->h - kBar;
}
static int text_rows(const Doc *d)
{
    int rows = (text_bottom(d) - notice_height(d) - 2) / kLineHeight;
    return rows > 1 ? rows : 1;
}
static int32_t text_max_top(const Doc *d)
{
    int32_t m = (int32_t)d->count - text_rows(d);
    return m > 0 ? m : 0;
}

/* The bar's value for the top line: itself, or scaled when there are more lines than a control counts. */
static int16_t bar_value(const Doc *d, int32_t top)
{
    int32_t max = text_max_top(d);
    return (int16_t)(max <= 32000 ? top : (int32_t)((uint32_t)top * 32000u / (uint32_t)max)); /* at most 100,000 lines */
}

static void update_bar(Doc *d)
{
    int32_t max = text_max_top(d);
    if (!d->bar)
        return;
    SetControlMaximum(d->bar, (int16_t)(max <= 32000 ? max : 32000));
    SetControlValue(d->bar, bar_value(d, d->top));
    HiliteControl(d->bar, max ? 0 : 255);
}

/* Wraps to the window's width; the line at the top stays. */
static int lay_out(Doc *d)
{
    int width = d->w - kBar - 2 * kMargin, more = 0;
    size_t count, i;
    uint32_t at = d->lines && (size_t)d->top < d->count ? d->lines[d->top] : 0;

    if (d->lines)
        DisposePtr(d->lines);
    d->count = 0;
    count = vw_layout(d->text, d->length, g_widths, width, kTab, 0, kMaxLines, &more);
    d->lines = (uint32_t *)NewPtr((int32_t)(count ? count * 4u : 4u));
    if (!d->lines)
        return 0;
    d->count = vw_layout(d->text, d->length, g_widths, width, kTab, d->lines, count, 0);
    if (more && !d->note)
        d->note = kNoteLines;
    for (i = 0; i + 1 < d->count && d->lines[i + 1] <= at; i++)
        ;
    d->top = (int32_t)i;
    if (d->top > text_max_top(d))
        d->top = text_max_top(d);
    return 1;
}

static void draw_line(const Doc *d, size_t i, int y)
{
    size_t at = d->lines[i];
    size_t end = i + 1 < d->count ? d->lines[i + 1] : vw_next_line(d->text, d->length, at, g_widths,
                                                                 d->w - kBar - 2 * kMargin, kTab);
    size_t from = at;
    int x = 0, start_x = 0;

    while (end > at && d->text[end - 1] == '\r')
        end--;
    for (; at <= end; at++) {
        if (at == end || d->text[at] == '\t') {
            if (at > from) {
                size_t n = at - from > 1000 ? 1000 : at - from;
                MoveTo((int16_t)(kMargin + start_x), (int16_t)y);
                DrawText(d->text + from, 0, (int16_t)n);
            }
            from = at + 1;
            if (at < end)
                start_x = x = vw_advance(x, '\t', g_widths, kTab);
        } else {
            x += g_widths[d->text[at]];
        }
    }
}

static void draw_text(Doc *d)
{
    Rect area;
    int rows = text_rows(d), i, y = notice_height(d) + 2 + kAscent;

    set_rect(&area, notice_height(d), 0, text_bottom(d), d->w - kBar);
    ClipRect(&area);
    black_on_white();
    EraseRect(&area);
    use_text_font();
    for (i = 0; i < rows && (size_t)(d->top + i) < d->count; i++, y += kLineHeight)
        draw_line(d, (size_t)(d->top + i), y);
    set_rect(&area, -32000, -32000, 32000, 32000);
    ClipRect(&area);
}

static void scroll_to(Doc *d, int32_t top)
{
    if (top > text_max_top(d))
        top = text_max_top(d);
    if (top < 0)
        top = 0;
    if (top == d->top)
        return;
    d->top = top;
    SetPort(d->window);
    draw_text(d);
    if (d->bar)
        SetControlValue(d->bar, bar_value(d, top));
}

static void scroll_part(Doc *d, int16_t part)
{
    int page = text_rows(d) > 1 ? text_rows(d) - 1 : 1;
    if (part == 20) /* up button */
        scroll_to(d, d->top - 1);
    else if (part == 21)
        scroll_to(d, d->top + 1);
    else if (part == 22)
        scroll_to(d, d->top - page);
    else if (part == 23)
        scroll_to(d, d->top + page);
}

static void scroll_action(ControlRef control, int16_t part)
{
    (void)control;
    if (g_scrolling)
        scroll_part(g_scrolling, part);
}
/* elf2pef gives a function's address through a data word only (a TVector). */
static void (*const volatile scroll_action_proc)(ControlRef, int16_t) = scroll_action;

static void place_bar(Doc *d)
{
    MoveControl(d->bar, (int16_t)(d->w - kBar), (int16_t)(notice_height(d) - 1));
    SizeControl(d->bar, 16, (int16_t)(d->h - notice_height(d) - kBar + 2));
}

static int open_text(Doc *d, FileSource *f, uint32_t size, int *message)
{
    uint32_t got;
    int w = screen_width() - 40, h = screen_height() - 80, enc;
    Rect r;

    d->text = load(f, size, kMaxText, &got, message);
    if (!d->text)
        return 0;
    enc = vw_detect(d->text, got, got < size);
    d->length = vw_convert(d->text, got, enc);
    if (got < size)
        d->note = kNoteCut;
    d->kind = kDocText;
    if (w > 500)
        w = 500;
    if (h > 340)
        h = 340;
    if (!new_window(d, w, h, 1) || !lay_out(d)) {
        *message = kMsgMemory;
        return 0;
    }
    set_rect(&r, notice_height(d) - 1, d->w - kBar, d->h - kBar + 1, d->w + 1);
    d->bar = NewControl(d->window, &r, (const uint8_t *)"\0", 1, 0, 0, 0, 16 /* scrollBarProc */, 0);
    if (!d->bar) {
        *message = kMsgMemory;
        return 0;
    }
    update_bar(d);
    return 1;
}

/* ---- pictures ---- */
/* The window for a picture of iw x ih dots. */
static int picture_window(Doc *d, int iw, int ih)
{
    int w, h;
    vw_fit(iw, ih, screen_width() - 40, screen_height() - 80 - notice_height(d), &w, &h);
    d->image_w = iw;
    d->image_h = ih;
    return new_window(d, w < 128 ? 128 : w, (h < 64 ? 64 : h) + notice_height(d), 1);
}

static int open_gif(Doc *d, FileSource *f, uint32_t size, int *message)
{
    uint32_t got;
    uint8_t *file, pal[256][3];
    VwGif g;
    VwGifWork *work = 0;
    int r, dw = 0, dh = 0, y, row, ok = 0;

    if (size > kMaxImageFile) {
        *message = kMsgLarge;
        return 0;
    }
    file = load(f, size, kMaxImageFile, &got, message);
    if (!file)
        return 0;
    r = vw_gif_open(file, got, &g);
    if (r == kVwOk) {
        vw_fit(g.width, g.height, screen_width() - 40, screen_height() - 80 - kNotice, &dw, &dh);
        row = (dw + 3) & ~3;
        d->dots = (uint8_t *)NewPtr(row * dh);
        d->table = NewHandle(8 + 256 * 8);
        work = (VwGifWork *)NewPtr((int32_t)sizeof *work);
        if (!d->dots || !d->table || !work) {
            *message = kMsgMemory;
        } else if ((r = vw_gif_decode(file, got, &g, dw, dh, d->dots, pal, work)) == kVwOk) {
            uint8_t *t;
            int i;
            for (y = dh - 1; y > 0 && row != dw; y--) /* rows to their places, the last first */
                for (i = dw - 1; i >= 0; i--)
                    d->dots[y * row + i] = d->dots[y * dw + i];
            HLock(d->table);
            t = (uint8_t *)*d->table;
            *(int32_t *)(void *)t = GetCTSeed();
            *(uint16_t *)(void *)(t + 4) = 0;
            *(uint16_t *)(void *)(t + 6) = 255;
            for (i = 0; i < 256; i++) {
                uint16_t *e = (uint16_t *)(void *)(t + 8 + i * 8);
                e[0] = (uint16_t)i;
                e[1] = (uint16_t)(pal[i][0] * 257);
                e[2] = (uint16_t)(pal[i][1] * 257);
                e[3] = (uint16_t)(pal[i][2] * 257);
            }
            d->kind = kDocGif;
            if (g.pictures > 1)
                d->note = kNoteGif;
            ok = picture_window(d, dw, dh);
            if (!ok)
                *message = kMsgMemory;
        } else {
            *message = message_of(r);
        }
    } else {
        *message = message_of(r);
    }
    if (work)
        DisposePtr(work);
    DisposePtr(file);
    return ok;
}

static int open_jpeg(Doc *d, FileSource *f, uint32_t size, int *message)
{
    uint32_t got;
    uint8_t *file;
    Handle desc = 0, pm;
    int w = 0, h = 0, comps = 0, r, dw, dh, ok = 0;
    Rect bounds;

    if (size > kMaxImageFile) {
        *message = kMsgLarge;
        return 0;
    }
    file = load(f, size, kMaxImageFile, &got, message);
    if (!file)
        return 0;
    r = vw_jpeg_check(file, got, &w, &h, &comps);
    if (r != kVwOk) {
        *message = r == kVwUnsupported ? kMsgJpeg : message_of(r);
    } else {
        vw_fit(w, h, screen_width() - 40, screen_height() - 80, &dw, &dh);
        set_rect(&bounds, 0, 0, dh, dw);
        desc = NewHandle((int32_t)sizeof(ImageDescription));
        if (!desc || (NewGWorld(&d->world, 16, &bounds, 0, 0, 0) != noErr &&
                      NewGWorld(&d->world, 16, &bounds, 0, 0, 4 /* useTempMem */) != noErr)) {
            d->world = 0;
            *message = kMsgMemory;
        } else {
            ImageDescription *id;
            void *port, *gdh;
            int16_t err;
            uint8_t *clear;
            uint32_t i;
            HLock(desc);
            id = (ImageDescription *)(void *)*desc;
            clear = (uint8_t *)id;
            for (i = 0; i < sizeof *id; i++)
                clear[i] = 0;
            id->idSize = (int32_t)sizeof *id;
            id->cType = FOURCC('j', 'p', 'e', 'g');
            id->version = 1;
            id->revisionLevel = 1;
            id->vendor = FOURCC('a', 'p', 'p', 'l');
            id->spatialQuality = 0x200;
            id->width = (int16_t)w;
            id->height = (int16_t)h;
            id->hRes = id->vRes = 72 << 16;
            id->dataSize = (int32_t)got;
            id->frameCount = 1;
            id->depth = comps == 1 ? 40 : 24;
            id->clutID = -1;
            GetGWorld(&port, &gdh);
            SetGWorld(d->world, 0);
            pm = GetGWorldPixMap(d->world);
            if (!pm || !LockPixels(pm)) {
                *message = kMsgMemory;
            } else {
                black_on_white();
                EraseRect(&bounds);
                err = DecompressImage(file, desc, pm, 0, &bounds, 0 /* srcCopy */, 0);
                if (err != noErr) {
                    *message = err == -108 ? kMsgMemory : kMsgQuickTime;
                } else {
                    d->kind = kDocJpeg;
                    ok = 1;
                }
            }
            SetGWorld(port, gdh);
            if (ok && !picture_window(d, dw, dh)) {
                ok = 0;
                *message = kMsgMemory;
            }
        }
    }
    if (desc)
        DisposeHandle(desc);
    DisposePtr(file);
    return ok;
}

static int open_pict(Doc *d, FileSource *f, uint32_t size, int *message)
{
    size_t start = 0;
    int frame[4], r;
    uint32_t n;

    if (size > kMaxPict) {
        *message = kMsgLarge;
        return 0;
    }
    d->picture = NewHandle((int32_t)(size ? size : 1u));
    if (!d->picture) {
        *message = kMsgMemory;
        return 0;
    }
    HLock(d->picture);
    if (size == 0 || file_read(f, 0, *d->picture, size)) {
        *message = size ? kMsgRead : kMsgDamaged;
        return 0;
    }
    r = vw_pict_check((const uint8_t *)*d->picture, size, &start, frame);
    if (r != kVwOk) {
        *message = message_of(r);
        return 0;
    }
    if (start) { /* without the file's header */
        uint8_t *p = (uint8_t *)*d->picture;
        for (n = 0; n < size - (uint32_t)start; n++)
            p[n] = p[n + start];
    }
    d->kind = kDocPict;
    if (!picture_window(d, frame[3] - frame[1], frame[2] - frame[0])) {
        *message = kMsgMemory;
        return 0;
    }
    return 1;
}

static void draw_picture(Doc *d)
{
    Rect all, dst, src;
    int w, h, top = notice_height(d);
    void *bits = d->window + 2; /* a color window's port: CopyBits knows it by its version word */

    set_rect(&all, top, 0, d->h, d->w);
    black_on_white();
    EraseRect(&all);
    vw_fit(d->image_w, d->image_h, d->w, d->h - top, &w, &h);
    set_rect(&dst, top + (d->h - top - h) / 2, (d->w - w) / 2, 0, 0);
    dst.bottom = (int16_t)(dst.top + h);
    dst.right = (int16_t)(dst.left + w);
    set_rect(&src, 0, 0, d->image_h, d->image_w);
    ClipRect(&all);
    if (d->kind == kDocGif) {
        PixMapRec pm;
        uint8_t *clear = (uint8_t *)&pm;
        uint32_t i;
        for (i = 0; i < sizeof pm; i++)
            clear[i] = 0;
        pm.baseAddr = d->dots;
        pm.rowBytes = (uint16_t)(((d->image_w + 3) & ~3) | 0x8000);
        pm.bounds = src;
        pm.hRes = pm.vRes = 72 << 16;
        pm.pixelSize = 8;
        pm.cmpCount = 1;
        pm.cmpSize = 8;
        pm.pmTable = d->table;
        CopyBits(&pm, bits, &src, &dst, 0, 0);
    } else if (d->kind == kDocJpeg) {
        Handle pm = GetGWorldPixMap(d->world);
        if (pm && LockPixels(pm))
            CopyBits(*pm, bits, &src, &dst, 0, 0);
    } else {
        DrawPicture(d->picture, &dst);
        black_on_white();
        use_text_font();
    }
    set_rect(&all, -32000, -32000, 32000, 32000);
    ClipRect(&all);
}

/* ---- sounds and movies ---- */
static void button_rect(const Doc *d, Rect *r)
{
    set_rect(r, d->h - 28, d->w / 2 - 40, d->h - 8, d->w / 2 + 40);
}

/* A sound track over a WAVE file's own samples: nothing is loaded or written. The same QuickTime calls and
 * sample formats D11E4's WAVE importer uses, with the samples' place taken from vw_wave_parse. */
static int wave_track(Movie movie, const FSSpec *spec, const vw_wave *w)
{
    Handle alias = 0, desc;
    SoundDescription *sd;
    void *track, *media;
    uint8_t *clear;
    uint32_t i;
    int32_t at = 0;
    int ok = 0;

    desc = NewHandle((int32_t)sizeof(SoundDescription));
    if (!desc)
        return 0;
    HLock(desc);
    sd = (SoundDescription *)(void *)*desc;
    clear = (uint8_t *)sd;
    for (i = 0; i < sizeof *sd; i++)
        clear[i] = 0;
    sd->descSize = (int32_t)sizeof *sd;
    sd->dataFormat = w->bits == 8 ? FOURCC('r', 'a', 'w', ' ') : FOURCC('s', 'o', 'w', 't');
    sd->dataRefIndex = 1;
    sd->numChannels = (int16_t)w->channels;
    sd->sampleSize = (int16_t)w->bits;
    sd->sampleRate = w->rate << 16;
    if (NewAlias(0, spec, &alias) == noErr) {
        track = NewMovieTrack(movie, 0, 0, 0x100 /* full volume */);
        media = track ? NewTrackMedia(track, FOURCC('s', 'o', 'u', 'n'), (int32_t)w->rate, alias,
                                      FOURCC('a', 'l', 'i', 's'))
                      : 0;
        ok = media &&
             AddMediaSampleReference(media, (int32_t)w->data_off, (int32_t)w->data_len, 1, desc,
                                     (int32_t)w->frames, 0, &at) == noErr &&
             InsertMediaIntoTrack(track, 0, 0, GetMediaDuration(media), 0x10000) == noErr;
        DisposeHandle(alias);
    }
    DisposeHandle(desc);
    return ok;
}

static int open_movie(Doc *d, FileSource *f, uint32_t size, int kind, int *message)
{
    vw_wave wave = {0, 0, 0, 0, 0, 0};
    Rect box, bar;
    int w, h, r, imported = kind != kVwMovie;

    if (kind == kVwMovie) {
        int16_t ref;
        int32_t rsrc = 0;
        if (FSpOpenRF(&d->spec, fsRdPerm, &ref) == noErr) {
            (void)GetEOF(ref, &rsrc);
            (void)FSClose(ref);
        }
        r = vw_movie_check(file_read, f, size, rsrc > 0);
    } else if (kind == kVwAiff) {
        r = vw_aiff_check(file_read, f, size);
    } else {
        r = vw_wave_parse(file_read, f, size, &wave);
    }
    if (r != kVwOk) {
        *message = r == kVwUnsupported ? kMsgQuickTime : message_of(r);
        return 0;
    }
    if (!g_quicktime && EnterMovies() != noErr) {
        *message = kMsgQuickTime;
        return 0;
    }
    g_quicktime = 1;
    d->kind = kDocMovie;
    if (!new_window(d, 240, 64, 0)) {
        *message = kMsgMemory;
        return 0;
    }
    if (kind == kVwWave) {
        d->movie = NewMovie(1 /* newMovieActive */);
        if (!d->movie || !wave_track(d->movie, &d->spec, &wave)) {
            *message = kMsgQuickTime;
            return 0;
        }
        SetMovieGWorld(d->movie, d->window, 0);
    } else if (imported) {
        uint32_t type;
        uint8_t head[12];
        int32_t importer, added = 0, out = 0;
        void *track = 0;
        type = file_read(f, 0, head, 12) == 0 && vw_be32(head + 8) == FOURCC('A', 'I', 'F', 'C')
                       ? FOURCC('A', 'I', 'F', 'C')
                       : FOURCC('A', 'I', 'F', 'F');
        d->movie = NewMovie(1 /* newMovieActive */);
        importer = d->movie ? OpenDefaultComponent(FOURCC('e', 'a', 't', ' '), type) : 0;
        if (!importer) {
            *message = kMsgQuickTime;
            return 0;
        }
        SetMovieGWorld(d->movie, d->window, 0);
        r = MovieImportFile(importer, &d->spec, d->movie, 0, &track, 0, &added,
                            1 /* movieImportCreateTrack */, &out);
        (void)CloseComponent(importer);
        if (r != noErr || added <= 0) {
            *message = kMsgQuickTime;
            return 0;
        }
    } else {
        int16_t id = 0;
        Boolean changed = 0;
        if (OpenMovieFile(&d->spec, &d->movie_file, fsRdPerm) != noErr) {
            d->movie_file = 0;
            *message = kMsgQuickTime;
            return 0;
        }
        if (NewMovieFromFile(&d->movie, d->movie_file, &id, 0, 1 /* newMovieActive */, &changed) != noErr) {
            d->movie = 0;
            *message = kMsgQuickTime;
            return 0;
        }
        SetMovieGWorld(d->movie, d->window, 0);
    }
    GetMovieBox(d->movie, &box);
    w = box.right - box.left;
    h = box.bottom - box.top;
    if (w > 0 && h > 0) {
        vw_fit(w, h, screen_width() - 40, screen_height() - 100, &w, &h);
        set_rect(&box, 0, 0, h, w);
        SetMovieBox(d->movie, &box);
    } else { /* a sound: only the controller */
        w = 240;
        h = 0;
        set_rect(&box, 0, 0, 0, w);
    }
    d->controller = NewMovieController(d->movie, &box, 1 /* mcTopLeftMovie */);
    if (d->controller) {
        set_rect(&bar, 0, 0, 0, 0);
        (void)MCGetControllerBoundsRect(d->controller, &bar);
        if (bar.right > w)
            w = bar.right;
        d->w = w;
        d->h = bar.bottom > h ? bar.bottom : h + 16;
    } else {
        d->w = w < 128 ? 128 : w;
        d->h = h + 36;
    }
    SizeWindow(d->window, (int16_t)d->w, (int16_t)d->h, 1);
    return 1;
}

static void toggle_play(Doc *d)
{
    d->playing = GetMovieRate(d->movie) == 0; /* the controller may have started or stopped it */
    if (d->playing) {
        if (IsMovieDone(d->movie))
            GoToBeginningOfMovie(d->movie);
        if (d->controller)
            (void)MCDoAction(d->controller, 8 /* mcActionPlay */, (void *)(uintptr_t)0x00010000u);
        else
            StartMovie(d->movie);
    } else {
        if (d->controller)
            (void)MCDoAction(d->controller, 8, 0);
        else
            StopMovie(d->movie);
    }
    if (!d->controller)
        invalidate(d);
}

/* ---- opening and closing ---- */
static void release(Doc *d)
{
    if (d->controller)
        DisposeMovieController(d->controller);
    d->controller = 0;
    if (d->movie)
        DisposeMovie(d->movie);
    d->movie = 0;
    if (d->movie_file)
        (void)CloseMovieFile(d->movie_file);
    d->movie_file = 0;
    if (d->window)
        DisposeWindow(d->window); /* its controls go with it */
    d->window = 0;
    d->bar = 0;
    if (d->text)
        DisposePtr(d->text);
    d->text = 0;
    if (d->lines)
        DisposePtr(d->lines);
    d->lines = 0;
    d->count = 0;
    if (d->dots)
        DisposePtr(d->dots);
    d->dots = 0;
    if (d->table)
        DisposeHandle(d->table);
    d->table = 0;
    if (d->world)
        DisposeGWorld(d->world);
    d->world = 0;
    if (d->picture)
        DisposeHandle(d->picture);
    d->picture = 0;
}

static void close_doc(Doc *d)
{
    if (g_scrolling == d)
        g_scrolling = 0;
    release(d);
    d->kind = kDocNone;
}

static void show_message(Doc *d, int message)
{
    release(d);
    d->kind = kDocMessage;
    d->message = message;
    d->note = kNoteNone;
    if (!new_window(d, 340, 64, 0))
        d->kind = kDocNone;
}

/* The window for "About Viewer" (lines) and "Close a window first." */
static void show_notice_window(int about)
{
    Doc *d = &g_docs[kMaxDocs];
    VIEWER_PSTR(blank, VIEWER_NAME);
    uint32_t i;

    close_doc(d);
    d->message = about ? 0 : 1;
    d->note = kNoteNone;
    d->kind = about ? kDocAbout : kDocMessage;
    for (i = 0; i <= blank.n; i++)
        d->spec.name[i] = ((const uint8_t *)&blank)[i];
    if (!about)
        d->message = -1;
    if (!new_window(d, 300, about ? 92 : 64, 0)) {
        d->kind = kDocNone;
        return;
    }
    ShowWindow(d->window);
}

static int same_file(const FSSpec *a, const FSSpec *b)
{
    int i;
    if (a->vRefNum != b->vRefNum || a->parID != b->parID || a->name[0] != b->name[0])
        return 0;
    for (i = 1; i <= a->name[0]; i++)
        if (a->name[i] != b->name[i])
            return 0;
    return 1;
}

static void open_file(const FSSpec *spec)
{
    Doc *d = 0;
    FInfo info;
    FileSource f;
    uint8_t head[16];
    int32_t size = 0;
    uint32_t n;
    int i, kind, message = kMsgNone, ok = 0;

    for (i = 0; i < kMaxDocs; i++) {
        if (g_docs[i].kind != kDocNone && same_file(&g_docs[i].spec, spec)) {
            SelectWindow(g_docs[i].window);
            return;
        }
        if (!d && g_docs[i].kind == kDocNone)
            d = &g_docs[i];
    }
    if (!d) {
        show_notice_window(0);
        return;
    }
    {
        uint8_t *p = (uint8_t *)d;
        uint32_t j;
        for (j = 0; j < sizeof *d; j++)
            p[j] = 0;
    }
    d->spec = *spec;
    if (FSpGetFInfo(spec, &info) != noErr || FSpOpenDF(spec, fsRdPerm, &f.ref) != noErr) {
        show_message(d, kMsgRead);
    } else {
        if (GetEOF(f.ref, &size) != noErr || size < 0) {
            message = kMsgRead;
        } else {
            n = (uint32_t)size < sizeof head ? (uint32_t)size : (uint32_t)sizeof head;
            if (n && file_read(&f, 0, head, n)) {
                message = kMsgRead;
            } else {
                kind = vw_kind_of(info.type, head, n);
                if (kind == kVwText)
                    ok = open_text(d, &f, (uint32_t)size, &message);
                else if (kind == kVwGif)
                    ok = open_gif(d, &f, (uint32_t)size, &message);
                else if (kind == kVwJpeg)
                    ok = open_jpeg(d, &f, (uint32_t)size, &message);
                else if (kind == kVwPict)
                    ok = open_pict(d, &f, (uint32_t)size, &message);
                else if (kind == kVwMovie || kind == kVwAiff || kind == kVwWave)
                    ok = open_movie(d, &f, (uint32_t)size, kind, &message);
                else
                    message = kind == kVwAvi ? kMsgAvi : kMsgKind;
            }
        }
        (void)FSClose(f.ref);
        if (!ok)
            show_message(d, message ? message : kMsgDamaged);
    }
    if (d->kind != kDocNone)
        ShowWindow(d->window);
}

static void open_dialog(void)
{
    static const uint32_t types[8] = {FOURCC('T', 'E', 'X', 'T'), FOURCC('G', 'I', 'F', 'f'),
                                      FOURCC('J', 'P', 'E', 'G'), FOURCC('P', 'I', 'C', 'T'),
                                      FOURCC('M', 'o', 'o', 'V'), FOURCC('A', 'I', 'F', 'F'),
                                      FOURCC('A', 'I', 'F', 'C'), FOURCC('W', 'A', 'V', 'E')};
    static StandardFileReply reply;
    InitCursor();
    StandardGetFile(0, 8, types, &reply);
    if (reply.sfGood)
        open_file(&reply.sfFile);
}

/* ---- drawing ---- */
static void draw_doc(Doc *d)
{
    Rect r;
    SetPort(d->window);
    black_on_white();
    use_text_font();
    if (d->note) {
        set_rect(&r, 0, 0, kNotice, d->w);
        fill(&r, 0xDDDD);
        {
            static const RGBColor grey = {0xDDDD, 0xDDDD, 0xDDDD};
            RGBBackColor(&grey);
            draw_string(kMargin, 12, kNotes[d->note], 0);
            black_on_white();
        }
    }
    if (d->kind == kDocMessage) {
        set_rect(&r, 0, 0, d->h, d->w);
        EraseRect(&r);
        draw_string(0, d->h / 2 + 4, d->message < 0 ? "Close a window first." : kMessages[d->message], d->w);
    } else if (d->kind == kDocAbout) {
        int i;
        set_rect(&r, 0, 0, d->h, d->w);
        EraseRect(&r);
        for (i = 0; i < 4; i++)
            draw_string(0, 24 + 18 * i, kAboutLines[i], d->w);
    } else if (d->kind == kDocText) {
        draw_text(d);
        set_rect(&r, d->h - kBar, 0, d->h, d->w - kBar);
        EraseRect(&r);
        DrawControls(d->window);
        /* only the grow box of DrawGrowIcon, not its scroll bar lines */
        set_rect(&r, d->h - kBar, d->w - kBar, d->h, d->w);
        ClipRect(&r);
        DrawGrowIcon(d->window);
        set_rect(&r, -32000, -32000, 32000, 32000);
        ClipRect(&r);
    } else if (d->kind == kDocMovie) {
        set_rect(&r, 0, 0, d->h, d->w);
        if (d->controller) {
            (void)MCDraw(d->controller, d->window);
        } else {
            EraseRect(&r);
            button_rect(d, &r);
            FrameRoundRect(&r, 10, 10);
            draw_string(r.left, r.top + 14, d->playing ? "Stop" : "Play", r.right - r.left);
            (void)GetMoviesError();
        }
    } else {
        draw_picture(d);
        set_rect(&r, d->h - kBar, d->w - kBar, d->h, d->w);
        ClipRect(&r);
        DrawGrowIcon(d->window);
        set_rect(&r, -32000, -32000, 32000, 32000);
        ClipRect(&r);
    }
}

/* ---- events ---- */
static Doc *doc_of(WindowRef w)
{
    int i;
    for (i = 0; i <= kMaxDocs; i++)
        if (w && g_docs[i].kind != kDocNone && g_docs[i].window == w)
            return &g_docs[i];
    return 0;
}

static void menu_command(int32_t choice)
{
    int menu = choice >> 16, item = choice & 0xFFFF;
    if (menu == kAppleMenu && item == 1) {
        show_notice_window(1);
    } else if (menu == kFileMenu) {
        if (item == 1)
            open_dialog();
        else if (item == 2) {
            Doc *d = doc_of(FrontWindow());
            if (d)
                close_doc(d);
        } else if (item == 4) {
            g_quit = 1;
        }
    }
    HiliteMenu(0);
}

static void grow(Doc *d, uint32_t where)
{
    Rect limit, all;
    int32_t size;
    set_rect(&limit, 80, 140, screen_height(), screen_width());
    size = GrowWindow(d->window, where, &limit);
    if (!size)
        return;
    d->w = size & 0xFFFF;
    d->h = (size >> 16) & 0xFFFF;
    SizeWindow(d->window, (int16_t)d->w, (int16_t)d->h, 1);
    SetPort(d->window);
    set_rect(&all, 0, 0, d->h, d->w);
    EraseRect(&all);
    if (d->kind == kDocText) {
        use_text_font();
        place_bar(d);
        if (!lay_out(d)) {
            show_message(d, kMsgMemory);
            if (d->kind != kDocNone)
                ShowWindow(d->window);
            return;
        }
        update_bar(d);
    }
    invalidate(d);
}

static void content_click(Doc *d, const EventRecord *ev)
{
    uint32_t where = ev->where;
    SetPort(d->window);
    GlobalToLocal(&where);
    if (d->kind == kDocText) {
        ControlRef c = 0;
        int16_t part = FindControl(where, d->window, &c);
        if (part && c == d->bar) {
            if (part == 129) { /* the thumb */
                if (TrackControl(c, where, 0)) {
                    int32_t max = text_max_top(d), v = GetControlValue(c);
                    d->top = -1;
                    scroll_to(d, max <= 32000 ? v : (int32_t)((uint32_t)v * (uint32_t)max / 32000u));
                }
            } else {
                g_scrolling = d;
                (void)TrackControl(c, where, g_scroll_upp);
                g_scrolling = 0;
            }
        }
    } else if (d->kind == kDocMovie && !d->controller) {
        Rect r;
        int h = (int16_t)where, v = (int16_t)(where >> 16);
        button_rect(d, &r);
        if (h >= r.left && h < r.right && v >= r.top && v < r.bottom)
            toggle_play(d);
    }
}

static void key(Doc *d, uint8_t c)
{
    if (d->kind == kDocText) {
        int page = text_rows(d) > 1 ? text_rows(d) - 1 : 1;
        if (c == 30)
            scroll_to(d, d->top - 1);
        else if (c == 31)
            scroll_to(d, d->top + 1);
        else if (c == 11)
            scroll_to(d, d->top - page);
        else if (c == 12 || c == ' ')
            scroll_to(d, d->top + page);
        else if (c == 1)
            scroll_to(d, 0);
        else if (c == 4)
            scroll_to(d, text_max_top(d));
    } else if (d->kind == kDocMovie && c == ' ') {
        toggle_play(d);
    }
}

static void handle(EventRecord *ev)
{
    Doc *d;
    if (ev->what == 1) { /* mouseDown */
        WindowRef w = 0;
        int16_t part = FindWindow(ev->where, &w);
        if (part == 1) {
            menu_command(MenuSelect(ev->where));
            return;
        }
        d = doc_of(w);
        if (!d)
            return;
        if (part == 4) {
            static const Rect limit = {-32000, -32000, 32000, 32000};
            DragWindow(w, ev->where, &limit);
        } else if (part == 6) {
            if (TrackGoAway(w, ev->where))
                close_doc(d);
        } else if (part == 5) {
            grow(d, ev->where);
        } else if (part == 3) {
            if (FrontWindow() != w)
                SelectWindow(w);
            else
                content_click(d, ev);
        }
    } else if (ev->what == 3 || ev->what == 5) { /* keyDown, autoKey */
        if (ev->modifiers & 0x0100u) {
            if (ev->what == 3)
                menu_command(MenuKey((uint8_t)ev->message));
        } else if ((d = doc_of(FrontWindow())) != 0 && !(ev->what == 5 && (uint8_t)ev->message == ' ')) {
            key(d, (uint8_t)ev->message);
        }
    } else if (ev->what == kHighLevelEvent) {
        (void)AEProcessAppleEvent(ev);
    } else if (ev->what == 6) { /* updateEvt */
        d = doc_of((WindowRef)(uintptr_t)ev->message);
        if (d) {
            BeginUpdate(d->window);
            draw_doc(d);
            EndUpdate(d->window);
        }
    }
}

/* ---- Apple events ---- */
extern OSErr AEGetParamDesc(const AEDesc *event, uint32_t keyword, uint32_t type, AEDesc *result);
extern OSErr AECountItems(const AEDesc *list, int32_t *count);
extern OSErr AEGetNthPtr(const AEDesc *list, int32_t index, uint32_t type, uint32_t *keyword, uint32_t *actualType,
                         void *data, int32_t maximum, int32_t *actual);
extern OSErr AEDisposeDesc(AEDesc *desc);

static OSErr handle_documents(const AEDesc *event, AEDesc *reply, int32_t refcon)
{
    AEDesc list;
    int32_t count = 0, i;
    OSErr err;
    (void)reply;
    (void)refcon;
    err = AEGetParamDesc(event, FOURCC('-', '-', '-', '-'), FOURCC('l', 'i', 's', 't'), &list);
    if (err != noErr)
        return err;
    if (AECountItems(&list, &count) == noErr) {
        for (i = 1; i <= count && g_pending_count < kMaxDocs; i++) {
            uint32_t keyword = 0, type = 0;
            int32_t actual = 0;
            if (AEGetNthPtr(&list, i, FOURCC('f', 's', 's', ' '), &keyword, &type, &g_pending[g_pending_count],
                            (int32_t)sizeof(FSSpec), &actual) == noErr)
                g_pending_count++;
        }
    }
    (void)AEDisposeDesc(&list);
    return noErr;
}

static OSErr handle_print(const AEDesc *event, AEDesc *reply, int32_t refcon)
{
    (void)event;
    (void)reply;
    (void)refcon;
    return -1708; /* errAEEventNotHandled */
}

static const HandlerProc volatile documents_proc = handle_documents;
static const HandlerProc volatile print_proc = handle_print;

static void menus(void)
{
    VIEWER_PSTR(about_item, "About " VIEWER_NAME "\xC9");
    MenuRef m = NewMenu(kAppleMenu, (const uint8_t *)"\x01\x14");
    AppendMenu(m, (const uint8_t *)&about_item);
    InsertMenu(m, 0);
    m = NewMenu(kFileMenu, (const uint8_t *)"\x04" "File");
    AppendMenu(m, (const uint8_t *)"\x19" "Open\xC9/O;Close/W;(-;Quit/Q");
    InsertMenu(m, 0);
    DrawMenuBar();
}

void ViewerMain(void)
{
    int i;

    InitGraf((uint8_t *)g_qd + 202);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    FlushEvents(0xFFFF & ~0x0400 /* keep high-level events */, 0);
    install_handler(FOURCC('o', 'a', 'p', 'p'), open_proc);
    install_handler(FOURCC('q', 'u', 'i', 't'), quit_proc);
    install_handler(FOURCC('o', 'd', 'o', 'c'), documents_proc);
    install_handler(FOURCC('p', 'd', 'o', 'c'), print_proc);
    menus();
    g_scroll_upp = NewRoutineDescriptor((void *)(uintptr_t)scroll_action_proc, 0x02C0u /* uppControlActionProcInfo */,
                                        kPowerPCISA);
    { /* the widths of the text font, from a port that has it */
        Rect r;
        WindowRef probe;
        set_rect(&r, 40, 40, 80, 80);
        probe = NewCWindow(0, &r, (const uint8_t *)"\0", 0, 4, (WindowRef)(intptr_t)-1, 0, 0);
        if (!probe)
            return;
        SetPort(probe);
        use_text_font();
        for (i = 0; i < 256; i++) {
            int w = CharWidth((int16_t)i);
            g_widths[i] = (uint8_t)(w < 0 ? 0 : w > 255 ? 255 : w);
        }
        DisposeWindow(probe);
    }
    while (!g_quit) {
        EventRecord ev;
        int movies = 0, used = 0;
        for (i = 0; i < kMaxDocs; i++)
            movies |= g_docs[i].kind == kDocMovie;
        (void)WaitNextEvent(0xFFFF, &ev, movies ? 1u : 30u, 0);
        for (i = 0; i < kMaxDocs && ev.what != kHighLevelEvent; i++) {
            Doc *d = &g_docs[i];
            if (d->kind != kDocMovie)
                continue;
            if (d->controller) {
                if (ev.what == 1) { /* a click: only for the front window, in its contents */
                    WindowRef w = 0;
                    if (FindWindow(ev.where, &w) != 3 || w != d->window || FrontWindow() != w)
                        continue;
                } else if ((ev.what == 3 || ev.what == 5) &&
                           ((ev.modifiers & 0x0100u) || FrontWindow() != d->window)) {
                    continue;
                }
                SetPort(d->window);
                if (MCIsPlayerEvent(d->controller, &ev))
                    used = 1;
            } else {
                MoviesTask(d->movie, 0);
                if (d->playing && IsMovieDone(d->movie)) {
                    d->playing = 0;
                    invalidate(d);
                }
            }
        }
        if (!used && ev.what != 0)
            handle(&ev);
        if (g_pending_count) { /* after the handler has returned */
            int n = g_pending_count;
            for (i = 0; i < n && !g_quit; i++)
                open_file(&g_pending[i]);
            g_pending_count = 0;
        }
    }
    for (i = 0; i <= kMaxDocs; i++)
        if (g_docs[i].kind != kDocNone)
            close_doc(&g_docs[i]);
    if (g_quicktime)
        ExitMovies();
}
