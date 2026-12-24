/*
 * usb_server.c: see usb_server.h. Devices come and go from usb_core's callbacks; clients are answered by
 * message. A client's mistakes and death only free what it had; transfers it left behind end in the
 * server's own memory.
 */
#include "usb_server.h"

#define CONTROL_DEFAULT_MS 5000u    /* USB 2.0 9.2.6.1 */
#define NONE               0xFFFFFFFFu

static void zero(void *memory, uint32_t length)
{
    uint8_t *p = (uint8_t *)memory;
    uint32_t i;
    for (i = 0u; i < length; i++)
        p[i] = 0u;
}

static void copy(void *to, const void *from, uint32_t length)
{
    uint8_t *d = (uint8_t *)to;
    const uint8_t *s = (const uint8_t *)from;
    uint32_t i;
    for (i = 0u; i < length; i++)
        d[i] = s[i];
}

/* ---- replies ------------------------------------------------------------------------------------- */
/* reply is a usb_reply followed by data_length bytes; no more than the client has room for is sent. */
static void send_reply(usb_server *s, uint32_t message, uint32_t room, void *reply, usb_result result,
                       uint32_t actual, uint32_t value, uint32_t data_length)
{
    usb_reply *r = (usb_reply *)reply;
    uint32_t size = USB_REPLY_SIZE + data_length;
    r->result = (uint32_t)result;
    r->actual = actual;
    r->value = value;
    r->reserved = 0u;
    s->system.reply(s->system.context, message, reply, size > room ? room : size);
}

static void answer(usb_server *s, uint32_t message, uint32_t room, usb_result result, uint32_t value)
{
    usb_reply reply;
    send_reply(s, message, room, &reply, result, 0u, value, 0u);
}

/* ---- ids ----------------------------------------------------------------------------------------- */
/* id = generation << 16 | (device slot + 1) << 8 | interface number, 0xFF the whole device */
static uint32_t make_id(const usb_server_device *d, uint32_t slot, uint32_t interface_number)
{
    return (d->generation << 16) | ((slot + 1u) << 8) | interface_number;
}

static const uint8_t *find_interface(const usb_device *device, uint32_t number)
{
    uint32_t offset = 0u;
    const uint8_t *d;
    while ((d = usb_next_descriptor(device->config, device->config_length, &offset)) != NULL)
        if (d[1] == USB_DESC_INTERFACE && d[0] >= USB_INTERFACE_DESC_SIZE && d[2] == number && d[3] == 0u)
            return d;
    return NULL;
}

/* The endpoint descriptor with this address in alternate setting 0 of the interface (0xFF: any). */
static const usb_endpoint_desc *find_endpoint(const usb_device *device, uint32_t interface_number,
                                              uint32_t address)
{
    uint32_t offset = 0u, inside = 0u;
    const uint8_t *d;
    while ((d = usb_next_descriptor(device->config, device->config_length, &offset)) != NULL) {
        if (d[1] == USB_DESC_INTERFACE && d[0] >= USB_INTERFACE_DESC_SIZE)
            inside = d[3] == 0u && (interface_number == 0xFFu || d[2] == interface_number) ? 1u : 0u;
        else if (inside != 0u && d[1] == USB_DESC_ENDPOINT && d[0] >= USB_ENDPOINT_DESC_SIZE && d[2] == address)
            return (const usb_endpoint_desc *)(const void *)d;
    }
    return NULL;
}

static usb_server_device *device_of(usb_server *s, uint32_t id)
{
    uint32_t slot = ((id >> 8) & 0xFFu) - 1u;
    usb_server_device *d;
    if (slot >= USB_SERVER_DEVICES)
        return NULL;
    d = &s->devices[slot];
    if (d->device == NULL || d->generation != (id >> 16))
        return NULL;
    if ((id & 0xFFu) != 0xFFu && find_interface(d->device, id & 0xFFu) == NULL)
        return NULL;
    return d;
}

