/*
 * test_pdm_input_patch.c - the patch that gives D11E4's "AwacsPlugIn" its weak call to AwacsPDMInput. The
 * patched code is run by a small interpreter that knows only the instructions the patch adds, from each of the
 * three patched places back to D11E4's code, with the library absent (slot 0) and present.
 *
 * usage: test_pdm_input_patch <D11E4 disk image>   (the plug-in is read from it; skipped, exit 77, without it)
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"
#include "coplandhost/pef.h"
#include "pdm_input_patch.h"

#define CHECK(c)                                                             \
    do {                                                                     \
        if (!(c)) {                                                          \
            fprintf(stderr, "line %d: %s\n", __LINE__, #c);                  \
            g_bad = 1;                                                       \
        }                                                                    \
    } while (0)

static int g_bad;
static const uint8_t *g_code;
static uint32_t g_code_len, g_new_from;

enum { FRAME = 0x1000, APPLE_TOC = 0x2000, OUR_TOC = 0x3000, TVECT = 0x4000, ENTRY_POINT = 0x5000 };

static struct {
    uint32_t r[32], ctr, mem[0x6000 / 4];
    int eq, calls;
    uint32_t arg[6], answer, toc_in_call;
} m;

static uint32_t load(uint32_t at)
{
    CHECK(at % 4u == 0 && at < sizeof m.mem);
    return at < sizeof m.mem ? m.mem[at / 4u] : 0;
}

/* From a patched place until control is back in D11E4's code; returns where. */
static uint32_t run(uint32_t pc)
{
    uint32_t w, d, a, i, steps;
    int32_t imm;
    int left_apple = 0;

    for (steps = 0; steps < 200u; steps++) {
        if (left_apple && pc < g_new_from) {
            return pc;
        }
        left_apple |= pc >= g_new_from;
        CHECK(pc + 4u <= g_code_len);
        w = ch_rd32(g_code + pc);
        d = (w >> 21) & 31u;
        a = (w >> 16) & 31u;
        imm = (int16_t)(w & 0xFFFFu);
        if ((w >> 26) == 32u) {
            m.r[d] = load(m.r[a] + (uint32_t)imm);
        } else if ((w >> 26) == 36u) {
            m.mem[(m.r[a] + (uint32_t)imm) / 4u] = m.r[d];
        } else if ((w >> 26) == 14u) {
            m.r[d] = (a == 0 ? 0 : m.r[a]) + (uint32_t)imm;
        } else if ((w >> 26) == 11u) {
            m.eq = m.r[a] == (uint32_t)imm;
        } else if ((w >> 26) == 31u && ((w >> 1) & 0x3FFu) == 444u && d == ((w >> 11) & 31u)) {
            m.r[a] = m.r[d]; /* mr */
        } else if (w == 0x7C0903A6u) {
            m.ctr = m.r[0];
        } else if (w == 0x4E800421u) { /* bctrl: the library */
            CHECK(m.ctr == ENTRY_POINT && m.r[2] == OUR_TOC);
            m.calls++;
            for (i = 0; i < 6u; i++) {
                m.arg[i] = m.r[3u + i];
            }
            for (i = 3; i <= 12u; i++) {
                m.r[i] = 0xDEADBEEFu; /* a call keeps none of them */
            }
            m.r[0] = 0xDEADBEEFu;
            m.r[3] = m.answer;
        } else if ((w >> 26) == 16u) { /* bc on cr0 eq */
            if (((w >> 21) & 31u) == 12u ? m.eq : !m.eq) {
                pc += (uint32_t)(int32_t)(int16_t)(w & 0xFFFCu);
                continue;
            }
        } else if ((w >> 26) == 18u && (w & 3u) == 0) {
            pc += (uint32_t)((int32_t)(w << 6) >> 6 & ~3);
            continue;
        } else {
            fprintf(stderr, "unknown instruction %08X at %X\n", (unsigned)w, (unsigned)pc);
            g_bad = 1;
            return 0;
        }
        pc += 4u;
    }
    fprintf(stderr, "the added code does not come back\n");
    g_bad = 1;
    return 0;
}

/* The plug-in's data fork from the disk; 0 when there is no image. */
static int read_plugin(const char *image, ch_buf *out)
{
    FILE *f = fopen(image, "rb");
    ch_hfs v;
    ch_hfs_file *files;
    const ch_hfs_file *ent;
    size_t n;

    if (f == NULL) {
        return 0;
    }
    fclose(f);
    ch_hfs_open(image, &v);
    n = ch_hfs_catalog(&v, &files);
    ent = ch_hfs_find(files, n, ":Hardware Support:AwacsPlugIn");
    ch_hfs_read_fork(&v, ent->d_exts, ent->d_lg_len, out);
    ch_hfs_free_catalog(files, n);
    ch_hfs_close(&v);
    return 1;
}

