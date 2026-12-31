/*
 * tllnub.c — libcoplandhost: PowerMac TLLNub wire protocol (ADR-0009).
 *
 * Host C99 port of the LLNub handling in tests/b2s_stress_env/copland_stress_env.py
 * (frozen reference; the port must stay byte-faithful to the wire behaviour the
 * B2-S suites verified on 2026-11-30):
 *
 *   _llnub_cksum           -> ch_tllnub_cksum
 *   llnub_frame            -> ch_tllnub_encode
 *   parse_llnub_frames     -> ch_tllnub_parser_init/feed/parse
 *   DoNubTransaction reply -> ch_tllnub_responder_reply   (drain-loop policy)
 *   decode_0451_message    -> ch_tllnub_decode_0451
 *   decode_044d_exception  -> ch_tllnub_decode_044d      (hdr/exc/sub fields only)
 *
 * Deliberate deviations from the Python reference:
 *   1. Bounded wire buffer (16 KiB). The harness's bytearray is unbounded; here
 *      ch_tllnub_parser_feed() drops everything before the last 0xBD when the
 *      cap would be exceeded (and counts it in ->overflows) so a pathological
 *      stream cannot grow memory. Real frames are < 200 wire bytes, so the cap
 *      is ~80 frames of slack.
 *   2. Malformed frames resync instead of failing: a dlen that cannot be
 *      satisfied (dlen < 4, dlen > CH_TLLNUB_MAX_PAYLOAD, or the unescaped
 *      stream outgrowing 6 + dlen) drops the leading marker and resumes the
 *      search. Python raises on a short payload or buffers forever.
 *   3. Checksums are computed on encode (faithful) but not verified on decode
 *      (faithful — the harness ignores hck/dck on the reply path too).
 *   4. decode_044d decodes each field as far as the payload allows and reports
 *      which via a bitmask; Python decodes all-or-raises. words_off6 (the full
 *      exception-word dump) is harness forensics only and is not ported.
 */
#include "coplandhost/tllnub.h"

#include <string.h>

#include "coplandhost/buf.h" /* ch_rd16 / ch_rd32 */

/* ---------------------------------------------------------------- checksum */

uint16_t ch_tllnub_cksum(const uint8_t *d, size_t n)
{
    uint32_t s = 0;
    size_t i;
    for (i = 0; i + 1 < n; i += 2)
        s = (s + (uint32_t)(((uint16_t)d[i] << 8) | d[i + 1])) & 0xFFFFu;
    if (i < n) /* odd trailing byte: the harness pads with \x00 */
        s = (s + (uint32_t)((uint16_t)d[i] << 8)) & 0xFFFFu;
    return (uint16_t)s;
}

/* ----------------------------------------------------------------- encoder */

static void put_stuffed(uint8_t *out, size_t *w, uint8_t v)
{
    out[(*w)++] = v;
    if (v == CH_TLLNUB_MARKER0)
        out[(*w)++] = CH_TLLNUB_ESCAPE;
}

int ch_tllnub_encode(uint8_t *out, size_t out_cap, uint16_t seq, uint16_t ptype,
                     const uint8_t *body, size_t body_len, size_t *out_len)
{
    uint8_t payload[4u + CH_TLLNUB_MAX_PAYLOAD];
    size_t plen, w = 0u, i;
    uint16_t dck, hck;

    if (body_len > CH_TLLNUB_MAX_PAYLOAD)
        return -1;
    if (out_cap < 2u + 2u * (6u + body_len)) /* worst case: every inner byte stuffed */
        return -1;
    payload[0] = (uint8_t)(seq >> 8);
    payload[1] = (uint8_t)(seq & 0xFFu);
    payload[2] = (uint8_t)(ptype >> 8);
    payload[3] = (uint8_t)(ptype & 0xFFu);
    if (body_len != 0u)
        memcpy(payload + 4u, body, body_len);
    plen = 4u + body_len;
    dck = ch_tllnub_cksum(payload, plen);
    hck = (uint16_t)((dck + plen) & 0xFFFFu);

    out[w++] = CH_TLLNUB_MARKER0; /* leading marker is never stuffed */
    out[w++] = CH_TLLNUB_MARKER1;
    /* inner = hck | dck | dlen | payload, every 0xBD byte stuffed as BD 9D */
    put_stuffed(out, &w, (uint8_t)(hck >> 8));
    put_stuffed(out, &w, (uint8_t)(hck & 0xFFu));
    put_stuffed(out, &w, (uint8_t)(dck >> 8));
    put_stuffed(out, &w, (uint8_t)(dck & 0xFFu));
    put_stuffed(out, &w, (uint8_t)(plen >> 8));
    put_stuffed(out, &w, (uint8_t)(plen & 0xFFu));
    for (i = 0u; i < plen; i++)
        put_stuffed(out, &w, payload[i]);
    *out_len = w;
    return 0;
}

