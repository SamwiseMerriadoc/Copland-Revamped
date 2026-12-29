/* ---------------------------------------------------------------------------------------------------
 * File Synchronization -- a control panel that keeps pairs of folders alike: what one side of a pair lacks,
 * or holds in an older version, is copied from the other, and nothing is deleted (file_sync_engine.h).
 * The folders are chosen in a second window of our own, "Choose Folder"; Standard File is not used. The
 * family of "Energy" (panel_kit.h).
 *
 * An ordinary program kept in "Control Panels": one movable window with a close box and its own event
 * loop (small_panel_program.h); "Choose Folder" has a loop of its own while it is open. The list, the
 * buttons and the scroll bars are drawn here. A pair is stored at once as one line of "File
 * Synchronization Prefs" (file_sync_logic.h; an HFS name has at most 31 characters). Synchronizing runs
 * only on "Synchronize Now", and no events are handled while it runs.
 *
 * Keys: Command-W and Command-Q close; in "Choose Folder" Command-W cancels.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#define FSIO_DIRECT
#include "file_sync_logic.h"
#include "small_panel_files.h"

extern void SysBeep(int16_t duration);
extern void *NewPtr(int32_t byteCount);
extern void *NewPtrClear(int32_t byteCount);
extern void GetDateTime(uint32_t *seconds);
extern uint32_t GetDblTime(void);
extern Handle GetCursor(int16_t cursorID);
extern void SetCursor(const void *cursor);
extern OSErr DirCreate(int16_t vRefNum, int32_t parentDirID, const uint8_t *directoryName, int32_t *createdDirID);
extern OSErr FSpOpenRF(const FSSpec *spec, int8_t permission, int16_t *refNum);
extern OSErr FSpDelete(const FSSpec *spec);
extern OSErr FSpRename(const FSSpec *spec, const uint8_t *newName);
extern OSErr FSpExchangeFiles(const FSSpec *source, const FSSpec *dest);
extern OSErr FSpSetFLock(const FSSpec *spec);
extern OSErr PBSetCatInfoSync(CInfoPB *pb);

/* HParamBlockRec (Files.h), its volume view (HVolumeParam), 122 bytes. */
typedef struct PACK68K {
    void *qLink;
    int16_t qType, ioTrap;
    void *ioCmdAddr, *ioCompletion;
    int16_t ioResult;
    uint8_t *ioNamePtr;
    int16_t ioVRefNum;
    int32_t filler2;
    int16_t ioVolIndex;
    uint32_t ioVCrDate, ioVLsMod;
    uint16_t ioVAtrb, ioVNmFls, ioVBitMap, ioAllocPtr, ioVNmAlBlks;
    uint32_t ioVAlBlkSiz, ioVClpSiz;
    uint16_t ioAlBlSt;
    uint32_t ioVNxtCNID;
    uint16_t ioVFrBlk, ioVSigWord;
    int16_t ioVDrvInfo, ioVDRefNum, ioVFSID;
    uint32_t ioVBkUp;
    uint16_t ioVSeqNum;
    uint32_t ioVWrCnt, ioVFilCnt, ioVDirCnt;
    uint8_t ioVFndrInfo[32];
} VolumePB;
extern OSErr PBHGetVInfoSync(VolumePB *pb);

_Static_assert(sizeof(VolumePB) == 122, "HVolumeParam");
_Static_assert(offsetof(VolumePB, ioVolIndex) == 28, "ioVolIndex");
_Static_assert(offsetof(CInfoPB, ioFlMdDat) == 76, "ioFlMdDat");
_Static_assert(offsetof(CInfoPB, ioFlParID) == 100, "ioFlParID");

enum { eofErr = -39, kRootParent = 1, kRootDir = 2, kBlockBytes = 8192, kWatchCursor = 4 };
enum { kRepeatDelay = 15, kRepeatTicks = 3, kChooseDown = 24 };

#define SP_PANEL_REFRESH
#define SP_OWN_ICON
#include "small_panel_program.h"
#include "file_sync_logic.h"

