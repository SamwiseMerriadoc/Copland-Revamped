/*
 * power_library.c: the Power library of Copland D11E4 (Mac OS Folder:System Libraries:Power), the 88
 * names programs and families call. The requests to PowerServer that D11E4's library makes are the same;
 * the routines it leaves as debugger stubs either map onto the server's settings or answer honestly
 * (unimpErr, 0 or false) and never stop in the debugger.
 *
 * The System 7 sleep, hard disk and state queues are kept here; nothing calls their routines yet.
 */
#include "power_management.h"

typedef int16_t OSErr;
typedef uint8_t Boolean;

extern PMStatus SendMessageSync(PMObjectID object, uint32_t type, const void *contents, uint32_t size,
                                void *reply, uint32_t *replySize, uint32_t options, int32_t timeOut);
extern PMStatus RegLookupEntry(uint32_t txn, const PMRegRef *root, const char *path, PMRegRef *entry);
extern PMStatus RegGetProperty(uint32_t txn, const PMRegRef *entry, const char *name, uint32_t instance,
                               void *value, uint32_t *size);

static PMObjectID gPMServer;

/* The library's CFM initialisation routine: find the server's object. */
PMStatus PowerLibraryInit(void *initBlock)
{
    PMRegRef entry;
    uint32_t size = sizeof gPMServer;
    PMStatus err = RegLookupEntry(0, 0, "PowerManagement", &entry);
    (void)initBlock;
    if (err == 0)
        err = RegGetProperty(0, &entry, "call-me", 0, &gPMServer, &size);
    return err;
}

/* ---- requests -------------------------------------------------------------------------------------- */
static void pm_clear(PMAPIMessage *m, uint32_t selector)
{
    m->selector = selector;
    m->u.value[0] = m->u.value[1] = m->u.value[2] = m->u.value[3] = 0;
    m->object = m->refCon = m->notifyFlags = m->reserved = 0;
}

/* Room for the server's word is always given, wanted or not: without it a request whose answer carries
 * data (PM_SELECTOR_HAS_DATA) never returns (F-65). */
static PMStatus pm_send(const PMAPIMessage *m, uint32_t *reply)
{
    uint32_t unused, size = 4;
    return SendMessageSync(gPMServer, kPMTypeAPI, m, sizeof *m, reply ? reply : &unused, &size, 0, 0x7FFFFFFF);
}

static PMStatus pm_values(uint32_t selector, uint32_t value0, uint32_t value1, uint32_t *reply)
{
    PMAPIMessage m;
    pm_clear(&m, selector);
    m.u.value[0] = value0;
    m.u.value[1] = value1;
    return pm_send(&m, reply);
}

static PMStatus pm_device(uint32_t selector, const PMRegRef *device, uint32_t object, void *refCon,
                          uint32_t flags, void **newRef)
{
    PMAPIMessage m;
    uint32_t reply = 0;
    PMStatus err;
    pm_clear(&m, selector);
    m.u.device = *device;
    m.object = object;
    m.refCon = (uint32_t)(uintptr_t)refCon;
    m.notifyFlags = flags;
    if (newRef)
        *newRef = 0;
    err = pm_send(&m, &reply);
    if (newRef && err == 0)
        *newRef = (void *)(uintptr_t)reply;
    return err;
}

#define PM_WORD(p) ((uint32_t)(uintptr_t)(p))

/* ---- family interface ------------------------------------------------------------------------------ */
PMStatus PMMonitorUsage(PMRegRef *device, PMObjectID adminObject, void *refCon, void **newRef)
{
    return pm_device(kPMSelMonitorUsage, device, adminObject, refCon, 0, newRef);
}

PMStatus PMStopMonitoring(void *ref)
{
    return pm_values(kPMSelStopMonitoring, PM_WORD(ref), 0, 0);
}

PMStatus PMNotifyStateChange(PMRegRef *device, PMObjectID adminObject, uint32_t flags, void *refCon,
                             void **newRef)
{
    if (!(flags & kPMNotifyAlwaysMask) || !(flags & kPMNotifyAllMask)) {
        *newRef = 0;
        return kPMBadRefErr;
    }
    return pm_device(kPMSelNotifyStateChange, device, adminObject, refCon, flags, newRef);
}

PMStatus PMStopNotification(void *ref)
{
    return pm_values(kPMSelStopNotification, PM_WORD(ref), 0, 0);
}

