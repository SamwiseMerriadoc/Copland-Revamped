/*
 * test_tllnub.c — CTest for libcoplandhost's TLLNub wire protocol
 * (ADR-0009 Phase 3, interim play mode).
 *
 * Every expected frame, checksum and decode below was generated on
 * 2026-12-13 from the frozen Python reference
 * (tests/b2s_stress_env/copland_stress_env.py) by the port-support tool
 * build/playmode_src/gen_tllnub_vectors.py; the run log is
 * documentation/testing/evidence/build-logs/tllnub_vectors_20261213_1650.log. The real TaskHalted frame is
 * the seq-0x0045 event of the 2026-12-11 CST pm7500 run
 * (build/b2s_stress_env/runs/20261211_171922_cst_pm7500_all/result.json),
 * embedded here as its payload hex so the parser is exercised against a
 * genuine 186-byte guest notification.
 *
 * Covers: the additive checksums, the encoder (including 0xBD byte-stuffing
 * and the out-capacity error), the streaming parser under split feeds,
 * garbage prefixes, BD-adjacent desync, stray-marker resync and the bounded
 * buffer overflow path, the responder policies (ACK-once, 0x0451 ->
 * ACK+Continue(RUN), 0x044d -> ACK+Continue(PROPAGATE), other -> ACK only,
 * decline mode, seq wrap), and both decoders against Python outputs.
 */
#include "coplandhost/tllnub.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                                                  \
    do {                                                                                             \
        if (!(cond)) {                                                                               \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                          \
            failures++;                                                                              \
        }                                                                                            \
    } while (0)

