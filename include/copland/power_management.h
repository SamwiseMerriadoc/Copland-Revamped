/*
 * power_management.h: what the Power library (power_library.c) and PowerServer (power_server.c) share:
 * the request message, its selectors, the settings and their limits, and the messages the server sends
 * to device families.
 *
 * Layouts, selector numbers 0..11 and result codes follow D11E4's library and server; public types and
 * flag values follow Power.h (DDK 0.4). Selectors from 0x100 and the settings are new.
 */
#ifndef COPLAND_POWER_MANAGEMENT_H
#define COPLAND_POWER_MANAGEMENT_H

#include <stdint.h>

typedef int32_t  PMStatus;
typedef uint32_t PMObjectID;

typedef struct PMRegRef {              /* NameRegistry RegEntryRef: 16 bytes */
    uint32_t word[4];
} PMRegRef;

enum {
    kPMNoErr        = 0,
    kPMUnimpErr     = -4,
    kPMQErr         = -1,              /* queue element not found */
    kPMNoPlatform   = -1,              /* no platform plug-in */
    kPMParamErr     = -50,
    kPMBadRefErr    = -666,            /* unknown reference, or no memory */
    kPMStateErr     = -9996,           /* state table does not describe the current state */
    kPMManagedErr   = -9998,           /* device already has a manager */
    kPMMonitoredErr = -9999,           /* device is already monitored */
    kPMNoDeviceErr  = -10000           /* device unknown to power management */
};

/* ---- library -> server ---------------------------------------------------------------------------- */

enum {                                  /* message types on the server's port */
    kPMTypeAPI        = 2,
    kPMTypeStateTable = 4               /* second message of selector kPMSelNewDeviceState */
};

enum {
    kPMSelMonitorUsage = 0,
    kPMSelStopMonitoring,
    kPMSelNotifyStateChange,
    kPMSelStopNotification,
    kPMSelManageDeviceState,
    kPMSelNewDeviceState,
    kPMSelStopManaging,
    kPMSelMakeUsable,
    kPMSelDisable,
    kPMSelEnable,
    kPMSelRestart,
    kPMSelEnterIdleState,
    kPMSelAppleCount,

    kPMSelGetSetting = 0x100,           /* u.value[0] = setting; 4-byte reply */
    kPMSelSetSetting,                   /* u.value[0] = setting, u.value[1] = value */
    kPMSelUserActivity,                 /* u.value[0] = activity kind; 4-byte reply, the time in ticks */
    kPMSelGetLastActivity               /* u.value[0] = activity kind; 4-byte reply, in ticks */
};

/* The selectors the server answers with a word of data when it succeeds; every other answer is a status
 * alone. A sender must give room for the word: the kernel refuses a longer reply and the sender waits for
 * ever. The server replies by this list and both host tests read it. */
#define PM_SELECTOR_HAS_DATA(s) \
    ((s) == kPMSelMonitorUsage || (s) == kPMSelNotifyStateChange || (s) == kPMSelManageDeviceState || \
     (s) == kPMSelGetSetting || (s) == kPMSelUserActivity || (s) == kPMSelGetLastActivity)

typedef struct PMAPIMessage {
    uint32_t selector;                  /* +0 */
    union {
        PMRegRef device;                /* +4: selectors 0, 2, 4, 7, 8, 9 */
        uint32_t value[4];              /* +4: everything else; value[0] is a reference for 1, 3, 5, 6 */
    } u;
    uint32_t object;                    /* +0x14: the client's admin message object */
    uint32_t refCon;                    /* +0x18 */
    uint32_t notifyFlags;               /* +0x1c */
    uint32_t reserved;                  /* +0x20: used by the server */
} PMAPIMessage;                         /* 0x24 bytes */

typedef char pm_assert_api_message[sizeof(PMAPIMessage) == 0x24 ? 1 : -1];

/* ---- settings (times in seconds, 0 = off; all start at 0 and the idle kind at sleep) -------------- */

enum {
    kPMSettingDiskSeconds = 0,
    kPMSettingDisplaySeconds,
    kPMSettingIdleSeconds,
    kPMSettingIdleKind,                 /* kPMIdleStateKind... */
    kPMSettingDimmingDisabled,          /* System 7 DimmingControl */
    kPMSettingAutoSleepDisabled,        /* System 7 AutoSleepControl */
    kPMSettingSpindownDisabled,         /* System 7 SetSpindownDisable */
    kPMSettingCount
};

enum {
    kPMMinimumSeconds = 60,             /* for any time that is not 0 */
    kPMMaximumSeconds = 7 * 24 * 3600   /* keeps the millisecond Duration positive */
};

enum {
    kPMIdleStateKindShutdown  = 1,
    kPMIdleStateKindHibernate = 2,
    kPMIdleStateKindSleep     = 3
};

enum {                                  /* System 7 activity kinds */
    kPMOverallActivity = 0,
    kPMUserActivity,
    kPMNetworkActivity,
    kPMDiskActivity,
    kPMActivityKinds
};

/* The InputDevices library sends this on key presses and mouse moves, at most once a second, with
 * NotifyKernelQueue(queue, (void *)kPMUserActivityNotice, 0, 0); the queue ID is the 4-byte property below
 * of the "PowerManagement" registry entry. */
#define kPMUserActivityProperty "user-activity"
enum { kPMUserActivityNotice = 7 };

/* ---- server -> families (AdminMessagePort) -------------------------------------------------------- */

enum {
    kPMAMPMessageType  = 0x08000000,    /* kernel message type of every admin message */
    kPMAMPPowerMessage = 2              /* AMPSetMessageType value */
};

enum {
    kPMRetrieveUsageCountMessage = 1,
    kPMChangeDeviceStateMessage  = 2,
    kPMNotifyStateChangeMessage  = 3
};

typedef struct PMFamilyMessage {
    uint32_t ampReserved;
    uint32_t messageCode;
    uint32_t refCon;
    uint32_t data;                      /* target state, or kPMNotifyBeforeMask / kPMNotifyAfterMask */
} PMFamilyMessage;                      /* 16 bytes */

#define kPMNotifyAllMask    0x00000007u
#define kPMNotifyBeforeMask 0x40000000u
#define kPMNotifyAfterMask  0x80000000u
#define kPMNotifyAlwaysMask 0xC0000000u
#define kPMDeviceHighestFlag 0x0200u    /* state flag of a device's highest state */

typedef struct PMDeviceState {
    uint32_t id;
    uint32_t relativeConsumption;
    uint32_t flags;
} PMDeviceState;

#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4200) /* flexible array member: standard C99, a warning under MSVC /W4 */
#endif
typedef struct PMDeviceDescription {
    uint32_t      version;
    uint32_t      numberOfStates;
    PMDeviceState states[];
} PMDeviceDescription;
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#endif /* COPLAND_POWER_MANAGEMENT_H */
