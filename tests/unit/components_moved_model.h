/*
 * components_moved_model.h — test-only: runs the D11E4 Component Manager functions that goldenpatch's ops
 * components_moved_table and components_moved_instances (F-75) repair, on the interpreter of map_body_model.h.
 * Every call that leaves the function goes to cmv_hook(), which records its arguments and can move the record
 * and instance tables as code+0x23AC and +0x26F4 do: copy, relink, fill the old block with a pattern. The code
 * words come from the caller (a Components data fork); no Apple binary is in the repository.
 */
#ifndef COMPONENTS_MOVED_MODEL_H
#define COMPONENTS_MOVED_MODEL_H

#include <stdio.h>
#include <string.h>

#include "map_body_model.h"

#define CMV_CODE_AT 0x01000000u
#define CMV_SENTINEL 0xCAFE0000u
#define CMV_LOWMEM 0x28Au
#define CMV_G 0x00100000u
#define CMV_TOC 0x00700000u
#define CMV_STACK 0x00F00000u
#define CMV_SP (CMV_STACK + 0xC00u)
#define CMV_MISC 0x00600000u /* +0 connection entry, +0x40 outputs, +0x80 call parameters */
#define CMV_NREC 6u
#define CMV_REC 0x54u
#define CMV_NINST 4u
#define CMV_INST 0x20u
#define CMV_RECLEN (CMV_NREC * CMV_REC)
#define CMV_INSTLEN (CMV_NINST * CMV_INST)
#define CMV_NLOG 64

enum { CMV_UP, CMV_DOWN };
static const uint32_t cmv_rec_at[3] = { 0x00200000u, 0x00300000u, 0x00180000u };  /* first, higher, lower */
static const uint32_t cmv_inst_at[3] = { 0x00400000u, 0x00500000u, 0x00380000u };

/* component IDs: generation 1, table index */
#define CMV_ID(i) (0x00010000u | (uint32_t)(i))

typedef struct {
    uint32_t target;
    uint32_t arg[8];
    unsigned nargs;
} cmv_call;

typedef struct {
    uint32_t ret, g[16], rec[CMV_RECLEN / 4], inst[CMV_INSTLEN / 4], misc[64];
    cmv_call log[CMV_NLOG];
    unsigned nlog;
} cmv_state;

typedef struct {
    ppc_cpu c; /* first member: the hook gets &c */
    uint8_t low[4], g[64], rec[3][CMV_RECLEN], inst[3][CMV_INSTLEN], toc[0x200], stack[0x1000], misc[0x100];
    unsigned rec_cur, inst_cur;
    int dir, move_rec, move_inst;
    uint32_t move_target; /* the tables move during the move_nth-th call of this target (0 = never) */
    unsigned move_nth, seen;
    int moved, bad_r2, bad_log;
    int removal;    /* _LoadComponent: the component is unregistered while it loads */
    int self_close; /* _CloseComponent: the close routine closes the instance itself */
    uint32_t main_result;
    cmv_state st;
} cmv_world;

static void cmv_w32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static void cmv_w16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static uint8_t *cmv_recp(cmv_world *w, unsigned i) { return w->rec[w->rec_cur] + i * CMV_REC; }
static uint8_t *cmv_instp(cmv_world *w, unsigned i) { return w->inst[w->inst_cur] + i * CMV_INST; }
static uint32_t cmv_reca(const cmv_world *w, unsigned i) { return cmv_rec_at[w->rec_cur] + i * CMV_REC; }
static uint32_t cmv_insta(const cmv_world *w, unsigned i) { return cmv_inst_at[w->inst_cur] + i * CMV_INST; }

/* A table address independent of where the table is; a pointer into a freed block never matches. */
static uint32_t cmv_canon(const cmv_world *w, uint32_t v)
{
    unsigned k;

    for (k = 0; k < 3; k++) {
        if (v - cmv_rec_at[k] < CMV_RECLEN)
            return (k == w->rec_cur ? 0x11000000u : 0xDEAD0000u) | (v - cmv_rec_at[k]);
        if (v - cmv_inst_at[k] < CMV_INSTLEN)
            return (k == w->inst_cur ? 0x22000000u : 0xDEAE0000u) | (v - cmv_inst_at[k]);
    }
    return v;
}

static void cmv_shift(uint8_t *p, uint32_t delta)
{
    if (mbm32(p))
        cmv_w32(p, mbm32(p) + delta);
}

