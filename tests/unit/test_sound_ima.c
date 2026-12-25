/* Host test of the IMA 4:1 encoder and its headers (source/copland/system/sound_ima.c). The decoder here is
 * written on its own from the format's description and shares no code or table with the encoder's file. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sound_ima.h"

static int g_bad;
#define CHECK(x) do { if (!(x)) { g_bad++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

#define MOST 8192u

static uint8_t g_pcm[MOST * 4u], g_coded[(MOST / 64u + 1u) * 68u];
static int16_t g_in[2][MOST], g_out[2][MOST + 64u];

static int step_size(int index)
{
    static const int table[89] = {
        7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88,
        97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
        724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660,
        4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818,
        18500, 20350, 22385, 24623, 27086, 29794, 32767};

    return table[index];
}

/* Decodes packets of one or two channels. *jump: the largest gap between the predictor a packet starts from
 * and the one the packet before it ended on. */
static void decode(const uint8_t *p, uint32_t packets, uint32_t channels, int *jump)
{
    uint32_t n, c, i;
    int last[2] = {0, 0};

    *jump = 0;
    for (n = 0; n < packets; n++) {
        for (c = 0; c < channels; c++, p += 34) {
            int word = p[0] << 8 | p[1];
            int pred = (int16_t)(uint16_t)(word & 0xFF80), index = word & 0x7F;

            CHECK(index <= 88);
            index = index > 88 ? 88 : index;
            if (abs(pred - last[c]) > *jump) {
                *jump = abs(pred - last[c]);
            }
            for (i = 0; i < 64; i++) {
                int code = (p[2 + i / 2] >> (4 * (i & 1))) & 15;
                int step = step_size(index);
                /* (code magnitude + 1/2) * step / 4, each part cut short as a whole number */
                int diff = step / 8 + ((code & 4) != 0 ? step : 0) + ((code & 2) != 0 ? step / 2 : 0) +
                           ((code & 1) != 0 ? step / 4 : 0);

                pred += (code & 8) != 0 ? -diff : diff;
                pred = pred > 32767 ? 32767 : pred < -32768 ? -32768 : pred;
                index += (code & 7) < 4 ? -1 : 2 * ((code & 7) - 3);
                index = index < 0 ? 0 : index > 88 ? 88 : index;
                g_out[c][n * 64 + i] = (int16_t)pred;
            }
            last[c] = pred;
        }
    }
}

static void lay_out(uint32_t frames, uint32_t channels)
{
    uint32_t i, c;

    for (i = 0; i < frames; i++) {
        for (c = 0; c < channels; c++) {
            uint16_t v = (uint16_t)g_in[c][i];

            g_pcm[2u * (i * channels + c)] = (uint8_t)(v >> 8);
            g_pcm[2u * (i * channels + c) + 1u] = (uint8_t)v;
        }
    }
}

/* Encodes, decodes and returns the signal-to-error ratio of the worse channel in whole units (energy of the
 * signal over energy of the error), and the largest error after the first packet. */
static double round_trip(uint32_t frames, uint32_t channels, int *worst)
{
    SIImaState state[2] = {{0, 0}, {0, 0}};
    uint32_t i, c, bytes, packets = si_ima_packets(frames);
    double ratio = 1e30;
    int jump;

    lay_out(frames, channels);
    memset(g_coded, 0xEE, sizeof g_coded);
    bytes = si_ima_encode(state, g_pcm, frames, channels, g_coded);
    CHECK(bytes == packets * channels * 34u);
    CHECK(bytes == sizeof g_coded || g_coded[bytes] == 0xEE);
    decode(g_coded, packets, channels, &jump);
    CHECK(jump < 128); /* a packet's header drops at most the predictor's low 7 bits */
    *worst = 0;
    for (c = 0; c < channels; c++) {
        double signal = 0, error = 0;

        for (i = 0; i < frames; i++) {
            int e = g_in[c][i] - g_out[c][i];

            signal += (double)g_in[c][i] * g_in[c][i];
            error += (double)e * e;
            if (i >= 64u && abs(e) > *worst) {
                *worst = abs(e);
            }
        }
        if (error != 0 && signal / error < ratio) {
            ratio = signal / error;
        }
    }
    return ratio;
}

