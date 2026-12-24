/*
 * echo_client.c -- step 0 test of the developer kit: finds the echo server by name, sends one message and
 * logs the answer to "SDK:Client Log". Shows the result in a window for 20 seconds, then quits.
 */
#include "echo_protocol.h"
#include "sdk_probe_program.h"

typedef struct OpaqueID *ID;

extern OSStatus LookupServer(const uint8_t *name, int32_t timeout, ID *server, void **refcon);
extern OSStatus SendMessageSync(void *object, uint32_t type, const void *message, uint32_t size, void *reply,
                                uint32_t *replySize, uint32_t options, int32_t timeout);

static const uint8_t kLog[] = "\x0F" ":SDK:Client Log";
static const uint8_t kServer[] = ECHO_SERVER_NAME;

void EchoClientMain(void)
{
    static Line line;
    static EchoRequest request = {kEchoMagic, 41};
    static EchoReply reply;
    uint32_t size = sizeof reply;
    ID server = 0;
    void *object = 0;
    OSStatus found, sent = -1;
    int yes;
    WindowRef w = open_window((const uint8_t *)"\x0F" "SDK Echo Client", 80, 60, 100, 360);

    line_str(&line, "client started");
    log_line(kLog, &line);
    found = LookupServer(kServer, 30000, &server, &object);
    line_str(&line, "LookupServer ");
    line_dec(&line, found);
    line_str(&line, ", object ");
    line_hex(&line, (uint32_t)(uintptr_t)object);
    log_line(kLog, &line);
    if (found == 0) {
        sent = SendMessageSync(object, kEchoMessageType, &request, sizeof request, &reply, &size, 0, 10000);
        line_str(&line, "SendMessageSync ");
        line_dec(&line, sent);
        line_str(&line, ", reply bytes ");
        line_dec(&line, (int32_t)size);
        log_line(kLog, &line);
        line_str(&line, "answer: value ");
        line_dec(&line, (int32_t)reply.value);
        line_str(&line, ", count ");
        line_dec(&line, (int32_t)reply.count);
        line_str(&line, "; server log: folder ");
        line_dec(&line, reply.log_folder);
        line_str(&line, ", name ");
        line_dec(&line, reply.log_name);
        line_str(&line, ", open ");
        line_dec(&line, reply.log_open);
        line_str(&line, ", write ");
        line_dec(&line, reply.log_write);
        log_line(kLog, &line);
    }
    yes = sent == 0 && reply.magic == kEchoMagic && reply.value == request.value + 1u;
    line_str(&line, yes ? "RESULT: YES, the server answered" : "RESULT: NO");
    log_line(kLog, &line);

    const uint8_t *verdict = yes ? (const uint8_t *)"\x20" "YES: the echo server answered 42"
                                 : (const uint8_t *)"\x17" "NO: no answer (see log)";
    if (w) {
        static EventRecord ev;
        uint32_t end = TickCount() + 20u * 60u;
        MoveTo(20, 40);
        DrawString(verdict);
        while ((int32_t)(TickCount() - end) < 0) {
            if (WaitNextEvent(everyEvent, &ev, 30, 0) && ev.what == updateEvt) {
                BeginUpdate(w);
                MoveTo(20, 40);
                DrawString(verdict);
                EndUpdate(w);
            }
        }
        DisposeWindow(w);
    }
}
