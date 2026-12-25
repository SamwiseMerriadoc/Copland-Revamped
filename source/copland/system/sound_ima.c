/*
 * IMA 4:1 ('ima4') encoder and headers (include/copland/sound_ima.h), written from the format's public
 * description. It runs in the program's own task, never on an interrupt. No Toolbox call, no memory asked for:
 * about 400 bytes of stack.
 */
#include "sound_ima.h"

static const uint16_t kStep[89] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,    28,
    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
    130,   143,   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,   494,
    544,   598,   658,   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
    2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,
    9493,  10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
static const int8_t kIndexStep[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

static int32_t sample_at(const uint8_t *p)
{
    int32_t v = (int32_t)(((uint32_t)p[0] << 8) | p[1]);

    return v >= 0x8000 ? v - 0x10000 : v;
}

uint32_t si_ima_packets(uint32_t frames)
{
    return frames / SI_IMA_FRAMES + (frames % SI_IMA_FRAMES != 0 ? 1u : 0u);
}

/* One packet from 64 samples. */
static void packet(SIImaState *s, const int16_t *in, uint8_t *out)
{
    /* the header keeps only the predictor's top 9 bits, so the encoder starts from those too */
    uint32_t top = (uint32_t)s->predictor & 0xFF80u;
    int32_t pred = top >= 0x8000u ? (int32_t)top - 0x10000 : (int32_t)top;
    int32_t index = s->index;
    uint32_t i;

    out[0] = (uint8_t)(top >> 8);
    out[1] = (uint8_t)(top | (uint32_t)index);
    for (i = 0; i < SI_IMA_FRAMES; i++) {
        int32_t step = kStep[index], diff = (int32_t)in[i] - pred, made = step >> 3;
        uint32_t code = 0;

        if (diff < 0) {
            code = 8;
            diff = -diff;
        }
        if (diff >= step) {
            code |= 4u;
            diff -= step;
            made += step;
        }
        if (diff >= step >> 1) {
            code |= 2u;
            diff -= step >> 1;
            made += step >> 1;
        }
        if (diff >= step >> 2) {
            code |= 1u;
            made += step >> 2;
        }
        pred += (code & 8u) != 0 ? -made : made;
        if (pred > 32767) {
            pred = 32767;
        } else if (pred < -32768) {
            pred = -32768;
        }
        index += kIndexStep[code & 7u];
        if (index < 0) {
            index = 0;
        } else if (index > 88) {
            index = 88;
        }
        if ((i & 1u) == 0) {
            out[2u + i / 2u] = (uint8_t)code;
        } else {
            out[2u + i / 2u] |= (uint8_t)(code << 4);
        }
    }
    s->predictor = pred;
    s->index = index;
}

uint32_t si_ima_encode(SIImaState *state, const uint8_t *pcm, uint32_t frames, uint32_t channels, uint8_t *out)
{
    int16_t block[2][SI_IMA_FRAMES];
    uint32_t done = 0, written = 0;

    while (done < frames) {
        uint32_t n = frames - done < SI_IMA_FRAMES ? frames - done : SI_IMA_FRAMES;
        const uint8_t *in = pcm + (size_t)done * 2u * channels;
        uint32_t i, c;

        /* all of the group is read before any of it is written */
        for (c = 0; c < channels; c++) {
            for (i = 0; i < SI_IMA_FRAMES; i++) {
                block[c][i] = (int16_t)sample_at(in + 2u * ((i < n ? i : n - 1u) * channels + c));
            }
        }
        for (c = 0; c < channels; c++) {
            packet(&state[c], block[c], out + written);
            written += SI_IMA_PACKET;
        }
        done += n;
    }
    return written;
}

static void put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, v >> 16);
    put16(p + 2, v);
}

static void put_code(uint8_t *p, const char *code)
{
    uint32_t i;

    for (i = 0; i < 4u; i++) {
        p[i] = (uint8_t)code[i];
    }
}

/* A 16.16 rate as an IEEE 80-bit number. */
static void put_extended(uint8_t *p, uint32_t rate)
{
    uint32_t exponent = 16383u + 15u, mantissa = rate;

    while (mantissa != 0 && (mantissa & 0x80000000u) == 0) {
        mantissa <<= 1;
        exponent--;
    }
    put16(p, mantissa != 0 ? exponent : 0u);
    put32(p + 2, mantissa);
    put32(p + 6, 0);
}

void si_ima_aifc_header(uint8_t *out, uint32_t channels, uint32_t rate, uint32_t packets)
{
    static const char name[] = "\007IMA 4:1"; /* a Pascal string; with its count an even length */
    uint32_t data = packets * channels * SI_IMA_PACKET, i;

    put_code(out, "FORM");
    put32(out + 4, SI_IMA_AIFC_BYTES - 8u + data);
    put_code(out + 8, "AIFC");
    put_code(out + 12, "FVER");
    put32(out + 16, 4);
    put32(out + 20, 0xA2805140u); /* the version of AIFF-C there is */
    put_code(out + 24, "COMM");
    put32(out + 28, 30);
    put16(out + 32, channels);
    put32(out + 34, packets); /* for 'ima4' the frame count is in packets */
    put16(out + 38, 16);
    put_extended(out + 40, rate);
    put_code(out + 50, "ima4");
    for (i = 0; i < 8u; i++) {
        out[54u + i] = (uint8_t)name[i];
    }
    put_code(out + 62, "SSND");
    put32(out + 66, 8u + data);
    put32(out + 70, 0); /* offset */
    put32(out + 74, 0); /* block size */
}

void si_ima_snd_header(uint8_t *out, uint32_t channels, uint32_t rate, uint32_t base_note, uint32_t packets)
{
    uint8_t *h = out + 20;
    uint32_t i;

    for (i = 0; i < SI_IMA_SND_BYTES; i++) {
        out[i] = 0;
    }
    put16(out, 1);                                  /* format 1 */
    put16(out + 2, 1);                              /* one synthesizer */
    put16(out + 4, 5);                              /* sampledSynth */
    put32(out + 6, channels == 2u ? 0xC0u : 0x80u); /* initStereo or initMono */
    put16(out + 10, 1);                             /* one command */
    put16(out + 12, 0x8051u);                       /* bufferCmd, with data offset */
    put32(out + 16, 20);
    put32(h + 4, channels);
    put32(h + 8, rate);
    h[20] = 0xFE; /* cmpSH */
    h[21] = (uint8_t)base_note;
    put32(h + 22, packets);
    put_extended(h + 26, rate);
    put_code(h + 40, "ima4");
    put16(h + 56, 0xFFFFu); /* compression ID -1: fixed compression, named by the format */
    put16(h + 62, 16);
}
