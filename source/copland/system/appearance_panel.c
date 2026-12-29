/* ---------------------------------------------------------------------------------------------------
 * Appearance -- a control panel that shows and chooses the theme of the next start. The choices are the files of type 'thme'
 * in the folder "Themes" of the system folder. Colors, fonts, desktop and sound track are greyed
 * placeholders. The family of "Energy" (panel_kit.h).
 *
 * An ordinary program kept in "Control Panels": one movable window with a close box and its own event
 * loop (small_panel_program.h). The list and its scroll bar are drawn here; no controls of the Control
 * Manager and no resources of its own.
 *
 * The theme is not switched while the system runs: a theme's data stays tied to the file that the caller
 * opened, which closes when this program quits. The choice is written where the Appearance library keeps
 * the theme to start with: the file "Appearance Preferences" in Preferences, resource 'sthm' 0, an alias
 * of the theme file; without it the system starts with "Default Theme". A failure only beeps.
 *
 * The library does not tell this program which theme is in use. It is the one that was chosen when the
 * system started: "Control Panels Startup" records it then, and this program reads the record
 * (appearance_theme.h).
 *
 * A clicked theme is read and checked first (theme_check.h): a damaged one is not chosen, and the line
 * under the list says so. "Default Theme" is not read: choosing it only removes the stored choice, it is
 * the way back and must work when memory is short.
 *
 * Keys: Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "appearance_panel_logic.h"
#include "small_panel_files.h"
#include "theme_check.h"

extern void SysBeep(int16_t duration);
extern void *NewPtr(int32_t byteCount);
extern void DisposePtr(void *p);
extern OSErr FSpOpenRF(const FSSpec *spec, int8_t permission, int16_t *refNum);
extern OSErr GetEOF(int16_t refNum, int32_t *logEOF);

/* Resource Manager and Alias Manager, for writing (reading: appearance_theme_files.h) */
extern void FSpCreateResFile(const FSSpec *spec, uint32_t creator, uint32_t fileType, int16_t scriptTag);
extern void AddResource(Handle data, uint32_t type, int16_t id, const uint8_t *name);
extern void RemoveResource(Handle resource);
extern void ChangedResource(Handle resource);
extern int32_t GetHandleSize(Handle h);
extern void SetHandleSize(Handle h, int32_t size);
extern void DisposeHandle(Handle h);
extern OSErr NewAliasMinimal(const FSSpec *target, Handle *alias);

_Static_assert(sizeof(FSSpec) == 70, "FSSpec");

enum { kRepeatDelay = 15, kRepeatTicks = 3 };
enum { kForkMax = 0x40000 }; /* the largest theme taken, as "Theming Studio" (kTsForkMax) */

#define SP_PANEL_REFRESH
#define SP_OWN_ICON
#include "small_panel_program.h"
#include "appearance_panel_logic.h"

static const uint8_t kTitle[] = "\x0A" "Appearance";
static const uint8_t kFolderName[] = "\x06" "Themes";

static ApList g_list;
static int g_top;          /* the first row shown */
static int g_current = -1; /* the marked row; -1: none */
static uint8_t g_chosen[kSpNameBytes + 1]; /* the theme of the next start */
static int g_chosen_read;                  /* 0: it could not be read */
static uint8_t g_in_use[kSpNameBytes + 1]; /* the theme the system started with; empty: not known */
static int16_t g_volume;   /* the system volume */
static int32_t g_folder;   /* "Themes"; 0: not there */
static const char *g_note; /* why the last click chose nothing; NULL: nothing to say */

/* ---- the themes ---- */
static void read_themes(void)
{
    CInfoPB pb;
    uint8_t name[64];
    int16_t v = 0;
    int32_t system = 0;
    g_folder = 0;
    if (FindFolder(kOnSystemDisk, FOURCC('m', 'a', 'c', 's'), 0, &v, &system) == noErr) {
        g_volume = v;
        g_folder = folder_in(v, system, kFolderName);
    }
    ap_clear(&g_list);
    for (int index = 1; g_folder && index <= 0x7FFF && folder_item(g_volume, g_folder, index, &pb, name); index++)
        (void)ap_add(&g_list, name + 1, name[0], pb.fdType, (pb.ioFlAttrib & kDirAttribute) != 0);
    ap_sort(&g_list);
    g_top = ap_clamp_top(g_top, g_list.count);
}

/* ---- the files (appearance_panel_store.h) ---- */
static int ap_locked(const FSSpec *spec)
{
    CInfoPB pb;
    uint8_t name[64];
    for (int i = 0; i <= spec->name[0] && i < 64; i++)
        name[i] = spec->name[i];
    clear_pb(&pb);
    pb.ioNamePtr = name;
    pb.ioVRefNum = spec->vRefNum;
    pb.ioDirID = spec->parID;
    return PBGetCatInfoSync(&pb) == noErr && (pb.ioFlAttrib & 1);
}