PMStatus PMNewDeviceState(void *ref, PMDeviceDescription *states, uint32_t size, uint32_t current)
{
    PMAPIMessage m;
    PMStatus err;
    pm_clear(&m, kPMSelNewDeviceState);
    m.u.value[0] = PM_WORD(ref);
    m.u.value[1] = current;
    m.u.value[2] = size;
    err = pm_send(&m, 0);
    if (err == 0)                        /* the table itself, sent by value */
        err = SendMessageSync(gPMServer, kPMTypeStateTable, states, size, 0, 0, 2, 0x7FFFFFFF);
    return err;
}

PMStatus PMStopManaging(void *ref)
{
    return pm_values(kPMSelStopManaging, PM_WORD(ref), 0, 0);
}

PMStatus PMManageDeviceState(PMRegRef *device, PMObjectID adminObject, PMDeviceDescription *states,
                             uint32_t size, uint32_t current, void *refCon, void **newRef)
{
    void *ref;
    PMStatus err = pm_device(kPMSelManageDeviceState, device, adminObject, refCon, 0, &ref);
    *newRef = 0;
    if (err == 0) {
        err = PMNewDeviceState(ref, states, size, current);
        if (err == 0)
            *newRef = ref;
        else
            (void)PMStopManaging(ref);
    }
    return err;
}

PMStatus PMMakeDeviceUsable(PMRegRef *device)
{
    return pm_device(kPMSelMakeUsable, device, 0, 0, 0, 0);
}

PMStatus PMDisablePowerManagement(PMRegRef *device)
{
    return pm_device(kPMSelDisable, device, 0, 0, 0, 0);
}

PMStatus PMEnablePowerManagement(PMRegRef *device)
{
    return pm_device(kPMSelEnable, device, 0, 0, 0, 0);
}

PMStatus PMRestart(void)
{
    return pm_values(kPMSelRestart, 0, 0, 0);
}

PMStatus PMEnterIdleState(uint32_t kind)
{
    return pm_values(kPMSelEnterIdleState, kind, 0, 0);
}

/* ---- settings -------------------------------------------------------------------------------------- */
static uint32_t pm_get(uint32_t setting)
{
    uint32_t value = 0;
    if (pm_values(kPMSelGetSetting, setting, 0, &value) != 0)
        value = 0;
    return value;
}

static PMStatus pm_set(uint32_t setting, uint32_t value)
{
    return pm_values(kPMSelSetSetting, setting, value, 0);
}

PMStatus PMSetDiskSpinDownTimeout(uint32_t seconds)    { return pm_set(kPMSettingDiskSeconds, seconds); }
uint32_t PMGetDiskSpinDownTimeout(void)                { return pm_get(kPMSettingDiskSeconds); }
uint32_t PMGetMinimumDiskSpinDownTimeout(void)         { return kPMMinimumSeconds; }
PMStatus PMSetDisplayDimmingTimeout(uint32_t seconds)  { return pm_set(kPMSettingDisplaySeconds, seconds); }
uint32_t PMGetDisplayDimmingTimeout(void)              { return pm_get(kPMSettingDisplaySeconds); }
uint32_t PMGetMinimumDisplayDimmingTimeout(void)       { return kPMMinimumSeconds; }
PMStatus PMSetIdleStateTimeout(uint32_t seconds)       { return pm_set(kPMSettingIdleSeconds, seconds); }
uint32_t PMGetIdleStateTimeout(void)                   { return pm_get(kPMSettingIdleSeconds); }
PMStatus PMSetIdleStateKind(uint32_t kind)             { return pm_set(kPMSettingIdleKind, kind); }
uint32_t PMGetIdleStateKind(void)                      { return pm_get(kPMSettingIdleKind); }

uint32_t PMGetMinimumIdleStateTimeout(void)
{
    uint32_t disk = pm_get(kPMSettingDiskSeconds), display = pm_get(kPMSettingDisplaySeconds);
    uint32_t least = disk > display ? disk : display;
    return least > kPMMinimumSeconds ? least : kPMMinimumSeconds;
}

