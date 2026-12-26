/* ---------------------------------------------------------------------------------------------------
 * documents_folder.h: the setting "open and save dialogs start in the Documents folder".
 *
 * The setting is the file "Documents Folder On" in the Preferences folder (its presence, not its content:
 * Navigation, which reads it, imports no call that reads a file). The folder is "Documents" at the top of
 * the start disk; it is made here when the setting is turned on, and by Navigation when it is missing
 * later (goldenpatch op navigation_documents_folder).
 *
 * General Controls calls documents_folder_is_on() and documents_folder_set().
 *
 * Types and calls: as settings_files.h says.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_DOCUMENTS_FOLDER_H
#define COPLAND_DOCUMENTS_FOLDER_H

#include <stdint.h>

#include "settings_files.h"

/* goldenpatch writes the same two names into Navigation */
#define DOCUMENTS_MARKER_NAME "\x13" "Documents Folder On"
#define DOCUMENTS_FOLDER_NAME "\x09" "Documents"

enum { kRootFolderID = 2 };

extern OSErr FSpDelete(const FSSpec *spec);
/* Finder information, 16 bytes; the call succeeds for a file and not for a folder. */
extern OSErr FSpGetFInfo(const FSSpec *spec, void *fndrInfo);
extern OSErr FSpDirCreate(const FSSpec *spec, int16_t scriptTag, int32_t *createdDirID);

/* 1 if a file, which cannot serve as the folder, has the folder's name. */
static inline int documents_folder_is_a_file(const FSSpec *spec)
{
    uint32_t info[4];
    return FSpGetFInfo(spec, info) == noErr;
}

static inline int documents_folder_is_on(void)
{
    FSSpec spec;
    int16_t vref;
    int32_t dir;
    if (sf_spec(DOCUMENTS_MARKER_NAME, &spec, 0) != noErr)
        return 0;
    if (FindFolder(kOnSystemDisk, FOURCC('p', 'r', 'e', 'f'), 0, &vref, &dir) == noErr &&
        FSMakeFSSpec(vref, kRootFolderID, (const uint8_t *)DOCUMENTS_FOLDER_NAME, &spec) == noErr &&
        documents_folder_is_a_file(&spec))
        return 0;
    return 1;
}

/* The folder on the start disk, made when nothing of that name is there; 1 if the folder is there
 * afterwards. */
static inline int documents_folder_make(void)
{
    FSSpec spec;
    int16_t vref;
    int32_t dir, made;
    OSErr err;
    if (FindFolder(kOnSystemDisk, FOURCC('p', 'r', 'e', 'f'), 0, &vref, &dir) != noErr)
        return 0;
    err = FSMakeFSSpec(vref, kRootFolderID, (const uint8_t *)DOCUMENTS_FOLDER_NAME, &spec);
    if (err == noErr)
        return !documents_folder_is_a_file(&spec);
    return err == fnfErr && FSpDirCreate(&spec, 0, &made) == noErr;
}

/* 1 when the setting is as asked. */
static inline int documents_folder_set(int on)
{
    FSSpec spec;
    OSErr err;
    if (on) {
        if (!documents_folder_make() || sf_make(DOCUMENTS_MARKER_NAME, &spec) != noErr)
            return 0;
    } else {
        err = sf_spec(DOCUMENTS_MARKER_NAME, &spec, 0);
        if (err == fnfErr)
            return 1;
        if (err != noErr || FSpDelete(&spec) != noErr)
            return 0;
    }
    return FlushVol(0, spec.vRefNum) == noErr;
}

#endif /* COPLAND_DOCUMENTS_FOLDER_H */
