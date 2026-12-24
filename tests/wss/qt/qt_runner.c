/*
 * qt_runner.c — QuickTime check, in-guest runner (tests/wss/qt/, 2026-12-23): does D11E4's QuickTime open,
 * draw and play movies?
 *
 * Takes the place of cst_suite.c in the CST runner framework (tests/b3_stress_suite/guest/), as the WS-R
 * runner does: the runtime (CST_Main) supplies logging through the Low-Level Nub, the "CST Results" file
 * and the fault catcher. The movies and the table of what each must show come from tools/host/qtmovies, in
 * the root folder ":QT Movies:" ("QT List" is the table).
 *
 *   QTM-01  Gestalt 'qtim' and 'icmp', EnterMovies, at least 100 components.
 *   QTM-02  each movie: tracks, codec, size, duration; then, stopped, set to the middle of several frames
 *           and the 16 fields read back from the screen and compared with the table.
 *   QTM-03  each movie played: IsMovieDone, 2 seconds within 10 percent by TickCount, no QuickTime error,
 *           more different pictures of the table seen than a movie has key frames, and nothing drawn
 *           outside the movie window (a ring of pixels in our own window behind it).
 *   QTM-04  the 68K path: trap $AAAA is not _Unimplemented, and 68K code that calls OpenMovieFile through
 *           it gets -43 for a missing movie, and for Animation.mov noErr and a reference number that the
 *           native CloseMovieFile closes.
 *
 * Result lines: "QTM-0n OK <movie> ..." or "QTM-0n FAIL <movie>: ..."; `qtmovies verdict` reads them.
 */
#include "../../b3_stress_suite/guest/cst.h"
#include "qt_open68.h"      /* open_68k() */

typedef void *Movie;
typedef void *Track;
typedef void *Media;
typedef uint8_t *WindowRef;
typedef struct {
    int16_t top, left, bottom, right;
} Rect;
typedef struct {
    uint16_t red, green, blue;
} RGBColor;
typedef struct {
    OSType type, subType, manufacturer;
    uint32_t flags, flagsMask;
} ComponentDescription;

/* InterfaceLib */
extern void InitGraf(void *thePortField);
extern void InitFonts(void);
extern void InitWindows(void);
extern void InitMenus(void);
extern void TEInit(void);
extern void InitDialogs(void *resumeProc);
extern void InitCursor(void);
extern void FlushEvents(uint16_t whichMask, uint16_t stopMask);
extern OSErr Gestalt(OSType selector, int32_t *response);
extern int32_t CountComponents(ComponentDescription *looking);
extern WindowRef NewCWindow(void *storage, const Rect *bounds, const uint8_t *title, uint8_t visible,
                            int16_t procID, WindowRef behind, uint8_t goAway, int32_t refCon);
extern void SetPort(WindowRef port);
extern void RGBForeColor(const RGBColor *color);
extern void PaintRect(const Rect *r);
extern void GetCPixel(int16_t h, int16_t v, RGBColor *color);
extern void BeginUpdate(WindowRef w);
extern void EndUpdate(WindowRef w);
extern void *NGetTrapAddress(uint16_t trapNum, int8_t trapType);

/* QuickTimeLib */
extern OSErr EnterMovies(void);
extern void ExitMovies(void);
extern OSErr GetMoviesError(void);
extern OSErr OpenMovieFile(const FSSpec *fileSpec, int16_t *resRefNum, int8_t permission);
extern OSErr NewMovieFromFile(Movie *theMovie, int16_t resRefNum, int16_t *resId, uint8_t *resName,
                              int16_t newMovieFlags, uint8_t *dataRefWasChanged);
