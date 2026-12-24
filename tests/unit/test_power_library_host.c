/*
 * Host test of the Power library (source/copland/system/power_library.c): all 88 names are called
 * against a fake kernel that records every request. The library imports no debugger routine at all.
 */
#ifdef _MSC_VER
/* flexible array member, function address as data pointer, unreachable return */
#pragma warning(disable : 4054 4152 4200 4702)
#endif
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../../source/copland/system/power_library.c"

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

/* Checked at compile time: a constant CHECK() is C4127 under MSVC /W4 /WX. A negative array size is the failure. */
typedef char power_layout_check[(sizeof(PMActivityInfo) == 6 && sizeof(PMTimerSpec) == 6) ? 1 : -1];

static PMAPIMessage gMessage;
static int          gCount, gTables, gFailAt = -1;
static uint32_t     gReplyValue, gReplyRoom, gTableSize;
static uint32_t     gSettings[kPMSettingCount];
static int          gEmulateSettings, gHung;

PMStatus SendMessageSync(PMObjectID object, uint32_t type, const void *contents, uint32_t size, void *reply,
                         uint32_t *replySize, uint32_t options, int32_t timeOut)
{
    CHECK(object == 77 && timeOut == 0x7FFFFFFF);
    gCount++;
    if (gFailAt == gCount)
        return -1234;
    if (type == kPMTypeStateTable) {
        CHECK(options == 2 && reply == 0 && replySize == 0);
        gTables++;
        gTableSize = size;
        return 0;
    }
    CHECK(type == kPMTypeAPI && size == 0x24 && options == 0);
    memcpy(&gMessage, contents, sizeof gMessage);
    gReplyRoom = reply && replySize ? *replySize : 0;
    /* The server answers these with a word; the kernel would refuse it and the caller never return (F-65). */
    if (PM_SELECTOR_HAS_DATA(gMessage.selector) && gReplyRoom < 4) {
        gHung++;
        return -1;
    }
    if (gEmulateSettings) {
        if (gMessage.selector == kPMSelSetSetting)
            gSettings[gMessage.u.value[0]] = gMessage.u.value[1];
        if (gMessage.selector == kPMSelGetSetting)
            gReplyValue = gSettings[gMessage.u.value[0]];
    }
    if (PM_SELECTOR_HAS_DATA(gMessage.selector))
        *(uint32_t *)reply = gReplyValue;
    return 0;
}
PMStatus RegLookupEntry(uint32_t txn, const PMRegRef *root, const char *path, PMRegRef *entry)
{
    CHECK(txn == 0 && root == 0 && !strcmp(path, "PowerManagement"));
    memset(entry, 0, sizeof *entry);
    return 0;
}
PMStatus RegGetProperty(uint32_t txn, const PMRegRef *entry, const char *name, uint32_t instance, void *value,
                        uint32_t *size)
{
    (void)txn; (void)entry; (void)instance;
    CHECK(!strcmp(name, "call-me") && *size == 4);
    *(uint32_t *)value = 77;
    return 0;
}

#define SENT(sel, v0) CHECK(gMessage.selector == (uint32_t)(sel) && gMessage.u.value[0] == (uint32_t)(v0))
#define PTR(n) ((void *)(uintptr_t)(n))

