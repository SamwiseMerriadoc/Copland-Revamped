/* SPDX-License-Identifier: MIT */
/* goldenpatch hfsfs_paging_limit_protect (B4 L19 + X4). A synthetic HFSFileSystem (the replaced words and the words
 * the operation relies on) is patched, and the appended code is run word by word against a small volume, with stubs
 * for D11E4's routines it calls or continues in. Asset-free. One case per run: `--child <case>`; a refusal case ends
 * through ch_die, so it is registered with WILL_FAIL. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "coplandhost/buf.h"
#include "coplandhost/sha256.h"
#include "stage4b.h"
#include "stage4b_test.h"

#define CODE_OFF 0x80u
#define CODE_LEN 0x22938u
#define DATA_LEN 0x40u
#define DATA_TOTAL 0x3948u
#define R2 0x100u
#define SLOTS (R2 + DATA_TOTAL - 0x270u) /* limit, used, dirID, volume */
#define MEM 0x10000u
#define SP 0x8000u
#define CALLER_LR 0x5A5A5A5Cu
#define VCB 0x4000u
#define VCB2 0x4800u
#define CATALOG 0x4101u
#define FORK 0x4200u
#define FILECB 0x4300u
#define ITER 0x4400u
#define OBJ 0x4500u
#define OBJ2 0x4600u
#define ITER2 0x4700u
#define REQ 0x5000u
#define VMDIR 0x50u
#define BS 4096u
#define PERM_ERR 0xF500FFCAu
#define FULL_ERR 0xF500FFDEu
#define NOTFOUND 0xF500FFD5u

#define S_EXTEND 0x1A3F4u
#define S_TRUNCATE 0x1B4D4u
#define S_DEALLOC 0x1908u
#define S_OPEN 0x150Cu
#define S_DELETE 0x4DBCu
#define S_MOVE 0x5280u
#define S_EXCHANGE 0x62FCu
#define S_SETPROP 0x7A48u

/* the patched synthetic fork, so that the behaviour case runs the pinned words */
#define SYN_OUT_SHA256 "7ea84ec93405b54bb4d7fe698154a2b0d0fb9a2828c1fa8b2281918e20895220"

static void fail(const char *what, unsigned long at)
{
    fprintf(stderr, "paging limit / folder protection: %s (0x%lx)\n", what, at);
    exit(2);
}

static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }

static const struct { uint32_t off, w; } words[] = {
    { S_EXTEND, 0x7C0802A6u }, { S_TRUNCATE, 0x7C0802A6u }, { S_DEALLOC, 0x48018A59u }, { S_OPEN, 0x80610088u },
    { S_DELETE, 0x80C1004Cu }, { S_MOVE, 0x80810050u }, { S_EXCHANGE, 0x80C10048u }, { S_SETPROP, 0x80C10078u },
    { 0x1A3F8u, 0xBFC1FFF8u }, { 0x1B4D8u, 0x93E1FFFCu }, { 0x1A360u, 0x7C0802A6u }, { 0x114C8u, 0x7C0802A6u },
    { 0x11A10u, 0x7C0802A6u }, { 0x4FECu, 0x88C10039u }, { 0x54D0u, 0x8901003Cu }, { 0x65B8u, 0x88C1003Au },
    { 0x7AF4u, 0x88C10039u }
};
#define N_SITES 8u

/* fault: -1 none, else the index in words[] to spoil */
static void make_fork(ch_buf *f, int fault)
{
    unsigned k;
    uint8_t *p;

    ch_buf_init(f);
    ch_buf_zero(f, CODE_OFF + CODE_LEN + 8u + DATA_LEN);
    p = f->p;
    memcpy(p, "Joy!peffpwpc", 12);
    put16(p + 32, 2);
    put16(p + 34, 2);
    ch_wr32(p + 40, 0xFFFFFFFFu);
    ch_wr32(p + 48, CODE_LEN);
    ch_wr32(p + 52, CODE_LEN);
    ch_wr32(p + 56, CODE_LEN);
    ch_wr32(p + 60, CODE_OFF);
    p[64] = 0;
    p[66] = 4;
    ch_wr32(p + 68, 0xFFFFFFFFu);
    ch_wr32(p + 76, DATA_TOTAL);
    ch_wr32(p + 80, DATA_LEN);
    ch_wr32(p + 84, DATA_LEN);
    ch_wr32(p + 88, CODE_OFF + CODE_LEN + 8u);
    p[92] = 1;
    p[94] = 4;
    for (k = 0; k < sizeof words / sizeof words[0]; k++)
        ch_wr32(p + CODE_OFF + words[k].off, words[k].w ^ (fault == (int)k ? 4u : 0u));
}