/* ---- not available yet: programmed times and user activity monitors -------------------------------- */
PMStatus PMSetShutdownTime(const void *when)  { (void)when; return kPMUnimpErr; }
PMStatus PMGetShutdownTime(void *when)        { (void)when; return kPMUnimpErr; }
PMStatus PMSetIdleStateTime(const void *when) { (void)when; return kPMUnimpErr; }
PMStatus PMGetIdleStateTime(void *when)       { (void)when; return kPMUnimpErr; }
PMStatus PMSetPowerOnTime(const void *when)   { (void)when; return kPMUnimpErr; }
PMStatus PMGetPowerOnTime(void *when)         { (void)when; return kPMUnimpErr; }

PMStatus PMMonitorUserActivity(uint32_t minutes, const void *onIdle, const void *onResume, void **newRef)
{
    (void)minutes;
    (void)onIdle;
    (void)onResume;
    if (newRef)
        *newRef = 0;
    return kPMUnimpErr;
}

PMStatus PMCancelMonitoring(void *ref)        { (void)ref; return kPMUnimpErr; }

/* ---- System 7 Power Manager ------------------------------------------------------------------------ */
#pragma pack(push, 2)
typedef struct PMTimerSpec { uint32_t time; uint8_t enabled, filler; } PMTimerSpec; /* Wakeup/StartupTime */
typedef struct PMActivityInfo { int16_t type; uint32_t time; } PMActivityInfo;
#pragma pack(pop)

/* 15-second units */
static uint8_t pm_get15(uint32_t setting)
{
    uint32_t units = pm_get(setting) / 15u;
    return (uint8_t)(units > 255u ? 255u : units);
}

uint8_t GetSleepTimeout(void)                 { return pm_get15(kPMSettingIdleSeconds); }
void    SetSleepTimeout(uint8_t timeout)      { (void)pm_set(kPMSettingIdleSeconds, timeout * 15u); }
uint8_t GetHardDiskTimeout(void)              { return pm_get15(kPMSettingDiskSeconds); }
void    SetHardDiskTimeout(uint8_t timeout)   { (void)pm_set(kPMSettingDiskSeconds, timeout * 15u); }
uint8_t GetDimmingTimeout(void)               { return pm_get15(kPMSettingDisplaySeconds); }
void    SetDimmingTimeout(uint8_t timeout)    { (void)pm_set(kPMSettingDisplaySeconds, timeout * 15u); }

void    DimmingControl(Boolean enable)        { (void)pm_set(kPMSettingDimmingDisabled, !enable); }
Boolean IsDimmingControlDisabled(void)        { return (Boolean)pm_get(kPMSettingDimmingDisabled); }
void    AutoSleepControl(Boolean enable)      { (void)pm_set(kPMSettingAutoSleepDisabled, !enable); }
Boolean IsAutoSlpControlDisabled(void)        { return (Boolean)pm_get(kPMSettingAutoSleepDisabled); }
void    SetSpindownDisable(Boolean disable)   { (void)pm_set(kPMSettingSpindownDisabled, disable); }
Boolean IsSpindownDisabled(void)              { return (Boolean)pm_get(kPMSettingSpindownDisabled); }

OSErr UpdateSystemActivity(uint8_t activity)  { return (OSErr)pm_values(kPMSelUserActivity, activity, 0, 0); }
OSErr DelaySystemIdle(void)                   { return 0; }   /* nothing counts towards system idle yet */

int32_t IdleUpdate(void)
{
    uint32_t ticks = 0;
    (void)pm_values(kPMSelUserActivity, kPMOverallActivity, 0, &ticks);
    return (int32_t)ticks;
}

OSErr GetLastActivity(PMActivityInfo *info)
{
    uint32_t ticks = 0;
    PMStatus err = pm_values(kPMSelGetLastActivity, (uint32_t)(int32_t)info->type, 0, &ticks);
    if (err == 0)
        info->time = ticks;
    return (OSErr)err;
}

/* Routine selectors 0..0x28 of the System 7 dispatcher are here (the sound mixer pair is not). */
int16_t  PMSelectorCount(void)                { return 0x29; }
uint32_t PMFeatures(void)                     { return 1u << 9; }     /* hasDimmingSupport */

/* queues: the first field of each element is the link */
typedef struct PMQElem { struct PMQElem *link; } PMQElem;
static PMQElem *gSleepQueue, *gDiskQueue, *gStateQueue;

static PMQElem **pm_queue_find(PMQElem **head, const PMQElem *element)
{
    while (*head && *head != element)
        head = &(*head)->link;
    return head;
}

