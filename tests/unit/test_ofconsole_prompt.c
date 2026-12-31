/*
 * test_ofconsole_prompt.c — libcoplandhost: the Open Firmware prompt-wait
 * contract (2026-12-13, Claude review of b9a4989).
 *
 * The play tool's wait_of_prompt once returned drain_sec's result unchanged
 * while its callers read the opposite contract (drain: 1 = found / 0 =
 * timeout; callers: 0 = ok / 1 = timeout). One pass-through produced both
 * observed failures: a detected prompt treated as a timeout (bogus FATAL),
 * and a timeout treated as a prompt (boot words typed blind into a silent
 * Open Firmware, 53 SERIAL_SEND_TIMEOUTs as the socket buffer filled).
 *
 * These socketpair stubs pin the contract without an emulator:
 *   - peer writes "0 > " after a delay  -> CH_OF_PROMPT_FOUND
 *   - peer never writes                -> CH_OF_PROMPT_TIMEOUT
 *   - stop flag already raised         -> CH_OF_PROMPT_SIGNAL
 *   - peer closes the socket           -> CH_OF_PROMPT_EOF
 *
 * and the phase boundary (ch_console_begin_phase):
 *   - a prompt from an earlier phase does not end a later drain
 *   - the same holds, and a new prompt is still found, when the ring is full
 *     and discards old bytes
 *
 * Checked against the pre-fix mapping: a scratch copy of ofconsole.c whose
 * ch_console_wait_prompt passes the drain result through unchanged (the
 * original bug shape) fails the FOUND assertion here (build/scratch_ofprompt/,
 * gitignored; verification recorded in the development log).
 *
 * Checks use need(), not assert(): the Release build defines NDEBUG, where
 * assert() would vanish and leave results "set but not used" under -Werror.
 */
#include "coplandhost/ofconsole.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static ch_console_ring g_ring;

static void need(int cond, const char *what)
{
    if (!cond) {
        fprintf(stderr, "test_ofconsole_prompt: FAIL: %s\n", what);
        exit(1);
    }
}

static void noop_error(void *user, const char *msg)
{
    (void)user;
    (void)msg;
}

static ch_console_ctx make_ctx(int fd, const volatile sig_atomic_t *stop)
{
    ch_console_ctx c;
    memset(&c, 0, sizeof c);
    c.fd = fd;
    c.ring = &g_ring;
    c.phase_start = 0;
    c.stop = stop;
    c.on_error = noop_error;
    return c;
}

static void send_text(int fd, const char *msg)
{
    need(write(fd, msg, strlen(msg)) == (ssize_t)strlen(msg), "write to socketpair");
}

static void wait_child(pid_t pid)
{
    int st = 0;
    while (waitpid(pid, &st, 0) == -1)
        ; /* EINTR: keep waiting */
    need(WIFEXITED(st) && WEXITSTATUS(st) == 0, "child exited cleanly");
}

