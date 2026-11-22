#ifndef COPLAND_FRAMEBUFFER_SERVER_H
#define COPLAND_FRAMEBUFFER_SERVER_H
#include "a3_common.h"

typedef struct AssignedAddressCell {
    uint32_t physHi;
    uint32_t physMid;
    uint32_t physLo;
    uint32_t sizeHi;
    uint32_t sizeLo;
} AssignedAddressCell;

typedef struct FrameBufferAperture {
    uint32_t physBase;
    ByteCount apertureSize;
    uint32_t width;
    uint32_t height;
    uint32_t depthBits;
} FrameBufferAperture;

extern const FamilyDescription TheFamilyDescription;

OSStatus FrameBufferServer_SelectAperture(const AssignedAddressCell *cells, ItemCount count, FrameBufferAperture *outAp);
OSStatus FrameBufferServer_Init(void);
void     FrameBufferServer_Term(void);
OSStatus MAIN_FrameBufferServer(void);
#endif