extern OSErr CloseMovieFile(int16_t resRefNum);
extern void DisposeMovie(Movie m);
extern int32_t GetMovieDuration(Movie m);
extern int32_t GetMovieTimeScale(Movie m);
extern int32_t GetMovieTrackCount(Movie m);
extern Track GetMovieIndTrack(Movie m, int32_t index);
extern Media GetTrackMedia(Track t);
extern void GetMediaHandlerDescription(Media md, OSType *mediaType, uint8_t *creatorName, OSType *manufacturer);
extern void GetMediaSampleDescription(Media md, int32_t index, Handle descH);
extern void GetMovieBox(Movie m, Rect *boxRect);
extern void SetMovieBox(Movie m, const Rect *boxRect);
extern void SetMovieGWorld(Movie m, WindowRef port, void *gdh);
extern void SetMovieTimeValue(Movie m, int32_t newTime);
extern OSErr UpdateMovie(Movie m);
extern void MoviesTask(Movie m, int32_t maxMilliSecToUse);
extern void GoToBeginningOfMovie(Movie m);
extern void StartMovie(Movie m);
extern void StopMovie(Movie m);
extern uint8_t IsMovieDone(Movie m);

#define OST CST_OSTYPE

#define MAX_MOVIES 8
#define MAX_FRAMES 20
#define MOVIE_W 160
#define MOVIE_H 120
#define PLAY_TICKS 120 /* 2 seconds */

/* How far a read-back colour channel (8 bits) may be from the same colour painted with QuickDraw and read
 * the same way. The eight colours are RGB cube corners, 255 apart, and every codec here shows them exactly,
 * except Cinepak, within 2. On an 8-bit screen the system palette also holds the grey EE one step (17)
 * below FF, and QuickTime draws some white as that entry while QuickDraw's white stays FF (first guest run,
 * pm7100, 2026-12-23: white of 'raw ' read 238,238,238). So TOL is just over one palette step, and
 * Cinepak's adds its own conversion. Both stay far below half of 255: no colour can pass for another. */
#define TOL 20
#define TOL_CVID 24

/* Window layout (global): the back window, and the movie window 50 right and 30 down inside it. */
#define BACK_TOP 60
#define BACK_LEFT 40
#define BACK_W 260
#define BACK_H 200
#define MOVIE_DX 50
#define MOVIE_DY 30

typedef struct {
    char name[40];
    char codec[5];
    int width, height, tracks, frames, keys, need, sound;
    char frame[MAX_FRAMES][16];
} movie_row;

static movie_row g_movies[MAX_MOVIES];
static int g_count;
static int16_t g_vref;
static int g_qt; /* QTM-01 passed: the QuickTime calls are safe to make */
static WindowRef g_back, g_front;
static int g_paint_back;
static uint8_t g_swatch[8][3];
static uint32_t g_qd[52]; /* QDGlobals (206 bytes, thePort at offset 202) */

static const uint8_t k_rgb[8][3] = {{0, 0, 0},     {255, 255, 255}, {255, 0, 0},   {0, 255, 0},
                                    {0, 0, 255},   {255, 255, 0},   {0, 255, 255}, {255, 0, 255}};

/* ------------------------------------------------------------------ the table */

static char g_list[4096];

static const char *word(const char *s, char *out, int cap)
{
    int n = 0;
    while (*s == ' ')
        s++;
    while (*s && *s != ' ' && *s != '\r' && *s != '\n') {
        if (n < cap - 1)
            out[n++] = *s;
        s++;
    }
    out[n] = 0;
    return s;
}

static const char *number(const char *s, int *out)
{
    int v = 0;
    while (*s == ' ')
        s++;
    while (*s >= '0' && *s <= '9')
        v = v * 10 + (*s++ - '0');
    *out = v;
    return s;
}

/* ":QT Movies:" + name as a Pascal string. */
static void movie_path(uint8_t *p, const char *name)
{
    static const char dir[] = ":QT Movies:";
    int n = 0;
    for (int i = 0; dir[i]; i++)
        p[1 + n++] = (uint8_t)dir[i];
    for (int i = 0; name[i] && n < 62; i++)
        p[1 + n++] = (uint8_t)name[i];
    p[0] = (uint8_t)n;
}

