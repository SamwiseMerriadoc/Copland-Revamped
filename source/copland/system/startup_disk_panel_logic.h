/* ---------------------------------------------------------------------------------------------------
 * startup_disk_panel_logic.h: what "Startup Disk" decides and draws, apart from the Toolbox: the rows of
 * the disk list, the start-up record of the Start library, hit testing and the window.
 *
 * The layout is that of the placeholder panel. A row shows the disk's volume name where one is known, and
 * a disk with a startable system can be chosen (StartDisk.startable, start_disk_info.h), as can the disk the
 * system was started from. The disk the start-up record names is shown as the choice; if nothing is known of
 * what is on it, it can be chosen too. Where the library offers no choice of disk (StartCanChoose), the list
 * is greyed and named. "Restart" works everywhere.
 *
 * Plain C99, no Toolbox types (small_panel_rules.h, start_manager.h). With SP_DRAW_RULES defined, after the
 * primitives, the drawing rules are compiled as well.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_STARTUP_DISK_PANEL_LOGIC_H
#define COPLAND_STARTUP_DISK_PANEL_LOGIC_H

#include <stdint.h>

#include "small_panel_rules.h"
#include "start_manager.h"

enum {
    kSdRows = 9,        /* rows the list shows */
    kSdMaxDisks = 16,   /* as many as the library's own search looks at */
    kSdListLeft = 24,
    kSdListTop = 78,
    kSdListRight = 406,
    kSdListBottom = 224,
    kSdFirstRow = 79,
    kSdRowHigh = 16,
    kSdButtonLeft = 326,
    kSdButtonTop = 234,
    kSdButtonRight = 406,
    kSdButtonBottom = 252,
    kSdBandLines = 3,
    kSdHeightPlain = 262, /* without the band: every part of the panel works */
    kSdHeight = 320,
    kSdName = 28,       /* bytes of a volume name, with its end */
    kSdText = 64        /* bytes of a row's text */
};

/* The disclaimer on the greyed parts, word for word, and the lines it is drawn in. */
#define SD_GREY_LINE1 "The greyed part of this control panel is a nonfunctional"
#define SD_GREY_LINE2 "placeholder prototype: Start up from. The system services"
#define SD_GREY_LINE3 "it needs are not built yet."

#define SD_DISK_WORD "SCSI ID "

/* The disks shown (one per SCSI ID and bus, unit 0), whether one can be chosen, the chosen row or -1, and
 * the name of the start disk (empty: not known). */
typedef struct {
    int count, can, selected;
    uint8_t target[kSdRows], bus[kSdRows], choosable[kSdRows], booted[kSdRows];
    uint8_t path[kSdRows], known[kSdRows]; /* the start-up record can name it; the disk was read */
    char name[kSdRows][kSdName]; /* each row's volume name as found at start-up; empty: not known */
    char volume[kSdName];        /* the start disk's name, asked now */
} SdView;

/* The SCSI ID a start-up record names (0000 FF(DF-n), start_manager.h), or -1. */
static inline int sd_record_target(const StartDevice *record)
{
    if (record->byte[0] || record->byte[1] || record->byte[2] != 0xFF || record->byte[3] > 0xDF ||
        record->byte[3] < 0xDF - 6)
        return -1;
    return 0xDF - record->byte[3];
}

static inline void sd_make_record(int target, StartDevice *record)
{
    record->byte[0] = record->byte[1] = 0;
    record->byte[2] = 0xFF;
    record->byte[3] = (uint8_t)(0xDF - target);
}

/* Takes the list from the library's records; a disk that cannot be chosen (no path) stays in it, greyed. */
static inline void sd_take_disks(SdView *view, const StartDisk *disks, int n)
{
    view->count = 0;
    view->selected = -1;
    for (int i = 0; i < n && view->count < kSdRows; i++) {
        if (disks[i].unit)
            continue;
        int row = view->count++;
        view->target[row] = disks[i].target;
        view->bus[row] = disks[i].bus;
        view->booted[row] = disks[i].booted != 0;
        view->path[row] = disks[i].path[0] != 0;
        view->known[row] = disks[i].known != 0;
        view->choosable[row] = view->path[row] && (disks[i].startable || disks[i].booted);
        for (int k = 0; k < kSdName; k++)
            view->name[row][k] = k < kSdName - 1 ? disks[i].name[k] : 0;
    }
}

