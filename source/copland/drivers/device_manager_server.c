/*
 * device_manager_server.c — Reconstructed Copland D11E4 DeviceManagerServer (42,400 B pristine PEF)
 * Coordinates I/O device-driver family registration & NameRegistry matching; init/term + TheFamilyDescription.
 * Reconciled to ADR-0006 ground-truth CFM imports (Kernel, DeviceNotification).
 */
#include "device_manager_server.h"

const FamilyDescription TheFamilyDescription = {
    1U,
    0x646D6772U, /* 'dmgr' */
    0x00000001U,
    16U
};

static DeviceFamilySlot gFamilies[kMaxDeviceFamilies];
static PortID gDevMgrPort = 0;

OSStatus DeviceManager_RegisterFamily(FourCharCode familyID, PortID port) {
    if (familyID == 0U) return kParamErr;
    for (ItemCount i = 0; i < kMaxDeviceFamilies; i++) {
        if (!gFamilies[i].active) {
            gFamilies[i].familyID = familyID;
            gFamilies[i].port     = port;
            gFamilies[i].active   = true;
            return DevNRegisterInterestIn(familyID, port);
        }
    }
    return kMemFullErr;
}

OSStatus DeviceManager_Init(void) {
    for (ItemCount i = 0; i < kMaxDeviceFamilies; i++) {
        gFamilies[i].active = false;
    }
    return CreatePort(TheFamilyDescription.familyID, &gDevMgrPort);
}

void DeviceManager_Term(void) {
    for (ItemCount i = 0; i < kMaxDeviceFamilies; i++) {
        gFamilies[i].active = false;
    }
    gDevMgrPort = 0;
}
