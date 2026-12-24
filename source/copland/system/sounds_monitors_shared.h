/* ---------------------------------------------------------------------------------------------------
 * sounds_monitors_shared.h: what "Sounds & Monitors" shares with "Control Panels Startup": the volume
 * numbers, the preferences text and, with SM_SHARED_SOUND defined, the sound output calls that set the
 * level and "Mute" (the includer has g_family_set and g_family_get before it).
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_SOUNDS_MONITORS_SHARED_H
#define COPLAND_SOUNDS_MONITORS_SHARED_H

#include "panel_kit.h"

#ifndef SM_FN
#define SM_FN
#endif

enum { kFullLevel = 256, kPercentMax = 100, kBalanceMiddle = 50, kBalanceSnap = 4 };
enum { kPageMonitor = 0, kPageSound = 1, kPageAlerts = 2, kPages = 3 };
enum { kShowRecommended = 0, kShowAll = 1 };

PK_FN int sm_clamp_percent(int v)
{
    return v < 0 ? 0 : v > kPercentMax ? kPercentMax : v;
}

/* Volumes: a slider runs 0..100, a channel's level 0..256, and the Sound Manager takes both channels in
 * one long with the right one in the high word. The balance slider runs 0..100 with 50 in the middle: at
 * volume v and balance b the quieter side is v * (100 - 2*|b - 50|) / 100. */
SM_FN int sm_percent_from_level(uint32_t level)
{
    return sm_clamp_percent((int)((level * kPercentMax + kFullLevel / 2) / kFullLevel));
}

SM_FN uint32_t sm_level_from_percent(int percent)
{
    return (uint32_t)sm_clamp_percent(percent) * kFullLevel / kPercentMax;
}

SM_FN uint32_t sm_volume_pack(int percent, int balance)
{
    uint32_t level = sm_level_from_percent(percent), left = level, right = level;
    int b = (sm_clamp_percent(balance) - kBalanceMiddle) * 2; /* -100 (left only) .. 100 (right only) */
    if (b > 0)
        left = level * (uint32_t)(kPercentMax - b) / kPercentMax;
    else
        right = level * (uint32_t)(kPercentMax + b) / kPercentMax;
    return (right << 16) | left;
}

/* The slider positions for a volume read from the system. In silence the balance is unknown: kept. */
SM_FN void sm_volume_unpack(uint32_t volume, int *percent, int *balance)
{
    uint32_t right = volume >> 16, left = volume & 0xFFFFu, loud = left > right ? left : right;
    *percent = sm_percent_from_level(loud);
    if (!loud)
        return;
    int quiet = (int)(((left > right ? right : left) * kPercentMax + loud / 2) / loud); /* 0..100 */
    int off = (kPercentMax - quiet + 1) / 2;
    *balance = left > right ? kBalanceMiddle - off : kBalanceMiddle + off;
}

#endif /* COPLAND_SOUNDS_MONITORS_SHARED_H */

#if defined(SM_SHARED_PREFS) && !defined(COPLAND_SOUNDS_MONITORS_PREFS_H)
#define COPLAND_SOUNDS_MONITORS_PREFS_H

typedef struct {
    int page, show;
    int main, balance, mute, alert; /* -1 = never chosen */
    int depth;                      /* the colour depth before Grays or Black & White */
    int bw;                         /* 1: Black & White by colour table, for the start-up program */
    int rate;                       /* the output rate in kHz, 22 or 44 */
} SMPrefs;

SM_FN void sm_prefs_parse(const char *buf, int n, SMPrefs *p)
{
    static const char *const key[9] = {"page=", "show=", "main=", "balance=", "mute=", "alert=", "depth=", "bw=",
                                       "rate="};
    static const uint8_t most[9] = {kPages - 1, kShowAll, kPercentMax, kPercentMax, 1, kPercentMax, 32, 1, 44};
    int *const field[9] = {&p->page, &p->show,  &p->main, &p->balance, &p->mute,
                           &p->alert, &p->depth, &p->bw,   &p->rate};
    p->page = kPageMonitor;
    p->show = kShowRecommended;
    p->main = p->balance = p->mute = p->alert = p->depth = p->bw = p->rate = -1;
    for (int i = 0; i < n; i++) {
        if (i && buf[i - 1] != '\r' && buf[i - 1] != '\n')
            continue;
        for (int k = 0; k < 9; k++) {
            int value = pk_line_number(buf, n, i, key[k], 1000);
            if (value >= 0 && value <= most[k])
                *field[k] = value;
        }
    }
}