/* ----------------------------------------------------------------- parser */

void ch_tllnub_parser_init(ch_tllnub_parser *p)
{
    p->len = 0u;
    p->overflows = 0u;
}

/* Drop buf[0..n) — the harness's `del buf[:n]`. */
static void drop_front(ch_tllnub_parser *p, size_t n)
{
    memmove(p->buf, p->buf + n, p->len - n);
    p->len -= n;
}

void ch_tllnub_parser_feed(ch_tllnub_parser *p, const uint8_t *data, size_t n)
{
    if (p->len + n > sizeof p->buf) {
        /* Deviation 1: keep everything from the last 0xBD (a possible marker
         * start); nothing usable -> drop all. Then keep the tail of the new
         * data that fits. */
        size_t i;
        p->overflows++;
        for (i = p->len; i > 0u; i--) {
            if (p->buf[i - 1u] == CH_TLLNUB_MARKER0)
                break;
        }
        drop_front(p, i == 0u ? p->len : i - 1u);
        if (n > sizeof p->buf) {
            data += n - sizeof p->buf;
            n = sizeof p->buf;
        }
        if (p->len + n > sizeof p->buf)
            p->len = 0u; /* what was kept does not leave room either: it was no usable frame */
    }
    memcpy(p->buf + p->len, data, n);
    p->len += n;
}

