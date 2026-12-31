/* nct_run.c -- script loader and interpreter (C99 + POSIX.1-2008 string functions). */
#define _POSIX_C_SOURCE 200809L
#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "nct.h"

enum { R_OK = 0, R_FAIL = 1, R_SKIP = 2, R_ERR = 3 };

static int failf(ctx *c, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(c->lasterr, sizeof c->lasterr, fmt, ap);
    va_end(ap);
    return R_FAIL;
}
static int errf(ctx *c, const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(c->lasterr, sizeof c->lasterr, fmt, ap);
    va_end(ap);
    return R_ERR;
}

/* ------------------------------------------------------------ small utils */
static const char *ipstr(uint32_t a, char *b) {
    sprintf(b, "%u.%u.%u.%u", a >> 24, (a >> 16) & 255, (a >> 8) & 255, a & 255);
    return b;
}

static void *xrealloc(void *p, size_t n) {
    void *q = realloc(p, n);
    if (!q) { fprintf(stderr, "out of memory\n"); exit(2); }
    return q;
}

static var *var_get(ctx *c, const char *name) {
    int i;
    for (i = 0; i < c->nvars; i++)
        if (strcmp(c->vars[i].name, name) == 0) return &c->vars[i];
    return NULL;
}
static var *var_slot(ctx *c, const char *name) {
    var *v = var_get(c, name);
    if (v) return v;
    if (c->nvars >= NCT_MAXVARS) return NULL;
    v = &c->vars[c->nvars++];
    memset(v, 0, sizeof *v);
    snprintf(v->name, sizeof v->name, "%s", name);
    return v;
}
static int var_set_num(ctx *c, const char *name, uint64_t n) {
    var *v = var_slot(c, name);
    if (!v) return -1;
    free(v->str);
    v->str = NULL;
    v->num = n;
    return 0;
}
static int var_set_str(ctx *c, const char *name, const char *s, size_t n) {
    var *v = var_slot(c, name);
    if (!v) return -1;
    free(v->str);
    v->str = xrealloc(NULL, n + 1);
    memcpy(v->str, s, n);
    v->str[n] = 0;
    v->slen = n;
    return 0;
}

/* duration: 500, 500ms, 2s, 3m, 1h (suffix only after a digit) */
static int parse_dur(ctx *c, const char *s, uint32_t *ms) {
    char buf[64];
    size_t n = strlen(s);
    uint64_t mul = 1, v;
    if (n == 0 || n >= sizeof buf) { nct_seterr(c, "bad duration"); return -1; }
    memcpy(buf, s, n + 1);
    if (n >= 3 && strcmp(buf + n - 2, "ms") == 0 && isdigit((unsigned char)buf[n - 3])) { buf[n - 2] = 0; }
    else if (n >= 2 && isdigit((unsigned char)buf[n - 2]) && buf[n - 1] == 's') { buf[n - 1] = 0; mul = 1000; }
    else if (n >= 2 && isdigit((unsigned char)buf[n - 2]) && buf[n - 1] == 'm') { buf[n - 1] = 0; mul = 60000; }
    else if (n >= 2 && isdigit((unsigned char)buf[n - 2]) && buf[n - 1] == 'h') { buf[n - 1] = 0; mul = 3600000; }
    if (nct_num(c, buf, &v) != 0) return -1;
    *ms = (uint32_t)(v * mul);
    return 0;
}
static int kvdur(ctx *c, cmd *k, const char *key, uint32_t def, uint32_t *ms) {
    const char *v = nct_kv(k, key, NULL);
    if (!v) { *ms = def; return 0; }
    return parse_dur(c, v, ms);
}

/* ------------------------------------------------------------ tokenizer */
static int is_kvstart(const char *p, size_t *kl, int *op, size_t *oplen) {
    size_t n = 0;
    if (!(isalpha((unsigned char)*p) || *p == '_')) return 0;
    while (isalnum((unsigned char)p[n]) || p[n] == '_' || p[n] == '.') n++;
    if (p[n] == '=') { *op = 0; *oplen = 1; }
    else if (p[n] == '!' && p[n + 1] == '=') { *op = 1; *oplen = 2; }
    else if (p[n] == '>' && p[n + 1] == '=') { *op = 2; *oplen = 2; }
    else if (p[n] == '<' && p[n + 1] == '=') { *op = 3; *oplen = 2; }
    else return 0;
    *kl = n;
    return 1;
}

/* parse one value (quoted or bare) starting at *pp; writes into pool */
static int take_value(const char **pp, char *pool, size_t *po, const char **val, size_t *vlen, int *quoted, char *err) {
    const char *p = *pp;
    size_t start = *po;
    *quoted = 0;
    if (*p == '"') {
        *quoted = 1;
        p++;
        while (*p && *p != '"') {
            if (*p == '\\' && p[1]) {
                p++;
                switch (*p) {
                case 'n': pool[(*po)++] = '\n'; p++; break;
                case 'r': pool[(*po)++] = '\r'; p++; break;
                case 't': pool[(*po)++] = '\t'; p++; break;
                case '0': pool[(*po)++] = 0; p++; break;
                case 'x': {
                    unsigned v;
                    char h[3] = {0, 0, 0};
                    if (!isxdigit((unsigned char)p[1]) || !isxdigit((unsigned char)p[2])) {
                        snprintf(err, NCT_ERRLEN, "bad \\x escape");
                        return -1;
                    }
                    h[0] = p[1]; h[1] = p[2];
                    v = (unsigned)strtoul(h, NULL, 16);
                    pool[(*po)++] = (char)v;
                    p += 3;
                    break;
                }
                default: pool[(*po)++] = *p++; break;
                }
            } else pool[(*po)++] = *p++;
        }
        if (*p != '"') { snprintf(err, NCT_ERRLEN, "unterminated string"); return -1; }
        p++;
    } else {
        while (*p && !isspace((unsigned char)*p)) pool[(*po)++] = *p++;
    }
    *vlen = *po - start;
    pool[(*po)++] = 0;
    *val = pool + start;
    *pp = p;
    return 0;
}

static int tokenize(const char *line, cmd *k, char *err) {
    size_t L = strlen(line), po = 0;
    const char *p = line;
    char *pool = xrealloc(NULL, L + 8 + 2 * (NCT_MAXKV + NCT_MAXPOS));
    int first = 1;
    memset(k, 0, sizeof *k);
    k->pool = pool;
    k->jump = -1;
    for (;;) {
        size_t kl, oplen;
        int op;
        while (isspace((unsigned char)*p)) p++;
        if (*p == 0 || *p == '#') break;
        if (!first && is_kvstart(p, &kl, &op, &oplen)) {
            kv *e;
            if (k->nkv >= NCT_MAXKV) { snprintf(err, NCT_ERRLEN, "too many key=value items"); return -1; }
            e = &k->a[k->nkv++];
            if (kl >= sizeof e->key) { snprintf(err, NCT_ERRLEN, "key too long"); return -1; }
            memcpy(e->key, p, kl);
            e->key[kl] = 0;
            e->op = op;
            p += kl + oplen;
            if (take_value(&p, pool, &po, &e->val, &e->vlen, &e->quoted, err) != 0) return -1;
        } else {
            const char *v;
            size_t vl;
            int q;
            if (take_value(&p, pool, &po, &v, &vl, &q, err) != 0) return -1;
            if (first) {
                if (vl >= sizeof k->name) { snprintf(err, NCT_ERRLEN, "command name too long"); return -1; }
                memcpy(k->name, v, vl + 1);
                first = 0;
            } else {
                if (k->npos >= NCT_MAXPOS) { snprintf(err, NCT_ERRLEN, "too many words"); return -1; }
                k->pos[k->npos] = v;
                k->poslen[k->npos++] = vl;
            }
        }
    }
    return 0;
}

/* ------------------------------------------------------------ program */
typedef struct prog {
    cmd *v;
    int n, cap;
    char **files;      /* owned copies of the script paths (cmd.file points here) */
    int nfiles;
} prog;

static cmd *prog_add(prog *pr) {
    if (pr->n == pr->cap) {
        pr->cap = pr->cap ? pr->cap * 2 : 64;
        pr->v = xrealloc(pr->v, (size_t)pr->cap * sizeof(cmd));
    }
    memset(&pr->v[pr->n], 0, sizeof(cmd));
    return &pr->v[pr->n++];
}

static void dirname_of(const char *path, char *out, size_t cap) {
    const char *s = strrchr(path, '/');
    if (!s) snprintf(out, cap, ".");
    else snprintf(out, cap, "%.*s", (int)(s - path), path);
}

static int load_file(ctx *c, prog *pr, const char *path, int depth, char *err) {
    FILE *f;
    char line[16384];
    int ln = 0;
    char dir[512];
    char *fcopy;
    if (depth > 4) { snprintf(err, NCT_ERRLEN, "include nesting too deep"); return -1; }
    f = fopen(path, "r");
    if (!f) { snprintf(err, NCT_ERRLEN, "cannot open %s", path); return -1; }
    dirname_of(path, dir, sizeof dir);
    fcopy = xrealloc(NULL, strlen(path) + 1);
    memcpy(fcopy, path, strlen(path) + 1);
    pr->files = xrealloc(pr->files, (size_t)(pr->nfiles + 1) * sizeof *pr->files);
    pr->files[pr->nfiles++] = fcopy;
    while (fgets(line, sizeof line, f)) {
        cmd tmp;
        size_t L = strlen(line);
        ln++;
        while (L && (line[L - 1] == '\n' || line[L - 1] == '\r')) line[--L] = 0;
        if (L + 1 >= sizeof line - 1) { snprintf(err, NCT_ERRLEN, "%s:%d: line too long", path, ln); fclose(f); return -1; }
        {
            char e2[NCT_ERRLEN];
            e2[0] = 0;
            if (tokenize(line, &tmp, e2) != 0) {
                snprintf(err, NCT_ERRLEN, "%.100s:%d: %.380s", path, ln, e2);
                fclose(f);
                return -1;
            }
        }
        if (tmp.name[0] == 0) { free(tmp.pool); continue; }
        if (strcmp(tmp.name, "include") == 0) {
            char full[1024];
            if (tmp.npos < 1) { snprintf(err, NCT_ERRLEN, "%s:%d: include needs a path", path, ln); free(tmp.pool); fclose(f); return -1; }
            snprintf(full, sizeof full, "%s/%s", dir, tmp.pos[0]);
            free(tmp.pool);
            if (load_file(c, pr, full, depth + 1, err) != 0) { fclose(f); return -1; }
            continue;
        }
        if (strcmp(tmp.name, "either") == 0) {
            /* split the raw line at ' || ' outside quotes into alternatives */
            const char *p = line + 6;
            const char *segstart = p;
            int inq = 0;
            cmd *head;
            cmd **tail;
            free(tmp.pool);
            head = prog_add(pr);
            head->file = fcopy;
            head->line = ln;
            head->jump = -1;
            snprintf(head->name, sizeof head->name, "either");
            tail = &head->alt;
            for (;; p++) {
                int endseg = 0;
                if (*p == 0) endseg = 1;
                else if (*p == '"' && (p == line || p[-1] != '\\')) inq = !inq;
                else if (!inq && p[0] == '|' && p[1] == '|') endseg = 2;
                if (endseg) {
                    size_t sl = (size_t)(p - segstart);
                    char *seg = xrealloc(NULL, sl + 1);
                    cmd *alt = xrealloc(NULL, sizeof(cmd));
                    char e2[NCT_ERRLEN];
                    memcpy(seg, segstart, sl);
                    seg[sl] = 0;
                    e2[0] = 0;
                    if (tokenize(seg, alt, e2) != 0) {
                        snprintf(err, NCT_ERRLEN, "%.100s:%d: %.380s", path, ln, e2);
                        free(seg);
                        fclose(f);
                        return -1;
                    }
                    free(seg);
                    alt->file = fcopy;
                    alt->line = ln;
                    alt->alt = NULL;
                    *tail = alt;
                    tail = &alt->alt;
                    if (endseg == 1) break;
                    p++;
                    segstart = p + 1;
                }
            }
            continue;
        }
        {
            cmd *d = prog_add(pr);
            *d = tmp;
            d->file = fcopy;
            d->line = ln;
        }
    }
    fclose(f);
    return 0;
}

static int pair_repeats(prog *pr, char *err) {
    int stack[16], sp = 0, i;
    for (i = 0; i < pr->n; i++) {
        if (strcmp(pr->v[i].name, "repeat") == 0) {
            if (sp >= 16) { snprintf(err, NCT_ERRLEN, "repeat nesting too deep"); return -1; }
            stack[sp++] = i;
        } else if (strcmp(pr->v[i].name, "endrepeat") == 0) {
            if (sp == 0) { snprintf(err, NCT_ERRLEN, "%s:%d: endrepeat without repeat", pr->v[i].file, pr->v[i].line); return -1; }
            sp--;
            pr->v[stack[sp]].jump = i;
            pr->v[i].jump = stack[sp];
        }
    }
    if (sp) { snprintf(err, NCT_ERRLEN, "repeat without endrepeat"); return -1; }
    return 0;
}

