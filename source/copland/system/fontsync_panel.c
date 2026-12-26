/* ---------------------------------------------------------------------------------------------------
 * FontSync -- a control panel that writes a profile of the fonts on the disk. The small version: the
 * panel and the profile file; there is no FontSync library, and nothing matches fonts yet.
 *
 * The check boxes say which parts of a font's description go into the profile; they are kept in "FontSync
 * Preferences". "Create Profile..." reads every file of the Fonts folder (fontsync_logic.h) and writes
 * "FontSync Profile" in the Preferences folder. A font file that cannot be read is counted and left out.
 *
 * An ordinary program kept in "Control Panels". The family of "Energy" (panel_kit.h,
 * small_panel_program.h).
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "panel_kit.h"
#include "fontsync_logic.h"
#include "small_panel_files.h"

extern void SysBeep(int16_t duration);
extern void *NewPtrClear(int32_t byteCount);
extern void DisposePtr(void *p);
extern OSErr FSpOpenRF(const FSSpec *spec, int8_t permission, int16_t *refNum);
extern OSErr GetEOF(int16_t refNum, int32_t *logEOF);
extern OSErr SetFPos(int16_t refNum, int16_t posMode, int32_t posOff);

#include "small_panel_program.h"

static const uint8_t kTitle[] = "\x08" "FontSync";
static const uint8_t kPrefsName[] = "\x14" "FontSync Preferences";
static const uint8_t kProfileName[] = "\x10" "FontSync Profile";
static const uint8_t kFontsFolder[] = "\x05" "Fonts";

static int g_options = kFsDefaults;
static int g_done = -1, g_skipped, g_failed; /* g_done -1: nothing to report */

static void read_prefs(void)
{
    char buf[kSpPrefsBytes];
    FSSpec spec;
    int16_t ref;
    int32_t n = 0;
    PK_PREFS_READ(sp_prefs_spec(kPrefsName, &spec, 0), spec, ref, buf, n);
    int value = sp_prefs_value(buf, (int)n, "match");
    if (value >= 0 && value < (1 << kFsBoxes))
        g_options = value;
}

static void write_prefs(void)
{
    char buf[32];
    int32_t n = sp_prefs_line(buf, 0, "match", g_options);
    sp_write_prefs(kPrefsName, buf, n);
}

/* ---- the fonts ---- */
static int fs_get(void *ctx, uint32_t at, uint8_t *out, uint32_t n)
{
    int16_t ref = *(int16_t *)ctx;
    int32_t count = (int32_t)n;
    return SetFPos(ref, 1 /* fsFromStart */, (int32_t)at) == noErr && FSRead(ref, &count, out) == noErr &&
           count == (int32_t)n;
}

/* The Folder Manager's Fonts folder, else "Fonts" in the system folder. */
static int fonts_folder(int16_t *volume, int32_t *folder)
{
    int32_t system;
    if (FindFolder(kOnSystemDisk, FOURCC('f', 'o', 'n', 't'), 0, volume, folder) == noErr)
        return 1;
    if (FindFolder(kOnSystemDisk, FOURCC('m', 'a', 'c', 's'), 0, volume, &system) != noErr)
        return 0;
    *folder = folder_in(*volume, system, kFontsFolder);
    return *folder != 0;
}

/* The families of one font file into the profile; 0 if the file could not be read. */
static int read_font(int16_t volume, int32_t folder, const uint8_t *name, FsFork *fork, uint8_t *profile,
                     int *len)
{
    static FSSpec spec;
    static FsRef family;
    int16_t ref;
    int32_t size = 0;
    int ok = 0;
    if (FSMakeFSSpec(volume, folder, name, &spec) != noErr || FSpOpenRF(&spec, fsRdPerm, &ref) != noErr)
        return 0;
    if (GetEOF(ref, &size) == noErr && size > 0 && fs_open(fork, &ref, (uint32_t)size)) {
        int n = fs_families(fork);
        ok = 1;
        for (int i = 0; i < n; i++)
            if (fs_family(fork, i, &family) && !fs_profile_add(profile, len, kFsProfileBytes, &family, g_options))
                ok = 0;
    }
    (void)FSClose(ref);
    return ok;
}

static int write_profile(const uint8_t *buf, int len)
{
    static FSSpec spec;
    int16_t ref;
    int32_t n = len;
    OSErr err = sp_prefs_spec(kProfileName, &spec, 1);
    if (err != noErr && err != fnfErr)
        return 0;
    err = FSpCreate(&spec, FOURCC('C', 'p', 'F', 'y'), FOURCC('p', 'r', 'e', 'f'), 0);
    if ((err != noErr && err != dupFNErr) || FSpOpenDF(&spec, fsRdWrPerm, &ref) != noErr)
        return 0;
    err = SetEOF(ref, 0);
    if (err == noErr)
        err = FSWrite(ref, &n, buf);
    OSErr shut = FSClose(ref);
    (void)FlushVol(0, spec.vRefNum);
    return err == noErr && shut == noErr;
}

