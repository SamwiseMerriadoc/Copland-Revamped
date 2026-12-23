/*
 * awacs_codec.h - the volume and mute arithmetic of the AWACS / Screamer codec (Power Mac 7500, Beige G3).
 *
 * Codec registers: 1 = mutes (bit 9 headphones, bit 7 speaker), 2 = headphone and 4 = speaker attenuation
 * (left channel in bits 6-9, right in bits 0-3, 1.5 dB a step). A Sound Manager volume holds two 16-bit
 * channels with 0x0100 = full: the RIGHT channel in the high half, the left in the low half, as the system's
 * own mixer reads them. (D11E4's Power Mac 7100 sound driver puts them the other way round.)
 */
#ifndef COPLAND_AWACS_CODEC_H
#define COPLAND_AWACS_CODEC_H

#include <stdint.h>

#define AWACS_FULL_VOLUME   0x0100u
#define AWACS_MUTE_HEADPHONE 0x200u
#define AWACS_MUTE_SPEAKER  0x080u
#define AWACS_START_REGISTER 0x082u /* registers 2 and 4 after initialisation: attenuation 2 on both sides */

/* One channel: 0x0100 and above = 0 (loudest), 0 = 15 (quietest step). */
static inline uint32_t awacs_attenuation(uint32_t v)
{
    if (v > AWACS_FULL_VOLUME) {
        v = AWACS_FULL_VOLUME;
    }
    return 15u - (v * 15u + 128u) / 256u;
}

/* Value of register 2 or 4 for a stereo volume. */
static inline uint32_t awacs_volume_register(uint32_t volume)
{
    return (awacs_attenuation(volume & 0xFFFFu) << 6) | awacs_attenuation(volume >> 16);
}

/* Value of register 1. An output is muted by its mute switch, or when both its channels are zero. */
static inline uint32_t awacs_mute_register(uint32_t hp_volume, uint32_t spk_volume, int hp_mute, int spk_mute)
{
    uint32_t r = 0;

    if (hp_mute || hp_volume == 0) {
        r |= AWACS_MUTE_HEADPHONE;
    }
    if (spk_mute || spk_volume == 0) {
        r |= AWACS_MUTE_SPEAKER;
    }
    return r;
}

#endif