static void prog_free(prog *pr) {
    int i;
    for (i = 0; i < pr->n; i++) {
        cmd *a = pr->v[i].alt;
        while (a) {
            cmd *nx = a->alt;
            free(a->pool);
            free(a);
            a = nx;
        }
        free(pr->v[i].pool);
    }
    for (i = 0; i < pr->nfiles; i++) free(pr->files[i]);
    free(pr->files);
    free(pr->v);
}

/* ------------------------------------------------------------ stack glue */
static int has_op(const ns_ops *o, const char *n) {
#define H(x) if (strcmp(n, #x) == 0) return o->x != NULL
    H(udp_open); H(udp_sendto); H(udp_recv); H(tcp_listen); H(tcp_connect); H(tcp_send); H(tcp_recv);
    H(tcp_close); H(tcp_abort); H(poll_event); H(dns_resolve); H(memory_in_use); H(get_ip);
#undef H
    return -1;
}

#define NEED(c, name) \
    do { if (!(c)->dry && !(c)->ops->name) { \
        snprintf((c)->skipmsg, sizeof (c)->skipmsg, "op not provided: " #name); return R_SKIP; } } while (0)

static void q_push(ctx *c, const uint8_t *d, size_t n) {
    if (c->nq >= 8192) {
        size_t i, keep = 0;
        for (i = 0; i < c->nq; i++) {
            if (c->q[i].consumed || i < c->nq / 2) { free(c->q[i].data); c->dropped_q += c->q[i].consumed ? 0 : 1; }
            else c->q[keep++] = c->q[i];
        }
        c->nq = keep;
    }
    if (c->nq == c->capq) {
        c->capq = c->capq ? c->capq * 2 : 256;
        c->q = xrealloc(c->q, c->capq * sizeof(qframe));
    }
    c->q[c->nq].ts = c->now;
    c->q[c->nq].len = n;
    c->q[c->nq].data = xrealloc(NULL, n ? n : 1);
    memcpy(c->q[c->nq].data, d, n);
    c->q[c->nq].consumed = 0;
    c->nq++;
    c->chg++;
}

static void q_clear(ctx *c) {
    size_t i;
    for (i = 0; i < c->nq; i++) free(c->q[i].data);
    c->nq = 0;
}

static void ev_push(ctx *c, const ns_event *e) {
    if (c->discard_tx) return;
    if (c->nev >= 4096) {
        memmove(c->evq, c->evq + 2048, (c->nev - 2048) * sizeof(qevent));
        c->nev -= 2048;
    }
    if (c->nev == c->capev) {
        c->capev = c->capev ? c->capev * 2 : 64;
        c->evq = xrealloc(c->evq, c->capev * sizeof(qevent));
    }
    c->evq[c->nev].ev = *e;
    c->evq[c->nev].ts = c->now;
    c->evq[c->nev].consumed = 0;
    c->nev++;
    c->chg++;
}

static void poll_events(ctx *c) {
    ns_event e;
    int guard = 0;
    if (c->dry || !c->started || !c->ops->poll_event) return;
    for (;;) {
        memset(&e, 0, sizeof e);
        e.listener = -1;
        if (c->ops->poll_event(c->stack, &e) != 1) break;
        ev_push(c, &e);
        if (++guard > 100000) break;
    }
}

static void note_bad(ctx *c, const pkt *p, const char *what) {
    c->bad_out++;
    if (c->bad_out == 1) {
        char a[16], b[16];
        snprintf(c->bad_out_msg, sizeof c->bad_out_msg, "%s (ip %s > %s proto %u, len %zu)", what,
                 p->is_ip ? ipstr(p->ip_src, a) : "-", p->is_ip ? ipstr(p->ip_dst, b) : "-", p->ip_proto, p->len);
    }
}

static void deliver(ctx *c, const uint8_t *d, size_t n);

static void drain(ctx *c) {
    static uint8_t buf[NCT_FRAME_MAX];
    int guard = 0;
    if (c->dry || !c->started) return;
    for (;;) {
        size_t n = 0;
        pkt p;
        if (c->ops->tx_frame(c->stack, buf, sizeof buf, &n) != 1) break;
        if (++guard > 200000) break;
        c->frames_out++;
        if (n > sizeof buf) { n = sizeof buf; note_bad(c, &p, "tx_frame length exceeds buffer"); }
        nct_decode(buf, n, &p);
        if (n < 14) note_bad(c, &p, "frame shorter than an Ethernet header");
        else if (p.bad_ip) note_bad(c, &p, "invalid IPv4 header or header checksum");
        else if (p.bad_l4) note_bad(c, &p, "invalid L4 header or checksum");
        if (c->discard_tx) continue;
        /* RFC 826: only the owner of the target protocol address answers.  The simulated peer is that owner for its own
         * address, for the gateway and for the DNS server address of the configuration (the peer plays those hosts);
         * like a real host it does not answer for other addresses, nor for probes (spa 0) or gratuitous requests. */
        if (c->arp_auto && p.is_arp && p.a_op == 1 && p.a_spa != 0 && p.a_spa != p.a_tpa &&
            (p.a_tpa == c->peer_ip || p.a_tpa == c->cfg.gateway || p.a_tpa == c->cfg.dns || (c->arp_also && p.a_tpa == c->arp_also))) {
            frame f;
            memcpy(f.b, p.a_sha, 6);
            memcpy(f.b + 6, c->arp_auto_mac, 6);
            f.b[12] = 0x08; f.b[13] = 0x06;
            f.b[14] = 0; f.b[15] = 1; f.b[16] = 8; f.b[17] = 0; f.b[18] = 6; f.b[19] = 4; f.b[20] = 0; f.b[21] = 2;
            memcpy(f.b + 22, c->arp_auto_mac, 6);
            f.b[28] = (uint8_t)(p.a_tpa >> 24); f.b[29] = (uint8_t)(p.a_tpa >> 16);
            f.b[30] = (uint8_t)(p.a_tpa >> 8); f.b[31] = (uint8_t)p.a_tpa;
            memcpy(f.b + 32, p.a_sha, 6);
            f.b[38] = (uint8_t)(p.a_spa >> 24); f.b[39] = (uint8_t)(p.a_spa >> 16);
            f.b[40] = (uint8_t)(p.a_spa >> 8); f.b[41] = (uint8_t)p.a_spa;
            memset(f.b + 42, 0, 18);
            c->auto_arp++;
            c->ops->rx_frame(c->stack, f.b, 60);
            c->frames_in++;
            continue;
        }
        q_push(c, buf, n);
    }
}

static void deliver(ctx *c, const uint8_t *d, size_t n) {
    if (c->dry) return;
    c->frames_in++;
    c->ops->rx_frame(c->stack, d, n);
    drain(c);
    poll_events(c);
}

static void step_once(ctx *c, uint32_t ms) {
    if (!c->dry && c->started) {
        c->ops->tick(c->stack, ms);
    }
    c->now += ms;
    drain(c);
    poll_events(c);
}

static void adv(ctx *c, uint32_t ms) {
    while (ms) {
        uint32_t s = ms < c->step ? ms : c->step;
        step_once(c, s);
        ms -= s;
    }
}

static int start_stack(ctx *c) {
    if (c->dry) { c->started = 1; return R_OK; }
    if (c->started) {
        c->ops->destroy(c->stack);
        c->started = 0;
    }
    c->stack = c->ops->create(&c->cfg);
    if (!c->stack) return failf(c, "create() returned NULL");
    c->started = 1;
    c->ref = c->now;
    c->have_mem_base = 0;
    drain(c);
    poll_events(c);
    return R_OK;
}

static int ensure_started(ctx *c) { return c->started ? R_OK : start_stack(c); }

typedef int (*checkfn)(ctx *, void *);
/* returns 1 satisfied, 0 timeout, -1 failed */
static int wait_for(ctx *c, uint32_t within, int always, checkfn f, void *arg) {
    uint64_t last;
    uint32_t end;
    int r = f(c, arg);
    if (r != 0) return r;
    if (c->noadvance || c->dry) return 0;
    end = c->now + within;
    last = c->chg;
    while (c->now < end) {
        uint32_t s = end - c->now;
        if (s > c->step) s = c->step;
        step_once(c, s);
        if (always || c->chg != last) {
            last = c->chg;
            r = f(c, arg);
            if (r != 0) return r;
        }
    }
    return 0;
}

/* ------------------------------------------------------------ names */
static int name_find(ctx *c, const char *n) {
    int i;
    for (i = 0; i < c->nnames; i++)
        if (strcmp(c->names[i].name, n) == 0) return i;
    return -1;
}
static int name_set(ctx *c, const char *n, int handle, int kind) {
    int i = name_find(c, n);
    if (i < 0) {
        if (c->nnames >= 48) return -1;
        i = c->nnames++;
    }
    snprintf(c->names[i].name, sizeof c->names[i].name, "%s", n);
    c->names[i].handle = handle;
    c->names[i].kind = kind;
    return 0;
}
static int name_handle(ctx *c, cmd *k, const char *key, int *h) {
    const char *n = nct_kv(k, key, NULL);
    int i;
    if (!n) { nct_seterr(c, "missing %s=", key); return -1; }
    if (c->dry) { *h = 0; return 0; }
    i = name_find(c, n);
    if (i < 0) { nct_seterr(c, "unknown handle name '%s'", n); return -1; }
    *h = c->names[i].handle;
    return 0;
}

/* ------------------------------------------------------------ field access */
typedef struct fv {
    int kind;                 /* 0 absent, 1 number, 2 string */
    uint64_t n;
    unsigned bits;
    const uint8_t *s;
    size_t sl;
    int icase;
} fv;

static uint64_t mac48(const uint8_t *m) {
    uint64_t v = 0;
    int i;
    for (i = 0; i < 6; i++) v = v << 8 | m[i];
    return v;
}

static int f_eth(const pkt *p, const char *key, fv *o) {
#define N(k, v, b) if (strcmp(key, k) == 0) { o->kind = 1; o->n = (v); o->bits = (b); return 1; }
    N("eth_src", mac48(p->eth_src), 48)
    N("eth_dst", mac48(p->eth_dst), 48)
    N("eth_type", p->eth_type, 16)
    N("framelen", p->len, 32)
    return 0;
}
static int f_ip(const pkt *p, const char *key, fv *o) {
    N("src", p->ip_src, 32)
    N("dst", p->ip_dst, 32)
    N("proto", p->ip_proto, 8)
    N("ttl", p->ip_ttl, 8)
    N("ipid", p->ip_id, 16)
    N("tos", p->ip_tos, 8)
    N("df", p->ip_df, 1)
    N("mf", p->ip_mf, 1)
    N("frag", p->ip_frag, 13)
    N("ihl", p->ip_ihl, 4)
    N("totlen", p->ip_totlen, 16)
    N("iplen", p->l4len, 32)
    return 0;
}
static int f_udp(const pkt *p, const char *key, fv *o) {
    N("sport", p->u_sport, 16)
    N("dport", p->u_dport, 16)
    N("ulen", p->u_len, 16)
    N("usum", p->u_sum, 16)
    N("len", p->u_dlen, 32)
    if (strcmp(key, "data") == 0) { o->kind = 2; o->s = p->u_data; o->sl = p->u_dlen; return 1; }
    return 0;
}
static int f_tcp(const pkt *p, const char *key, fv *o) {
    N("sport", p->t_sport, 16)
    N("dport", p->t_dport, 16)
    N("seq", p->t_seq, 32)
    N("ack", p->t_ack, 32)
    N("win", p->t_win, 16)
    N("len", p->t_dlen, 32)
    N("doff", p->t_doff, 4)
    N("urg", p->t_urg, 16)
    if (strcmp(key, "mss") == 0) { if (p->t_mss >= 0) { o->kind = 1; o->n = (uint64_t)p->t_mss; o->bits = 16; } return 1; }
    if (strcmp(key, "wscale") == 0) { if (p->t_wscale >= 0) { o->kind = 1; o->n = (uint64_t)p->t_wscale; o->bits = 8; } return 1; }
    if (strcmp(key, "sackok") == 0) { if (p->t_sackok >= 0) { o->kind = 1; o->n = 1; o->bits = 1; } return 1; }
    if (strcmp(key, "data") == 0) { o->kind = 2; o->s = p->t_data; o->sl = p->t_dlen; return 1; }
    return 0;
}
static int f_icmp(const pkt *p, const char *key, fv *o) {
    N("type", p->ic_type, 8)
    N("code", p->ic_code, 8)
    N("id", p->ic_id, 16)
    N("seq", p->ic_seq, 16)
    N("rest", p->ic_rest, 32)
    N("len", p->ic_dlen, 32)
    if (strcmp(key, "data") == 0) { o->kind = 2; o->s = p->ic_data; o->sl = p->ic_dlen; return 1; }
    if (strncmp(key, "orig_", 5) == 0) {
        if (p->ic_has_orig) {
            if (strcmp(key, "orig_src") == 0) { o->kind = 1; o->n = p->o_src; o->bits = 32; return 1; }
            if (strcmp(key, "orig_dst") == 0) { o->kind = 1; o->n = p->o_dst; o->bits = 32; return 1; }
            if (strcmp(key, "orig_proto") == 0) { o->kind = 1; o->n = p->o_proto; o->bits = 8; return 1; }
            if (strcmp(key, "orig_sport") == 0) { o->kind = 1; o->n = p->o_sport; o->bits = 16; return 1; }
            if (strcmp(key, "orig_dport") == 0) { o->kind = 1; o->n = p->o_dport; o->bits = 16; return 1; }
        } else if (strcmp(key, "orig_src") == 0 || strcmp(key, "orig_dst") == 0 || strcmp(key, "orig_proto") == 0 ||
                   strcmp(key, "orig_sport") == 0 || strcmp(key, "orig_dport") == 0) return 1;
    }
    return 0;
}
static int f_arp(const pkt *p, const char *key, fv *o) {
    N("op", p->a_op, 16)
    N("sha", mac48(p->a_sha), 48)
    N("tha", mac48(p->a_tha), 48)
    N("spa", p->a_spa, 32)
    N("tpa", p->a_tpa, 32)
    N("hw", p->a_hw, 16)
    N("pro", p->a_pro, 16)
    N("hlen", p->a_hlen, 8)
    N("plen", p->a_plen, 8)
    return 0;
}
static int f_dns(const pkt *p, const char *key, fv *o) {
    N("id", p->d_id, 16)
    N("qr", (p->d_flags >> 15) & 1, 1)
    N("opcode", (p->d_flags >> 11) & 15, 4)
    N("aa", (p->d_flags >> 10) & 1, 1)
    N("tc", (p->d_flags >> 9) & 1, 1)
    N("rd", (p->d_flags >> 8) & 1, 1)
    N("ra", (p->d_flags >> 7) & 1, 1)
    N("rcode", p->d_flags & 15, 4)
    N("flags", p->d_flags, 16)
    N("qdcount", p->d_qd, 16)
    N("ancount", p->d_an, 16)
    N("nscount", p->d_ns, 16)
    N("arcount", p->d_ar, 16)
    N("qtype", p->d_qtype, 16)
    N("qclass", p->d_qclass, 16)
    if (strcmp(key, "qname") == 0) {
        if (p->d_qd >= 1) { o->kind = 2; o->s = (const uint8_t *)p->d_qname; o->sl = strlen(p->d_qname); o->icase = 1; }
        return 1;
    }
    return 0;
}
static int f_dhcp(const pkt *p, const char *key, fv *o) {
    N("op", p->h_op, 8)
    N("htype", p->h_htype, 8)
    N("hlen", p->h_hlen, 8)
    N("xid", p->h_xid, 32)
    N("secs", p->h_secs, 16)
    N("flags", p->h_flags, 16)
    N("bflag", (p->h_flags >> 15) & 1, 1)
    N("ciaddr", p->h_ciaddr, 32)
    N("yiaddr", p->h_yiaddr, 32)
    N("siaddr", p->h_siaddr, 32)
    N("giaddr", p->h_giaddr, 32)
    N("chaddr", mac48(p->h_chaddr), 48)
    N("cookie", p->h_cookie_ok, 1)
    if (strcmp(key, "msgtype") == 0) { if (p->h_msgtype >= 0) { o->kind = 1; o->n = (uint64_t)p->h_msgtype; o->bits = 8; } return 1; }
    if (strcmp(key, "reqip") == 0) { if (p->h_has_reqip) { o->kind = 1; o->n = p->h_reqip; o->bits = 32; } return 1; }
    if (strcmp(key, "serverid") == 0) { if (p->h_has_server) { o->kind = 1; o->n = p->h_server; o->bits = 32; } return 1; }
    if (strcmp(key, "lease") == 0) { if (p->h_has_lease) { o->kind = 1; o->n = p->h_lease; o->bits = 32; } return 1; }
    if (strcmp(key, "hostname") == 0) {
        if (p->h_optseen[12]) { o->kind = 2; o->s = (const uint8_t *)p->h_hostname; o->sl = strlen(p->h_hostname); }
        return 1;
    }
    return 0;
}
#undef N

static int proto_known(const char *proto) {
    static const char *const P[] = {"eth", "arp", "ip", "icmp", "udp", "tcp", "dns", "dhcp"};
    size_t i;
    for (i = 0; i < sizeof P / sizeof P[0]; i++)
        if (strcmp(P[i], proto) == 0) return 1;
    return 0;
}

static int proto_ok(const pkt *p, const char *proto) {
    if (strcmp(proto, "eth") == 0) return 1;
    if (strcmp(proto, "arp") == 0) return p->is_arp;
    if (strcmp(proto, "ip") == 0) return p->is_ip && !p->bad_ip;
    if (strcmp(proto, "icmp") == 0) return p->is_icmp;
    if (strcmp(proto, "udp") == 0) return p->is_udp;
    if (strcmp(proto, "tcp") == 0) return p->is_tcp;
    if (strcmp(proto, "dns") == 0) return p->is_dns;
    if (strcmp(proto, "dhcp") == 0) return p->is_dhcp;
    return 0;
}

static int field(const pkt *p, const char *proto, const char *key, fv *o) {
    memset(o, 0, sizeof *o);
    if (strcmp(proto, "arp") == 0) return f_arp(p, key, o) || f_eth(p, key, o);
    if (strcmp(proto, "eth") == 0) return f_eth(p, key, o);
    if (strcmp(proto, "ip") == 0) return f_ip(p, key, o) || f_eth(p, key, o);
    if (strcmp(proto, "icmp") == 0) return f_icmp(p, key, o) || f_ip(p, key, o) || f_eth(p, key, o);
    if (strcmp(proto, "udp") == 0) return f_udp(p, key, o) || f_ip(p, key, o) || f_eth(p, key, o);
    if (strcmp(proto, "tcp") == 0) return f_tcp(p, key, o) || f_ip(p, key, o) || f_eth(p, key, o);
    if (strcmp(proto, "dns") == 0) return f_dns(p, key, o) || f_udp(p, key, o) || f_ip(p, key, o) || f_eth(p, key, o);
    if (strcmp(proto, "dhcp") == 0) return f_dhcp(p, key, o) || f_udp(p, key, o) || f_ip(p, key, o) || f_eth(p, key, o);
    return 0;
}

/* number specification match: *, none, ranges a..b, alternatives a|b, expression */
static int numspec(ctx *c, const char *v, uint64_t got, unsigned bits, int *ok) {
    char buf[256];
    char *tok, *save = NULL;
    uint64_t mask = bits >= 64 ? ~(uint64_t)0 : (((uint64_t)1 << bits) - 1);
    size_t n = strlen(v);
    *ok = 0;
    if (n >= sizeof buf) { nct_seterr(c, "value too long"); return -1; }
    memcpy(buf, v, n + 1);
    for (tok = strtok_r(buf, "|", &save); tok; tok = strtok_r(NULL, "|", &save)) {
        char *dd = strstr(tok, "..");
        uint64_t a, b;
        if (dd) {
            *dd = 0;
            if (nct_num(c, tok, &a) != 0 || nct_num(c, dd + 2, &b) != 0) return -1;
            if (got >= (a & mask) && got <= (b & mask)) *ok = 1;
        } else {
            if (nct_num(c, tok, &a) != 0) return -1;
            if ((a & mask) == got) *ok = 1;
        }
    }
    return 0;
}

#define NCAP 16
typedef struct capt {
    char name[32];
    int isstr;
    uint64_t n;
    const uint8_t *s;
    size_t sl;
} capt;

static int is_ctl(const char *key) {
    return strcmp(key, "within") == 0 || strcmp(key, "delta") == 0 || strcmp(key, "for") == 0 || strcmp(key, "n") == 0 || strcmp(key, "at") == 0;
}

/* 1 match, 0 no match, -1 script error */
static int match_pkt(ctx *c, const pkt *p, const char *proto, cmd *k, int commit, int ctlkeys) {
    capt caps[NCAP];
    int ncap = 0, i;
    if (!c->dry && !proto_ok(p, proto)) return 0;
    for (i = 0; i < k->nkv; i++) {
        kv *e = &k->a[i];
        fv f;
        int ok = 0, r;
        if (is_ctl(e->key) && ctlkeys) { e->used = 1; continue; }
        e->used = 1;
        if (strcmp(proto, "tcp") == 0 && (strcmp(e->key, "flags") == 0 || strcmp(e->key, "flagsx") == 0)) {
            unsigned want = 0, got = p->t_flags;
            const char *v = e->val;
            int contains = 0, exact = strcmp(e->key, "flagsx") == 0, any = 0;
            if (*v == '+') { contains = 1; v++; }
            if (strcmp(v, "*") == 0) any = 1;
            for (; *v && !any; v++) {
                switch (*v) {
                case 'F': want |= 1; break;
                case 'S': want |= 2; break;
                case 'R': want |= 4; break;
                case 'P': want |= 8; break;
                case 'A': want |= 16; break;
                case 'U': want |= 32; break;
                case '.': break;
                default: nct_seterr(c, "bad flag letter '%c'", *v); return -1;
                }
            }
            if (any) ok = 1;
            else if (contains) ok = ((got & want) == want);
            else if (exact) ok = (got & 63) == want;
            else ok = (got & 0x17) == (want & 0x17);
            if (e->op == 1) ok = !ok;
            if (!ok && !c->dry) return 0;
            continue;
        }
        if (strcmp(proto, "dhcp") == 0 && strcmp(e->key, "opt") == 0) {
            uint64_t code;
            if (nct_num(c, e->val, &code) != 0) return -1;
            ok = code < 256 && p->h_optseen[code];
            if (e->op == 1) ok = !ok;
            if (!ok && !c->dry) return 0;
            continue;
        }
        if (!field(p, proto, e->key, &f)) {
            nct_seterr(c, "unknown field '%s' for protocol '%s'", e->key, proto);
            return -1;
        }
        if (c->dry) {
            if (e->val[0] == '@' && !var_get(c, e->val + 1)) var_set_num(c, e->val + 1, 0);
            continue;
        }
        if (f.kind == 2) {
            if (strcmp(e->val, "*") == 0) ok = 1;
            else if (strcmp(e->val, "none") == 0 && e->vlen == 4) ok = 0;
            else if (e->val[0] == '@' && !e->quoted) {
                if (ncap < NCAP) {
                    snprintf(caps[ncap].name, sizeof caps[ncap].name, "%s", e->val + 1);
                    caps[ncap].isstr = 1;
                    caps[ncap].s = f.s;
                    caps[ncap].sl = f.sl;
                    ncap++;
                }
                ok = 1;
            } else if (f.icase) ok = (f.sl == e->vlen && strncasecmp((const char *)f.s, e->val, f.sl) == 0);
            else ok = (f.sl == e->vlen && (f.sl == 0 || memcmp(f.s, e->val, f.sl) == 0));
            if (e->op == 1) ok = !ok;
        } else {
            const char *v = e->val;
            int present = f.kind == 1;
            if (strcmp(v, "*") == 0) ok = present;
            else if (strcmp(v, "none") == 0) ok = !present;
            else if (v[0] == '@') {
                if (present && ncap < NCAP) {
                    snprintf(caps[ncap].name, sizeof caps[ncap].name, "%s", v + 1);
                    caps[ncap].isstr = 0;
                    caps[ncap].n = f.n;
                    ncap++;
                }
                ok = present;
            } else if (!present) ok = 0;
            else if (e->op == 2 || e->op == 3) {
                uint64_t w;
                if (nct_num(c, v, &w) != 0) return -1;
                ok = e->op == 2 ? f.n >= w : f.n <= w;
            } else {
                r = numspec(c, v, f.n, f.bits, &ok);
                if (r != 0) return -1;
            }
            if (e->op == 1) ok = !ok;
        }
        if (!ok) return 0;
    }
    if (commit) {
        for (i = 0; i < ncap; i++) {
            if (caps[i].isstr) var_set_str(c, caps[i].name, (const char *)caps[i].s, caps[i].sl);
            else var_set_num(c, caps[i].name, caps[i].n);
        }
    }
    return 1;
}

static void summarize(const pkt *p, char *b, size_t cap) {
    char a1[16], a2[16];
    if (p->is_arp)
        snprintf(b, cap, "ARP op=%u %s -> %s (spa %s tpa %s)", p->a_op, "sha", "tha", ipstr(p->a_spa, a1), ipstr(p->a_tpa, a2));
    else if (p->is_tcp)
        snprintf(b, cap, "TCP %s:%u > %s:%u flags=%s%s%s%s%s%s seq=%u ack=%u win=%u len=%zu mss=%d", ipstr(p->ip_src, a1), p->t_sport,
                 ipstr(p->ip_dst, a2), p->t_dport, (p->t_flags & 2) ? "S" : "", (p->t_flags & 1) ? "F" : "",
                 (p->t_flags & 4) ? "R" : "", (p->t_flags & 8) ? "P" : "", (p->t_flags & 16) ? "A" : "",
                 (p->t_flags & 32) ? "U" : "", p->t_seq, p->t_ack, p->t_win, p->t_dlen, p->t_mss);
    else if (p->is_dhcp)
        snprintf(b, cap, "DHCP type=%d xid=0x%08x %s > %s", p->h_msgtype, p->h_xid, ipstr(p->ip_src, a1), ipstr(p->ip_dst, a2));
    else if (p->is_dns)
        snprintf(b, cap, "DNS id=%u flags=0x%04x qd=%u an=%u qname=%s", p->d_id, p->d_flags, p->d_qd, p->d_an, p->d_qname);
    else if (p->is_udp)
        snprintf(b, cap, "UDP %s:%u > %s:%u len=%zu", ipstr(p->ip_src, a1), p->u_sport, ipstr(p->ip_dst, a2), p->u_dport, p->u_dlen);
    else if (p->is_icmp)
        snprintf(b, cap, "ICMP type=%u code=%u id=%u seq=%u %s > %s", p->ic_type, p->ic_code, p->ic_id, p->ic_seq, ipstr(p->ip_src, a1), ipstr(p->ip_dst, a2));
    else if (p->is_ip)
        snprintf(b, cap, "IP proto=%u %s > %s totlen=%u frag=%u", p->ip_proto, ipstr(p->ip_src, a1), ipstr(p->ip_dst, a2), p->ip_totlen, p->ip_frag);
    else snprintf(b, cap, "ETH type=0x%04x len=%zu", p->eth_type, p->len);
}

static void describe(const cmd *k, char *b, size_t cap) {
    int i;
    size_t o = 0;
    b[0] = 0;
    for (i = 0; i < k->nkv && o + 40 < cap; i++) {
        static const char *const OPS[] = {"=", "!=", ">=", "<="};
        o += (size_t)snprintf(b + o, cap - o, "%s%s%s%s", i ? " " : "", k->a[i].key, OPS[k->a[i].op],
                              k->a[i].vlen > 40 ? "<long>" : k->a[i].val);
    }
}

static void queue_report(ctx *c, char *out, size_t cap) {
    size_t i, shown = 0, o = 0;
    out[0] = 0;
    for (i = c->nq; i > 0 && shown < 5; i--) {
        pkt p;
        char s[200];
        if (c->q[i - 1].consumed) continue;
        nct_decode(c->q[i - 1].data, c->q[i - 1].len, &p);
        summarize(&p, s, sizeof s);
        o += (size_t)snprintf(out + o, cap - o, "\n#     [t=%u] %s", c->q[i - 1].ts, s);
        shown++;
        if (o + 220 > cap) break;
    }
    if (!shown) snprintf(out, cap, "\n#     (no unconsumed frames from the stack)");
}

/* ---- expect ---- */
typedef struct earg {
    const char *proto;
    cmd *k;
    int have_delta;
    int64_t dmin, dmax;   /* dmax -1 = unbounded */
    int grow;
    int abs;              /* at= : absolute virtual time window */
} earg;

static int exp_check(ctx *c, void *a) {
    earg *e = a;
    size_t i;
    for (i = 0; i < c->nq; i++) {
        pkt p;
        int m;
        if (c->q[i].consumed) continue;
        nct_decode(c->q[i].data, c->q[i].len, &p);
        m = match_pkt(c, &p, e->proto, e->k, 0, 1);
        if (m < 0) return -1;
        if (m == 0) continue;
        if (e->have_delta) {
            int64_t d = (int64_t)c->q[i].ts - (e->abs ? 0 : (int64_t)c->ref);
            if (e->grow) {
                if (d <= c->prev_delta) {
                    failf(c, "frame arrived %lld ms after the reference, previous interval was %lld ms (must be longer: backoff)",
                          (long long)d, (long long)c->prev_delta);
                    return -1;
                }
            } else {
                if (d < e->dmin) {
                    failf(c, "frame arrived too early: %lld ms after the reference, wanted at least %lld ms", (long long)d, (long long)e->dmin);
                    return -1;
                }
                if (e->dmax >= 0 && d > e->dmax) {
                    failf(c, "frame arrived too late: %lld ms after the reference, wanted at most %lld ms", (long long)d, (long long)e->dmax);
                    return -1;
                }
            }
            if (!e->abs) c->prev_delta = d;
        }
        match_pkt(c, &p, e->proto, e->k, 1, 1);
        c->q[i].consumed = 1;
        c->ref = c->q[i].ts;
        return 1;
    }
    return 0;
}

static int validate_keys(ctx *c, cmd *k, const char *proto) {
    pkt p;
    int save = c->dry, r;
    memset(&p, 0, sizeof p);
    p.is_arp = p.is_ip = p.is_icmp = p.is_udp = p.is_tcp = p.is_dns = p.is_dhcp = 1;
    c->dry = 1;
    r = match_pkt(c, &p, proto, k, 0, 1);
    c->dry = save;
    return r < 0 ? R_ERR : R_OK;
}

static int exec_expect(ctx *c, cmd *k) {
    earg e;
    const char *proto = k->npos ? k->pos[0] : NULL;
    uint32_t within = 0;
    const char *dv;
    int r;
    char d[300], rep[1200];
    if (!proto || !proto_known(proto)) return errf(c, "expect needs a protocol: eth arp ip icmp udp tcp dns dhcp");
    memset(&e, 0, sizeof e);
    e.proto = proto;
    e.k = k;
    if (kvdur(c, k, "within", 0, &within) != 0) return R_ERR;
    dv = nct_kv(k, "delta", NULL);
    if (!dv && nct_has(k, "at")) { dv = nct_kv(k, "at", NULL); e.abs = 1; }
    if (dv) {
        e.have_delta = 1;
        if (strcmp(dv, ">prev") == 0) {
            if (c->prev_delta < 0 && !c->dry) return errf(c, "delta=>prev without an earlier delta expectation");
            e.grow = 1;
            e.dmax = 0;
            within = c->ref + 130000 > c->now ? c->ref + 130000 - c->now : 0;
        } else {
            char b2[128];
            char *dd;
            uint32_t lo = 0, hi = 0;
            snprintf(b2, sizeof b2, "%s", dv);
            dd = strstr(b2, "..");
            if (dd) {
                *dd = 0;
                if (parse_dur(c, b2, &lo) != 0 || parse_dur(c, dd + 2, &hi) != 0) return R_ERR;
            } else {
                if (parse_dur(c, b2, &hi) != 0) return R_ERR;
            }
            e.dmin = lo;
            e.dmax = hi;
            within = (e.abs ? 0 : c->ref) + hi > c->now ? (e.abs ? 0 : c->ref) + hi - c->now : 0;
        }
    }
    if (validate_keys(c, k, proto) != R_OK) return R_ERR;
    if (c->dry) return R_OK;
    if (ensure_started(c) != R_OK) return R_FAIL;
    r = wait_for(c, within, 0, exp_check, &e);
    if (r == 1) return R_OK;
    if (r < 0) {
        if (c->lasterr[0] == 0) return R_FAIL;
        return strstr(c->lasterr, "unknown field") || strstr(c->lasterr, "bad ") || strstr(c->lasterr, "undefined") ||
                       strstr(c->lasterr, "unknown symbol") ? R_ERR : R_FAIL;
    }
    describe(k, d, sizeof d);
    queue_report(c, rep, sizeof rep);
    return failf(c, "expected %s frame [%s] within %u ms, none seen. Latest unconsumed frames:%s", proto, d, within, rep);
}

static int exec_expect_none(ctx *c, cmd *k) {
    const char *proto = k->npos ? k->pos[0] : "eth";
    uint32_t dur = 0;
    size_t i;
    if (!proto_known(proto)) return errf(c, "expect_none: unknown protocol '%s'", proto);
    if (kvdur(c, k, "for", 0, &dur) != 0) return R_ERR;
    if (validate_keys(c, k, proto) != R_OK) return R_ERR;
    if (c->dry) return R_OK;
    if (ensure_started(c) != R_OK) return R_FAIL;
    if (dur) adv(c, dur);
    for (i = 0; i < c->nq; i++) {
        pkt p;
        int m;
        if (c->q[i].consumed) continue;
        nct_decode(c->q[i].data, c->q[i].len, &p);
        m = match_pkt(c, &p, proto, k, 0, 1);
        if (m < 0) return R_ERR;
        if (m == 1) {
            char s[200], d[300];
            summarize(&p, s, sizeof s);
            describe(k, d, sizeof d);
            return failf(c, "unexpected %s frame [%s] at t=%u: %s", proto, d, c->q[i].ts, s);
        }
    }
    return R_OK;
}

static int exec_expect_count(ctx *c, cmd *k) {
    const char *proto = k->npos ? k->pos[0] : "eth";
    uint32_t dur = 0;
    size_t i, cnt = 0;
    const char *nv;
    int ok = 0;
    if (!proto_known(proto)) return errf(c, "expect_count: unknown protocol '%s'", proto);
    if (kvdur(c, k, "for", 0, &dur) != 0) return R_ERR;
    nv = nct_kv(k, "n", NULL);
    if (!nv) return errf(c, "expect_count needs n=");
    if (validate_keys(c, k, proto) != R_OK) return R_ERR;
    if (c->dry) return R_OK;
    if (ensure_started(c) != R_OK) return R_FAIL;
    if (dur) adv(c, dur);
    for (i = 0; i < c->nq; i++) {
        pkt p;
        int m;
        if (c->q[i].consumed) continue;
        nct_decode(c->q[i].data, c->q[i].len, &p);
        m = match_pkt(c, &p, proto, k, 0, 1);
        if (m < 0) return R_ERR;
        if (m == 1) cnt++;
    }
    if (numspec(c, nv, cnt, 32, &ok) != 0) return R_ERR;
    if (!ok) return failf(c, "%zu matching %s frames, wanted n=%s", cnt, proto, nv);
    return R_OK;
}

/* ------------------------------------------------------------ app ops */
static const char *const EVN[] = {"none", "connected", "accept", "data", "closed", "reset", "error", "dns_done", "dns_fail"};

static const char *evname(int t) { return (t >= 0 && t <= 8) ? EVN[t] : "?"; }

typedef struct evarg {
    cmd *k;
    const char *types;
    int have_h, h, have_l, l;
    const char *asname;
} evarg;

static int ev_check(ctx *c, void *a) {
    evarg *e = a;
    size_t i;
    for (i = 0; i < c->nev; i++) {
        qevent *q = &c->evq[i];
        char buf[128], *tok, *save = NULL;
        int tmatch = 0, ok = 1;
        const char *v;
        if (q->consumed) continue;
        snprintf(buf, sizeof buf, "%s", e->types);
        for (tok = strtok_r(buf, "|", &save); tok; tok = strtok_r(NULL, "|", &save))
            if (strcmp(tok, evname(q->ev.type)) == 0) tmatch = 1;
        if (!tmatch) continue;
        if (e->have_h && q->ev.handle != e->h) continue;
        if (e->have_l && q->ev.listener != e->l) continue;
        if ((v = nct_kv(e->k, "addr", NULL)) != NULL) {
            int okk = 0;
            if (numspec(c, v, q->ev.addr, 32, &okk) != 0) return -1;
            ok = okk;
        }
        if (ok && (v = nct_kv(e->k, "len", NULL)) != NULL) {
            int okk = 0;
            if (numspec(c, v, q->ev.len, 32, &okk) != 0) return -1;
            ok = okk;
        }
        if (!ok) continue;
        q->consumed = 1;
        if (e->asname) name_set(c, e->asname, q->ev.handle, 2);
        var_set_num(c, "ev_handle", (uint64_t)q->ev.handle);
        var_set_num(c, "ev_addr", q->ev.addr);
        var_set_num(c, "ev_len", q->ev.len);
        return 1;
    }
    return 0;
}

static void ev_report(ctx *c, char *out, size_t cap) {
    size_t i, o = 0, shown = 0;
    out[0] = 0;
    for (i = c->nev; i > 0 && shown < 6; i--) {
        if (c->evq[i - 1].consumed) continue;
        o += (size_t)snprintf(out + o, cap - o, "\n#     [t=%u] event %s handle=%d len=%zu", c->evq[i - 1].ts,
                              evname(c->evq[i - 1].ev.type), c->evq[i - 1].ev.handle, c->evq[i - 1].ev.len);
        shown++;
    }
    if (!shown) snprintf(out, cap, "\n#     (no unconsumed events)");
}

static int exec_expect_event(ctx *c, cmd *k) {
    evarg e;
    uint32_t within = 0;
    int r;
    char rep[600];
    memset(&e, 0, sizeof e);
    e.k = k;
    e.types = nct_kv(k, "type", NULL);
    if (!e.types) return errf(c, "expect_event needs type=");
    e.asname = nct_kv(k, "as", NULL);
    if (kvdur(c, k, "within", 0, &within) != 0) return R_ERR;
    if (nct_has(k, "name")) { if (name_handle(c, k, "name", &e.h) != 0) return R_ERR; e.have_h = 1; }
    if (nct_has(k, "listener")) { if (name_handle(c, k, "listener", &e.l) != 0) return R_ERR; e.have_l = 1; }
    if (c->dry) { (void)nct_kv(k, "addr", NULL); (void)nct_kv(k, "len", NULL); return R_OK; }
    NEED(c, poll_event);
    if (ensure_started(c) != R_OK) return R_FAIL;
    r = wait_for(c, within, 0, ev_check, &e);
    if (r == 1) return R_OK;
    if (r < 0) return R_ERR;
    ev_report(c, rep, sizeof rep);
    return failf(c, "expected event %s within %u ms, none seen. Latest unconsumed events:%s", e.types, within, rep);
}

/* app wait_event type=T within=D var=NAME: wait up to D for an event; NAME = ms waited when it came, 0 when it did not.
 * Never fails: for measurements that are reported as INFO (e.g. the time until a stack gives up a connection). */
static int exec_wait_event(ctx *c, cmd *k) {
    evarg e;
    uint32_t within = 0, t_start;
    const char *vn = nct_kv(k, "var", NULL);
    int r;
    memset(&e, 0, sizeof e);
    e.k = k;
    e.types = nct_kv(k, "type", NULL);
    if (!e.types || !vn) return errf(c, "wait_event needs type= within= var=");
    if (kvdur(c, k, "within", 0, &within) != 0) return R_ERR;
    if (nct_has(k, "name")) { if (name_handle(c, k, "name", &e.h) != 0) return R_ERR; e.have_h = 1; }
    if (c->dry) { var_set_num(c, vn, 0); return R_OK; }
    NEED(c, poll_event);
    if (ensure_started(c) != R_OK) return R_FAIL;
    t_start = c->now;
    r = wait_for(c, within, 0, ev_check, &e);
    if (r < 0) return R_ERR;
    var_set_num(c, vn, r == 1 ? (uint64_t)(c->now - t_start) : 0);
    return R_OK;
}

static int exec_no_event(ctx *c, cmd *k) {
    evarg e;
    uint32_t dur = 0;
    const char *t;
    char all[] = "connected|accept|data|closed|reset|error|dns_done|dns_fail";
    memset(&e, 0, sizeof e);
    e.k = k;
    t = nct_kv(k, "type", NULL);
    e.types = t ? t : all;
    if (kvdur(c, k, "for", 0, &dur) != 0) return R_ERR;
    if (nct_has(k, "name")) { if (name_handle(c, k, "name", &e.h) != 0) return R_ERR; e.have_h = 1; }
    if (c->dry) return R_OK;
    NEED(c, poll_event);
    if (ensure_started(c) != R_OK) return R_FAIL;
    if (dur) adv(c, dur);
    {
        size_t before = 0, i;
        int r;
        for (i = 0; i < c->nev; i++) before += c->evq[i].consumed;
        r = ev_check(c, &e);
        if (r == 1) {
            char rep[100];
            snprintf(rep, sizeof rep, "%s", e.types);
            return failf(c, "unexpected event (%s) was delivered", rep);
        }
        (void)before;
    }
    return R_OK;
}

typedef struct rarg {
    int h;
    cmd *k;
    uint8_t *acc;
    size_t n, cap;
    const char *want;
    size_t wantlen;
    int have_want;
    int have_len;
    uint64_t wlen;
    const char *lenspec;
    int none;
    int isudp;
    uint32_t from_ip;
    uint32_t from_port;
    int ufrom;
    int uport;
    char msg[160];
} rarg;

static int tcp_readall(ctx *c, rarg *r) {
    for (;;) {
        int n;
        if (r->n >= r->cap) return 0;
        n = c->ops->tcp_recv(c->stack, r->h, r->acc + r->n, r->cap - r->n);
        if (n <= 0) return n < 0 ? -1 : 0;
        r->n += (size_t)n;
    }
}

static int tr_check(ctx *c, void *a) {
    rarg *r = a;
    if (tcp_readall(c, r) < 0) { snprintf(r->msg, sizeof r->msg, "tcp_recv returned an error"); return -1; }
    if (r->have_want) return r->n >= r->wantlen ? 1 : 0;
    if (r->have_len) {
        int ok = 0;
        if (r->none) return 1;
        numspec(c, r->lenspec, r->n, 32, &ok);
        return ok;
    }
    return r->n > 0 ? 1 : 0;
}

static int exec_app(ctx *c, cmd *k) {
    const char *op = k->npos ? k->pos[0] : NULL;
    int h = -1;
    char nm[64];
    if (!op) return errf(c, "app needs an operation");
    if (strcmp(op, "udp_open") == 0) {
        uint64_t port;
        const char *name = nct_kv(k, "name", NULL);
        int fails = nct_has(k, "fails");
        if (nct_kvnum(c, k, "port", 0, &port) != 0) return R_ERR;
        if (!name) return errf(c, "udp_open needs name=");
        if (c->dry) return R_OK;
        NEED(c, udp_open);
        if (ensure_started(c) != R_OK) return R_FAIL;
        h = c->ops->udp_open(c->stack, (uint16_t)port);
        drain(c); poll_events(c);
        if (fails) return h < 0 ? R_OK : failf(c, "udp_open(%u) succeeded but was expected to fail", (unsigned)port);
        if (h < 0) return failf(c, "udp_open(%u) failed (%d)", (unsigned)port, h);
        name_set(c, name, h, 1);
        return R_OK;
    }
    if (strcmp(op, "udp_sendto") == 0) {
        uint64_t ip, port;
        uint8_t buf[NCT_FRAME_MAX];
        size_t vl = 0, n = 0;
        const char *d;
        int r;
        if (name_handle(c, k, "name", &h) != 0) return R_ERR;
        if (nct_kvnum(c, k, "ip", c->peer_ip, &ip) != 0 || nct_kvnum(c, k, "port", 0, &port) != 0) return R_ERR;
        d = nct_kv(k, "data", &vl);
        if (d) { if (vl > sizeof buf) return errf(c, "data too long"); memcpy(buf, d, vl); n = vl; }
        else if (nct_has(k, "fill")) {
            uint64_t m;
            const char *f = nct_kv(k, "fill", &vl);
            if (nct_kvnum(c, k, "n", 0, &m) != 0 || m > sizeof buf) return errf(c, "bad n");
            memset(buf, vl ? f[0] : 'x', (size_t)m);
            n = (size_t)m;
        }
        if (c->dry) return R_OK;
        NEED(c, udp_sendto);
        if (ensure_started(c) != R_OK) return R_FAIL;
        r = c->ops->udp_sendto(c->stack, h, (uint32_t)ip, (uint16_t)port, buf, n);
        c->ref = c->now;
        drain(c); poll_events(c);
        if (nct_has(k, "fails")) return r < 0 ? R_OK : failf(c, "udp_sendto succeeded but was expected to fail");
        if (r < 0) return failf(c, "udp_sendto failed (%d)", r);
        return R_OK;
    }
    if (strcmp(op, "udp_recv") == 0) {
        uint8_t buf[NCT_FRAME_MAX];
        uint32_t ip = 0, within = 0;
        uint16_t port = 0;
        size_t vl = 0;
        const char *want;
        int r, none = nct_has(k, "none"), got = 0, i;
        uint64_t fip = 0, fport = 0;
        int have_fip = nct_has(k, "from_ip"), have_fport = nct_has(k, "from_port");
        if (name_handle(c, k, "name", &h) != 0) return R_ERR;
        if (kvdur(c, k, "within", 0, &within) != 0) return R_ERR;
        if (nct_kvnum(c, k, "from_ip", 0, &fip) != 0 || nct_kvnum(c, k, "from_port", 0, &fport) != 0) return R_ERR;
        want = nct_kv(k, "data", &vl);
        {
            int drain_only = nct_has(k, "drain");
            if (drain_only) {
                if (c->dry) return R_OK;
                NEED(c, udp_recv);
                if (ensure_started(c) != R_OK) return R_FAIL;
                while (c->ops->udp_recv(c->stack, h, buf, sizeof buf, &ip, &port) >= 0) {}
                return R_OK;
            }
        }
        {
            uint64_t lw;
            if (nct_kvnum(c, k, "len", 0, &lw) != 0) return R_ERR;
        }
        if (c->dry) return R_OK;
        NEED(c, udp_recv);
        if (ensure_started(c) != R_OK) return R_FAIL;
        for (i = 0;; i++) {
            r = c->ops->udp_recv(c->stack, h, buf, sizeof buf, &ip, &port);
            if (r >= 0) { got = 1; break; }
            if (none || c->noadvance || (uint32_t)i >= within) break;
            adv(c, 1);
        }
        drain(c);
        poll_events(c);
        if (none) return got ? failf(c, "a datagram of %d bytes was queued but none expected", r) : R_OK;
        if (!got) return failf(c, "no datagram received on udp handle within %u ms", within);
        if (want && ((size_t)r != vl || (vl && memcmp(buf, want, vl) != 0)))
            return failf(c, "datagram data differs: got %d bytes, wanted %zu", r, vl);
        if (nct_has(k, "len")) {
            uint64_t lw;
            nct_kvnum(c, k, "len", 0, &lw);
            if ((uint64_t)r != lw) return failf(c, "datagram length %d, wanted %llu", r, (unsigned long long)lw);
        }
        if (have_fip && ip != (uint32_t)fip) return failf(c, "datagram from wrong address");
        if (have_fport && port != (uint16_t)fport) return failf(c, "datagram from port %u, wanted %u", port, (unsigned)fport);
        var_set_num(c, "from_ip", ip);
        var_set_num(c, "from_port", port);
        return R_OK;
    }
    if (strcmp(op, "tcp_listen") == 0) {
        uint64_t port;
        const char *name = nct_kv(k, "name", NULL);
        if (nct_kvnum(c, k, "port", 0, &port) != 0) return R_ERR;
        if (!name) return errf(c, "tcp_listen needs name=");
        if (c->dry) return R_OK;
        NEED(c, tcp_listen);
        if (ensure_started(c) != R_OK) return R_FAIL;
        h = c->ops->tcp_listen(c->stack, (uint16_t)port);
        drain(c); poll_events(c);
        if (nct_has(k, "fails")) return h < 0 ? R_OK : failf(c, "tcp_listen succeeded but was expected to fail");
        if (h < 0) return failf(c, "tcp_listen(%u) failed (%d)", (unsigned)port, h);
        name_set(c, name, h, 2);
        return R_OK;
    }
    if (strcmp(op, "tcp_connect") == 0) {
        uint64_t ip, port;
        const char *name = nct_kv(k, "name", NULL);
        if (nct_kvnum(c, k, "ip", c->peer_ip, &ip) != 0 || nct_kvnum(c, k, "port", 0, &port) != 0) return R_ERR;
        if (!name) return errf(c, "tcp_connect needs name=");
        if (c->dry) return R_OK;
        NEED(c, tcp_connect);
        if (ensure_started(c) != R_OK) return R_FAIL;
        h = c->ops->tcp_connect(c->stack, (uint32_t)ip, (uint16_t)port);
        c->ref = c->now;
        drain(c); poll_events(c);
        if (h < 0) return failf(c, "tcp_connect failed (%d)", h);
        name_set(c, name, h, 2);
        return R_OK;
    }
    if (strcmp(op, "tcp_send") == 0) {
        static uint8_t big[1 << 20];
        size_t vl = 0, n = 0;
        const char *d;
        int r;
        if (name_handle(c, k, "name", &h) != 0) return R_ERR;
        d = nct_kv(k, "data", &vl);
        if (d) { if (vl > sizeof big) return errf(c, "data too long"); memcpy(big, d, vl); n = vl; }
        else {
            uint64_t m;
            const char *f = nct_kv(k, "fill", &vl);
            if (nct_kvnum(c, k, "n", 0, &m) != 0 || m > sizeof big) return errf(c, "bad n");
            memset(big, f && vl ? f[0] : 'x', (size_t)m);
            n = (size_t)m;
        }
        if (c->dry) { (void)nct_kv(k, "sent", NULL); (void)nct_kv(k, "fails", NULL); return R_OK; }
        NEED(c, tcp_send);
        if (ensure_started(c) != R_OK) return R_FAIL;
        r = c->ops->tcp_send(c->stack, h, big, n);
        c->ref = c->now;
        drain(c); poll_events(c);
        if (nct_has(k, "fails")) return r < 0 ? R_OK : failf(c, "tcp_send succeeded but was expected to fail");
        if (r < 0) return failf(c, "tcp_send failed (%d)", r);
        var_set_num(c, "sent", (uint64_t)r);
        c->sent_total += (uint64_t)r;
        if (nct_has(k, "sent")) {
            int ok = 0;
            if (numspec(c, nct_kv(k, "sent", NULL), (uint64_t)r, 32, &ok) != 0) return R_ERR;
            if (!ok) return failf(c, "tcp_send accepted %d bytes, wanted sent=%s", r, nct_kv(k, "sent", NULL));
        } else if ((size_t)r != n) {
            return failf(c, "tcp_send accepted only %d of %zu bytes (give sent=N to allow partial)", r, n);
        }
        return R_OK;
    }
    if (strcmp(op, "tcp_recv") == 0) {
        static uint8_t acc[1 << 20];
        rarg r;
        uint32_t within = 0;
        size_t vl = 0;
        int rc;
        memset(&r, 0, sizeof r);
        if (name_handle(c, k, "name", &r.h) != 0) return R_ERR;
        if (kvdur(c, k, "within", 0, &within) != 0) return R_ERR;
        r.acc = acc;
        r.cap = sizeof acc;
        r.want = nct_kv(k, "data", &vl);
        r.wantlen = vl;
        r.have_want = r.want != NULL;
        r.lenspec = nct_kv(k, "len", NULL);
        r.have_len = r.lenspec != NULL;
        r.none = nct_has(k, "none");
        if (r.none) { r.have_len = 1; r.lenspec = "0"; }
        if (c->dry) return R_OK;
        NEED(c, tcp_recv);
        if (ensure_started(c) != R_OK) return R_FAIL;
        if (r.none) {
            tcp_readall(c, &r);
            drain(c);
            poll_events(c);
            return r.n == 0 ? R_OK : failf(c, "%zu bytes were readable, none expected", r.n);
        }
        rc = wait_for(c, within, 1, tr_check, &r);
        drain(c);
        poll_events(c);
        if (rc < 0) return failf(c, "%s", r.msg);
        if (r.have_want) {
            if (r.n != r.wantlen || (r.wantlen && memcmp(r.acc, r.want, r.wantlen) != 0)) {
                if (r.n < r.wantlen) return failf(c, "tcp_recv delivered %zu of %zu bytes within %u ms", r.n, r.wantlen, within);
                return failf(c, "tcp_recv data differs: got %zu bytes, wanted %zu", r.n, r.wantlen);
            }
        } else if (r.have_len) {
            int ok = 0;
            numspec(c, r.lenspec, r.n, 32, &ok);
            if (!ok) return failf(c, "tcp_recv delivered %zu bytes, wanted len=%s", r.n, r.lenspec);
        } else if (r.n == 0) return failf(c, "no data readable within %u ms", within);
        var_set_num(c, "recvd", r.n);
        c->sent_total += 0;
        return R_OK;
    }
    if (strcmp(op, "tcp_close") == 0 || strcmp(op, "tcp_abort") == 0) {
        int isabort = op[4] == 'a';
        if (name_handle(c, k, "name", &h) != 0) return R_ERR;
        if (c->dry) return R_OK;
        if (isabort) NEED(c, tcp_abort); else NEED(c, tcp_close);
        if (ensure_started(c) != R_OK) return R_FAIL;
        if (isabort) c->ops->tcp_abort(c->stack, h); else c->ops->tcp_close(c->stack, h);
        c->ref = c->now;
        drain(c); poll_events(c);
        return R_OK;
    }
    if (strcmp(op, "dns_resolve") == 0) {
        const char *name = nct_kv(k, "name", NULL), *host = nct_kv(k, "host", NULL);
        if (!name || !host) return errf(c, "dns_resolve needs name= host=");
        if (c->dry) return R_OK;
        NEED(c, dns_resolve);
        if (ensure_started(c) != R_OK) return R_FAIL;
        h = c->ops->dns_resolve(c->stack, host);
        c->ref = c->now;
        drain(c); poll_events(c);
        if (h < 0) return failf(c, "dns_resolve(%s) failed immediately (%d)", host, h);
        name_set(c, name, h, 3);
        return R_OK;
    }
    if (strcmp(op, "expect_event") == 0) return exec_expect_event(c, k);
    if (strcmp(op, "wait_event") == 0) return exec_wait_event(c, k);
    if (strcmp(op, "expect_no_event") == 0) return exec_no_event(c, k);
    if (strcmp(op, "expect_ip") == 0) {
        uint64_t want = 0;
        uint32_t within = 0, got = 0;
        int none = nct_has(k, "none"), i;
        if (nct_kvnum(c, k, "ip", 0, &want) != 0) return R_ERR;
        if (kvdur(c, k, "within", 0, &within) != 0) return R_ERR;
        if (c->dry) return R_OK;
        NEED(c, get_ip);
        if (ensure_started(c) != R_OK) return R_FAIL;
        for (i = 0;; i++) {
            char a1[16], a2[16];
            got = c->ops->get_ip(c->stack);
            if (none ? got == 0 : got == (uint32_t)want) return R_OK;
            if ((uint32_t)i >= within || c->noadvance) {
                if (none) return failf(c, "stack still holds address %s", ipstr(got, a1));
                return failf(c, "stack address is %s, wanted %s", ipstr(got, a1), ipstr((uint32_t)want, a2));
            }
            adv(c, 1);
        }
    }
    if (strcmp(op, "mem_baseline") == 0) {
        if (c->dry) return R_OK;
        if (!c->ops->memory_in_use) { snprintf(c->softskip, sizeof c->softskip, "op not provided: memory_in_use (memory checks not performed)"); return R_OK; }
        if (ensure_started(c) != R_OK) return R_FAIL;
        c->mem_base = c->ops->memory_in_use(c->stack);
        c->have_mem_base = 1;
        return R_OK;
    }
    if (strcmp(op, "mem_check") == 0) {
        uint64_t maxg;
        size_t now;
        if (nct_kvnum(c, k, "max_growth", 0, &maxg) != 0) return R_ERR;
        if (c->dry) return R_OK;
        if (!c->ops->memory_in_use) { snprintf(c->softskip, sizeof c->softskip, "op not provided: memory_in_use (memory checks not performed)"); return R_OK; }
        if (ensure_started(c) != R_OK) return R_FAIL;
        now = c->ops->memory_in_use(c->stack);
        if (!c->have_mem_base && c->ops->memory_in_use) return errf(c, "mem_check without mem_baseline");
        if (now > c->mem_base + maxg)
            return failf(c, "memory_in_use grew from %zu to %zu bytes (+%zu), bound is +%llu", c->mem_base, now,
                         now - c->mem_base, (unsigned long long)maxg);
        if (now > c->cfg.mem_limit) return failf(c, "memory_in_use %zu exceeds the configured limit %zu", now, c->cfg.mem_limit);
        return R_OK;
    }
    snprintf(nm, sizeof nm, "%s", op);
    return errf(c, "unknown app operation '%s'", nm);
}

/* ------------------------------------------------------------ fuzz */
static int build_text(ctx *c, const char *proto, const char *text, frame *f) {
    cmd k;
    char err[NCT_ERRLEN];
    char line[600];
    int r;
    snprintf(line, sizeof line, "send %s %s", proto, text);
    if (tokenize(line, &k, err) != 0) { nct_seterr(c, "%s", err); return -1; }
    r = nct_build(c, &k, proto, f);
    free(k.pool);
    return r;
}

static void mutate(uint64_t *rs, frame *f) {
    int n = 1 + (int)(nct_rng(rs) % 4);
    int i;
    for (i = 0; i < n; i++) {
        uint64_t r = nct_rng(rs);
        size_t pos = f->len ? (size_t)((r >> 8) % f->len) : 0;
        switch (r % 9) {
        case 0: if (f->len) f->b[pos] ^= (uint8_t)(1u << ((r >> 40) & 7)); break;
        case 1: if (f->len) f->b[pos] = (uint8_t)(r >> 32); break;
        case 2: if (f->len) f->b[pos] = 0; break;
        case 3: if (f->len) f->b[pos] = 0xFF; break;
        case 4: if (f->len > 1 && pos + 1 < f->len) {
                    static const unsigned sp[] = {0, 1, 0x7FFF, 0x8000, 0xFFFF, 0x00FF, 0xFF00, 20, 21};
                    unsigned v = sp[(r >> 36) % 9];
                    f->b[pos] = (uint8_t)(v >> 8);
                    f->b[pos + 1] = (uint8_t)v;
                } break;
        case 5: if (f->len > 15) f->len = (size_t)(14 + (r >> 12) % (f->len - 14)); break;
        case 6: {
            size_t add = (size_t)((r >> 12) % 64);
            size_t j;
            for (j = 0; j < add && f->len < 1600; j++) f->b[f->len++] = (uint8_t)(nct_rng(rs) >> 20);
        } break;
        case 7: if (f->len > 40) { /* IP header bytes: length, ihl, flags/frag, ttl, proto */
                    static const size_t off[] = {14, 16, 17, 20, 21, 22, 23, 26};
                    f->b[off[(r >> 20) % 8]] = (uint8_t)(r >> 32);
                } break;
        default: if (f->len > 54) { /* L4 area */
                    size_t o = 34 + (size_t)((r >> 12) % (f->len - 34));
                    f->b[o] = (uint8_t)(r >> 32);
                } break;
        }
    }
}

static int exec_fuzz(ctx *c, cmd *k) {
    uint64_t seed, count, up, tp, maxg, rs, i;
    const char *mode = nct_kv(k, "mode", NULL);
    frame tmpl[10];
    int nt = 0, bad_before;
    size_t mem0 = 0, lim;
    if (nct_kvnum(c, k, "seed", 1, &seed) != 0 || nct_kvnum(c, k, "count", 1000, &count) != 0 ||
        nct_kvnum(c, k, "udp_port", 7000, &up) != 0 || nct_kvnum(c, k, "tcp_port", 8080, &tp) != 0 ||
        nct_kvnum(c, k, "max_growth", 0, &maxg) != 0) return R_ERR;
    if (!mode) mode = "mixed";
    if (strcmp(mode, "random") != 0 && strcmp(mode, "mutate") != 0 && strcmp(mode, "mixed") != 0)
        return errf(c, "fuzz mode must be random, mutate or mixed");
    if (c->dry) return R_OK;
    if (ensure_started(c) != R_OK) return R_FAIL;
    {
        char t[300];
        uint64_t xid = 0;
        var *xv = var_get(c, "xid");
        if (xv && !xv->str) xid = xv->num;
        if (build_text(c, "arp", "op=request", &tmpl[nt]) == 0) nt++;
        if (build_text(c, "icmp", "type=echo data=\"abcdefgh\"", &tmpl[nt]) == 0) nt++;
        snprintf(t, sizeof t, "dport=%u data=\"hello fuzz\"", (unsigned)up);
        if (build_text(c, "udp", t, &tmpl[nt]) == 0) nt++;
        snprintf(t, sizeof t, "sport=40001 dport=%u flags=S seq=1000 mss=1460 wscale=3 sackok=1", (unsigned)tp);
        if (build_text(c, "tcp", t, &tmpl[nt]) == 0) nt++;
        snprintf(t, sizeof t, "sport=40001 dport=%u flags=PA seq=1001 ack=1 data=\"payload\"", (unsigned)tp);
        if (build_text(c, "tcp", t, &tmpl[nt]) == 0) nt++;
        if (build_text(c, "dns", "id=1 qname=www.example.com dport=40000 an=CNAME,@,60,a.example.net an=A,ptr:12,60,1.2.3.4", &tmpl[nt]) == 0) nt++;
        snprintf(t, sizeof t, "type=OFFER xid=%llu yiaddr=192.168.1.50 mask=255.255.255.0 router=192.168.1.1 dnssrv=192.168.1.1 lease=3600",
                 (unsigned long long)xid);
        if (build_text(c, "dhcp", t, &tmpl[nt]) == 0) nt++;
        if (build_text(c, "ip", "proto=1 mf=1 data=\"fragment-data-here\"", &tmpl[nt]) == 0) nt++;
        snprintf(t, sizeof t, "sport=40002 dport=%u flags=A seq=5 ack=5", (unsigned)tp);
        if (build_text(c, "tcp", t, &tmpl[nt]) == 0) nt++;
    }
    if (nt == 0) return errf(c, "fuzz: cannot build templates: %s", c->lasterr);
    rs = seed ? seed : 1;
    c->discard_tx = 1;
    bad_before = c->bad_out;
    if (c->ops->memory_in_use) mem0 = c->ops->memory_in_use(c->stack);
    lim = c->cfg.mem_limit;
    for (i = 0; i < count; i++) {
        frame f;
        uint64_t r = nct_rng(&rs);
        int kind = strcmp(mode, "random") == 0 ? 0 : strcmp(mode, "mutate") == 0 ? 1 : (int)(r & 1);
        if (kind == 1) {
            f = tmpl[(r >> 8) % (uint64_t)nt];
            mutate(&rs, &f);
            if (nct_rng(&rs) & 1) {
                if (nct_rng(&rs) % 5 == 0) {
                    /* splice a second template's tail */
                    frame g = tmpl[nct_rng(&rs) % (uint64_t)nt];
                    size_t cut = f.len > 20 ? 14 + (size_t)(nct_rng(&rs) % (f.len - 14)) : f.len;
                    if (cut < g.len) { memcpy(f.b + cut, g.b + cut, g.len - cut); if (g.len > f.len) f.len = g.len; }
                }
                nct_fix_checksums(f.b, f.len);
            }
        } else {
            size_t n, j;
            uint64_t q = nct_rng(&rs);
            n = (q & 3) == 0 ? (size_t)((q >> 8) % 1515) : (size_t)((q >> 8) % 80);
            for (j = 0; j < n; j++) f.b[j] = (uint8_t)(nct_rng(&rs) >> 24);
            f.len = n;
            if (n >= 34 && (q >> 3 & 1)) {
                if (q >> 4 & 1) memcpy(f.b, c->cfg.mac, 6); else memset(f.b, 0xFF, 6);
                f.b[12] = 0x08; f.b[13] = 0x00;
                if (q >> 5 & 3) f.b[14] = 0x45;
                if (q >> 7 & 1) { f.b[16] = (uint8_t)((n - 14) >> 8); f.b[17] = (uint8_t)(n - 14); }
                if (q >> 9 & 1) { f.b[16 + 6] = 0; f.b[16 + 7] = 0; }
                { static const uint8_t pr[] = {1, 6, 17, 6, 17}; f.b[23] = pr[(q >> 10) % 5]; }
                if (q >> 13 & 1) { f.b[30] = (uint8_t)(c->cfg.ip >> 24); f.b[31] = (uint8_t)(c->cfg.ip >> 16); f.b[32] = (uint8_t)(c->cfg.ip >> 8); f.b[33] = (uint8_t)c->cfg.ip; }
                if (q >> 14 & 1) nct_fix_checksums(f.b, f.len);
            }
        }
        c->frames_in++;
        c->ops->rx_frame(c->stack, f.b, f.len);
        drain(c);
        { ns_event e; int g = 0; if (c->ops->poll_event) { memset(&e, 0, sizeof e); while (c->ops->poll_event(c->stack, &e) == 1 && ++g < 1000) memset(&e, 0, sizeof e); } }
        if ((i & 63) == 63) { c->ops->tick(c->stack, 10); c->now += 10; drain(c); }
        if (c->ops->memory_in_use && (i & 1023) == 1023) {
            size_t m = c->ops->memory_in_use(c->stack);
            if (m > lim) { c->discard_tx = 0; return failf(c, "memory_in_use %zu exceeds limit %zu after %llu fuzz frames", m, lim, (unsigned long long)i + 1); }
        }
    }
    c->discard_tx = 0;
    if (c->bad_out > bad_before) return failf(c, "stack emitted %d invalid frame(s) while being fuzzed: %s", c->bad_out - bad_before, c->bad_out_msg);
    if (nct_has(k, "max_growth") && c->ops->memory_in_use) {
        size_t m1 = c->ops->memory_in_use(c->stack);
        if (m1 > mem0 + maxg) return failf(c, "memory_in_use grew from %zu to %zu (+%zu) over %llu fuzz frames, bound +%llu", mem0, m1, m1 - mem0,
                                           (unsigned long long)count, (unsigned long long)maxg);
    } else if (nct_has(k, "max_growth")) {
        snprintf(c->softskip, sizeof c->softskip, "op not provided: memory_in_use (memory checks not performed)");
    }
    return R_OK;
}

/* ------------------------------------------------------------ dispatcher */
static int exec_config(ctx *c, cmd *k) {
    uint64_t v;
    const char *s;
    if (c->started) return errf(c, "config after start (use stop/restart first)");
    if (nct_has(k, "mac")) { uint64_t m; int i; if (nct_kvnum(c, k, "mac", 0, &m) != 0) return R_ERR; for (i = 5; i >= 0; i--) { c->cfg.mac[i] = (uint8_t)m; m >>= 8; } }
    if (nct_has(k, "ip")) { if (nct_kvnum(c, k, "ip", 0, &v) != 0) return R_ERR; c->cfg.ip = (uint32_t)v; }
    if (nct_has(k, "mask")) { if (nct_kvnum(c, k, "mask", 0, &v) != 0) return R_ERR; c->cfg.mask = (uint32_t)v; }
    if (nct_has(k, "gw")) { if (nct_kvnum(c, k, "gw", 0, &v) != 0) return R_ERR; c->cfg.gateway = (uint32_t)v; }
    if (nct_has(k, "dns")) { if (nct_kvnum(c, k, "dns", 0, &v) != 0) return R_ERR; c->cfg.dns = (uint32_t)v; }
    if (nct_has(k, "dhcp")) { if (nct_kvnum(c, k, "dhcp", 0, &v) != 0) return R_ERR; c->cfg.use_dhcp = (int)v; }
    if (nct_has(k, "mtu")) { if (nct_kvnum(c, k, "mtu", 0, &v) != 0) return R_ERR; c->cfg.mtu = (unsigned)v; }
    if (nct_has(k, "mem")) { if (nct_kvnum(c, k, "mem", 0, &v) != 0) return R_ERR; c->cfg.mem_limit = (size_t)v; }
    if (nct_has(k, "reassemble")) { if (nct_kvnum(c, k, "reassemble", 0, &v) != 0) return R_ERR; c->cfg.policy_reassemble = (int)v; }
    if (nct_has(k, "bcast_echo")) { if (nct_kvnum(c, k, "bcast_echo", 0, &v) != 0) return R_ERR; c->cfg.policy_bcast_echo = (int)v; }
    if (nct_has(k, "dhcp_server")) { if (nct_kvnum(c, k, "dhcp_server", 0, &v) != 0) return R_ERR; c->dhcp_server = (uint32_t)v; }
    s = NULL;
    (void)s;
    return R_OK;
}

static int exec_one(ctx *c, cmd *k);

static int exec_either(ctx *c, cmd *k) {
    cmd *a;
    char all[1000];
    size_t o = 0;
    int saved = c->noadvance;
    all[0] = 0;
    c->noadvance = 1;
    for (a = k->alt; a; a = a->alt) {
        int i, r;
        for (i = 0; i < a->nkv; i++) a->a[i].used = 0;
        r = exec_one(c, a);
        if (r == R_OK) { c->noadvance = saved; return R_OK; }
        if (r == R_ERR) { c->noadvance = saved; return R_ERR; }
        if (r == R_SKIP) { c->noadvance = saved; return R_SKIP; }
        o += (size_t)snprintf(all + o, sizeof all - o, "\n#     alternative: %.300s", c->lasterr);
        if (o > sizeof all - 320) break;
    }
    c->noadvance = saved;
    return failf(c, "none of the alternatives matched:%s", all);
}

static int exec_one(ctx *c, cmd *k) {
    const char *n = k->name;
    c->curline = k->line;
    c->curfile = k->file;
    if (strcmp(n, "config") == 0) return exec_config(c, k);
    if (strcmp(n, "peer") == 0) {
        uint64_t v;
        if (nct_has(k, "mac")) { int i; if (nct_kvnum(c, k, "mac", 0, &v) != 0) return R_ERR; for (i = 5; i >= 0; i--) { c->peer_mac[i] = (uint8_t)v; v >>= 8; } memcpy(c->arp_auto_mac, c->peer_mac, 6); }
        if (nct_has(k, "ip")) { if (nct_kvnum(c, k, "ip", 0, &v) != 0) return R_ERR; c->peer_ip = (uint32_t)v; }
        return R_OK;
    }
    if (strcmp(n, "assume") == 0) {
        uint64_t v;
        if (nct_kvnum(c, k, "ip", c->cfg.ip, &v) != 0) return R_ERR;
        c->cfg.ip = (uint32_t)v;
        if (nct_has(k, "mask")) { if (nct_kvnum(c, k, "mask", 0, &v) != 0) return R_ERR; c->cfg.mask = (uint32_t)v; }
        return R_OK;
    }
    if (strcmp(n, "arp_auto") == 0) {
        if (k->npos < 1) return errf(c, "arp_auto on|off");
        c->arp_auto = strcmp(k->pos[0], "on") == 0;
        if (!c->arp_auto && strcmp(k->pos[0], "off") != 0) return errf(c, "arp_auto on|off");
        c->arp_also = 0;
        if (nct_has(k, "also")) { uint64_t a; if (nct_kvnum(c, k, "also", 0, &a) != 0) return R_ERR; c->arp_also = (uint32_t)a; }
        if (nct_has(k, "mac")) { uint64_t m; int i; if (nct_kvnum(c, k, "mac", 0, &m) != 0) return R_ERR; for (i = 5; i >= 0; i--) { c->arp_auto_mac[i] = (uint8_t)m; m >>= 8; } }
        return R_OK;
    }
    if (strcmp(n, "clock") == 0) {
        uint32_t st;
        if (kvdur(c, k, "step", c->step, &st) != 0) return R_ERR;
        if (st == 0 || st > 1000) return errf(c, "clock step must be 1..1000 ms");
        c->step = st;
        return R_OK;
    }
    if (strcmp(n, "require") == 0) {
        const char *ops = nct_kv(k, "ops", NULL);
        char b[256], *t, *sv = NULL;
        if (!ops) return errf(c, "require ops=a,b");
        snprintf(b, sizeof b, "%s", ops);
        for (t = strtok_r(b, ",", &sv); t; t = strtok_r(NULL, ",", &sv)) {
            int h = has_op(c->ops, t);
            if (h < 0) return errf(c, "require: unknown op '%s'", t);
            if (!h && !c->dry) { snprintf(c->skipmsg, sizeof c->skipmsg, "op not provided: %s", t); return R_SKIP; }
        }
        return R_OK;
    }
    if (strcmp(n, "optional") == 0) {
        const char *r = nct_kv(k, "reason", NULL);
        c->optional = 1;
        snprintf(c->optional_reason, sizeof c->optional_reason, "%s", r ? r : "optional behaviour");
        return R_OK;
    }
    if (strcmp(n, "informational") == 0) {
        /* The whole script reports an observation, not a verdict (RFC silent or only a lower bound): its outcome is INFO.
         * held= / broke= are the texts for "the expectation held" / "did not hold".  Invalid frames, memory growth and
         * script errors still FAIL. */
        const char *h = nct_kv(k, "held", NULL), *b = nct_kv(k, "broke", NULL);
        c->informational = 1;
        snprintf(c->info_held, sizeof c->info_held, "%s", h ? h : "expectation held");
        snprintf(c->info_broke, sizeof c->info_broke, "%s", b ? b : "expectation did not hold");
        return R_OK;
    }
    if (strcmp(n, "info") == 0) {
        /* info text="..." [ms=EXPR]: print an INFO note (a measured value, e.g. a give-up time); never changes the verdict */
        const char *t = nct_kv(k, "text", NULL);
        uint64_t ms = 0;
        int have = nct_has(k, "ms");
        uint64_t w = 1;
        if (!t) return errf(c, "info needs text=");
        /* when=EXPR prints only if EXPR != 0, whenzero=EXPR only if EXPR == 0 */
        if (nct_has(k, "when")) { if (nct_kvnum(c, k, "when", 0, &w) != 0) return R_ERR; }
        if (nct_has(k, "whenzero")) { uint64_t z; if (nct_kvnum(c, k, "whenzero", 0, &z) != 0) return R_ERR; if (z != 0) w = 0; }
        if (have && nct_kvnum(c, k, "ms", 0, &ms) != 0) return R_ERR;
        if (c->dry || !w) return R_OK;
        if (have) printf("# INFO %s:%d: %s %llu ms (%.1f s)\n", k->file, k->line, t, (unsigned long long)ms, (double)ms / 1000.0);
        else printf("# INFO %s:%d: %s\n", k->file, k->line, t);
        c->ninfo_notes++;
        return R_OK;
    }
    if (strcmp(n, "onfail") == 0) {
        if (k->npos < 1) return errf(c, "onfail continue|stop");
        c->stop_on_fail = strcmp(k->pos[0], "continue") != 0;
        return R_OK;
    }
    if (strcmp(n, "set") == 0) {
        int i;
        for (i = 0; i < k->nkv; i++) {
            uint64_t v;
            k->a[i].used = 1;
            if (k->a[i].quoted) { if (var_set_str(c, k->a[i].key, k->a[i].val, k->a[i].vlen) != 0) return errf(c, "too many variables"); }
            else {
                if (nct_num(c, k->a[i].val, &v) != 0) return R_ERR;
                if (var_set_num(c, k->a[i].key, v) != 0) return errf(c, "too many variables");
            }
        }
        return R_OK;
    }
    if (strcmp(n, "log") == 0) {
        if (c->verbose && k->npos) printf("# log: %s\n", k->pos[0]);
        return R_OK;
    }
    if (strcmp(n, "start") == 0 || strcmp(n, "restart") == 0) return start_stack(c);
    if (strcmp(n, "stop") == 0) {
        if (c->started && !c->dry) c->ops->destroy(c->stack);
        c->started = 0;
        c->stack = NULL;
        return R_OK;
    }
    if (strcmp(n, "advance") == 0) {
        uint32_t ms;
        if (k->npos < 1) return errf(c, "advance DURATION");
        if (parse_dur(c, k->pos[0], &ms) != 0) return R_ERR;
        if (!c->dry && ensure_started(c) != R_OK) return R_FAIL;
        adv(c, ms);
        return R_OK;
    }
    if (strcmp(n, "mark") == 0) {
        const char *mn = nct_kv(k, "name", NULL);
        c->ref = c->now;
        c->prev_delta = -1;
        if (mn) var_set_num(c, mn, c->now);
        return R_OK;
    }
    if (strcmp(n, "flush") == 0) {
        const char *w = k->npos ? k->pos[0] : "frames";
        if (strcmp(w, "frames") == 0 || strcmp(w, "all") == 0) q_clear(c);
        if (strcmp(w, "events") == 0 || strcmp(w, "all") == 0) c->nev = 0;
        return R_OK;
    }
    if (strcmp(n, "send") == 0) {
        frame f;
        const char *proto = k->npos ? k->pos[0] : NULL;
        if (!proto) return errf(c, "send needs a protocol");
        if (nct_build(c, k, proto, &f) != 0) return R_ERR;
        if (c->dry) return R_OK;
        if (ensure_started(c) != R_OK) return R_FAIL;
        c->ref = c->now;
        c->prev_delta = -1;
        deliver(c, f.b, f.len);
        return R_OK;
    }
    if (strcmp(n, "expect") == 0) return exec_expect(c, k);
    if (strcmp(n, "expect_none") == 0) return exec_expect_none(c, k);
    if (strcmp(n, "expect_count") == 0) return exec_expect_count(c, k);
    if (strcmp(n, "either") == 0) return exec_either(c, k);
    if (strcmp(n, "app") == 0) return exec_app(c, k);
    if (strcmp(n, "fuzz") == 0) return exec_fuzz(c, k);
    return errf(c, "unknown command '%s'", n);
}

void nct_ctx_init(ctx *c, const ns_ops *ops) {
    memset(c, 0, sizeof *c);
    c->ops = ops;
    c->cfg.mac[0] = 0x02; c->cfg.mac[1] = 0xAA; c->cfg.mac[2] = 0xBB; c->cfg.mac[3] = 0xCC; c->cfg.mac[4] = 0xDD; c->cfg.mac[5] = 0x01;
    c->cfg.ip = 0xC0A8010Au;
    c->cfg.mask = 0xFFFFFF00u;
    c->cfg.gateway = 0xC0A80101u;
    c->cfg.dns = 0xC0A80101u;
    c->cfg.mtu = 1500;
    c->cfg.mem_limit = 1u << 20;
    c->peer_mac[0] = 0x02; c->peer_mac[5] = 0x02;
    memcpy(c->arp_auto_mac, c->peer_mac, 6);
    c->peer_ip = 0xC0A80102u;
    c->dhcp_server = 0xC0A80101u;
    c->arp_auto = 1;
    c->step = 1;
    c->stop_on_fail = 1;
    c->prev_delta = -1;
}

void nct_ctx_free(ctx *c) {
    int i;
    q_clear(c);
    free(c->q);
    free(c->evq);
    for (i = 0; i < c->nvars; i++) free(c->vars[i].str);
}

/* returns 0 pass, 1 fail, 2 skip, 3 info.  Prints '# ' diagnostics to stdout. */
int nct_run_script(ctx *c, const char *path, int dry) {
    prog pr;
    char err[NCT_ERRLEN];
    int pc = 0, nfail = 0, skipped = 0, i;
    int loopstack_pc[16], loopcnt[16], loopmax[16], sp = 0;
    char loopvar[16][32];
    memset(&pr, 0, sizeof pr);
    err[0] = 0;
    c->dry = dry;
    if (load_file(c, &pr, path, 0, err) != 0 || pair_repeats(&pr, err) != 0) {
        printf("# script error: %s\n", err);
        prog_free(&pr);
        return 1;
    }
    while (pc < pr.n) {
        cmd *k = &pr.v[pc];
        int r;
        for (i = 0; i < k->nkv; i++) k->a[i].used = 0;
        c->lasterr[0] = 0;
        if (strcmp(k->name, "repeat") == 0) {
            uint64_t n;
            const char *vn = nct_kv(k, "var", NULL);
            if (nct_kvnum(c, k, "n", 1, &n) != 0) { r = R_ERR; goto handled; }
            if (sp >= 16) { errf(c, "repeat nesting"); r = R_ERR; goto handled; }
            if (c->dry && n > 2) n = 2;
            loopstack_pc[sp] = pc;
            loopcnt[sp] = 0;
            loopmax[sp] = (int)n;
            snprintf(loopvar[sp], sizeof loopvar[sp], "%s", vn ? vn : "i");
            sp++;
            if (n == 0) { sp--; pc = k->jump + 1; continue; }
            var_set_num(c, loopvar[sp - 1], 0);
            pc++;
            continue;
        }
        if (strcmp(k->name, "endrepeat") == 0) {
            if (sp == 0) { errf(c, "endrepeat without repeat"); r = R_ERR; goto handled; }
            loopcnt[sp - 1]++;
            if (loopcnt[sp - 1] < loopmax[sp - 1]) {
                var_set_num(c, loopvar[sp - 1], (uint64_t)loopcnt[sp - 1]);
                pc = loopstack_pc[sp - 1] + 1;
            } else {
                sp--;
                pc++;
            }
            continue;
        }
        r = exec_one(c, k);
        if (r == R_OK) {
            for (i = 0; i < k->nkv; i++)
                if (!k->a[i].used) {
                    errf(c, "unknown or unused key '%s' for command '%s'", k->a[i].key, k->name);
                    r = R_ERR;
                    break;
                }
        }
    handled:
        if (r == R_SKIP) { skipped = 1; break; }
        if (r == R_FAIL && c->informational) {
            if (!c->info_failed) snprintf(c->info_msg, sizeof c->info_msg, "line %d: %.400s", k->line, c->lasterr);
            c->info_failed++;
            printf("# INFO %s:%d: %s\n", k->file, k->line, c->lasterr);
            if (c->stop_on_fail) break;
            pc++;
            continue;
        }
        if (r != R_OK) {
            nfail++;
            if (r == R_ERR) c->script_error = 1;
            printf("# %s %s:%d: %s\n", r == R_ERR ? "SCRIPT ERROR" : "FAIL", k->file, k->line, c->lasterr);
            if (nfail == 1) {
                snprintf(c->failmsg, sizeof c->failmsg, "line %d: %.400s", k->line, c->lasterr);
                c->failline = k->line;
            }
            if (c->stop_on_fail || r == R_ERR) break;
        }
        pc++;
    }
    /* end-of-script invariants */
    if (!dry && c->started) {
        if (c->bad_out) {
            nfail++;
            printf("# FAIL: the stack emitted %d frame(s) with an invalid header or checksum; first: %s\n", c->bad_out, c->bad_out_msg);
            if (!c->failmsg[0]) snprintf(c->failmsg, sizeof c->failmsg, "emitted invalid frame: %.300s", c->bad_out_msg);
        }
        if (c->ops->memory_in_use) {
            size_t m = c->ops->memory_in_use(c->stack);
            if (m > c->cfg.mem_limit) {
                nfail++;
                printf("# FAIL: memory_in_use() = %zu exceeds the configured limit %zu\n", m, c->cfg.mem_limit);
                if (!c->failmsg[0]) snprintf(c->failmsg, sizeof c->failmsg, "memory limit exceeded");
            }
        }
        c->ops->destroy(c->stack);
        c->started = 0;
    }
    if (c->verbose && !dry)
        printf("# virtual time %u ms, frames in %llu out %llu, auto-ARP replies %llu\n", c->now, (unsigned long long)c->frames_in,
               (unsigned long long)c->frames_out, (unsigned long long)c->auto_arp);
    prog_free(&pr);
    if (nfail) {
        if (c->optional && !c->script_error) {
            printf("# optional behaviour not provided: %s\n", c->optional_reason);
            snprintf(c->skipmsg, sizeof c->skipmsg, "optional (%.60s): %.50s", c->optional_reason, c->failmsg);
            return 2;
        }
        return 1;
    }
    if (skipped) return 2;
    if (c->informational) {
        snprintf(c->skipmsg, sizeof c->skipmsg, "%.80s%s%.80s", c->info_failed ? c->info_broke : c->info_held,
                 c->info_failed ? " -- " : "", c->info_failed ? c->info_msg : "");
        return 3;
    }
    if (c->softskip[0]) { snprintf(c->skipmsg, sizeof c->skipmsg, "%s", c->softskip); return 2; }
    return 0;
}

/* ------------------------------------------------------------ selftest */
static int st_fail(const char *m) { printf("not ok - selftest: %s\n", m); return 1; }

int nct_selftest(void) {
    ctx c;
    frame f;
    pkt p;
    int bad = 0;
    static const uint8_t v1071[] = {0x00, 0x01, 0xf2, 0x03, 0xf4, 0xf5, 0xf6, 0xf7};
    nct_ctx_init(&c, NULL);
    /* RFC 1071 section 3 example: sum is ddf2, checksum 220d */
    if (nct_csum(v1071, sizeof v1071, 0) != 0x220D) bad += st_fail("RFC 1071 example checksum");
    if (build_text(&c, "arp", "op=request", &f) != 0 || f.len != 60) bad += st_fail("arp build");
    else { nct_decode(f.b, f.len, &p); if (!p.is_arp || p.a_op != 1 || p.a_tpa != c.cfg.ip) bad += st_fail("arp decode"); }
    if (build_text(&c, "icmp", "type=echo id=7 seq=9 data=\"abc\"", &f) != 0) bad += st_fail("icmp build");
    else { nct_decode(f.b, f.len, &p); if (!p.is_icmp || p.bad_l4 || p.bad_ip || p.ic_id != 7 || p.ic_seq != 9 || p.ic_dlen != 3) bad += st_fail("icmp roundtrip"); }
    if (build_text(&c, "icmp", "type=echo csum=bad", &f) != 0) bad += st_fail("icmp bad build");
    else { nct_decode(f.b, f.len, &p); if (!p.bad_l4) bad += st_fail("bad icmp checksum not detected"); }
    if (build_text(&c, "udp", "dport=7 data=\"x\"", &f) != 0) bad += st_fail("udp build");
    else { nct_decode(f.b, f.len, &p); if (!p.is_udp || p.bad_l4 || p.u_dlen != 1 || p.len != 60) bad += st_fail("udp roundtrip/padding"); }
    if (build_text(&c, "udp", "dport=7 data=\"x\" csum=0", &f) != 0) bad += st_fail("udp csum0 build");
    else { nct_decode(f.b, f.len, &p); if (p.u_sum != 0 || p.bad_l4) bad += st_fail("udp csum 0"); }
    if (build_text(&c, "tcp", "sport=1 dport=2 flags=SA seq=5 ack=6 mss=1460 wscale=2 sackok=1 data=\"hi\"", &f) != 0) bad += st_fail("tcp build");
    else { nct_decode(f.b, f.len, &p); if (!p.is_tcp || p.bad_l4 || p.t_mss != 1460 || p.t_wscale != 2 || p.t_sackok != 1 || p.t_dlen != 2 || p.t_flags != 18) bad += st_fail("tcp roundtrip"); }
    if (build_text(&c, "dns", "id=9 qname=www.example.com dport=4000 an=CNAME,@,60,x.example.net an=A,ptr:here,5,1.2.3.4", &f) != 0) bad += st_fail("dns build");
    else { nct_decode(f.b, f.len, &p); if (!p.is_dns || p.bad_l4 || p.d_id != 9 || p.d_an != 2 || strcmp(p.d_qname, "www.example.com") != 0) bad += st_fail("dns roundtrip"); }
    if (build_text(&c, "dhcp", "type=OFFER xid=0x1234 yiaddr=10.0.0.5 lease=100 mask=255.0.0.0", &f) != 0) bad += st_fail("dhcp build");
    else { nct_decode(f.b, f.len, &p); if (!p.is_dhcp || p.bad_l4 || p.h_msgtype != 2 || p.h_xid != 0x1234 || p.h_yiaddr != 0x0A000005u || !p.h_cookie_ok || p.h_lease != 100) bad += st_fail("dhcp roundtrip"); }
    if (build_text(&c, "ip", "proto=1 mf=1 hex=0102", &f) != 0) bad += st_fail("ip build");
    else { nct_decode(f.b, f.len, &p); if (!p.is_ip || p.bad_ip || !p.ip_mf || p.is_icmp) bad += st_fail("fragment decode"); }
    if (build_text(&c, "icmp", "type=echo ipopts=01010101", &f) != 0) bad += st_fail("ip options build");
    else { nct_decode(f.b, f.len, &p); if (p.ip_ihl != 6 || p.bad_ip || !p.is_icmp) bad += st_fail("ip options decode"); }
    {
        char nm[256];
        size_t nx = 0;
        uint8_t loop[2] = {0xC0, 0x00};
        if (nct_dns_name_read(loop, 2, 0, nm, sizeof nm, &nx) == 0) bad += st_fail("dns pointer-to-self accepted by decoder");
    }
    nct_ctx_free(&c);
    if (!bad) printf("ok - selftest: checksum vectors, builder/decoder round trips\n");
    return bad ? 1 : 0;
}