static void cmv_move(cmv_world *w)
{
    unsigned i;

    w->moved = 1;
    if (w->move_rec) {
        const unsigned to = w->dir == CMV_UP ? 1u : 2u;
        const uint32_t delta = cmv_rec_at[to] - cmv_rec_at[0];

        memcpy(w->rec[to], w->rec[0], CMV_RECLEN);
        for (i = 0; i < CMV_NREC; i++) {
            cmv_shift(w->rec[to] + i * CMV_REC + 24, delta);
            cmv_shift(w->rec[to] + i * CMV_REC + 56, delta);
        }
        for (i = 0; i < CMV_NINST; i++)
            cmv_shift(w->inst[w->inst_cur] + i * CMV_INST, delta);
        cmv_w32(w->g + 24, cmv_rec_at[to]);
        cmv_shift(w->g + 28, delta);
        cmv_shift(w->g + 32, delta);
        memset(w->rec[0], 0xDB, CMV_RECLEN);
        w->rec_cur = to;
        w->c.poison[0].base = cmv_rec_at[0];
        w->c.poison[0].len = CMV_RECLEN;
    }
    if (w->move_inst) {
        const unsigned to = w->dir == CMV_UP ? 1u : 2u;

        memcpy(w->inst[to], w->inst[0], CMV_INSTLEN);
        cmv_w32(w->g, cmv_inst_at[to]);
        memset(w->inst[0], 0xDB, CMV_INSTLEN);
        w->inst_cur = to;
        w->c.poison[1].base = cmv_inst_at[0];
        w->c.poison[1].len = CMV_INSTLEN;
    }
}

/* the record of an ID, and the instance of an ID, as _ValidComponent and _ValidComponentInstance find them */
static uint32_t cmv_valid_rec(cmv_world *w, uint32_t id)
{
    const unsigned i = id & 0xFFFFu;
    return id >> 16 == 1u && i < CMV_NREC ? cmv_reca(w, i) : 0;
}

static uint32_t cmv_valid_inst(cmv_world *w, uint32_t id)
{
    const unsigned i = id & 0xFFFFu;
    return i < CMV_NINST && cmv_instp(w, i)[5] == (uint8_t)(id >> 16) ? cmv_insta(w, i) : 0;
}

/* a record pointer that is in the current table: its index, else -1 */
static int cmv_rec_index(const cmv_world *w, uint32_t p)
{
    return p - cmv_rec_at[w->rec_cur] < CMV_RECLEN ? (int)((p - cmv_rec_at[w->rec_cur]) / CMV_REC) : -1;
}

/* what _CloseComponent's end does to an instance */
static void cmv_free_inst(cmv_world *w, unsigned i)
{
    uint8_t *p = cmv_instp(w, i);
    unsigned gen = (p[5] + 1u) & 0x7Fu;

    cmv_w32(p, 0);
    p[5] = (uint8_t)((gen ? gen : 1u) | 0x80u);
    cmv_w16(w->g + 12, mbm16(w->g + 12) - 1u);
}

static unsigned cmv_nargs(uint32_t t)
{
    switch (t) {
    case 0x8138u: return 8;
    case 0x8150u: return 7;
    case 0x7C10u: return 4;
    case 0x7AA8u: case 0x43A8u: case 0x1ABCu: case 0x4CC0u: case 0x55B0u: case 0x50E0u: return 2;
    case 0x8108u: return 4;
    case 0x8228u: case 0x7E80u: case 0x7D00u: case 0x7EB0u: return 0;
    default: return 1;
    }
}

