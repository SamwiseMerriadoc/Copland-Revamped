/*
 * server_mgr.c — Reconstructed Copland D11E4 ServerMgr (21,008 B pristine PEF, main entry, 0 exports)
 * Supervises system & hardware server lifecycle, startup registration, and admin-port health.
 * Reconciled to ADR-0006 ground-truth CFM imports (Kernel).
 */
#include "server_mgr.h"

static ManagedServerEntry gServers[kMaxManagedServers];
static ItemCount gServerCount = 0;

OSStatus ServerMgr_Register(FourCharCode tag, PortID port) {
    if (tag == 0U || gServerCount >= kMaxManagedServers) {
        return kParamErr;
    }
    for (ItemCount i = 0; i < gServerCount; i++) {
        if (gServers[i].tag == tag) {
            gServers[i].adminPort = port;
            gServers[i].state = kServerStarting;
            return noErr;
        }
    }
    gServers[gServerCount].tag = tag;
    gServers[gServerCount].adminPort = port;
    gServers[gServerCount].state = kServerStarting;
    gServers[gServerCount].restartCount = 0U;
    gServerCount++;
    return noErr;
}

OSStatus ServerMgr_SetState(FourCharCode tag, ServerState state) {
    for (ItemCount i = 0; i < gServerCount; i++) {
        if (gServers[i].tag == tag) {
            gServers[i].state = state;
            if (state == kServerFaulted) {
                gServers[i].restartCount++;
            }
            return noErr;
        }
    }
    return kNotFoundErr;
}

OSStatus ServerMgr_Main(void) {
    PortID mgrPort = 0;
    OSStatus err = CreatePort(0x73766D67U /* 'svmg' */, &mgrPort);
    if (err != noErr) {
        return err;
    }
    (void)ServerMgr_Register(0x73766D67U, mgrPort);
    (void)ServerMgr_SetState(0x73766D67U, kServerRunning);

    uint32_t msgBuf[16];
    ByteCount msgLen = 0;
    while (ReceiveMessageSync(mgrPort, msgBuf, sizeof(msgBuf), &msgLen) == noErr) {
        OSStatus reply = noErr;
        if (msgLen >= 8U) {
            reply = ServerMgr_SetState(msgBuf[0], (ServerState)msgBuf[1]);
        }
        (void)AcceptMessage(mgrPort, reply, NULL, 0U);
    }
    return noErr;
}
