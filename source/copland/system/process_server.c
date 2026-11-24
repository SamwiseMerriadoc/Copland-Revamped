/*
 * process_server.c — Reconstructed Copland D11E4 ProcessServer (45,840 B pristine PEF, main entry, 0 exports)
 * Manages preemptive ProcessSerialNumber allocation, foreground focus, and process teardown.
 * Reconciled to ADR-0006 ground-truth CFM imports (Kernel).
 */
#include "process_server.h"

static ProcessRecord gProcs[kMaxProcesses];
static uint32_t gNextLowPSN = 2U;

OSStatus ProcessServer_Launch(FourCharCode sig, AddressSpaceID space, TaskID task, ProcessSerialNumber *outPSN) {
    if (!outPSN) return kParamErr;
    for (ItemCount i = 0; i < kMaxProcesses; i++) {
        if (!gProcs[i].active) {
            gProcs[i].psn.highLongOfPSN = 0U;
            gProcs[i].psn.lowLongOfPSN  = gNextLowPSN++;
            gProcs[i].signature         = sig;
            gProcs[i].addrSpace         = space;
            gProcs[i].mainTask          = task;
            gProcs[i].active            = true;
            gProcs[i].foreground        = false;
            *outPSN = gProcs[i].psn;
            return noErr;
        }
    }
    return kMemFullErr;
}

OSStatus ProcessServer_Terminate(ProcessSerialNumber psn) {
    for (ItemCount i = 0; i < kMaxProcesses; i++) {
        if (gProcs[i].active &&
            gProcs[i].psn.highLongOfPSN == psn.highLongOfPSN &&
            gProcs[i].psn.lowLongOfPSN  == psn.lowLongOfPSN) {
            gProcs[i].active = false;
            gProcs[i].foreground = false;
            return noErr;
        }
    }
    return kNotFoundErr;
}

OSStatus ProcessServer_SetFront(ProcessSerialNumber psn) {
    bool found = false;
    for (ItemCount i = 0; i < kMaxProcesses; i++) {
        if (gProcs[i].active) {
            bool match = (gProcs[i].psn.highLongOfPSN == psn.highLongOfPSN &&
                          gProcs[i].psn.lowLongOfPSN  == psn.lowLongOfPSN);
            gProcs[i].foreground = match;
            if (match) found = true;
        }
    }
    return found ? noErr : kNotFoundErr;
}

OSStatus ProcessServer_Main(void) {
    PortID procPort = 0;
    OSStatus err = CreatePort(0x70726F63U /* 'proc' */, &procPort);
    if (err != noErr) return err;

    uint32_t msg[8];
    ByteCount len = 0;
    while (ReceiveMessageSync(procPort, msg, sizeof(msg), &len) == noErr) {
        OSStatus reply = noErr;
        ProcessSerialNumber psn = {0U, 0U};
        if (len >= 12U && msg[0] == 1U) {
            reply = ProcessServer_Launch(msg[1], msg[2], msg[3], &psn);
            (void)AcceptMessage(procPort, reply, &psn, sizeof(psn));
        } else if (len >= 12U && msg[0] == 2U) {
            psn.highLongOfPSN = msg[1]; psn.lowLongOfPSN = msg[2];
            reply = ProcessServer_Terminate(psn);
            (void)AcceptMessage(procPort, reply, NULL, 0U);
        } else {
            (void)AcceptMessage(procPort, kUnsupportedErr, NULL, 0U);
        }
    }
    return noErr;
}
