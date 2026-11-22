/*
 * a3_common.h — Copland D11E4 Alpha Milestone A3 Core System & Hardware Server Types
 */
#ifndef COPLAND_A3_COMMON_H
#define COPLAND_A3_COMMON_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

typedef int32_t  OSStatus;
typedef uint32_t OptionBits;
typedef uint32_t FourCharCode;
typedef uint32_t ByteCount;
typedef uint32_t ItemCount;
typedef void    *LogicalAddress;
typedef uint32_t KernelID;
typedef KernelID TaskID;
typedef KernelID AddressSpaceID;
typedef KernelID PortID;
typedef KernelID AreaID;
typedef KernelID RegEntryID;

enum {
    noErr          = 0,
    kParamErr      = -50,
    kMemFullErr    = -108,
    kNotFoundErr   = -2802,
    kUnsupportedErr= -4
};

/* Copland Family Expert descriptor (exported as TheFamilyDescription in Device/Block/FBuf servers) */
typedef struct FamilyDescription {
    uint32_t     version;
    FourCharCode familyID;
    uint32_t     flags;
    uint32_t     maxInstances;
} FamilyDescription;

/* External NuKernel / CFM service imports */
extern OSStatus CurrentAddressSpaceID(void);
extern OSStatus CreateArea(AddressSpaceID space, LogicalAddress *base, ByteCount size,
                           OptionBits opts, OptionBits prot, AreaID *outArea);
extern OSStatus DeleteArea(AreaID area);
extern OSStatus RegisterAdminPort(FourCharCode serviceTag, PortID *outPort);
extern OSStatus ReceiveAdminMessage(PortID port, void *buf, ByteCount bufLen, ByteCount *outLen);
extern OSStatus SendAdminReply(PortID port, OSStatus status, const void *buf, ByteCount len);
extern OSStatus RegistryEntryIDInit(RegEntryID *id);
extern OSStatus RegistryPropertyGet(const RegEntryID *entry, const char *propName, void *val, ByteCount *size);
extern OSStatus NotifyDeviceEvent(FourCharCode familyID, uint32_t eventCode, uint32_t refCon);
extern void     DebugStr(const unsigned char *pascalMsg);

#endif /* COPLAND_A3_COMMON_H */
