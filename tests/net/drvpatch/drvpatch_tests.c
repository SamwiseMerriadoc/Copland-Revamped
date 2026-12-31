/* drvpatch_tests.c -- host tests of the two binary patches (PROPOSAL, not approved). No emulator, no network.
 *  1. SHA-256 vectors.
 *  2. A tiny PowerPC interpreter (only the opcodes the old/new words use; any other opcode aborts the case) runs the NEW InitStreamModule
 *     words (and the OLD ones) against a memory model (TOC cell at r2+0x80, stub at the bl target, stack frame checks).
 *  3. The same interpreter runs the five NEW otlib-guard words as a fragment against fake port records.
 *  4. The patch library on a synthetic fork (no real files) and on the real files (COPLAND_ETH_DRV, COPLAND_OTLIB; SKIP when absent).
 */
#include "drvpatch.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_pass, g_fail, g_skip;
#define CHECK(c, ...) do { if (c) g_pass++; else { g_fail++; printf("FAIL %s:%d: %s -- ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ======================================================================== mini PowerPC interpreter */
typedef struct { uint32_t base; uint32_t size; unsigned char *p; } region;

typedef struct cpu cpu;
typedef void (*stub_fn)(cpu *c, void *ctx);

struct cpu {
    uint32_t r[32], lr, cr, pc;
    int ca;
    const uint32_t *code;               /* big-endian-decoded words */
    uint32_t code_base, code_words;
    region reg[4];
    int nreg;
    uint32_t stub_addr;
    stub_fn stub;
    void *stub_ctx;
    int fault;                          /* 1 memory, 2 unknown opcode, 3 step limit */
    uint32_t fault_pc, fault_word;
    uint32_t stop[4];
    int nstop;
};

static unsigned char *mem_at(cpu *c, uint32_t a, uint32_t n)
{
    int i;
    for (i = 0; i < c->nreg; i++)
        if (a >= c->reg[i].base && (uint64_t)a + n <= (uint64_t)c->reg[i].base + c->reg[i].size) return c->reg[i].p + (a - c->reg[i].base);
    c->fault = 1;
    return NULL;
}
static uint32_t lw(cpu *c, uint32_t a)
{
    unsigned char *p = mem_at(c, a, 4);
    return p ? ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3] : 0;
}
static void sw(cpu *c, uint32_t a, uint32_t v)
{
    unsigned char *p = mem_at(c, a, 4);
    if (p) { p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v; }
}
static uint32_t lb(cpu *c, uint32_t a) { unsigned char *p = mem_at(c, a, 1); return p ? *p : 0; }
static void sb(cpu *c, uint32_t a, uint32_t v) { unsigned char *p = mem_at(c, a, 1); if (p) *p = (unsigned char)v; }

static int32_t sext16(uint32_t w) { return (int32_t)(int16_t)(uint16_t)(w & 0xffffu); }

static void set_cr_field(cpu *c, int f, int lt, int gt, int eq)
{
    uint32_t bits = ((uint32_t)lt << 3) | ((uint32_t)gt << 2) | ((uint32_t)eq << 1);   /* SO = 0 */
    int sh = 28 - 4 * f;
    c->cr = (c->cr & ~(0xfu << sh)) | (bits << sh);
}
static int cr_bit(const cpu *c, int bi) { return (int)((c->cr >> (31 - bi)) & 1u); }

