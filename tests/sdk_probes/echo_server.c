/*
 * echo_server.c -- step 0 test of the developer kit: a server of our own on Copland D11E4.
 *
 * Modelled on Apple's SimpleSerialServer and ProcessServer: a code fragment in "Server Libraries" with a
 * 'srvr' resource. D11E4's ServerMgr starts it when a program first looks for it (options 0x04: found by
 * name, not started at start-up, not privileged) and passes its ServerID to main. The server makes a port
 * and an object, calls ServerCreated with the object as the value that LookupServer hands to programs, and
 * then answers messages. It runs without windows in its own address space, so it may not use the Toolbox.
 * When the first message arrives it looks for "SDK:Server Log" and writes to it.
 *
 * With ECHO_MINIMAL defined it makes no other call: no folder, no file, no log.
 *
 * File names. The File Manager's preemptive calls take a name as a TextObject, and they accept only a
 * persistent one: a TextObject in memory the caller provides, set up with InitPersistentTextObject and
 * filled with InstallTextIntoTextObject. FSObjectCreateRef() checks this with IsPersistentTextObject and
 * answers a debugger message "invalid object name text object" and an error for any other, which is what
 * the first version got from ConvertCStringToTextObject. The calls come from TextObjectsNonBlue, as in
 * Apple's ProcessServer. The library "TextObjects" (under which Apple's server link library lists the
 * same calls) itself imports Quickdraw, Fonts, Memory and MixedMode in D11E4, so a server that imports
 * it pulls the Toolbox into its address space.
 *
 * Why it does not start at start-up: the first run, with options 0x0C, ended in an unmapped memory
 * access in a server task during start-up, after which the Mac did not reach a usable desktop. Which
 * instruction and why is not known yet.
 */
#include "echo_protocol.h"
#include "sdk_probe.h"

typedef struct OpaqueID *ID;
typedef uint32_t *TextObject; /* TextObjects.h: an array of TextObjectUnit */
typedef ID PortID, ObjectID, MessageID, ServerID, FSObjectRef, FSStreamObjID;

/* Kernel.h, align=power */
typedef struct {
    MessageID message;
    ID addressSpace, sendingKernelProcess, sendingTask;
    void *refcon;
    uint32_t options, theType;
    void *messageContents;
    uint32_t messageContentsSize;
    void *replyBuffer;
    uint32_t replyBufferSize;
    OSStatus currentStatus;
    uint32_t reserved[4];
} MessageControlBlock;

typedef struct {
    int32_t hi;
    uint32_t lo, mode;
} ForkPosition; /* FSForkPositionDescriptor: 64-bit offset, kFSFromLEOF = 2 */

enum { kAllMessages = -1, kDurationForever = 0x7FFFFFFF, kDataFork = 1, kFromLEOF = 2, kEncodingMacRoman = 0, kNameWords = 64 };

extern OSStatus CreatePort(uint32_t options, PortID *port);
extern OSStatus CreateObject(PortID port, void *refcon, uint32_t options, ObjectID *object);
extern OSStatus ReceiveMessageSync(PortID port, uint32_t types, MessageControlBlock *mcb, void *buffer,
                                   uint32_t size, uint32_t options, int32_t timeout);
extern OSStatus ReplyToMessage(MessageID message, OSStatus status, const void *reply, uint32_t size);
extern OSStatus ServerCreated(ServerID server, void *refcon);
extern OSErr FindFolderFSObject(uint32_t folderType, Boolean create, FSObjectRef *ref);
extern OSStatus FSObjectGetContainerRef(FSObjectRef object, FSObjectRef *container);
extern OSStatus FSObjectCreateRef(FSObjectRef container, TextObject name, FSObjectRef *object);
extern OSStatus FSStreamOpen(FSObjectRef file, uint16_t fork, FSStreamObjID *stream);
extern OSStatus FSStreamSimpleWrite(FSStreamObjID stream, uint32_t length, const void *data,
                                    const ForkPosition *position, uint32_t *actual, void *mark);
extern OSStatus FSStreamClose(FSStreamObjID stream);
extern OSStatus InitPersistentTextObject(uint32_t space[], uint32_t size);
extern OSStatus InstallTextIntoTextObject(const char *text, uint32_t length, uint32_t encoding, uint32_t locale,
                                          TextObject destination, uint32_t options);

