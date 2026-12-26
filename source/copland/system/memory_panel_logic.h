/* ---------------------------------------------------------------------------------------------------
 * memory_panel_logic.h: what "Memory" decides and draws, apart from the Toolbox: the sizes of the built-in
 * memory and of the paging files, in megabytes, the limit of the paging files and the window. The disk cache
 * and the RAM disk are greyed. The two arrows of the limit answer where the file system has the rule
 * (paging_limit.h); nothing else does.
 *
 * The paging files: Copland keeps its backing store in the folder "VM Files" of the System Folder, one
 * file of type 'swap', creator 'krnl', for each backing object (VM00001001 and so on). Their size is the
 * sum of the data fork lengths that the catalog gives.
 *
 * Plain C99, no Toolbox types (small_panel_rules.h). With SP_DRAW_RULES defined, after the primitives,
 * the drawing rules are compiled as well.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_MEMORY_PANEL_LOGIC_H
#define COPLAND_MEMORY_PANEL_LOGIC_H

#include <stdint.h>

#include "small_panel_rules.h"

#define MM_PAGING_FOLDER "\x08" "VM Files"

enum {
    kMmBandLines = 4,
    kMmHeight = 386,
    kMmValueLeft = 200,
    kMmSliderLeft = 200,
    kMmSliderRight = 396,
    kMmLimitMid = 148,
    kMmNoteBase = 168, /* the baseline of the restart note, inside "Paging File" */
    kMmRamDiskMid = 274,
    kMmArrowLeft = 300,
    kMmLimitUp = 0,
    kMmLimitDown = 1,
    kMmLimitLowest = 128,
    kMmLimitHighest = 4095,
    kMmLimitSteps = 12
};

/* What the arrows step through, in megabytes; 0 is "No Limit". */
static const int16_t kMmLimits[kMmLimitSteps] = {0, 128, 192, 256, 384, 512, 768, 1024, 1536, 2048, 3072, 4095};

/* The disclaimer, word for word, and the lines it is drawn in. */
#define MM_DISCLAIMER_LINE1 "The greyed parts of this control panel are nonfunctional"
#define MM_DISCLAIMER_LINE2 "placeholder prototypes: Paging-File Limit, Disk Cache,"
#define MM_DISCLAIMER_LINE3 "RAM Disk. The system services they need are not"
#define MM_DISCLAIMER_LINE4 "built yet."
/* where the limit works: "Paging-File Limit" is not named */
#define MM_LIMITING_LINE2 "placeholder prototypes: Disk Cache, RAM Disk. The"
#define MM_LIMITING_LINE3 "system services they need are not built yet."
/* under the limit where it works (text chosen by the owner, 2026-12-25) */
#define MM_RESTART_NOTE "A new paging-file limit is used after a restart."

/* The greyed radio buttons of the RAM disk. */
static const SpControl kMmRamDisk[2] = {{22, 248, 70, "On"}, {110, 248, 70, "Off"}};

/* What the window shows; a size that could not be read is not known. */
typedef struct {
    uint64_t ram, paging;
    int ram_known, paging_known;
} MmSizes;

/* A file of the paging folder: its data fork length is added if it is one of the kernel's. 1 if it was. */
static inline int mm_add_paging(MmSizes *s, int folder, uint32_t type, uint32_t creator, uint32_t length)
{
    if (folder || type != 0x73776170u /* 'swap' */ || creator != 0x6B726E6Cu /* 'krnl' */)
        return 0;
    s->paging += length;
    s->paging_known = 1;
    return 1;
}

/* out: at least 16 bytes. Whole megabytes, rounded down; "<1 MB" below one; the em dash if not known. */
static inline void mm_format(char out[16], uint64_t bytes, int known)
{
    int at = 0;
    if (!known) {
        out[at++] = '\xD1'; /* MacRoman */
    } else if (bytes < 1048576u) {
        at = sm_put(out, at, "<1 MB");
    } else {
        at = sm_put_dec(out, at, (uint32_t)(bytes >> 20));
        at = sm_put(out, at, " MB");
    }
    out[at] = 0;
}

/* The limit that a number in the file stands for, as the file system takes it. */
static inline int mm_limit_in_effect(uint32_t mb)
{
    if (!mb)
        return 0;
    return mb < kMmLimitLowest ? kMmLimitLowest : mb > kMmLimitHighest ? kMmLimitHighest : (int)mb;
}

/* The next step up (delta 1) or down (-1) from `mb`; it stays at the ends. */
static inline int mm_limit_step(int mb, int delta)
{
    if (delta > 0) {
        for (int i = 0; i < kMmLimitSteps; i++)
            if (kMmLimits[i] > mb)
                return kMmLimits[i];
        return kMmLimits[kMmLimitSteps - 1];
    }
    for (int i = kMmLimitSteps - 1; i >= 0; i--)
        if (kMmLimits[i] < mb)
            return kMmLimits[i];
    return 0;
}

/* out: at least 16 bytes. */
static inline void mm_limit_text(char out[16], int mb)
{
    int at = 0;
    if (!mb) {
        at = sm_put(out, at, "No Limit");
    } else {
        at = sm_put_dec(out, at, (uint32_t)mb);
        at = sm_put(out, at, " MB");
    }
    out[at] = 0;
}

/* The control at (h, v): kMmLimitUp or kMmLimitDown where the limit is live (limit >= 0), else -1. */
static inline int mm_hit(int h, int v, int limit)
{
    if (limit < 0 || h < kMmArrowLeft || h >= kMmArrowLeft + 16 || v < kMmLimitMid - 11 || v >= kMmLimitMid + 11)
        return -1;
    return v < kMmLimitMid ? kMmLimitUp : kMmLimitDown;
}

