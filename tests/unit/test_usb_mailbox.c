/*
 * test_usb_mailbox.c: every interleaving of the card's interrupts with the server's task, with the real
 * usb_mail_put() and usb_mail_take(). The secondary handler runs whole (one processor: a task does not
 * interrupt it) and may run between any two steps of the task. Checked in every state reached: no more than
 * one notification is queued, and in a state where neither the handler nor the task has anything left to do,
 * no work of the card is left over and no mark stands for a notification that is not there. The server's
 * poll and its handling from inside its own waits are extra steps that may happen but are never counted on.
 * With posting that always fails, no mark may stay. Three wrong orders must be found wrong.
 */
#define USB_MAILBOX_HOST
#ifdef USB_TEST_BARE
#define USB_TEST_BARE_MAIN
#include "usb_test_bare.h"
#else
#include <stdio.h>
#include <string.h>
#endif
#include "usb_mailbox.h"

uint32_t usb_atomic_or(volatile uint32_t *word, uint32_t bits)
{
    uint32_t before = *word;
    *word = before | bits;
    return before;
}

uint32_t usb_atomic_swap(volatile uint32_t *word, uint32_t value)
{
    uint32_t before = *word;
    *word = value;
    return before;
}

static int checks, failures;

#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

#define EVENTS 4u

enum { RIGHT, POST_FAILS, TAKE_AFTER_HANDLING, TAKE_IN_NESTED, NO_MARK };
enum { WAITING, DEQUEUED, READING, ENABLING, LATE_TAKE };

typedef struct state {
    uint32_t events;        /* transfers the card has still to finish */
    uint32_t pending;       /* finished, not yet read by the task */
    uint32_t enabled;       /* the card's master interrupt enable */
    uint32_t queued;        /* notifications in the queue */
    uint32_t marked;
    uint32_t at;            /* where the task is */
} state;

#define KEYS (1u << 14)
static uint8_t seen[KEYS];
static uint32_t most_queued, left_over, stuck_marks;

static uint32_t key(const state *s)
{
    return s->events | (s->pending << 3) | (s->enabled << 6) | (s->queued << 7) | (s->marked << 10) |
           (s->at << 11);
}

static void explore(int order, state s)
{
    volatile uint32_t word;
    int core = 0;
    state n;

    if (s.queued > most_queued)
        most_queued = s.queued;
    if (s.queued > EVENTS || seen[key(&s)] != 0u)
        return;
    seen[key(&s)] = 1u;
    word = s.marked != 0u ? USB_MAIL_POSTED : 0u;

    if (s.events != 0u) {                               /* the card finishes a transfer */
        n = s;
        n.events--;
        n.pending++;
        explore(order, n);
    }
    if (s.enabled != 0u && s.pending != 0u) {           /* interrupt and secondary handler */
        core = 1;
        n = s;
        n.enabled = 0u;
        if (order == POST_FAILS) {
            if (usb_mail_put(&word, 1u) != 0)
                (void)usb_mail_take(&word);
            n.marked = (word & USB_MAIL_POSTED) != 0u;
        } else if (order == NO_MARK) {
            n.queued++;
        } else {
            n.queued += (uint32_t)usb_mail_put(&word, 1u);
            n.marked = (word & USB_MAIL_POSTED) != 0u;
        }
        explore(order, n);
        word = s.marked != 0u ? USB_MAIL_POSTED : 0u;
    }
    n = s;
    switch (s.at) {
    case WAITING:
        if (s.queued != 0u) {
            core = 1;
            n.queued--;
            n.at = DEQUEUED;
            explore(order, n);
        }
        n = s;                                          /* the poll's time limit */
        n.at = READING;
        explore(order, n);
        n = s;                                          /* handling from inside a wait of the server */
        n.pending = 0u;
        n.enabled = 1u;
        if (order == TAKE_IN_NESTED) {
            (void)usb_mail_take(&word);
            n.marked = 0u;
        }
        explore(order, n);
        break;
    case DEQUEUED:
        core = 1;
        if (order != TAKE_AFTER_HANDLING) {
            (void)usb_mail_take(&word);
            n.marked = 0u;
        }
        n.at = READING;
        explore(order, n);
        break;
    case READING:
        core = 1;
        n.pending = 0u;
        n.at = ENABLING;
        explore(order, n);
        break;
    case ENABLING:
        core = 1;
        n.enabled = 1u;
        n.at = order == TAKE_AFTER_HANDLING ? LATE_TAKE : WAITING;
        explore(order, n);
        break;
    default:                                            /* LATE_TAKE */
        core = 1;
        (void)usb_mail_take(&word);
        n.marked = 0u;
        n.at = WAITING;
        explore(order, n);
        break;
    }
    /* Nothing but time can move this on. A mark with nothing queued would silence the card for good. */
    if (core == 0 && s.events == 0u && s.pending != 0u)
        left_over++;
    if (s.at == WAITING && s.queued == 0u && s.marked != 0u)
        stuck_marks++;
}

static void run(int order)
{
    state start;

    memset(seen, 0, sizeof seen);
    most_queued = 0u;
    left_over = 0u;
    stuck_marks = 0u;
    start.events = EVENTS;
    start.pending = 0u;
    start.enabled = 1u;
    start.queued = 0u;
    start.marked = 0u;
    start.at = WAITING;
    explore(order, start);
}

int main(void)
{
    volatile uint32_t word = 0u;

    CHECK(usb_mail_put(&word, 1u) == 1);
    CHECK(usb_mail_put(&word, 2u) == 0);
    CHECK(word == (USB_MAIL_POSTED | 3u));
    CHECK(usb_mail_take(&word) == 3u);
    CHECK(word == 0u);
    CHECK(usb_mail_put(&word, 4u) == 1);
#if defined(__powerpc__) && defined(__GNUC__)
    word = 5u;                                          /* the instructions the driver uses */
    CHECK(usb_ppc_or(&word, 8u) == 5u && word == 13u);
    CHECK(usb_ppc_swap(&word, 2u) == 13u && word == 2u);
#endif
    run(RIGHT);
    CHECK(most_queued == 1u);
    CHECK(left_over == 0u);
    CHECK(stuck_marks == 0u);
    run(POST_FAILS);                                    /* nothing is ever posted; no mark may stay */
    CHECK(most_queued == 0u);
    CHECK(stuck_marks == 0u);
    run(TAKE_AFTER_HANDLING);
    CHECK(left_over != 0u);
    run(TAKE_IN_NESTED);
    CHECK(most_queued > 1u);
    run(NO_MARK);
    CHECK(most_queued > 2u);

    printf("usb mailbox: %d checks, %d failures\n", checks, failures);
    return failures != 0;
}