static void patch(ch_buf *f, int fault, int bad_hash, int runs)
{
    char in[65];
    int i;

    make_fork(f, fault);
    ch_sha256_hex(f->p, f->len, in);
    for (i = 0; i < runs; i++)
        ch_stage4b_test_hfs_limits(f, bad_hash == 0 ? "no" : in, bad_hash == 1 ? "no" : SYN_OUT_SHA256);
}

/* ------------------------------------------------------------------ the little machine */
typedef struct {
    uint32_t parent;
    const char *name;
    int kind;                 /* 1 folder, 2 file */
    uint32_t type, creator, location, dirid, pylen;
} entry_t;

typedef struct {
    uint8_t mem[MEM];
    entry_t cat[16];
    unsigned ncat, n_search, n_extend, n_truncate, n_dealloc;
    uint32_t extend_err, dealloc_err, partial; /* partial: blocks added although extend_err */
    const ch_buf *f;
} world;

static uint32_t get(const world *w, uint32_t at)
{
    if (at > MEM - 4u)
        fail("bad load", at);
    return ch_rd32(w->mem + at);
}

static void set(world *w, uint32_t at, uint32_t v)
{
    if (at > MEM - 4u)
        fail("bad store", at);
    ch_wr32(w->mem + at, v);
}

static uint32_t search(world *w, uint32_t iter, uint32_t rec)
{
    uint32_t parent = get(w, iter + 0x16);
    const uint8_t *name = w->mem + iter + 0x1A;
    unsigned k;

    w->n_search++;
    for (k = 0; k < w->ncat; k++) {
        const entry_t *e = &w->cat[k];

        if (e->parent != parent || strlen(e->name) != name[0] || memcmp(e->name, name + 1, name[0]) != 0)
            continue;
        memset(w->mem + rec, 0, 102);
        w->mem[rec] = (uint8_t)e->kind;
        if (e->kind == 1) {
            set(w, rec + 6, e->dirid);
        } else {
            set(w, rec + 4, e->type);
            set(w, rec + 8, e->creator);
            set(w, rec + 14, e->location);
            set(w, rec + 30, e->pylen);
        }
        return 0;
    }
    memset(w->mem + rec, 0xEE, 102);
    return NOTFOUND;
}

/* A routine of D11E4 reached by the stubs: what it may change. r[1] is the frame of its caller. */
static void clobber(world *w, uint32_t *r, uint32_t lr)
{
    unsigned k;

    set(w, r[1] + 8, lr);
    for (k = 0; k < 4u; k++)
        set(w, r[1] + 24 + 4 * k, 0xDEAD0100u + k);
    for (k = 3; k <= 12u; k++)
        r[k] = 0xDEAD0000u + k;
    r[0] = 0xDEAD0000u;
}