static void cmv_hook(ppc_cpu *c, uint32_t target)
{
    cmv_world *w = (cmv_world *)(void *)c;
    const uint32_t t = target - CMV_CODE_AT;
    const int glue = t >= 0x7900u;
    const uint32_t sp = c->r[1];
    uint32_t a[8], ret = 0;
    unsigned i, n = cmv_nargs(t);
    int k;

    for (i = 0; i < 8; i++)
        a[i] = c->r[3 + i];
    if (c->r[2] != CMV_TOC)
        w->bad_r2 = 1;
    if (w->st.nlog < CMV_NLOG) {
        cmv_call *e = &w->st.log[w->st.nlog++];
        e->target = t;
        e->nargs = n;
        for (i = 0; i < n; i++)
            e->arg[i] = cmv_canon(w, a[i]);
    } else {
        w->bad_log = 1;
        c->fault = 1; /* a loop that does not end */
    }
    /* what any callee may do to its caller's frame and to the volatile registers */
    ppc_store(c, sp + 8u, c->lr);
    for (i = 24; i < 56; i += 4)
        ppc_store(c, sp + i, 0xBAD10000u | i);
    if (glue)
        ppc_store(c, sp + 20u, c->r[2]);
    k = cmv_rec_index(w, a[t == 0x4CC0u ? 1 : 0]); /* the record a call names, before the tables move */
    if (w->move_target == t && w->seen++ == w->move_nth)
        cmv_move(w);

    switch (t) {
    case 0x7D48u: ret = cmv_valid_rec(w, a[0]); break;
    case 0x7A30u: ret = cmv_valid_inst(w, a[0]); break;
    case 0x7D00u: ret = CMV_G; break;
    case 0x1920u: /* the ID of a record */
        ret = k < 0 ? 0 : CMV_ID(k);
        break;
    case 0x8120u: ret = CMV_MISC + 0x80u; break;
    case 0x2210u: ret = CMV_MISC; break; /* the connection entry: that table does not move */
    case 0x8138u: ppc_store(c, a[6], 0xC0C0C001u); break;
    case 0x8150u: ppc_store(c, a[5], 0xC0C0C001u); break;
    case 0x55B0u:
        ret = w->main_result;
        if (w->removal && k >= 0) /* _UnregisterComponent: the generation byte */
            cmv_recp(w, (unsigned)k)[41]++;
        break;
    case 0x5C14u: /* getComponentVersion */
        ret = k < 0 ? 0 : mbm32(cmv_recp(w, (unsigned)k) + 72);
        break;
    case 0x4CC0u: /* an instance of this record (r4) */
        ret = k >= 0 && mbm16(cmv_recp(w, (unsigned)k) + 42) ? cmv_insta(w, 1) : 0;
        break;
    case 0x19B4u: ret = CMV_ID(1); break;
    case 0x7928u: /* CloseComponent (from _DestroyComponent) */
        cmv_w16(cmv_recp(w, 1) + 42, mbm16(cmv_recp(w, 1) + 42) - 1u);
        break;
    case 0x7BB0u: /* _CallComponentClose: the component's code */
        if (w->self_close)
            cmv_free_inst(w, 1);
        break;
    case 0x7C10u: ret = 0x600DCA11u; break;
    case 0x7D18u: ret = 0x0000A5A5u; break;
    default: break;
    }

    c->r[0] = 0xBAD00000u;
    for (i = 4; i <= 12; i++)
        c->r[i] = 0xBAD00000u | i;
    c->ctr = 0xBAD00000u;
    for (i = 0; i < 8; i++)
        if (i < 2 || i > 4)
            c->cr[i] = 0;
    if (glue)
        c->r[2] = 0xBAD00002u;
    c->r[3] = ret;
}

/* ---- the scenarios ---- */

typedef struct {
    const char *name;
    uint32_t start, lo, hi; /* entry, and the range whose `bl` targets are executed */
    void (*setup)(cmv_world *w);
} cmv_scenario;

static void cmv_reset(cmv_world *w)
{
    unsigned i;
    ppc_cpu *c = &w->c;

    memset(w, 0, sizeof *w);
    cmv_w32(w->low, CMV_G);
    cmv_w32(w->g, cmv_inst_at[0]);
    cmv_w32(w->g + 4, 7);
    cmv_w16(w->g + 12, 1); /* instances in use */
    cmv_w16(w->g + 14, CMV_NINST - 1u);
    cmv_w16(w->g + 20, CMV_NREC);
    cmv_w32(w->g + 24, cmv_rec_at[0]);
    cmv_w16(w->g + 48, 3);
    for (i = 0; i < CMV_NREC; i++) {
        uint8_t *r = w->rec[0] + i * CMV_REC;
        cmv_w32(r, 0x1500u);
        cmv_w32(r + 4, 0x74797065u);
        cmv_w32(r + 8, 0x73756274u);
        cmv_w32(r + 12, 0x6D616E75u);
        cmv_w32(r + 28, 1); /* no name, info or icon handle */
        cmv_w32(r + 32, 1);
        cmv_w32(r + 36, 1);
        r[40] = 0x80u;
        r[41] = 1; /* generation */
        cmv_w16(r + 44, 0xFFFFu);
        cmv_w32(r + 60, CMV_MISC + 0xC0u); /* the code handle */
        cmv_w32(r + 64, 0x0ADD0000u | i);
    }
    cmv_w32(w->misc + 0xC0, 0x00AAA000u);
    for (i = 0; i < CMV_NINST; i++) {
        uint8_t *p = w->inst[0] + i * CMV_INST;
        cmv_w32(p, cmv_rec_at[0] + CMV_REC);
        p[5] = 1;
        cmv_w32(p + 8, 0x57000000u | i);
        cmv_w32(p + 20, 0x0C0DE000u | i);
    }
    cmv_w32(w->toc + 0x100 - 76, 0x0E000001u);
    cmv_w32(w->toc + 0x100 - 72, 0x0E000002u);

    i = 0;
#define CMV_REGION(b_, len_, p_) (c->reg[i].base = (b_), c->reg[i].len = (len_), c->reg[i].p = (p_), i++)
    CMV_REGION(CMV_LOWMEM, 4, w->low);
    CMV_REGION(CMV_G, sizeof w->g, w->g);
    CMV_REGION(cmv_rec_at[0], CMV_RECLEN, w->rec[0]);
    CMV_REGION(cmv_rec_at[1], CMV_RECLEN, w->rec[1]);
    CMV_REGION(cmv_rec_at[2], CMV_RECLEN, w->rec[2]);
    CMV_REGION(cmv_inst_at[0], CMV_INSTLEN, w->inst[0]);
    CMV_REGION(cmv_inst_at[1], CMV_INSTLEN, w->inst[1]);
    CMV_REGION(cmv_inst_at[2], CMV_INSTLEN, w->inst[2]);
    CMV_REGION(CMV_TOC - 0x100u, sizeof w->toc, w->toc);
    CMV_REGION(CMV_STACK, sizeof w->stack, w->stack);
    CMV_REGION(CMV_MISC, sizeof w->misc, w->misc);
#undef CMV_REGION
    c->n_reg = i;
    c->call = cmv_hook;
    c->r[1] = CMV_SP;
    c->r[2] = CMV_TOC;
    c->lr = CMV_SENTINEL;
}