/* ---- transfer buffers ---------------------------------------------------------------------------- */
static void slot_release(usb_server_slot *slot)
{
    if (slot->block.cpu != NULL && slot->bus->plugin != NULL)
        (void)USB_CALL(slot->bus->plugin->dma_free, slot->bus->card, (uintptr_t)&slot->block, 0u, 0u);
    slot->block.cpu = NULL;
    slot->bus = NULL;
}

static void trim_slots(usb_server *s)
{
    uint32_t i;
    for (i = 0u; i < USB_SERVER_DEVICES; i++)
        if (s->devices[i].device != NULL)
            return;
    for (i = 0u; i < USB_SERVER_SLOTS; i++)
        if (s->slots[i].busy == 0u)
            slot_release(&s->slots[i]);
}

static usb_server_slot *slot_take(usb_server *s, usb_server_bus *bus)
{
    usb_server_slot *slot = NULL;
    uint32_t i;
    for (i = 0u; i < USB_SERVER_SLOTS; i++) {
        usb_server_slot *t = &s->slots[i];
        if (t->busy != 0u)
            continue;
        if (t->block.cpu != NULL && t->bus == bus)
            return t;
        if (slot == NULL || (slot->block.cpu != NULL && t->block.cpu == NULL))
            slot = t;
    }
    if (slot == NULL)
        return NULL;
    slot_release(slot);
    if ((usb_result)USB_CALL(bus->plugin->dma_allocate, bus->card, USB_SLOT_SIZE, (uintptr_t)&slot->block, 0u)
        != USB_OK) {
        slot->block.cpu = NULL;
        return NULL;
    }
    slot->bus = bus;
    return slot;
}

static void transfer_done(usb_request *request)
{
    usb_server_slot *slot = (usb_server_slot *)request->context;
    usb_server *s = slot->server;
    usb_result result = request->result;
    uint32_t data = slot->direction_in != 0u ? request->actual : 0u;

    if (slot->timed_out != 0u && result == USB_ERR_ABORTED)
        result = USB_ERR_TIMEOUT;
    slot->busy = 0u;
    send_reply(s, slot->message, slot->reply_room, slot->block.cpu + USB_REPLY_OFFSET, result, request->actual,
               0u, data);
}

/* ---- opens --------------------------------------------------------------------------------------- */
static usb_server_open *open_of(usb_server *s, uint32_t handle, uint32_t process)
{
    uint32_t index = (handle & 0xFFu) - 1u;
    usb_server_open *o;
    if (index >= USB_SERVER_OPENS)
        return NULL;
    o = &s->opens[index];
    if (o->process == 0u || o->process != process || o->generation != (handle >> 8))
        return NULL;
    return o;
}

static uint32_t uses_process(const usb_server *s, uint32_t process)
{
    uint32_t i, n = 0u;
    for (i = 0u; i < USB_SERVER_OPENS; i++)
        if (s->opens[i].process == process)
            n++;
    return n;
}

/* Ends the handle's bulk and interrupt transfers. A control transfer is left to end by itself: the
 * control pipe is the device's, not this user's, and the data is in the server's memory. */
static void open_close(usb_server *s, usb_server_open *o)
{
    uint32_t index = (uint32_t)(o - s->opens), process = o->process, i;
    for (i = 0u; i < USB_SERVER_SLOTS; i++) {
        usb_server_slot *slot = &s->slots[i];
        if (slot->busy != 0u && slot->open == index && slot->endpoint != 0u)
            usb_pipe_abort(slot->device, slot->endpoint);
    }
    for (i = 0u; i < USB_SERVER_SLOTS; i++)
        if (s->slots[i].open == index)
            s->slots[i].open = NONE;
    o->process = 0u;
    if (uses_process(s, process) == 0u)
        s->system.watch(s->system.context, process, 0);
}