size_t ch_tllnub_parser_parse(ch_tllnub_parser *p, ch_tllnub_event *ev, size_t maxev)
{
    /* Unescaped scratch for the frame under inspection. It never grows past
     * 6 + CH_TLLNUB_MAX_PAYLOAD: the dlen sanity check resyncs before that. */
    uint8_t unesc[6u + CH_TLLNUB_MAX_PAYLOAD];
    size_t nev = 0u;

    if (maxev > CH_TLLNUB_PARSE_SLOTS)
        maxev = CH_TLLNUB_PARSE_SLOTS;
    for (;;) {
        size_t idx = (size_t)-1, pos, ulen = 0u;
        int complete = 0, resync = 0, malformed = 0;
        /* dlen is only read under `complete`, which is set only after the
         * assignment in the ulen >= 6 branch below; = 0 is defensive and
         * satisfies MSVC's conservative C4701 dataflow check (no unset path). */
        uint16_t dlen = 0u;

        /* Find the BD BD marker (a trailing lone BD stays buffered: it may be
         * the first half of a marker completed by the next feed). */
        for (pos = 0u; pos + 1u < p->len; pos++) {
            if (p->buf[pos] == CH_TLLNUB_MARKER0 && p->buf[pos + 1u] == CH_TLLNUB_MARKER1) {
                idx = pos;
                break;
            }
        }
        if (idx == (size_t)-1)
            break; /* no marker yet; feed() bounds the buffered garbage */
        if (idx > 0u)
            drop_front(p, idx); /* garbage before the marker */

        /* Unescape buf[2..len) into unesc, checking completeness after each
         * appended byte (faithful to parse_llnub_frames). */
        pos = 2u;
        while (pos < p->len) {
            uint8_t b = p->buf[pos];
            if (b == CH_TLLNUB_MARKER0) {
                if (pos + 1u >= p->len)
                    break; /* need one more byte to decide */
                if (p->buf[pos + 1u] == CH_TLLNUB_ESCAPE) {
                    unesc[ulen++] = CH_TLLNUB_MARKER0;
                    pos += 2u;
                } else if (p->buf[pos + 1u] == CH_TLLNUB_MARKER1) {
                    resync = 1; /* BD BD inside the stream: new frame starts here */
                    break;
                } else {
                    unesc[ulen++] = b; /* lone BD before anything else: pass through */
                    pos += 1u;
                }
            } else {
                unesc[ulen++] = b;
                pos += 1u;
            }
            if (ulen >= 6u) {
                dlen = (uint16_t)(((uint16_t)unesc[4] << 8) | unesc[5]);
                if (dlen < 4u || dlen > CH_TLLNUB_MAX_PAYLOAD || ulen > 6u + dlen) {
                    malformed = 1; /* deviation 2 */
                    break;
                }
                if (ulen == 6u + dlen) {
                    complete = 1;
                    break;
                }
            }
        }
        if (complete) {
            memcpy(p->arena[nev], unesc + 6u, dlen);
            ev[nev].seq = (uint16_t)(((uint16_t)unesc[6] << 8) | unesc[7]);
            ev[nev].ptype = (uint16_t)(((uint16_t)unesc[8] << 8) | unesc[9]);
            ev[nev].pay = p->arena[nev];
            ev[nev].pay_len = dlen;
            nev++;
            drop_front(p, pos); /* consume marker + stuffed wire bytes */
            if (nev == maxev)
                break; /* slots full: the rest stays buffered for the next call */
            continue;
        }
        if (resync) {
            drop_front(p, pos); /* buf now starts at the new BD BD */
            continue;
        }
        if (malformed) {
            drop_front(p, 2u); /* drop this marker, keep searching */
            continue;
        }
        break; /* incomplete frame: wire bytes stay buffered for the next feed */
    }
    return nev;
}

/* -------------------------------------------------------------- responder */

/* op 105 Continue body, host format L{LLD}W (22 B): W = 0 "Run" (resume at the
 * halted PC), W = 1 "Propagate Exception" to the task's handler. */
static const uint8_t ch_cont_run[22] = { 0 };
static const uint8_t ch_cont_propagate[22] = { [21] = 1 };

size_t ch_tllnub_responder_reply(ch_tllnub_responder *r, uint16_t seq, uint16_t ptype,
                                 unsigned flags, uint8_t (*out)[CH_TLLNUB_FRAME_CAP],
                                 size_t max_frames, size_t *out_lens)
{
    size_t n = 0u;

    if (r->have_last && r->last_seq == seq && r->last_type == ptype)
        return 0u; /* duplicate: DoNubTransaction retransmits un-ACKed
                      notifications; a second reply poisons the next
                      transaction (-27130). Reply once per guest seq. */
    r->have_last = 1;
    r->last_seq = seq;
    r->last_type = ptype;

    if (ptype == CH_TLLNUB_NOTE_TASK_HALTED && (flags & CH_TLLNUB_RESP_DECLINE)) {
        /* Decline mode: a single seq-matched type-0 reply (neither ACK nor
         * Continue); DoNubTransaction returns -27139, which TLLNub reports to
         * the kernel as "debugger declined". */
        if (n < max_frames) {
            ch_tllnub_encode(out[n], CH_TLLNUB_FRAME_CAP, seq, CH_TLLNUB_TYPE_REPLY_DECLINE,
                             NULL, 0u, &out_lens[n]);
            n++;
        }
        return n;
    }
    if (n < max_frames) {
        ch_tllnub_encode(out[n], CH_TLLNUB_FRAME_CAP, seq, CH_TLLNUB_TYPE_REPLY_ACK,
                         NULL, 0u, &out_lens[n]);
        n++;
    }
    if (ptype == CH_TLLNUB_NOTE_PRINTF_MSG || ptype == CH_TLLNUB_NOTE_TASK_HALTED) {
        const uint8_t *body = (ptype == CH_TLLNUB_NOTE_TASK_HALTED) ? ch_cont_propagate
                                                                    : ch_cont_run;
        if (n < max_frames) {
            /* sizeof ch_cont_run: 'body' is a pointer here — sizeof body
             * would be the pointer width, not the 22-byte Continue body. */
            ch_tllnub_encode(out[n], CH_TLLNUB_FRAME_CAP, (uint16_t)(seq + 1u),
                             CH_TLLNUB_TYPE_CONTINUE, body, sizeof ch_cont_run, &out_lens[n]);
            n++;
        }
    }
    return n;
}

