/*
 * sound_input.h - the Sound Input Manager's types, selectors and error codes, under their published names
 * (Inside Macintosh: Sound, and the published interface "SoundInput"). Our own text. Freestanding C99.
 * Structures use 2-byte alignment, as 68K and PowerPC programs have them.
 */
#ifndef COPLAND_SOUND_INPUT_H
#define COPLAND_SOUND_INPUT_H

#include <stdint.h>

typedef struct SPB SPB;

/* Both are universal procedure pointers: only the host side of the library calls them. */
typedef void *SICompletionUPP;
typedef void *SIInterruptUPP;

#pragma pack(push, 2)
struct SPB {
    int32_t inRefNum;
    uint32_t count;          /* bytes to record; on return, bytes recorded */
    uint32_t milliseconds;
    uint32_t bufferLength;
    uint8_t *bufferPtr;
    SICompletionUPP completionRoutine;
    SIInterruptUPP interruptRoutine;
    int32_t userLong;
    int16_t error;
    int32_t unused1;
};
#pragma pack(pop)

enum {
    siReadPermission = 0,
    siWritePermission = 1
};

enum {
    noErr = 0,
    badUnitErr = -21,
    abortErr = -27,
    paramErr = -50,
    rfNumErr = -51,
    permErr = -54,
    memFullErr = -108,
    userCanceledErr = -128,
    notEnoughHardwareErr = -201,
    siNoSoundInHardware = -220,
    siBadSoundInDevice = -221,
    siNoBufferSpecified = -222,
    siInvalidCompression = -223,
    siHardDriveTooSlow = -224,
    siInvalidSampleRate = -225,
    siInvalidSampleSize = -226,
    siDeviceBusyErr = -227,
    siBadDeviceName = -228,
    siBadRefNum = -229,
    siInputDeviceErr = -230,
    siUnknownInfoType = -231,
    siUnknownQuality = -232
};

#define SI_FOURCC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

#define siActiveChannels      SI_FOURCC('c', 'h', 'a', 'c')
#define siAGCOnOff            SI_FOURCC('a', 'g', 'c', ' ')
#define siAsync               SI_FOURCC('a', 's', 'y', 'n')
#define siChannelAvailable    SI_FOURCC('c', 'h', 'a', 'v')
#define siCompressionAvailable SI_FOURCC('c', 'm', 'a', 'v')
#define siCompressionFactor   SI_FOURCC('c', 'm', 'f', 'a')
#define siCompressionType     SI_FOURCC('c', 'o', 'm', 'p')
#define siContinuous          SI_FOURCC('c', 'o', 'n', 't')
#define siDeviceBufferInfo    SI_FOURCC('d', 'b', 'i', 'n')
#define siDeviceConnected     SI_FOURCC('d', 'c', 'o', 'n')
#define siDeviceName          SI_FOURCC('n', 'a', 'm', 'e')
#define siHardwareBusy        SI_FOURCC('h', 'w', 'b', 's')
#define siInputGain           SI_FOURCC('g', 'a', 'i', 'n')
#define siInputSource         SI_FOURCC('s', 'o', 'u', 'r')
#define siInputSourceNames    SI_FOURCC('s', 'n', 'a', 'm')
#define siLevelMeterOnOff     SI_FOURCC('l', 'm', 'e', 't')
#define siNumberChannels      SI_FOURCC('c', 'h', 'a', 'n')
#define siPlayThruOnOff       SI_FOURCC('p', 'l', 't', 'h')
#define siRecordingQuality    SI_FOURCC('q', 'u', 'a', 'l')
#define siSampleRate          SI_FOURCC('s', 'r', 'a', 't')
#define siSampleRateAvailable SI_FOURCC('s', 'r', 'a', 'v')
#define siSampleSize          SI_FOURCC('s', 's', 'i', 'z')
#define siSampleSizeAvailable SI_FOURCC('s', 's', 'a', 'v')
#define siStereoInputGain     SI_FOURCC('s', 'g', 'a', 'i')
#define siTwosComplementOnOff SI_FOURCC('t', 'w', 'o', 's')

#define siCDQuality           SI_FOURCC('c', 'd', ' ', ' ')
#define siBestQuality         SI_FOURCC('b', 'e', 's', 't')
#define siBetterQuality       SI_FOURCC('b', 'e', 't', 'r')
#define siGoodQuality         SI_FOURCC('g', 'o', 'o', 'd')
#define siNoCompression       SI_FOURCC('N', 'O', 'N', 'E')

#endif