static const uint8_t kTitle[] = "\x14" "File Synchronization";
static const uint8_t kPrefsName[] = "\x1A" "File Synchronization Prefs";

static FsPairs g_pairs;
static int g_selected = -1, g_top, g_status = kFsIdle, g_loaded;
static FsCounts g_counts;
static char g_prefs[kFsPrefsMost];
static uint8_t *g_block;  /* for copying; allocated at the first run */
static FsItem *g_arena;

/* ---- the catalog ---- */
static void name_copy(uint8_t *out, const uint8_t *name)
{
    sp_name_copy(out, name + 1, name[0]);
}

/* index > 0: that item of the folder dir; 0: `name` in it; -1: the folder itself. name: 64 bytes. */
static OSErr cat_info(CInfoPB *pb, int16_t vref, int32_t dir, int index, uint8_t *name)
{
    clear_pb(pb);
    pb->ioNamePtr = name;
    pb->ioVRefNum = vref;
    pb->ioDirID = dir;
    pb->ioFDirIndex = (int16_t)index;
    return PBGetCatInfoSync(pb);
}

static void make_spec(FSSpec *spec, FsFolder folder, const uint8_t *name)
{
    spec->vRefNum = folder.vref;
    spec->parID = folder.dir;
    name_copy(spec->name, name);
}

/* ---- the engine's operations ---- */
static void fill_item(FsItem *item, const CInfoPB *pb, const uint8_t *name)
{
    int dir = (pb->ioFlAttrib & kDirAttribute) != 0;
    name_copy(item->name, name);
    item->kind = dir ? kFsFolder : kFsFile;
    item->invisible = (finder_flags(pb) & kFinderInvisible) != 0;
    item->mdate = pb->ioFlMdDat;
    item->locked = !dir && (pb->ioFlAttrib & 0x01) != 0;
    item->open = !dir && (pb->ioFlAttrib & 0x80) != 0; /* kioFlAttribFileOpenMask */
    item->marked = !dir && pb->fdType == kFsTempType && pb->fdCreator == kFsTempCreator;
    item->dir = dir ? pb->ioDirID : 0;
}

static int fsio_entry(void *ctx, FsFolder folder, int index, FsItem *item)
{
    CInfoPB pb;
    uint8_t name[64];
    (void)ctx;
    name[0] = 0;
    OSErr err = cat_info(&pb, folder.vref, folder.dir, index, name);
    if (err != noErr)
        return err == fnfErr ? kFsAbsent : kFsFailed;
    fill_item(item, &pb, name);
    return kFsOk;
}

static int fsio_info(void *ctx, FsFolder folder, const uint8_t *name, FsItem *item)
{
    CInfoPB pb;
    uint8_t copy[64];
    (void)ctx;
    name_copy(copy, name);
    OSErr err = cat_info(&pb, folder.vref, folder.dir, 0, copy);
    if (err != noErr)
        return err == fnfErr ? kFsAbsent : kFsFailed;
    fill_item(item, &pb, copy);
    return kFsOk;
}

static int fsio_make_folder(void *ctx, FsFolder parent, const uint8_t *name, FsFolder *made)
{
    (void)ctx;
    made->vref = parent.vref;
    return DirCreate(parent.vref, parent.dir, name, &made->dir);
}

static int fsio_create(void *ctx, FsFolder folder, const uint8_t *name)
{
    FSSpec spec;
    (void)ctx;
    make_spec(&spec, folder, name);
    return FSpCreate(&spec, kFsTempCreator, kFsTempType, 0);
}

static OSErr copy_blocks(int16_t in, int16_t out)
{
    OSErr err = SetEOF(out, 0);
    while (err == noErr) {
        int32_t got = kBlockBytes;
        OSErr read = FSRead(in, &got, g_block);
        if (read != noErr && read != eofErr)
            return read;
        if (got > 0) {
            int32_t put = got;
            err = FSWrite(out, &put, g_block);
        }
        if (read == eofErr)
            break;
        if (got <= 0)
            return eofErr; /* nothing read and no end: give up */
    }
    return err;
}