static void pm_queue_install(PMQElem **head, PMQElem *element)
{
    PMQElem **at = pm_queue_find(head, element);
    if (!*at) {
        element->link = 0;
        *at = element;
    }
}

static OSErr pm_queue_remove(PMQElem **head, const PMQElem *element)
{
    PMQElem **at = pm_queue_find(head, element);
    if (!element || !*at)
        return kPMQErr;
    *at = element->link;
    return 0;
}

void SleepQInstall(void *element)       { if (element) pm_queue_install(&gSleepQueue, (PMQElem *)element); }
void SleepQRemove(void *element)        { (void)pm_queue_remove(&gSleepQueue, (const PMQElem *)element); }

OSErr HardDiskQInstall(void *element)
{
    if (!element)
        return kPMQErr;
    pm_queue_install(&gDiskQueue, (PMQElem *)element);
    return 0;
}

OSErr HardDiskQRemove(void *element)    { return pm_queue_remove(&gDiskQueue, (const PMQElem *)element); }

OSErr PMgrStateQInstall(void *element)
{
    if (!element)
        return kPMQErr;
    pm_queue_install(&gStateQueue, (PMQElem *)element);
    return 0;
}

OSErr PMgrStateQRemove(void *element)   { return pm_queue_remove(&gStateQueue, (const PMQElem *)element); }

/* ---- no such hardware support: serial power, batteries, modem, CPU speed, SCSI disk mode, timers --- */
void AOn(void)             {}
void AOnIgnoreModem(void)  {}
void BOn(void)             {}
void AOff(void)            {}
void BOff(void)            {}
void EnableIdle(void)      {}
void DisableIdle(void)     {}
void SpinDownHardDisk(void) {}
Boolean HardDiskPowered(void)          { return 1; }   /* this step never stops a disk */

OSErr DisableWUTime(void)              { return kPMUnimpErr; }
OSErr SetWUTime(int32_t when)          { (void)when; return kPMUnimpErr; }

OSErr GetWUTime(int32_t *when, uint8_t *flag)
{
    *when = 0;
    *flag = 0;
    return kPMUnimpErr;
}

OSErr BatteryStatus(uint8_t *status, uint8_t *power)
{
    *status = 0;
    *power = 0;
    return kPMUnimpErr;
}

OSErr ModemStatus(uint8_t *status)
{
    *status = 0;
    return kPMUnimpErr;
}

int32_t  GetCPUSpeed(void)             { return 0; }
int16_t  MaximumProcessorSpeed(void)   { return 0; }
int16_t  CurrentProcessorSpeed(void)   { return 0; }
Boolean  FullProcessorSpeed(void)      { return 1; }   /* there is no reduced speed */
Boolean  SetProcessorSpeed(Boolean fullSpeed) { (void)fullSpeed; return 0; }
Boolean  IsProcessorCyclingEnabled(void)      { return 0; }
void     EnableProcessorCycling(Boolean enable) { (void)enable; }
int16_t  BatteryCount(void)            { return 0; }
int32_t  GetBatteryVoltage(int16_t battery)   { (void)battery; return 0; }
uint32_t GetIntModemInfo(void)         { return 0; }
void     SetIntModemState(int16_t state)      { (void)state; }
int16_t  GetSCSIDiskModeAddress(void)  { return 0; }
void     SetSCSIDiskModeAddress(int16_t address) { (void)address; }

void GetScaledBatteryInfo(int16_t battery, uint8_t *info)    /* BatteryInfo: 4 bytes */
{
    (void)battery;
    info[0] = info[1] = info[2] = info[3] = 0;
}

void GetBatteryTimes(int16_t battery, uint32_t *times)       /* BatteryTimeRec: 4 longs */
{
    (void)battery;
    times[0] = times[1] = times[2] = times[3] = 0;
}

static void pm_no_timer(PMTimerSpec *spec)
{
    spec->time = 0;
    spec->enabled = 0;
    spec->filler = 0;
}

void  GetWakeupTimer(PMTimerSpec *spec)        { pm_no_timer(spec); }
void  SetWakeupTimer(const PMTimerSpec *spec)  { (void)spec; }
OSErr GetStartupTimer(PMTimerSpec *spec)       { pm_no_timer(spec); return kPMUnimpErr; }
OSErr SetStartupTimer(const PMTimerSpec *spec) { (void)spec; return kPMUnimpErr; }