/* The row of the disk the record names: -1 for none, and for two buses that both have the number. */
static inline int sd_selected_row(const SdView *view, const StartDevice *record)
{
    int target = sd_record_target(record), row = -1;
    if (target < 0)
        return -1;
    for (int i = 0; i < view->count; i++) {
        if (view->target[i] != target || !view->path[i])
            continue;
        if (row >= 0)
            return -1;
        row = i;
    }
    return row;
}

/* The choice the record names, whether or not its disk has a system: the next start uses it. A disk of which
 * nothing is known stays one that can be chosen. */
static inline void sd_apply_record(SdView *view, const StartDevice *record)
{
    view->selected = sd_selected_row(view, record);
    if (view->selected >= 0 && !view->known[view->selected])
        view->choosable[view->selected] = 1;
}

/* "SCSI ID 0", and the volume's name where one is known. out: kSdText bytes. */
static inline void sd_row_text(char *out, const SdView *view, int row)
{
    int at = sm_put(out, 0, SD_DISK_WORD);
    at = sm_put_dec(out, at, view->target[row]);
    const char *name = view->booted[row] && view->volume[0] ? view->volume : view->name[row];
    if (name[0]) {
        at = sm_put(out, at, "   ");
        at = sm_put(out, at, name);
    }
    out[at] = 0;
}

/* The row at (h, v) that a click can choose, or -1. */
static inline int sd_hit_row(const SdView *view, int h, int v)
{
    if (!view->can || h < kSdListLeft + 1 || h >= kSdListRight - 1 || v < kSdFirstRow)
        return -1;
    int row = (v - kSdFirstRow) / kSdRowHigh;
    return row < view->count && view->choosable[row] ? row : -1;
}

static inline int sd_hit_restart(int h, int v)
{
    return h >= kSdButtonLeft && h < kSdButtonRight && v >= kSdButtonTop && v < kSdButtonBottom;
}

static inline int sd_same_view(const SdView *a, const SdView *b)
{
    if (a->count != b->count || a->can != b->can || a->selected != b->selected)
        return 0;
    for (int i = 0; i < a->count; i++)
        if (a->target[i] != b->target[i] || a->bus[i] != b->bus[i] || a->choosable[i] != b->choosable[i] ||
            a->booted[i] != b->booted[i])
            return 0;
    for (int i = 0; i < a->count; i++)
        for (int k = 0; k < kSdName; k++) {
            if (a->name[i][k] != b->name[i][k])
                return 0;
            if (!a->name[i][k])
                break;
        }
    for (int i = 0; i < (int)sizeof a->volume; i++) {
        if (a->volume[i] != b->volume[i])
            return 0;
        if (!a->volume[i])
            break;
    }
    return 1;
}

#endif /* COPLAND_STARTUP_DISK_PANEL_LOGIC_H */

#if defined(SP_DRAW_RULES) && !defined(COPLAND_STARTUP_DISK_PANEL_DRAW_H)
#define COPLAND_STARTUP_DISK_PANEL_DRAW_H