static void prepare(int32_t slot, int present, uint32_t answer)
{
    memset(&m, 0, sizeof m);
    m.r[1] = FRAME;
    m.r[2] = APPLE_TOC;
    m.mem[(APPLE_TOC + (uint32_t)slot) / 4u] = present ? TVECT : 0;
    m.mem[TVECT / 4] = ENTRY_POINT;
    m.mem[TVECT / 4 + 1] = OUR_TOC;
    m.mem[(FRAME + 88) / 4] = 0x73726174u; /* selector */
    m.mem[(FRAME + 92) / 4] = 0x11112222u;
    m.mem[(FRAME + 96) / 4] = 0x33334444u;
    m.mem[(FRAME + 104) / 4] = 0x55556666u; /* Init's entry */
    m.answer = answer;
}

int main(int argc, char **argv)
{
    ch_buf in, out;
    ch_pef_linkage l;
    int32_t slot;
    uint32_t added, code_off, i, differ = 0;
    char err[160];

    if (argc < 2 || !read_plugin(argv[1], &in)) {
        fprintf(stderr, "skipped: no D11E4 disk image\n");
        return 77;
    }
    ch_pdm_input_patch(in.p, in.len, &out, &slot, &added);
    CHECK(ch_pef_linkage_read(out.p, out.len, &l, err, sizeof err) == 0);
    ch_pef_linkage_free(&l);
    code_off = ch_rd32(out.p + 40 + 20);
    g_code = out.p + code_off;
    g_code_len = ch_rd32(out.p + 40 + 8);
    g_new_from = added;

    /* D11E4's own code is as before but for the three branches */
    for (i = 0; i < added; i += 4u) {
        if (ch_rd32(g_code + i) != ch_rd32(in.p + ch_rd32(in.p + 40 + 20) + i)) {
            CHECK(i == PDM_SITE_INIT_END || i == PDM_SITE_SET_START || i == PDM_SITE_SET_END);
            differ++;
        }
    }
    CHECK(differ == 3u);

    /* without the library: only the replaced instruction runs */
    prepare(slot, 0, 0);
    m.r[3] = 77;
    CHECK(run(PDM_SITE_INIT_END) == PDM_SITE_INIT_END + 4u && m.calls == 0 && m.r[3] == 0);
    prepare(slot, 0, 0);
    CHECK(run(PDM_SITE_SET_START) == PDM_SITE_SET_START + 4u && m.calls == 0 && m.r[3] == 0x73726174u);
    prepare(slot, 0, 0);
    m.r[3] = 38;
    CHECK(run(PDM_SITE_SET_END) == PDM_SITE_SET_END + 4u && m.calls == 0 && m.r[3] == 38 &&
          m.r[1] == FRAME + 64u && m.r[2] == APPLE_TOC);

    /* with it */
    prepare(slot, 1, 99);
    CHECK(run(PDM_SITE_INIT_END) == PDM_SITE_INIT_END + 4u && m.calls == 1 && m.r[3] == 0);
    CHECK(m.arg[0] == 0 && m.arg[1] == 0x55556666u && m.arg[4] == APPLE_TOC && m.r[2] == APPLE_TOC);
    prepare(slot, 1, 0);
    CHECK(run(PDM_SITE_SET_START) == PDM_SITE_SET_START + 4u && m.calls == 1 && m.r[3] == 0x73726174u);
    CHECK(m.arg[0] == 1 && m.arg[1] == 0x73726174u && m.arg[2] == 0x11112222u && m.arg[3] == 0x33334444u &&
          m.arg[4] == APPLE_TOC && m.r[2] == APPLE_TOC);
    /* a refusal goes to the end of the routine, through the third place */
    prepare(slot, 1, (uint32_t)-225);
    CHECK(run(PDM_SITE_SET_START) == PDM_SITE_SET_END && m.r[3] == (uint32_t)-225 && m.r[2] == APPLE_TOC);
    prepare(slot, 1, 5);
    m.r[3] = 38;
    CHECK(run(PDM_SITE_SET_END) == PDM_SITE_SET_END + 4u && m.calls == 1 && m.r[3] == 5 &&
          m.r[1] == FRAME + 64u && m.r[2] == APPLE_TOC);
    CHECK(m.arg[0] == 2 && m.arg[1] == 0x73726174u && m.arg[2] == 0x11112222u && m.arg[3] == 0x33334444u &&
          m.arg[4] == APPLE_TOC && m.arg[5] == 38);

    ch_buf_free(&in);
    ch_buf_free(&out);
    return g_bad;
}
