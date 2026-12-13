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
#include <string.h>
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