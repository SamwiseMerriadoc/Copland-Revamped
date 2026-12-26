/* ---------------------------------------------------------------------------------------------------
 * control_strip_mac.h: the Toolbox side that the Control Strip library, the resident helper and the
 * modules share: the two preferences files and the folder of modules. Included once per program, on top
 * of the unchanged panel kit.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_CONTROL_STRIP_MAC_H
#define COPLAND_CONTROL_STRIP_MAC_H

#include <stdint.h>

#define PK_FN static inline
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "control_strip_logic.h"
#include "small_panel_files.h"

enum { kCsSystemFolder = 0x6D616373 }; /* 'macs' */

static OSErr cs_prefs_spec(const uint8_t *name, FSSpec *spec, Boolean create)
{
    PK_PREFS_SPEC(name, spec, create);
}

/* The bytes of a preferences file into buf (kCsPrefsBytes); their number, 0 without a file. */
static int cs_read_prefs_file(const uint8_t *name, char *buf)
{
    FSSpec spec;
    int16_t ref;
    int32_t n = 0;
    if (cs_prefs_spec(name, &spec, 0) == noErr && FSpOpenDF(&spec, fsRdPerm, &ref) == noErr) {
        int err;
        n = kCsPrefsBytes;
        err = FSRead(ref, &n, buf);
        if (err != noErr && err != -39) /* a short file ends with "end of file" */
            n = 0;
        (void)FSClose(ref);
    }
    return (int)n;
}

static void cs_load_prefs(CsPrefs *p)
{
    char buf[kCsPrefsBytes];
    int n = cs_read_prefs_file((const uint8_t *)CS_PREFS_NAME, buf);
    cs_prefs_parse(buf, n, p);
}

static OSErr cs_save_prefs(const CsPrefs *p)
{
    FSSpec spec;
    int16_t ref;
    char buf[kCsPrefsBytes];
    int32_t n = cs_prefs_format(p, buf);
    OSErr err = cs_prefs_spec((const uint8_t *)CS_PREFS_NAME, &spec, 1);
    if (err != noErr && err != fnfErr)
        return err;
    err = FSpCreate(&spec, FOURCC('t', 't', 'x', 't'), FOURCC('T', 'E', 'X', 'T'), 0);
    if (err != noErr && err != dupFNErr)
        return err;
    err = FSpOpenDF(&spec, fsRdWrPerm, &ref);
    if (err != noErr)
        return err;
    err = SetEOF(ref, 0);
    if (err == noErr)
        err = FSWrite(ref, &n, buf);
    (void)FSClose(ref);
    (void)FlushVol(0, spec.vRefNum);
    return err;
}

/* Writes only "collapsed": what a program has set meanwhile (hot key, font) stays. */
static inline OSErr cs_save_collapsed(int collapsed)
{
    CsPrefs p;
    cs_load_prefs(&p);
    p.collapsed = collapsed != 0;
    return cs_save_prefs(&p);
}

/* The folder "Control Strip Modules" of the system folder: its volume and ID, or 0. */
static int32_t cs_modules_folder(int16_t *vref)
{
    int32_t system;
    if (FindFolder(kOnSystemDisk, kCsSystemFolder, 0, vref, &system) != noErr)
        return 0;
    return folder_in(*vref, system, (const uint8_t *)CS_MODULES_FOLDER);
}

#endif /* COPLAND_CONTROL_STRIP_MAC_H */
