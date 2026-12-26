/* ---------------------------------------------------------------------------------------------------
 * paging_limit.h: the setting "Paging-File Limit" of Memory.
 *
 * The file system (goldenpatch's op hfsfs_paging_limit_protect) reads the limit from the invisible file
 * "Paging Limit" in "VM Files", type 'plim', creator 'krnl', whole megabytes in fdLocation (v 0, h the
 * megabytes), when it opens a paging file: a change takes effect with the next paging file, at the latest at
 * the next start. No file means no limit. It takes 1 to 127 as 128 and more than 4095 as 4095.
 *
 * Whether the disk's file system has the rule at all is fp_rule_is_there() (folder_protection.h): the same
 * operation adds both.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_PAGING_LIMIT_H
#define COPLAND_PAGING_LIMIT_H

#include <stdint.h>

#include "folder_protection.h"
#include "memory_panel_logic.h"

static inline OSErr pl_spec(FSSpec *spec)
{
    static const char name[] = "\x16" ":VM Files:Paging Limit";
    return ps_spec(0, name, spec);
}

/* The limit in effect in megabytes, 0 for none; kPsUnavailable without the rule (`rule` 0) or without
 * "VM Files". */
static inline int pl_state(int rule)
{
    FSSpec spec;
    PsInfo info;
    OSErr err;
    if (!rule)
        return kPsUnavailable;
    err = pl_spec(&spec);
    if (err != noErr && err != fnfErr)
        return kPsUnavailable;
    if (err != noErr || !ps_marker_is(&spec, FOURCC('p', 'l', 'i', 'm'), &info))
        return 0;
    return mm_limit_in_effect(((uint32_t)(uint16_t)info.v << 16) | (uint16_t)info.h);
}

/* Asks for a limit of `mb` megabytes, 0 for none; what became of it is read with pl_state. */
static inline void pl_set(int mb)
{
    FSSpec spec;
    OSErr err = pl_spec(&spec);
    if (err != noErr && err != fnfErr)
        return;
    if (mb > 0)
        (void)ps_marker_write(&spec, FOURCC('p', 'l', 'i', 'm'), (int16_t)mb);
    else if (err == noErr && FSpDelete(&spec) == noErr)
        (void)FlushVol(0, spec.vRefNum);
}

#endif /* COPLAND_PAGING_LIMIT_H */
