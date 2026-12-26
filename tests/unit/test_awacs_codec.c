/*
 * test_awacs_codec.c - the volume and mute arithmetic of the AWACS / Screamer sound plug-in (awacs_codec.h).
 * The expected values are written out: 1.5 dB a step, 0x0100 = full, high half = right channel (bits 0-3).
 */
#include <stdio.h>

#include "../../include/copland/awacs_codec.h"

static int g_bad;

static void eq(const char *what, uint32_t got, uint32_t want)
{
    if (got != want) {
        fprintf(stderr, "%s: got %#x, expected %#x\n", what, (unsigned)got, (unsigned)want);
        g_bad = 1;
    }
}

int main(void)
{
    uint32_t v, last = 15;

    eq("att full", awacs_attenuation(0x100), 0);
    eq("att above full", awacs_attenuation(0xFFFF), 0);
    eq("att three quarters", awacs_attenuation(0xC0), 4);
    eq("att half", awacs_attenuation(0x80), 7);
    eq("att quarter", awacs_attenuation(0x40), 11);
    eq("att zero", awacs_attenuation(0), 15);
    for (v = 0; v <= 0x100; v++) {
        uint32_t a = awacs_attenuation(v);
        if (a > last) {
            eq("att must not rise with the volume", a, last);
        }
        last = a;
    }
    eq("reg full", awacs_volume_register(0x01000100u), 0);
    eq("reg half", awacs_volume_register(0x00800080u), 0x1C7);
    eq("reg zero", awacs_volume_register(0), 0x3CF);
    eq("reg left only (low half)", awacs_volume_register(0x00000100u), 0x00F);
    eq("reg right only (high half)", awacs_volume_register(0x01000000u), 0x3C0);
    eq("mute none", awacs_mute_register(0x01000100u, 0x01000100u, 0, 0), 0);
    eq("mute headphones", awacs_mute_register(0x01000100u, 0x01000100u, 1, 0), 0x200);
    eq("mute speaker", awacs_mute_register(0x01000100u, 0x01000100u, 0, 1), 0x080);
    eq("mute by zero volume", awacs_mute_register(0, 0, 0, 0), 0x280);
    eq("one channel zero does not mute", awacs_mute_register(0x00000100u, 0x01000000u, 0, 0), 0);
    /* the input register: gains left 4-7, right 0-3, one source bit (bit places are a HYPOTHESIS) */
    eq("in none", awacs_input_register(0, 0, 0), 0);
    eq("in microphone", awacs_input_register(1, 15, 1), 0x4F1);
    eq("in CD", awacs_input_register(2, 1, 15), 0x21F);
    eq("in line", awacs_input_register(3, 8, 8), 0x888);
    eq("in clamped", awacs_input_register(0, 99, 16), 0x0FF);
    /* play through and the speaker: 7100 while status bit 3 is set, 7500 / G3 the whole time */
    /* a write: one output buffer at most */
    eq("play 0", (uint32_t)awacs_play_fits(0), 1);
    eq("play 0xFFF", (uint32_t)awacs_play_fits(0xFFF), 1);
    eq("play 0x1000", (uint32_t)awacs_play_fits(0x1000), 1);
    eq("play 0x1001", (uint32_t)awacs_play_fits(0x1001), 0);
    eq("play 0x80000000", (uint32_t)awacs_play_fits(0x80000000u), 0);
    eq("play 0xFFFFFFFF", (uint32_t)awacs_play_fits(0xFFFFFFFFu), 0);
    eq("feedback off", awacs_feedback_mute(AWACS_FEEDBACK_AMIC, 0, 0xFF), 0);
    eq("feedback off, 7500", awacs_feedback_mute(AWACS_FEEDBACK_DBDMA, 0, 0xFF), 0);
    eq("feedback 7100, bit 3", awacs_feedback_mute(AWACS_FEEDBACK_AMIC, 1, 0x08), 1);
    eq("feedback 7100, other bits", awacs_feedback_mute(AWACS_FEEDBACK_AMIC, 1, 0xF7), 0);
    eq("feedback 7500 / G3", awacs_feedback_mute(AWACS_FEEDBACK_DBDMA, 1, 0), 1);
    return g_bad;
}
