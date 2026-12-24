/*
 * echo_protocol.h -- what the echo server and its client library share. A program does not include this:
 * it uses echo_lib.h.
 */
#ifndef ECHO_PROTOCOL_H
#define ECHO_PROTOCOL_H

/* The server's name, a Pascal string: the same as in its 'srvr' resource (server.sdk.json). */
#define ECHO_NAME "\x16" "SDK Sample Echo Server"

enum { kEchoMessageType = 1, kEchoMagic = 0x45636832 /* 'Ech2' */ };

typedef struct {
    unsigned long magic;
    unsigned long value;
} EchoRequest;

typedef struct {
    unsigned long magic;
    unsigned long value; /* the request's value + 1 */
    unsigned long count; /* requests answered so far */
} EchoReply;

#endif /* ECHO_PROTOCOL_H */
