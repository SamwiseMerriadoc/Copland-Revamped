/*
 * IMA 4:1 ('ima4') sound: our own encoder and the two headers around it (sound_ima.c). No Toolbox call.
 *
 * A packet is 34 bytes and holds 64 samples of one channel; the channels' packets alternate, left first. Its
 * first two bytes, big-endian: the predictor's top 9 bits, then the step index (7 bits). The other 32 bytes hold
 * one 4-bit code for each sample, the first of two in the low half of a byte.
 */
#ifndef COPLAND_SOUND_IMA_H
#define COPLAND_SOUND_IMA_H

#include <stddef.h>
#include <stdint.h>

#define SI_IMA_FRAMES       64u /* samples of one channel in a packet */
#define SI_IMA_PACKET       34u /* bytes of a packet */
#define SI_IMA_AIFC_BYTES   78u /* everything before the packets of an AIFF-C file */
#define SI_IMA_SND_BYTES    84u /* everything before the packets of a 'snd ' resource */

typedef struct {
    int32_t predictor, index; /* both 0 before a channel's first packet */
} SIImaState;

/* Packets per channel for this many sample frames: the last one may be part silence. */
uint32_t si_ima_packets(uint32_t frames);

/*
 * Encodes 16-bit big-endian two's complement samples, interleaved when channels is 2. A short last packet is
 * filled up with each channel's last sample. out takes si_ima_packets(frames) * 34 * channels bytes, which this
 * returns. out may start at or before pcm in the same buffer: a packet's samples are read before it is written.
 * state: one for each channel, carried from one call to the next; only the last call may have frames that are not
 * a multiple of 64.
 */
uint32_t si_ima_encode(SIImaState *state, const uint8_t *pcm, uint32_t frames, uint32_t channels, uint8_t *out);

/* out: SI_IMA_AIFC_BYTES. rate: 16.16 Hertz. packets: per channel. */
void si_ima_aifc_header(uint8_t *out, uint32_t channels, uint32_t rate, uint32_t packets);
/* out: SI_IMA_SND_BYTES. A format 1 'snd ' with one bufferCmd and a compressed sound header. */
void si_ima_snd_header(uint8_t *out, uint32_t channels, uint32_t rate, uint32_t base_note, uint32_t packets);

#endif
