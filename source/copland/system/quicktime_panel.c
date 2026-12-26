/* ---------------------------------------------------------------------------------------------------
 * QuickTime Settings -- a control panel that shows what the installed QuickTime is: its version and its
 * components. It changes nothing. AutoPlay is greyed: no part of this system plays a disc when it is put
 * in, and audio CDs do not mount.
 *
 * The QuickTime library is loaded by name, not imported, so that the panel opens on a disk without it.
 *
 * An ordinary program kept in "Control Panels". The family of "Energy" (panel_kit.h,
 * small_panel_program.h).
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "quicktime_panel_logic.h"

typedef struct PACK68K {
    uint32_t componentType, componentSubType, componentManufacturer, componentFlags, componentFlagsMask;
} ComponentDescription;
typedef void *Component;

extern OSErr Gestalt(uint32_t selector, int32_t *response);
extern int32_t CountComponents(ComponentDescription *looking);
extern Component FindNextComponent(Component after, ComponentDescription *looking);
extern OSErr GetComponentInfo(Component component, ComponentDescription *description, Handle name, Handle info,
                              Handle icon);
extern Handle NewHandle(int32_t byteCount);
extern void DisposeHandle(Handle h);

#define SP_PANEL_REFRESH
#include "small_panel_program.h"
#include "quicktime_panel_logic.h"

static const uint8_t kTitle[] = "\x13" "QuickTime\xAA Settings";

static int g_loaded, g_has_version;
static uint32_t g_version, g_components, g_sum;
static QtColumn g_columns[kQtColumns];

/* The library registers its components when it is loaded. 1 if it is there. */
static int load_quicktime(void)
{
    static uint32_t connection;
    static void *main_address;
    static uint8_t message[256];
    static int state;
    if (!state)
        state = GetSharedLibrary((const uint8_t *)"\x0C" "QuickTimeLib", FOURCC('p', 'w', 'p', 'c'),
                                 1 /* kLoadLib */, &connection, &main_address, message) == noErr
                    ? 1
                    : -1;
    return state > 0;
}

static void read_column(int i)
{
    ComponentDescription want = {0, 0, 0, 0, 0}, got;
    Component c = 0;
    /* Not NewHandle(0): GetComponentInfo resizes the handle, and with an empty one the panel's live runs
     * (20261224) logged "*handle != 0" from the Memory Manager's SetHandleSize once per column (that the
     * empty handle is the reason is inferred). A Str255 fits. */
    Handle name = NewHandle(256);
    g_columns[i].count = g_columns[i].shown = 0;
    if (!name)
        return;
    want.componentType = qt_column_type(i);
    for (int k = 0; k < 500 && (c = FindNextComponent(c, &want)) != 0; k++) {
        if (*name)
            **name = 0; /* a component that gives no name leaves it as it is */
        if (GetComponentInfo(c, &got, name, 0, 0) == noErr)
            qt_add(&g_columns[i], *name ? (const uint8_t *)*name : 0);
    }
    DisposeHandle(name);
}

static int sp_panel_refresh(void)
{
    ComponentDescription any = {0, 0, 0, 0, 0};
    int32_t value = 0;
    uint32_t sum;
    g_loaded = load_quicktime();
    g_has_version = Gestalt(FOURCC('q', 't', 'i', 'm'), &value) == noErr;
    g_version = (uint32_t)value;
    g_components = (uint32_t)CountComponents(&any);
    sum = (uint32_t)g_loaded * 3u + g_version + g_components * 7u;
    if (sum == g_sum)
        return 0;
    g_sum = sum;
    for (int i = 0; g_loaded && i < kQtColumns; i++)
        read_column(i);
    return 1;
}

static void sp_panel_draw(void)
{
    qt_draw_window(g_loaded, g_has_version, g_version, g_components, g_columns);
}

static uint32_t sp_panel_state(void)
{
    return 0; /* read on activate and update */
}

static void sp_panel_click(int h, int v)
{
    (void)h;
    (void)v;
}

void QuickTimePanelMain(void)
{
    sp_run(kTitle, kQtHeight);
}
