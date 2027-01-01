/*
 * ofconsole.h — libcoplandhost: Open Firmware console I/O on the emulated
 * serial line (ADR-0009).
 *
 * Host C99 port of the console-side handling in
 * tests/b2s_stress_env/copland_stress_env.py (frozen reference):
 *
 *   send_bytes()               -> ch_ofconsole_send_paced
 *   drain() prompt detection   -> ch_console_ring + ch_console_ring_find_from
 *
 * The serial line carries both OF console text and TLLNub frames; the ring
 * here is for prompt/stop-pattern detection only — TLLNub decoding gets its
 * own copy of the bytes via ch_tllnub_parser_feed().
 */
#ifndef COPLANDHOST_OFCONSOLE_H
#define COPLANDHOST_OFCONSOLE_H

#include <signal.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Paced send, faithful to the harness send_bytes(): write in 8-byte chunks,
 * sleeping delay_us after each chunk (the harness sleeps after every chunk,
 * including the last; delay_us = 0 disables the sleep). Each chunk gets
 * send_timeout_s seconds to become writable (the harness sets a 5.0 s socket
 * timeout per sendall). Returns 0 on success, -1 on a chunk timeout (the
 * caller records the harness's 0xFFFE SERIAL_SEND_TIMEOUT event instead of
 * crashing), -2 on a write error. */
int ch_ofconsole_send_paced(int fd, const void *data, size_t len, long delay_us,
                            double send_timeout_s);

/* Console ring: keeps the most recent CH_CONSOLE_RING_CAP bytes of console
 * traffic. Deviation from the harness (whose console buffer is unbounded):
 * 64 KiB of slack — the stop patterns are a few bytes. */
#define CH_CONSOLE_RING_CAP 65536u
typedef struct {
    uint8_t buf[CH_CONSOLE_RING_CAP];
    size_t len;
} ch_console_ring;

void ch_console_ring_init(ch_console_ring *r);
void ch_console_ring_push(ch_console_ring *r, const uint8_t *d, size_t n);
/* Substring search over the whole ring. Returns the offset or (size_t)-1. */
size_t ch_console_ring_find(const ch_console_ring *r, const char *pat);
/* Same, searching only from offset 'start' (the harness checks stop patterns
 * against the bytes received during the current phase only). */
size_t ch_console_ring_find_from(const ch_console_ring *r, const char *pat, size_t start);

/* Named drain results (2026-12-13, review of b9a4989). The play tool's OF
 * prompt bug was a return-contract inversion: drain_sec returned 1 = found /
 * 0 = timeout while its callers read 0 = ok / 1 = timeout, and one pass-through
 * produced both observed failures (prompt seen treated as timeout; timeout
 * treated as prompt). Raw 0/1 with opposite meanings in neighbouring functions
 * is how this happens: compare by name everywhere, and never return a drain
 * result from a wrapper without mapping it. */
enum ch_drain_result {
    CH_DRAIN_TIMEOUT = 0, /* window expired: stop pattern not seen */
    CH_DRAIN_FOUND = 1,   /* stop pattern seen in this phase's bytes */
    CH_DRAIN_SIGNAL = 2,  /* stop flag raised (Ctrl-C / SIGTERM) */
    CH_DRAIN_EOF = -1,    /* peer closed the serial socket */
    CH_DRAIN_ERR = -2     /* select/recv failed fatally */
};

/* Open Firmware prompt-wait results. The boot sequences read this contract:
 * CH_OF_PROMPT_FOUND (0) = prompt seen, CH_OF_PROMPT_TIMEOUT (1) = window
 * expired, CH_OF_PROMPT_SIGNAL (2) = stop requested, negative = fatal. */
enum ch_of_prompt_result {
    CH_OF_PROMPT_FOUND = 0,
    CH_OF_PROMPT_TIMEOUT = 1,
    CH_OF_PROMPT_SIGNAL = 2,
    CH_OF_PROMPT_EOF = -1,
    CH_OF_PROMPT_ERR = -2
};

/* Console drain context: everything the play tool's drain() read from its
 * globals, as an explicit struct, so the drain/prompt logic can be unit-tested
 * against a socketpair without an emulator (tests/unit/test_ofconsole_prompt.c). */
typedef struct {
    int fd;                                 /* serial socket */
    ch_console_ring *ring;                 /* console ring for prompt detection */
    size_t phase_start;                    /* ring offset where the phase began;
                                     set by ch_console_begin_phase(), moved down by
                                     ch_console_drain() when a full ring discards */
    const volatile sig_atomic_t *stop;     /* non-zero = stop requested */
    int (*on_llnub)(void *user, const uint8_t *data, size_t n); /* TLLNub feed
                                     when want_llnub; 0 = ok, negative = fatal */
    void (*on_error)(void *user, const char *msg); /* diagnostic hook, may be NULL */
    void *llnub_user, *error_user;          /* handed to the two hooks */
} ch_console_ctx;

/* Start a new phase: sets ctx->phase_start to the ring's current length, so
 * stop patterns match only bytes that arrive afterwards. */
void ch_console_begin_phase(ch_console_ctx *ctx);

/* Read for up to sec seconds (select 0.05 loops, recv 4096, like the harness
 * drain()). Pushes every byte into ctx->ring; feeds ctx->on_llnub when
 * want_llnub. stop_pat is matched against bytes received since ctx->phase_start
 * only. */
enum ch_drain_result ch_console_drain(ch_console_ctx *ctx, double sec,
                                      const char *stop_pat, int want_llnub);

/* The wait_of_prompt port: drains sec seconds for stop_pat (the harness's
 * drain(12.0, "0 > ")) and maps CH_DRAIN_* to CH_OF_PROMPT_* by name. Does
 * not touch ctx->phase_start; the caller calls ch_console_begin_phase() at
 * phase boundaries. */
enum ch_of_prompt_result ch_console_wait_prompt(ch_console_ctx *ctx, double sec,
                                                const char *stop_pat);

#ifdef __cplusplus
}
#endif
#endif