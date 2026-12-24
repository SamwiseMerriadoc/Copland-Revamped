/*
 * echo_protocol.h -- the one message between the echo server and its client (developer kit, step 0).
 * The server's answer carries the result of each step of its own log file, so the client's log shows
 * them even when the server could not write.
 */
#ifndef SDK_ECHO_PROTOCOL_H
#define SDK_ECHO_PROTOCOL_H

#include <stdint.h>

#define ECHO_SERVER_NAME "\x0F" "SDK Echo Server" /* also the server's name in its 'srvr' resource */
enum { kEchoMessageType = 1 };                     /* message types are bits; the kernel keeps the top four */
enum { kEchoMagic = 0x53444B65 };                  /* 'SDKe' */

typedef struct {
    uint32_t magic;
    uint32_t value;
} EchoRequest;

typedef struct {
    uint32_t magic;
    uint32_t value;      /* the request's value plus one */
    uint32_t count;      /* messages answered since the server started */
    int32_t log_folder;  /* FindFolderFSObject, then FSObjectGetContainerRef */
    int32_t log_name;    /* ConvertCStringToTextObject and FSObjectCreateRef */
    int32_t log_open;    /* FSStreamOpen */
    int32_t log_write;   /* FSStreamSimpleWrite */
} EchoReply;

#endif /* SDK_ECHO_PROTOCOL_H */