static OSErr copy_fork(const FSSpec *from, const FSSpec *to, int resource)
{
    int16_t in = 0, out = 0;
    OSErr err = resource ? FSpOpenRF(from, fsRdPerm, &in) : FSpOpenDF(from, fsRdPerm, &in);
    if (err != noErr)
        return err;
    err = resource ? FSpOpenRF(to, fsRdWrPerm, &out) : FSpOpenDF(to, fsRdWrPerm, &out);
    if (err == noErr) {
        err = copy_blocks(in, out);
        OSErr closed = FSClose(out);
        if (err == noErr)
            err = closed;
    }
    (void)FSClose(in);
    return err;
}

static int fsio_copy_forks(void *ctx, FsFolder from, const uint8_t *name, FsFolder to, const uint8_t *as)
{
    FSSpec a, b;
    (void)ctx;
    make_spec(&a, from, name);
    make_spec(&b, to, as);
    OSErr err = copy_fork(&a, &b, 0);
    return err != noErr ? err : copy_fork(&a, &b, 1);
}

static int fsio_exchange(void *ctx, FsFolder folder, const uint8_t *a, const uint8_t *b)
{
    FSSpec x, y;
    (void)ctx;
    make_spec(&x, folder, a);
    make_spec(&y, folder, b);
    return FSpExchangeFiles(&x, &y);
}

static int fsio_rename(void *ctx, FsFolder folder, const uint8_t *name, const uint8_t *as)
{
    FSSpec spec;
    (void)ctx;
    make_spec(&spec, folder, name);
    return FSpRename(&spec, as);
}

static int fsio_remove(void *ctx, FsFolder folder, const uint8_t *name)
{
    FSSpec spec;
    (void)ctx;
    make_spec(&spec, folder, name);
    return FSpDelete(&spec);
}

static int fsio_set_info(void *ctx, FsFolder from, FsFolder to, const uint8_t *name)
{
    CInfoPB source, pb;
    uint8_t a[64], b[64];
    (void)ctx;
    name_copy(a, name);
    name_copy(b, name);
    OSErr err = cat_info(&source, from.vref, from.dir, 0, a);
    if (err == noErr)
        err = cat_info(&pb, to.vref, to.dir, 0, b);
    if (err != noErr)
        return err;
    pb.fdType = source.fdType;
    pb.fdCreator = source.fdCreator;
    for (int i = 0; i < 8; i++)
        pb.fdRest[i] = source.fdRest[i];
    for (int i = 0; i < 16; i++)
        pb.ioFlXFndrInfo[i] = source.ioFlXFndrInfo[i];
    /* a folder's records and dates lie where a file's do */
    fs_finder_info(pb.fdRest, pb.ioFlXFndrInfo, (source.ioFlAttrib & kDirAttribute) != 0, from.vref != to.vref);
    pb.ioFlCrDat = source.ioFlCrDat;
    pb.ioFlMdDat = source.ioFlMdDat;
    pb.ioNamePtr = b;
    pb.ioDirID = to.dir; /* the call before left the file's number here */
    return PBSetCatInfoSync(&pb);
}

static int fsio_lock(void *ctx, FsFolder folder, const uint8_t *name)
{
    FSSpec spec;
    (void)ctx;
    make_spec(&spec, folder, name);
    return FSpSetFLock(&spec);
}

/* ---- folders and their paths ---- */
/* The folder a stored path names, as it is now. */
static int resolve(const char *path, FsFolder *folder)
{
    uint8_t text[256];
    FSSpec spec;
    CInfoPB pb;
    int n = 0;
    while (path[n] && n < kFsPathBytes) {
        text[1 + n] = (uint8_t)path[n];
        n++;
    }
    text[0] = (uint8_t)n;
    if (FSMakeFSSpec(0, 0, text, &spec) != noErr)
        return 0;
    folder->vref = spec.vRefNum;
    folder->dir = kRootDir;
    if (spec.parID == kRootParent)
        return 1;
    if (cat_info(&pb, spec.vRefNum, spec.parID, 0, spec.name) != noErr || !(pb.ioFlAttrib & kDirAttribute))
        return 0;
    folder->dir = pb.ioDirID;
    return 1;
}

