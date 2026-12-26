/* ---------------------------------------------------------------------------------------------------
 * folder_protection.h: "Protect System Folder" and "Protect Applications folder" of General Controls, and
 * the question whether this disk's file system enforces them.
 *
 * The file system (HFSFileSystem as goldenpatch's op hfsfs_paging_limit_protect leaves it) protects a
 * folder that holds the invisible file "(Protected)", type 'prot', creator 'krnl': it and each item
 * directly inside it refuse delete, move, exchange and rename. The marker itself stays free.
 *
 * On a disk whose file system has no such rule the marker would protect nothing, so the rule is tried
 * once in a folder of our own in "Temporary Items": a file beside a marker must refuse to be deleted,
 * and must be deleted once the marker is gone. The same operation adds the paging-file limit
 * (paging_limit.h), so one answer serves both.
 *
 * Types and calls: as settings_files.h says, and the calls below.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_FOLDER_PROTECTION_H
#define COPLAND_FOLDER_PROTECTION_H

#include <stdint.h>

#include "settings_files.h"

extern OSErr FSpDelete(const FSSpec *spec);
extern OSErr FSpGetFInfo(const FSSpec *spec, void *fndrInfo);
extern OSErr FSpSetFInfo(const FSSpec *spec, const void *fndrInfo);
extern OSErr FSpDirCreate(const FSSpec *spec, int16_t scriptTag, int32_t *createdDirID);

/* FInfo (Files.h), 16 bytes: a file's type, creator, Finder flags and location. */
typedef struct {
    uint32_t type, creator;
    uint16_t flags;
    int16_t v, h, folder;
} PsInfo;

/* A refused call: the file system answers permErr (0xF500FFCA), and the File Manager gives a program
 * wrPermErr, -61 (measured on the pm7500, pm7100 and Beige G3, 2026-12-24). permErr, -54, is taken too. */
enum { kPsInvisible = 0x4000, kPsRootDir = 2, kPsPermErr = -54, kPsWrPermErr = -61 };
enum { kFpSystem, kFpApplications, kFpFolders };
/* a state the panel shows greyed: no rule in the file system, or no such folder */
enum { kPsUnavailable = -1 };

/* 1 if the spec is a marker of `type`. */
static inline int ps_marker_is(const FSSpec *spec, uint32_t type, PsInfo *info)
{
    return FSpGetFInfo(spec, info) == noErr && info->type == type && info->creator == FOURCC('k', 'r', 'n', 'l');
}

/* Makes (or takes) the invisible zero-length file and gives it the type and `h` as its location; 1 when it
 * is as asked. */
static inline int ps_marker_write(const FSSpec *spec, uint32_t type, int16_t h)
{
    PsInfo info;
    OSErr err = FSpCreate(spec, FOURCC('k', 'r', 'n', 'l'), type, 0);
    if ((err != noErr && err != dupFNErr) || FSpGetFInfo(spec, &info) != noErr)
        return 0;
    info.type = type;
    info.creator = FOURCC('k', 'r', 'n', 'l');
    info.flags |= kPsInvisible;
    info.v = 0;
    info.h = h;
    if (FSpSetFInfo(spec, &info) != noErr)
        return 0;
    return FlushVol(0, spec->vRefNum) == noErr;
}

/* The spec of a path below the blessed folder (root 0) or below the root of its volume (root 1). noErr or
 * fnfErr: the folders of the path are there and the spec can be used. */
static inline OSErr ps_spec(int root, const char *path, FSSpec *spec)
{
    int16_t vref;
    int32_t dir;
    OSErr err = FindFolder(kOnSystemDisk, FOURCC('m', 'a', 'c', 's'), 0, &vref, &dir);
    if (err != noErr)
        return err == fnfErr ? (OSErr)-1 : err;
    return FSMakeFSSpec(vref, root ? kPsRootDir : dir, (const uint8_t *)path, spec);
}

/* 1 if the file system refused to delete a file beside a marker and allowed it without the marker. */
static inline int fp_rule_is_there(void)
{
    static const char folder_name[] = "\x17" "Folder Protection Probe";
    static const char marker_name[] = "\x24" ":Folder Protection Probe:(Protected)";
    static const char file_name[] = "\x1E" ":Folder Protection Probe:probe";
    FSSpec folder, marker, file;
    int16_t vref;
    int32_t dir, made;
    OSErr err;
    int refused = 0, freed = 0;
    if (FindFolder(kOnSystemDisk, FOURCC('t', 'e', 'm', 'p'), 1, &vref, &dir) != noErr)
        return 0;
    err = FSMakeFSSpec(vref, dir, (const uint8_t *)folder_name, &folder);
    if (err == fnfErr)
        err = FSpDirCreate(&folder, 0, &made);
    if (err != noErr)
        return 0;
    err = FSMakeFSSpec(vref, dir, (const uint8_t *)marker_name, &marker);
    if (err != noErr && err != fnfErr)
        return 0;
    err = FSMakeFSSpec(vref, dir, (const uint8_t *)file_name, &file);
    if (err != noErr && err != fnfErr)
        return 0;
    (void)FSpDelete(&marker); /* what an earlier try may have left */
    err = FSpCreate(&file, FOURCC('k', 'r', 'n', 'l'), FOURCC('p', 'r', 'o', 'b'), 0);
    if ((err == noErr || err == dupFNErr) && ps_marker_write(&marker, FOURCC('p', 'r', 'o', 't'), 0)) {
        err = FSpDelete(&file);
        refused = err == kPsWrPermErr || err == kPsPermErr;
    }
    (void)FSpDelete(&marker);
    if (refused)
        freed = FSpDelete(&file) == noErr;
    else
        (void)FSpDelete(&file);
    (void)FSpDelete(&folder);
    (void)FlushVol(0, vref);
    return refused && freed;
}

static inline OSErr fp_spec(int which, FSSpec *spec)
{
    static const char system_marker[] = "\x0B" "(Protected)";
    static const char applications_marker[] = "\x22" ":Mac OS 8 Applications:(Protected)";
    return ps_spec(which == kFpApplications, which == kFpSystem ? system_marker : applications_marker, spec);
}

/* 0 or 1, the box of folder `which`; kPsUnavailable without the rule (`rule` 0) or without the folder. */
static inline int fp_state(int which, int rule)
{
    FSSpec spec;
    PsInfo info;
    OSErr err;
    if (!rule)
        return kPsUnavailable;
    err = fp_spec(which, &spec);
    if (err != noErr && err != fnfErr)
        return kPsUnavailable;
    return err == noErr && ps_marker_is(&spec, FOURCC('p', 'r', 'o', 't'), &info);
}

/* Asks for the box to be `on`; what became of it is read with fp_state. */
static inline void fp_set(int which, int on)
{
    FSSpec spec;
    OSErr err = fp_spec(which, &spec);
    if (err != noErr && err != fnfErr)
        return;
    if (on) {
        if (!ps_marker_write(&spec, FOURCC('p', 'r', 'o', 't'), 0))
            (void)FSpDelete(&spec); /* no half-made marker */
    } else if (err == noErr && FSpDelete(&spec) == noErr) {
        (void)FlushVol(0, spec.vRefNum);
    }
}

#endif /* COPLAND_FOLDER_PROTECTION_H */