/* Run from the branch at `site` until the code comes back or leaves for a clean-up path; returns that address. */
static uint32_t run(world *w, uint32_t site, uint32_t *r)
{
    const uint8_t *code = w->f->p + CODE_OFF;
    uint32_t lr, ctr = 0, pc, ret, cr = 0, i = ch_rd32(code + site);
    unsigned steps;

    if ((i >> 26) != 18u)
        fail("the site was not redirected", site);
    pc = site + (((i & 0x03FFFFFCu) ^ 0x02000000u) - 0x02000000u);
    lr = (i & 1u) ? site + 4u : CALLER_LR;
    ret = lr;
    for (steps = 0;; steps++) {
        uint32_t op, d, a, b, simm, uimm, xo, next = pc + 4u;

        if (steps >= 3000u)
            fail("no end", pc);
        if (pc == ret || (pc == 0x4FECu || pc == 0x54D0u || pc == 0x65B8u || pc == 0x7AF4u))
            return pc;
        if (pc < 141624u || CODE_OFF + pc + 4u > w->f->len)
            fail("left the appended code", pc);
        i = ch_rd32(code + pc);
        op = i >> 26;
        d = (i >> 21) & 31u;
        a = (i >> 16) & 31u;
        b = (i >> 11) & 31u;
        xo = (i >> 1) & 0x3FFu;
        uimm = i & 0xFFFFu;
        simm = (uimm ^ 0x8000u) - 0x8000u;
        if (i == 0x7C0802A6u) {
            r[0] = lr;
        } else if (i == 0x7C0803A6u) {
            lr = r[0];
        } else if (op == 31 && xo == 467) {
            ctr = r[d];
        } else if (i == 0x4E800020u) {
            next = lr;
        } else if (op == 14) {
            r[d] = (a ? r[a] : 0) + simm;
        } else if (op == 15) {
            r[d] = (a ? r[a] : 0) + (uimm << 16);
        } else if (op == 24) {
            r[a] = r[d] | uimm;
        } else if (op == 32) {
            r[d] = get(w, r[a] + simm);
        } else if (op == 34) {
            r[d] = w->mem[(r[a] + simm) % MEM];
        } else if (op == 40) {
            r[d] = get(w, r[a] + simm) >> 16;
        } else if (op == 36) {
            set(w, r[a] + simm, r[d]);
        } else if (op == 37) {
            set(w, r[a] + simm, r[d]);
            r[a] += simm;
        } else if (op == 21) {
            uint32_t sh = b, mb = (i >> 6) & 31u, me = (i >> 1) & 31u, x = r[d], m;

            x = sh ? (x << sh) | (x >> (32u - sh)) : x;
            m = (0xFFFFFFFFu >> mb) & (0xFFFFFFFFu << (31u - me));
            r[a] = x & m;
        } else if (op == 31 && xo == 266) {
            r[d] = r[a] + r[b];
        } else if (op == 31 && xo == 40) {
            r[d] = r[b] - r[a];
        } else if (op == 31 && xo == 444) {
            r[a] = r[d] | r[b];
        } else if (op == 31 && xo == 459) {
            if (r[b] == 0)
                fail("division by zero", pc);
            r[d] = r[a] / r[b];
        } else if (op == 31 && xo == 235) {
            r[d] = r[a] * r[b];
        } else if (op == 31 && xo == 104) {
            r[d] = 0u - r[a];
        } else if (op == 11 || op == 10 || (op == 31 && xo == 32)) {
            uint32_t flip = op == 11 ? 0x80000000u : 0u;
            uint32_t x = r[a], y = op == 31 ? r[b] : (op == 11 ? simm : uimm);

            cr = x == y ? 2u : ((x ^ flip) < (y ^ flip) ? 8u : 4u);
        } else if (op == 16 && (d & 0x14u) == 0x10u) { /* bdnz */
            if (--ctr != 0)
                next = pc + (simm & ~3u);
        } else if (op == 16 && (d & 0x14u) == 4u) {    /* on a bit of cr0 */
            if (((cr & (8u >> a)) != 0) == ((d & 8u) != 0))
                next = pc + (simm & ~3u);
        } else if (op == 18) {
            uint32_t to = pc + (((i & 0x03FFFFFCu) ^ 0x02000000u) - 0x02000000u);

            if (!(i & 1u)) {
                next = to;
                if (to == 0x1A3F8u || to == 0x1B4D8u) {
                    /* the rest of ForkExtend / ForkTruncate; r0 is where it returns */
                    uint32_t fork = r[4], size = r[6], back = r[0], phys = get(w, fork + 0x58), res = 0;
                    uint32_t round = (size + BS - 1u) / BS * BS;

                    if (to == 0x1A3F8u) {
                        w->n_extend++;
                        res = w->extend_err;
                        if (res != 0)
                            phys += w->partial * BS;
                        else if (size > phys)
                            phys += (size - phys + BS - 1u) / BS * BS;
                    } else {
                        w->n_truncate++;
                        if (round < phys)
                            phys = round;
                    }
                    set(w, fork + 0x58, phys);
                    clobber(w, r, back);
                    r[3] = res;
                    lr = back;
                    next = back;
                }
            } else if (to < 141624u) {
                uint32_t res = 0;

                if (to == 0x114C8u) {
                    if (r[3] != CATALOG)
                        fail("unexpected catalog", pc);
                    res = search(w, r[4], r[5]);
                } else if (to == 0x11A10u) {
                    uint32_t from = r[3], iter = r[5];

                    set(w, iter + 0x16, get(w, from));
                    memcpy(w->mem + iter + 0x1A, w->mem + from + 4, (size_t)w->mem[from + 4] + 1u);
                } else if (to == 0x1A360u) {
                    w->n_dealloc++;
                    if (r[3] != VCB || get(w, r[4]) != FILECB)
                        fail("unexpected FileDeallocate arguments", pc);
                    res = w->dealloc_err;
                } else {
                    fail("unknown call", to);
                }
                clobber(w, r, pc + 4u);
                r[3] = res;
                lr = pc + 4u;
            } else {
                lr = pc + 4u;
                next = to;
            }
        } else {
            fail("unknown instruction", pc);
        }
        pc = next;
    }
}