static int load_table(void)
{
    static const uint8_t rname[] = "\x0B" "CST Results";
    FSSpec spec;
    OSErr e = FSMakeFSSpec(0, 0, rname, &spec);
    g_vref = e == noErr ? spec.vRefNum : 0;
    uint8_t path[64];
    int16_t ref;
    movie_path(path, "QT List");
    e = FSMakeFSSpec(g_vref, 2, path, &spec);
    if (e != noErr || FSpOpenDF(&spec, fsRdPerm, &ref) != noErr) {
        cst_log("QT cannot open ':QT Movies:QT List' (FSMakeFSSpec %d)", e);
        return 0;
    }
    int32_t n = sizeof g_list - 1;
    e = FSRead(ref, &n, g_list);
    (void)FSClose(ref);
    if (e != noErr && e != eofErr)
        n = 0;
    g_list[n < 0 ? 0 : n] = 0;
    movie_row *m = 0;
    int frames = 0;
    for (const char *s = g_list; *s;) {
        if (s[0] == 'M' && s[1] == ' ' && g_count < MAX_MOVIES) {
            char codec[8];
            m = &g_movies[g_count++];
            frames = 0;
            const char *p = word(s + 2, m->name, sizeof m->name);
            p = word(p, codec, sizeof codec);
            for (int i = 0; i < 4; i++)
                m->codec[i] = codec[0] == '-' ? 0 : codec[i] == '_' ? ' ' : codec[i];
            p = number(p, &m->width);
            p = number(p, &m->height);
            p = number(p, &m->tracks);
            p = number(p, &m->frames);
            p = number(p, &m->keys);
            p = number(p, &m->need);
            (void)number(p, &m->sound);
        } else if (s[0] == 'F' && s[1] == ' ' && m && frames < MAX_FRAMES) {
            for (int k = 0; k < 16; k++)
                m->frame[frames][k] = s[2 + k];
            frames++;
        }
        while (*s && *s != '\r' && *s != '\n')
            s++;
        while (*s == '\r' || *s == '\n')
            s++;
    }
    return g_count > 0;
}

/* ------------------------------------------------------------------ windows, events, pixels */

static void paint(WindowRef w, const Rect *r, uint8_t red, uint8_t green, uint8_t blue)
{
    static const RGBColor black = {0, 0, 0};
    RGBColor c;
    c.red = (uint16_t)(red * 257);
    c.green = (uint16_t)(green * 257);
    c.blue = (uint16_t)(blue * 257);
    SetPort(w);
    RGBForeColor(&c);
    PaintRect(r);
    RGBForeColor(&black);
}

static void paint_back(void)
{
    static const Rect all = {0, 0, BACK_H, BACK_W};
    paint(g_back, &all, 0x66, 0x66, 0x66);
}

/* One WaitNextEvent; update events of our windows are answered (the movie redraws its own). */
static void pump(Movie m)
{
    EventRecord ev;
    ev.what = 0;
    (void)WaitNextEvent(0xFFFF, &ev, 1, 0);
    if (ev.what != 6) /* updateEvt */
        return;
    WindowRef w = (WindowRef)ev.message;
    if (w != g_back && w != g_front)
        return;
    BeginUpdate(w);
    if (w == g_back && g_paint_back)
        paint_back();
    if (w == g_front && m) {
        (void)UpdateMovie(m);
        MoviesTask(m, 0);
    }
    EndUpdate(w);
}

static void wait_ticks(uint32_t ticks)
{
    uint32_t start = TickCount();
    while (TickCount() - start < ticks)
        pump(0);
}

static void read_pixel(int h, int v, uint8_t *rgb)
{
    RGBColor c = {0, 0, 0};
    GetCPixel((int16_t)h, (int16_t)v, &c);
    rgb[0] = (uint8_t)(c.red >> 8);
    rgb[1] = (uint8_t)(c.green >> 8);
    rgb[2] = (uint8_t)(c.blue >> 8);
}

/* The table colour a pixel shows, or -1. */
static int colour_of(const uint8_t *rgb, int tol)
{
    for (int c = 0; c < 8; c++) {
        int i = 0;
        for (; i < 3; i++) {
            int d = (int)rgb[i] - (int)g_swatch[c][i];
            if (d > tol || d < -tol)
                break;
        }
        if (i == 3)
            return c;
    }
    return -1;
}

