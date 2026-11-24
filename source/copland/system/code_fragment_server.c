/*
 * code_fragment_server.c
 * Two-phase initialization and invariant validation reconstructed from :Sources:CFMInstall.c
 */
#include "code_fragment_server.h"

CFragBootHooks gCFragBootHooks = { NULL, NULL };
static PortID  gCFMServerPort  = 0;
static ObjectID gCFMServerObj  = 0;

static void ValidateConstantsAndTypes(void) {
    COPLAND_ASSERT(sizeof(int8_t) == 1 && sizeof(uint8_t) == 1, ":Sources:CFMInstall.c", 281);
    COPLAND_ASSERT(sizeof(int16_t) == 2 && sizeof(uint16_t) == 2, ":Sources:CFMInstall.c", 282);
    COPLAND_ASSERT(sizeof(int32_t) == 4 && sizeof(uint32_t) == 4, ":Sources:CFMInstall.c", 283);
}

OSStatus CFragPrimaryInitialization(void) {
    ValidateConstantsAndTypes();
    return noErr;
}

OSStatus CFragSecondaryInitialization(void) {
    OSStatus err = CreatePort(&gCFMServerPort);
    if (err != noErr) return err;
    return CreateObject(gCFMServerPort, NULL, &gCFMServerObj);
}