/* ------------------------------------------------------------------ the volume */
static void set_iter(world *w, uint32_t iter, uint32_t parent, const char *name)
{
    set(w, iter + 0x16, parent);
    w->mem[iter + 0x1A] = (uint8_t)strlen(name);
    memcpy(w->mem + iter + 0x1B, name, strlen(name));
}

static entry_t *add(world *w, uint32_t parent, const char *name, int kind)
{
    entry_t *e = &w->cat[w->ncat++];

    memset(e, 0, sizeof *e);
    e->parent = parent;
    e->name = name;
    e->kind = kind;
    return e;
}

#define OSTYPE(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

static void add_marker(world *w, uint32_t dir)
{
    entry_t *e = add(w, dir, "(Protected)", 2);

    e->type = OSTYPE('p', 'r', 'o', 't');
    e->creator = OSTYPE('k', 'r', 'n', 'l');
}

static void reset(world *w, const ch_buf *f)
{
    memset(w, 0, sizeof *w);
    w->f = f;
    set(w, VCB + 40, VCB + 0x100);
    set(w, VCB + 0x100, CATALOG);
    set(w, VCB + 0x100 + 72, BS);           /* the block size, where ForkExtend (0x1A47C) reads it */
    set(w, VCB2 + 40, VCB2 + 0x100);
    set(w, VCB2 + 0x100, CATALOG);
    set(w, VCB2 + 0x100 + 72, BS);
    set(w, FORK + 0x3C, FILECB);
    set(w, FILECB + 0x28, ITER);
    set_iter(w, ITER, VMDIR, "VM00000001");
}

static void frame(uint32_t *r)
{
    memset(r, 0, 32u * sizeof *r);
    r[1] = SP;
    r[2] = R2;
    r[31] = 0x31313131u;
}

/* MappedFileOpenScratch's hook */
static void open_scratch(world *w, uint32_t vcb, uint32_t dir)
{
    uint32_t r[32];

    frame(r);
    set(w, SP + 56, vcb);
    set(w, SP + 136, dir);
    if (run(w, S_OPEN, r) != S_OPEN + 4u || r[1] != SP || r[2] != R2 || r[3] != dir || r[31] != 0x31313131u)
        fail("the scratch open must go on with VM Files' dirID", S_OPEN);
}

static uint32_t resize(world *w, uint32_t site, uint32_t size)
{
    uint32_t r[32];

    frame(r);
    r[3] = VCB;
    r[4] = FORK;
    r[5] = 1;
    r[6] = size;
    if (run(w, site, r) != CALLER_LR || r[1] != SP || r[2] != R2 || r[31] != 0x31313131u)
        fail("a resize must return to its caller", site);
    return r[3];
}