#ifndef ECHO_MINIMAL
/* The start disk's "SDK:Server Log" (the test disk holds it, empty). */
static FSObjectRef g_log;

static OSStatus child(FSObjectRef folder, const char *name, FSObjectRef *ref)
{
    uint32_t space[kNameWords]; /* holds the persistent name; nothing to dispose of */
    uint32_t length = 0;
    OSStatus err = InitPersistentTextObject(space, sizeof space);
    while (name[length] != 0)
        length++;
    if (err == 0) /* locale 0: any language */
        err = InstallTextIntoTextObject(name, length, kEncodingMacRoman, 0, space, 0);
    if (err == 0)
        err = FSObjectCreateRef(folder, space, ref);
    return err;
}

static void find_log(EchoReply *r)
{
    FSObjectRef system = 0, root = 0, folder = 0;
    r->log_folder = FindFolderFSObject(FOURCC('m', 'a', 'c', 's'), 0, &system);
    if (r->log_folder == 0)
        r->log_folder = FSObjectGetContainerRef(system, &root);
    if (r->log_folder != 0)
        return;
    r->log_name = child(root, "SDK", &folder);
    if (r->log_name == 0)
        r->log_name = child(folder, "Server Log", &g_log);
}

static void write_log(EchoReply *r, Line *l)
{
    FSStreamObjID stream = 0;
    ForkPosition end = {0, 0, kFromLEOF};
    uint32_t done = 0;
    l->text[l->len++] = '\r';
    if (r->log_folder == 0 && r->log_name == 0) {
        r->log_open = FSStreamOpen(g_log, kDataFork, &stream);
        if (r->log_open == 0) {
            r->log_write = FSStreamSimpleWrite(stream, l->len, l->text, &end, &done, 0);
            (void)FSStreamClose(stream);
        }
    }
    l->len = 0;
}

#else
/* The smallest server: the reply's log fields stay -1 ("not tried"). */
static void write_log(EchoReply *r, Line *l)
{
    (void)r;
    l->len = 0;
}
#endif

void EchoServerMain(ServerID server)
{
    static MessageControlBlock mcb;
    static uint32_t buffer[16];
    static EchoReply reply;
    static Line line;
    static int started_logged;
    PortID port = 0;
    ObjectID object = 0;
    OSStatus port_err, object_err, created_err, err;

    reply.magic = kEchoMagic;
    reply.log_folder = reply.log_name = reply.log_open = reply.log_write = -1;
    port_err = CreatePort(0, &port);
    object_err = port_err == 0 ? CreateObject(port, 0, 0, &object) : -1;
    created_err = object_err == 0 ? ServerCreated(server, object) : -1;
    if (created_err != 0)
        return;

    for (;;) {
        err = ReceiveMessageSync(port, (uint32_t)kAllMessages, &mcb, buffer, sizeof buffer, 0, kDurationForever);
        if (err != 0) {
            line_str(&line, "server stops: ReceiveMessageSync ");
            line_dec(&line, err);
            write_log(&reply, &line);
            return;
        }
        if (!started_logged) {
            started_logged = 1;
#ifndef ECHO_MINIMAL
            find_log(&reply);
#endif
            line_str(&line, "server started: CreatePort ");
            line_dec(&line, port_err);
            line_str(&line, ", CreateObject ");
            line_dec(&line, object_err);
            line_str(&line, ", ServerCreated ");
            line_dec(&line, created_err);
            write_log(&reply, &line);
        }
        const EchoRequest *q = (const EchoRequest *)mcb.messageContents;
        int good = mcb.messageContentsSize == sizeof *q && q->magic == kEchoMagic;
        reply.value = good ? q->value + 1u : 0;
        reply.count++;
        line_str(&line, "server received a message of ");
        line_dec(&line, (int32_t)mcb.messageContentsSize);
        line_str(&line, good ? " bytes, value " : " bytes, not ours ");
        line_dec(&line, good ? (int32_t)q->value : 0);
        write_log(&reply, &line);
        (void)ReplyToMessage(mcb.message, 0, &reply, sizeof reply);
    }
}