static void op_open(usb_server *s, uint32_t message, uint32_t room, uint32_t process, uint32_t id)
{
    uint32_t i, free_index = NONE;
    usb_server_device *d = device_of(s, id);
    usb_server_open *o;

    if (d == NULL) {
        answer(s, message, room, USB_ERR_GONE, 0u);
        return;
    }
    if (d->device->hub != NULL) {
        answer(s, message, room, USB_ERR_INVALID, 0u);          /* the bus layer's own */
        return;
    }
    for (i = 0u; i < USB_SERVER_OPENS; i++) {
        o = &s->opens[i];
        if (o->process == 0u) {
            if (free_index == NONE)
                free_index = i;
        } else if ((o->id >> 8) == (id >> 8)
                   && (o->id == id || (o->id & 0xFFu) == 0xFFu || (id & 0xFFu) == 0xFFu)) {
            answer(s, message, room, USB_ERR_INVALID, 0u);       /* in use */
            return;
        }
    }
    if (free_index == NONE) {
        answer(s, message, room, USB_ERR_NO_MEMORY, 0u);
        return;
    }
    if (uses_process(s, process) == 0u)
        s->system.watch(s->system.context, process, 1);
    o = &s->opens[free_index];
    s->generation = (s->generation + 1u) & 0xFFFFFFu;
    o->process = process;
    o->generation = s->generation;
    o->id = id;
    answer(s, message, room, USB_OK, (o->generation << 8) | (free_index + 1u));
}

/* ---- information --------------------------------------------------------------------------------- */
static void fill_info(usb_server *s, const usb_server_device *d, uint32_t id, USBDeviceInfo *info)
{
    const usb_device *dev = d->device;
    uint32_t number = id & 0xFFu, offset = 0u, inside = 0u, i;
    const uint8_t *p, *iface;

    zero(info, (uint32_t)sizeof *info);
    info->id = id;
    for (i = 0u; i < USB_SERVER_DEVICES; i++)
        if (dev->parent != NULL && s->devices[i].device == dev->parent)
            info->hub = make_id(&s->devices[i], i, 0xFFu);
    info->bus = d->bus->number;
    info->port = dev->port;
    info->address = dev->address;
    info->speed = (uint32_t)dev->speed;
    info->vendor = usb_le16(dev->descriptor.idVendor);
    info->product = usb_le16(dev->descriptor.idProduct);
    info->release = usb_le16(dev->descriptor.bcdDevice);
    info->device_class = dev->descriptor.bDeviceClass;
    info->device_subclass = dev->descriptor.bDeviceSubClass;
    info->device_protocol = dev->descriptor.bDeviceProtocol;
    if (number == 0xFFu)
        return;
    iface = find_interface(dev, number);
    if (iface == NULL)
        return;
    info->interface_number = number;
    info->interface_class = iface[5];
    info->interface_subclass = iface[6];
    info->interface_protocol = iface[7];
    while ((p = usb_next_descriptor(dev->config, dev->config_length, &offset)) != NULL) {
        if (p[1] == USB_DESC_INTERFACE && p[0] >= USB_INTERFACE_DESC_SIZE)
            inside = p[2] == number && p[3] == 0u ? 1u : 0u;
        else if (inside != 0u && p[1] == USB_DESC_ENDPOINT && p[0] >= USB_ENDPOINT_DESC_SIZE
                 && info->endpoint_count < 8u) {
            info->endpoint_address[info->endpoint_count] = p[2];
            info->endpoint_type[info->endpoint_count] = (uint8_t)(p[3] & 3u);
            info->endpoint_count++;
        }
    }
}

static void op_list(usb_server *s, uint32_t message, uint32_t room, uint32_t want)
{
    struct { usb_reply reply; uint32_t ids[64]; } out;
    uint32_t i, count = 0u, stored = 0u, max = want / 4u;

    for (i = 0u; i < USB_SERVER_DEVICES; i++) {
        const usb_server_device *d = &s->devices[i];
        uint32_t offset = 0u;
        const uint8_t *p;
        if (d->device == NULL)
            continue;
        while ((p = usb_next_descriptor(d->device->config, d->device->config_length, &offset)) != NULL) {
            if (p[1] != USB_DESC_INTERFACE || p[0] < USB_INTERFACE_DESC_SIZE || p[3] != 0u)
                continue;
            if (stored < max && stored < 64u)
                out.ids[stored++] = make_id(d, i, p[2]);
            count++;
        }
    }
    send_reply(s, message, room, &out, USB_OK, stored * 4u, count, stored * 4u);
}

