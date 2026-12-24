/*
 * echo_lib.h -- the client library of the echo server: what a program calls instead of looking the server
 * up and sending messages itself. Copy it for a server of your own.
 *
 * Both calls wait for the server. A program in the cooperative world stops all other programs while it
 * waits, so give a short time limit (milliseconds), never kDurationForever: a server that has crashed does
 * not answer. When the limit passes, the error is kEchoNoAnswer. Whether the kernel keeps the limit for a
 * server that crashed while starting has not been seen on a machine. The limit must be above 0: a call
 * that does not block reports "nothing yet" with another number (-2401), which is not read as a time-out
 * here.
 *
 * The request and the reply buffers are part of the connection, so make it static or global: the kernel is
 * given their addresses, and they should outlive the call. Reading the kernel's code (2026-12-23) says that
 * a send that runs out of time is cancelled, so that nothing is written afterwards; no machine has shown
 * it, so the library does not rely on it.
 */
#ifndef ECHO_LIB_H
#define ECHO_LIB_H

#include <Kernel.h>
#include <Servers.h>

#include "echo_protocol.h"

typedef enum {
    kEchoNoError = 0,
    kEchoServerNotFound, /* no server of that name could be found or started */
    kEchoServerGone,     /* the server has ended since EchoOpen; open again */
    kEchoNoAnswer,       /* no answer within the time limit */
    kEchoReplyTooShort,  /* the server answered with fewer bytes than a reply has */
    kEchoBadReply,       /* a full reply that is not from this server's protocol */
    kEchoFailed          /* any other error of the kernel or the server: see status */
} EchoError;

typedef struct {
    ObjectID object; /* where to send; 0 = not open */
    OSStatus status; /* the system's error number of the last call */
    EchoRequest request; /* the last message and its answer: see above */
    EchoReply reply;
    ByteCount replySize;
} EchoConnection;

/* Finds the server, starting it if it has not run yet. */
EchoError EchoOpen(EchoConnection *connection, Duration timeLimit);

/* Sends value; *answer is the server's value + 1 and *count the number of requests it has answered. */
EchoError EchoAsk(EchoConnection *connection, unsigned long value, unsigned long *answer, unsigned long *count,
                  Duration timeLimit);

/* A short English text for the error, for a log or an alert. */
const char *EchoErrorText(EchoError error);

#endif /* ECHO_LIB_H */
