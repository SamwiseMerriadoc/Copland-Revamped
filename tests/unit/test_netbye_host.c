/* test_netbye_host.c - the send/finish state machine of the TEST program NetBye (source/copland/net/otmod/netbye_logic.h) on the host (net54, 2026-12-26).
 * What is covered: the pattern, the pacing before the quit event, NO delay after it, partial sends, mid-stream detection, the echo check (wrong byte, extra byte),
 * the phases SENDING -> DRAINING -> COMPLETE, a short last piece, a tick counter that wraps, and whole simulated runs with a lagging peer and the quit event at
 * every sixth point of the stream (the stream is complete after each of them). Asset-free. */
#include <stdio.h>
#include <string.h>

#include "../../source/copland/net/otmod/netbye_logic.h"

static int gChecks, gFailed;
#define CHECK(c) do { gChecks++; if (!(c)) { gFailed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void feed_echo(NbState *s, uint32_t upto)       /* the peer gives bytes back up to `upto` (never more than were sent) */
{
    uint8_t buf[256];
    while (s->echoed < upto && s->echoed < s->sent) {
        uint32_t n = upto - s->echoed, i;
        if (n > sizeof buf) n = sizeof buf;
        if (n > s->sent - s->echoed) n = s->sent - s->echoed;
        for (i = 0; i < n; i++) buf[i] = nb_byte(s->echoed + i);
        nb_echo(s, buf, n);
    }
}

static void test_pattern(void)
{
    uint32_t i, same = 0;
    CHECK(nb_byte(0) == nb_byte(0));
    for (i = 1; i < 4096; i++) if (nb_byte(i) == nb_byte(i - 1)) same++;
    CHECK(same < 64);                                   /* not a constant or a ramp that repeats its neighbour */
    CHECK(nb_byte(1000) != nb_byte(1001) || nb_byte(1001) != nb_byte(1002));
}

static void test_pacing(void)
{
    NbState s;
    nb_init(&s, 10000, 1024, 25);
    CHECK(nb_phase(&s) == NB_SENDING);
    CHECK(nb_next(&s, 100) == 1024);                    /* the first piece goes at once */
    nb_sent(&s, 1024, 100);
    CHECK(nb_next(&s, 100) == 0);                       /* delay not over */
    CHECK(nb_next(&s, 124) == 0);
    CHECK(nb_next(&s, 125) == 1024);                    /* exactly the delay later */
    nb_sent(&s, 1024, 125);
    CHECK(s.sent == 2048);
}

static void test_wrap(void)
{
    NbState s;
    nb_init(&s, 5000, 1000, 25);
    nb_sent(&s, 1000, 0xFFFFFFF0u);
    CHECK(nb_next(&s, 0xFFFFFFFFu) == 0);               /* 15 ticks later */
    CHECK(nb_next(&s, 8) == 0);                         /* 24 ticks later, across the wrap */
    CHECK(nb_next(&s, 9) == 1000);                      /* 25 ticks later */
}

static void test_partial_and_last_piece(void)
{
    NbState s;
    nb_init(&s, 2500, 1024, 10);
    nb_sent(&s, 300, 0);                                 /* the network took only 300 of 1024 */
    CHECK(s.sent == 300);
    nb_quit(&s);
    CHECK(nb_next(&s, 0) == 1024);
    nb_sent(&s, 1024, 0); nb_sent(&s, 1024, 0);
    CHECK(s.sent == 2348);
    CHECK(nb_next(&s, 0) == 152);                        /* the last piece is shorter */
    nb_sent(&s, 152, 0);
    CHECK(s.sent == 2500 && nb_next(&s, 0) == 0);
    nb_sent(&s, 99, 0);
    CHECK(s.sent == 2500);                               /* never beyond the total */
}

static void test_quit(void)
{
    NbState s;
    nb_init(&s, 8192, 1024, 25);
    nb_sent(&s, 1024, 1000);
    nb_sent(&s, 1024, 1025);
    CHECK(!nb_mid_stream(&s));
    CHECK(nb_next(&s, 1026) == 0);                       /* paced */
    nb_quit(&s);
    CHECK(s.quit && s.quit_sent == 2048);
    CHECK(nb_mid_stream(&s));
    CHECK(nb_next(&s, 1026) == 1024);                    /* NO delay after the quit event */
    nb_sent(&s, 1024, 1026);
    CHECK(nb_next(&s, 1026) == 1024);
    nb_quit(&s);                                         /* a second notice does not move the record */
    CHECK(s.quit_sent == 2048);
}

