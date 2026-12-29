/* ---------------------------------------------------------------------------------------------------
 * appearance_panel_store.h: the files "Appearance" reads, and the one it writes: the start-up theme
 * (appearance_theme_files.h). The record of the theme in use it only reads.
 *
 * The includer declares the Toolbox types and calls used here and in appearance_theme_files.h, and defines
 * before:
 *   ap_locked(spec)    1 if that file is locked
 * The program uses the Toolbox; the host test puts a fake one in its place.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_APPEARANCE_PANEL_STORE_H
#define COPLAND_APPEARANCE_PANEL_STORE_H

#include "appearance_panel_logic.h"
#include "appearance_theme_files.h"

/* Writes the theme `name`, a file of the folder `folder`, down as the one to start with; 0 if the file
 * then says so. */
static int ap_write_chosen(int16_t volume, int32_t folder, const uint8_t *name)
{
    static FSSpec prefs, theme;
    static uint8_t check[kSpNameBytes + 1];
    Handle alias = 0;
    int failed = 0;
    if (!ap_is_default(name)) { /* made first: without an alias nothing is touched */
        if (FSMakeFSSpec(volume, folder, name, &theme) != noErr || NewAliasMinimal(&theme, &alias) != noErr ||
            !alias)
            return 1;
        ap_trial_clear(alias); /* chosen: no start is on trial */
    }
    OSErr err = ap_prefs_file((const uint8_t *)"\x16" "Appearance Preferences", &prefs, 1);
    if (err == fnfErr) {
        FSpCreateResFile(&prefs, FOURCC('a', 'p', 'r', 'm'), FOURCC('p', 'r', 'e', 'f'), 0 /* smSystemScript */);
        err = ResError();
    }
    int16_t saved = CurResFile();
    int16_t ref = err == noErr ? FSpOpenResFile(&prefs, fsRdWrPerm) : (int16_t)-1;
    if (ref == -1 && err == noErr && ResError() == kApEofErr) { /* there, but with no resource map */
        FSpCreateResFile(&prefs, FOURCC('a', 'p', 'r', 'm'), FOURCC('p', 'r', 'e', 'f'), 0);
        if (ResError() == noErr)
            ref = FSpOpenResFile(&prefs, fsRdWrPerm);
    }
    if (ref == -1) {
        if (alias)
            DisposeHandle(alias);
        return 1;
    }
    UseResFile(ref);
    Handle old = Get1Resource(kApThemeType, kApThemeID);
    if (old && alias) {
        /* changed in place: the stored choice is never removed before the new one is in its resource */
        int32_t n = GetHandleSize(alias);
        SetHandleSize(old, n);
        if (GetHandleSize(old) == n) {
            for (int32_t i = 0; i < n; i++)
                (*old)[i] = (*alias)[i];
            ChangedResource(old);
            if (ResError() != noErr)
                failed = 1;
        } else {
            failed = 1;
        }
        DisposeHandle(alias);
    } else if (old) {
        RemoveResource(old);
        if (ResError() == noErr)
            DisposeHandle(old);
        else
            failed = 1;
    } else if (alias) {
        AddResource(alias, kApThemeType, kApThemeID, (const uint8_t *)"");
        if (ResError() != noErr) {
            DisposeHandle(alias);
            failed = 1;
        }
    }
    CloseResFile(ref);
    if (ResError() != noErr)
        failed = 1;
    UseResFile(saved);
    (void)FlushVol(0, prefs.vRefNum);
    /* a locked file may take the calls and keep its contents: read it back */
    if (!failed && (ap_read_chosen(check) != kApChoiceRead || sp_name_compare(check, name) != 0))
        failed = 1;
    return failed;
}

/* The theme in use into out (kSpNameBytes + 1), when the program starts; empty: not known. A locked record
 * cannot have been written anew at this start, and says nothing. */
static void ap_start_in_use(uint8_t *out)
{
    static FSSpec spec;
    out[0] = 0;
    if (ap_prefs_file((const uint8_t *)"\x1C" "Appearance Panel Preferences", &spec, 0) == noErr &&
        !ap_locked(&spec))
        (void)ap_read_record(out);
}

/* The same for every refresh: kept once a name was read, tried again while none was. The previous start's
 * record, read before Control Panels Startup has written this start's, is kept too: a known limit. */
static void ap_keep_in_use(uint8_t *out)
{
    if (out[0] == 0)
        ap_start_in_use(out);
}

#endif /* COPLAND_APPEARANCE_PANEL_STORE_H */
