/* ---------------------------------------------------------------------------------------------------
 * appearance_theme_files.h: reading the start-up theme and the record of the theme in use, writing
 * that record, and confirming a theme's start. Shared by "Appearance" and "Control Panels Startup".
 * The alias is followed with FollowFinderAlias, logon false: D11E4 then searches without mounting a volume
 * or showing a dialog.
 *
 * "Appearance Preferences" is the Appearance library's: resource 'sthm' 0, an alias of the theme file that
 * the system starts with; without it that is "Default Theme". An alias that does not resolve this way
 * leaves the theme unknown.
 *
 * The first long word of the alias (userType) counts a start on trial (TM-2; goldenpatch operation
 * appearance_startup_trial does the counting at a start): 0 chosen, 1 a start with this theme began and
 * has not been confirmed, 2 a start was not confirmed: the default is taken until the theme is chosen
 * again. Any other value is not a count (an alias written by something else may carry a creator code
 * there) and is read as 0.
 *
 * Included after the Toolbox types and calls of panel_kit.h. The host test declares a fake Toolbox
 * instead and defines AP_FAKE_TOOLBOX.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_APPEARANCE_THEME_FILES_H
#define COPLAND_APPEARANCE_THEME_FILES_H

#include "appearance_theme.h"

#ifndef AP_FAKE_TOOLBOX
/* Resource Manager and Alias Manager */
extern int16_t CurResFile(void);
extern void UseResFile(int16_t refNum);
extern int16_t ResError(void);
extern int16_t FSpOpenResFile(const FSSpec *spec, int8_t permission);
extern void CloseResFile(int16_t refNum);
extern Handle Get1Resource(uint32_t type, int16_t id);
extern OSErr FollowFinderAlias(const FSSpec *fromFile, Handle alias, Boolean logon, FSSpec *target,
                               Boolean *wasChanged);
extern int32_t GetHandleSize(Handle h);
extern void ChangedResource(Handle resource);
#endif

enum { kApThemeType = 0x7374686D /* 'sthm' */, kApThemeID = 0, kApResNotFound = -192, kApEofErr = -39 };

enum { kApTrialRunning = 1, kApTrialFailed = 2 };

/* The alias's count, 0 for one too short to hold it; big-endian as the Mac stores it. Compare it for
 * equality only: a value other than 1 or 2 is no count. */
