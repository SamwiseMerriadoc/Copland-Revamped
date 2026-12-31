/* nubinspect.c — libcoplandhost: see include/coplandhost/nubinspect.h. */
#include <coplandhost/nubinspect.h>

#include <coplandhost/jsonw.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OP_READ_REGISTERS 102
#define OP_READ_MEMORY 201
#define OP_FIND_EMBEDDED_SYMBOL 210
#define OP_CURRENT_PROCESS 300
#define LOG_MAX 60
#define FRAMES_MAX 16

typedef struct {
    int op, seq, reply_seq, reply_type, result, has_result, ignored, timeout;
    uint8_t head[96];
    size_t head_n;
} entry;

typedef struct {
    const ch_nub_io *io;
    unsigned seq;
    entry log[LOG_MAX];
    size_t nlog; /* kept entries: the report shows the first 60 */
    entry spare; /* the rest */
    ch_buf args; /* result bytes of the last matched reply */
    int type, result;
} inspector;

static entry *log_add(inspector *in)
{
    entry *e = in->nlog < LOG_MAX ? &in->log[in->nlog++] : &in->spare;
    memset(e, 0, sizeof *e);
    return e;
}

/* One request; 1 with the reply in in->type, in->result, in->args, or 0 when none came. */
static int request(inspector *in, int op, const uint8_t *body, size_t n)
{
    const uint8_t *pay;
    size_t len;
    in->seq = (in->seq + 2) & 0x7FFE;
    if (!in->seq)
        in->seq = 0x4000;
    in->io->send(in->io->user, (uint16_t)in->seq, (uint16_t)op, body, n);
    while (in->io->recv(in->io->user, &pay, &len)) {
        entry *e;
        if (len < 4)
            continue;
        e = log_add(in);
        e->op = op;
        e->seq = (int)in->seq;
        e->reply_seq = ch_rd16(pay);
        e->reply_type = ch_rd16(pay + 2);
        e->head_n = len < sizeof e->head ? len : sizeof e->head;
        memcpy(e->head, pay, e->head_n);
        if ((unsigned)e->reply_seq == in->seq && len >= 6) {
            e->has_result = 1;
            e->result = (int16_t)ch_rd16(pay + 4);
            in->type = e->reply_type;
            in->result = e->result;
            in->args.len = 0;
            if (len > 6)
                ch_buf_put(&in->args, pay + 6, len - 6);
            return 1;
        }
        e->ignored = 1;
    }
    {
        entry *e = log_add(in);
        e->op = op;
        e->seq = (int)in->seq;
        e->timeout = 1;
    }
    return 0;
}

/* count bytes at addr of process, appended to out; 0, or -1 */
static int read_memory(inspector *in, const uint8_t pid[16], uint32_t addr, uint32_t count, ch_buf *out)
{
    uint8_t body[24];
    size_t n;
    memcpy(body, pid, 16);
    ch_wr32(body + 16, addr);
    ch_wr16(body + 20, (uint16_t)count);
    ch_wr16(body + 22, 0);
    out->len = 0;
    if (!request(in, OP_READ_MEMORY, body, sizeof body) || in->result != 0 || in->args.len < 2)
        return -1;
    n = ch_rd16(in->args.p);
    if (n > in->args.len - 2)
        n = in->args.len - 2;
    if (n)
        ch_buf_put(out, in->args.p + 2, n);
    return 0;
}

static void hex_str(ch_jsonw *w, const uint8_t *p, size_t n)
{
    ch_buf b;
    size_t i;
    char two[3];
    ch_buf_init(&b);
    for (i = 0; i < n; i++) {
        snprintf(two, sizeof two, "%02x", p[i]);
        ch_buf_put(&b, two, 2);
    }
    ch_buf_u8(&b, 0);
    ch_jw_str(w, (const char *)b.p);
    ch_buf_free(&b);
}

static void word_str(ch_jsonw *w, uint32_t v)
{
    char s[16];
    snprintf(s, sizeof s, "0x%08lx", (unsigned long)v);
    ch_jw_str(w, s);
}

