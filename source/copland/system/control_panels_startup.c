/* ---------------------------------------------------------------------------------------------------
 * "Control Panels Startup": the one start-up program of the project's control panels, a background program
 * in "Mac OS Folder:Extensions" (type 'appe'). It sets again what the system does not keep over a restart,
 * from the panels' preferences files, and then ends:
 *  1. Black & White on a display without a 1-bit mode ("bw=1" of "Sounds & Monitors Preferences", and only
 *     when the display is at 256 grays: D11E4 keeps depth and grays or colours, but not a colour table);
 *  2. main volume, balance, mute and the output rate ("main=", "balance=", "mute=", "rate=" of the same file),
 *     only for keys that are there, through the calls the panel uses;
 *  3. the three Energy times, through our Power library: the starting times (screen 15 minutes, disk 30
 *     minutes, sleep never), each replaced by its line of "Energy Preferences".
 *  4. double-click time and caret time ("Mouse Preferences", "General Controls Preferences").
 *  5. the theme in use ("Appearance Panel Preferences")
 * It also keeps the session's state (shutdown_state.h) and, when the setting is on and the last session did
 * not end with Shut Down or Restart, starts "Shut Down Warning" once.
 *  6. mouse tracking, key repeat and Easy Access ("Mouse Preferences", "Keyboard Preferences", "Easy
 *     Access Preferences"), through our InputDevices library; KeyThresh and KeyRepThresh then say the
 *     delay and the rate in effect, also with no file, for programs that read them.
 *  7. the RAM disk ("ramdisk=1" and "ramsize=N" megabytes in "Memory Preferences"), through our library
 *     "RAMDisk"; its contents do not outlive the restart, so it starts empty.
 * For 1 and 2 a missing file or key means that nothing is done; without a library that part is left out. It
 * never sounds or shows an error.
 *
 * A theme on trial ("Appearance Preferences", TM-2) is confirmed once the desktop works: the Finder, the same
 * program, answers two pings (finder_watch.h). It is tried for 30 s before these settings and, if need be, for
 * 150 s after them. Without an answer the start stays unconfirmed: the next one takes the default theme.
 * The first watch is before the settings so that a fault in a settings step does not count against the theme.
 * For this the program takes high-level events (its SIZE resource).
 *
 * It always waits for the desktop before anything else, also with nothing to do:
 *  - a display change while the system was still starting left the Power Mac 7500 on a gray screen with
 *    no desktop (SetDepth, emulator run 20261222_203209_c75_2_pm7500);
 *  - a background program that ends at once during the start crashes the Finder on the G3 and the Power
 *    Mac 7100: see F-55.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

#define PK_FN static inline
#define SM_FN static inline
#include "display_bw.h"
#define PANEL_KIT_TOOLBOX
#include "energy_settings.h"
#define ENERGY_POWER
#include "energy_settings.h"
#include "sounds_monitors_shared.h"
#define SM_SHARED_PREFS
#include "sounds_monitors_shared.h"

typedef struct {
    uint32_t hi, lo;
} ProcessSerialNumber;

/* ProcessInfoRec, 60 bytes: length 0, name 4, ..., signature 20 (as in debugger_switch.c). */
typedef struct {
    uint32_t length;
    uint8_t *name;
    uint32_t rest[13];
} ProcessInfoRec;

enum { kWaitMostSeconds = 180, kSettleSeconds = 5, kConfirmFirstTicks = 30 * 60, kConfirmLastTicks = 150 * 60,
       kPowerPCCode = 1 };

extern OSErr GetNextProcess(ProcessSerialNumber *psn);
extern OSErr GetProcessInformation(const ProcessSerialNumber *psn, ProcessInfoRec *info);
extern void *DMGetFirstScreenDevice(Boolean activeOnly);
extern OSErr GetDefaultOutputVolume(uint32_t *level);
extern OSErr SetDefaultOutputVolume(uint32_t level);
extern OSErr SetSoundOutputInfo(void *device, uint32_t selector, const void *info);

static UniversalProcPtr g_family_set, g_family_get; /* 0 where SoundFPI has no such calls */

#define SM_SHARED_SOUND
#include "sounds_monitors_shared.h"
#include "appearance_theme_files.h"

#define FOUR(a, b, c, d) FOURCC(a, b, c, d)
#define FP_SIGNATURE(info) ((info).rest[3])
#define FP_KEEPS_EARLIER_PINGS /* for finder_watch.h */
#include "finder_ping.h"
#include "finder_watch.h"

/* elf2pef gives a function's address through a data word only (a TVector). */
static const ReplyProc volatile reply_proc = ping_reply;