/* ------------------------------------------------------------ type names */

const char *ch_tllnub_type_name(uint16_t ptype)
{
    switch (ptype) {
    case CH_TLLNUB_NOTE_CONNECT_TO_HOST: return "ConnectToHost";
    case 0x044Cu: return "TaskCreated";
    case CH_TLLNUB_NOTE_TASK_HALTED: return "TaskHalted";
    case 0x044Eu: return "TaskTerminated";
    case 0x044Fu: return "ProcessDied";
    case 0x0450u: return "LoaderEvent";
    case CH_TLLNUB_NOTE_PRINTF_MSG: return "PrintfMsg";
    case 0x0456u: return "NubReturned";
    case 0x0458u: return "GenericNubAlert";
    case 0x0459u: return "ProcessCreated";
    case 0x045Au: return "LanguageException";
    default: return NULL;
    }
}

/* -------------------------------------------------------------- decoders */

/* Python str.strip() over latin1-decoded bytes: these code points are
 * Unicode whitespace (0x09-0x0D, space, NEL, NBSP). */
static int is_latin1_space(uint8_t c)
{
    return (c >= 0x09u && c <= 0x0Du) || c == 0x20u || c == 0x85u || c == 0xA0u;
}

size_t ch_tllnub_decode_0451(const uint8_t *pay, size_t pay_len, char *out, size_t out_cap)
{
    size_t n = 0u;
    if (out_cap == 0u)
        return 0u;
    if (pay_len >= 28u) {
        uint8_t plen = pay[26u];
        if ((size_t)plen >= 1u && (size_t)plen <= pay_len - 27u) {
            size_t a = 27u, b = 27u + (size_t)plen;
            while (a < b && is_latin1_space(pay[a]))
                a++;
            while (b > a && is_latin1_space(pay[b - 1u]))
                b--;
            n = b - a;
            if (n > 0u) {
                if (n > out_cap - 1u)
                    n = out_cap - 1u;
                memcpy(out, pay + a, n);
                out[n] = '\0';
                return n;
            }
        }
    }
    /* Fallback: printable run over pay[6..]; every other byte becomes a space,
     * runs of spaces collapse to one and leading/trailing spaces drop
     * (faithful to decode_0451_message's " ".join(cleaned.split()) — note
     * literal 0x20 collapses too, it is whitespace to str.split()). */
    {
        size_t i;
        int pending = 0;
        for (i = 6u; i < pay_len; i++) {
            uint8_t c = pay[i];
            if (c < 32u || c > 126u || c == ' ') {
                if (n > 0u)
                    pending = 1;
                continue;
            }
            if (pending) {
                if (n + 1u < out_cap)
                    out[n++] = ' ';
                pending = 0;
            }
            if (n + 1u < out_cap)
                out[n++] = (char)c;
        }
    }
    out[n] = '\0';
    return n;
}

int ch_tllnub_decode_044d(const uint8_t *pay, size_t pay_len, uint32_t *hdr_word0,
                          uint16_t *exc_vector, uint32_t *sub_code)
{
    int bits = 0;
    if (pay_len >= 8u && hdr_word0 != NULL) {
        *hdr_word0 = ch_rd32(pay + 4u);
        bits |= 1;
    }
    if (pay_len >= 10u && exc_vector != NULL) {
        *exc_vector = ch_rd16(pay + 8u);
        bits |= 2;
    }
    if (pay_len >= 14u && sub_code != NULL) {
        *sub_code = ch_rd32(pay + 10u);
        bits |= 4;
    }
    return bits;
}