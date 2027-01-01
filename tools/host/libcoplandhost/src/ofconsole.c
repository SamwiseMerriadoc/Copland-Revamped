/*
 * ofconsole.c — libcoplandhost: Open Firmware console I/O (ADR-0009).
 * Ported from tests/b2s_stress_env/copland_stress_env.py; see ofconsole.h.
 *
 * Deviations: the console ring is bounded (64 KiB, see header); the harness's
 * per-sendall socket timeout becomes a per-chunk poll(POLLOUT) deadline.
 */
#include "coplandhost/ofconsole.h"

#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

static void sleep_us(long us)
{
    struct timespec ts;
    ts.tv_sec = us / 1000000L;
    ts.tv_nsec = (us % 1000000L) * 1000L;
    while (nanosleep(&ts, &ts) == -1 && errno == EINTR)
        ; /* restart after a signal; the play tool's handler only sets a flag */
}

int ch_ofconsole_send_paced(int fd, const void *data, size_t len, long delay_us,
                            double send_timeout_s)
{
    const uint8_t *p = (const uint8_t *)data;
    size_t left = len;
    int timeout_ms = (int)(send_timeout_s * 1000.0);
    if (timeout_ms <= 0)
        timeout_ms = 1;

    while (left > 0) {
        size_t chunk = left > 8u ? 8u : left;
        struct pollfd pfd;
        int pr;
        ssize_t w;
        pfd.fd = fd;
        pfd.events = POLLOUT;
        pfd.revents = 0;
        for (;;) {
            pr = poll(&pfd, 1, timeout_ms);
            if (pr >= 0)
                break;
            if (errno == EINTR)
                continue;
            return -2;
        }
        if (pr == 0)
            return -1; /* chunk blocked > timeout: harness records 0xFFFE */
        w = write(fd, p, chunk);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -2;
        }
        p += (size_t)w;
        left -= (size_t)w;
        if (delay_us > 0)
            sleep_us(delay_us);
    }
    return 0;
}

void ch_console_ring_init(ch_console_ring *r)
{
    r->len = 0;
}

void ch_console_ring_push(ch_console_ring *r, const uint8_t *d, size_t n)
{
    if (n >= CH_CONSOLE_RING_CAP) {
        d += n - CH_CONSOLE_RING_CAP;
        n = CH_CONSOLE_RING_CAP;
    }
    if (r->len + n > CH_CONSOLE_RING_CAP) {
        size_t keep = CH_CONSOLE_RING_CAP - n;
        memmove(r->buf, r->buf + r->len - keep, keep);
        r->len = keep;
    }
    memcpy(r->buf + r->len, d, n);
    r->len += n;
}

size_t ch_console_ring_find_from(const ch_console_ring *r, const char *pat, size_t start)
{
    size_t pl = strlen(pat), i;
    if (pl == 0)
        return (size_t)-1;
    if (start > r->len)
        start = r->len;
    for (i = start; i + pl <= r->len; i++) {
        if (memcmp(r->buf + i, pat, pl) == 0)
            return i;
    }
    return (size_t)-1;
}

size_t ch_console_ring_find(const ch_console_ring *r, const char *pat)
{
    return ch_console_ring_find_from(r, pat, 0);
}

static double mono_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1000000000.0;
}

void ch_console_begin_phase(ch_console_ctx *ctx)
{
    ctx->phase_start = ctx->ring->len;
}

enum ch_drain_result ch_console_drain(ch_console_ctx *ctx, double sec,
                                      const char *stop_pat, int want_llnub)
{
    double t0 = mono_s();
    uint8_t tmp[4096];
    for (;;) {
        struct timeval tv;
        fd_set rf;
        int r;
        ssize_t n;
        size_t room;
        char msg[160];
        if (ctx->stop && *ctx->stop)
            return CH_DRAIN_SIGNAL;
        if (mono_s() - t0 >= sec)
            return CH_DRAIN_TIMEOUT;
        FD_ZERO(&rf);
        FD_SET(ctx->fd, &rf);
        tv.tv_sec = 0;
        tv.tv_usec = 50000;
        r = select(ctx->fd + 1, &rf, NULL, NULL, &tv);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            if (ctx->on_error) {
                snprintf(msg, sizeof msg, "select error: %s", strerror(errno));
                ctx->on_error(ctx->error_user, msg);
            }
            return CH_DRAIN_ERR;
        }
        if (r == 0)
            continue;
        n = recv(ctx->fd, tmp, sizeof tmp, 0);
        if (n == 0)
            return CH_DRAIN_EOF; /* the emulator closed the serial socket */
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;
            if (ctx->on_error) {
                snprintf(msg, sizeof msg, "recv error: %s", strerror(errno));
                ctx->on_error(ctx->error_user, msg);
            }
            return CH_DRAIN_ERR;
        }
        /* a full ring discards its oldest bytes: the phase start moves with them */
        room = CH_CONSOLE_RING_CAP - ctx->ring->len;
        if ((size_t)n > room) {
            size_t gone = (size_t)n - room;
            ctx->phase_start = ctx->phase_start > gone ? ctx->phase_start - gone : 0;
        }
        ch_console_ring_push(ctx->ring, tmp, (size_t)n);
        if (want_llnub && ctx->on_llnub != NULL) {
            if (ctx->on_llnub(ctx->llnub_user, tmp, (size_t)n) < 0)
                return CH_DRAIN_ERR; /* fatal serial state (g_eof parity) */
        }
        if (stop_pat &&
            ch_console_ring_find_from(ctx->ring, stop_pat, ctx->phase_start) != (size_t)-1)
            return CH_DRAIN_FOUND;
    }
}

enum ch_of_prompt_result ch_console_wait_prompt(ch_console_ctx *ctx, double sec,
                                                const char *stop_pat)
{
    switch (ch_console_drain(ctx, sec, stop_pat, 0)) {
    case CH_DRAIN_FOUND:
        return CH_OF_PROMPT_FOUND;
    case CH_DRAIN_SIGNAL:
        return CH_OF_PROMPT_SIGNAL;
    case CH_DRAIN_EOF:
        return CH_OF_PROMPT_EOF;
    case CH_DRAIN_ERR:
        return CH_OF_PROMPT_ERR;
    case CH_DRAIN_TIMEOUT:
        break;
    }
    return CH_OF_PROMPT_TIMEOUT;
}