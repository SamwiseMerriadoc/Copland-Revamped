/*
 * echo_lib_test.c -- test of the echo sample's client library on a PowerPC user-mode emulator
 * ("make sdk-echo-lib-test"; needs qemu-ppc-static and Apple's headers). LookupServer and SendMessageSync
 * are stand-ins written here; no Copland is involved.
 *
 * Exit status 0 = all checks passed, otherwise the number of the failed check.
 */
#include "echo_lib.h"
#include "../../sdk/samples/echo/echo_protocol.h"

static OSStatus lookup_result, send_result;
static unsigned long reply_size, reply_magic;
static int lookup_object = 1;

OSStatus LookupServer(ConstStr63Param name, Duration timeLimit, ServerID *server, void **refcon)
{
    (void)timeLimit;
    *server = 0;
    *refcon = lookup_object && name[0] == sizeof ECHO_NAME - 2 ? (void *)0x1234 : 0;
    return lookup_result;
}

OSStatus SendMessageSync(ObjectID object, MessageType type, ConstLogicalAddress message, ByteCount size,
                         LogicalAddress reply, ByteCount *replySize, SendOptions options, Duration timeLimit)
{
    const EchoRequest *q = (const EchoRequest *)message;
    EchoReply *r = (EchoReply *)reply;
    (void)options;
    (void)timeLimit;
    if (object != (ObjectID)0x1234 || type != kEchoMessageType || size != sizeof *q || q->magic != kEchoMagic)
        return -50;
    r->magic = reply_magic;
    r->value = q->value + 1;
    r->count = 7;
    *replySize = reply_size;
    return send_result;
}

static __attribute__((noreturn)) void leave(unsigned long status)
{
    register unsigned long number __asm__("r0") = 1; /* exit */
    register unsigned long first __asm__("r3") = status;
    __asm__ volatile("sc" : : "r"(number), "r"(first));
    for (;;) {
    }
}

/* One request with the given stand-in behaviour; the connection is opened first. */
static EchoError ask(OSStatus result, unsigned long size, unsigned long magic, EchoConnection *c)
{
    unsigned long answer = 0, count = 0;
    EchoError e;
    lookup_result = 0;
    send_result = result;
    reply_size = size;
    reply_magic = magic;
    if (EchoOpen(c, 1000) != kEchoNoError)
        leave(1);
    e = EchoAsk(c, 41, &answer, &count, 1000);
    if (e == kEchoNoError && (answer != 42 || count != 7))
        leave(2);
    return e;
}

void _start(void)
{
    static EchoConnection c;
    unsigned long answer, count;
    if (ask(0, sizeof(EchoReply), kEchoMagic, &c) != kEchoNoError)
        leave(3);
    if (ask(-2415, 0, 0, &c) != kEchoNoAnswer || c.object == 0)
        leave(4);
    if (ask(-2419, 0, 0, &c) != kEchoServerGone || c.object != 0)
        leave(5);
    if (EchoAsk(&c, 1, &answer, &count, 1000) != kEchoServerGone) /* not opened again */
        leave(6);
    if (ask(-2417, 0, 0, &c) != kEchoServerGone)
        leave(7);
    if (ask(-50, 0, 0, &c) != kEchoFailed || c.status != -50)
        leave(8);
    if (ask(0, 4, kEchoMagic, &c) != kEchoReplyTooShort)
        leave(9);
    if (ask(0, sizeof(EchoReply), 0, &c) != kEchoBadReply)
        leave(10);
    lookup_result = -2401;
    if (EchoOpen(&c, 1000) != kEchoServerNotFound || c.status != -2401 || c.object != 0)
        leave(11);
    lookup_result = -2415;
    if (EchoOpen(&c, 1000) != kEchoNoAnswer || c.object != 0)
        leave(13);
    lookup_result = 0;
    lookup_object = 0;
    if (EchoOpen(&c, 1000) != kEchoServerNotFound)
        leave(12);
    leave(0);
}