/* run until pc hits a stop address; returns 0 ok, else the fault code */
static int run(cpu *c, int max_steps)
{
    int steps, i;
    for (steps = 0; steps < max_steps; steps++) {
        uint32_t w, op, rd, ra, rb, ea;
        for (i = 0; i < c->nstop; i++) if (c->pc == c->stop[i]) return 0;
        if (c->stub != NULL && c->pc == c->stub_addr) { c->stub(c, c->stub_ctx); c->pc = c->lr; continue; }
        if (c->pc < c->code_base || (c->pc - c->code_base) / 4 >= c->code_words || (c->pc & 3u)) { c->fault = 1; c->fault_pc = c->pc; return c->fault; }
        w = c->code[(c->pc - c->code_base) / 4];
        op = w >> 26; rd = (w >> 21) & 31; ra = (w >> 16) & 31; rb = (w >> 11) & 31;
        c->fault_pc = c->pc; c->fault_word = w;
        c->pc += 4;
        switch (op) {
        case 14: c->r[rd] = (ra ? c->r[ra] : 0u) + (uint32_t)sext16(w); break;                        /* addi / li */
        case 12: {                                                                                     /* addic */
            uint64_t s = (uint64_t)c->r[ra] + (uint64_t)(uint32_t)sext16(w);
            c->ca = (int)((s >> 32) & 1u); c->r[rd] = (uint32_t)s; break; }
        case 10: {                                                                                     /* cmpli (L ignored: 32 bit) */
            uint32_t a = c->r[ra], b = w & 0xffffu;
            set_cr_field(c, (int)((w >> 23) & 7u), a < b, a > b, a == b); break; }
        case 28: {                                                                                     /* andi. */
            uint32_t v = c->r[rd] & (w & 0xffffu);
            c->r[ra] = v; set_cr_field(c, 0, (int32_t)v < 0, (int32_t)v > 0, v == 0); break; }
        case 32: c->r[rd] = lw(c, (ra ? c->r[ra] : 0u) + (uint32_t)sext16(w)); break;                  /* lwz */
        case 34: c->r[rd] = lb(c, (ra ? c->r[ra] : 0u) + (uint32_t)sext16(w)); break;                  /* lbz */
        case 36: sw(c, (ra ? c->r[ra] : 0u) + (uint32_t)sext16(w), c->r[rd]); break;                   /* stw */
        case 38: sb(c, (ra ? c->r[ra] : 0u) + (uint32_t)sext16(w), c->r[rd]); break;                   /* stb */
        case 37:                                                                                       /* stwu */
            if (ra == 0) { c->fault = 2; return 2; }
            ea = c->r[ra] + (uint32_t)sext16(w); sw(c, ea, c->r[rd]); c->r[ra] = ea; break;
        case 18: {                                                                                     /* b / bl */
            int32_t li = (int32_t)(w & 0x03fffffcu);
            if (li & 0x02000000) li -= 0x04000000;
            if (w & 1u) c->lr = c->pc;
            c->pc = (w & 2u) ? (uint32_t)li : (c->pc - 4u) + (uint32_t)li; break; }
        case 16: {                                                                                     /* bc: only BO 12 (if true) and 4 (if false) */
            uint32_t bo = rd, bi = ra;
            int take;
            if (bo == 12) take = cr_bit(c, (int)bi); else if (bo == 4) take = !cr_bit(c, (int)bi); else { c->fault = 2; return 2; }
            if (w & 1u) { c->fault = 2; return 2; }
            if (take) { c->pc = (c->pc - 4u) + (uint32_t)sext16(w & 0xfffcu); }
            break; }
        case 19:                                                                                       /* bclr, BO 20 only */
            if (((w >> 1) & 0x3ffu) == 16 && rd == 20 && !(w & 1u)) { c->pc = c->lr; break; }
            c->fault = 2; return 2;
        case 31: {
            uint32_t xo = (w >> 1) & 0x3ffu;
            if (xo == 339 && (ra | (rb << 5)) == 8) { c->r[rd] = c->lr; break; }                       /* mflr */
            if (xo == 467 && (ra | (rb << 5)) == 8) { c->lr = c->r[rd]; break; }                       /* mtlr */
            if (xo == 136 && !(w & 0x401u)) {                                                          /* subfe: rD = ~rA + rB + CA */
                uint64_t s = (uint64_t)(uint32_t)~c->r[ra] + (uint64_t)c->r[rb] + (uint64_t)c->ca;
                c->ca = (int)((s >> 32) & 1u); c->r[rd] = (uint32_t)s; break; }
            c->fault = 2; return 2; }
        default: c->fault = 2; return 2;
        }
        if (c->fault) return c->fault;
    }
    c->fault = 3;
    return 3;
}

/* ======================================================================== InitStreamModule */
#define CODE_BASE   0x10000000u
#define RET_ADDR    0xfeed0000u
#define TOC_BASE    0x20000000u
#define STACK_BASE  0x30000000u
#define STACK_SIZE  0x1000u
#define STACK_TOP   (STACK_BASE + 0x800u)
#define POISON      0xbad0bad0u

typedef struct { int calls; uint32_t last_r3, last_r2, last_r1; int set_cell; uint32_t cell_value; unsigned char *toc; } stub_state;

static void init_stub(cpu *c, void *ctx)
{
    stub_state *s = (stub_state *)ctx;
    int i;
    s->calls++;
    s->last_r3 = c->r[3]; s->last_r2 = c->r[2]; s->last_r1 = c->r[1];
    if (s->set_cell) {
        s->toc[0x80] = (unsigned char)(s->cell_value >> 24); s->toc[0x81] = (unsigned char)(s->cell_value >> 16);
        s->toc[0x82] = (unsigned char)(s->cell_value >> 8); s->toc[0x83] = (unsigned char)s->cell_value;
    }
    /* volatile registers are the callee's to destroy; the code must not rely on them */
    c->r[0] = POISON; for (i = 3; i <= 12; i++) c->r[i] = POISON + (uint32_t)i;
}