int main(void)
{
    int sv[2] = { -1, -1 };
    volatile sig_atomic_t stop = 0;
    pid_t pid;
    enum ch_of_prompt_result rc;

    /* 1. prompt seen after a delay: FOUND, and the ring holds the bytes. */
    need(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0, "socketpair");
    ch_console_ring_init(&g_ring);
    pid = fork();
    need(pid >= 0, "fork");
    if (pid == 0) {
        const char *msg = "Mac OS 7.5.5 boot\r\n0 > ";
        usleep(150000);
        if (write(sv[1], msg, strlen(msg)) != (ssize_t)strlen(msg))
            _exit(1);
        _exit(0);
    }
    close(sv[1]); /* parent's write end closed: child's close ends EOF later */
    {
        ch_console_ctx c = make_ctx(sv[0], &stop);
        rc = ch_console_wait_prompt(&c, 5.0, "0 > ");
    }
    need(rc == CH_OF_PROMPT_FOUND, "delayed prompt -> FOUND");
    need(ch_console_ring_find(&g_ring, "0 > ") != (size_t)-1, "ring holds prompt");
    wait_child(pid);
    close(sv[0]);

    /* 2. peer stays open but never writes: TIMEOUT, and the window really
     * elapsed. (Closing the peer end would make recv() return EOF instead.) */
    need(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0, "socketpair");
    ch_console_ring_init(&g_ring);
    {
        ch_console_ctx c = make_ctx(sv[0], &stop);
        struct timespec ts0, ts1;
        double elapsed;
        need(clock_gettime(CLOCK_MONOTONIC, &ts0) == 0, "clock_gettime");
        rc = ch_console_wait_prompt(&c, 0.4, "0 > ");
        need(clock_gettime(CLOCK_MONOTONIC, &ts1) == 0, "clock_gettime");
        /* wall clock, not clock(): the wait spends its time in select() */
        elapsed = ((double)ts1.tv_sec - (double)ts0.tv_sec) +
                  ((double)ts1.tv_nsec - (double)ts0.tv_nsec) / 1e9;
        need(elapsed >= 0.35, "timeout window really elapsed");
    }
    need(rc == CH_OF_PROMPT_TIMEOUT, "silent peer -> TIMEOUT");
    close(sv[0]);
    close(sv[1]);

    /* 3. stop flag raised before the call: SIGNAL, immediately. */
    need(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0, "socketpair");
    ch_console_ring_init(&g_ring);
    close(sv[1]);
    stop = 1;
    {
        ch_console_ctx c = make_ctx(sv[0], &stop);
        rc = ch_console_wait_prompt(&c, 5.0, "0 > ");
    }
    need(rc == CH_OF_PROMPT_SIGNAL, "stop flag -> SIGNAL");
    stop = 0;
    close(sv[0]);

    /* 4. peer closes the socket: EOF. */
    need(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0, "socketpair");
    ch_console_ring_init(&g_ring);
    pid = fork();
    need(pid >= 0, "fork");
    if (pid == 0) {
        close(sv[1]);
        _exit(0);
    }
    close(sv[1]);
    {
        ch_console_ctx c = make_ctx(sv[0], &stop);
        rc = ch_console_wait_prompt(&c, 5.0, "0 > ");
    }
    need(rc == CH_OF_PROMPT_EOF, "peer closed -> EOF");
    wait_child(pid);
    close(sv[0]);

    /* 5. a prompt from an earlier phase must not end a later drain. */
    need(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0, "socketpair");
    ch_console_ring_init(&g_ring);
    {
        ch_console_ctx c = make_ctx(sv[0], &stop);
        send_text(sv[1], "ok\r\n0 > ");
        need(ch_console_drain(&c, 2.0, "0 > ", 0) == CH_DRAIN_FOUND, "first prompt -> FOUND");
        ch_console_begin_phase(&c);
        send_text(sv[1], "dev /packages ");
        need(ch_console_drain(&c, 0.2, "0 > ", 0) == CH_DRAIN_TIMEOUT,
             "earlier prompt does not end a new phase");
        send_text(sv[1], "ok\r\n0 > ");
        need(ch_console_drain(&c, 2.0, "0 > ", 0) == CH_DRAIN_FOUND, "new prompt -> FOUND");
    }
    close(sv[0]);
    close(sv[1]);

    /* 6. the same with a full ring: every new byte discards an old one, so the
     * phase start has to move down with the bytes it points at. */
    need(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0, "socketpair");
    ch_console_ring_init(&g_ring);
    {
        ch_console_ctx c = make_ctx(sv[0], &stop);
        static uint8_t fill[CH_CONSOLE_RING_CAP];
        memset(fill, 'x', sizeof fill);
        memcpy(fill + sizeof fill - 4, "0 > ", 4);
        ch_console_ring_push(&g_ring, fill, sizeof fill);
        ch_console_begin_phase(&c);
        send_text(sv[1], "words ");
        need(ch_console_drain(&c, 0.2, "0 > ", 0) == CH_DRAIN_TIMEOUT,
             "full ring: earlier prompt does not end a new phase");
        send_text(sv[1], "ok\r\n0 > ");
        need(ch_console_drain(&c, 2.0, "0 > ", 0) == CH_DRAIN_FOUND,
             "full ring: new prompt -> FOUND");
    }
    close(sv[0]);
    close(sv[1]);

    printf("test_ofconsole_prompt: PASS\n");
    return 0;
}