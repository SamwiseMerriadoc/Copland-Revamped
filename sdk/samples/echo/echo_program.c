/*
 * echo_program.c -- the sample program that uses the echo server through echo_lib.h. It shows the result
 * in a window, logs it to "SDK:Echo Log" and quits after five minutes or when the window is closed.
 */
#include <sdk/points.h>

#include "../common/sample_program.h"
#include "echo_lib.h"

static const unsigned char kLog[] = "\x0D" ":SDK:Echo Log";

/* How long the program waits, in milliseconds. It stops all cooperative programs meanwhile. */
enum { kFindLimit = 15000, kAskLimit = 10000 };

void EchoProgramMain(void); /* the program's main routine */

static void show(WindowRef w, const unsigned char *text)
{
    SetPort(w);
    MoveTo(20, 40);
    DrawString(text);
}

void EchoProgramMain(void)
{
    static const unsigned char yes[] = "\x1C" "The server answered: 41 + 1.";
    static const unsigned char no[] = "\x1C" "Failed. See SDK:Echo Log.   ";
    static const unsigned char late[] = "\x24" "The server did not answer in time.  ";
    static LogText line;
    static EventRecord event;
    static EchoConnection connection;
    unsigned long answer = 0, count = 0, end;
    const unsigned char *verdict;
    EchoError error;
    WindowRef w = open_window((const unsigned char *)"\x0F" "SDK Sample Echo", 80, 60, 100, 360);

    text_str(&line, "program started");
    log_line(kLog, &line);
    text_str(&line, "looking for the server, limit ms ");
    text_dec(&line, kFindLimit);
    log_line(kLog, &line);
    error = EchoOpen(&connection, kFindLimit);
    text_str(&line, "EchoOpen: ");
    text_str(&line, EchoErrorText(error));
    text_str(&line, ", status ");
    text_dec(&line, connection.status);
    log_line(kLog, &line);
    if (error == kEchoNoError) {
        text_str(&line, "asking, limit ms ");
        text_dec(&line, kAskLimit);
        log_line(kLog, &line);
        error = EchoAsk(&connection, 41, &answer, &count, kAskLimit);
        text_str(&line, "EchoAsk: ");
        text_str(&line, EchoErrorText(error));
        text_str(&line, ", status ");
        text_dec(&line, connection.status);
        text_str(&line, ", answer ");
        text_dec(&line, (long)answer);
        text_str(&line, ", count ");
        text_dec(&line, (long)count);
        log_line(kLog, &line);
    }
    verdict = error == kEchoNoError && answer == 42 ? yes : error == kEchoNoAnswer ? late : no;
    text_str(&line, verdict == yes ? "RESULT: YES" : "RESULT: NO");
    log_line(kLog, &line);
    if (!w)
        return;
    show(w, verdict);
    end = TickCount() + 300UL * 60UL;
    while ((long)(TickCount() - end) < 0) {
        if (!WaitNextEvent(everyEvent, &event, 30, 0))
            continue;
        if (event.what == updateEvt) {
            BeginUpdate(w);
            show(w, verdict);
            EndUpdate(w);
        } else if (event.what == mouseDown) {
            WindowRef hit = 0;
            short part = SDK_FindWindow(SDK_POINT(event.where), &hit);
            if (hit == w && part == inGoAway && SDK_TrackGoAway(w, SDK_POINT(event.where)))
                break;
        }
    }
    DisposeWindow(w);
}
