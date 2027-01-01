/*
 * nubinspect.h — libcoplandhost: read a halted task's registers, memory and symbols over the Low-Level Nub
 * (ADR-0009 Phase 4, `cstd` slice 5). Port of tests/b2s_stress_env/llnub_inspect.py and of the part of
 * _capture_assert_context() that cstd's --capture-halts-after, --capture-assert-context and --capture-reads use. The protocol
 * facts are in that file. Pure logic: the caller supplies the serial line.
 */
#ifndef COPLANDHOST_NUBINSPECT_H
#define COPLANDHOST_NUBINSPECT_H

#include <coplandhost/buf.h>

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    /* Sends one request frame (sequence number, operation, body). */
    void (*send)(void *user, uint16_t seq, uint16_t op, const uint8_t *body, size_t n);
    /* The next frame the guest sent within the request's time limit: 1 with *pay (valid until the next
     * call) and *n; 0 when the time is up or the line closed. */
    int (*recv)(void *user, const uint8_t **pay, size_t *n);
    void *user;
} ch_nub_io;

typedef struct {
    uint32_t addr, len;
} ch_nub_read;

/* Appends to out, as one JSON object, the context behind the halt whose notification payload is pay:
 * registers, back chain with symbols, the extra reads, and the log of the requests made. */
void ch_nub_capture(const ch_nub_io *io, const uint8_t *pay, size_t pay_len, const ch_nub_read *reads,
                    size_t nreads, ch_buf *out);

#ifdef __cplusplus
}
#endif

#endif /* COPLANDHOST_NUBINSPECT_H */