int main(void)
{
    PMRegRef device = { { 1, 2, 3, 4 } };
    uint32_t states[8] = { 1, 2, 0 };
    PMDeviceDescription *table = (PMDeviceDescription *)(void *)states;
    void *ref;
    uint8_t bytes[2], info[4];
    uint32_t times[4];
    int32_t wake;
    PMTimerSpec timer;
    PMActivityInfo activity;
    PMQElem a, b;
    int before;

    CHECK(PowerLibraryInit(0) == 0 && gPMServer == 77);

    /* requests with a reference back */
    gReplyValue = 0x500;
    CHECK(PMMonitorUsage(&device, 9, PTR(8), &ref) == 0 && ref == PTR(0x500) && gReplyRoom == 4);
    SENT(0, 1);
    CHECK(gMessage.object == 9 && gMessage.refCon == 8 && !memcmp(&gMessage.u.device, &device, 16));
    CHECK(PMStopMonitoring(ref) == 0);
    SENT(1, 0x500);
    CHECK(PMMonitorUsage(&device, 9, PTR(8), 0) == 0);      /* no reference wanted: still room for it */
    CHECK(PMNotifyStateChange(&device, 9, 0xC0000007u, PTR(8), &ref) == 0 && ref == PTR(0x500));
    SENT(2, 1);
    CHECK(gMessage.notifyFlags == 0xC0000007u);
    before = gCount;
    CHECK(PMNotifyStateChange(&device, 9, 7, 0, &ref) == -666 && ref == 0);
    CHECK(PMNotifyStateChange(&device, 9, 0x40000000u, 0, &ref) == -666 && gCount == before);
    CHECK(PMStopNotification(PTR(0x500)) == 0);
    SENT(3, 0x500);
    CHECK(PMManageDeviceState(&device, 9, table, 32, 0x6f6e2d2du, PTR(8), &ref) == 0 && ref == PTR(0x500));
    SENT(5, 0x500);
    CHECK(gMessage.u.value[1] == 0x6f6e2d2du && gMessage.u.value[2] == 32 && gTables == 1 && gTableSize == 32);
    gFailAt = gCount + 3;                                   /* the table is refused: stop managing */
    CHECK(PMManageDeviceState(&device, 9, table, 32, 1, PTR(8), &ref) == -1234 && ref == 0);
    SENT(6, 0x500);
    gFailAt = gCount + 1;
    CHECK(PMMonitorUsage(&device, 9, 0, &ref) == -1234 && ref == 0);
    gFailAt = -1;
    CHECK(PMNewDeviceState(PTR(3), table, 32, 1) == 0 && gTables == 2);
    CHECK(PMStopManaging(PTR(3)) == 0);
    SENT(6, 3);
    CHECK(PMMakeDeviceUsable(&device) == 0);        SENT(7, 1);
    CHECK(PMDisablePowerManagement(&device) == 0);  SENT(8, 1);
    CHECK(PMEnablePowerManagement(&device) == 0);   SENT(9, 1);
    CHECK(PMRestart() == 0);                        SENT(10, 0);
    CHECK(PMEnterIdleState(3) == 0);                SENT(11, 3);

    /* settings */
    gEmulateSettings = 1;
    CHECK(PMSetDiskSpinDownTimeout(120) == 0 && PMGetDiskSpinDownTimeout() == 120);
    CHECK(PMSetDisplayDimmingTimeout(300) == 0 && PMGetDisplayDimmingTimeout() == 300);
    CHECK(PMSetIdleStateTimeout(900) == 0 && PMGetIdleStateTimeout() == 900);
    CHECK(PMSetIdleStateKind(1) == 0 && PMGetIdleStateKind() == 1);
    CHECK(PMGetMinimumDiskSpinDownTimeout() == 60 && PMGetMinimumDisplayDimmingTimeout() == 60);
    CHECK(PMGetMinimumIdleStateTimeout() == 300);
    CHECK(GetSleepTimeout() == 60 && GetHardDiskTimeout() == 8 && GetDimmingTimeout() == 20);
    SetSleepTimeout(8);    CHECK(gSettings[kPMSettingIdleSeconds] == 120);
    SetHardDiskTimeout(4); CHECK(gSettings[kPMSettingDiskSeconds] == 60);
    SetDimmingTimeout(0);  CHECK(gSettings[kPMSettingDisplaySeconds] == 0);
    gSettings[kPMSettingDiskSeconds] = 100000;
    CHECK(GetHardDiskTimeout() == 255);
    DimmingControl(0);      CHECK(IsDimmingControlDisabled() == 1);
    DimmingControl(1);      CHECK(IsDimmingControlDisabled() == 0);
    AutoSleepControl(0);    CHECK(IsAutoSlpControlDisabled() == 1);
    SetSpindownDisable(1);  CHECK(IsSpindownDisabled() == 1);
    gEmulateSettings = 0;
    gFailAt = gCount + 1;
    CHECK(PMGetDiskSpinDownTimeout() == 0);
    gFailAt = -1;

    /* activity */
    gReplyValue = 4242;
    CHECK(IdleUpdate() == 4242);                SENT(0x102, kPMOverallActivity);
    CHECK(UpdateSystemActivity(1) == 0);        SENT(0x102, 1);
    before = gCount;
    CHECK(DelaySystemIdle() == 0 && gCount == before);
    activity.type = 3; activity.time = 0;
    CHECK(GetLastActivity(&activity) == 0 && activity.time == 4242);
    SENT(0x103, 3);

    /* everything that is not there answers without a request */
    before = gCount;
    CHECK(PMSetShutdownTime(0) == -4 && PMGetShutdownTime(0) == -4);
    CHECK(PMSetIdleStateTime(0) == -4 && PMGetIdleStateTime(0) == -4);
    CHECK(PMSetPowerOnTime(0) == -4 && PMGetPowerOnTime(0) == -4);
    ref = PTR(1);
    CHECK(PMMonitorUserActivity(1, 0, 0, &ref) == -4 && ref == 0 && PMCancelMonitoring(0) == -4);
    CHECK(DisableWUTime() == -4 && SetWUTime(1) == -4);
    wake = 1; bytes[0] = bytes[1] = 1;
    CHECK(GetWUTime(&wake, bytes) == -4 && wake == 0 && bytes[0] == 0);
    CHECK(BatteryStatus(bytes, bytes + 1) == -4 && ModemStatus(bytes) == -4);
    AOn(); AOnIgnoreModem(); BOn(); AOff(); BOff(); EnableIdle(); DisableIdle(); SpinDownHardDisk();
    CHECK(HardDiskPowered() == 1 && PMSelectorCount() == 0x29 && PMFeatures() == 0x200);
    CHECK(GetCPUSpeed() == 0 && MaximumProcessorSpeed() == 0 && CurrentProcessorSpeed() == 0);
    CHECK(FullProcessorSpeed() == 1 && SetProcessorSpeed(0) == 0 && IsProcessorCyclingEnabled() == 0);
    EnableProcessorCycling(1); SetIntModemState(1); SetSCSIDiskModeAddress(2);
    CHECK(BatteryCount() == 0 && GetBatteryVoltage(0) == 0 && GetIntModemInfo() == 0);
    CHECK(GetSCSIDiskModeAddress() == 0);
    memset(info, 9, sizeof info); GetScaledBatteryInfo(0, info); CHECK(info[0] == 0 && info[3] == 0);
    memset(times, 9, sizeof times); GetBatteryTimes(0, times); CHECK(times[0] == 0 && times[3] == 0);
    memset(&timer, 9, sizeof timer); GetWakeupTimer(&timer); SetWakeupTimer(&timer);
    CHECK(timer.time == 0 && timer.enabled == 0);
    memset(&timer, 9, sizeof timer);
    CHECK(GetStartupTimer(&timer) == -4 && timer.time == 0 && SetStartupTimer(&timer) == -4);

    /* queues */
    SleepQInstall(&a); SleepQInstall(&b); SleepQInstall(&a); SleepQInstall(0);
    CHECK(gSleepQueue == &a && a.link == &b && b.link == 0);
    SleepQRemove(&a); CHECK(gSleepQueue == &b);
    SleepQRemove(&a); SleepQRemove(&b); CHECK(gSleepQueue == 0);
    CHECK(HardDiskQInstall(&a) == 0 && HardDiskQRemove(&a) == 0 && HardDiskQRemove(&a) == -1);
    CHECK(HardDiskQInstall(0) == -1 && HardDiskQRemove(0) == -1);
    CHECK(PMgrStateQInstall(&b) == 0 && PMgrStateQRemove(&b) == 0 && PMgrStateQRemove(&b) == -1);
    CHECK(PMgrStateQInstall(0) == -1);
    CHECK(gCount == before);

    CHECK(gHung == 0);

    printf("power_library: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
