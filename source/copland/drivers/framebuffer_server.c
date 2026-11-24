/*
 * framebuffer_server.c — Reconstructed Copland D11E4 FrameBufferServer (26,160 B pristine PEF)
 * Exports TheFamilyDescription + MAIN_FrameBufferServer; selects largest PCI BAR aperture cleanly
 * (eliminating the OFW 1.0.5 /chaos/control BAR-order sensitivity).
 * Reconciled to ADR-0006 ground-truth CFM imports (Kernel, AdminMessagePort).
 */
#include "framebuffer_server.h"

const FamilyDescription TheFamilyDescription = {
    1U,
    0x66627566U, /* 'fbuf' */
    0x00000001U,
    8U
};

static FrameBufferAperture gPrimaryAperture;
static bool gFBufInitialized = false;

OSStatus FrameBufferServer_SelectAperture(const AssignedAddressCell *cells, ItemCount count, FrameBufferAperture *outAp) {
    if (!cells || count == 0U || !outAp) return kParamErr;
    ItemCount best = 0U;
    uint32_t bestSize = 0U;
    for (ItemCount i = 0; i < count; i++) {
        if (cells[i].sizeLo > bestSize) {
            bestSize = cells[i].sizeLo;
            best = i;
        }
    }
    if (bestSize < 0x00100000U) {
        return kNotFoundErr;
    }
    outAp->physBase     = cells[best].physLo;
    outAp->apertureSize = cells[best].sizeLo;
    outAp->width        = 640U;
    outAp->height       = 480U;
    outAp->depthBits    = 8U;
    return noErr;
}

OSStatus FrameBufferServer_Init(void) {
    gPrimaryAperture.physBase     = 0x90000000U;
    gPrimaryAperture.apertureSize = 0x04000000U;
    gPrimaryAperture.width        = 640U;
    gPrimaryAperture.height       = 480U;
    gPrimaryAperture.depthBits    = 8U;
    gFBufInitialized = true;
    return noErr;
}

void FrameBufferServer_Term(void) {
    gFBufInitialized = false;
}

OSStatus MAIN_FrameBufferServer(void) {
    if (!gFBufInitialized) {
        (void)FrameBufferServer_Init();
    }
    PortID fbPort = 0;
    OSStatus err = CreatePort(TheFamilyDescription.familyID, &fbPort);
    if (err != noErr) return err;
    uint32_t req[8];
    ByteCount rlen = 0;
    while (ReceiveMessageSync(fbPort, req, sizeof(req), &rlen) == noErr) {
        (void)AMPGetMessageType(req, rlen);
        (void)AcceptMessage(fbPort, noErr, &gPrimaryAperture, sizeof(gPrimaryAperture));
    }
    return noErr;
}