typedef struct { int fault; uint32_t r3; int calls; uint32_t rec_r3, rec_r2, rec_r1; uint32_t cell_after; int frame_ok; char why[96]; } init_result;

/* words[0..n) are placed at code offset 0x108; stub at code offset 0 */
static void run_init(const uint32_t *words, unsigned n, uint32_t cell0, int stub_sets, uint32_t p, init_result *res)
{
    uint32_t code[0x140 / 4 + 4];
    unsigned char stack[STACK_SIZE], stack0[STACK_SIZE], toc[0x200];
    stub_state st;
    cpu c;
    unsigned i;
    memset(code, 0, sizeof code);
    for (i = 0; i < n; i++) code[0x108 / 4 + i] = words[i];
    memset(stack, 0xa5, sizeof stack); memcpy(stack0, stack, sizeof stack);
    memset(toc, 0x11, sizeof toc);
    toc[0x80] = (unsigned char)(cell0 >> 24); toc[0x81] = (unsigned char)(cell0 >> 16); toc[0x82] = (unsigned char)(cell0 >> 8); toc[0x83] = (unsigned char)cell0;
    memset(&st, 0, sizeof st);
    st.set_cell = stub_sets; st.cell_value = 0x00c0ffeeu; st.toc = toc;
    memset(&c, 0, sizeof c);
    c.code = code; c.code_base = CODE_BASE; c.code_words = (uint32_t)(sizeof code / 4);
    c.reg[0].base = TOC_BASE; c.reg[0].size = sizeof toc; c.reg[0].p = toc;
    c.reg[1].base = STACK_BASE; c.reg[1].size = sizeof stack; c.reg[1].p = stack;
    c.nreg = 2;
    c.stub_addr = CODE_BASE; c.stub = init_stub; c.stub_ctx = &st;
    for (i = 13; i < 32; i++) c.r[i] = 0x13130000u + i;       /* callee-saved: must survive */
    c.r[1] = STACK_TOP; c.r[2] = TOC_BASE; c.r[3] = p; c.lr = RET_ADDR; c.pc = CODE_BASE + 0x108u;
    c.stop[0] = RET_ADDR; c.nstop = 1;
    memset(res, 0, sizeof *res);
    res->fault = run(&c, 200);
    res->r3 = c.r[3]; res->calls = st.calls; res->rec_r3 = st.last_r3; res->rec_r2 = st.last_r2; res->rec_r1 = st.last_r1;
    res->cell_after = ((uint32_t)toc[0x80] << 24) | ((uint32_t)toc[0x81] << 16) | ((uint32_t)toc[0x82] << 8) | toc[0x83];
    res->frame_ok = 1;
    if (res->fault == 0) {
        uint32_t off = STACK_TOP - STACK_BASE;
        if (c.r[1] != STACK_TOP) { res->frame_ok = 0; strcpy(res->why, "r1 not restored"); }
        else if (c.lr != RET_ADDR) { res->frame_ok = 0; strcpy(res->why, "LR not restored"); }
        else if (c.r[2] != TOC_BASE) { res->frame_ok = 0; strcpy(res->why, "r2 changed"); }
        else {
            for (i = 13; i < 32; i++) if (c.r[i] != 0x13130000u + i) { res->frame_ok = 0; strcpy(res->why, "callee-saved register changed"); }
            /* memory: below the frame (64 bytes) and above the caller's LR slot nothing may change; the LR save word may hold RET_ADDR */
            for (i = 0; i < STACK_SIZE; i++) {
                int in_frame = (i >= off - 0x40u && i < off);
                int in_lr_slot = (i >= off + 8u && i < off + 12u);
                if (stack[i] != stack0[i] && !in_frame && !in_lr_slot) { res->frame_ok = 0; strcpy(res->why, "stack byte outside the frame changed"); break; }
            }
            if (stack[off + 8] != stack0[off + 8]) {
                uint32_t v = ((uint32_t)stack[off + 8] << 24) | ((uint32_t)stack[off + 9] << 16) | ((uint32_t)stack[off + 10] << 8) | stack[off + 11];
                if (v != RET_ADDR) { res->frame_ok = 0; strcpy(res->why, "LR save slot holds something else"); }
            }
        }
    }
}