/* The full path of a folder; 0 if it cannot be stored or does not lead back to it (two volumes of one
 * name). */
static int path_of(FsFolder folder, char *out)
{
    static FsPath path;
    CInfoPB pb;
    uint8_t name[64];
    int32_t dir = folder.dir;
    FsFolder again;
    fs_path_start(&path);
    for (int depth = 0;; depth++) {
        name[0] = 0;
        if (depth > 127 || cat_info(&pb, folder.vref, dir, -1, name) != noErr || fs_path_prepend(&path, name) != 0)
            return 0;
        if (dir == kRootDir)
            break;
        dir = pb.ioFlParID;
    }
    return fs_path_finish(&path, out) == 0 && resolve(out, &again) && again.vref == folder.vref &&
           again.dir == folder.dir;
}

/* ---- the pairs ---- */
static void save_prefs(void)
{
    int n = fs_prefs_write(g_prefs, &g_pairs);
    if (n >= 0)
        sp_write_prefs(kPrefsName, g_prefs, n);
}

static void load_prefs(void)
{
    FSSpec spec;
    int16_t ref;
    int32_t n = 0;
    PK_PREFS_READ(sp_prefs_spec(kPrefsName, &spec, 0), spec, ref, g_prefs, n);
    fs_prefs_parse(g_prefs, n, &g_pairs);
}

static int check_pair(FsPair *p)
{
    FsFolder folder;
    uint8_t missing = !resolve(p->left, &folder) || !resolve(p->right, &folder);
    int changed = missing != p->missing;
    p->missing = missing;
    return changed;
}

static int sp_panel_refresh(void)
{
    int changed = 0;
    if (!g_loaded) {
        load_prefs();
        g_loaded = 1;
        changed = 1;
    }
    for (int i = 0; i < g_pairs.count; i++)
        changed |= check_pair(&g_pairs.pair[i]);
    return changed;
}

/* ---- the window ---- */
static uint32_t sp_panel_state(void)
{
    return 0;
}

static void sp_panel_draw(void)
{
    fs_draw_window(&g_pairs, g_selected, g_top, g_status, &g_counts);
}

static void draw_parts(void)
{
    SetPort(g_window);
    small_font(0);
    face_back();
    fs_draw_list(&g_pairs, g_selected, g_top);
    fs_draw_buttons(&g_pairs, g_selected);
    fs_draw_lines(&g_pairs, g_selected, g_status, &g_counts);
}

/* Follows the mouse on a push button until it goes up; 1 if it went up on it. */
static int track_button(const FsButton *b, const char *title)
{
    Point p;
    int inside = 1;
    fs_button(b, title, 1, 1);
    while (StillDown()) {
        GetMouse(&p);
        int now = fs_button_at(b, 1, p.h, p.v) == 0;
        if (now != inside) {
            inside = now;
            fs_button(b, title, 1, inside);
        }
    }
    fs_button(b, title, 1, 0);
    return inside;
}

/* ---- "Choose Folder" ---- */
static FsRows *g_rows; /* allocated at the first use */
static WindowRef g_chooser;
static int16_t g_at_vref; /* 0: the list of volumes */
static int32_t g_at_dir;
static int g_row = -1, g_row_top, g_done, g_chosen;
static uint32_t g_row_ticks;
static uint8_t g_where[64];
static const char *g_other; /* the path chosen on the other side, or NULL */
static char g_path[kFsPathBytes + 1];