static int printable(const uint8_t *p, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
        if (p[i] < 32 || p[i] >= 127)
            return 0;
    return 1;
}

/* A TProtocolString: 16-bit length, else Pascal, else C string. */
static void protocol_string(ch_jsonw *w, const uint8_t *b, size_t n)
{
    size_t l, end = 0;
    if (n >= 2) {
        l = ch_rd16(b);
        if (l && l <= n - 2 && printable(b + 2, l)) {
            ch_jw_latin1(w, (const char *)b + 2, l);
            return;
        }
    }
    if (n && b[0] && b[0] <= n - 1 && printable(b + 1, b[0])) {
        ch_jw_latin1(w, (const char *)b + 1, b[0]);
        return;
    }
    while (end < n && b[end])
        end++;
    ch_jw_latin1(w, n ? (const char *)b : "", end);
}

/* "name": the symbol at addr, or null when the nub did not answer */
static void symbol(inspector *in, ch_jsonw *w, const uint8_t pid[16], uint32_t addr)
{
    uint8_t body[22];
    memcpy(body, pid, 16);
    ch_wr32(body + 16, addr);
    ch_wr16(body + 20, 1);
    if (!request(in, OP_FIND_EMBEDDED_SYMBOL, body, sizeof body)) {
        ch_jw_null(w);
        return;
    }
    ch_jw_obj(w);
    ch_jw_key(w, "result");
    ch_jw_int(w, in->result);
    ch_jw_key(w, "args_hex");
    hex_str(w, in->args.p, in->args.len < 80 ? in->args.len : 80);
    if (in->result == 0 && in->args.len >= 9) {
        ch_jw_key(w, "start");
        ch_jw_int(w, (long long)ch_rd32(in->args.p));
        ch_jw_key(w, "end_or_offset");
        ch_jw_int(w, (long long)ch_rd32(in->args.p + 4));
        ch_jw_key(w, "name");
        protocol_string(w, in->args.p + 8, in->args.len - 8);
    }
    ch_jw_end_obj(w);
}

typedef struct {
    uint32_t sp, back, lr;
    int ok;
} frame;

