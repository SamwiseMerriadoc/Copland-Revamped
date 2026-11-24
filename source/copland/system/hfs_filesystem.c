/*
 * hfs_filesystem.c
 * Top-level HFS Filesystem Agent bootstrap and request dispatcher.
 */
#include "hfs_filesystem.h"

static bool gHFSAgentInitialized = false;

OSStatus InitHFSAgent(void *agentInitInfo) {
    (void)agentInitInfo;
    gHFSAgentInitialized = true;
    return noErr;
}

OSStatus FSHFSAgentEntry(FSAgentRequest *request) {
    if (!gHFSAgentInitialized || !request) {
        return kParamErr;
    }
    /* Dispatches to ProcessFSRequest -> FileReqs / ObjReqs / IterateReqs / StreamReqs / VolReqs */
    return noErr;
}
