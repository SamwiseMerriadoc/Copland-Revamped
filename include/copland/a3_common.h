/*
 * a3_common.h — Copland D11E4 Core System & Hardware Server Types
 * Reconciled to ground-truth Apple Copland D11E4 CFM import tables (ADR-0006).
 */
#ifndef COPLAND_A3_COMMON_H
#define COPLAND_A3_COMMON_H

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#ifndef COPLAND_OSSTATUS_DEFINED   /* also declared by the other Copland headers; C99 forbids a repeated typedef */
#define COPLAND_OSSTATUS_DEFINED
typedef int32_t  OSStatus;
#endif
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
    noErr           = 0,
    kParamErr       = -50,
    kMemFullErr     = -108,
    kNotFoundErr    = -2802,
    kUnsupportedErr = -4
};

/* Copland Family Expert descriptor (exported as TheFamilyDescription in Device/Block/FBuf servers) */
typedef struct FamilyDescription {
    uint32_t     version;
    FourCharCode familyID;
    uint32_t     flags;
    uint32_t     maxInstances;
} FamilyDescription;

/* Ground-truth Apple Copland D11E4 CFM service imports (verified in ADR-0006) */
extern OSStatus CurrentAddressSpaceID(void);
extern OSStatus CreateArea(AddressSpaceID space, LogicalAddress *base, ByteCount size,
                           OptionBits opts, OptionBits prot, AreaID *outArea);
extern OSStatus DeleteArea(AreaID area);

/* Kernel IPC primitives (CFM library: Kernel) */
extern OSStatus CreatePort(FourCharCode serviceTag, PortID *outPort);
extern OSStatus ReceiveMessageSync(PortID port, void *buf, ByteCount bufLen, ByteCount *outLen);
extern OSStatus AcceptMessage(PortID port, OSStatus status, const void *buf, ByteCount len);

/* AdminMessagePort helper (CFM library: AdminMessagePort) */
extern uint32_t AMPGetMessageType(const void *msgBuf, ByteCount msgLen);

/* NameRegistryLib & DeviceNotification (CFM libraries: NameRegistryLib, DeviceNotification) */
extern OSStatus RegistryEntryIDInit(RegEntryID *id);
extern OSStatus RegistryPropertyGet(const RegEntryID *entry, const char *propName, void *val, ByteCount *size);
extern OSStatus DevNNotifyEvents(FourCharCode familyID, uint32_t eventCode, uint32_t refCon);
extern OSStatus DevNRegisterInterestIn(FourCharCode familyID, PortID port);

/* Debugger (CFM library: Debugger) */
extern void     DebugStr(const unsigned char *pascalMsg);

#endif /* COPLAND_A3_COMMON_H */