static void test_mid_stream_edges(void)
{
    NbState s;
    nb_init(&s, 4096, 1024, 25);
    nb_quit(&s);
    CHECK(s.quit && s.quit_sent == 0 && !nb_mid_stream(&s));    /* before the first byte: not mid-stream */
    nb_init(&s, 2048, 1024, 25);
    nb_sent(&s, 1024, 0); nb_sent(&s, 1024, 0);
    nb_quit(&s);
    CHECK(s.quit_sent == 2048 && !nb_mid_stream(&s));            /* everything already sent: not mid-stream */
}

static void test_echo(void)
{
    NbState s;
    uint8_t good[100], bad[100];
    uint32_t i;
    nb_init(&s, 300, 100, 1);
    nb_sent(&s, 100, 0);
    for (i = 0; i < 100; i++) { good[i] = nb_byte(i); bad[i] = nb_byte(i); }
    nb_echo(&s, good, 100);
    CHECK(s.echoed == 100 && s.bad == 0 && nb_phase(&s) == NB_SENDING);
    nb_sent(&s, 200, 5);
    CHECK(nb_phase(&s) == NB_DRAINING);                  /* all sent, 100 of 300 back */
    feed_echo(&s, 299);
    CHECK(nb_phase(&s) == NB_DRAINING && s.echoed == 299);
    feed_echo(&s, 300);
    CHECK(nb_phase(&s) == NB_COMPLETE && s.bad == 0);
    /* a wrong byte */
    nb_init(&s, 100, 100, 1);
    nb_sent(&s, 100, 0);
    bad[37] ^= 0x55;
    nb_echo(&s, bad, 100);
    CHECK(s.bad == 1 && nb_phase(&s) == NB_BAD);
    /* more back than was sent */
    nb_init(&s, 100, 100, 1);
    nb_sent(&s, 50, 0);
    nb_echo(&s, good, 60);
    CHECK(s.bad == 10 && nb_phase(&s) == NB_BAD);
    /* a stream whose last byte never comes back is not complete */
    nb_init(&s, 100, 100, 1);
    nb_sent(&s, 100, 0);
    nb_echo(&s, good, 99);
    CHECK(nb_phase(&s) == NB_DRAINING);
}

/* a whole run: the quit event comes after `quit_at_piece` pieces (-1 = never); the peer gives back what was sent with a lag of two pieces */
static void run_whole(uint32_t total, int quit_at_piece, int *mid, uint32_t *quit_sent)
{
    NbState s;
    uint32_t now = 0, pieces = 0, guard = 0;
    nb_init(&s, total, 1024, 25);
    while (nb_phase(&s) == NB_SENDING || nb_phase(&s) == NB_DRAINING) {
        uint32_t n = nb_next(&s, now);
        if (quit_at_piece >= 0 && (int)pieces == quit_at_piece) nb_quit(&s);
        n = nb_next(&s, now);
        if (n > 0) { nb_sent(&s, n, now); pieces++; }
        if (s.sent > 2048) feed_echo(&s, s.sent - 2048);
        if (nb_phase(&s) == NB_DRAINING) feed_echo(&s, s.sent);
        now += 1;
        CHECK(++guard < 100000u);
        if (guard >= 100000u) break;
    }
    CHECK(nb_phase(&s) == NB_COMPLETE);
    CHECK(s.sent == total && s.echoed == total && s.bad == 0);
    *mid = nb_mid_stream(&s);
    *quit_sent = s.quit_sent;
}

static void test_whole_runs(void)
{
    int k, mid;
    uint32_t qs;
    uint32_t total = 30000;                              /* 29.3 pieces: a short last one */
    run_whole(total, -1, &mid, &qs);
    CHECK(!mid);
    for (k = 1; k < 29; k += 5) {
        run_whole(total, k, &mid, &qs);
        CHECK(mid && qs > 0 && qs < total);
        CHECK(qs == (uint32_t)k * 1024u);
    }
    run_whole(total, 30, &mid, &qs);                      /* the quit event after the last piece: not mid-stream, still complete */
    CHECK(!mid);
}

int main(void)
{
    test_pattern();
    test_pacing();
    test_wrap();
    test_partial_and_last_piece();
    test_quit();
    test_mid_stream_edges();
    test_echo();
    test_whole_runs();
    printf("%d checks, %d failed\n", gChecks, gFailed);
    return gFailed ? 1 : 0;
}