static void op_info(usb_server *s, uint32_t message, uint32_t room, uint32_t id)
{
    struct { usb_reply reply; USBDeviceInfo info; } out;
    usb_server_device *d = device_of(s, id);
    if (d == NULL) {
        answer(s, message, room, USB_ERR_GONE, 0u);
        return;
    }
    fill_info(s, d, id, &out.info);
    send_reply(s, message, room, &out, USB_OK, (uint32_t)sizeof out.info, 0u, (uint32_t)sizeof out.info);
}

static void op_config(usb_server *s, uint32_t message, uint32_t room, uint32_t id, uint32_t want)
{
    usb_server_device *d = device_of(s, id);
    usb_server_slot *slot;
    uint32_t length;

    if (d == NULL) {
        answer(s, message, room, USB_ERR_GONE, 0u);
        return;
    }
    slot = slot_take(s, d->bus);        /* only as room to build the reply */
    if (slot == NULL) {
        answer(s, message, room, USB_ERR_NO_MEMORY, 0u);
        return;
    }
    length = d->device->config_length < want ? d->device->config_length : want;
    copy(slot->block.cpu + USB_BUFFER_HEADER, d->device->config, length);
    send_reply(s, message, room, slot->block.cpu + USB_REPLY_OFFSET, USB_OK, d->device->config_length, 0u,
               length);
}

/* ---- transfers ----------------------------------------------------------------------------------- */
static int control_refused(const uint8_t *setup)
{
    if ((setup[0] & 0x60u) != USB_RT_STANDARD)
        return 0;
    if (setup[1] == USB_REQ_SET_ADDRESS || setup[1] == USB_REQ_SET_CONFIGURATION
        || setup[1] == USB_REQ_SET_INTERFACE)
        return 1;
    return setup[1] == USB_REQ_CLEAR_FEATURE && (setup[0] & 0x1Fu) == USB_RT_ENDPOINT;
}

/* The pipe of an endpoint of what was opened, opened on first use and kept until the device leaves, so
 * that the data toggles of the host and of the device stay in step from one user to the next. */
static usb_result pipe_of(usb_server_device *d, const usb_server_open *o, uint32_t address)
{
    const usb_endpoint_desc *e = find_endpoint(d->device, o->id & 0xFFu, address);
    uint32_t index = (address & 0x0Fu) * 2u + ((address & USB_DIR_IN) != 0u ? 1u : 0u);
    if (e == NULL || (address & 0x0Fu) == 0u)
        return USB_ERR_INVALID;
    if (d->device->pipes[index] != 0u)
        return USB_OK;
    return usb_pipe_open(d->device, e);
}

static void op_transfer(usb_server *s, uint32_t message, uint32_t room, const usb_server_open *o,
                        usb_server_device *d, const usb_msg *m, const uint8_t *data, uint32_t data_size)
{
    uint32_t control = (m->version_op & 0xFFFFu) == (uint32_t)USB_OP_CONTROL ? 1u : 0u;
    uint32_t endpoint = control != 0u ? 0u : m->arg & 0xFFu;
    uint32_t direction_in, timeout = m->timeout_ms;
    usb_server_slot *slot;
    usb_request *r;
    usb_result result = USB_OK;

    direction_in = control != 0u ? (uint32_t)(m->setup[0] & USB_DIR_IN) : endpoint & USB_DIR_IN;
    if (m->length > USB_MAX_DATA || (direction_in == 0u && data_size < m->length))
        result = USB_ERR_INVALID;
    else if (control != 0u && (control_refused(m->setup) != 0 || usb_le16(m->setup + 6) != m->length))
        result = USB_ERR_INVALID;
    else if (control == 0u)
        result = pipe_of(d, o, endpoint);
    if (result != USB_OK) {
        answer(s, message, room, result, 0u);
        return;
    }
    slot = slot_take(s, d->bus);
    if (slot == NULL) {
        answer(s, message, room, USB_ERR_NO_MEMORY, 0u);
        return;
    }
    r = &slot->request;
    zero(r, (uint32_t)sizeof *r);
    r->bus = slot->block.bus + USB_BUFFER_HEADER;
    r->length = m->length;
    r->flags = m->flags & (USB_XFER_SHORT_OK | USB_XFER_ZERO_PACKET);
    r->done = transfer_done;
    r->context = slot;
    if (control != 0u) {
        copy(r->setup, m->setup, 8u);
        if (timeout == 0u)
            timeout = CONTROL_DEFAULT_MS;
    }
    if (direction_in == 0u)
        copy(slot->block.cpu + USB_BUFFER_HEADER, data, m->length);
    slot->server = s;
    slot->device = d->device;
    slot->open = (uint32_t)(o - s->opens);
    slot->endpoint = endpoint;
    slot->message = message;
    slot->reply_room = room;
    slot->direction_in = direction_in;
    slot->timed_out = 0u;
    slot->deadline = timeout == 0u ? 0u : (s->system.now_ms(s->system.context) + timeout) | 1u;
    slot->busy = 1u;
    result = usb_pipe_submit(d->device, endpoint, r);
    if (result != USB_OK) {
        slot->busy = 0u;
        answer(s, message, room, result, 0u);
    }
}

