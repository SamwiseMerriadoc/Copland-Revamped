/*
 * sound_family.h - calls of the "SoundFPI" library: D11E4's five output calls and the two own calls for
 * the output settings (main volume, mute and the other settings of the sound output plug-in).
 */
#ifndef COPLAND_SOUND_FAMILY_H
#define COPLAND_SOUND_FAMILY_H

#include <stdint.h>

#define SOUND_FOURCC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))
#define SOUND_SEL_VOLUME       SOUND_FOURCC('h', 'v', 'o', 'l')
#define SOUND_SEL_MUTE         SOUND_FOURCC('h', 'm', 'u', 't')
#define SOUND_SEL_SPEAKER_MUTE SOUND_FOURCC('s', 'm', 'u', 't')
#define SOUND_SEL_PHONE_MUTE   SOUND_FOURCC('p', 'm', 'u', 't')
#define SOUND_SEL_CHANNELS     SOUND_FOURCC('c', 'h', 'a', 'n')
#define SOUND_SEL_SAMPLE_SIZE  SOUND_FOURCC('s', 's', 'i', 'z')

#define SOUND_FULL_VOLUME 0x01000100u

/* Both calls take and return plain numbers: a volume as the Sound Manager's two 16-bit channels, a mute
 * as 0 or 1, a channel count, a sample size. */
int32_t SoundFamilySetOutputInfo(uint32_t selector, uint32_t value);
int32_t SoundFamilyGetOutputInfo(uint32_t selector, uint32_t *value); /* volume and mute only */

int32_t SoundFamilyOpenOutput(const uint32_t *parameters, uint32_t *output);
int32_t SoundFamilyCloseOutput(uint32_t output);
int32_t SoundFamilyStartOutput(uint32_t output);
int32_t SoundFamilyStopOutput(uint32_t output);
int32_t SoundFamilyWriteOutput(uint32_t output, uint32_t a, uint32_t b);
int32_t SoundFPI_Init(const void *initBlock);
/* sound input: sound_input_driver.h */
int32_t SoundFamilyRecord(uint32_t request, const uint32_t *parameters, void *reply, uint32_t *replySize);

#endif
