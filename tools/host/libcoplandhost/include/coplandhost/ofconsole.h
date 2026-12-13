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

#ifdef __cplusplus
}
#endif
#endif