/* The colour of field k of the movie window: `points` of its 3 points, majority. -1 = none. */
static int field_colour(int k, int points, int tol, uint8_t *rgb)
{
    static const int mid[4] = {16, 46, 76, 106};
    int h = (k & 3) * 40 + 20, v = mid[k >> 2], seen[3] = {-1, -1, -1};
    for (int i = 0; i < points; i++) {
        uint8_t p[3];
        read_pixel(h + (i == 1 ? -7 : i == 2 ? 7 : 0), v + (i == 1 ? -5 : i == 2 ? 5 : 0), p);
        if (i == 0)
            for (int j = 0; j < 3; j++)
                rgb[j] = p[j];
        seen[i] = colour_of(p, tol);
    }
    if (points == 1 || seen[0] == seen[1] || seen[0] == seen[2])
        return seen[0];
    return seen[1] == seen[2] ? seen[1] : -1;
}

/* Pixels of the back window around the movie window, 6 and 20 pixels out. */
#define RING_MAX 256
static int ring(uint32_t *out)
{
    int n = 0;
    SetPort(g_back);
    for (int d = 6; d <= 20; d += 14) {
        int left = MOVIE_DX - d, right = MOVIE_DX + MOVIE_W + d;
        int top = MOVIE_DY - d, bottom = MOVIE_DY + MOVIE_H + d;
        uint8_t p[3];
        for (int h = left; h <= right && n + 1 < RING_MAX; h += 8) {
            read_pixel(h, top, p);
            out[n++] = ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
            read_pixel(h, bottom, p);
            out[n++] = ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
        }
        for (int v = top; v <= bottom && n + 1 < RING_MAX; v += 8) {
            read_pixel(left, v, p);
            out[n++] = ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
            read_pixel(right, v, p);
            out[n++] = ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
        }
    }
    return n;
}

/* Our two windows, and the eight colours as this screen shows them. 0 = the screen cannot be used. */
static int screen_setup(void)
{
    static const uint8_t title[] = "\0";
    static const Rect back = {BACK_TOP, BACK_LEFT, BACK_TOP + BACK_H, BACK_LEFT + BACK_W};
    static const Rect front = {BACK_TOP + MOVIE_DY, BACK_LEFT + MOVIE_DX, BACK_TOP + MOVIE_DY + MOVIE_H,
                               BACK_LEFT + MOVIE_DX + MOVIE_W};
    wait_ticks(120); /* let the Finder finish drawing before our windows go in front */
    g_back = NewCWindow(0, &back, title, 1, 2 /* plainDBox */, (WindowRef)-1, 0, 0);
    g_front = NewCWindow(0, &front, title, 1, 2, (WindowRef)-1, 0, 0);
    if (!g_back || !g_front) {
        cst_log("QT NewCWindow failed");
        return 0;
    }
    g_paint_back = 1;
    wait_ticks(30);
    paint_back();
    for (int c = 0; c < 8; c++) {
        Rect r = {0, (int16_t)(c * 20), 20, (int16_t)(c * 20 + 20)};
        paint(g_front, &r, k_rgb[c][0], k_rgb[c][1], k_rgb[c][2]);
    }
    SetPort(g_front);
    int ok = 1;
    for (int c = 0; c < 8; c++) {
        read_pixel(c * 20 + 10, 10, g_swatch[c]);
        cst_log("QT swatch %d painted %d,%d,%d reads %d,%d,%d", c, k_rgb[c][0], k_rgb[c][1], k_rgb[c][2],
                g_swatch[c][0], g_swatch[c][1], g_swatch[c][2]);
    }
    for (int c = 0; c < 8; c++)
        if (colour_of(g_swatch[c], 2 * TOL_CVID) != c)
            ok = 0;
    if (!ok)
        cst_log("QT the screen does not show the 8 colours apart (too few colours, or our window is covered)");
    return ok;
}

/* ------------------------------------------------------------------ movies */