static int hexval(int c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/* Decode a hex string into out; returns the byte count (out must be >= n/2). */
static size_t unhex(const char *hex, uint8_t *out)
{
    size_t i, n = strlen(hex) / 2u;
    for (i = 0; i < n; i++) {
        int hi = hexval(hex[2 * i]), lo = hexval(hex[2 * i + 1]);
        if (hi < 0 || lo < 0) {
            fprintf(stderr, "bad hex at %zu\n", 2 * i);
            exit(2);
        }
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return n;
}

/* Compare n bytes against an expected hex string. */
static int hexeq(const uint8_t *got, size_t n, const char *hex)
{
    static uint8_t want[CH_TLLNUB_FRAME_CAP];
    size_t wn = unhex(hex, want);
    return wn == n && memcmp(got, want, n) == 0;
}

static uint16_t cksum(const char *data)
{
    static uint8_t buf[64];
    size_t n = strlen(data);
    if (n > sizeof buf) {
        fprintf(stderr, "cksum input too long\n");
        exit(2);
    }
    memcpy(buf, data, n);
    return ch_tllnub_cksum(buf, n);
}

/* The real 0x044d payload from the 2026-12-11 CST pm7500 run (186 bytes).
 * Embedded verbatim from documentation/testing/evidence/build-logs/tllnub_vectors_20261213_1650.log. */
static const char *REAL44_PAYLOAD_HEX =
    "0045044d000000120700000000d4000000000001000b000000000000000000000000000000243500093303f0f86c04e2c6d000000000c404001868345fc0c404001c692f1030c4030e9004e2623800000001c41fbc700002f03000000000000000000000000004e23df004e23db004e23dbc0000000500000008a98602000000000a10bc238004e23df8000000000000000004e234040000000000000001000000030000000075931ec07593212035000933c025dcfca000be6f";

static void test_cksum(void)
{
    CHECK(cksum("") == 0x0000u);
    CHECK(cksum("1") == 0x3100u);
    CHECK(cksum("12") == 0x3132u);
    CHECK(cksum("Hello, World!") == 0x412Au);
    /* dck over the stuffed-body frame's payload (seq/ptype + body). */
    {
        uint8_t pay[16];
        pay[0] = 0x01; pay[1] = 0x23; pay[2] = 0x04; pay[3] = 0x51;
        pay[4] = 0x00; pay[5] = 0xBD; pay[6] = 0x9D; pay[7] = 0xBD;
        pay[8] = 0x01; pay[9] = 0xBD; pay[10] = 0xBD; pay[11] = 0xBD;
        pay[12] = 0x9D; pay[13] = 0x00;
        CHECK(ch_tllnub_cksum(pay, sizeof pay) == 0x0068u);
    }
}

static void test_encode(void)
{
    static uint8_t out[CH_TLLNUB_FRAME_CAP];
    static uint8_t run_body[22] = { 0 }; /* op 105, RUN */
    size_t n = 0;
    uint8_t bd_body[10] = { 0x00, 0xBD, 0x9D, 0xBD, 0x01, 0xBD, 0xBD, 0xBD, 0x9D, 0x00 };

    CHECK(ch_tllnub_encode(out, sizeof out, 0x0045u, 0x0002u, NULL, 0, &n) == 0);
    CHECK(hexeq(out, n, "bdbd004b0047000400450002"));

    CHECK(ch_tllnub_encode(out, sizeof out, 0x0046u, 105u, run_body, sizeof run_body, &n) == 0);
    CHECK(hexeq(out, n, "bdbd00c900af001a0046006900000000000000000000000000000000000000000000"));

    run_body[21] = 0x01; /* PROPAGATE body */
    CHECK(ch_tllnub_encode(out, sizeof out, 0x0047u, 105u, run_body, sizeof run_body, &n) == 0);
    CHECK(hexeq(out, n, "bdbd00cb00b1001a0047006900000000000000000000000000000000000000000001"));
    run_body[21] = 0x00;

    /* Body full of 0xBD bytes: every inner BD must come out as BD 9D. */
    CHECK(ch_tllnub_encode(out, sizeof out, 0x0123u, 0x0451u, bd_body, sizeof bd_body, &n) == 0);
    CHECK(hexeq(out, n, "bdbd00760068000e0123045100bd9d9dbd9d01bd9dbd9dbd9d9d00"));

    /* Seq wrap to 0x0000 and a 0xFFFF seq on the wire. */
    CHECK(ch_tllnub_encode(out, sizeof out, 0x0000u, 105u, run_body, sizeof run_body, &n) == 0);
    CHECK(hexeq(out, n, "bdbd00830069001a0000006900000000000000000000000000000000000000000000"));
    CHECK(ch_tllnub_encode(out, sizeof out, 0xFFFFu, 0x0002u, NULL, 0, &n) == 0);
    CHECK(hexeq(out, n, "bdbd000500010004ffff0002"));

    /* Capacity error: too-small buffer fails, writes nothing. */
    memset(out, 0xCD, sizeof out);
    CHECK(ch_tllnub_encode(out, 4u, 0x0045u, 0x0002u, NULL, 0, &n) == -1);
    CHECK(out[0] == 0xCD && out[3] == 0xCD);
}

static void test_parser_real_frame(void)
{
    static ch_tllnub_parser p;
    static uint8_t wire[512], payload[256];
    static ch_tllnub_event ev[2];
    size_t nwire, npay, i, nev;
    uint32_t hdr = 0;
    uint16_t exc = 0;
    uint32_t sub = 0;

    nwire = unhex("bdbd10090f4f00ba", wire); /* frame marker + hck/dck/dlen */
    npay = unhex(REAL44_PAYLOAD_HEX, payload);
    memcpy(wire + nwire, payload, npay);
    nwire += npay;
    ch_tllnub_parser_init(&p);
    /* Byte-by-byte feed: the frame must survive every split position. */
    for (i = 0; i + 1 < nwire; i++) {
        ch_tllnub_parser_feed(&p, wire + i, 1);
        CHECK(ch_tllnub_parser_parse(&p, ev, 2) == 0u); /* incomplete until the end */
    }
    ch_tllnub_parser_feed(&p, wire + i, 1);
    nev = ch_tllnub_parser_parse(&p, ev, 2);
    CHECK(nev == 1u);
    CHECK(ev[0].seq == 0x0045u);
    CHECK(ev[0].ptype == 0x044Du);
    CHECK(ev[0].pay_len == npay);
    CHECK(memcmp(ev[0].pay, payload, npay) == 0);
    /* Nothing left over; a second parse yields no events. */
    CHECK(ch_tllnub_parser_parse(&p, ev, 2) == 0u);
    CHECK(p.len == 0u);
    CHECK(ch_tllnub_decode_044d(ev[0].pay, ev[0].pay_len, &hdr, &exc, &sub) == 7);
    CHECK(hdr == 0x00000012u);
    CHECK(exc == 0x0700u);
    CHECK(sub == 0x000000d4u);
}

static void test_parser_split_feeds(void)
{
    static ch_tllnub_parser p;
    static uint8_t wire[64];
    static ch_tllnub_event ev[4];
    size_t n = 0, chunk, i, nev;
    const size_t chunks[] = { 1u, 3u, 7u, 64u };
    size_t ci;

    /* ACK(0x45) + Continue(RUN, 0x46) concatenated. */
    n += unhex("bdbd004b0047000400450002", wire + n);
    n += unhex("bdbd00c900af001a0046006900000000000000000000000000000000000000000000",
               wire + n);
    for (ci = 0; ci < sizeof chunks / sizeof chunks[0]; ci++) {
        chunk = chunks[ci];
        ch_tllnub_parser_init(&p);
        for (i = 0; i < n; i += chunk) {
            ch_tllnub_parser_feed(&p, wire + i, (n - i < chunk) ? (n - i) : chunk);
        }
        nev = ch_tllnub_parser_parse(&p, ev, 4);
        CHECK(nev == 2u);
        if (nev == 2u) {
            CHECK(ev[0].seq == 0x0045u && ev[0].ptype == 0x0002u && ev[0].pay_len == 4u);
            CHECK(ev[1].seq == 0x0046u && ev[1].ptype == 105u && ev[1].pay_len == 26u);
        }
        CHECK(p.len == 0u);
    }
}

static void test_parser_resync(void)
{
    static ch_tllnub_parser p;
    static uint8_t buf[256];
    static ch_tllnub_event ev[2];
    size_t n = 0, nev;

    /* Garbage before the first marker is dropped; the frame parses. */
    ch_tllnub_parser_init(&p);
    n += unhex("000167617262616765", buf + n); /* "\x00\x01garbage" */
    n += unhex("bdbd004b0047000400450002", buf + n);
    ch_tllnub_parser_feed(&p, buf, n);
    CHECK(ch_tllnub_parser_parse(&p, ev, 2) == 1u);

    /* A lone BD immediately before the frame absorbs one marker byte and
     * desyncs it — faithful harness behaviour (PARSE_GARBAGE_BD_ADJ: 0). */
    ch_tllnub_parser_init(&p);
    n = 0;
    n += unhex("000167617262616765bd", buf + n);
    n += unhex("bdbd004b0047000400450002", buf + n);
    ch_tllnub_parser_feed(&p, buf, n);
    CHECK(ch_tllnub_parser_parse(&p, ev, 2) == 0u);

    /* Stray BD BD inside a stuffed stream: resync at the new frame. The
     * first "frame" carries dlen 0x4141 (garbage); the parser must recover
     * the following real frame (PARSE_BAD_DLEN_RESYNC: 1). The C port takes
     * the malformed-dlen resync path here while Python takes the BD BD
     * resync path; the observable outcome (one frame, seq 0x45) matches. */
    ch_tllnub_parser_init(&p);
    n = 0;
    n += unhex("bdbd0006000a41414141", buf + n);
    n += unhex("bdbd004b0047000400450002", buf + n); /* real ACK frame */
    ch_tllnub_parser_feed(&p, buf, n);
    nev = ch_tllnub_parser_parse(&p, ev, 2);
    CHECK(nev == 1u);
    if (nev == 1u) {
        CHECK(ev[0].seq == 0x0045u && ev[0].ptype == 0x0002u);
    }

    /* A trailing lone BD stays buffered until the next feed completes it
     * (PARSE_SPLIT_MARKER: 0,1). */
    ch_tllnub_parser_init(&p);
    ch_tllnub_parser_feed(&p, (const uint8_t *)"\xbd", 1);
    CHECK(ch_tllnub_parser_parse(&p, ev, 2) == 0u);
    CHECK(p.len == 1u);
    {
        uint8_t rest[16];
        size_t rn = unhex("bd004b0047000400450002", rest);
        ch_tllnub_parser_feed(&p, rest, rn);
        CHECK(ch_tllnub_parser_parse(&p, ev, 2) == 1u);
    }
}

static void test_parser_overflow(void)
{
    /* Documented deviation 1: more than the 16 KiB wire buffer of garbage
     * without a marker drops bytes (counted) instead of growing forever. */
    static ch_tllnub_parser p;
    static uint8_t junk[2048];
    int i;
    ch_tllnub_parser_init(&p);
    memset(junk, 0x00, sizeof junk); /* no 0xBD anywhere */
    for (i = 0; i < 10; i++) {
        ch_tllnub_parser_feed(&p, junk, sizeof junk);
    }
    CHECK(p.overflows >= 1u);
    CHECK(p.len <= sizeof p.buf);
}

static void test_responder(void)
{
    static ch_tllnub_responder r;
    static uint8_t frames[4][CH_TLLNUB_FRAME_CAP];
    static size_t lens[4];
    size_t nf;
    memset(&r, 0, sizeof r);

    /* 0x0451 PrintfMsg -> ACK(seq) + Continue(seq+1, RUN). */
    nf = ch_tllnub_responder_reply(&r, 0x0045u, 0x0451u, CH_TLLNUB_RESP_DEFAULT,
                                   frames, 4, lens);
    CHECK(nf == 2u);
    if (nf == 2u) {
        CHECK(hexeq(frames[0], lens[0], "bdbd004b0047000400450002"));
        CHECK(hexeq(frames[1], lens[1], "bdbd00c900af001a0046006900000000000000000000000000000000000000000000"));
    }

    /* Duplicate of the last (seq, type): logged and skipped, no reply —
     * answering twice poisons the next DoNubTransaction (-27130). */
    nf = ch_tllnub_responder_reply(&r, 0x0045u, 0x0451u, CH_TLLNUB_RESP_DEFAULT,
                                   frames, 4, lens);
    CHECK(nf == 0u);

    /* 0x044d TaskHalted -> ACK + Continue(PROPAGATE). */
    nf = ch_tllnub_responder_reply(&r, 0x0046u, 0x044Du, CH_TLLNUB_RESP_DEFAULT,
                                   frames, 4, lens);
    CHECK(nf == 2u);
    if (nf == 2u) {
        CHECK(hexeq(frames[0], lens[0], "bdbd004c0048000400460002"));
        CHECK(hexeq(frames[1], lens[1], "bdbd00cb00b1001a0047006900000000000000000000000000000000000000000001"));
    }

    /* Other types (0x03E8 ConnectToHost, ...): ACK only. */
    nf = ch_tllnub_responder_reply(&r, 0x0047u, 0x03E8u, CH_TLLNUB_RESP_DEFAULT,
                                   frames, 4, lens);
    CHECK(nf == 1u);
    if (nf == 1u) {
        CHECK(hexeq(frames[0], lens[0], "bdbd004d0049000400470002"));
    }

    /* Decline mode: a single seq-matched type-0 reply, no Continue. */
    {
        ch_tllnub_responder r2;
        memset(&r2, 0, sizeof r2);
        nf = ch_tllnub_responder_reply(&r2, 0x0048u, 0x044Du, CH_TLLNUB_RESP_DECLINE,
                                       frames, 4, lens);
        CHECK(nf == 1u);
        if (nf == 1u) {
            CHECK(hexeq(frames[0], lens[0], "bdbd004c0048000400480000"));
        }
    }

    /* Seq wrap: Continue after a 0xFFFF notification carries seq 0x0000. */
    {
        ch_tllnub_responder r3;
        memset(&r3, 0, sizeof r3);
        nf = ch_tllnub_responder_reply(&r3, 0xFFFFu, 0x0451u, CH_TLLNUB_RESP_DEFAULT,
                                       frames, 4, lens);
        CHECK(nf == 2u);
        if (nf == 2u) {
            CHECK(hexeq(frames[1], lens[1], "bdbd00830069001a0000006900000000000000000000000000000000000000000000"));
        }
    }
}

static void test_decode_0451(void)
{
    static uint8_t pay[64];
    char out[512];
    size_t n, tl;

    /* pascal-style text at pay[26..]: "about to adjust". */
    n = unhex("00090451000000000000000000000000000000000000000000000f61626f757420746f2061646a757374",
              pay);
    tl = ch_tllnub_decode_0451(pay, n, out, sizeof out);
    CHECK(tl == 15u);
    CHECK(memcmp(out, "about to adjust", 15) == 0);

    /* Fallback: printable run over pay[6..], non-printables -> space,
     * whitespace runs collapsed. */
    n = unhex("000a0451000041737365727420010266616c73657f20646f6e65", pay);
    tl = ch_tllnub_decode_0451(pay, n, out, sizeof out);
    CHECK(tl == 17u);
    CHECK(memcmp(out, "Assert false done", 17) == 0);

    /* Whitespace-only pascal string falls through to the fallback. */
    n = unhex("000b045100000000000000000000000000000000000000000000032020207461696c00776f7264",
              pay);
    tl = ch_tllnub_decode_0451(pay, n, out, sizeof out);
    CHECK(tl == 9u);
    CHECK(memcmp(out, "tail word", 9) == 0);

    /* Too short for either path: no text. */
    n = unhex("000c0451", pay);
    CHECK(ch_tllnub_decode_0451(pay, n, out, sizeof out) == 0u);
}

static void test_decode_044d_lengths(void)
{
    static uint8_t pay[16];
    uint32_t hdr = 0xDEADu, sub = 0xDEADu;
    uint16_t exc = 0xDEADu;

    memset(pay, 0, sizeof pay);
    CHECK(ch_tllnub_decode_044d(pay, 8u, &hdr, &exc, &sub) == 1);
    CHECK(ch_tllnub_decode_044d(pay, 12u, &hdr, &exc, &sub) == 3);
    CHECK(ch_tllnub_decode_044d(pay, 14u, &hdr, &exc, &sub) == 7);
    CHECK(ch_tllnub_decode_044d(pay, 4u, &hdr, &exc, &sub) == 0);
}

/* A marker and no other one for far longer than the buffer, in chunks of every size: feed() must stay
 * inside its buffer, and a whole frame afterwards is still found. */
static void test_parser_flood(void)
{
    enum { N = 65536 };
    static uint8_t flood[N + 1];
    static const uint8_t body[2] = { 'h', 'i' };
    static uint8_t frame[CH_TLLNUB_FRAME_CAP];
    ch_tllnub_parser *p = (ch_tllnub_parser *)malloc(sizeof *p);
    ch_tllnub_event ev[CH_TLLNUB_PARSE_SLOTS];
    size_t chunk, off, flen = 0;
    int inside = 1, found = 1;
    CHECK(p != NULL && ch_tllnub_encode(frame, sizeof frame, 7, 0x0451, body, sizeof body, &flen) == 0);
    memset(flood, 'A', sizeof flood);
    flood[0] = CH_TLLNUB_MARKER0;
    for (chunk = 1; chunk <= N + 1 && inside; chunk += chunk < 20000 ? 1 : 997) {
        ch_tllnub_parser_init(p);
        for (off = 0; off < sizeof flood && inside; off += chunk) {
            size_t n = sizeof flood - off < chunk ? sizeof flood - off : chunk;
            ch_tllnub_parser_feed(p, flood + off, n);
            inside = p->len <= sizeof p->buf;
        }
        if (inside && (chunk % 1000 == 1 || chunk > 16000)) {
            size_t got;
            ch_tllnub_parser_parse(p, ev, CH_TLLNUB_PARSE_SLOTS);
            ch_tllnub_parser_feed(p, frame, flen);
            got = ch_tllnub_parser_parse(p, ev, CH_TLLNUB_PARSE_SLOTS);
            found = found && got == 1 && ev[0].seq == 7;
        }
    }
    CHECK(inside);
    CHECK(found);
    free(p);
}

int main(void)
{
    test_parser_flood();
    test_cksum();
    test_encode();
    test_parser_real_frame();
    test_parser_split_feeds();
    test_parser_resync();
    test_parser_overflow();
    test_responder();
    test_decode_0451();
    test_decode_044d_lengths();

    if (failures == 0) {
        printf("test_tllnub: PASS\n");
    } else {
        printf("test_tllnub: %d failure(s)\n", failures);
    }
    return failures == 0 ? 0 : 1;
}