static void create_profile(void)
{
    int16_t volume;
    int32_t folder;
    CInfoPB pb;
    uint8_t name[64];
    FsFork *fork = NewPtrClear((int32_t)sizeof(FsFork));
    uint8_t *profile = NewPtrClear(kFsProfileBytes);
    int len = 0;
    g_done = -1;
    g_skipped = 0;
    g_failed = 0;
    if (!fork || !profile || !fonts_folder(&volume, &folder)) {
        g_failed = 1;
    } else {
        len = fs_profile_start(profile, kFsProfileBytes, g_options);
        for (int i = 1; i <= 0x7FFF && folder_item(volume, folder, i, &pb, name); i++) {
            if ((pb.ioFlAttrib & kDirAttribute) || (finder_flags(&pb) & kFinderInvisible) || !pb.ioFlRLgLen)
                continue;
            if (!read_font(volume, folder, name, fork, profile, &len))
                g_skipped++;
        }
        if (write_profile(profile, len))
            g_done = rf_count(profile) - 1;
        else
            g_failed = 1;
    }
    if (fork)
        DisposePtr(fork);
    if (profile)
        DisposePtr(profile);
    if (g_failed)
        SysBeep(1);
}

/* ---- the window ---- */
static void check_box(int i, int pressed)
{
    int mid = kFyCheckTop + i * kFyCheckStep, top = mid - kSpMark / 2, left = kFyCheckLeft;
    sp_set(pressed ? 0x99 : 0xFF);
    sp_box(top, left, top + kSpMark, left + kSpMark);
    sp_set(0);
    sp_frame(top, left, top + kSpMark, left + kSpMark);
    if (g_options & (1 << i))
        for (int k = 2; k < kSpMark - 2; k++) {
            sp_box(top + k, left + k, top + k + 1, left + k + 2);
            sp_box(top + k, left + kSpMark - 2 - k, top + k + 1, left + kSpMark - k);
        }
    sp_face_ink();
    sp_text(left + 18, mid + 4, fs_box_title(i), 0);
}

static void button(int pressed)
{
    sp_set(pressed ? 0x77 : 0xFF);
    sp_box(kFyButtonTop + 1, kFyButtonLeft + 1, kFyButtonBottom - 1, kFyButtonRight - 1);
    sp_set(0);
    sp_round(kFyButtonTop, kFyButtonLeft, kFyButtonBottom, kFyButtonRight);
    sp_text((kFyButtonLeft + kFyButtonRight) / 2, kFyButtonTop + 13, "Create Profile\xC9", 1);
}

static void message(void)
{
    char words[64];
    int at = 0;
    if (g_failed) {
        sp_face_ink();
        sp_text(kSpWidth / 2, kFyMessageY, "The profile could not be created.", 1);
    } else if (g_done >= 0) {
        at = sm_put(words, at, "Profile created: ");
        at = sm_put_dec(words, at, (uint32_t)g_done);
        at = sm_put(words, at, g_done == 1 ? " font." : " fonts.");
        if (g_skipped) {
            at = sm_put(words, at, " Files not read: ");
            at = sm_put_dec(words, at, (uint32_t)g_skipped);
            at = sm_put(words, at, ".");
        }
        words[at] = 0;
        sp_face_ink();
        sp_text(kSpWidth / 2, kFyMessageY, words, 1);
    }
}

/* our own two letters on a sheet, drawn */
static void draw_header(void)
{
    sp_set(0xFF);
    sp_box(10, 14, 40, 42);
    sp_set(0);
    sp_frame(10, 14, 40, 42);
    sp_text(28, 30, "Aa", 1);
    sp_face_ink();
    sp_text(52, 27, "FontSync", 0);
    sp_ink();
    sp_box(43, 0, 44, kSpWidth);
    sp_set(0xFF);
    sp_box(44, 0, 45, kSpWidth);
}

static uint32_t sp_panel_state(void)
{
    return 0;
}

static void sp_panel_draw(void)
{
    draw_header();
    sp_group_box(58, 168, "Match Fonts By");
    for (int i = 0; i < kFsBoxes; i++)
        check_box(i, 0);
    button(0);
    message();
}

static void sp_panel_click(int h, int v)
{
    int box_hit = fs_hit_box(h, v);
    if (box_hit >= 0) {
        g_options ^= 1 << box_hit;
        g_done = -1;
        g_failed = 0;
        write_prefs();
        redraw(kFyHeight);
    } else if (fs_on_button(h, v)) {
        Point p;
        int inside = 1;
        button(1);
        while (StillDown()) {
            GetMouse(&p);
            int now = fs_on_button(p.h, p.v);
            if (now != inside) {
                inside = now;
                button(inside);
            }
        }
        button(0);
        if (inside) {
            create_profile();
            redraw(kFyHeight);
        }
    }
}

void FontSyncPanelMain(void)
{
    read_prefs();
    sp_run(kTitle, kFyHeight);
}
