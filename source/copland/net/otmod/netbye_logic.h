/* netbye_logic.h - the send/finish state machine of the TEST program "NetBye" (net54, 2026-12-26). Pure C99, no I/O, no OS call: netbye.c (the guest program)
 * and tests/unit/test_netbye_host.c include it. TEST PROGRAM ONLY: never shipped, never installed by a goldenpatch operation.
 *
 * What NetBye proves: a program that is asked to quit while it is still sending data to the network does NOT leave at once; it finishes the stream, waits until the peer
 * (tcp_partner --mode echo) has given every byte back (the application-level acknowledgment), says so, and only then leaves. The Shut Down Helper asks the TCP/IP Holder
 * LAST, so the network is still there for that.
 *
 * Rules (each one has a host test):
 *   - before the quit event: one piece (NB_CHUNK bytes, the last one shorter) is offered every NB_DELAY_TICKS ticks;
 *   - after the quit event: NO delay, the rest of the stream is offered at once, piece after piece;
 *   - the quit event is remembered with the number of bytes sent at that moment (mid-stream = 0 < sent < total);
 *   - echoed bytes are compared with the pattern byte by byte; a wrong byte, or more bytes than were sent, makes the result BAD;
 *   - the stream is COMPLETE only when every byte was sent AND every byte came back correct. */
#ifndef NETBYE_LOGIC_H
#define NETBYE_LOGIC_H

#include <stddef.h>
#include <stdint.h>

#ifndef NB_TOTAL
#define NB_TOTAL 393216u     /* 384 KB; at 1 KB per 25 ticks (0.42 s) the unhurried stream lasts about 160 s, far longer than the menu walk of a Shut Down */
#endif
#ifndef NB_CHUNK
#define NB_CHUNK 1024u
#endif
#ifndef NB_DELAY_TICKS
#define NB_DELAY_TICKS 25u
#endif

enum { NB_SENDING = 0, NB_DRAINING = 1, NB_COMPLETE = 2, NB_BAD = 3 };

typedef struct {
    uint32_t total, chunk, delay;
    uint32_t sent, echoed, bad;
    uint32_t last_send;
    int has_last;
    int quit;
    uint32_t quit_sent;      /* bytes sent when the quit event was noticed */
} NbState;

/* byte i of the stream */
static inline uint8_t nb_byte(uint32_t i) { return (uint8_t)(((i * 131u + 77u) ^ (i >> 5) ^ (i >> 13)) & 0xFFu); }

static inline void nb_init(NbState *s, uint32_t total, uint32_t chunk, uint32_t delay)
{
    s->total = total; s->chunk = chunk; s->delay = delay;
    s->sent = s->echoed = s->bad = 0; s->last_send = 0; s->has_last = 0; s->quit = 0; s->quit_sent = 0;
}

/* how many bytes to offer to the network now (0 = nothing yet / nothing left) */
static inline uint32_t nb_next(const NbState *s, uint32_t now)
{
    uint32_t n;
    if (s->sent >= s->total)
        return 0;
    if (!s->quit && s->has_last && (uint32_t)(now - s->last_send) < s->delay)
        return 0;
    n = s->total - s->sent;
    return n > s->chunk ? s->chunk : n;
}

/* the network took n bytes (n may be less than offered) */
static inline void nb_sent(NbState *s, uint32_t n, uint32_t now)
{
    s->sent += n;
    if (s->sent > s->total)
        s->sent = s->total;
    s->last_send = now;
    s->has_last = 1;
}

static inline void nb_quit(NbState *s)
{
    if (!s->quit) {
        s->quit = 1;
        s->quit_sent = s->sent;
    }
}

/* n bytes came back from the peer */
static inline void nb_echo(NbState *s, const uint8_t *p, uint32_t n)
{
    uint32_t k;
    for (k = 0; k < n; k++) {
        if (s->echoed >= s->sent || p[k] != nb_byte(s->echoed))
            s->bad++;
        s->echoed++;
    }
}

static inline int nb_phase(const NbState *s)
{
    if (s->bad)
        return NB_BAD;
    if (s->sent < s->total)
        return NB_SENDING;
    return s->echoed < s->total ? NB_DRAINING : NB_COMPLETE;
}

/* the quit event came while the stream was still going */
static inline int nb_mid_stream(const NbState *s) { return s->quit && s->quit_sent > 0 && s->quit_sent < s->total; }

#endif
