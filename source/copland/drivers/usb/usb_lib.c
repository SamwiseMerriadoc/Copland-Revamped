/*
 * usb_lib.c: USBLib, the client calls of usb_client.h. No state but what the surroundings keep.
 */
#include "usb_lib.h"

static void copy(void *to, const void *from, uint32_t length)
{
    uint8_t *d = (uint8_t *)to;
    const uint8_t *s = (const uint8_t *)from;
    uint32_t i;
    for (i = 0u; i < length; i++)
        d[i] = s[i];
}

static void fill(usb_msg *m, uint32_t op, uint32_t handle, uint32_t arg, uint32_t length)
{
    uint8_t *p = (uint8_t *)m;
    uint32_t i;
    for (i = 0u; i < (uint32_t)sizeof *m; i++)
        p[i] = 0u;
    m->version_op = (USB_MSG_VERSION << 16) | op;
    m->handle = handle;
    m->arg = arg;
    m->length = length;
}

/* A request without data in either direction; *value from the reply. */
static int32_t simple(uint32_t op, uint32_t handle, uint32_t arg, uint32_t *value)
{
    usb_msg m;
    usb_reply reply;
    int32_t status;

    fill(&m, op, handle, arg, 0u);
    status = usb_lib_send(&m, (uint32_t)sizeof m, &reply, (uint32_t)sizeof reply);
    if (status != 0)
        return status;
    if (value != NULL)
        *value = reply.value;
    return (int32_t)reply.result;
}

int32_t USBGetDeviceList(USBDeviceID *ids, uint32_t max, uint32_t *count)
{
    struct { usb_reply reply; uint32_t ids[64]; } out;
    usb_msg m;
    int32_t status;
    uint32_t i;

    if (max > 64u)
        max = 64u;
    fill(&m, USB_OP_LIST, 0u, 0u, 4u * max);
    status = usb_lib_send(&m, (uint32_t)sizeof m, &out, (uint32_t)(sizeof out.reply + 4u * max));
    if (status != 0)
        return status;
    if (out.reply.result == (uint32_t)USB_OK) {
        for (i = 0u; i < out.reply.actual / 4u && i < max; i++)
            ids[i] = out.ids[i];
        if (count != NULL)
            *count = out.reply.value;
    }
    return (int32_t)out.reply.result;
}

int32_t USBGetDeviceInfo(USBDeviceID id, USBDeviceInfo *info)
{
    struct { usb_reply reply; USBDeviceInfo info; } out;
    usb_msg m;
    int32_t status;

    fill(&m, USB_OP_INFO, id, 0u, (uint32_t)sizeof *info);
    status = usb_lib_send(&m, (uint32_t)sizeof m, &out, (uint32_t)sizeof out);
    if (status != 0)
        return status;
    if (out.reply.result == (uint32_t)USB_OK)
        copy(info, &out.info, (uint32_t)sizeof *info);
    return (int32_t)out.reply.result;
}

int32_t USBOpen(USBDeviceID id, USBHandle *handle)
{
    return simple(USB_OP_OPEN, id, 0u, handle);
}

int32_t USBClose(USBHandle handle)
{
    return simple(USB_OP_CLOSE, handle, 0u, NULL);
}

int32_t USBClearStall(USBHandle handle, uint32_t endpoint)
{
    return simple(USB_OP_CLEAR_STALL, handle, endpoint, NULL);
}

int32_t USBAbort(USBHandle handle, uint32_t endpoint)
{
    return simple(USB_OP_ABORT, handle, endpoint, NULL);
}

int32_t USBQuiesce(void)
{
    return simple(USB_OP_QUIESCE, 0u, 0u, NULL);
}

/*
 * One message with data: the request is built in front of the data, inside the caller's buffer. The 48
 * bytes there may be data of an earlier piece (USBTransfer), so they are saved and put back.
 */
static int32_t exchange(uint8_t *buffer, const usb_msg *m, uint32_t direction_in, uint32_t *actual)
{
    uint8_t saved[USB_BUFFER_HEADER];
    usb_reply reply;
    int32_t status;
    uint32_t send = (uint32_t)sizeof *m + (direction_in != 0u ? 0u : m->length);
    uint32_t room = USB_REPLY_SIZE + (direction_in != 0u ? m->length : 0u);

    copy(saved, buffer, USB_BUFFER_HEADER);
    copy(buffer + USB_REQUEST_OFFSET, m, (uint32_t)sizeof *m);
    status = usb_lib_send(buffer + USB_REQUEST_OFFSET, send, buffer + USB_REPLY_OFFSET, room);
    copy(&reply, buffer + USB_REPLY_OFFSET, (uint32_t)sizeof reply);
    copy(buffer, saved, USB_BUFFER_HEADER);
    *actual = 0u;
    if (status != 0)
        return status;
    *actual = reply.actual;
    return (int32_t)reply.result;
}

