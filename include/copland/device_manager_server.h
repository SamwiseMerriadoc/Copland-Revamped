#ifndef COPLAND_DEVICE_MANAGER_SERVER_H
#define COPLAND_DEVICE_MANAGER_SERVER_H
#include "a3_common.h"

#define kMaxDeviceFamilies 16U

typedef struct DeviceFamilySlot {
    FourCharCode familyID;
    PortID       port;
    bool         active;
} DeviceFamilySlot;

extern const FamilyDescription TheFamilyDescription;

OSStatus DeviceManager_RegisterFamily(FourCharCode familyID, PortID port);
OSStatus DeviceManager_Init(void);
void     DeviceManager_Term(void);
#endif
