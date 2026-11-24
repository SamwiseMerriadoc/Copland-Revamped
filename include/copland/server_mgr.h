#ifndef COPLAND_SERVER_MGR_H
#define COPLAND_SERVER_MGR_H
#include "a3_common.h"

#define kMaxManagedServers 32U

typedef enum ServerState {
    kServerStopped  = 0,
    kServerStarting = 1,
    kServerRunning  = 2,
    kServerFaulted  = 3
} ServerState;

typedef struct ManagedServerEntry {
    FourCharCode tag;
    PortID       adminPort;
    ServerState  state;
    uint32_t     restartCount;
} ManagedServerEntry;

OSStatus ServerMgr_Register(FourCharCode tag, PortID port);
OSStatus ServerMgr_SetState(FourCharCode tag, ServerState state);
OSStatus ServerMgr_Main(void);
#endif