int32_t USBGetConfiguration(USBDeviceID id, void *buffer, uint32_t length, uint32_t *actual)
{
    usb_msg m;
    uint32_t done = 0u;
    int32_t result;

    fill(&m, USB_OP_CONFIG, id, 0u, length > USB_MAX_DATA ? USB_MAX_DATA : length);
    result = exchange((uint8_t *)buffer, &m, 1u, &done);
    if (actual != NULL)
        *actual = done;
    return result;
}

int32_t USBControl(USBHandle handle, const USBControlRequest *request, void *buffer, uint32_t *actual)
{
    usb_msg m;
    uint32_t done = 0u;
    int32_t result;

    if (request->length > USB_MAX_DATA)
        return (int32_t)USB_ERR_INVALID;
    fill(&m, USB_OP_CONTROL, handle, 0u, request->length);
    m.timeout_ms = request->timeout_ms;
    usb_setup_fill(m.setup, request->request_type, request->request, request->value, request->index,
                   request->length);
    result = exchange((uint8_t *)buffer, &m, request->request_type & USB_DIR_IN, &done);
    if (actual != NULL)
        *actual = done;
    return result;
}

int32_t USBTransfer(USBHandle handle, uint32_t endpoint, void *buffer, uint32_t length, uint32_t flags,
                    uint32_t timeout_ms, uint32_t *actual)
{
    uint8_t *p = (uint8_t *)buffer;
    uint32_t position = 0u, piece, done;
    int32_t result;
    usb_msg m;

    do {
        piece = length - position > USB_MAX_DATA ? USB_MAX_DATA : length - position;
        fill(&m, USB_OP_TRANSFER, handle, endpoint, piece);
        m.flags = position + piece < length ? flags & ~(uint32_t)USB_XFER_ZERO_PACKET : flags;
        m.timeout_ms = timeout_ms;
        result = exchange(p + position, &m, endpoint & USB_DIR_IN, &done);
        position += done;
    } while (result == (int32_t)USB_OK && done == piece && position < length);
    if (actual != NULL)
        *actual = position;
    /* a later piece that is short is judged like the end of one long transfer */
    if (result == (int32_t)USB_OK && position < length && (flags & USB_XFER_SHORT_OK) == 0u)
        result = (int32_t)USB_ERR_SHORT;
    return result;
}

int32_t USBSubmit(USBHandle handle, uint32_t endpoint, void *buffer, uint32_t length, uint32_t flags,
                  uint32_t timeout_ms, const void *notification)
{
    uint8_t *p = (uint8_t *)buffer;
    uint32_t direction_in = endpoint & USB_DIR_IN;
    uint32_t *scratch = (uint32_t *)buffer;
    usb_msg m;

    if (length > USB_MAX_DATA || notification == NULL)
        return (int32_t)USB_ERR_INVALID;
    fill(&m, USB_OP_TRANSFER, handle, endpoint, length);
    m.flags = flags;
    m.timeout_ms = timeout_ms;
    copy(p + USB_REQUEST_OFFSET, &m, (uint32_t)sizeof m);
    scratch[0] = 0u;                    /* the reply's size arrives here: 0 = still pending */
    /* the reply overlaps the request, which the kernel has taken before the server can answer */
    return usb_lib_post(p + USB_REQUEST_OFFSET, (uint32_t)sizeof m + (direction_in != 0u ? 0u : length),
                        p + USB_REPLY_OFFSET, USB_REPLY_SIZE + (direction_in != 0u ? length : 0u),
                        notification, scratch);
}

int32_t USBResult(const void *buffer, uint32_t *actual)
{
    usb_reply reply;
    if (actual != NULL)
        *actual = 0u;
    if (*(const volatile uint32_t *)buffer == 0u)
        return (int32_t)USB_PENDING;
    copy(&reply, (const uint8_t *)buffer + USB_REPLY_OFFSET, (uint32_t)sizeof reply);
    if (actual != NULL)
        *actual = reply.actual;
    return (int32_t)reply.result;
}