/* Clear a stall, or end what is pending, on one of the opened endpoints (never endpoint 0). */
static void op_endpoint(usb_server *s, uint32_t message, uint32_t room, const usb_server_open *o,
                        usb_server_device *d, uint32_t op, uint32_t address)
{
    usb_result result = pipe_of(d, o, address);
    if (result == USB_OK) {
        if (op == (uint32_t)USB_OP_CLEAR_STALL)
            result = usb_pipe_clear_halt(d->device, address);
        else
            usb_pipe_abort(d->device, address);
    }
    answer(s, message, room, result, 0u);
}

void usb_server_message(usb_server *s, uint32_t message, uint32_t process, const void *contents, uint32_t size,
                        uint32_t reply_size)
{
    usb_msg m;
    const uint8_t *data;
    usb_server_open *o;
    usb_server_device *d;
    uint32_t op;

    if (size < (uint32_t)sizeof m) {
        answer(s, message, reply_size, USB_ERR_INVALID, 0u);
        return;
    }
    copy(&m, contents, (uint32_t)sizeof m);
    data = (const uint8_t *)contents + sizeof m;
    op = m.version_op & 0xFFFFu;
    if ((m.version_op >> 16) != USB_MSG_VERSION || process == 0u) {
        answer(s, message, reply_size, USB_ERR_INVALID, 0u);
        return;
    }
    if (op == (uint32_t)USB_OP_QUIESCE) {
        /* for every client at once: refused to all but the process that halts the machine */
        if (s->system.may_quiesce(s->system.context, process) == 0) {
            answer(s, message, reply_size, USB_ERR_INVALID, 0u);
            return;
        }
        usb_server_shutdown(s);
        answer(s, message, reply_size, USB_OK, 0u);
        return;
    }
    if (s->quiesced != 0u) {
        answer(s, message, reply_size, USB_ERR_GONE, 0u);
        return;
    }
    if (op == (uint32_t)USB_OP_LIST) {
        op_list(s, message, reply_size, m.length);
    } else if (op == (uint32_t)USB_OP_INFO) {
        op_info(s, message, reply_size, m.handle);
    } else if (op == (uint32_t)USB_OP_CONFIG) {
        op_config(s, message, reply_size, m.handle, m.length < USB_MAX_DATA ? m.length : USB_MAX_DATA);
    } else if (op == (uint32_t)USB_OP_OPEN) {
        op_open(s, message, reply_size, process, m.handle);
    } else if (op >= (uint32_t)USB_OP_CLOSE && op <= (uint32_t)USB_OP_ABORT) {
        o = open_of(s, m.handle, process);
        if (o == NULL) {
            answer(s, message, reply_size, USB_ERR_INVALID, 0u);
            return;
        }
        if (op == (uint32_t)USB_OP_CLOSE) {
            open_close(s, o);
            answer(s, message, reply_size, USB_OK, 0u);
            return;
        }
        d = device_of(s, o->id);
        if (d == NULL) {
            answer(s, message, reply_size, USB_ERR_GONE, 0u);
            return;
        }
        if (op == (uint32_t)USB_OP_CONTROL || op == (uint32_t)USB_OP_TRANSFER)
            op_transfer(s, message, reply_size, o, d, &m, data, size - (uint32_t)sizeof m);
        else
            op_endpoint(s, message, reply_size, o, d, op, m.arg & 0xFFu);
    } else {
        answer(s, message, reply_size, USB_ERR_INVALID, 0u);
    }
}