static const uint32_t OLD_ISM[14] = { 0x9421ffc0u, 0x90610058u, 0x38600001u, 0x98610038u, 0x38820080u, 0x80a40000u, 0x28050000u, 0x4082000cu,
                                      0x38c00000u, 0x98c10038u, 0x88610038u, 0x38210040u, 0x4e800020u, 0x00000000u };
static const uint32_t NEW_ISM[14] = { 0x7c0802a6u, 0x90010008u, 0x9421ffc0u, 0x80a20080u, 0x28050000u, 0x4082000cu, 0x4bfffee1u, 0x80a20080u,
                                      0x3085ffffu, 0x7c642910u, 0x38210040u, 0x80010008u, 0x7c0803a6u, 0x4e800020u };

static void test_init_stream_module(void)
{
    static const uint32_t ps[] = { 0x00000000u, 0x00001000u, 0x7fff1234u, 0xffffffffu };
    unsigned k;
    int j;
    /* the descriptor holds exactly the words the spec gave */
    for (j = 0; j < 14; j++) {
        CHECK(dp_ethdrv.old_w[j] == OLD_ISM[j], "old word %d", j);
        CHECK(dp_ethdrv.new_w[j] == NEW_ISM[j], "new word %d", j);
    }
    /* bl displacement: word 6 sits at code offset 0x108+6*4 = 0x120, target 0 => -0x120 */
    CHECK(NEW_ISM[6] == (0x48000001u | (((uint32_t)(-0x120)) & 0x03fffffcu)), "bl word %08x", (unsigned)NEW_ISM[6]);
    /* bne at word 5 (0x11c): +0xc -> 0x128 = word 8 (addic): a set pointer skips the bl AND the reload, r5 still holds the cell */
    CHECK(0x11cu + 0xcu == 0x108u + 8u * 4u && (NEW_ISM[5] & 0xffffu) == 0xcu, "bne target");
    for (k = 0; k < sizeof ps / sizeof ps[0]; k++) {
        init_result a, b;
        uint32_t p = ps[k];
        /* pointer set before: returns 1, stub NOT called, cell unchanged */
        run_init(NEW_ISM, 14, 0x00112233u, 1, p, &a);
        CHECK(a.fault == 0, "fault %d at %08x w %08x", a.fault, 0u, 0u);
        CHECK(a.r3 == 1 && a.calls == 0 && a.cell_after == 0x00112233u, "set-before: r3=%u calls=%d", (unsigned)a.r3, a.calls);
        CHECK(a.frame_ok, "frame: %s", a.why);
        run_init(OLD_ISM, 13, 0x00112233u, 1, p, &b);
        CHECK(b.fault == 0 && b.r3 == 1 && b.calls == 0, "old (Apple writes its argument into the caller's parameter area, not checked), set: r3=%u fault=%d", (unsigned)b.r3, b.fault);
        CHECK(a.r3 == b.r3, "old/new equal for a set pointer");
        /* pointer 0 and the init sets it: 1, called once with r3 == p, r2 intact, frame below r1 */
        run_init(NEW_ISM, 14, 0u, 1, p, &a);
        CHECK(a.fault == 0 && a.r3 == 1 && a.calls == 1, "init sets: r3=%u calls=%d fault=%d", (unsigned)a.r3, a.calls, a.fault);
        CHECK(a.rec_r3 == p && a.rec_r2 == TOC_BASE && a.rec_r1 < STACK_TOP && a.rec_r1 >= STACK_TOP - 0x40u, "stub saw r3=%08x r2=%08x r1=%08x", (unsigned)a.rec_r3, (unsigned)a.rec_r2, (unsigned)a.rec_r1);
        CHECK(a.cell_after == 0x00c0ffeeu, "cell");
        CHECK(a.frame_ok, "frame: %s", a.why);
        /* pointer 0 and the init fails: returns 0 */
        run_init(NEW_ISM, 14, 0u, 0, p, &a);
        CHECK(a.fault == 0 && a.r3 == 0 && a.calls == 1 && a.rec_r3 == p && a.cell_after == 0u, "init fails: r3=%u calls=%d", (unsigned)a.r3, a.calls);
        CHECK(a.frame_ok, "frame: %s", a.why);
        run_init(OLD_ISM, 13, 0u, 0, p, &b);
        CHECK(b.fault == 0 && b.r3 == 0 && b.calls == 0, "old, clear: r3=%u", (unsigned)b.r3);
        CHECK(a.r3 == b.r3, "old/new equal when the cell stays clear");
    }
    /* sanity of the interpreter: an unknown opcode aborts (and does not pass silently) */
    { uint32_t bad[1]; init_result r; bad[0] = 0x7c0004acu; /* sync */ run_init(bad, 1, 0u, 0, 1u, &r); CHECK(r.fault == 2, "unknown opcode must abort, got %d", r.fault); }
}