static inline uint32_t ap_trial_count(Handle alias)
{
    if (GetHandleSize(alias) < 4)
        return 0;
    const uint8_t *p = (const uint8_t *)*alias;
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

/* Sets the count back to 0. */
static inline void ap_trial_clear(Handle alias)
{
    if (GetHandleSize(alias) < 4)
        return;
    volatile uint8_t *p = (volatile uint8_t *)*alias; /* volatile: keep GCC from calling memset */
    for (int i = 0; i < 4; i++)
        p[i] = 0;
}

/* What became of reading the start-up theme. */
enum { kApChoiceUnreadable, kApChoiceRead, kApChoiceUnresolved };

/* A file of the Preferences folder; create: of that folder. */
static inline OSErr ap_prefs_file(const uint8_t *name, FSSpec *spec, Boolean create)
{
    int16_t vref;
    int32_t dir;
    OSErr err = FindFolder(kOnSystemDisk, FOURCC('p', 'r', 'e', 'f'), create, &vref, &dir);
    if (err != noErr)
        return err == fnfErr ? (OSErr)-1 : err; /* no folder is not "no file" */
    return FSMakeFSSpec(vref, dir, name, spec);
}

/* The theme of the next start, into out (kSpNameBytes + 1): the default's name unless the alias
 * resolves, and for a theme whose start was not confirmed. */
static inline int ap_read_chosen(uint8_t *out)
{
    static FSSpec prefs, target;
    ap_theme_name(out, 0);
    OSErr err = ap_prefs_file((const uint8_t *)"\x16" "Appearance Preferences", &prefs, 0);
    if (err == fnfErr)
        return kApChoiceRead; /* no file: nothing is chosen */
    if (err != noErr)
        return kApChoiceUnreadable;
    int16_t saved = CurResFile();
    int16_t ref = FSpOpenResFile(&prefs, fsRdPerm);
    if (ref == -1)
        return kApChoiceUnreadable;
    UseResFile(ref);
    Handle alias = Get1Resource(kApThemeType, kApThemeID);
    Boolean changed = 0;
    int got = kApChoiceRead;
    if (!alias) {
        int16_t why = ResError();
        if (why != noErr && why != kApResNotFound)
            got = kApChoiceUnreadable;
    } else if (ap_trial_count(alias) == kApTrialFailed) {
        /* the default is what the start takes */
    } else if (FollowFinderAlias(0, alias, 0, &target, &changed) == noErr) {
        ap_theme_name(out, target.name);
    } else {
        got = kApChoiceUnresolved;
    }
    CloseResFile(ref);
    UseResFile(saved);
    return got;
}

/* Is a start on trial (the count 1)? 0 on any error. Read only. */
static inline int ap_trial_running(void)
{
    static FSSpec prefs;
    if (ap_prefs_file((const uint8_t *)"\x16" "Appearance Preferences", &prefs, 0) != noErr)
        return 0;
    int16_t saved = CurResFile();
    int16_t ref = FSpOpenResFile(&prefs, fsRdPerm);
    if (ref == -1)
        return 0;
    UseResFile(ref);
    Handle alias = Get1Resource(kApThemeType, kApThemeID);
    int running = alias && ap_trial_count(alias) == kApTrialRunning;
    CloseResFile(ref);
    UseResFile(saved);
    return running;
}

/* This start has come to the desktop: a theme on trial is confirmed. Only a 1 is set back. */
static inline void ap_confirm_start(void)
{
    static FSSpec prefs;
    if (ap_prefs_file((const uint8_t *)"\x16" "Appearance Preferences", &prefs, 0) != noErr)
        return;
    int16_t saved = CurResFile();
    int16_t ref = FSpOpenResFile(&prefs, fsRdWrPerm);
    if (ref == -1)
        return;
    UseResFile(ref);
    Handle alias = Get1Resource(kApThemeType, kApThemeID);
    int confirmed = alias && ap_trial_count(alias) == kApTrialRunning;
    if (confirmed) {
        ap_trial_clear(alias);
        ChangedResource(alias);
    }
    CloseResFile(ref);
    UseResFile(saved);
    if (confirmed)
        (void)FlushVol(0, prefs.vRefNum);
}

/* What became of reading the record. */
enum { kApRecordUnreadable, kApRecordRead, kApRecordBad /* missing or damaged */ };

/* The name of the theme in use into out (kSpNameBytes + 1), empty unless it was read. */
static inline int ap_read_record(uint8_t *out)
{
    static FSSpec spec;
    static char text[kApRecordBytes];
    int16_t ref;
    out[0] = 0;
    OSErr err = ap_prefs_file((const uint8_t *)"\x1C" "Appearance Panel Preferences", &spec, 0);
    if (err == fnfErr)
        return kApRecordBad;
    if (err != noErr || FSpOpenDF(&spec, fsRdPerm, &ref) != noErr)
        return kApRecordUnreadable;
    int32_t n = (int32_t)sizeof text;
    err = FSRead(ref, &n, text); /* a short file reports end of file and the bytes read */
    (void)FSClose(ref);
    if (err != noErr && err != kApEofErr)
        return kApRecordUnreadable;
    return ap_record_parse(text, (int)n, out) ? kApRecordRead : kApRecordBad;
}

/* At a start of the system: records the theme it started with. The file is written only if it does not
 * say so already. If the theme is unknown, a record that names one is emptied: it then says nothing. A
 * failure is left at that. */
static inline void ap_record_start(void)
{
    static FSSpec spec;
    static char text[kApRecordBytes];
    static uint8_t now[kSpNameBytes + 1], then[kSpNameBytes + 1];
    int16_t ref;
    int chosen = ap_read_chosen(now);
    if (chosen == kApChoiceUnreadable)
        return;
    int had = ap_read_record(then);
    if (had == kApRecordUnreadable)
        return;
    if (chosen == kApChoiceUnresolved) {
        if (had != kApRecordRead)
            return;
    } else if (had == kApRecordRead && sp_name_compare(now, then) == 0) {
        return;
    }
    OSErr err = ap_prefs_file((const uint8_t *)"\x1C" "Appearance Panel Preferences", &spec, 1);
    if (err != noErr && err != fnfErr)
        return;
    err = FSpCreate(&spec, FOURCC('t', 't', 'x', 't'), FOURCC('T', 'E', 'X', 'T'), 0);
    if ((err != noErr && err != dupFNErr) || FSpOpenDF(&spec, fsRdWrPerm, &ref) != noErr)
        return;
    int32_t n = chosen == kApChoiceRead ? ap_record_text(text, now) : 0;
    if (SetEOF(ref, 0) == noErr) /* a write cut short leaves a damaged record, which says nothing */
        if (n)
            (void)FSWrite(ref, &n, text);
    (void)FSClose(ref);
    (void)FlushVol(0, spec.vRefNum);
}

#endif /* COPLAND_APPEARANCE_THEME_FILES_H */