void usb_server_process_died(usb_server *s, uint32_t process)
{
    uint32_t i;
    if (process == 0u)
        return;
    for (i = 0u; i < USB_SERVER_OPENS; i++)
        if (s->opens[i].process == process)
            open_close(s, &s->opens[i]);
}

/* ---- devices and nodes (usb_core's platform) ----------------------------------------------------- */
static void *bus_allocate(void *context, uint32_t size)
{
    usb_server *s = ((usb_server_bus *)context)->server;
    return s->system.allocate(s->system.context, size);
}

static void bus_release(void *context, void *memory)
{
    usb_server *s = ((usb_server_bus *)context)->server;
    s->system.release(s->system.context, memory);
}

static void bus_delay(void *context, uint32_t milliseconds)
{
    usb_server *s = ((usb_server_bus *)context)->server;
    s->system.delay_ms(s->system.context, milliseconds);
}

static void bus_added(void *context, usb_device *device)
{
    usb_server_bus *bus = (usb_server_bus *)context;
    usb_server *s = bus->server;
    usb_server_device *d = NULL;
    uint32_t i, offset = 0u;
    const uint8_t *p;

    for (i = 0u; i < USB_SERVER_DEVICES; i++)
        if (s->devices[i].device == NULL) {
            d = &s->devices[i];
            break;
        }
    if (d == NULL)
        return;                         /* works, but is not offered */
    s->generation = (s->generation + 1u) & 0xFFFFFFu;
    d->device = device;
    d->bus = bus;
    d->generation = s->generation & 0xFFFFu;
    d->nodes = 0u;
    while ((p = usb_next_descriptor(device->config, device->config_length, &offset)) != NULL) {
        usb_node_info info;
        if (p[1] != USB_DESC_INTERFACE || p[0] < USB_INTERFACE_DESC_SIZE || p[3] != 0u
            || d->nodes >= USB_NODE_INTERFACES)
            continue;
        info.id = make_id(d, i, p[2]);
        info.bus = bus->number;
        info.address = device->address;
        info.interface_number = p[2];
        info.vendor = usb_le16(device->descriptor.idVendor);
        info.product = usb_le16(device->descriptor.idProduct);
        info.interface_class = p[5];
        info.interface_subclass = p[6];
        info.interface_protocol = p[7];
        if (s->system.node_add(s->system.context, bus->node_key, &info, &d->node[d->nodes]) == 0)
            d->nodes++;
    }
}

static void bus_removed(void *context, usb_device *device)
{
    usb_server *s = ((usb_server_bus *)context)->server;
    uint32_t i, k;

    for (i = 0u; i < USB_SERVER_DEVICES; i++) {
        usb_server_device *d = &s->devices[i];
        if (d->device != device)
            continue;
        for (k = 0u; k < d->nodes; k++)
            s->system.node_remove(s->system.context, d->node[k]);
        d->device = NULL;
        d->nodes = 0u;
    }
}

/* ---- cards --------------------------------------------------------------------------------------- */
void usb_server_init(usb_server *s, const usb_server_system *system)
{
    zero(s, (uint32_t)sizeof *s);
    copy(&s->system, system, (uint32_t)sizeof s->system);
}

