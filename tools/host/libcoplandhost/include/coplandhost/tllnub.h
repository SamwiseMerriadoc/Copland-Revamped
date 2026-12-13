/*
 * tllnub.h — libcoplandhost: PowerMac TLLNub wire protocol (ADR-0009).
 *
 * Host C99 port of the LLNub frame handling in
 * tests/b2s_stress_env/copland_stress_env.py (frozen reference; see the
 * port notes in src/tllnub.c). Implements:
 *
 *   - the frame layout  BD BD | hck | dck | dlen | payload  with 0xBD
 *     byte-stuffed as BD 9D (the leading BD BD marker is never stuffed),
 *   - the two-byte big-endian additive checksums (dck over the payload,
 *     hck = dck + payload length),
 *   - a streaming parser that tolerates arbitrary split feeds, garbage
 *     before the first marker, and resync on a stray BD BD inside a
 *     stuffed stream,
 *   - the responder policies used by the B2-S harness and by play mode:
 *     ACK exactly once per guest (seq, type); 0x0451 (PrintfMsg) and
 *     0x044d (TaskHalted) get an ACK plus a Continue (op 105) with the
 *     run / propagate body; every other type gets an ACK only.
 *
 * Deliberate, documented deviations from the Python reference live in
 * src/tllnub.c (bounded parser buffer, malformed-frame resync).
 */
#ifndef COPLANDHOST_TLLNUB_H
#define COPLANDHOST_TLLNUB_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Wire constants. */
#define CH_TLLNUB_MARKER0 0xBDu /* frame marker byte 0 (and escape byte) */
#define CH_TLLNUB_MARKER1 0xBDu /* frame marker byte 1 */
#define CH_TLLNUB_ESCAPE 0x9Du /* byte stuffed after every wire 0xBD */

/* Type numbers used on the wire. */
#define CH_TLLNUB_TYPE_CONTINUE 105u /* Continue op sent to the guest */
#define CH_TLLNUB_TYPE_REPLY_DECLINE 0x0000u /* harness "decline" reply type */
#define CH_TLLNUB_TYPE_REPLY_ACK 0x0002u
#define CH_TLLNUB_TYPE_REPLY_NAK 0x0001u

/* Notification types the responder recognises (harness names dict). */
#define CH_TLLNUB_NOTE_CONNECT_TO_HOST 0x03E8u
#define CH_TLLNUB_NOTE_TASK_HALTED 0x044Du
#define CH_TLLNUB_NOTE_PRINTF_MSG 0x0451u

/* Largest payload a single frame may carry (the wire dlen is a u16; the
 * harness never sees payloads near this and play mode only ever receives
 * PrintfMsg/TaskHalted frames, but the bound keeps buffers sane). */
#define CH_TLLNUB_MAX_PAYLOAD 4096u

/* Largest encoded frame the encoder can emit: marker + 2*(6 + payload). */
#define CH_TLLNUB_FRAME_CAP (2u + 2u * (6u + CH_TLLNUB_MAX_PAYLOAD))

/* Payload slots a single parse() call can hand out (maxev must not exceed
 * this; leftover frames stay in buf for the next call). */
#define CH_TLLNUB_PARSE_SLOTS 8u

/* Parser state. The wire buffer is never destroyed mid-frame: frames are
 * unescaped into a scratch area and their payloads copied into slots, so a
 * split feed that ends mid-frame simply keeps the wire bytes for the next
 * feed. ch_tllnub_parser is ~48 KiB; declare it static (do not put it on
 * the stack in a hot path). Init before the first feed. */
typedef struct {
    uint8_t buf[16384u]; /* unconsumed wire bytes (see src/tllnub.c) */
    size_t len;
    uint8_t arena[CH_TLLNUB_PARSE_SLOTS][CH_TLLNUB_MAX_PAYLOAD];
    uint64_t overflows; /* bytes dropped for exceeding cap without a frame */
} ch_tllnub_parser;

/* One decoded inbound frame. pay points into the parser's arena and is
 * valid only until the next ch_tllnub_parser_parse() call (a feed() is
 * safe to interleave). */