/* Opens a movie and puts it in the movie window. 0 = not opened (logged as a FAIL of `id`). */
static Movie open_movie(const char *id, const movie_row *row)
{
    uint8_t path[64];
    FSSpec spec;
    int16_t ref = 0, res = 0;
    uint8_t changed = 0;
    Movie m = 0;
    movie_path(path, row->name);
    cst_log("%s BEGIN-MOVIE %s", id, row->name);
    OSErr e = FSMakeFSSpec(g_vref, 2, path, &spec);
    if (e == noErr)
        e = OpenMovieFile(&spec, &ref, fsRdPerm);
    if (e != noErr) {
        cst_log("%s FAIL %s: OpenMovieFile %d", id, row->name, e);
        return 0;
    }
    e = NewMovieFromFile(&m, ref, &res, 0, 1 /* newMovieActive */, &changed);
    (void)CloseMovieFile(ref);
    if (e != noErr || !m) {
        cst_log("%s FAIL %s: NewMovieFromFile %d movie %p", id, row->name, e, (uint32_t)m);
        return 0;
    }
    Rect box = {0, 0, MOVIE_H, MOVIE_W};
    SetMovieGWorld(m, g_front, 0);
    if (row->frames)
        SetMovieBox(m, &box);
    OSErr me = GetMoviesError();
    if (me != noErr) {
        cst_log("%s FAIL %s: SetMovieGWorld/SetMovieBox moviesErr %d", id, row->name, me);
        DisposeMovie(m);
        return 0;
    }
    return m;
}

/* Tracks, formats, size and duration. 1 = as the table says. */
static int check_shape(Movie m, const movie_row *row)
{
    int ok = 1, video = 0, sound = 0;
    int32_t tracks = GetMovieTrackCount(m);
    int32_t duration = GetMovieDuration(m), scale = GetMovieTimeScale(m);
    if (tracks != row->tracks || scale <= 0 || duration != 2 * scale) {
        cst_log("QTM-02 FAIL %s: tracks %d (want %d), duration %d / %d (want 2 s)", row->name, tracks,
                row->tracks, duration, scale);
        ok = 0;
    }
    for (int32_t i = 1; i <= tracks && i <= 4; i++) {
        OSType type = 0, maker = 0;
        static uint8_t creator[256];
        Track t = GetMovieIndTrack(m, i);
        Media md = t ? GetTrackMedia(t) : 0;
        if (!md) {
            cst_log("QTM-02 FAIL %s: track %d has no media", row->name, i);
            return 0;
        }
        GetMediaHandlerDescription(md, &type, creator, &maker);
        Handle h = NewHandle(4);
        if (!h)
            return 0;
        GetMediaSampleDescription(md, 1, h);
        OSErr e = GetMoviesError();
        const uint8_t *d = (const uint8_t *)*h;
        uint32_t size = e == noErr ? *(const uint32_t *)d : 0;
        uint32_t format = size >= 16 ? *(const uint32_t *)(d + 4) : 0;
        if (type == OST('v', 'i', 'd', 'e')) {
            uint32_t want = OST(row->codec[0], row->codec[1], row->codec[2], row->codec[3]);
            int w = size >= 86 ? *(const uint16_t *)(d + 32) : 0, ht = size >= 86 ? *(const uint16_t *)(d + 34) : 0;
            video++;
            if (format != want || w != row->width || ht != row->height) {
                cst_log("QTM-02 FAIL %s: video format %x %dx%d (want %x %dx%d), err %d", row->name, format, w, ht,
                        want, row->width, row->height, e);
                ok = 0;
            }
        } else if (type == OST('s', 'o', 'u', 'n')) {
            sound++;
            if (format != OST('r', 'a', 'w', ' ')) {
                cst_log("QTM-02 FAIL %s: sound format %x, err %d", row->name, format, e);
                ok = 0;
            }
        }
        DisposeHandle(h);
    }
    if (video != (row->frames != 0) || sound != row->sound) {
        cst_log("QTM-02 FAIL %s: %d video and %d sound tracks", row->name, video, sound);
        ok = 0;
    }
    Rect box = {0, 0, 0, 0};
    GetMovieBox(m, &box);
    if (box.right - box.left != row->width || box.bottom - box.top != row->height) {
        cst_log("QTM-02 FAIL %s: movie box %dx%d (want %dx%d)", row->name, box.right - box.left,
                box.bottom - box.top, row->width, row->height);
        ok = 0;
    }
    return ok;
}