usb_result usb_server_attach(usb_server *s, const usb_plugin_table *plugin, uintptr_t entry, uintptr_t queue,
                             uintptr_t irq_value, uint32_t node_key)
{
    usb_server_bus *bus = NULL;
    usb_platform platform;
    usb_result result;
    uint32_t i;

    if (plugin == NULL || plugin->version != USB_PLUGIN_VERSION || s->quiesced != 0u)
        return USB_ERR_INVALID;
    for (i = 0u; i < USB_SERVER_BUSES; i++) {
        if (s->buses[i].plugin != NULL && s->buses[i].node_key == node_key)
            return USB_OK;                      /* told twice */
        if (bus == NULL && s->buses[i].plugin == NULL) {
            bus = &s->buses[i];
            bus->number = i;
        }
    }
    if (bus == NULL)
        return USB_ERR_NO_MEMORY;
    bus->server = s;
    bus->node_key = node_key;
    bus->card = USB_CALL(plugin->open, entry, queue, irq_value, 0u);
    if (bus->card == 0u)
        return USB_ERR_HOST;
    bus->plugin = plugin;
    result = (usb_result)USB_CALL(plugin->dma_allocate, bus->card, USB_BUS_DMA_SIZE, (uintptr_t)&bus->dma, 0u);
    if (result == USB_OK) {
        usb_proxy_init(bus);
        platform.context = bus;
        platform.allocate = bus_allocate;
        platform.release = bus_release;
        platform.delay_ms = bus_delay;
        platform.added = bus_added;
        platform.removed = bus_removed;
        platform.problem = NULL;
        result = usb_bus_init(&bus->bus, &bus->ops, bus, &platform, bus->dma.cpu, bus->dma.bus, USB_BUS_DMA_SIZE);
        if (result != USB_OK)
            (void)USB_CALL(plugin->dma_free, bus->card, (uintptr_t)&bus->dma, 0u, 0u);
    }
    if (result != USB_OK) {
        (void)USB_CALL(plugin->close, bus->card, 0u, 0u, 0u);
        bus->plugin = NULL;
        return result;
    }
    usb_bus_poll(&bus->bus);
    return USB_OK;
}

static void detach(usb_server *s, usb_server_bus *bus, int removed)
{
    uint32_t i;
    if (removed != 0)
        (void)USB_CALL(bus->plugin->close, bus->card, 1u, 1u, 0u);      /* first: no register is touched */
    usb_bus_shutdown(&bus->bus);
    for (i = 0u; i < USB_SERVER_SLOTS; i++)
        if (s->slots[i].bus == bus) {
            s->slots[i].busy = 0u;      /* every request ended in the shutdown */
            slot_release(&s->slots[i]);
        }
    (void)USB_CALL(bus->plugin->dma_free, bus->card, (uintptr_t)&bus->dma, 0u, 0u);
    (void)USB_CALL(bus->plugin->close, bus->card, removed != 0 ? 1u : 0u, 0u, 0u);
    bus->plugin = NULL;
}

void usb_server_detach(usb_server *s, uint32_t node_key, int removed)
{
    uint32_t i;
    for (i = 0u; i < USB_SERVER_BUSES; i++)
        if (s->buses[i].plugin != NULL && s->buses[i].node_key == node_key)
            detach(s, &s->buses[i], removed);
    trim_slots(s);
}

void usb_server_poll(usb_server *s)
{
    uint32_t i, now;

    for (i = 0u; i < USB_SERVER_BUSES; i++)
        if (s->buses[i].plugin != NULL)
            usb_bus_poll(&s->buses[i].bus);     /* runs finished transfers, then the ports */
    now = s->system.now_ms(s->system.context);
    for (i = 0u; i < USB_SERVER_SLOTS; i++) {
        usb_server_slot *slot = &s->slots[i];
        if (slot->busy != 0u && slot->deadline != 0u && (int32_t)(now - slot->deadline) >= 0) {
            slot->timed_out = 1u;
            usb_pipe_abort(slot->device, slot->endpoint);
        }
    }
    trim_slots(s);
}

void usb_server_shutdown(usb_server *s)
{
    uint32_t i;
    s->quiesced = 1u;
    for (i = 0u; i < USB_SERVER_BUSES; i++)
        if (s->buses[i].plugin != NULL)
            detach(s, &s->buses[i], 0);
    trim_slots(s);
}