typedef struct {
    uint16_t seq;    /* pay[0..2], big-endian */
    uint16_t ptype;  /* pay[2..4], big-endian */
    const uint8_t *pay;
    size_t pay_len; /* == wire dlen (>= 4) */
} ch_tllnub_event;

void ch_tllnub_parser_init(ch_tllnub_parser *p);
/* Append wire bytes (any split; may contain garbage between frames). */
void ch_tllnub_parser_feed(ch_tllnub_parser *p, const uint8_t *data, size_t n);
/* Decode whole frames from buf into ev[0..maxev) (maxev <=
 * CH_TLLNUB_PARSE_SLOTS). Returns the event count. Frames whose payload is
 * not yet complete stay buffered for the next call. */
size_t ch_tllnub_parser_parse(ch_tllnub_parser *p, ch_tllnub_event *ev, size_t maxev);

/* Big-endian additive checksum over n bytes (odd n padded with a zero
 * byte), wrapped mod 0x10000 — Python _llnub_cksum. */
uint16_t ch_tllnub_cksum(const uint8_t *d, size_t n);

/* Encode one outbound frame: bdbd + stuffed(hck, dck, dlen, seq, ptype,
 * body). Writes at most CH_TLLNUB_FRAME_CAP bytes. Returns 0 and sets
 * *out_len on success, -1 if out_cap is too small (nothing written). */
int ch_tllnub_encode(uint8_t *out, size_t out_cap, uint16_t seq, uint16_t ptype,
                     const uint8_t *body, size_t body_len, size_t *out_len);

/* Responder state: remembers the last (seq, ptype) so a retransmitted
 * notification is answered once (DoNubTransaction re-sends un-ACKed
 * notifications; a second reply poisons the next transaction, -27130).
 * Rules verified against the harness 2026-11-30: ACK + Continue each guest
 * seq exactly once. */
typedef struct {
    int have_last;
    uint16_t last_seq;
    uint16_t last_type;
} ch_tllnub_responder;

/* Responder flags. */
#define CH_TLLNUB_RESP_DEFAULT 0u     /* 0x044d -> ACK + Continue(propagate) */
#define CH_TLLNUB_RESP_DECLINE 1u     /* 0x044d -> single seq-matched type-0 decline */

/* Build the reply frames for one inbound notification. Returns the number
 * of frames written (0 when the notification is a duplicate of the last
 * one and must not be answered again). Each frame is at most
 * CH_TLLNUB_FRAME_CAP bytes; out must hold max_frames of them. */
size_t ch_tllnub_responder_reply(ch_tllnub_responder *r, uint16_t seq, uint16_t ptype,
                                 unsigned flags, uint8_t (*out)[CH_TLLNUB_FRAME_CAP],
                                 size_t max_frames, size_t *out_lens);

/* Type-name table for logging (harness dict; NULL for unknown types). */
const char *ch_tllnub_type_name(uint16_t ptype);

/* PrintfMsg (0x0451) text extraction, faithful to decode_0451_message:
 * the pascal-style length-prefixed string at pay[26..] when it looks
 * valid, else the printable-run fallback over pay[6..]. Writes NUL-terminated
 * latin1 text into out (out_cap bytes); returns the length written, 0 when
 * there is no text. */
size_t ch_tllnub_decode_0451(const uint8_t *pay, size_t pay_len, char *out, size_t out_cap);

/* TaskHalted (0x044d) exception fields, faithful to decode_044d_exception.
 * hdr_word0 = pay[4..8], exc_vector = pay[8..10] (u16), sub_code = pay[10..14]
 * (u32). Returns a bitmask of the fields decoded (1/2/4); 0 when the payload
 * is too short for any of them. (Deviation: Python decodes all-or-raises.) */
int ch_tllnub_decode_044d(const uint8_t *pay, size_t pay_len, uint32_t *hdr_word0,
                          uint16_t *exc_vector, uint32_t *sub_code);

#ifdef __cplusplus
}
#endif
#endif