/* ---------------------------------------------------------------------------------------------------
 * finder_watch.h (TM-2): has this start come to a working desktop? "Control Panels Startup" confirms a
 * theme on trial only then. That the Finder is in the list of programs says nothing: with a theme that
 * makes its first drawing crash it is started again every few seconds, and is in the list nearly all the
 * time. So the same Finder (by serial number) must answer two pings, kFinderHoldTicks apart.
 *
 * A new serial number starts over. The same Finder is asked again only after kFinderResendTicks without an
 * answer, and the reply to any ping sent to it since then counts: with only the newest one, a Finder that
 * needs longer than that for every answer could never be heard. Two replies count as two only if the second
 * arrives kFinderHoldTicks after the first: pings that waited together are answered together. No answer and
 * no error ever counts as yes.
 *
 * Included after finder_ping.h with FP_KEEPS_EARLIER_PINGS defined.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_FINDER_WATCH_H
#define COPLAND_FINDER_WATCH_H

enum { kFinderHoldTicks = 10 * 60, kFinderResendTicks = 60 * 60 };

typedef struct {
    ProcessSerialNumber psn;
    uint32_t next_at; /* when the next ping goes out */
    uint32_t first_at; /* when the first answer arrived */
    int have, answers;
} FinderWatch; /* all zero at the start; kept from one call to the next */

/* Watches for at most "limit" ticks. 1: the Finder has answered as said above. */
static int watch_finder(FinderWatch *w, uint32_t limit)
{
    uint32_t start = TickCount();
    while (TickCount() - start < limit) {
        ProcessSerialNumber now;
        if (finder_psn(&now)) {
            if (!w->have || now.hi != w->psn.hi || now.lo != w->psn.lo) {
                w->psn.hi = now.hi;
                w->psn.lo = now.lo;
                w->have = 1;
                w->answers = 0;
                w->next_at = TickCount();
                ping_answered = 0;
                ping_open = 0; /* a late answer of the Finder before is void */
            }
            if ((int32_t)(TickCount() - w->next_at) >= 0) {
                w->next_at = TickCount() + kFinderResendTicks;
                (void)send_ping_more(&w->psn); /* a ping that cannot be sent is never answered */
            }
        }
        give_time();
        /* while the list cannot be read, the answer waits */
        if (ping_answered && w->have && finder_psn(&now)) {
            if (now.hi != w->psn.hi || now.lo != w->psn.lo)
                continue; /* it has gone */
            ping_answered = 0;
            if (!w->answers) {
                w->answers = 1;
                w->first_at = TickCount();
                w->next_at = w->first_at + kFinderHoldTicks;
            } else if (TickCount() - w->first_at >= kFinderHoldTicks) {
                return 1;
            }
        }
    }
    return 0;
}

#endif /* COPLAND_FINDER_WATCH_H */