/* ======================================================================== otlib-guard fragment */
#define FRAG_BASE 0x40000000u
#define PORT_BASE 0x50000000u
#define OFF_STOP_TAKEN 0x13b8u
#define OFF_STOP_FALL  0x1324u

/* fragment at code offsets 0x1310.. : the five words, then the three words that stay (80a40030 90a10040 48000018); r3 = port */
static int run_frag(const uint32_t *five, uint32_t rec38, uint32_t *r4_out, uint32_t *r3_out)
{
    uint32_t code[(0x13c8u) / 4];
    unsigned char stack[STACK_SIZE], port[0x100];
    cpu c;
    int i, f;
    memset(code, 0, sizeof code);
    for (i = 0; i < 5; i++) code[0x1310 / 4 + (unsigned)i] = five[i];
    code[0x1324 / 4] = 0x80a40030u; code[0x1328 / 4] = 0x90a10040u; code[0x132c / 4] = 0x48000018u;
    memset(stack, 0, sizeof stack); memset(port, 0, sizeof port);
    port[0x38] = (unsigned char)(rec38 >> 24); port[0x39] = (unsigned char)(rec38 >> 16); port[0x3a] = (unsigned char)(rec38 >> 8); port[0x3b] = (unsigned char)rec38;
    port[0x08 + 3] = 0x77;                                    /* port+8 is read by the OLD words */
    memset(&c, 0, sizeof c);
    c.code = code; c.code_base = FRAG_BASE; c.code_words = (uint32_t)(sizeof code / 4);
    c.reg[0].base = STACK_BASE; c.reg[0].size = sizeof stack; c.reg[0].p = stack;
    c.reg[1].base = PORT_BASE; c.reg[1].size = sizeof port; c.reg[1].p = port;
    c.nreg = 2;
    c.r[1] = STACK_TOP - 0x50u;                                /* the function's frame (stwu -0x50) */
    c.r[3] = PORT_BASE;
    sw(&c, c.r[1] + 0x68u, PORT_BASE);                         /* the saved argument the old words reload */
    c.r[4] = 0x44444444u; c.r[5] = 0x55555555u; c.r[6] = 0x66666666u;
    c.pc = FRAG_BASE + 0x1310u;
    c.stop[0] = FRAG_BASE + OFF_STOP_TAKEN; c.stop[1] = FRAG_BASE + OFF_STOP_FALL; c.nstop = 2;
    f = run(&c, 50);
    if (f != 0) return -f;
    *r4_out = c.r[4]; *r3_out = c.r[3];
    return c.pc == FRAG_BASE + OFF_STOP_TAKEN ? 1 : 0;       /* 1 = branch to the epilogue, 0 = fall through to lwz r5,0x30(r4) */
}