/* Registers, back chain and symbols. Returns 1 with the process whose memory answers in pid. */
static int backtrace(inspector *in, ch_jsonw *w, uint8_t pid[16])
{
    static const uint8_t zero[16] = { 0 };
    uint8_t body[24], cand[3][16], process[16];
    uint32_t words[38], sp;
    frame fr[FRAMES_MAX];
    size_t ncand = 2, nfr = 0, i, pick = 0;
    ch_buf data, probe[3];
    int probed[3] = { 0, 0, 0 }, ok[3] = { 0, 0, 0 };
    size_t ntried = 0;

    memcpy(process, pid, 16);
    ch_wr32(body, 0);
    memset(body + 4, 0, 16);
    ch_wr16(body + 20, 0);
    ch_wr16(body + 22, 0x25);
    /* the register block follows the echoed first and last words */
    if (!request(in, OP_READ_REGISTERS, body, sizeof body) || in->result != 0 || in->args.len < 4 + 38 * 4) {
        ch_jw_key(w, "process_id");
        hex_str(w, process, 16);
        ch_jw_key(w, "error");
        ch_jw_str(w, "ReadRegisters failed");
        return 0;
    }
    for (i = 0; i < 38; i++)
        words[i] = ch_rd32(in->args.p + 4 + 4 * i);
    memcpy(cand[0], process, 16);
    memcpy(cand[1], zero, 16);
    if (request(in, OP_CURRENT_PROCESS, NULL, 0) && in->result == 0 && in->args.len >= 16 &&
        memcmp(in->args.p, cand[0], 16) != 0 && memcmp(in->args.p, zero, 16) != 0)
        memcpy(cand[ncand++], in->args.p, 16);
    for (i = 0; i < 3; i++)
        ch_buf_init(&probe[i]);
    ch_buf_init(&data);
    /* the first candidate whose memory at the stack pointer is not the 0xEE filler */
    for (i = 0; i < ncand; i++) {
        size_t k;
        ntried = i + 1;
        probed[i] = read_memory(in, cand[i], words[1], 8, &probe[i]) == 0;
        for (k = 0; k < probe[i].len && probe[i].p[k] == 0xEE; k++) {
        }
        ok[i] = probed[i] && k < probe[i].len;
        if (ok[i]) {
            pick = i;
            break;
        }
    }
    memcpy(process, cand[pick], 16);
    sp = words[1];
    while (nfr < FRAMES_MAX && sp && !(sp & 3)) {
        frame *f = &fr[nfr++];
        f->sp = sp;
        f->ok = read_memory(in, process, sp, 12, &data) == 0 && data.len >= 12;
        if (!f->ok)
            break;
        f->back = ch_rd32(data.p);
        f->lr = ch_rd32(data.p + 8);
        if (f->back <= sp)
            break;
        sp = f->back;
    }

    ch_jw_key(w, "process_id");
    hex_str(w, process, 16);
    ch_jw_key(w, "gpr");
    ch_jw_arr(w);
    for (i = 0; i < 32; i++)
        word_str(w, words[i]);
    ch_jw_end_arr(w);
    ch_jw_key(w, "spr_0x20_0x25");
    ch_jw_arr(w);
    for (i = 32; i < 38; i++)
        word_str(w, words[i]);
    ch_jw_end_arr(w);
    ch_jw_key(w, "process_probe");
    ch_jw_arr(w);
    for (i = 0; i < ntried; i++) {
        ch_jw_obj(w);
        ch_jw_key(w, "process_id");
        hex_str(w, cand[i], 16);
        ch_jw_key(w, "probe");
        if (probed[i] && probe[i].len)
            hex_str(w, probe[i].p, probe[i].len);
        else
            ch_jw_null(w);
        ch_jw_key(w, "ok");
        ch_jw_bool(w, ok[i]);
        ch_jw_end_obj(w);
    }
    ch_jw_end_arr(w);

    /* symbols of the return addresses first, then the frames' locals, as the reference asks for them */
    {
        ch_buf sym[FRAMES_MAX], locals[FRAMES_MAX];
        ch_jsonw sw;
        for (i = 0; i < nfr; i++) {
            ch_buf_init(&sym[i]);
            ch_buf_init(&locals[i]);
            if (fr[i].ok && fr[i].lr) {
                ch_jw_init(&sw, &sym[i]);
                symbol(in, &sw, process, fr[i].lr);
            }
        }
        for (i = 0; i < nfr && i < 8; i++)
            if (fr[i].ok) {
                uint32_t n = fr[i].back > fr[i].sp ? fr[i].back - fr[i].sp : 0;
                if (n > 0x80)
                    n = 0x80;
                if (n)
                    read_memory(in, process, fr[i].sp, n, &locals[i]);
            }
        ch_jw_key(w, "frames");
        ch_jw_arr(w);
        for (i = 0; i < nfr; i++) {
            ch_jw_obj(w);
            ch_jw_key(w, "sp");
            word_str(w, fr[i].sp);
            if (!fr[i].ok) {
                ch_jw_key(w, "error");
                ch_jw_str(w, "ReadMemory failed");
            } else {
                ch_jw_key(w, "back");
                word_str(w, fr[i].back);
                ch_jw_key(w, "saved_lr_in_frame");
                word_str(w, fr[i].lr);
                if (fr[i].lr) {
                    cj_value *v;
                    char err[128];
                    v = cj_parse((const char *)sym[i].p, sym[i].len, err, sizeof err);
                    ch_jw_key(w, "symbol");
                    ch_jw_value(w, v);
                    cj_free(v);
                }
                if (locals[i].len) {
                    ch_jw_key(w, "frame_hex");
                    hex_str(w, locals[i].p, locals[i].len);
                }
            }
            ch_jw_end_obj(w);
        }
        ch_jw_end_arr(w);
        for (i = 0; i < nfr; i++) {
            ch_buf_free(&sym[i]);
            ch_buf_free(&locals[i]);
        }
    }
    {
        int any = 0;
        for (i = 32; i < 38; i++) {
            char key[8];
            if (words[i] <= 0x00001000u || words[i] >= 0xFFFF0000u)
                continue;
            if (!any) {
                ch_jw_key(w, "spr_symbols");
                ch_jw_obj(w);
                any = 1;
            }
            snprintf(key, sizeof key, "0x%02x", (unsigned)i);
            ch_jw_key(w, key);
            symbol(in, w, process, words[i]);
        }
        if (any)
            ch_jw_end_obj(w);
    }
    memcpy(pid, process, 16);
    for (i = 0; i < 3; i++)
        ch_buf_free(&probe[i]);
    ch_buf_free(&data);
    return 1;
}