static void close_scratch(world *w)
{
    uint32_t r[32];

    frame(r);
    r[3] = VCB;
    r[4] = SP + 76;
    set(w, SP + 76, FILECB);
    if (run(w, S_DEALLOC, r) != S_DEALLOC + 4u || r[1] != SP || r[3] != w->dealloc_err)
        fail("the deallocation must go on with its result", S_DEALLOC);
}

static void limit_mb(world *w, uint32_t mb)
{
    entry_t *e = add(w, VMDIR, "Paging Limit", 2);

    e->type = OSTYPE('p', 'l', 'i', 'm');
    e->creator = OSTYPE('k', 'r', 'n', 'l');
    e->location = mb;
}

#define LIMIT(w) get((w), SLOTS)
#define USED(w) get((w), SLOTS + 4u)

static void limit_rules(const ch_buf *f)
{
    static world w;

    /* before any scratch file nothing is counted or refused */
    reset(&w, f);
    set(&w, SLOTS, 8u);
    if (resize(&w, S_EXTEND, 100000u) != 0 || USED(&w) != 0 || w.n_extend != 1 || w.n_search != 0)
        fail("no scratch folder yet", 1);
    /* no limit file */
    reset(&w, f);
    open_scratch(&w, VCB, VMDIR);
    if (LIMIT(&w) != 0 || get(&w, SLOTS + 8u) != VMDIR || get(&w, SLOTS + 12u) != VCB)
        fail("no file, no limit", 2);
    if (resize(&w, S_EXTEND, 1u) != 0 || USED(&w) != 8u || resize(&w, S_EXTEND, 100u * BS) != 0 || USED(&w) != 800u)
        fail("counted in 512-byte units", 3);
    if (resize(&w, S_TRUNCATE, 10u * BS) != 0 || USED(&w) != 80u || w.n_truncate != 1)
        fail("a truncation is subtracted", 4);
    /* the lowest limit: 128 MB = 32768 blocks = 262144 units */
    limit_mb(&w, 128);
    open_scratch(&w, VCB, VMDIR);
    if (LIMIT(&w) != 128u * 2048u || USED(&w) != 80u)
        fail("the limit is read at the next open", 5);
    if (resize(&w, S_EXTEND, 32768u * BS) != 0 || USED(&w) != 262144u)
        fail("exactly the limit is allowed", 6);
    w.n_extend = 0;
    if (resize(&w, S_EXTEND, 32768u * BS + 1u) != FULL_ERR || w.n_extend != 0 || USED(&w) != 262144u
        || get(&w, FORK + 0x58) != 32768u * BS)
        fail("over the limit: disk full, the volume untouched", 7);
    set(&w, SLOTS, 8u);
    if (resize(&w, S_EXTEND, 4u * BS) != 0 || w.n_extend != 1)
        fail("nothing to add is never refused", 8);
    /* what a failing extension really added is counted */
    set(&w, SLOTS, 0);
    w.extend_err = FULL_ERR;
    w.partial = 2;
    if (resize(&w, S_EXTEND, 33000u * BS) != FULL_ERR || USED(&w) != 262160u)
        fail("a partial allocation", 9);
    w.extend_err = 0;
    /* another folder's and another volume's forks pass, uncounted */
    set(&w, SLOTS, 8u);
    set_iter(&w, ITER, VMDIR + 1u, "VM00000001");
    w.n_extend = 0;
    if (resize(&w, S_EXTEND, 40000u * BS) != 0 || USED(&w) != 262160u || w.n_extend != 1
        || resize(&w, S_TRUNCATE, 0) != 0 || USED(&w) != 262160u)
        fail("another folder's fork", 10);
    set_iter(&w, ITER, VMDIR, "VM00000001");
    set(&w, SLOTS + 12u, VCB2);
    set(&w, FORK + 0x58, 0);
    if (resize(&w, S_EXTEND, 40000u * BS) != 0 || USED(&w) != 262160u)
        fail("another volume's fork", 11);
    set(&w, SLOTS + 12u, VCB);
    set(&w, FORK + 0x3C, 0);
    if (resize(&w, S_EXTEND, 40001u * BS) != 0 || USED(&w) != 262160u)
        fail("a fork without a file CB", 12);
    set(&w, FORK + 0x3C, FILECB);
    open_scratch(&w, VCB2, VMDIR + 7u);
    if (get(&w, SLOTS + 8u) != VMDIR || get(&w, SLOTS + 12u) != VCB || USED(&w) != 262160u)
        fail("a scratch file on a second volume changes nothing", 13);
    /* deletion: by the catalog record's physical length, never below zero */
    reset(&w, f);
    open_scratch(&w, VCB, VMDIR);
    set(&w, SLOTS + 4u, 500u);
    add(&w, VMDIR, "VM00000001", 2)->pylen = 16u * BS;
    w.dealloc_err = FULL_ERR;
    close_scratch(&w);
    if (USED(&w) != 500u)
        fail("a failed deallocation subtracts nothing", 14);
    w.dealloc_err = 0;
    close_scratch(&w);
    if (USED(&w) != 372u)
        fail("a deletion is subtracted", 15);
    w.cat[0].pylen = 0x30000000u;
    close_scratch(&w);
    if (USED(&w) != 0 || w.n_dealloc != 3)
        fail("not below zero", 16);
    set_iter(&w, ITER, VMDIR + 1u, "x");
    set(&w, SLOTS + 4u, 500u);
    close_scratch(&w);
    if (USED(&w) != 500u)
        fail("another folder's deletion", 17);
    /* the limit file: its type, creator, range, a new VM Files folder */
    reset(&w, f);
    limit_mb(&w, 70000u);
    open_scratch(&w, VCB, VMDIR);
    if (LIMIT(&w) != 4095u * 2048u)
        fail("at most 4095 MB", 18);
    w.cat[0].type = OSTYPE('s', 'w', 'a', 'p');
    open_scratch(&w, VCB, VMDIR);
    if (LIMIT(&w) != 0)
        fail("another type is no limit", 19);
    w.cat[0].type = OSTYPE('p', 'l', 'i', 'm');
    w.cat[0].location = 0;
    open_scratch(&w, VCB, VMDIR);
    if (LIMIT(&w) != 0)
        fail("zero is no limit", 22);
    /* below the floor, the floor; a damaged negative value, the cap */
    {
        static const uint32_t in[7] = { 1u, 32u, 80u, 127u, 129u, 256u, 0xFFFFFFFFu };
        static const uint32_t out[7] = { 128u, 128u, 128u, 128u, 129u, 256u, 4095u };
        unsigned k;

        for (k = 0; k < 7u; k++) {
            w.cat[0].location = in[k];
            open_scratch(&w, VCB, VMDIR);
            if (LIMIT(&w) != out[k] * 2048u)
                fail("the floor", 100u + k);
        }
    }
    w.cat[0].location = 4095u;
    w.cat[0].creator = 0;
    open_scratch(&w, VCB, VMDIR);
    if (LIMIT(&w) != 0)
        fail("another creator is no limit", 20);
    set(&w, SLOTS + 4u, 99u);
    open_scratch(&w, VCB, VMDIR + 3u);
    if (get(&w, SLOTS + 8u) != VMDIR + 3u || USED(&w) != 0)
        fail("a new VM Files folder starts at zero", 21);
    /* a limit below what is in use removes nothing: no growth until enough is freed */
    reset(&w, f);
    open_scratch(&w, VCB, VMDIR);
    if (resize(&w, S_EXTEND, 40000u * BS) != 0)
        fail("no limit yet", 23);
    limit_mb(&w, 32);
    open_scratch(&w, VCB, VMDIR);
    w.n_extend = 0;
    if (LIMIT(&w) != 262144u || USED(&w) != 320000u || get(&w, FORK + 0x58) != 40000u * BS || w.n_truncate != 0
        || resize(&w, S_EXTEND, 40001u * BS) != FULL_ERR || w.n_extend != 0)
        fail("over the new limit: refused, the fork kept", 24);
    if (resize(&w, S_TRUNCATE, 100u * BS) != 0 || USED(&w) != 800u || resize(&w, S_EXTEND, 200u * BS) != 0
        || USED(&w) != 1600u)
        fail("growth again after freeing", 25);
    /* a limit file in a second volume's VM Files is never read */
    reset(&w, f);
    open_scratch(&w, VCB, VMDIR);
    add(&w, VMDIR + 7u, "Paging Limit", 2)->location = 200u;
    w.cat[0].type = OSTYPE('p', 'l', 'i', 'm');
    w.cat[0].creator = OSTYPE('k', 'r', 'n', 'l');
    open_scratch(&w, VCB2, VMDIR + 7u);
    if (LIMIT(&w) != 0 || get(&w, SLOTS + 8u) != VMDIR || get(&w, SLOTS + 12u) != VCB)
        fail("a limit file on a second volume", 26);
}

