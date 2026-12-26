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
/*
 * Register 1, loop through (play through): the codec passes its input on to its outputs. The bit is the one
 * Apple's own sound input driver for the 7100's codec sets for 'plth' (read in the ROM and in System 7.5.5).
 * On our 7500 / G3 codec: very likely the same, not measured. The public Linux header sound/ppc/awacs.h names
 * it MASK_LOOPTHRU (recalled, not read; no code is taken from it). Neither of D11E4's sound drivers writes it,
 * the emulator does nothing with it, and it has not been heard on a machine.
 */
#define AWACS_LOOP_THROUGH  0x040u
#define AWACS_START_REGISTER 0x082u /* registers 2 and 4 after initialisation: attenuation 2 on both sides */

/* One output buffer: 1024 frames of 16-bit stereo, what SoundPlugInInit tells the sound family. */
#define AWACS_PLAY_BYTES 0x1000u

/* The size of a write comes from the sender of the message: it must fit one output buffer. */
static inline int awacs_play_fits(uint32_t bytes)
{
    return bytes <= AWACS_PLAY_BYTES;
}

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

/*
 * Codec register 0, the input: gain of the left channel in bits 4-7 and of the right in bits 0-3 (1.5 dB a
 * step), and one bit for the source. HYPOTHESIS, all of it: these bit places are not in D11E4's drivers, the
 * emulator or a document at hand, and have not been checked on a machine.
 */
#define AWACS_INPUT_CD         0x200u
#define AWACS_INPUT_MICROPHONE 0x400u
#define AWACS_INPUT_LINE       0x800u

/* source: 0 none, 1 microphone, 2 CD, 3 line (kSoundSource* in sound_input_driver.h). */
static inline uint32_t awacs_input_register(uint32_t source, uint32_t gain_left, uint32_t gain_right)
{
    uint32_t r;

    if (gain_left > 15u) {
        gain_left = 15u;
    }
    if (gain_right > 15u) {
        gain_right = 15u;
    }
    r = (gain_left << 4) | gain_right;
    if (source == 1u) {
        r |= AWACS_INPUT_MICROPHONE;
    } else if (source == 2u) {
        r |= AWACS_INPUT_CD;
    } else if (source == 3u) {
        r |= AWACS_INPUT_LINE;
    }
    return r;
}

/*
 * Play through can feed the speaker back into the microphone, so the speaker is muted (register 1 bit 7).
 *   AWACS_FEEDBACK_AMIC (Power Mac 7100): as Apple's driver does, while bit 3 of the status byte (+6) is set.
 *     What that bit senses is not known. Apple also mutes all the time, without looking, when a sound component
 *     of type 'adio', subtype 'telc', is installed; what hardware that stands for is not known, and we do not
 *     look for it.
 *   AWACS_FEEDBACK_DBDMA (Power Mac 7500, Beige G3): the whole time play through is on. Apple's handling for
 *     these machines has not been read, so this is our own, cautious choice: play through is heard in
 *     headphones or on external speakers only.
 */
#define AWACS_FEEDBACK_AMIC        1u
#define AWACS_FEEDBACK_DBDMA       2u
#define AWACS_AMIC_STATUS_FEEDBACK 0x08u

static inline int awacs_feedback_mute(uint32_t machine, int thru, uint32_t status)
{
    return thru && (machine != AWACS_FEEDBACK_AMIC || (status & AWACS_AMIC_STATUS_FEEDBACK) != 0);
}

#endif
