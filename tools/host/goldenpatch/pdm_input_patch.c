/*
 * pdm_input_patch.c - sound input for the Power Mac 7100 beside D11E4's sound plug-in.
 *
 * "AwacsPlugIn" stays the fragment the sound family loads. It gets one WEAK import, the routine AwacsPDMInput
 * of the library of that name (source/copland/drivers/awacs_pdm_input.c, a 'maxb' file in "System
 * Libraries"), and three branches to code added behind its own. Each piece of added code does nothing but run
 * the instruction it replaced when the import's slot is 0, so without the library the plug-in works as before;
 * no instruction of its output code is changed.
 *
 * AwacsPDMInput(what, a, b, c, toc, result): see awacs_pdm_input.c. At the three places the arguments of the
 * routine we are in are still in its frame: SoundPlugInInit keeps the registry entry at r1+104;
 * SoundPlugInSetInfo keeps selector, info and third argument at r1+88, +92, +96. Both save the link register
 * in their caller's frame, so a call of our own may use it, and r1+20 is their slot for r2 around calls.
 */
#include "pdm_input_patch.h"

#include <string.h>

#include "coplandhost/pef.h"
#include "coplandhost/sha256.h"

#define CMPWI_R12_0 0x2C0C0000u
#define BEQ(skip)   (0x41820000u | (uint32_t)((skip) * 4)) /* forward, in instructions */
#define BNE_TO(from, to) (0x40820000u | (((to) - (from)) & 0xFFFCu))
#define MTCTR_R0    0x7C0903A6u
#define BCTRL       0x4E800421u
#define CALL_WORDS  6u /* stw r2 .. lwz r2 */

typedef struct {
    uint32_t w[64];
    uint32_t n, base; /* base: code offset of w[0] */
    int32_t slot;
} stubs;

static void word(stubs *s, uint32_t w)
{
    s->w[s->n++] = w;
}

static uint32_t here(const stubs *s)
{
    return s->base + 4u * s->n;
}

/* if the slot is 0, skip the next 'skip' instructions */
static void test_slot(stubs *s, uint32_t skip)
{
    word(s, ch_ppc_lwz(12, s->slot, 2));
    word(s, CMPWI_R12_0);
    word(s, BEQ(skip + 1u));
}

/* through the transition vector in r12 */
static void call(stubs *s)
{
    word(s, ch_ppc_stw(2, 20, 1));
    word(s, ch_ppc_lwz(0, 0, 12));
    word(s, ch_ppc_lwz(2, 4, 12));
    word(s, MTCTR_R0);
    word(s, BCTRL);
    word(s, ch_ppc_lwz(2, 20, 1));
}

static void jump(stubs *s, uint32_t to)
{
    word(s, ch_ppc_branch(here(s), to, 0));
}

void ch_pdm_input_patch(const uint8_t *pef, size_t len, ch_buf *out, int32_t *slot_out, uint32_t *code_end)
{
    static const uint32_t sites[3] = { PDM_SITE_INIT_END, PDM_SITE_SET_START, PDM_SITE_SET_END };
    static const uint32_t old[3] = { 0x38600000u, 0x80610058u, 0x38210040u };
    ch_buf relaid, imported, grown;
    ch_pef p;
    stubs s;
    uint32_t slot, toc, start[3], code_off, grow_at, i;
    uint8_t extra[sizeof s.w];
    char sha[65];

    ch_sha256_hex(pef, len, sha);
    if (strcmp(sha, PDM_PLUGIN_SHA256) != 0)
        ch_die("AwacsPlugIn is not D11E4's; refusing the 7100 sound input patch");
    ch_pef_open(pef, len, 0, &p);
    toc = ch_pef_fragment_toc(&p);
    ch_pef_close(&p);
    ch_pef_loader_last(pef, len, &relaid);
    ch_pef_append_import(relaid.p, relaid.len, PDM_INPUT_LIBRARY, PDM_INPUT_LIBRARY, CH_PEF_TVECT_SYMBOL,
                         1 /* weak */, &imported, &slot, NULL);
    ch_buf_free(&relaid);

    memset(&s, 0, sizeof s);
    s.slot = (int32_t)(slot - toc);
    s.base = ch_rd32(imported.p + 40 + 8); /* unpacked size of the code section: where the code is added */
    *code_end = s.base;
    *slot_out = s.slot;

    /* end of SoundPlugInInit: AwacsPDMInput(0, entry), then 'li r3,0' */
    start[0] = here(&s);
    test_slot(&s, 3u + CALL_WORDS);
    word(&s, ch_ppc_li(3, 0));
    word(&s, ch_ppc_lwz(4, 104, 1));
    word(&s, ch_ppc_mr(7, 2));
    call(&s);
    word(&s, old[0]);
    jump(&s, sites[0] + 4u);

    /* start of SoundPlugInSetInfo: r = AwacsPDMInput(1, selector, info, third); r != 0 is returned */
    start[1] = here(&s);
    test_slot(&s, 5u + CALL_WORDS + 2u); /* and the test of the result: r3 is not set then */
    word(&s, ch_ppc_li(3, 1));
    word(&s, ch_ppc_lwz(4, 88, 1));
    word(&s, ch_ppc_lwz(5, 92, 1));
    word(&s, ch_ppc_lwz(6, 96, 1));
    word(&s, ch_ppc_mr(7, 2));
    call(&s);
    word(&s, ch_ppc_cmpwi(3, 0));
    word(&s, BNE_TO(here(&s), sites[2])); /* to the end, with r3: the third hook sees it too */
    word(&s, old[1]);
    jump(&s, sites[1] + 4u);

    /* its end: r3 = AwacsPDMInput(2, selector, info, third, toc, r3), then 'addi r1,r1,64' */
    start[2] = here(&s);
    test_slot(&s, 6u + CALL_WORDS);
    word(&s, ch_ppc_mr(8, 3));
    word(&s, ch_ppc_li(3, 2));
    word(&s, ch_ppc_lwz(4, 88, 1));
    word(&s, ch_ppc_lwz(5, 92, 1));
    word(&s, ch_ppc_lwz(6, 96, 1));
    word(&s, ch_ppc_mr(7, 2));
    call(&s);
    word(&s, old[2]);
    jump(&s, sites[2] + 4u);

    for (i = 0; i < s.n; i++)
        ch_wr32(extra + 4u * i, s.w[i]);
    ch_pef_grow_code_section(imported.p, imported.len, extra, 4u * s.n, &grown, &grow_at);
    ch_buf_free(&imported);
    if (grow_at != s.base)
        ch_die("code growth offset mismatch");
    code_off = ch_rd32(grown.p + 40 + 20); /* section 0's container offset */
    for (i = 0; i < 3u; i++) {
        if (ch_rd32(grown.p + code_off + sites[i]) != old[i])
            ch_die("unexpected instruction in AwacsPlugIn at 0x%X", (unsigned)sites[i]);
        ch_wr32(grown.p + code_off + sites[i], ch_ppc_branch(sites[i], start[i], 0));
    }
    *out = grown;
}