/* the placeholder panel's picture (placeholder_panels_table.h), 4-bit indexes into kPalette */
static const uint8_t kStartupDiskArt[512] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x11, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x11, 0xBB, 0xB1, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0xBB, 0xBB, 0xBB, 0xB1, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x11, 0x11, 0x11, 0x11, 0x1B, 0xB2, 0xBB, 0xBB, 0xBB, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00,
    0x00, 0x13, 0x33, 0x33, 0x31, 0xBB, 0xB2, 0x2B, 0xBB, 0xBB, 0xB1, 0x33, 0x33, 0x33, 0x31, 0x00,
    0x00, 0x13, 0x33, 0x33, 0x11, 0xBB, 0xB2, 0x22, 0xBB, 0xBB, 0xB1, 0x13, 0x33, 0x33, 0x31, 0x00,
    0x00, 0x13, 0x33, 0x33, 0x1B, 0xBB, 0xB2, 0x22, 0x2B, 0xBB, 0xBB, 0x13, 0x33, 0x33, 0x31, 0x00,
    0x00, 0x13, 0x33, 0x33, 0x1B, 0xBB, 0xB2, 0x22, 0x22, 0xBB, 0xBB, 0x13, 0x33, 0x33, 0x31, 0x00,
    0x00, 0x13, 0x33, 0x33, 0x1B, 0xBB, 0xB2, 0x22, 0x2B, 0xBB, 0xBB, 0x13, 0x33, 0x33, 0x31, 0x00,
    0x00, 0x13, 0x33, 0x33, 0x11, 0xBB, 0xB2, 0x22, 0xBB, 0xBB, 0xB1, 0x13, 0x33, 0x33, 0x31, 0x00,
    0x00, 0x13, 0x33, 0x33, 0x31, 0xBB, 0xB2, 0x2B, 0xBB, 0xBB, 0xB1, 0x33, 0x33, 0x33, 0x31, 0x00,
    0x00, 0x13, 0x33, 0x33, 0x31, 0x1B, 0xB2, 0xBB, 0xBB, 0xBB, 0x11, 0x33, 0x33, 0x33, 0x31, 0x00,
    0x00, 0x13, 0x33, 0x33, 0x33, 0x11, 0xBB, 0xBB, 0xBB, 0xB1, 0x13, 0x33, 0x33, 0x33, 0x31, 0x00,
    0x00, 0x13, 0x33, 0x33, 0x33, 0x31, 0x11, 0xBB, 0xB1, 0x11, 0x33, 0x33, 0x33, 0x33, 0x31, 0x00,
    0x00, 0x13, 0x33, 0x33, 0x33, 0x33, 0x31, 0x11, 0x11, 0x33, 0x33, 0x33, 0xBB, 0xB3, 0x31, 0x00,
    0x00, 0x13, 0x35, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x33, 0x33, 0xBB, 0xB3, 0x31, 0x00,
    0x00, 0x13, 0x35, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x55, 0x33, 0x33, 0xBB, 0xB3, 0x31, 0x00,
    0x00, 0x13, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x31, 0x00,
    0x00, 0x13, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33, 0x31, 0x00,
    0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static void sd_draw_list(const SdView *view)
{
    sp_set(view->can ? 0xFF : 0xEE);
    sp_box(kSdListTop, kSdListLeft, kSdListBottom, kSdListRight);
    if (view->can)
        sp_set(0);
    else
        sp_ink();
    sp_frame(kSdListTop, kSdListLeft, kSdListBottom, kSdListRight);
    for (int i = 0; i < view->count; i++) {
        char text[kSdText];
        int top = kSdFirstRow + i * kSdRowHigh, chosen = view->can && i == view->selected;
        sd_row_text(text, view, i);
        if (chosen) {
            sp_set(0);
            sp_box(top, kSdListLeft + 1, top + kSdRowHigh, kSdListRight - 1);
            sp_set(0xFF);
        } else if (view->can && view->choosable[i]) {
            sp_set(0);
        } else {
            sp_ink();
        }
        sp_text(kSdListLeft + 8, top + 12, text, 0);
    }
}

static void sd_draw_restart(int pressed)
{
    sp_set(pressed ? 0x44 : 0xFF);
    sp_box(kSdButtonTop + 1, kSdButtonLeft + 1, kSdButtonBottom - 1, kSdButtonRight - 1);
    sp_set(0);
    sp_round(kSdButtonTop, kSdButtonLeft, kSdButtonBottom, kSdButtonRight);
    if (pressed)
        sp_set(0xFF);
    sp_text((kSdButtonLeft + kSdButtonRight) / 2, (kSdButtonTop + kSdButtonBottom) / 2 + 4, "Restart", 1);
}

static void sd_draw_window(const SdView *view)
{
    static const char *const grey[kSdBandLines] = {SD_GREY_LINE1, SD_GREY_LINE2, SD_GREY_LINE3};
    sp_header(kStartupDiskArt, "Startup Disk");
    if (view->can)
        sp_face_ink();
    else
        sp_ink();
    sp_text(24, 71, "Start up from:", 0);
    sd_draw_list(view);
    sd_draw_restart(0);
    if (!view->can)
        sp_band(grey, kSdBandLines, kSdHeight);
}
#endif /* SP_DRAW_RULES */