static void test_otlib_fragment(void)
{
    static const uint32_t newf[5] = { 0x80830038u, 0x28040000u, 0x418200a0u, 0x70860003u, 0x40820098u };
    static const uint32_t oldf[5] = { 0x81610068u, 0x818b0008u, 0x9181003cu, 0x80610068u, 0x80830038u };
    uint32_t r4, r3;
    int j, r;
    for (j = 0; j < 5; j++) {
        CHECK(dp_otlib_guard.new_w[j] == newf[j], "new word %d", j);
        CHECK(dp_otlib_guard.old_w[j] == oldf[j], "old word %d", j);
    }
    /* the branch displacements: beq at 0x1318 -> 0x13b8 (+0xa0), bne at 0x1320 -> 0x13b8 (+0x98) */
    CHECK(0x1318u + 0xa0u == 0x13b8u && (newf[2] & 0xffffu) == 0xa0u, "beq");
    CHECK(0x1320u + 0x98u == 0x13b8u && (newf[4] & 0xffffu) == 0x98u, "bne");
    /* a record of 0 */
    r = run_frag(newf, 0u, &r4, &r3);
    CHECK(r == 1, "record 0 must branch to 0x13b8, got %d", r);
    /* odd pointer from the crash */
    r = run_frag(newf, 0x35000505u, &r4, &r3);
    CHECK(r == 1, "record 0x35000505 must branch to 0x13b8, got %d", r);
    /* low bit 1 only, low bit 2 only */
    r = run_frag(newf, 0x50000041u, &r4, &r3); CHECK(r == 1, "0x..41 branches");
    r = run_frag(newf, 0x50000042u, &r4, &r3); CHECK(r == 1, "0x..42 branches");
    r = run_frag(newf, 0x50000043u, &r4, &r3); CHECK(r == 1, "0x..43 branches");
    /* aligned valid pointer: falls through with r4 = the record, r3 = the port as the old words left it */
    r = run_frag(newf, 0x50000040u, &r4, &r3);
    CHECK(r == 0 && r4 == 0x50000040u && r3 == PORT_BASE, "aligned pointer: r=%d r4=%08x r3=%08x", r, (unsigned)r4, (unsigned)r3);
    r = run_frag(newf, 0x00003000u, &r4, &r3);
    CHECK(r == 0 && r4 == 0x00003000u, "aligned low pointer falls through");
    /* the old words with the same inputs leave the same r3/r4 for a valid record (the new words change nothing for it) */
    r = run_frag(oldf, 0x50000040u, &r4, &r3);
    CHECK(r == 0 && r4 == 0x50000040u && r3 == PORT_BASE, "old words: r=%d r4=%08x", r, (unsigned)r4);
    /* and the old words fall through for a zero record (that is the fault: the next word reads 0x30(r4)) */
    r = run_frag(oldf, 0u, &r4, &r3);
    CHECK(r == 0 && r4 == 0u, "old words do not guard a zero record: r=%d", r);
}