/* _LoadComponent(id, &routine, &refcon) */
static void cmv_set_load(cmv_world *w)
{
    w->c.r[3] = CMV_ID(1);
    w->c.r[4] = CMV_MISC + 0x40u;
    w->c.r[5] = CMV_MISC + 0x44u;
    cmv_w32(cmv_recp(w, 1) + 68, 4);
    w->main_result = 0x00111100u;
}
static void cmv_set_load_fail(cmv_world *w)
{
    cmv_set_load(w);
    w->main_result = 0;
}
static void cmv_set_load_removed(cmv_world *w)
{
    cmv_set_load(w);
    w->removal = 1;
}

/* ResolveCodeFragment(record, &main): flags 8 = fragment first path, 4 = on disk, 2 = tell when found */
static void cmv_set_rcf(cmv_world *w, uint32_t flags)
{
    w->c.r[3] = cmv_reca(w, 1);
    w->c.r[4] = CMV_MISC + 0x40u;
    cmv_w32(cmv_recp(w, 1) + 68, flags | 2u);
    cmv_w16(cmv_recp(w, 1) + 44, 5);
}
static void cmv_set_rcf_disk(cmv_world *w) { cmv_set_rcf(w, 12); }
static void cmv_set_rcf_mem(cmv_world *w) { cmv_set_rcf(w, 8); }
static void cmv_set_rcf_disk2(cmv_world *w) { cmv_set_rcf(w, 4); }
static void cmv_set_rcf_mem2(cmv_world *w) { cmv_set_rcf(w, 0); }

static void cmv_set_unregister(cmv_world *w)
{
    w->c.r[3] = CMV_ID(1);
    cmv_recp(w, 1)[40] = 0x30u;
}

/* _UnloadComponent: the last use of a component with code loaded */
static void cmv_set_unload(cmv_world *w)
{
    w->c.r[3] = CMV_ID(1);
    cmv_w16(cmv_recp(w, 1) + 42, 1);
    cmv_w32(w->misc + 12, 1); /* the connection entry: one use */
    cmv_w32(cmv_recp(w, 1) + 80, CMV_MISC);
    cmv_w32(w->g + 44, CMV_MISC + 0x20u); /* the free entries */
}
static void cmv_set_unload_own(cmv_world *w) /* one connection per instance (flag 8) */
{
    cmv_set_unload(w);
    w->c.r[3] = CMV_ID(1);
    cmv_w32(cmv_recp(w, 1) + 68, 8);
}

static void cmv_set_destroy(cmv_world *w)
{
    w->c.r[3] = CMV_ID(1);
    cmv_w16(cmv_recp(w, 1) + 42, 2);
}

/* DestroyOlder(record 0, 0): list 0 (version 2), 2 and 3 (version 1); 3 ends the list */
static void cmv_set_older(cmv_world *w)
{
    static const unsigned list[3] = { 0, 2, 3 };
    unsigned k;

    w->c.r[3] = cmv_reca(w, 0);
    w->c.r[4] = 0;
    cmv_w32(w->g + 28, cmv_reca(w, 0));
    for (k = 0; k < 3; k++) {
        uint8_t *r = cmv_recp(w, list[k]);
        r[40] = 0x84u;
        cmv_w32(r + 56, k < 2 ? cmv_reca(w, list[k + 1]) : 0);
        cmv_w32(r + 72, k ? 1 : 2);
    }
}