static void read_rows(void)
{
    static const uint8_t none[1] = {0};
    g_rows->count = 0;
    g_row = -1;
    g_row_top = 0;
    if (!g_at_vref) {
        for (int index = 1; index <= kFsMaxRows; index++) {
            VolumePB pb;
            uint8_t name[64];
            uint8_t *bytes = (uint8_t *)&pb;
            for (unsigned i = 0; i < sizeof pb; i++)
                bytes[i] = 0;
            name[0] = 0;
            pb.ioNamePtr = name;
            pb.ioVolIndex = (int16_t)index;
            if (PBHGetVInfoSync(&pb) != noErr)
                break;
            (void)fs_rows_add(g_rows, name, pb.ioVRefNum, kRootDir);
        }
        return;
    }
    CInfoPB pb;
    uint8_t name[64];
    for (int index = 1; index <= 0x7FFF && folder_item(g_at_vref, g_at_dir, index, &pb, name); index++)
        if ((pb.ioFlAttrib & kDirAttribute) && !(finder_flags(&pb) & kFinderInvisible) &&
            !fs_rows_add(g_rows, name, g_at_vref, pb.ioDirID))
            break;
    fs_rows_sort(g_rows);
    name_copy(g_where, none);
    (void)cat_info(&pb, g_at_vref, g_at_dir, -1, g_where);
}

static void draw_chooser(void)
{
    SetPort(g_chooser);
    small_font(0);
    face_back();
    fs_draw_choose(g_rows, g_row, g_row_top, g_at_vref ? g_where : 0);
}

static void redraw_chooser(void)
{
    Rect all = {0, 0, kFsChooseHeight, kSpWidth};
    SetPort(g_chooser);
    InvalRect(&all);
}

static void go_up(void)
{
    CInfoPB pb;
    uint8_t name[64];
    name[0] = 0;
    if (!g_at_vref)
        return;
    if (g_at_dir == kRootDir || cat_info(&pb, g_at_vref, g_at_dir, -1, name) != noErr)
        g_at_vref = 0;
    else
        g_at_dir = pb.ioFlParID;
    read_rows();
    redraw_chooser();
}

/* The open folder is the choice: its path, and not one with the other side inside it or itself. */
static void take(void)
{
    FsFolder folder = {g_at_vref, g_at_dir};
    if (!g_at_vref || !path_of(folder, g_path) || (g_other && fs_nested(g_path, g_other))) {
        SysBeep(1);
        return;
    }
    g_done = g_chosen = 1;
}

/* The list that a scroll bar belongs to: the pairs, or the rows of the chooser. */
static void show_top(const FsList *l, int top)
{
    if (l == &kFsPairList) {
        if (top != g_top) {
            g_top = top;
            fs_draw_list(&g_pairs, g_selected, g_top);
        }
    } else if (top != g_row_top) {
        g_row_top = top;
        fs_draw_rows(g_rows, g_row, g_row_top);
    }
}

/* A press in a scroll bar: the thumb is dragged; an arrow or a page area steps, again while held. */
static void track_bar(const FsList *l, int part, int v, int n)
{
    Point p;
    int top = l == &kFsPairList ? g_top : g_row_top;
    if (part == kFsPartThumb) {
        int grab = v - fs_thumb_top(l, top, n);
        while (StillDown()) {
            GetMouse(&p);
            show_top(l, fs_top_at(l, p.v - grab - l->top - kFsArrow, n));
        }
        return;
    }
    top = fs_scrolled(l, part, top, n);
    show_top(l, top);
    uint32_t next = TickCount() + kRepeatDelay;
    while (StillDown()) {
        GetMouse(&p);
        if ((int32_t)(TickCount() - next) >= 0 && fs_bar_part(l, p.h, p.v, top, n) == part) {
            top = fs_scrolled(l, part, top, n);
            show_top(l, top);
            next = TickCount() + kRepeatTicks;
        }
    }
}

