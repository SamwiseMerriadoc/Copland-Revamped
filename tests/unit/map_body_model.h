/*
 * map_body_model.h — test-only companions of goldenpatch's op coreresources_map_body_check (F-35, F-36):
 *  - map_body_twin(): a host C model of map_body_ok(base, size, mode), written from the rules (64-bit
 *    arithmetic, so no sum can wrap), not from the PowerPC words;
 *  - ppc_run(): a very small interpreter for the few PowerPC instructions the ops' appended code uses, so the
 *    words goldenpatch writes can be run on the host. Every load and store must lie in a listed region: a read
 *    outside the buffer is a fault, not a value.
 * No asset needed.
 */
#ifndef MAP_BODY_MODEL_H
#define MAP_BODY_MODEL_H

#include <stddef.h>
#include <stdint.h>

static uint32_t mbm16(const uint8_t *p) { return ((uint32_t)p[0] << 8) | p[1]; }
static uint32_t mbm32(const uint8_t *p) { return (mbm16(p) << 16) | mbm16(p + 2); }
static int32_t mbm_s16(const uint8_t *p) { return (int32_t)(mbm16(p) ^ 0x8000u) - 0x8000; }

/* 0 = good, 1 = refused. mode 0: a resource fork; mode 1: the map inside a 'lang' resource. */
static int map_body_twin(const uint8_t *b, uint32_t size, int mode)
{
    uint64_t d, m, tl, nl, e, r, q;
    int64_t p, types, refs, i, j;

    if (size < 16)
        return 1;
    d = mbm32(b);
    m = mbm32(b + 4);
    if (m + 0x1E > size)
        return 1;
    tl = m + mbm16(b + m + 0x18);
    nl = m + mbm16(b + m + 0x1A);
    if (mode == 0) {
        types = mbm_s16(b + m + 0x1C) + 1;
        if (types <= 0)
            return 0;
    } else {
        if (tl + 2 > size)
            return 1;
        types = (int64_t)mbm16(b + tl) + 1;
    }
    e = tl + 2;
    if (e + 8 * (uint64_t)types > size)
        return 1;
    for (i = 0; i < types; i++, e += 8) {
        refs = mode == 0 ? mbm_s16(b + e + 4) + 1 : (int64_t)mbm16(b + e + 4) + 1;
        if (refs <= 0)
            continue;
        r = tl + mbm16(b + e + 6);
        if (r + 12 * (uint64_t)refs > size)
            return 1;
        for (j = 0; j < refs; j++, r += 12) {
            if (mbm16(b + r + 2) != 0xFFFFu) {
                p = (int64_t)nl + (mode == 0 ? mbm_s16(b + r + 2) : (int64_t)mbm16(b + r + 2));
                if (p < 0 || p >= (int64_t)size || p + 1 + b[p] > (int64_t)size)
                    return 1;
            }
            q = d + (mbm32(b + r + 4) & 0xFFFFFFu);
            if (d > size || q + 4 > size)
                return 1;
            if (mode != 0 && q + 4 + mbm32(b + q) > size)
                return 1;
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ the interpreter */

typedef struct {
    uint32_t base, len; /* guest address range */
    uint8_t *p;
} ppc_region;

typedef struct ppc_cpu {
    uint32_t r[32], ctr, lr;
    uint8_t cr[8]; /* LT = 8, GT = 4, EQ = 2 */
    ppc_region reg[16];
    size_t n_reg;
    const uint32_t *code; /* the words at guest addresses [code_at, code_at + 4 * n_code) */
    uint32_t code_at, n_code;
    void (*call)(struct ppc_cpu *c, uint32_t target); /* `bl` to an address outside [local_lo, local_hi) */
    uint32_t local_lo, local_hi;                       /* `bl` targets that are executed, not passed to call() */
    uint32_t local2_lo, local2_hi;                     /* a second such range */
    ppc_region poison[2];                              /* freed blocks: accesses are counted (base, len) */
    unsigned poison_loads, poison_stores;
    unsigned long executed;                            /* instructions run */
    uint32_t stop[2];                                  /* leave when pc reaches one of these (0 = unused) */
    int fault;
} ppc_cpu;

static uint8_t *ppc_mem(ppc_cpu *c, uint32_t addr, uint32_t n)
{
    size_t i;
    for (i = 0; i < c->n_reg; i++)
        if (addr >= c->reg[i].base && addr - c->reg[i].base <= c->reg[i].len &&
            c->reg[i].len - (addr - c->reg[i].base) >= n)
            return c->reg[i].p + (addr - c->reg[i].base);
    c->fault = 1;
    return NULL;
}

static int ppc_poisoned(const ppc_cpu *c, uint32_t addr)
{
    return (addr - c->poison[0].base < c->poison[0].len) || (addr - c->poison[1].base < c->poison[1].len);
}

static uint32_t ppc_load(ppc_cpu *c, uint32_t addr, uint32_t n)
{
    const uint8_t *p = ppc_mem(c, addr, n);
    uint32_t v = 0, i;
    c->poison_loads += ppc_poisoned(c, addr) ? 1u : 0u;
    for (i = 0; p && i < n; i++)
        v = (v << 8) | p[i];
    return v;
}

static void ppc_store_n(ppc_cpu *c, uint32_t addr, uint32_t v, uint32_t n)
{
    uint8_t *p = ppc_mem(c, addr, n);
    uint32_t i;
    c->poison_stores += ppc_poisoned(c, addr) ? 1u : 0u;
    for (i = 0; p && i < n; i++)
        p[i] = (uint8_t)(v >> (8u * (n - 1u - i)));
}

static void ppc_store(ppc_cpu *c, uint32_t addr, uint32_t v) { ppc_store_n(c, addr, v, 4); }

static void ppc_cmp(ppc_cpu *c, unsigned f, uint32_t a, uint32_t b, int sign)
{
    if (sign) { /* signed order = unsigned order with the sign bit flipped */
        a ^= 0x80000000u;
        b ^= 0x80000000u;
    }
    c->cr[f] = (uint8_t)(a < b ? 8 : a > b ? 4 : 2);
}

/* Run from guest address pc until control leaves the code (by `b`, fall-through or `blr`) or reaches a stop
 * address. Returns that address (0 for blr with LR 0), or 0xFFFFFFFF on a fault or an unknown instruction. */
static uint32_t ppc_run(ppc_cpu *c, uint32_t pc)
{
    unsigned long steps = 0;

    while (pc >= c->code_at && (pc - c->code_at) / 4u < c->n_code) {
        const uint32_t w = c->code[(pc - c->code_at) / 4u];
        const unsigned op = w >> 26, d = (w >> 21) & 31u, a = (w >> 16) & 31u, b = (w >> 11) & 31u;
        const uint32_t uimm = w & 0xFFFFu, simm = (uimm ^ 0x8000u) - 0x8000u;
        const uint32_t ea = (a ? c->r[a] : 0u) + simm;
        uint32_t next = pc + 4u;
        int record = 0;
        unsigned rd = d;

        if ((c->stop[0] && pc == c->stop[0]) || (c->stop[1] && pc == c->stop[1]))
            break;
        if (c->fault || ++steps > 20000000ul)
            return 0xFFFFFFFFu;
        c->executed++;
        switch (op) {
        case 7: c->r[d] = c->r[a] * simm; break;                        /* mulli */
        case 10: ppc_cmp(c, d >> 2, c->r[a], uimm, 0); break;           /* cmplwi */
        case 11: ppc_cmp(c, d >> 2, c->r[a], simm, 1); break;           /* cmpwi */
        case 12: c->r[d] = c->r[a] + simm; break;                       /* addic */
        case 13: c->r[d] = c->r[a] + simm; record = 1; break;           /* addic. */
        case 14: c->r[d] = (a ? c->r[a] : 0u) + simm; break;            /* addi / li */
        case 15: c->r[d] = (a ? c->r[a] : 0u) + (uimm << 16); break;  /* addis / lis */
        case 16: case 18: {                                             /* bc / b, relative */
            uint32_t disp;
            int take = 1;
            if (w & 2u)
                return 0xFFFFFFFFu;
            if (op == 16) {
                disp = ((w & 0xFFFCu) ^ 0x8000u) - 0x8000u;
                if (d == 16u)                                           /* bdnz */
                    take = --c->ctr != 0;
                else if (d == 12u || d == 4u)                           /* true / false */
                    take = ((c->cr[a >> 2] & (8u >> (a & 3u))) != 0) == (d == 12u);
                else
                    return 0xFFFFFFFFu;
            } else {
                disp = ((w & 0x03FFFFFCu) ^ 0x02000000u) - 0x02000000u;
            }
            if (w & 1u) {
                c->lr = pc + 4u;
                if ((pc + disp < c->local_lo || pc + disp >= c->local_hi) &&
                    (pc + disp < c->local2_lo || pc + disp >= c->local2_hi)) {
                    if (!c->call)
                        return 0xFFFFFFFFu;
                    c->call(c, pc + disp);
                    break;
                }
            }
            if (take)
                next = pc + disp;
            break;
        }
        case 19:
            if (w == 0x4E800421u && c->call) {                          /* bctrl, out of the code */
                c->lr = pc + 4u;
                c->call(c, c->ctr);
                break;
            }
            if (w != 0x4E800020u)
                return 0xFFFFFFFFu;
            next = c->lr;                                               /* blr */
            break;
        case 21: {                                                      /* rlwinm */
            const unsigned mb = (w >> 6) & 31u, me = (w >> 1) & 31u;
            const uint32_t s = c->r[d], rot = b ? (s << b) | (s >> (32u - b)) : s;
            const uint32_t from = 0xFFFFFFFFu >> mb, to = 0xFFFFFFFFu << (31u - me);
            c->r[a] = rot & (mb <= me ? from & to : from | to);
            rd = a;
            record = (int)(w & 1u);
            break;
        }
        case 31: {
            const unsigned xo = (w >> 1) & 0x3FFu;
            const uint32_t x = (a ? c->r[a] : 0u) + c->r[b];
            if (w & 1u)
                return 0xFFFFFFFFu;
            switch (xo) {
            case 0: ppc_cmp(c, d >> 2, c->r[a], c->r[b], 1); break;     /* cmpw */
            case 32: ppc_cmp(c, d >> 2, c->r[a], c->r[b], 0); break;    /* cmplw */
            case 23: c->r[d] = ppc_load(c, x, 4); break;                /* lwzx */
            case 87: c->r[d] = ppc_load(c, x, 1); break;                /* lbzx */
            case 151: ppc_store(c, x, c->r[d]); break;                  /* stwx */
            case 279: c->r[d] = ppc_load(c, x, 2); break;               /* lhzx */
            case 10: case 266: c->r[d] = c->r[a] + c->r[b]; break;      /* addc, add */
            case 8: case 40: c->r[d] = c->r[b] - c->r[a]; break;        /* subfc (carry unused), subf */
        case 28: c->r[a] = c->r[d] & c->r[b]; break;                /* and */
            case 124: c->r[a] = ~(c->r[d] | c->r[b]); break;            /* nor / not */
            case 824:                                                   /* srawi */
                c->r[a] = (c->r[d] >> b) | ((c->r[d] & 0x80000000u) && b ? ~(0xFFFFFFFFu >> b) : 0u);
                break;
            case 444: c->r[a] = c->r[d] | c->r[b]; break;               /* or / mr */
            case 922: c->r[a] = ((c->r[d] & 0xFFFFu) ^ 0x8000u) - 0x8000u; break; /* extsh */
            case 339:                                                   /* mflr */
                if (a != 8u || b != 0u)
                    return 0xFFFFFFFFu;
                c->r[d] = c->lr;
                break;
            case 467:                                                   /* mtlr, mtctr */
                if (a == 8u && b == 0u) {
                    c->lr = c->r[d];
                    break;
                }
                if (a != 9u || b != 0u)
                    return 0xFFFFFFFFu;
                c->ctr = c->r[d];
                break;
            default: return 0xFFFFFFFFu;
            }
            break;
        }
        case 24: c->r[a] = c->r[d] | uimm; break;                       /* ori, nop */
        case 28: c->r[a] = c->r[d] & uimm; rd = a; record = 1; break;   /* andi. */
        case 37: ppc_store(c, ea, c->r[d]); c->r[a] = ea; break;       /* stwu */
        case 38: ppc_store_n(c, ea, c->r[d], 1); break;                 /* stb */
        case 44: ppc_store_n(c, ea, c->r[d], 2); break;                 /* sth */
        case 32: c->r[d] = ppc_load(c, ea, 4); break;                   /* lwz */
        case 34: c->r[d] = ppc_load(c, ea, 1); break;                   /* lbz */
        case 36: ppc_store(c, ea, c->r[d]); break;                      /* stw */
        case 40: c->r[d] = ppc_load(c, ea, 2); break;                   /* lhz */
        case 42: c->r[d] = (ppc_load(c, ea, 2) ^ 0x8000u) - 0x8000u; break; /* lha */
        default: return 0xFFFFFFFFu;
        }
        if (record)
            ppc_cmp(c, 0, c->r[rd], 0, 1);
        pc = next;
    }
    return c->fault ? 0xFFFFFFFFu : pc;
}

#endif /* MAP_BODY_MODEL_H */