/* KillHeapComponents(0x1000, 0x1FFF): records 2 and 3 are in that heap */
static void cmv_set_kill(cmv_world *w)
{
    w->c.r[3] = 0x1000u;
    w->c.r[4] = 0x1FFFu;
    cmv_w32(w->g + 28, cmv_reca(w, 2));
    cmv_w32(cmv_recp(w, 2) + 56, cmv_reca(w, 3));
}

/* PowerPCCallComponent(params): the instance ID follows the 4 parameter bytes */
static void cmv_set_ppcc(cmv_world *w, uint32_t a5)
{
    w->c.r[3] = CMV_MISC + 0x80u;
    w->misc[0x81] = 4;
    cmv_w32(w->misc + 0x88, CMV_ID(1));
    cmv_w32(cmv_instp(w, 1) + 12, a5);
}
static void cmv_set_ppcc_a5(cmv_world *w) { cmv_set_ppcc(w, 0x00A50000u); }
static void cmv_set_ppcc_no_a5(cmv_world *w) { cmv_set_ppcc(w, 0); }

static void cmv_set_del_(cmv_world *w, uint32_t a5)
{
    w->c.r[3] = CMV_MISC + 0x80u;
    w->c.r[4] = CMV_ID(1);
    cmv_w32(cmv_instp(w, 1) + 12, a5);
}
static void cmv_set_del_a5(cmv_world *w) { cmv_set_del_(w, 0x00A50000u); }
static void cmv_set_del_no_a5(cmv_world *w) { cmv_set_del_(w, 0); }

static void cmv_set_close(cmv_world *w) { w->c.r[3] = CMV_ID(1); }
static void cmv_set_close_self(cmv_world *w)
{
    cmv_set_close(w);
    w->self_close = 1;
}

enum {
    CMV_LOAD, CMV_LOAD_FAIL, CMV_LOAD_REMOVED, CMV_RCF_DISK, CMV_RCF_MEM, CMV_RCF_DISK2, CMV_RCF_MEM2, CMV_UNREG,
    CMV_UNLOAD, CMV_UNLOAD_OWN, CMV_DESTROY, CMV_OLDER, CMV_KILL, CMV_PPCC_A5, CMV_PPCC_0, CMV_DEL_A5, CMV_DEL_0,
    CMV_CLOSE, CMV_CLOSE_SELF, CMV_NSCEN
};

static const cmv_scenario cmv_scen[CMV_NSCEN] = {
    { "_LoadComponent", 0x5658u, 0x5658u, 0x5850u, cmv_set_load },
    { "_LoadComponent (main fails)", 0x5658u, 0x5658u, 0x5850u, cmv_set_load_fail },
    { "_LoadComponent (unregistered)", 0x5658u, 0x5658u, 0x5850u, cmv_set_load_removed },
    { "ResolveCodeFragment disk", 0x1B84u, 0x1B84u, 0x1EA8u, cmv_set_rcf_disk },
    { "ResolveCodeFragment memory", 0x1B84u, 0x1B84u, 0x1EA8u, cmv_set_rcf_mem },
    { "ResolveCodeFragment disk, 2nd", 0x1B84u, 0x1B84u, 0x1EA8u, cmv_set_rcf_disk2 },
    { "ResolveCodeFragment memory, 2nd", 0x1B84u, 0x1B84u, 0x1EA8u, cmv_set_rcf_mem2 },
    { "_UnregisterComponent", 0x44ACu, 0x44ACu, 0x4708u, cmv_set_unregister },
    { "_UnloadComponent", 0x5870u, 0x5870u, 0x5B10u, cmv_set_unload },
    { "_UnloadComponent (own conn.)", 0x5870u, 0x5870u, 0x5B10u, cmv_set_unload_own },
    { "_DestroyComponent", 0x5B34u, 0x5B34u, 0x5BF0u, cmv_set_destroy },
    { "DestroyOlder", 0x5D50u, 0x5D50u, 0x5EF8u, cmv_set_older },
    { "KillHeapComponents", 0x5F18u, 0x5F18u, 0x6000u, cmv_set_kill },
    { "PowerPCCallComponent A5", 0x0000u, 0x0000u, 0x017Cu, cmv_set_ppcc_a5 },
    { "PowerPCCallComponent no A5", 0x0000u, 0x0000u, 0x017Cu, cmv_set_ppcc_no_a5 },
    { "_DelegateComponentCall A5", 0x01A4u, 0x01A4u, 0x0328u, cmv_set_del_a5 },
    { "_DelegateComponentCall no A5", 0x01A4u, 0x01A4u, 0x0328u, cmv_set_del_no_a5 },
    { "_CloseComponent", 0x6FC4u, 0x40A4u, 0x70B8u, cmv_set_close },
    { "_CloseComponent (self-closed)", 0x6FC4u, 0x40A4u, 0x70B8u, cmv_set_close_self },
};