/* ======================================================================== SHA-256 */
static void test_sha(void)
{
    char h[65];
    unsigned char *m;
    size_t i;
    dp_sha256_hex((const unsigned char *)"", 0, h);
    CHECK(strcmp(h, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0, "empty %s", h);
    dp_sha256_hex((const unsigned char *)"abc", 3, h);
    CHECK(strcmp(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0, "abc %s", h);
    dp_sha256_hex((const unsigned char *)"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, h);
    CHECK(strcmp(h, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1") == 0, "448 bit %s", h);
    m = (unsigned char *)malloc(1000000);
    for (i = 0; i < 1000000; i++) m[i] = 'a';
    dp_sha256_hex(m, 1000000, h);
    CHECK(strcmp(h, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0") == 0, "million a %s", h);
    free(m);
}

/* ======================================================================== the library on a buffer */
static unsigned long count_diff(const unsigned char *a, const unsigned char *b, size_t n, unsigned long lo, unsigned long hi, unsigned long *outside)
{
    unsigned long in = 0, out = 0, i;
    for (i = 0; i < n; i++) if (a[i] != b[i]) { if (i >= lo && i < hi) in++; else out++; }
    *outside = out;
    return in;
}

/* the full suite on a buffer 'orig' that dp_check accepts */
static void suite(const dp_patch *p, const unsigned char *orig, size_t len, const char *label)
{
    unsigned char *b = (unsigned char *)malloc(len), *c2 = (unsigned char *)malloc(len);
    unsigned long lo = p->file_off, hi = p->file_off + 4ul * p->nwords, outside, in;
    unsigned i, k;
    int r;
    char s1[65], s2[65];
    memcpy(b, orig, len);
    r = dp_check(p, b, len);
    CHECK(r == DP_OK, "%s: check -> %s", label, dp_strerror(r));
    CHECK(memcmp(b, orig, len) == 0, "%s: check changed the buffer", label);
    r = dp_apply(p, b, len);
    CHECK(r == DP_OK, "%s: apply -> %s", label, dp_strerror(r));
    in = count_diff(orig, b, len, lo, hi, &outside);
    CHECK(outside == 0, "%s: %lu bytes differ OUTSIDE the patch range", label, outside);
    CHECK(in > 0 && in <= 4ul * p->nwords, "%s: %lu bytes differ in the range", label, in);
    for (i = 0; i < p->nwords; i++) {
        uint32_t w = ((uint32_t)b[lo + 4 * i] << 24) | ((uint32_t)b[lo + 4 * i + 1] << 16) | ((uint32_t)b[lo + 4 * i + 2] << 8) | b[lo + 4 * i + 3];
        CHECK(w == p->new_w[i], "%s: word %u = %08x", label, i, (unsigned)w);
    }
    CHECK(dp_verify_applied(p, b, len) == DP_OK, "%s: verify_applied", label);
    CHECK(dp_verify_applied(p, orig, len) != DP_OK, "%s: verify_applied on the old buffer must fail", label);
    dp_sha256_hex(orig, len, s1); dp_sha256_hex(b, len, s2);
    CHECK(strcmp(s1, s2) != 0, "%s: sha did not change", label);
    /* twice -> ALREADY, no change */
    memcpy(c2, b, len);
    r = dp_check(p, b, len);
    CHECK(r == DP_ALREADY, "%s: check on patched -> %s", label, dp_strerror(r));
    r = dp_apply(p, b, len);
    CHECK(r == DP_ALREADY, "%s: apply twice -> %s", label, dp_strerror(r));
    CHECK(memcmp(b, c2, len) == 0, "%s: second apply changed the buffer", label);
    /* a patched buffer with one flipped byte elsewhere is NOT 'already' */
    c2[len / 2] ^= 0x01u;
    if (len / 2 < lo || len / 2 >= hi) { r = dp_check(p, c2, len); CHECK(r == DP_E_SHA, "%s: patched + flipped byte -> %s", label, dp_strerror(r)); }
    /* one flipped byte in ANY old word -> refuse, buffer untouched */
    for (i = 0; i < p->nwords; i++)
        for (k = 0; k < 4; k++) {
            memcpy(c2, orig, len);
            c2[lo + 4ul * i + k] ^= 0x10u;
            r = dp_apply(p, c2, len);
            CHECK(r == DP_E_OLD, "%s: flipped byte %u.%u -> %s", label, i, k, dp_strerror(r));
            c2[lo + 4ul * i + k] ^= 0x10u;
            CHECK(memcmp(c2, orig, len) == 0, "%s: refused apply modified the buffer", label);
        }
    /* a half-patched range (one new word, rest old) -> refuse */
    memcpy(c2, orig, len);
    c2[lo] = (unsigned char)(p->new_w[0] >> 24); c2[lo + 1] = (unsigned char)(p->new_w[0] >> 16); c2[lo + 2] = (unsigned char)(p->new_w[0] >> 8); c2[lo + 3] = (unsigned char)p->new_w[0];
    r = dp_apply(p, c2, len);
    CHECK(r == DP_E_OLD, "%s: mixed range -> %s", label, dp_strerror(r));
    /* wrong size */
    r = dp_check(p, orig, len - 1); CHECK(r == DP_E_SIZE, "%s: len-1 -> %s", label, dp_strerror(r));
    {
        unsigned char *big = (unsigned char *)malloc(len + 1);
        memcpy(big, orig, len); big[len] = 0;
        r = dp_apply(p, big, len + 1); CHECK(r == DP_E_SIZE, "%s: len+1 -> %s", label, dp_strerror(r));
        free(big);
    }
    r = dp_check(p, orig, 0); CHECK(r == DP_E_SIZE, "%s: len 0", label);
    /* a flipped byte outside the range (first byte, last byte, byte before and after the range) -> SHA refusal */
    {
        unsigned long pos[4];
        pos[0] = 0; pos[1] = (unsigned long)len - 1; pos[2] = lo - 1; pos[3] = hi;
        for (k = 0; k < 4; k++) {
            memcpy(c2, orig, len);
            c2[pos[k]] ^= 0x80u;
            r = dp_apply(p, c2, len);
            CHECK(r == DP_E_SHA, "%s: flipped byte at %lu -> %s", label, pos[k], dp_strerror(r));
        }
    }
    CHECK(dp_check(NULL, orig, len) == DP_E_ARG, "null patch");
    CHECK(dp_check(p, NULL, len) == DP_E_ARG, "null buffer");
    free(b); free(c2);
}

static unsigned char *slurp(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    unsigned char *b;
    long n;
    if (f == NULL) return NULL;
    fseek(f, 0, SEEK_END); n = ftell(f); fseek(f, 0, SEEK_SET);
    b = (unsigned char *)malloc((size_t)n);
    if (b != NULL && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    *len = (size_t)n;
    return b;
}

/* synthetic fork: 4096 bytes of pseudo-random data with the old words of 'real' at offset 0x200 and one edit at 0x400 (carried or not) */
static void test_synthetic(const dp_patch *real, int with_edit)
{
    dp_patch p = *real;
    unsigned char buf[4096], ed[4096];
    char hex[65], label[64];
    uint32_t x = 12345u;
    unsigned i;
    int r;
    for (i = 0; i < sizeof buf; i++) { x = x * 1664525u + 1013904223u; buf[i] = (unsigned char)(x >> 24); }
    p.file_off = 0x200;
    for (i = 0; i < p.nwords; i++) {
        buf[0x200 + 4 * i] = (unsigned char)(p.old_w[i] >> 24); buf[0x200 + 4 * i + 1] = (unsigned char)(p.old_w[i] >> 16);
        buf[0x200 + 4 * i + 2] = (unsigned char)(p.old_w[i] >> 8); buf[0x200 + 4 * i + 3] = (unsigned char)p.old_w[i];
    }
    p.in_size = sizeof buf;
    p.nedits = 1;
    memset(&p.edits[0], 0, sizeof p.edits[0]);
    p.edits[0].what = "synthetic edit"; p.edits[0].off = 0x400; p.edits[0].len = 4;
    memcpy(p.edits[0].old_b, buf + 0x400, 4);
    p.edits[0].new_b[0] = 0xde; p.edits[0].new_b[1] = 0xad; p.edits[0].new_b[2] = 0xbe; p.edits[0].new_b[3] = 0xef;
    dp_sha256_hex(buf, sizeof buf, hex);
    p.in_sha256 = hex;
    sprintf(label, "synthetic %s%s", real->name, with_edit ? " +edit" : "");
    memcpy(ed, buf, sizeof buf);
    if (with_edit) memcpy(ed + 0x400, p.edits[0].new_b, 4);
    suite(&p, ed, sizeof ed, label);
    /* an edit region holding a third value is unknown -> refuse */
    ed[0x400] ^= 0x55; ed[0x401] ^= 0x55; ed[0x402] ^= 0x55; ed[0x403] ^= 0x55;
    r = dp_check(&p, ed, sizeof ed);
    CHECK(r == DP_E_SHA, "%s: unknown edit value -> %s", label, dp_strerror(r));
}

static const char *env_or(const char *name, const char *dflt)
{
    const char *v = getenv(name);
    return (v != NULL && v[0] != 0) ? v : dflt;
}

static void test_real(const dp_patch *p, const char *path, const char *label)
{
    size_t len = 0;
    unsigned char *b = slurp(path, &len);
    char hex[65];
    if (b == NULL) { printf("SKIP %s: cannot read %s\n", label, path); g_skip++; return; }
    dp_sha256_hex(b, len, hex);
    printf("%s: %s %lu bytes sha256 %s\n", label, path, (unsigned long)len, hex);
    suite(p, b, len, label);
    free(b);
}

/* the otlib-guard accepts the file as carried by the net25 image (name edit + 81148 word) and the name-only variant */
static void test_otlib_variants(const char *path)
{
    size_t len = 0, i;
    unsigned char *b = slurp(path, &len), *v;
    const dp_patch *p = &dp_otlib_guard;
    if (b == NULL) { printf("SKIP otlib variants: cannot read %s\n", path); g_skip++; return; }
    v = (unsigned char *)malloc(len);
    for (i = 0; i < 3; i++) {
        char label[64];
        memcpy(v, b, len);
        if (i == 0 || i == 2) memcpy(v + p->edits[0].off, p->edits[0].new_b, p->edits[0].len);
        if (i == 1 || i == 2) memcpy(v + p->edits[1].off, p->edits[1].new_b, p->edits[1].len);
        sprintf(label, "otlib variant %u (name=%d, word81148=%d)", (unsigned)i, i == 0 || i == 2, i == 1 || i == 2);
        suite(p, v, len, label);
    }
    /* the project's wrong edit (another value at 81148) is refused */
    memcpy(v, b, len); v[81148] = 0x12;
    CHECK(dp_check(p, v, len) == DP_E_SHA, "unknown value at 81148 refused");
    free(v); free(b);
}

int main(void)
{
    const char *eth = env_or("COPLAND_ETH_DRV", "");
    const char *otl = env_or("COPLAND_OTLIB", "");
    const char *otl_img = getenv("COPLAND_OTLIB_IMGFORK");        /* optional: the fork as carried by the net25 image */
    test_sha();
    test_init_stream_module();
    test_otlib_fragment();
    test_synthetic(&dp_ethdrv, 0);
    test_synthetic(&dp_otlib_guard, 0);
    test_synthetic(&dp_otlib_guard, 1);
    test_real(&dp_ethdrv, eth, "real ethdrv");
    test_real(&dp_otlib_guard, otl, "real otlib-guard");
    test_otlib_variants(otl);
    if (otl_img != NULL && otl_img[0]) test_real(&dp_otlib_guard, otl_img, "otlib fork of the net25 image");
    printf("drvpatch tests: %d passed, %d failed, %d skipped\n", g_pass, g_fail, g_skip);
    return g_fail == 0 ? 0 : 1;
}