/* ------------------------------------------------------------------ protected folders */
#define PDIR 0x60u
#define FDIR 0x61u

static void object(world *w, uint32_t obj, uint32_t iter, uint32_t parent, const char *name)
{
    set(w, obj + 0x28, iter);
    set_iter(w, iter, parent, name);
}

/* 1 = refused. The frame is the handler's at the hook. */
static int handler(world *w, uint32_t site)
{
    uint32_t r[32], end, status, exit_at, reg, at;
    unsigned vcb_at, obj_at;

    frame(r);
    switch (site) {
    case S_DELETE:   vcb_at = 64; obj_at = 76; status = 80; exit_at = 0x4FECu; reg = 6; at = 76; break;
    case S_MOVE:     vcb_at = 68; obj_at = 72; status = 84; exit_at = 0x54D0u; reg = 4; at = 80; break;
    case S_EXCHANGE: vcb_at = 64; obj_at = 72; status = 80; exit_at = 0x65B8u; reg = 6; at = 72; break;
    default:         vcb_at = 64; obj_at = 68; status = 80; exit_at = 0x7AF4u; reg = 6; at = 120; break;
    }
    set(w, SP + vcb_at, VCB);
    set(w, SP + obj_at, OBJ);
    if (site == S_EXCHANGE)
        set(w, SP + 76, OBJ2);
    if (site == S_SETPROP)
        set(w, SP + 120, REQ);
    else if (site == S_MOVE)
        set(w, SP + 80, 0x1234u);
    set(w, SP + status, 0x77u);
    end = run(w, site, r);
    if (r[1] != SP || r[2] != R2 || r[31] != 0x31313131u)
        fail("the handler's registers", site);
    if (end == exit_at) {
        if (get(w, SP + status) != PERM_ERR)
            fail("a refusal is permErr", site);
        return 1;
    }
    if (end != site + 4u || get(w, SP + status) != 0x77u || r[reg] != get(w, SP + at))
        fail("going on must load the replaced register", site);
    return 0;
}