/* The bytes of a preferences file in the Preferences folder, at most 128; 0 without one. */
static int32_t load(const char *name, char *out)
{
    FSSpec spec;
    int16_t vref, ref;
    int32_t dir, n = 0;
    char buf[128];
    if (FindFolder(kOnSystemDisk, FOURCC('p', 'r', 'e', 'f'), 0, &vref, &dir) != noErr)
        return 0;
    PK_PREFS_READ(FSMakeFSSpec(vref, dir, (const uint8_t *)name, &spec), spec, ref, buf, n);
    for (volatile int32_t i = 0; i < n; i++) /* volatile: keep GCC from calling memcpy */
        out[i] = buf[i];
    return n;
}

static void sleep_seconds(int seconds)
{
    EventRecord ev;
    for (int i = 0; i < seconds; i++)
        (void)WaitNextEvent(0, &ev, 60, 0); /* null events only */
}

static int finder_runs(void)
{
    ProcessSerialNumber psn = {0, 0};
    while (GetNextProcess(&psn) == 0) {
        ProcessInfoRec info;
        info.length = 60;
        info.name = 0;
        for (volatile int i = 0; i < 13; i++)
            info.rest[i] = 0;
        if (GetProcessInformation(&psn, &info) == 0 && info.rest[3] == 0x4D414353u /* 'MACS' */)
            return 1;
    }
    return 0;
}

/* Black & White and the sound output, from the panel's preferences. */
static void sounds_and_monitors(void)
{
    char buf[128];
    int32_t n = load(DBW_PREFS_NAME, buf);
    SMPrefs prefs;
    sm_prefs_parse(buf, (int)n, &prefs);
    if (prefs.bw == 1) {
        void *gd = DMGetFirstScreenDevice(1);
        if (gd && dbw_bits(gd) == 8 && !dbw_colour(gd) && !dbw_is_on(gd))
            dbw_set_two(gd);
    }
    if (prefs.main < 0 && prefs.balance < 0 && prefs.mute < 0 && prefs.rate < 0)
        return;
    snd_open();
    if (prefs.rate == 44 || prefs.rate == 22) {
        uint32_t rate = prefs.rate == 44 ? RATE_44K : RATE_22K;
        if (snd_chip_rate(rate)) /* never on a driver that cannot: the Sound Manager stops in the debugger */
            (void)SetSoundOutputInfo(0, SELECTOR_RATE, (const void *)(uintptr_t)rate);
    }
    if (prefs.main < 0 && prefs.balance < 0 && prefs.mute < 0)
        return;
    /* what the preferences do not say stays as it is */
    int percent = kPercentMax, balance = kBalanceMiddle;
    sm_volume_unpack(snd_level(), &percent, &balance);
    uint32_t volume = sm_volume_pack(prefs.main >= 0 ? prefs.main : percent,
                                     prefs.balance >= 0 ? prefs.balance : balance);
    if (prefs.main >= 0 || prefs.balance >= 0)
        snd_set_level(volume);
    if (prefs.mute == 1 || (prefs.mute == 0 && snd_family()))
        snd_set_mute(prefs.mute, volume);
}

static void energy(void)
{
    char buf[128];
    int32_t n = load(EN_PREFS_NAME, buf);
    EnTimes t;
    EnPower power;
    en_start_times(buf, (int)n, &t);
    if (!en_power_open(&power))
        return;
    en_write(&power, &t, (1 << kEnTimes) - 1); /* all three; no file is written here */
}

/* "Mouse" and "General Controls": read with the panels' own parsers. */
#include "mouse_panel_logic.h"
#include "general_controls_logic.h"

extern void LMSetDoubleTime(uint32_t value);
extern void LMSetCaretTime(uint32_t value);

/* Double-click time and caret time: each only where its file has an allowed value. */
static void mouse_and_general_controls(void)
{
    char buf[128];
    int32_t n = load(MP_PREFS_NAME, buf);
    int32_t ticks = mp_prefs_parse(buf, (int)n);
    if (ticks >= 0)
        LMSetDoubleTime((uint32_t)ticks);
    n = load(GC_PREFS_NAME, buf);
    ticks = gc_prefs_parse(buf, (int)n);
    if (ticks >= 0)
        LMSetCaretTime((uint32_t)ticks);
}

/* "Mouse", "Keyboard" and "Easy Access": the input settings, for the InputDevices library. */
#include "input_prefs.h"

extern int32_t InputDevGetSettings(InputSettings *out);
extern int32_t InputDevSetSettings(const InputSettings *in);
extern void LMSetKeyThresh(int16_t value);
extern void LMSetKeyRepThresh(int16_t value);

static void input_settings(void)
{
    char buf[128];
    InputSettings s;
    int any;
    if (InputDevGetSettings(&s) != 0)
        return;
    int32_t n = load(MP_PREFS_NAME, buf);
    any = ip_apply_mouse(buf, (int)n, &s);
    n = load(IP_KEYBOARD_PREFS_NAME, buf);
    any |= ip_apply_keyboard(buf, (int)n, &s);
    n = load(IP_EASY_PREFS_NAME, buf);
    any |= ip_apply_easy(buf, (int)n, &s);
    int plan = ip_startup_plan(any, &s);
    if ((plan & kIpSetLibrary) && InputDevSetSettings(&s) != 0)
        return;
    if (plan & kIpSetKeys) {
        LMSetKeyThresh((int16_t)s.repeatDelay);
        LMSetKeyRepThresh((int16_t)s.repeatRate);
    }
}