#endif /* COPLAND_MEMORY_PANEL_LOGIC_H */

#if defined(SP_DRAW_RULES) && !defined(COPLAND_MEMORY_PANEL_DRAW_H)
#define COPLAND_MEMORY_PANEL_DRAW_H

/* our own memory module, 4-bit indexes into kPalette, 0 = transparent */
static const uint8_t kMemoryArt[512] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10,
    0x01, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0x10,
    0x01, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0x10,
    0x01, 0xBB, 0x11, 0x11, 0x1B, 0x11, 0x11, 0x1B, 0x11, 0x11, 0x1B, 0x11, 0x11, 0x1B, 0xBB, 0x10,
    0x01, 0xBB, 0x15, 0x55, 0x1B, 0x15, 0x55, 0x1B, 0x15, 0x55, 0x1B, 0x15, 0x55, 0x1B, 0xBB, 0x10,
    0x00, 0x0B, 0x11, 0x11, 0x1B, 0x11, 0x11, 0x1B, 0x11, 0x11, 0x1B, 0x11, 0x11, 0x1B, 0xB0, 0x00,
    0x00, 0x0B, 0x11, 0x11, 0x1B, 0x11, 0x11, 0x1B, 0x11, 0x11, 0x1B, 0x11, 0x11, 0x1B, 0xB0, 0x00,
    0x01, 0xBB, 0x11, 0x11, 0x1B, 0x11, 0x11, 0x1B, 0x11, 0x11, 0x1B, 0x11, 0x11, 0x1B, 0xBB, 0x10,
    0x01, 0xBB, 0x11, 0x11, 0x1B, 0x11, 0x11, 0x1B, 0x11, 0x11, 0x1B, 0x11, 0x11, 0x1B, 0xBB, 0x10,
    0x01, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0x10,
    0x01, 0xB6, 0xB6, 0xB6, 0xB6, 0xB6, 0xB6, 0xB1, 0x16, 0xB6, 0xB6, 0xB6, 0xB6, 0xB6, 0xBB, 0x10,
    0x01, 0xB6, 0xB6, 0xB6, 0xB6, 0xB6, 0xB6, 0xB0, 0x06, 0xB6, 0xB6, 0xB6, 0xB6, 0xB6, 0xBB, 0x10,
    0x01, 0xB6, 0xB6, 0xB6, 0xB6, 0xB6, 0xB6, 0xB0, 0x06, 0xB6, 0xB6, 0xB6, 0xB6, 0xB6, 0xBB, 0x10,
    0x01, 0x17, 0x17, 0x17, 0x17, 0x17, 0x17, 0x10, 0x07, 0x17, 0x17, 0x17, 0x17, 0x17, 0x11, 0x10,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

/* The two sizes, over what was there. */
static void mm_draw_sizes(const MmSizes *s)
{
    char words[16];
    sp_face_ink();
    mm_format(words, s->ram, s->ram_known);
    sp_text(22, 78, words, 0);
    mm_format(words, s->paging, s->paging_known);
    sp_text(kMmValueLeft, 122, words, 0);
}

/* limit: -1 greyed, else the limit in megabytes (0: none). */
static void mm_draw_window(const MmSizes *s, int limit)
{
    static const char *const lines[kMmBandLines] = {MM_DISCLAIMER_LINE1, MM_DISCLAIMER_LINE2, MM_DISCLAIMER_LINE3,
                                                    MM_DISCLAIMER_LINE4};
    static const char *const limiting[3] = {MM_DISCLAIMER_LINE1, MM_LIMITING_LINE2, MM_LIMITING_LINE3};
    sp_header(kMemoryArt, "Memory");
    sp_group_box(58, 90, "Built-in Memory");
    sp_group_box(104, 172, "Paging File");
    sp_face_ink();
    sp_text(22, 122, "Size", 0);
    mm_draw_sizes(s);
    if (limit < 0)
        sp_ink(); /* a greyed setting's label is grey, a live one's the window's text */
    else
        sp_face_ink();
    sp_text(22, kMmLimitMid + 4, "Paging-File Limit", 0);
    if (limit < 0) {
        sp_slider_off(kMmSliderLeft, kMmSliderRight, kMmLimitMid);
    } else {
        char words[16];
        mm_limit_text(words, limit);
        sp_set(0);
        sp_text(kMmValueLeft, kMmLimitMid + 4, words, 0);
        sp_arrows(kMmArrowLeft, kMmLimitMid, 0, 0);
        sp_face_ink();
        sp_small(1);
        sp_text(22, kMmNoteBase, MM_RESTART_NOTE, 0);
        sp_small(0);
    }
    sp_group_box(186, 220, "Disk Cache");
    sp_ink();
    sp_text(22, 207, "Cache Size", 0);
    sp_text(kMmValueLeft, 207, "\xD1", 0); /* em dash */
    sp_arrows(236, 203, 1, 0);
    sp_group_box(234, 298, "RAM Disk");
    for (int i = 0; i < 2; i++)
        sp_radio(&kMmRamDisk[i], i == 1, 1, 0);
    sp_slider_off(kMmSliderLeft, kMmSliderRight, kMmRamDiskMid);
    if (limit < 0)
        sp_band(lines, kMmBandLines, kMmHeight);
    else
        sp_band(limiting, 3, kMmHeight);
}
#endif /* SP_DRAW_RULES */