/* The stopped movie at frame f: erased, set, drawn, read back. 1 = all 16 fields as the table says. */
static int check_frame(Movie m, const movie_row *row, int f)
{
    static const Rect all = {0, 0, MOVIE_H, MOVIE_W};
    int tol = row->codec[0] == 'c' ? TOL_CVID : TOL;
    paint(g_front, &all, 0x80, 0x80, 0x80); /* not one of the eight: a picture left over cannot pass */
    SetMovieTimeValue(m, f * 60 + 30);       /* 600 units a second, 60 a frame */
    OSErr e1 = GetMoviesError();
    OSErr e2 = UpdateMovie(m);
    MoviesTask(m, 0);
    OSErr e3 = GetMoviesError();
    MoviesTask(m, 0);
    if (e1 || e2 || e3) {
        cst_log("QTM-02 FAIL %s: frame %d errors set %d update %d task %d", row->name, f, e1, e2, e3);
        return 0;
    }
    SetPort(g_front);
    int wrong = 0, first = -1, got = 0;
    uint8_t first_rgb[3] = {0, 0, 0};
    for (int k = 0; k < 16; k++) {
        uint8_t rgb[3] = {0, 0, 0};
        int c = field_colour(k, 3, tol, rgb);
        if (c != row->frame[f][k] - '0') {
            if (first < 0) {
                first = k;
                got = c;
                for (int j = 0; j < 3; j++)
                    first_rgb[j] = rgb[j];
            }
            wrong++;
        }
    }
    if (wrong)
        cst_log("QTM-02 FAIL %s: frame %d: %d of 16 fields wrong; field %d want %c got %d rgb %d,%d,%d", row->name,
                f, wrong, first, row->frame[f][first], got, first_rgb[0], first_rgb[1], first_rgb[2]);
    return wrong == 0;
}

static void play(Movie m, const movie_row *row)
{
    static uint32_t before[RING_MAX], after[RING_MAX];
    int tol = row->codec[0] == 'c' ? TOL_CVID : TOL;
    uint32_t seen = 0;
    int pictures = 0, samples = 0;
    /* of the samples that are no picture of the table, the one that fits a frame best */
    int best = -1, best_frame = 0, best_field = 0, best_got = 0;
    uint8_t best_rgb[3] = {0, 0, 0};
    paint_back();
    static const Rect all = {0, 0, MOVIE_H, MOVIE_W};
    paint(g_front, &all, 0x80, 0x80, 0x80);
    wait_ticks(10);
    g_paint_back = 0; /* from here on nothing of ours repaints what a movie may have damaged */
    int n = ring(before);
    GoToBeginningOfMovie(m);
    MoviesTask(m, 0);
    OSErr err = GetMoviesError();
    StartMovie(m);
    if (!err)
        err = GetMoviesError();
    uint32_t start = TickCount(), sampled = start, passes = 0, now;
    int done;
    for (;;) {
        MoviesTask(m, 0);
        if (!err)
            err = GetMoviesError();
        passes++;
        pump(m);
        done = IsMovieDone(m) != 0;
        now = TickCount();
        if (row->frames && (done || now - sampled >= 3)) {
            int got[16], k, f, fit = -1, fit_frame = 0;
            uint8_t rgb[16][3];
            sampled = now;
            samples++;
            SetPort(g_front);
            for (k = 0; k < 16; k++)
                got[k] = field_colour(k, 1, tol, rgb[k]);
            /* count a picture only if it is exactly one of the table's frames (a half-drawn one is none) */
            for (f = 0; f < row->frames && fit < 16; f++) {
                int fields = 0;
                for (k = 0; k < 16; k++)
                    fields += got[k] == row->frame[f][k] - '0';
                if (fields > fit) {
                    fit = fields;
                    fit_frame = f;
                }
            }
            if (fit == 16) {
                if (!(seen & (1u << fit_frame))) {
                    seen |= 1u << fit_frame;
                    pictures++;
                }
            } else if (fit > best) {
                best = fit;
                best_frame = fit_frame;
                for (k = 0; k < 15 && got[k] == row->frame[fit_frame][k] - '0'; k++) {
                }
                best_field = k;
                best_got = got[k];
                for (int j = 0; j < 3; j++)
                    best_rgb[j] = rgb[k][j];
            }
        }
        if (done || now - start >= 5 * PLAY_TICKS)
            break;
    }
    int ticks = (int)(now - start);
    StopMovie(m);
    int changed = 0;
    int n2 = ring(after);
    for (int i = 0; i < n && i < n2; i++)
        changed += before[i] != after[i];
    g_paint_back = 1;
    int ok = done && !err && ticks >= PLAY_TICKS - PLAY_TICKS / 10 && ticks <= PLAY_TICKS + PLAY_TICKS / 10 &&
             pictures >= row->need && !changed;
    if (ok)
        cst_log("QTM-03 OK %s: ticks %d pictures %d passes %u", row->name, ticks, pictures, passes);
    else
        cst_log("QTM-03 FAIL %s: done %d ticks %d (want %d +-10%%) moviesErr %d pictures %d (need %d) ring "
                "pixels changed %d of %d", row->name, done, ticks, PLAY_TICKS, err, pictures, row->need, changed, n);
    if (pictures >= row->need)
        return;
    if (best < 0) {
        cst_log("QTM-03 FAIL %s: all %d samples were pictures of the table (too few different ones)", row->name,
                samples);
        return;
    }
    const uint8_t *want = k_rgb[(row->frame[best_frame][best_field] - '0') & 7];
    cst_log("QTM-03 FAIL %s: best of %d samples fits %d of 16 fields of frame %d; field %d want %d,%d,%d got "
            "%d,%d,%d (colour %d)", row->name, samples, best, best_frame, best_field, want[0], want[1], want[2],
            best_rgb[0], best_rgb[1], best_rgb[2], best_got);
}