/* the next request's sequence number: carried over from one capture to the next */
static uint16_t next_seq = 0x4000;

void ch_nub_capture(const ch_nub_io *io, const uint8_t *pay, size_t pay_len, const ch_nub_read *reads,
                    size_t nreads, ch_buf *out)
{
    inspector *in = (inspector *)ch_xmalloc(sizeof *in);
    uint8_t pid[16];
    ch_jsonw w;
    size_t i;
    int ok;
    in->io = io;
    in->seq = next_seq; /* the guest's nub takes a number it has seen for a retransmission */
    in->nlog = 0;
    in->type = 0;
    in->result = 0;
    ch_buf_init(&in->args);
    memset(pid, 0, sizeof pid);
    /* the halted task's ProcessID sits at pay[10..26] */
    if (pay_len >= 27)
        memcpy(pid, pay + 10, 16);
    ch_jw_init(&w, out);
    ch_jw_obj(&w);
    ok = backtrace(in, &w, pid);
    if (ok && nreads) {
        ch_buf data;
        ch_buf_init(&data);
        ch_jw_key(&w, "reads");
        ch_jw_obj(&w);
        for (i = 0; i < nreads; i++) {
            char key[16];
            snprintf(key, sizeof key, "0x%08lx", (unsigned long)reads[i].addr);
            ch_jw_key(&w, key);
            if (read_memory(in, pid, reads[i].addr, reads[i].len, &data) == 0)
                hex_str(&w, data.p, data.len);
            else
                ch_jw_null(&w);
        }
        ch_jw_end_obj(&w);
        ch_buf_free(&data);
    }
    ch_jw_key(&w, "hdr_hex");
    if (pay_len >= 27)
        hex_str(&w, pay + 4, 22);
    else
        ch_jw_null(&w);
    ch_jw_key(&w, "nub_log");
    ch_jw_arr(&w);
    for (i = 0; i < in->nlog; i++) {
        const entry *e = &in->log[i];
        char type[16];
        ch_jw_obj(&w);
        ch_jw_key(&w, "op");
        ch_jw_int(&w, e->op);
        ch_jw_key(&w, "seq");
        ch_jw_int(&w, e->seq);
        if (e->timeout) {
            ch_jw_key(&w, "timeout");
            ch_jw_bool(&w, 1);
        } else {
            ch_jw_key(&w, "reply_seq");
            ch_jw_int(&w, e->reply_seq);
            ch_jw_key(&w, "reply_type");
            snprintf(type, sizeof type, "0x%04x", (unsigned)e->reply_type);
            ch_jw_str(&w, type);
            ch_jw_key(&w, "hex");
            hex_str(&w, e->head, e->head_n);
            if (e->has_result) {
                ch_jw_key(&w, "result");
                ch_jw_int(&w, e->result);
            }
            if (e->ignored) {
                ch_jw_key(&w, "ignored");
                ch_jw_bool(&w, 1);
            }
        }
        ch_jw_end_obj(&w);
    }
    ch_jw_end_arr(&w);
    ch_jw_end_obj(&w);
    next_seq = (uint16_t)in->seq;
    ch_buf_free(&in->args);
    free(in);
}