/* A sine by rotating a point, so that no maths library is needed. */
static void tone(int16_t *out, uint32_t frames, double cos_step, double sin_step, double amplitude)
{
    double x = 1.0, y = 0.0;
    uint32_t i;

    for (i = 0; i < frames; i++) {
        double nx = x * cos_step - y * sin_step, v = y * amplitude;

        out[i] = (int16_t)v;
        y = x * sin_step + y * cos_step;
        x = nx;
    }
}

/* 1000 Hz and 500 Hz at 22050 */
#define COS_1000 0.9597949779
#define SIN_1000 0.2807023392
#define COS_500  0.9898669000
#define SIN_500  0.1419960000

static void test_signals(void)
{
    uint32_t i;
    int worst;
    double ratio;

    memset(g_in, 0, sizeof g_in);
    ratio = round_trip(4096, 1, &worst);
    CHECK(worst == 0 && ratio > 1e29); /* silence comes back exactly */

    tone(g_in[0], 8192, COS_1000, SIN_1000, 16384.0);
    ratio = round_trip(8192, 1, &worst);
    printf("sine mono: ratio %.0f, worst %d\n", ratio, worst);
    CHECK(ratio > 300.0 && worst < 3000);

    tone(g_in[1], 8192, COS_500, SIN_500, 16384.0);
    ratio = round_trip(8192, 2, &worst);
    printf("sine stereo: ratio %.0f, worst %d\n", ratio, worst);
    CHECK(ratio > 300.0 && worst < 3000);

    /* the channels do not mix: with the right one silent it comes back silent */
    memset(g_in[1], 0, sizeof g_in[1]);
    (void)round_trip(640, 2, &worst);
    for (i = 0; i < 640u; i++) {
        CHECK(g_out[1][i] == 0);
    }

    /* full scale, held and then swung from one end to the other every 64 samples */
    for (i = 0; i < 4096u; i++) {
        g_in[0][i] = (int16_t)32767;
    }
    (void)round_trip(4096, 1, &worst);
    CHECK(worst < 600);
    for (i = 0; i < 4096u; i++) {
        g_in[0][i] = (int16_t)-32768;
    }
    (void)round_trip(4096, 1, &worst);
    CHECK(worst < 600);
    for (i = 0; i < 4096u; i++) {
        g_in[0][i] = (int16_t)((i / 64u) % 2u != 0 ? -32768 : 32767);
    }
    ratio = round_trip(4096, 1, &worst);
    printf("full-scale square: ratio %.0f, worst %d\n", ratio, worst);
    CHECK(ratio > 2.0); /* the jumps themselves cannot be followed in one sample */
}

static void test_short_last(void)
{
    static const uint32_t lengths[] = {1, 2, 63, 64, 65, 127, 129, 1000};
    uint32_t n, i;
    int worst;

    for (n = 0; n < sizeof lengths / sizeof lengths[0]; n++) {
        uint32_t frames = lengths[n], whole = si_ima_packets(frames) * 64u;

        for (i = 0; i < MOST; i++) {
            g_in[0][i] = (int16_t)(i < frames ? 8000 : -30000); /* what is after the end is not read */
        }
        (void)round_trip(frames, 1, &worst);
        for (i = whole > 64u ? whole - 1u : frames + 40u; i < whole; i++) {
            CHECK(abs(g_out[0][i] - 8000) < 600);
        }
    }
    CHECK(si_ima_packets(0) == 0 && si_ima_packets(64) == 1 && si_ima_packets(65) == 2);
    CHECK(si_ima_packets(0xFFFFFFFFu) == 0x04000000u);
}