static void chooser_click(int h, int v)
{
    static const char *const titles[kFsChooseButtons] = {"Up", "Cancel", "Choose"};
    int b = fs_button_at(kFsPick, kFsChooseButtons, h, v);
    if (b >= 0) {
        if ((b == kFsCancel || g_at_vref) && track_button(&kFsPick[b], titles[b])) {
            if (b == kFsUp)
                go_up();
            else if (b == kFsCancel)
                g_done = 1;
            else
                take();
        }
        return;
    }
    int part = fs_bar_part(&kFsRowList, h, v, g_row_top, g_rows->count);
    if (part != kFsPartNone) {
        track_bar(&kFsRowList, part, v, g_rows->count);
        return;
    }
    int i = fs_row_at(&kFsRowList, h, v, g_row_top, g_rows->count);
    if (i < 0)
        return;
    uint32_t now = TickCount();
    if (i == g_row && now - g_row_ticks <= GetDblTime()) { /* a double click opens it */
        const FsRow *r = fs_row(g_rows, i);
        g_at_vref = r->vref;
        g_at_dir = r->dir;
        read_rows();
        redraw_chooser();
        return;
    }
    g_row = i;
    g_row_ticks = now;
    fs_draw_rows(g_rows, g_row, g_row_top);
}

/* Command-key and menu choices: Close Window cancels the chooser, Quit ends the program. */
static void chooser_menu(int32_t choice)
{
    if ((choice >> 16) == kFileMenu) {
        if ((choice & 0xFFFF) == 2)
            g_quit = 1;
        g_done = 1;
    }
    HiliteMenu(0);
}

static void chooser_event(EventRecord *ev)
{
    if (ev->what == 1) { /* mouseDown */
        WindowRef w = 0;
        int16_t part = FindWindow(ev->where, &w);
        if (part == 1) {
            chooser_menu(MenuSelect(ev->where));
        } else if (w != g_chooser) {
            SysBeep(1);
            SelectWindow(g_chooser);
        } else if (part == 4) {
            static const Rect limit = {-32000, -32000, 32000, 32000};
            DragWindow(w, ev->where, &limit);
        } else if (part == 6) {
            if (TrackGoAway(w, ev->where))
                g_done = 1;
        } else if (part == 3) {
            if (FrontWindow() != w) {
                SelectWindow(w);
            } else {
                uint32_t where = ev->where;
                SetPort(g_chooser);
                small_font(0);
                face_back();
                GlobalToLocal(&where);
                chooser_click((int16_t)where, (int16_t)(where >> 16));
            }
        }
    } else if (ev->what == 3) { /* keyDown */
        if (ev->modifiers & 0x0100u)
            chooser_menu(MenuKey((uint8_t)ev->message));
    } else if (ev->what == kHighLevelEvent) {
        (void)AEProcessAppleEvent(ev);
    } else if (ev->what == 6) { /* updateEvt, for either window */
        WindowRef w = (WindowRef)(uintptr_t)ev->message;
        if (w == g_chooser) {
            Rect all = {0, 0, kFsChooseHeight, kSpWidth};
            BeginUpdate(w);
            SetPort(w);
            face_back();
            EraseRect(&all);
            draw_chooser();
            EndUpdate(w);
        } else if (w == g_window) {
            BeginUpdate(w);
            draw_window(kFsHeight);
            EndUpdate(w);
        }
    }
}

/* The window "Choose Folder: <side>"; 1 and the path in g_path, or 0. */
static int choose(const uint8_t *title, const char *other)
{
    if (!g_rows)
        g_rows = NewPtrClear((int32_t)sizeof *g_rows);
    if (!g_rows) {
        SysBeep(1);
        return 0;
    }
    g_at_vref = 0;
    g_done = g_chosen = 0;
    g_other = other;
    read_rows();
    Rect bounds = {kFirstTop + kChooseDown, kFirstLeft, kFirstTop + kChooseDown + kFsChooseHeight,
                   kFirstLeft + kSpWidth};
    g_chooser = NewCWindow(0, &bounds, title, 1, 4 /* noGrowDocProc */, (WindowRef)(intptr_t)-1, 1, 0);
    if (!g_chooser) {
        SysBeep(1);
        return 0;
    }
    redraw_chooser();
    while (!g_done && !g_quit) {
        EventRecord ev;
        if (WaitNextEvent(0xFFFF, &ev, 30, 0))
            chooser_event(&ev);
    }
    DisposeWindow(g_chooser);
    g_chooser = 0;
    SetPort(g_window);
    small_font(0);
    face_back();
    return g_chosen;
}