/* One run. Returns 0 if the function returned to its caller with r1 as it was. */
static int cmv_run(cmv_world *w, const uint32_t *code, uint32_t n_code, unsigned s, uint32_t move_target,
                  unsigned move_nth, int move_rec, int move_inst, int dir)
{
    const cmv_scenario *sc = &cmv_scen[s];
    uint32_t at;
    unsigned i;

    cmv_reset(w);
    sc->setup(w);
    w->move_target = move_target;
    w->move_nth = move_nth;
    w->move_rec = move_rec;
    w->move_inst = move_inst;
    w->dir = dir;
    w->c.code = code;
    w->c.code_at = CMV_CODE_AT;
    w->c.n_code = n_code;
    w->c.local_lo = CMV_CODE_AT + sc->lo;
    w->c.local_hi = CMV_CODE_AT + sc->hi;
    w->c.local2_lo = CMV_CODE_AT + 0x8258u; /* the appended stubs */
    w->c.local2_hi = CMV_CODE_AT + 4u * n_code;
    at = ppc_run(&w->c, CMV_CODE_AT + sc->start);

    w->st.ret = cmv_canon(w, w->c.r[3]);
    for (i = 0; i < 16; i++)
        w->st.g[i] = cmv_canon(w, mbm32(w->g + 4 * i));
    for (i = 0; i < CMV_RECLEN / 4; i++)
        w->st.rec[i] = cmv_canon(w, mbm32(w->rec[w->rec_cur] + 4 * i));
    for (i = 0; i < CMV_INSTLEN / 4; i++)
        w->st.inst[i] = cmv_canon(w, mbm32(w->inst[w->inst_cur] + 4 * i));
    for (i = 0; i < 64; i++)
        w->st.misc[i] = cmv_canon(w, mbm32(w->misc + 4 * i));
    return at == CMV_SENTINEL && w->c.r[1] == CMV_SP && !w->c.fault ? 0 : 1;
}

/* NULL = the run that moved behaves like the reference; else what differs */
static const char *cmv_differs(const cmv_world *w, const cmv_world *ref, int rc)
{
    static char what[96];
    unsigned i;

    if (w->c.poison_stores || w->c.poison_loads) {
        snprintf(what, sizeof what, "%u load(s), %u store(s) in the freed block", w->c.poison_loads,
                 w->c.poison_stores);
        return what;
    }
    if (rc)
        return "does not return properly";
    if (w->bad_r2)
        return "r2 wrong at a call";
    if (w->st.ret != ref->st.ret)
        return "result";
    if (w->st.nlog != ref->st.nlog)
        return "calls";
    for (i = 0; i < w->st.nlog; i++)
        if (w->st.log[i].target != ref->st.log[i].target ||
            memcmp(w->st.log[i].arg, ref->st.log[i].arg, 4u * w->st.log[i].nargs)) {
            snprintf(what, sizeof what, "arguments of the call to code+0x%x", (unsigned)w->st.log[i].target);
            return what;
        }
    if (memcmp(w->st.g, ref->st.g, sizeof w->st.g))
        return "globals";
    if (memcmp(w->st.rec, ref->st.rec, sizeof w->st.rec))
        return "record table";
    if (memcmp(w->st.inst, ref->st.inst, sizeof w->st.inst))
        return "instance table";
    if (memcmp(w->st.misc, ref->st.misc, sizeof w->st.misc))
        return "outputs";
    return NULL;
}