/* ------------------------------------------------------------------ tests */

static cst_result qtm_present(void)
{
    InitGraf((uint8_t *)g_qd + 202);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    FlushEvents(0xFFFF, 0);
    if (!load_table())
        return CST_FAIL;
    int32_t qtim = 0, icmp = 0;
    OSErr e1 = Gestalt(OST('q', 't', 'i', 'm'), &qtim);
    OSErr e2 = Gestalt(OST('i', 'c', 'm', 'p'), &icmp);
    cst_log("QTM-01 Gestalt qtim err %d value %x, icmp err %d value %x", e1, qtim, e2, icmp);
    if (e1 || e2)
        return CST_FAIL; /* no QuickTime: make no QuickTime call */
    OSErr e = EnterMovies();
    ComponentDescription any = {0, 0, 0, 0, 0};
    int32_t components = CountComponents(&any);
    cst_log("QTM-01 EnterMovies %d, %d components (need 100)", e, components);
    g_qt = e == noErr;
    return g_qt && components >= 100 ? CST_PASS : CST_FAIL;
}

static int ready(const char *id)
{
    static int screen = -1;
    if (!g_qt) {
        cst_log("%s not run: QTM-01 found no usable QuickTime", id);
        return 0;
    }
    if (screen < 0)
        screen = screen_setup();
    return screen;
}

static cst_result qtm_frames(void)
{
    static const int k_frames[] = {0, 5, 13, 9, 19, 2}; /* key and difference frames, forwards and back */
    if (!ready("QTM-02"))
        return CST_FAIL;
    int good = 0;
    for (int i = 0; i < g_count; i++) {
        const movie_row *row = &g_movies[i];
        paint_back();
        Movie m = open_movie("QTM-02", row);
        if (!m)
            continue;
        int ok = check_shape(m, row), frames = 0;
        for (int k = 0; row->frames && k < (int)(sizeof k_frames / sizeof k_frames[0]); k++) {
            pump(m);
            if (!check_frame(m, row, k_frames[k])) {
                ok = 0;
                break; /* one line per movie is enough */
            }
            frames++;
        }
        DisposeMovie(m);
        if (ok) {
            good++;
            cst_log("QTM-02 OK %s: %d frames as the table says", row->name, frames);
        }
    }
    return good == g_count ? CST_PASS : CST_FAIL;
}

static cst_result qtm_play(void)
{
    if (!ready("QTM-03"))
        return CST_FAIL;
    for (int i = 0; i < g_count; i++) {
        paint_back();
        Movie m = open_movie("QTM-03", &g_movies[i]);
        if (!m)
            continue;
        play(m, &g_movies[i]); /* logs OK or FAIL */
        DisposeMovie(m);
    }
    return CST_PASS; /* the movies' own lines decide: `qtmovies verdict` needs an OK for each */
}

