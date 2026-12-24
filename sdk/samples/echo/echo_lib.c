/*
 * echo_lib.c -- see echo_lib.h.
 *
 * Which error the kernel gives for a server that has ended has not been observed on a machine: the two
 * taken for it here are the header's "bad ID" and "terminated" numbers.
 */
#include "echo_lib.h"
#include "echo_protocol.h"

/* The kernel's error numbers (Errors.h), which the header declares for some kinds of program only. */
enum { kErrTimeout = -2415, kErrTerminated = -2417, kErrBadID = -2419 };

EchoError EchoOpen(EchoConnection *connection, Duration timeLimit)
{
    static const unsigned char name[] = ECHO_NAME;
    ServerID server = 0;
    void *object = 0;
    connection->object = 0;
    connection->status = LookupServer(name, timeLimit, &server, &object);
    if (connection->status == kErrTimeout)
        return kEchoNoAnswer;
    if (connection->status != 0 || object == 0)
        return kEchoServerNotFound;
    connection->object = (ObjectID)object;
    return kEchoNoError;
}

EchoError EchoAsk(EchoConnection *connection, unsigned long value, unsigned long *answer, unsigned long *count,
                  Duration timeLimit)
{
    if (connection->object == 0) {
        connection->status = kErrBadID;
        return kEchoServerGone;
    }
    /* In the connection, not on the stack (echo_lib.h). */
    connection->request.magic = kEchoMagic;
    connection->request.value = value;
    connection->replySize = sizeof connection->reply;
    connection->status = SendMessageSync(connection->object, kEchoMessageType, &connection->request,
                                         sizeof connection->request, &connection->reply, &connection->replySize, 0,
                                         timeLimit);
    if (connection->status == kErrTimeout)
        return kEchoNoAnswer;
    if (connection->status == kErrTerminated || connection->status == kErrBadID) {
        connection->object = 0;
        return kEchoServerGone;
    }
    if (connection->status != 0)
        return kEchoFailed;
    if (connection->replySize < sizeof connection->reply)
        return kEchoReplyTooShort;
    if (connection->reply.magic != kEchoMagic)
        return kEchoBadReply;
    *answer = connection->reply.value;
    *count = connection->reply.count;
    return kEchoNoError;
}

const char *EchoErrorText(EchoError error)
{
    switch (error) {
    case kEchoNoError:
        return "no error";
    case kEchoServerNotFound:
        return "server not found";
    case kEchoServerGone:
        return "server gone";
    case kEchoNoAnswer:
        return "no answer in time";
    case kEchoReplyTooShort:
        return "reply too short";
    case kEchoBadReply:
        return "reply not understood";
    default:
        return "call failed";
    }
}