/* The repaired sites: during which call the tables move, and which op repairs it (1 table, 2 instances). */
static const struct {
    unsigned scen;
    uint32_t site, target;
    unsigned nth;
    int op;
    int nil; /* the list ends here: checks that nil stays nil, the unrepaired code need not fail */
} cmv_sites[] = {
    { CMV_LOAD, 0x57DCu, 0x55B0u, 0, 1, 0 },
    { CMV_LOAD_FAIL, 0x57DCu, 0x55B0u, 0, 1, 0 },
    { CMV_LOAD_REMOVED, 0x57DCu, 0x55B0u, 0, 1, 0 },
    { CMV_RCF_DISK, 0x1CB8u, 0x8138u, 0, 1, 0 },
    { CMV_RCF_MEM, 0x1CF0u, 0x8150u, 0, 1, 0 },
    { CMV_RCF_DISK2, 0x1DF4u, 0x8138u, 0, 1, 0 },
    { CMV_RCF_MEM2, 0x1E2Cu, 0x8150u, 0, 1, 0 },
    { CMV_UNREG, 0x4524u, 0x7C28u, 0, 1, 0 },
    { CMV_UNLOAD_OWN, 0x5978u, 0x5540u, 0, 1, 0 },
    { CMV_UNLOAD, 0x59C4u, 0x5540u, 0, 1, 0 },
    { CMV_DESTROY, 0x5BB8u, 0x7928u, 0, 1, 0 },
    { CMV_DESTROY, 0x5BB8u, 0x7928u, 1, 1, 0 },
    { CMV_OLDER, 0x5E64u, 0x5C14u, 0, 1, 0 }, /* first candidate, then its own version */
    { CMV_OLDER, 0x5E94u, 0x5C14u, 1, 1, 0 },
    { CMV_OLDER, 0x5EB0u, 0x7FE8u, 0, 1, 0 },
    { CMV_OLDER, 0x5E64u, 0x5C14u, 2, 1, 0 }, /* the last record: the cursor becomes nil */
    { CMV_OLDER, 0x5EB0u, 0x7FE8u, 1, 1, 0 }, /* the cursor is nil */
    { CMV_KILL, 0x5FD8u, 0x7FE8u, 0, 1, 0 },
    { CMV_KILL, 0x5FD8u, 0x7FE8u, 1, 1, 1 }, /* the cursor is nil */
    { CMV_PPCC_A5, 0x0138u, 0x7C10u, 0, 2, 0 },
    { CMV_PPCC_0, 0x0138u, 0x7C10u, 0, 2, 0 },
    { CMV_DEL_A5, 0x02E4u, 0x7C10u, 0, 2, 0 },
    { CMV_DEL_0, 0x02E4u, 0x7C10u, 0, 2, 0 },
    { CMV_CLOSE, 0x7010u, 0x7BB0u, 0, 2, 0 },
    { CMV_CLOSE, 0x7020u, 0x7FA0u, 0, 2, 0 },
};

/* The whole matrix. code[v]: 0 unrepaired, 1 with components_moved_table, 2 with both ops. Returns 0 if every
 * repaired site passes and every unrepaired one fails. */