/* ---- the three buttons ---- */
static void add_pair(void)
{
    static const uint8_t left_title[] = "\x13" "Choose Folder: Left";
    static const uint8_t right_title[] = "\x14" "Choose Folder: Right";
    static FsPair pair;
    if (!choose(left_title, 0))
        return;
    int n = 0;
    while ((pair.left[n] = g_path[n]) != 0)
        n++;
    if (!choose(right_title, pair.left))
        return;
    for (n = 0; (pair.right[n] = g_path[n]) != 0;)
        n++;
    pair.last = 0;
    pair.missing = 0;
    fs_bytes(&g_pairs.pair[g_pairs.count], &pair, sizeof pair);
    g_pairs.count++;
    if (fs_prefs_write(g_prefs, &g_pairs) < 0) { /* the file would grow too long */
        g_pairs.count--;
        SysBeep(1);
        return;
    }
    save_prefs();
    g_selected = g_pairs.count - 1;
    g_top = fs_showing(&kFsPairList, g_selected, g_top, g_pairs.count);
    g_status = kFsIdle;
    redraw(kFsHeight);
}

static void remove_pair(void)
{
    for (int i = g_selected; i + 1 < g_pairs.count; i++)
        fs_bytes(&g_pairs.pair[i], &g_pairs.pair[i + 1], sizeof g_pairs.pair[i]);
    g_pairs.count--;
    g_selected = -1;
    g_status = kFsIdle;
    g_top = fs_clamp_top(&kFsPairList, g_top, g_pairs.count);
    save_prefs();
    draw_parts();
}

static void synchronize(void)
{
    FsFolder left, right;
    if (g_selected < 0 || g_selected >= g_pairs.count) {
        SysBeep(1);
        return;
    }
    FsPair *p = &g_pairs.pair[g_selected];
    g_status = kFsIdle;
    p->missing = !resolve(p->left, &left) || !resolve(p->right, &right);
    if (!g_block)
        g_block = NewPtr(kBlockBytes);
    if (!g_arena)
        g_arena = NewPtr((int32_t)(kFsArenaItems * sizeof *g_arena));
    if (p->missing || fs_nested(p->left, p->right) || !g_block || !g_arena) {
        SysBeep(1);
        draw_parts();
        return;
    }
    g_status = kFsBusy;
    draw_parts();
    Handle watch = GetCursor(kWatchCursor);
    if (watch)
        SetCursor(*watch);
    static const FsIo io = {0};
    fs_sync(&io, left, right, g_arena, kFsArenaItems, &g_counts);
    (void)FlushVol(0, left.vref);
    (void)FlushVol(0, right.vref);
    InitCursor();
    g_status = kFsDone;
    if (!g_counts.errors) {
        GetDateTime(&p->last);
        save_prefs();
    }
    draw_parts();
}

static void sp_panel_click(int h, int v)
{
    static const char *const titles[kFsMainButtons] = {"Add\xC9", "Remove", "Synchronize Now"};
    int b = fs_button_at(kFsMain, kFsMainButtons, h, v);
    if (b >= 0) {
        /* Synchronize Now without a row only beeps */
        if (b != kFsSync && !fs_main_active(b, g_pairs.count, g_selected))
            return;
        if (!track_button(&kFsMain[b], titles[b]))
            return;
        if (b == kFsAdd)
            add_pair();
        else if (b == kFsRemove)
            remove_pair();
        else
            synchronize();
        return;
    }
    int part = fs_bar_part(&kFsPairList, h, v, g_top, g_pairs.count);
    if (part != kFsPartNone) {
        track_bar(&kFsPairList, part, v, g_pairs.count);
        return;
    }
    int i = fs_row_at(&kFsPairList, h, v, g_top, g_pairs.count);
    if (i >= 0 && i != g_selected) {
        g_selected = i;
        g_status = kFsIdle;
        draw_parts();
    }
}

void FileSyncPanelMain(void)
{
    sp_run(kTitle, kFsHeight);
}
