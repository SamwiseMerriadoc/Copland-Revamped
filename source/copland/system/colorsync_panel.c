/* ---------------------------------------------------------------------------------------------------
 * ColorSync -- a control panel that shows and sets the system profile. The choices are the files of type
 * 'prof' in the profiles folder. The choice of a CMM is a greyed placeholder. The family of "Energy"
 * (panel_kit.h).
 *
 * An ordinary program kept in "Control Panels": one movable window with a close box and its own event
 * loop (small_panel_program.h). The buttons are drawn here; the list of choices is a pop-up menu. No
 * controls of the Control Manager, no resources and no preferences: the system profile is the setting,
 * and what is shown is read back from ColorSync. A failure only beeps and leaves the name as it was.
 *
 * Keys: Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "colorsync_panel_logic.h"
#include "small_panel_files.h"

extern void SysBeep(int16_t duration);
extern void *NewPtrClear(int32_t byteCount);
extern void LocalToGlobal(uint32_t *point);
extern void DeleteMenu(int16_t id);
extern void DisposeMenu(MenuRef menu);
extern void SetMenuItemText(MenuRef menu, int16_t item, const uint8_t *text);
extern int32_t PopUpMenuSelect(MenuRef menu, int16_t top, int16_t left, int16_t popUpItem);

/* ColorSync (CMApplication.h); CMProfileLocation is laid out as on the 68K. */
typedef void *CMProfileRef;
typedef struct PACK68K {
    int16_t locType; /* 1: cmFileBasedProfile */
    FSSpec spec;     /* the largest member of the union */
} CMProfileLocation;
extern int32_t CMGetSystemProfile(CMProfileRef *prof);
extern int32_t CMSetSystemProfile(const FSSpec *profileFileSpec);
extern int32_t CMGetProfileLocation(CMProfileRef prof, CMProfileLocation *location);
extern int32_t CMCloseProfile(CMProfileRef prof);

_Static_assert(sizeof(CMProfileLocation) == 72, "CMProfileLocation");
_Static_assert(offsetof(CMProfileLocation, spec) == 2, "u.fileLoc");

enum { kFileBasedProfile = 1, kChoicesMenu = 200 };

#define SP_PANEL_REFRESH
#include "small_panel_program.h"
#include "colorsync_panel_logic.h"

static const uint8_t kTitle[] = "\x09" "ColorSync";

static CsList *g_list;                 /* NULL: no memory, there are no choices */
static uint8_t g_name[kSpNameBytes + 1]; /* the system profile's file name, as last read */
static int16_t g_volume;               /* where the choices were read from */
static int32_t g_folder;

/* ---- the system profile ---- */
/* Reads its file name; 1 if it could not be read, and the name stays as it was. */
static int read_current(void)
{
    static CMProfileLocation where;
    CMProfileRef profile = 0;
    if (CMGetSystemProfile(&profile) != 0)
        return 1;
    where.locType = 0;
    int32_t err = CMGetProfileLocation(profile, &where);
    (void)CMCloseProfile(profile);
    if (err != 0 || where.locType != kFileBasedProfile)
        return 1;
    sp_name_copy(g_name, where.spec.name + 1, where.spec.name[0]);
    return 0;
}

/* ---- the choices ---- */
static void read_folder(int16_t volume, int32_t folder)
{
    CInfoPB pb;
    uint8_t name[64];
    cs_clear(g_list);
    for (int index = 1; folder && index <= 0x7FFF && folder_item(volume, folder, index, &pb, name); index++)
        (void)cs_add(g_list, name + 1, name[0], pb.fdType, (pb.ioFlAttrib & kDirAttribute) != 0);
    cs_sort(g_list);
    g_volume = volume;
    g_folder = folder;
}

/* The profiles of the first of these folders that has any: the Folder Manager's 'prof' folder, then
 * "ColorSync(TM) Profiles" in Preferences, then "ColorSync Profiles" in the system folder. */
static void read_choices(void)
{
    static const uint8_t in_prefs[] = "\x13" "ColorSync\xAA Profiles";
    static const uint8_t in_system[] = "\x12" "ColorSync Profiles";
    int16_t v = 0;
    int32_t dir = 0;
    cs_clear(g_list);
    if (FindFolder(kOnSystemDisk, FOURCC('p', 'r', 'o', 'f'), 0, &v, &dir) == noErr)
        read_folder(v, dir);
    if (!g_list->count && FindFolder(kOnSystemDisk, FOURCC('p', 'r', 'e', 'f'), 0, &v, &dir) == noErr)
        read_folder(v, folder_in(v, dir, in_prefs));
    if (!g_list->count && FindFolder(kOnSystemDisk, FOURCC('m', 'a', 'c', 's'), 0, &v, &dir) == noErr)
        read_folder(v, folder_in(v, dir, in_system));
}

static int sp_panel_refresh(void)
{
    static int started;
    uint8_t before[kSpNameBytes + 1];
    for (int i = 0; i <= g_name[0]; i++)
        before[i] = g_name[i];
    if (read_current() && !started)
        SysBeep(1);
    started = 1;
    return sp_name_compare(before, g_name) != 0;
}

/* The pop-up menu of the choices, then the chosen one is set and read back. */
static void choose(void)
{
    static FSSpec spec;
    if (!g_list)
        g_list = NewPtrClear((int32_t)sizeof *g_list);
    if (g_list)
        read_choices();
    if (!g_list || !g_list->count) {
        SysBeep(1);
        return;
    }
    MenuRef menu = NewMenu(kChoicesMenu, (const uint8_t *)"\x01 ");
    if (!menu) {
        SysBeep(1);
        return;
    }
    for (int i = 0; i < g_list->count; i++) { /* the text is set apart: a name may hold menu meta-characters */
        AppendMenu(menu, (const uint8_t *)"\x01x");
        SetMenuItemText(menu, (int16_t)(i + 1), cs_name(g_list, i));
    }
    InsertMenu(menu, -1);
    uint32_t corner = ((uint32_t)kCsPopTop << 16) | kCsPopLeft;
    LocalToGlobal(&corner);
    int now = cs_find(g_list, g_name);
    cs_draw_profile(g_name, 1);
    int32_t picked = PopUpMenuSelect(menu, (int16_t)(corner >> 16), (int16_t)corner,
                                     (int16_t)(now >= 0 ? now + 1 : 1));
    DeleteMenu(kChoicesMenu);
    DisposeMenu(menu);
    SetPort(g_window);
    int item = (int16_t)picked;
    if ((picked >> 16) == kChoicesMenu && item >= 1 && item <= g_list->count) {
        OSErr err = FSMakeFSSpec(g_volume, g_folder, cs_name(g_list, item - 1), &spec);
        if (err != noErr || CMSetSystemProfile(&spec) != 0 || read_current())
            SysBeep(1);
    }
    set_back(0xDD);
    cs_draw_profile(g_name, 0);
}

/* ---- the window ---- */
static uint32_t sp_panel_state(void)
{
    return 0; /* read on activate and update */
}

static void sp_panel_draw(void)
{
    cs_draw_window(g_name);
}

static void sp_panel_click(int h, int v)
{
    if (cs_on_popup(h, v))
        choose();
}

void ColorSyncPanelMain(void)
{
    sp_run(kTitle, kCsHeight);
}