/* In pieces and in place give the bytes that one call into another buffer gives. */
static void test_pieces(void)
{
    static uint8_t whole[sizeof g_coded], place[MOST * 4u];
    SIImaState a[2] = {{0, 0}, {0, 0}}, b[2] = {{0, 0}, {0, 0}}, c[2] = {{0, 0}, {0, 0}};
    uint32_t channels, bytes, done, out;

    for (channels = 1; channels <= 2u; channels++) {
        uint32_t frames = 3001;

        tone(g_in[0], frames, COS_1000, SIN_1000, 30000.0);
        tone(g_in[1], frames, COS_500, SIN_500, 12000.0);
        lay_out(frames, channels);
        memset(a, 0, sizeof a);
        memset(b, 0, sizeof b);
        memset(c, 0, sizeof c);
        bytes = si_ima_encode(a, g_pcm, frames, channels, whole);
        memcpy(place, g_pcm, frames * 2u * channels);
        CHECK(si_ima_encode(b, place, frames, channels, place) == bytes);
        CHECK(memcmp(place, whole, bytes) == 0);
        for (done = 0, out = 0; done < frames; done += 640u) {
            uint32_t n = frames - done < 640u ? frames - done : 640u;

            out += si_ima_encode(c, g_pcm + done * 2u * channels, n, channels, g_coded + out);
        }
        CHECK(out == bytes && memcmp(g_coded, whole, bytes) == 0);
    }
}

static uint32_t be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void test_headers(void)
{
    uint8_t h[SI_IMA_AIFC_BYTES + 1], s[SI_IMA_SND_BYTES + 1];
    static const uint8_t rate22[10] = {0x40, 0x0D, 0xAC, 0x44, 0, 0, 0, 0, 0, 0};

    h[SI_IMA_AIFC_BYTES] = 0xEE;
    si_ima_aifc_header(h, 2, 22050u << 16, 10);
    CHECK(h[SI_IMA_AIFC_BYTES] == 0xEE);
    CHECK(memcmp(h, "FORM", 4) == 0 && be32(h + 4) == SI_IMA_AIFC_BYTES - 8u + 680u);
    CHECK(memcmp(h + 8, "AIFCFVER", 8) == 0 && be32(h + 16) == 4 && be32(h + 20) == 0xA2805140u);
    CHECK(memcmp(h + 24, "COMM", 4) == 0 && be32(h + 28) == 30);
    CHECK(h[33] == 2 && be32(h + 34) == 10 && h[39] == 16 && memcmp(h + 40, rate22, 10) == 0);
    CHECK(memcmp(h + 50, "ima4\007IMA 4:1", 12) == 0);
    CHECK(memcmp(h + 62, "SSND", 4) == 0 && be32(h + 66) == 688 && be32(h + 70) == 0 && be32(h + 74) == 0);

    s[SI_IMA_SND_BYTES] = 0xEE;
    si_ima_snd_header(s, 1, 22050u << 16, 60, 345);
    CHECK(s[SI_IMA_SND_BYTES] == 0xEE);
    CHECK(s[1] == 1 && s[3] == 1 && s[5] == 5 && be32(s + 6) == 0x80u && s[11] == 1);
    CHECK(s[12] == 0x80 && s[13] == 0x51 && be32(s + 16) == 20);
    CHECK(be32(s + 20) == 0 && be32(s + 24) == 1 && be32(s + 28) == 22050u << 16);
    CHECK(s[40] == 0xFE && s[41] == 60 && be32(s + 42) == 345 && memcmp(s + 46, rate22, 10) == 0);
    CHECK(memcmp(s + 60, "ima4", 4) == 0 && s[76] == 0xFF && s[77] == 0xFF && s[83] == 16);
}

int main(void)
{
    test_signals();
    test_short_last();
    test_pieces();
    test_headers();
    printf(g_bad ? "FAILED %d\n" : "sound_ima: all tests passed\n", g_bad);
    return g_bad != 0;
}