#include "appearance_panel_store.h"

static int sp_panel_refresh(void)
{
    static uint32_t before;
    read_themes();
    g_chosen_read = ap_read_chosen(g_chosen) == kApChoiceRead;
    ap_keep_in_use(g_in_use);
    g_current = ap_find(&g_list, g_chosen);
    uint32_t sum = ap_sum(&g_list, g_current, ap_needs_restart(g_chosen_read, g_chosen, g_in_use));
    int changed = sum != before;
    before = sum;
    if (changed)
        g_note = 0;
    return changed;
}

/* NULL if the theme `name` of the folder is sound, else what to say. */
static const char *refusal(const uint8_t *name)
{
    static FSSpec spec;
    int16_t ref;
    int32_t size = 0, got;
    const char *why = AP_UNREADABLE;
    if (FSMakeFSSpec(g_volume, g_folder, name, &spec) != noErr || FSpOpenRF(&spec, fsRdPerm, &ref) != noErr)
        return why;
    if (GetEOF(ref, &size) == noErr) {
        uint8_t *fork = size > 0 && size <= kForkMax ? NewPtr(size) : 0;
        got = size;
        if (size <= 0 || size > kForkMax)
            why = AP_DAMAGED;
        else if (!fork)
            why = AP_NO_MEMORY;
        else if (FSRead(ref, &got, fork) == noErr && got == size)
            why = tc_check(fork, (uint32_t)size, 0) == kTcOk ? 0 : AP_DAMAGED;
        if (fork)
            DisposePtr(fork);
    }
    (void)FSClose(ref);
    return why;
}

/* Chooses the theme of row i for the next start; the mark is read back from the file. */
static void choose(int i)
{
    g_note = ap_is_default(ap_name(&g_list, i)) ? 0 : refusal(ap_name(&g_list, i));
    if (g_note) {
        redraw(kApHeight);
        return;
    }
    int failed = ap_write_chosen(g_volume, g_folder, ap_name(&g_list, i));
    g_chosen_read = ap_read_chosen(g_chosen) == kApChoiceRead;
    g_current = ap_find(&g_list, g_chosen);
    redraw(kApHeight);
    if (failed)
        SysBeep(1);
}

/* ---- the window ---- */
static uint32_t sp_panel_state(void)
{
    return 0; /* read on activate and update */
}

static void sp_panel_draw(void)
{
    ap_draw_window(&g_list, g_top, g_current, !g_note && ap_needs_restart(g_chosen_read, g_chosen, g_in_use));
    if (g_note) {
        sp_face_ink();
        sp_text(kApListLeft, kApNoteBase, g_note, 0);
    }
}

static void show_top(int top)
{
    if (top != g_top) {
        g_top = top;
        SetPort(g_window);
        face_back();
        ap_draw_list(&g_list, g_top, g_current);
    }
}

/* An arrow or a page area: one step, then again while the mouse stays down on it. */
static void track_step(int part)
{
    Point p;
    show_top(ap_scrolled(part, g_top, g_list.count));
    uint32_t next = TickCount() + kRepeatDelay;
    while (StillDown()) {
        GetMouse(&p);
        if ((int32_t)(TickCount() - next) >= 0 && ap_bar_part(p.h, p.v, g_top, g_list.count) == part) {
            show_top(ap_scrolled(part, g_top, g_list.count));
            next = TickCount() + kRepeatTicks;
        }
    }
}

static void track_thumb(int v)
{
    Point p;
    int grab = v - (kApTrackTop + ap_thumb_offset(g_top, g_list.count));
    while (StillDown()) {
        GetMouse(&p);
        show_top(ap_top_at(p.v - grab - kApTrackTop, g_list.count));
    }
}

/* Follows the mouse on a row until it goes up; 1 if it went up on it. */
static int track_row(int i)
{
    Point p;
    int inside = 1;
    ap_draw_row(&g_list, i, g_top, g_current, 1);
    while (StillDown()) {
        GetMouse(&p);
        int now = ap_row_at(p.h, p.v, g_top, g_list.count) == i;
        if (now != inside) {
            inside = now;
            ap_draw_row(&g_list, i, g_top, g_current, inside);
        }
    }
    ap_draw_row(&g_list, i, g_top, g_current, 0);
    return inside;
}

static void sp_panel_click(int h, int v)
{
    int part = ap_bar_part(h, v, g_top, g_list.count);
    if (part == kApPartThumb) {
        track_thumb(v);
    } else if (part != kApPartNone) {
        track_step(part);
    } else {
        int i = ap_row_at(h, v, g_top, g_list.count);
        if (i >= 0 && i != g_current && track_row(i))
            choose(i);
    }
}

void AppearancePanelMain(void)
{
    sp_run(kTitle, kApHeight);
}