#endif /* COPLAND_SOUNDS_MONITORS_PREFS_H */

#if defined(SM_SHARED_SOUND) && !defined(COPLAND_SOUNDS_MONITORS_SOUND_H)
#define COPLAND_SOUNDS_MONITORS_SOUND_H

/* ---- the sound output: every level, mute and rate goes through these functions ----------------------
 * D11E4's Sound Manager keeps the main volume in the open output component only and has no mute at all. A
 * system with the sound family's own calls (SoundFamilyGetOutputInfo / SoundFamilySetOutputInfo, library
 * "SoundFPI") keeps both for every program and hands them to the hardware. */
#define SELECTOR_VOLUME FOURCC('h', 'v', 'o', 'l')
#define SELECTOR_MUTE FOURCC('h', 'm', 'u', 't')
#define SELECTOR_RATE FOURCC('s', 'r', 'a', 't')
/* SoundFamilySetOutputInfo only: sets the chip's rate, and fails where the sound driver cannot (the Power Mac
 * 7100's takes 'srat' and leaves the chip as it is). */
#define SELECTOR_CHIP_RATE FOURCC('c', 'r', 'a', 't')
#define RATE_44K 0xAC440000u
#define RATE_22K 0x56220000u
enum { kFamilyProcInfo = 0x3F1 }; /* C convention: long f(long, long) */

PK_FN UniversalProcPtr snd_symbol(uint32_t library, const uint8_t *name)
{
    void *address = 0;
    uint8_t class_ = 0;
    if (FindSymbol(library, name, &address, &class_) != noErr || !address)
        return 0;
    return NewRoutineDescriptor(address, kFamilyProcInfo, 1 /* PowerPC */);
}

PK_FN void snd_open(void)
{
    uint32_t library = 0;
    void *main_address = 0;
    uint8_t error_name[256];
    if (GetSharedLibrary((const uint8_t *)"\x08" "SoundFPI", FOURCC('p', 'w', 'p', 'c'), 1 /* load */, &library,
                         &main_address, error_name) != noErr)
        return;
    g_family_set = snd_symbol(library, (const uint8_t *)"\x18" "SoundFamilySetOutputInfo");
    g_family_get = snd_symbol(library, (const uint8_t *)"\x18" "SoundFamilyGetOutputInfo");
}

PK_FN int snd_family(void)
{
    return g_family_set && g_family_get;
}

/* Both channels, the right one in the high word. */
PK_FN uint32_t snd_level(void)
{
    uint32_t v = 0;
    if (snd_family() && CallUniversalProc(g_family_get, kFamilyProcInfo, SELECTOR_VOLUME, &v) == 0)
        return v;
    return GetDefaultOutputVolume(&v) == noErr ? v : 0;
}

PK_FN void snd_set_level(uint32_t volume)
{
    (void)SetDefaultOutputVolume(volume); /* the Sound Manager's own idea of it */
    if (snd_family())
        (void)CallUniversalProc(g_family_set, kFamilyProcInfo, SELECTOR_VOLUME, volume);
}

/* silent: the level just read is zero. Without the family's calls that is what "muted" is. */
PK_FN int snd_muted(int silent)
{
    uint32_t v = 0;
    if (snd_family() && CallUniversalProc(g_family_get, kFamilyProcInfo, SELECTOR_MUTE, &v) == 0)
        return v != 0;
    return silent;
}

/* 1 if the chip takes this rate. Asking with the rate it has changes nothing. */
PK_FN int snd_chip_rate(uint32_t rate)
{
    return snd_family() && CallUniversalProc(g_family_set, kFamilyProcInfo, SELECTOR_CHIP_RATE, rate) == 0;
}

/* restore: the level to go back to where mute is volume zero. */
PK_FN void snd_set_mute(int on, uint32_t restore)
{
    if (snd_family())
        (void)CallUniversalProc(g_family_set, kFamilyProcInfo, SELECTOR_MUTE, (uint32_t)on);
    else
        snd_set_level(on ? 0u : restore);
}

#endif /* COPLAND_SOUNDS_MONITORS_SOUND_H */
