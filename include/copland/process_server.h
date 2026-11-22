#ifndef COPLAND_PROCESS_SERVER_H
#define COPLAND_PROCESS_SERVER_H
#include "a3_common.h"

#define kMaxProcesses 64U

typedef struct ProcessSerialNumber {
    uint32_t highLongOfPSN;
    uint32_t lowLongOfPSN;
} ProcessSerialNumber;

typedef struct ProcessRecord {
    ProcessSerialNumber psn;
    FourCharCode        signature;
    AddressSpaceID      addrSpace;
    TaskID              mainTask;
    bool                active;
    bool                foreground;
} ProcessRecord;

OSStatus ProcessServer_Launch(FourCharCode sig, AddressSpaceID space, TaskID task, ProcessSerialNumber *outPSN);
OSStatus ProcessServer_Terminate(ProcessSerialNumber psn);
OSStatus ProcessServer_SetFront(ProcessSerialNumber psn);
OSStatus ProcessServer_Main(void);
#endif
