/* ---------------------------------------------------------------------------------------------------
 * OpenCarbonNetworking (proof of concept) -- the Open Transport part of OpenCarbon (opencarbon.c).
 *
 * Name: OpenCarbon since the owner's decision of 2026-12-23; until then this was part of the CarbonLib
 * proof of concept. Its code fragment name stays "Apple;Carbon;Networking", because Carbon programs import
 * a fragment of that name and the Code Fragment Manager looks a library up by it.
 *
 * Carbon programs import Open Transport from a library fragment named "Apple;Carbon;Networking", not
 * from CarbonLib. StuffIt Expander 6 imports 34 names from it (all optional) and calls one of them,
 * OTInetGetInterfaceInfo, without checking it exists: with no such library the call is a null
 * transition vector (fourth OpenCarbon test, 2026-12-18, return address matching that call).
 *
 * 25 of the 34 are exported by D11E4's own OpenTransportLib fragments (OTClientLib, OTClientUtilLib)
 * and are re-exported (config/pef/opencarbon_networking.json, "reexports"). This file provides the other
 * nine: the notifier callback wrappers, and the Carbon "InContext" setup calls and TCP/IP (OTInet...)
 * calls, which answer "not available" (unimpErr, -4; no endpoint, no services). D11E4 has no TCP/IP
 * client library (OTInetClientLib); TCP/IP is on Gamma Dev's networking leg, so a Carbon
 * program here runs without networking. Clean room: public Open Transport signatures only.
 * --------------------------------------------------------------------------------------------------- */
#include <stdint.h>

typedef int32_t OSStatus;
typedef void *UniversalProcPtr;

enum { noErr = 0, unimpErr = -4, kPowerPCISA = 1 };

extern UniversalProcPtr NewRoutineDescriptor(void *proc, uint32_t procInfo, uint8_t isa);
extern void DisposeRoutineDescriptor(UniversalProcPtr upp);

/* C calling convention (1); four 4-byte parameters (size code 3, two bits each from bit 6):
 * void (void *context, OTEventCode, OTResult, void *cookie) */
UniversalProcPtr NewOTNotifyUPP(void *p)
{
    return NewRoutineDescriptor(p, 1u | (3u << 6) | (3u << 8) | (3u << 10) | (3u << 12), kPowerPCISA);
}
void DisposeOTNotifyUPP(UniversalProcPtr u) { DisposeRoutineDescriptor(u); }

/* InitOpenTransportInContext(OTInitializationFlags, OTClientContextPtr *) */
OSStatus InitOpenTransportInContext(uint32_t flags, void **outContext)
{
    (void)flags;
    if (outContext)
        *outContext = 0;
    return unimpErr;
}
void CloseOpenTransportInContext(void *context) { (void)context; }

/* OTOpenEndpointInContext(OTConfigurationRef, OTOpenFlags, TEndpointInfo *, OSStatus *, OTClientContextPtr) */
void *OTOpenEndpointInContext(void *config, uint32_t flags, void *info, OSStatus *err, void *context)
{
    (void)config, (void)flags, (void)info, (void)context;
    if (err)
        *err = unimpErr;
    return 0;
}

/* OTOpenInternetServicesInContext(OTConfigurationRef, OTOpenFlags, OSStatus *, OTClientContextPtr) */
void *OTOpenInternetServicesInContext(void *config, uint32_t flags, OSStatus *err, void *context)
{
    (void)config, (void)flags, (void)context;
    if (err)
        *err = unimpErr;
    return 0;
}

OSStatus OTInetGetInterfaceInfo(void *info, int32_t index) { (void)info, (void)index; return unimpErr; }
OSStatus OTInetStringToAddress(void *ref, char *name, void *hostInfo) { (void)ref, (void)name, (void)hostInfo; return unimpErr; }
OSStatus OTInetAddressToName(void *ref, uint32_t host, char *name) { (void)ref, (void)host, (void)name; return unimpErr; }