static const uint32_t handlers[3] = { S_DELETE, S_MOVE, S_EXCHANGE };

static void property(world *w, unsigned n, uint32_t creator, uint32_t tag)
{
    uint32_t e = REQ + 0x80u + 28u + 0x10u + 28u * n; /* request + lhz(6) + 28 + lwz(36) */

    set(w, e, creator);
    set(w, e + 4, tag);
    set(w, REQ + 32, n + 1u);
}

static void protect_volume(world *w, const ch_buf *f)
{
    reset(w, f);
    put16(w->mem + REQ + 6, 0x80u);
    set(w, REQ + 36, 0x10u);
    add(w, PDIR, "file", 2);
    add(w, PDIR, "sub", 1)->dirid = FDIR + 9u;
    add(w, 2, "System", 1)->dirid = PDIR;
    add(w, FDIR, "file", 2);
    object(w, OBJ2, ITER2, FDIR, "file");
}

static void protect_rules(const ch_buf *f)
{
    static world w;
    unsigned k;

    for (k = 0; k < 3u; k++) {
        uint32_t s = handlers[k];

        protect_volume(&w, f);
        object(&w, OBJ, ITER, PDIR, "file");
        if (handler(&w, s))
            fail("no marker: as before", s);
        object(&w, OBJ, ITER, 2, "System");
        if (handler(&w, s))
            fail("no marker: the folder as before", s);
        add_marker(&w, PDIR);
        if (!handler(&w, s))
            fail("the folder itself", s);
        object(&w, OBJ, ITER, PDIR, "file");
        if (!handler(&w, s))
            fail("a file directly inside", s);
        object(&w, OBJ, ITER, PDIR, "sub");
        if (!handler(&w, s))
            fail("a folder directly inside", s);
        object(&w, OBJ, ITER, PDIR + 40u, "file");
        add(&w, PDIR + 40u, "file", 2);
        if (handler(&w, s))
            fail("deeper items are free", s);
        object(&w, OBJ, ITER, PDIR, "(Protected)");
        if (handler(&w, s))
            fail("the marker itself is free", s);
        w.cat[w.ncat - 2u].type = 0; /* a file of that name that is not the marker */
        object(&w, OBJ, ITER, PDIR, "file");
        if (handler(&w, s))
            fail("only the marker's type protects", s);
        set(&w, OBJ + 0x28, 0);
        if (handler(&w, s))
            fail("an object without a catalog key", s);
    }
    protect_volume(&w, f);
    add_marker(&w, PDIR);
    object(&w, OBJ, ITER, FDIR, "file");
    object(&w, OBJ2, ITER2, PDIR, "file");
    if (!handler(&w, S_EXCHANGE))
        fail("the second object of an exchange", S_EXCHANGE);
    /* properties: only a rename is checked */
    object(&w, OBJ, ITER, PDIR, "file");
    property(&w, 0, OSTYPE('f', 'm', 'g', 'r'), OSTYPE('f', 'i', 'n', 'f'));
    w.n_search = 0;
    if (handler(&w, S_SETPROP) || w.n_search != 0)
        fail("Finder information is written, without a catalog search", 1);
    property(&w, 1, OSTYPE('x', 'x', 'x', 'x'), OSTYPE('o', 'n', 'a', 'm'));
    if (handler(&w, S_SETPROP))
        fail("another creator's onam is no rename", 2);
    property(&w, 2, OSTYPE('f', 'm', 'g', 'r'), OSTYPE('o', 'n', 'a', 'm'));
    if (!handler(&w, S_SETPROP))
        fail("a rename in the third entry", 3);
    set(&w, REQ + 32, 2);
    if (handler(&w, S_SETPROP))
        fail("no entry past the count", 4);
    set(&w, REQ + 32, 0);
    if (handler(&w, S_SETPROP))
        fail("an empty list", 5);
    set(&w, REQ + 32, 3);
    object(&w, OBJ, ITER, FDIR, "file");
    if (handler(&w, S_SETPROP))
        fail("a rename elsewhere", 6);
}