/* "Appearance": records the theme that the system started with, for the panel to read. */
static void theme_in_use(void)
{
    ap_record_start();
}

#include "shutdown_state.h"

/* LaunchParamBlockRec (Processes.h). All members lie at their natural places (launchAppSpec at 16). */
typedef struct {
    uint32_t reserved1;
    uint16_t reserved2, launchBlockID;
    uint32_t launchEPBLength;
    uint16_t launchFileFlags, launchControlFlags;
    FSSpec *launchAppSpec;
    uint32_t launchProcessSN[2];
    uint32_t launchPreferredSize, launchMinimumSize, launchAvailableSize;
    void *launchAppParameters;
} LaunchParamBlockRec;
extern OSErr LaunchApplication(LaunchParamBlockRec *launchParams);

enum { kExtendedBlock = 0x4C43 /* 'LC' */, kLaunchContinue = 0x4000, kLaunchNoFileFlags = 0x0800 };

/* "Shut Down Warning" in the system folder shows the message and quits when the user has read it. */
static void start_warning(void)
{
    static LaunchParamBlockRec block; /* zero, without a memset */
    FSSpec spec;
    int16_t vref;
    int32_t dir;
    if (FindFolder(kOnSystemDisk, FOURCC('m', 'a', 'c', 's'), 0, &vref, &dir) != noErr ||
        FSMakeFSSpec(vref, dir, (const uint8_t *)"\x11" "Shut Down Warning", &spec) != noErr)
        return;
    block.launchBlockID = kExtendedBlock;
    block.launchEPBLength = 32;
    block.launchControlFlags = kLaunchContinue | kLaunchNoFileFlags;
    block.launchAppSpec = &spec;
    (void)LaunchApplication(&block);
}

/* "Memory": the RAM disk, only when its file asks for one; without the library nothing happens. */
#define RD_PREFS_NAME "\x12" "Memory Preferences"
static void ram_disk(void)
{
    char buf[128];
    int32_t n = load(RD_PREFS_NAME, buf), mb;
    uint32_t library = 0;
    void *main_address = 0, *address = 0;
    uint8_t class_ = 0, error[256];
    UniversalProcPtr create;

    if (sp_prefs_value(buf, (int)n, "ramdisk") != 1)
        return;
    mb = sp_prefs_value(buf, (int)n, "ramsize");
    if (mb < 1)
        return;
    if (GetSharedLibrary((const uint8_t *)"\x07" "RAMDisk", FOURCC('p', 'w', 'p', 'c'), 1 /* load */, &library,
                         &main_address, error) != noErr ||
        FindSymbol(library, (const uint8_t *)"\x08" "RDCreate", &address, &class_) != noErr || !address)
        return;
    create = NewRoutineDescriptor(address, 0xF1 /* long f(long), C */, 1 /* PowerPC */);
    if (create)
        (void)CallUniversalProc(create, 0xF1, (uint32_t)mb);
}

void ControlPanelsStartupMain(void)
{
    for (int i = 0; !finder_runs(); i++) {
        if (i >= kWaitMostSeconds)
            return;
        sleep_seconds(1);
    }
    int unclean = shutdown_session_begin(); /* first, so that a power loss from here on is noticed */
    sleep_seconds(kSettleSeconds); /* the desktop is drawn just after the Finder appears */
    /* a theme on trial: confirmed only on the Finder's answer; with no way to hear it, never */
    static FinderWatch watch;
    void *handler = 0;
    int trial = ap_trial_running();
    if (trial) {
        handler = NewRoutineDescriptor((void *)(uintptr_t)reply_proc, kUppAEHandler, kPowerPCCode);
        if (handler && AEInstallEventHandler(FOURCC('a', 'e', 'v', 't'), FOURCC('a', 'n', 's', 'r'), handler, 0, 0))
            handler = 0;
    }
    trial = handler != 0;
    if (trial && watch_finder(&watch, kConfirmFirstTicks)) {
        ap_confirm_start();
        trial = 0;
    }
    sounds_and_monitors();
    energy();
    mouse_and_general_controls();
    input_settings();
    theme_in_use();
    if (unclean && shutdown_warning_is_on())
        start_warning();
    ram_disk();
    if (trial && watch_finder(&watch, kConfirmLastTicks))
        ap_confirm_start();
    if (handler)
        (void)AERemoveEventHandler(FOURCC('a', 'e', 'v', 't'), FOURCC('a', 'n', 's', 'r'), handler, 0);
}