static int cmv_behavior(const uint32_t *const code[3], const uint32_t n_code[3])
{
    static cmv_world w, ref, plain;
    unsigned s, v, k;
    int bad = 0;

    /* nothing moves: the repaired code calls the same things with the same arguments and leaves the same state;
     * the two intended differences are checked on their own below */
    for (s = 0; s < CMV_NSCEN; s++) {
        if (cmv_run(&plain, code[0], n_code[0], s, 0, 0, 0, 0, CMV_UP)) {
            printf("%s: the unrepaired code does not return\n", cmv_scen[s].name);
            bad = 1;
        }
        for (v = 1; v < 3; v++) {
            const int rc = cmv_run(&w, code[v], n_code[v], s, 0, 0, 0, 0, CMV_UP);
            const char *d = cmv_differs(&w, &plain, rc);
            const int intended = s == CMV_LOAD_REMOVED || (s == CMV_CLOSE_SELF && v == 2);
            if (s == CMV_CLOSE && v == 2) {
                /* _ValidComponentInstance runs in place instead of through the glue: not a hooked call */
                d = rc || w.bad_r2 || w.st.ret != plain.st.ret || w.st.nlog != plain.st.nlog ||
                            memcmp(w.st.g, plain.st.g, sizeof w.st.g) ||
                            memcmp(w.st.inst, plain.st.inst, sizeof w.st.inst)
                        ? "no-move result"
                        : NULL;
            }
            if (d && !intended) {
                printf("%s, op level %u, nothing moves: differs: %s\n", cmv_scen[s].name, v, d);
                bad = 1;
            }
        }
        if (s == CMV_PPCC_A5 || s == CMV_PPCC_0 || s == CMV_DEL_A5 || s == CMV_DEL_0) {
            cmv_run(&w, code[2], n_code[2], s, 0, 0, 0, 0, CMV_UP);
            printf("instructions, %s: %lu before, %lu after\n", cmv_scen[s].name, plain.c.executed,
                   w.c.executed);
            if (w.c.executed > plain.c.executed)
                bad = 1;
        }
    }

    /* unregistered while loading: nil, and the record stays as the unregistering left it */
    for (v = 1; v < 3; v++) {
        for (k = 0; k < 3; k++) {
            const int rc = cmv_run(&w, code[v], n_code[v], CMV_LOAD_REMOVED, k ? 0x55B0u : 0, 0, k != 0, k != 0,
                                  k == 2 ? CMV_DOWN : CMV_UP);
            const uint8_t *r = cmv_recp(&w, 1);
            if (rc || w.st.ret != 0 || mbm16(r + 42) != 0 || r[41] != 2 || mbm32(r + 60) != CMV_MISC + 0xC0u ||
                w.st.nlog != 2 || w.c.poison_loads || w.c.poison_stores) {
                printf("unregistered while loading, op level %u, move %u: wrong\n", v, k);
                bad = 1;
            }
        }
    }
    /* the close routine closed the instance itself: the count of instances drops once */
    cmv_run(&w, code[2], n_code[2], CMV_CLOSE_SELF, 0, 0, 0, 0, CMV_UP);
    if (mbm16(w.g + 12) != 0 || cmv_instp(&w, 1)[5] != 0x82u) {
        printf("self-closed instance: count %u\n", (unsigned)mbm16(w.g + 12));
        bad = 1;
    }
    /* counts after the plain paths */
    cmv_run(&w, code[2], n_code[2], CMV_LOAD, 0x55B0u, 0, 1, 1, CMV_UP);
    bad |= mbm16(cmv_recp(&w, 1) + 42) != 1;
    cmv_run(&w, code[2], n_code[2], CMV_CLOSE, 0x7BB0u, 0, 1, 1, CMV_DOWN);
    bad |= mbm16(w.g + 12) != 0 || mbm32(cmv_instp(&w, 1)) != 0 || cmv_instp(&w, 1)[5] != 0x82u;
    cmv_run(&w, code[2], n_code[2], CMV_DESTROY, 0x7928u, 0, 1, 1, CMV_UP);
    bad |= mbm16(cmv_recp(&w, 1) + 42) != 0 || w.st.nlog < 2;

    /* KillHeapComponents: the next record (3, not nil) is destroyed too, although the tables moved during the
     * first DestroyComponent; unrepaired it is read from the freed block and missed */
    for (v = 0; v < 3; v++) {
        for (k = CMV_UP; k <= CMV_DOWN; k++) {
            unsigned i, killed = 0;

            cmv_run(&w, code[v], n_code[v], CMV_KILL, 0x7FE8u, 0, 1, 1, (int)k);
            for (i = 0; i < w.st.nlog; i++)
                if (w.st.log[i].target == 0x7FE8u && w.st.log[i].arg[0] == CMV_ID(3))
                    killed = 1;
            if (!w.moved || killed != (v != 0 ? 1u : 0u)) {
                printf("KillHeapComponents, op level %u: the next record %s destroyed\n", v,
                       killed ? "is" : "is not");
                bad = 1;
            }
        }
    }

    printf("%-32s %-6s %-9s %-44s %s\n", "function", "site", "moved", "unrepaired", "repaired");
    for (k = 0; k < sizeof cmv_sites / sizeof cmv_sites[0]; k++) {
        const unsigned sc = cmv_sites[k].scen;
        const int op = cmv_sites[k].op;
        int dir;

        for (dir = CMV_UP; dir <= CMV_DOWN; dir++) {
            char before[96];
            const char *d;
            int rc, ok = 1;

            cmv_run(&ref, code[0], n_code[0], sc, 0, 0, 0, 0, dir);
            rc = cmv_run(&w, code[0], n_code[0], sc, cmv_sites[k].target, cmv_sites[k].nth, 1, 1, dir);
            d = w.moved ? cmv_differs(&w, &ref, rc) : "the move did not happen";
            snprintf(before, sizeof before, "%s", d ? d : "passes (NOT FORCED)");
            if (!w.moved || (!d && !cmv_sites[k].nil))
                ok = 0;
            if (!d && cmv_sites[k].nil)
                snprintf(before, sizeof before, "not forced: only checks that nil stays nil");
            /* with the ops up to the one that repairs this site; op 1 sites must pass without op 2 */
            for (v = (unsigned)op; v < 3; v++) {
                cmv_run(&ref, code[v], n_code[v], sc, 0, 0, 0, 0, dir);
                rc = cmv_run(&w, code[v], n_code[v], sc, cmv_sites[k].target, cmv_sites[k].nth, 1,
                            op == 2 || v == 2, dir);
                d = w.moved ? cmv_differs(&w, &ref, rc) : "the move did not happen";
                if (d) {
                    printf("%s 0x%x, op level %u: %s\n", cmv_scen[sc].name, (unsigned)cmv_sites[k].site, v, d);
                    ok = 0;
                }
            }
            /* op 1 alone when both tables move */
            if (op == 1) {
                cmv_run(&ref, code[1], n_code[1], sc, 0, 0, 0, 0, dir);
                rc = cmv_run(&w, code[1], n_code[1], sc, cmv_sites[k].target, cmv_sites[k].nth, 1, 1, dir);
                if (cmv_differs(&w, &ref, rc))
                    ok = 0;
            }
            printf("%-32s 0x%04x %-9s %-44s %s\n", cmv_scen[sc].name, (unsigned)cmv_sites[k].site,
                   dir == CMV_UP ? "higher" : "lower", before, ok ? "passes" : "FAILS");
            bad |= !ok;
        }
    }
    return bad;
}

#endif /* COMPONENTS_MOVED_MODEL_H */