int main(int argc, char **argv)
{
    ch_buf f;
    const char *c;

    if (argc != 3 || strcmp(argv[1], "--child") != 0) {
        fprintf(stderr, "usage: test_goldenpatch_hfs_limits --child <case>\n");
        return 2;
    }
    c = argv[2];
    if (strcmp(c, "patch_ok") == 0) {
        patch(&f, -1, -1, 1);
    } else if (strcmp(c, "limit_rules") == 0) {
        patch(&f, -1, -1, 1);
        limit_rules(&f);
    } else if (strcmp(c, "protect_rules") == 0) {
        patch(&f, -1, -1, 1);
        protect_rules(&f);
    } else {
        /* refusals: each ends in ch_die */
        if (strcmp(c, "second_run") == 0)
            patch(&f, -1, -1, 2);
        else if (strcmp(c, "wrong_hash") == 0)
            patch(&f, -1, 0, 1);
        else if (strcmp(c, "wrong_result") == 0)
            patch(&f, -1, 1, 1);
        else if (strcmp(c, "wrong_site") == 0)
            patch(&f, (int)N_SITES - 1, -1, 1);
        else if (strcmp(c, "wrong_context") == 0)
            patch(&f, (int)(sizeof words / sizeof words[0]) - 1, -1, 1);
        else
            return 2;
        return 0; /* not refused: WILL_FAIL makes this a failure */
    }
    printf("ok %s\n", c);
    return 0;
}
