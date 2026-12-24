/*
 * echo_server.c -- the sample server: makes a port and an object, tells the Server Manager it is ready,
 * and answers each request. It has no window and calls only the kernel and the server library.
 *
 * It is started when a program first looks for it. Do not make it start with the system while it is being
 * written: a server that crashes during start-up can stop the start.
 */
#include <Kernel.h>
#include <Servers.h>

#include "echo_protocol.h"

void EchoServerMain(ServerID server); /* the fragment's main routine; ServerManager passes its ID */

/* After this many failed receives in a row the server takes itself down. One failure (a message that could
 * not be delivered, say) must not end it; a port that has gone bad must not keep it looping. */
enum { kReceiveFailures = 8 };

/* Answers requests until the port stops delivering them. */
static void serve(PortID port)
{
    static MessageControlBlock message;
    static unsigned long buffer[8];
    static EchoReply reply;
    const EchoRequest *request;
    int failures = 0;

    reply.magic = kEchoMagic;
    while (failures < kReceiveFailures) {
        if (ReceiveMessageSync(port, kAllMessages, &message, buffer, sizeof buffer, 0, kDurationForever) != 0) {
            failures++;
            continue;
        }
        failures = 0;
        request = (const EchoRequest *)message.messageContents;
        if (message.messageContentsSize != sizeof *request || request->magic != kEchoMagic) {
            (void)ReplyToMessage(message.message, -50 /* paramErr */, 0, 0);
            continue;
        }
        reply.value = request->value + 1;
        reply.count++;
        (void)ReplyToMessage(message.message, 0, &reply, sizeof reply);
    }
}

void EchoServerMain(ServerID server)
{
    static const unsigned char name[] = ECHO_NAME;
    PortID port = 0;
    ObjectID object = 0;

    /* Whatever fails, what was made so far is taken down again. */
    if (CreatePort(0, &port) != 0)
        return;
    if (CreateObject(port, 0, 0, &object) == 0) {
        if (ServerCreated(server, (void *)object) == 0) {
            serve(port);
            /* So that LookupServer no longer hands out an object nobody answers. Not seen on a machine. */
            (void)DeregisterServer(name);
        }
        (void)DeleteObject(object);
    }
    (void)DeletePort(port);
}
