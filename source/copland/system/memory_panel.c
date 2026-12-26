/* ---------------------------------------------------------------------------------------------------
 * Memory -- a control panel that shows the size of the built-in memory and of Copland's paging files and
 * sets the limit of the paging files (paging_limit.h; greyed and named where the file system has no such
 * rule). The disk cache and the RAM disk are greyed placeholders. The family of "Energy" (panel_kit.h).
 *
 * An ordinary program kept in "Control Panels": one movable window with a close box and its own event
 * loop (small_panel_program.h). There are no preferences. The sizes and the limit are read when the
 * window opens and when it is activated or updated: Gestalt 'ram ', and the catalog of "VM Files" in the
 * System Folder (memory_panel_logic.h). The VirtualMemory library is not used.
 *
 * Keys: Command-W and Command-Q close.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "memory_panel_logic.h"
#include "small_panel_files.h"

extern OSErr Gestalt(uint32_t selector, int32_t *response);

#define SP_PANEL_REFRESH
#include "small_panel_program.h"
#include "memory_panel_logic.h"
#include "paging_limit.h"

static const uint8_t kTitle[] = "\x06" "Memory";

static MmSizes g_sizes;
static int g_rule = -1;               /* whether the file system has the limit; asked once */
static int g_limit = kPsUnavailable;

static void read_paging(MmSizes *s)
{
    static const uint8_t folder_name[] = MM_PAGING_FOLDER;
    CInfoPB pb;
    uint8_t name[64];
    int16_t v = 0;
    int32_t system = 0, folder;
    if (FindFolder(kOnSystemDisk, FOURCC('m', 'a', 'c', 's'), 0, &v, &system) != noErr)
        return;
    folder = folder_in(v, system, folder_name);
    for (int index = 1; folder && index <= 0x7FFF && folder_item(v, folder, index, &pb, name); index++)
        (void)mm_add_paging(s, (pb.ioFlAttrib & kDirAttribute) != 0, pb.fdType, pb.fdCreator,
                            (uint32_t)pb.ioFlLgLen);
}

static int sp_panel_refresh(void)
{
    MmSizes s = {0, 0, 0, 0};
    int32_t ram = 0;
    if (Gestalt(FOURCC('r', 'a', 'm', ' '), &ram) == noErr) {
        s.ram = (uint32_t)ram;
        s.ram_known = 1;
    }
    read_paging(&s);
    /* what is shown is in whole megabytes */
    int changed = s.ram_known != g_sizes.ram_known || s.paging_known != g_sizes.paging_known ||
                  (s.ram >> 20) != (g_sizes.ram >> 20) || (s.paging >> 20) != (g_sizes.paging >> 20);
    g_sizes = s;
    if (g_rule < 0)
        g_rule = fp_rule_is_there();
    int limit = pl_state(g_rule);
    changed |= limit != g_limit;
    g_limit = limit;
    return changed;
}

static uint32_t sp_panel_state(void)
{
    return 0; /* read on activate and update */
}

static void sp_panel_draw(void)
{
    mm_draw_window(&g_sizes, g_limit);
}

/* One step when the mouse goes up on the arrow it went down on. */
static void sp_panel_click(int h, int v)
{
    int hit = mm_hit(h, v, g_limit);
    if (hit < 0)
        return;
    int delta = hit == kMmLimitUp ? 1 : -1, inside = 1;
    sp_arrows(kMmArrowLeft, kMmLimitMid, 0, delta);
    while (StillDown()) {
        Point p;
        GetMouse(&p);
        int now = mm_hit(p.h, p.v, g_limit) == hit;
        if (now != inside) {
            inside = now;
            sp_arrows(kMmArrowLeft, kMmLimitMid, 0, inside ? delta : 0);
        }
    }
    sp_arrows(kMmArrowLeft, kMmLimitMid, 0, 0);
    if (inside) {
        pl_set(mm_limit_step(g_limit, delta));
        g_limit = pl_state(g_rule);
        redraw(kMmHeight);
    }
}

void MemoryPanelMain(void)
{
    sp_run(kTitle, kMmHeight);
}