/* The 68K code of guest68k/qt_open68.s, run through Mixed Mode. 1 = it ran (result in *err); 0 = it faulted
 * (logged). */
static int open_68k(const char *what, const FSSpec *spec, int16_t *refNum, OSErr *err)
{
    static cst_jmpbuf jb;
    uint32_t a = (uint32_t)spec, r = (uint32_t)refNum;
    uint16_t stub[sizeof k68_qt_open / sizeof k68_qt_open[0]];
    BlockMove(k68_qt_open, stub, (Size)sizeof stub);
    stub[2] = (uint16_t)(a >> 16); /* the two placeholders of the .s */
    stub[3] = (uint16_t)a;
    stub[5] = (uint16_t)(r >> 16);
    stub[6] = (uint16_t)r;
    Ptr code = NewPtr((Size)sizeof stub); /* kept: one block per call, so no stale translated code */
    if (!code) {
        cst_log("QTM-04 %s: NewPtr failed", what);
        return 0;
    }
    BlockMove(stub, code, (Size)sizeof stub); /* flushes the 68K code cache */
    if (CST_TRY(jb) == 0) {
        int32_t got = CallUniversalProc((UniversalProcPtr)code, CST_PROCINFO_C(0));
        cst_disarm();
        *err = (OSErr)got;
        return 1;
    }
    cst_disarm();
    cst_log("QTM-04 %s: the 68K call faulted: %s pc=%p addr=%p", what, cst_exception_name(g_cst_fault.kind),
            g_cst_fault.pc, g_cst_fault.address);
    return 0;
}

static cst_result qtm_68k(void)
{
    void *qt = NGetTrapAddress(0xAAAA, 1 /* toolbox */);
    void *unimplemented = NGetTrapAddress(0xA89F, 1);
    cst_log("QTM-04 trap $AAAA %p, _Unimplemented %p", (uint32_t)qt, (uint32_t)unimplemented);
    if (qt == unimplemented || !g_qt)
        return CST_FAIL;
    static FSSpec missing, movie;
    static int16_t ref_missing, ref_movie;
    uint8_t path[64];
    movie_path(path, "No Such Movie");
    OSErr spec1 = FSMakeFSSpec(g_vref, 2, path, &missing);
    movie_path(path, "Animation.mov");
    OSErr spec2 = FSMakeFSSpec(g_vref, 2, path, &movie);
    cst_log("QTM-04 FSMakeFSSpec missing %d, Animation.mov %d", spec1, spec2);

    OSErr err = 0;
    ref_missing = 0;
    if (!open_68k("missing movie", &missing, &ref_missing, &err))
        return CST_FAIL;
    cst_log("QTM-04 68K OpenMovieFile of a missing movie: err %d (want %d), refNum %d", err, fnfErr, ref_missing);
    int ok = err == fnfErr;

    ref_movie = 0;
    if (!open_68k("Animation.mov", &movie, &ref_movie, &err))
        return CST_FAIL;
    cst_log("QTM-04 68K OpenMovieFile of Animation.mov: err %d (want 0), refNum %d (want > 0)", err, ref_movie);
    ok = ok && err == noErr && ref_movie > 0;
    if (ref_movie > 0) {
        OSErr closed = CloseMovieFile(ref_movie);
        cst_log("QTM-04 native CloseMovieFile(%d): %d (want 0)", ref_movie, closed);
        ok = ok && closed == noErr;
    }
    return ok ? CST_PASS : CST_FAIL;
}

const cst_test g_cst_tests[] = {
    {"QTM-01", "QuickTime is present"},
    {"QTM-02", "Every movie opens and shows the right frames"},
    {"QTM-03", "Every movie plays to its end, inside its window"},
    {"QTM-04", "A 68K QuickTime call reaches QuickTime"},
};
const int g_cst_test_count = (int)(sizeof g_cst_tests / sizeof g_cst_tests[0]);

cst_result cst_run_test(int index)
{
    switch (index) {
    case 0: return qtm_present();
    case 1: return qtm_frames();
    case 2: return qtm_play();
    case 3: {
        cst_result r = qtm_68k();
        if (g_qt)
            ExitMovies();
        return r;
    }
    }
    return CST_SKIP;
}
