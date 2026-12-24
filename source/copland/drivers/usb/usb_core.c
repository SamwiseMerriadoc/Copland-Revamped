/*
 * usb_core.c: USB bus logic. Checked against the USB 2.0 specification (full and low speed); "USB n.n"
 * in a comment is a section of it. See usb_core.h for the calling rules and memory use. Nothing here calls the C library.
 */
#include "usb_core.h"

#define ENUMERATION_TRIES   3u
#define OVER_CURRENT_LIMIT  3u
#define DEBOUNCE_STEP_MS    25u
#define DEBOUNCE_STABLE_MS  100u    /* USB 7.1.7.3, TATTDB */
#define DEBOUNCE_LIMIT_MS   1500u
#define ROOT_RESET_PULSES   5u      /* an OpenHCI port resets for 10 ms; roots need 50 (USB 7.1.7.5) */
#define RECOVERY_MS         10u     /* USB 7.1.7.5, 9.2.6.2 */
#define ADDRESS_SETTLE_MS   5u      /* USB 9.2.6.3 asks for 2 */
#define STATUS_AREA         USB_CONFIG_MAX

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

static void delay(usb_bus *bus, uint32_t ms)
{
    bus->platform.delay_ms(bus->platform.context, ms);
}

static void report(usb_bus *bus, usb_problem what, usb_device *hub, uint32_t port)
{
    if (bus->platform.problem != NULL)
        bus->platform.problem(bus->platform.context, what, hub, port);
}

/* ---- control transfers ---------------------------------------------------------------------------- */
static void sync_done(usb_request *request)
{
    *(uint32_t *)request->context = 1u;
}

static usb_result control_on(usb_bus *bus, uint32_t endpoint, uint32_t request_type, uint32_t request,
                             uint32_t value, uint32_t index, uint32_t buffer, uint32_t length,
                             uint32_t *actual)
{
    usb_request r;
    uint32_t done = 0u, waited = 0u;
    usb_result result;

    zero(&r, (uint32_t)sizeof r);
    usb_setup_fill(r.setup, request_type, request, value, index, length);
    r.bus = buffer;
    r.length = length;
    r.flags = USB_XFER_SHORT_OK;
    r.done = sync_done;
    r.context = &done;
    result = bus->ops->submit(bus->hc, endpoint, &r);
    if (result != USB_OK)
        return result;
    while (done == 0u) {
        bus->ops->process(bus->hc);
        if (done != 0u)
            break;
        if (waited >= USB_CONTROL_TIMEOUT_MS) {
            bus->ops->abort(bus->hc, endpoint, USB_ERR_TIMEOUT);    /* r has ended when it returns */
            break;
        }
        delay(bus, 1u);
        waited++;
    }
    if (actual != NULL)
        *actual = r.actual;
    return r.result;
}

/* A request that must return at least `least` bytes into the bus buffer. */
static usb_result read_in(usb_bus *bus, uint32_t endpoint, uint32_t request_type, uint32_t request,
                          uint32_t value, uint32_t index, uint32_t length, uint32_t least)
{
    uint32_t actual = 0u;
    usb_result result = control_on(bus, endpoint, request_type, request, value, index, bus->dma_bus,
                                   length, &actual);
    if (result == USB_OK && actual < least)
        result = USB_ERR_PROTOCOL;
    return result;
}

/* ---- ports: root hub (controller) or external hub (class requests, USB 11.24.2) --------------------- */
static usb_result port_get(usb_bus *bus, usb_device *hub, uint32_t port, uint32_t *status)
{
    usb_result result;
    if (hub == NULL) {
        *status = bus->ops->port_status(bus->hc, port);
        return bus->ops->alive(bus->hc) != 0u ? USB_OK : USB_ERR_GONE;
    }
    result = read_in(bus, hub->pipes[0], USB_DIR_IN | USB_RT_CLASS | USB_RT_OTHER, USB_REQ_GET_STATUS, 0u,
                     port, 4u, 4u);
    if (result == USB_OK)
        *status = usb_le16(bus->dma) | (usb_le16(bus->dma + 2) << 16);
    return result;
}

static void port_feature(usb_bus *bus, usb_device *hub, uint32_t port, uint32_t feature, int set)
{
    if (hub == NULL) {
        bus->ops->port_feature(bus->hc, port, feature, set);
        return;
    }
    (void)control_on(bus, hub->pipes[0], USB_RT_CLASS | USB_RT_OTHER,
                     set != 0 ? USB_REQ_SET_FEATURE : USB_REQ_CLEAR_FEATURE, feature, port, 0u, 0u, NULL);
}

/* ---- pipes ---------------------------------------------------------------------------------------- */
static uint32_t pipe_index(uint32_t address)
{
    if ((address & 0x0Fu) == 0u)
        return 0u;
    return (address & 0x0Fu) * 2u + ((address & USB_DIR_IN) != 0u ? 1u : 0u);
}

static usb_result open_control(usb_bus *bus, usb_device *dev, uint32_t address, uint32_t max_packet)
{
    usb_endpoint_params p;
    uint32_t endpoint = 0u;
    usb_result result;
    p.device = address;
    p.address = 0u;
    p.type = USB_TYPE_CONTROL;
    p.max_packet = max_packet;
    p.interval = 0u;
    p.speed = dev->speed;
    result = bus->ops->endpoint_open(bus->hc, &p, &endpoint);
    if (result == USB_OK)
        dev->pipes[0] = (uint8_t)endpoint;
    return result;
}

usb_result usb_pipe_open(usb_device *dev, const usb_endpoint_desc *d)
{
    usb_endpoint_params p;
    uint32_t endpoint = 0u, index;
    usb_result result;

    if (dev->gone != 0u)
        return USB_ERR_GONE;
    index = pipe_index(d->bEndpointAddress);
    if (d->bLength < USB_ENDPOINT_DESC_SIZE || index == 0u || dev->pipes[index] != 0u)
        return USB_ERR_INVALID;
    p.device = dev->address;
    p.address = d->bEndpointAddress;
    p.type = d->bmAttributes & 3u;
    p.max_packet = usb_le16(d->wMaxPacketSize) & 0x7FFu;
    p.interval = d->bInterval;
    p.speed = dev->speed;
    if (p.type == USB_TYPE_CONTROL)
        return USB_ERR_INVALID;
    result = dev->bus->ops->endpoint_open(dev->bus->hc, &p, &endpoint);
    if (result == USB_OK)
        dev->pipes[index] = (uint8_t)endpoint;
    return result;
}

void usb_pipe_close(usb_device *dev, uint32_t address)
{
    uint32_t index = pipe_index(address);
    uint32_t endpoint = dev->pipes[index];
    if (index == 0u || endpoint == 0u)
        return;
    dev->pipes[index] = 0u;
    dev->bus->ops->endpoint_close(dev->bus->hc, endpoint, USB_ERR_ABORTED);
}

usb_result usb_pipe_submit(usb_device *dev, uint32_t address, usb_request *request)
{
    uint32_t endpoint = dev->pipes[pipe_index(address)];
    if (dev->gone != 0u)
        return USB_ERR_GONE;
    if (endpoint == 0u)
        return USB_ERR_INVALID;
    return dev->bus->ops->submit(dev->bus->hc, endpoint, request);
}

void usb_pipe_abort(usb_device *dev, uint32_t address)
{
    uint32_t endpoint = dev->pipes[pipe_index(address)];
    if (endpoint != 0u)
        dev->bus->ops->abort(dev->bus->hc, endpoint, dev->gone != 0u ? USB_ERR_GONE : USB_ERR_ABORTED);
}

usb_result usb_control(usb_device *dev, uint32_t request_type, uint32_t request, uint32_t value,
                       uint32_t index, uint32_t buffer, uint32_t length, uint32_t *actual)
{
    if (actual != NULL)
        *actual = 0u;
    if (dev->gone != 0u)
        return USB_ERR_GONE;
    return control_on(dev->bus, dev->pipes[0], request_type, request, value, index, buffer, length, actual);
}

usb_result usb_pipe_clear_halt(usb_device *dev, uint32_t address)
{
    uint32_t index = pipe_index(address);
    uint32_t endpoint = dev->pipes[index];
    usb_result result;

    if (dev->gone != 0u)
        return USB_ERR_GONE;
    if (index == 0u)
        return USB_OK;                  /* a control pipe clears itself */
    if (endpoint == 0u)
        return USB_ERR_INVALID;
    dev->bus->ops->abort(dev->bus->hc, endpoint, USB_ERR_ABORTED);
    result = usb_control(dev, USB_RT_ENDPOINT, USB_REQ_CLEAR_FEATURE, USB_FEATURE_ENDPOINT_HALT, address,
                         0u, 0u, NULL);
    if (result != USB_OK)
        return result;
    return dev->bus->ops->reset_halt(dev->bus->hc, endpoint);
}

/* ---- removing ------------------------------------------------------------------------------------- */
static void remove_at(usb_bus *bus, usb_port *port);

static void free_device(usb_bus *bus, usb_device *dev)
{
    uint32_t i;
    dev->gone = 1u;
    for (i = 0u; i < 32u; i++) {
        uint32_t endpoint = dev->pipes[i];
        if (endpoint != 0u) {
            dev->pipes[i] = 0u;
            bus->ops->endpoint_close(bus->hc, endpoint, USB_ERR_GONE);
        }
    }
    bus->devices[dev->slot] = NULL;
    if (dev->hub != NULL)
        bus->platform.release(bus->platform.context, dev->hub);
    if (dev->config != NULL)
        bus->platform.release(bus->platform.context, dev->config);
    bus->platform.release(bus->platform.context, dev);
}

/* Children first, then: transfers end, the system is told, memory goes back. */
static void remove_device(usb_bus *bus, usb_device *dev)
{
    uint32_t i;
    dev->gone = 1u;                     /* no new transfers, also from the callbacks below */
    if (dev->hub != NULL)
        for (i = 0u; i < dev->hub->port_count; i++)
            remove_at(bus, &dev->hub->ports[i]);
    for (i = 0u; i < 32u; i++)
        if (dev->pipes[i] != 0u)
            bus->ops->abort(bus->hc, dev->pipes[i], USB_ERR_GONE);
    if (dev->announced != 0u && bus->platform.removed != NULL)
        bus->platform.removed(bus->platform.context, dev);
    free_device(bus, dev);
}

static void remove_at(usb_bus *bus, usb_port *port)
{
    usb_device *dev = port->device;
    if (dev != NULL) {
        port->device = NULL;
        remove_device(bus, dev);
    }
}

/* ---- hubs ----------------------------------------------------------------------------------------- */
static void hub_status_done(usb_request *request)
{
    usb_device *dev = (usb_device *)request->context;
    usb_hub *hub = dev->hub;
    uint32_t i;

    hub->pending = 0u;
    if (request->result == USB_OK) {
        const uint8_t *bits = dev->bus->dma + STATUS_AREA + 8u * dev->slot;
        for (i = 0u; i < request->actual && i < 4u; i++)
            hub->changes |= (uint32_t)bits[i] << (8u * i);
        hub->errors = 0u;
    } else if (request->result != USB_ERR_ABORTED && request->result != USB_ERR_GONE) {
        hub->errors++;
    }
}

static void hub_listen(usb_device *dev)
{
    usb_hub *hub = dev->hub;
    usb_request *r = &hub->status;

    if (hub->pending != 0u || hub->errors >= ENUMERATION_TRIES || dev->gone != 0u)
        return;
    if (hub->errors != 0u && usb_pipe_clear_halt(dev, hub->endpoint) != USB_OK) {
        hub->errors++;
        return;
    }
    r->bus = dev->bus->dma_bus + STATUS_AREA + 8u * dev->slot;
    r->pages = NULL;
    r->length = hub->port_count / 8u + 1u;
    r->flags = USB_XFER_SHORT_OK;
    r->done = hub_status_done;
    r->context = dev;
    hub->pending = 1u;
    if (usb_pipe_submit(dev, hub->endpoint, r) != USB_OK)
        hub->pending = 0u;
}

static const usb_endpoint_desc *find_status_endpoint(const usb_device *dev)
{
    uint32_t offset = 0u;
    const uint8_t *d;
    while ((d = usb_next_descriptor(dev->config, dev->config_length, &offset)) != NULL) {
        if (d[1] == USB_DESC_ENDPOINT && d[0] >= USB_ENDPOINT_DESC_SIZE && (d[2] & USB_DIR_IN) != 0u
            && (d[3] & 3u) == USB_TYPE_INTERRUPT)
            return (const usb_endpoint_desc *)(const void *)d;
    }
    return NULL;
}

static void hub_power_ports(usb_bus *bus, usb_device *dev)
{
    uint32_t port;
    for (port = 1u; port <= dev->hub->port_count; port++)
        port_feature(bus, dev, port, USB_PORT_POWER, 1);
    delay(bus, dev->hub->power_good_ms + DEBOUNCE_STABLE_MS);
}

static usb_result hub_start(usb_bus *bus, usb_device *dev)
{
    const usb_endpoint_desc *endpoint = find_status_endpoint(dev);
    usb_hub *hub;
    uint32_t ports;
    usb_result result;

    if (endpoint == NULL)
        return USB_ERR_PROTOCOL;
    result = read_in(bus, dev->pipes[0], USB_DIR_IN | USB_RT_CLASS, USB_REQ_GET_DESCRIPTOR,
                     USB_DESC_HUB << 8, 0u, (uint32_t)sizeof(usb_hub_desc), 7u);
    if (result != USB_OK)
        return result;
    ports = bus->dma[2];
    if (bus->dma[1] != USB_DESC_HUB || ports == 0u)
        return USB_ERR_PROTOCOL;
    hub = (usb_hub *)bus->platform.allocate(bus->platform.context, (uint32_t)sizeof *hub);
    if (hub == NULL)
        return USB_ERR_NO_MEMORY;
    zero(hub, (uint32_t)sizeof *hub);
    dev->hub = hub;
    hub->port_count = ports > USB_MAX_PORTS ? USB_MAX_PORTS : ports;
    hub->power_good_ms = 2u * bus->dma[5];
    hub->endpoint = endpoint->bEndpointAddress;
    /* self-powered: says so, and its own supply is there (USB 11.24.2.6) */
    result = read_in(bus, dev->pipes[0], USB_DIR_IN | USB_RT_CLASS, USB_REQ_GET_STATUS, 0u, 0u, 4u, 4u);
    if (result != USB_OK)
        return result;
    hub->self_powered = (((const usb_config_desc *)(const void *)dev->config)->bmAttributes
                         & USB_CONFIG_SELF_POWERED) != 0u && (bus->dma[0] & 1u) == 0u ? 1u : 0u;
    result = usb_pipe_open(dev, endpoint);
    if (result != USB_OK)
        return result;
    hub_power_ports(bus, dev);
    hub->changes = ((1u << hub->port_count) - 1u) << 1;     /* look at every port once */
    hub_listen(dev);
    return USB_OK;
}

/* ---- enumeration (USB 9.1.2) ---------------------------------------------------------------------- */
static usb_result debounce(usb_bus *bus, usb_device *hub, uint32_t port)
{
    uint32_t total, stable = 0u, status = 0u;
    for (total = 0u; total < DEBOUNCE_LIMIT_MS; total += DEBOUNCE_STEP_MS) {
        usb_result result;
        delay(bus, DEBOUNCE_STEP_MS);
        result = port_get(bus, hub, port, &status);
        if (result != USB_OK)
            return result;
        if ((status & USB_PORT_BIT(USB_C_PORT_CONNECTION)) != 0u) {
            port_feature(bus, hub, port, USB_C_PORT_CONNECTION, 0);
            stable = 0u;
        } else {
            stable += DEBOUNCE_STEP_MS;
        }
        if (stable >= DEBOUNCE_STABLE_MS)
            return (status & USB_PORT_BIT(USB_PORT_CONNECTION)) != 0u ? USB_OK : USB_ERR_GONE;
    }
    return USB_ERR_TIMEOUT;
}

static usb_result reset_port(usb_bus *bus, usb_device *hub, uint32_t port, usb_speed *speed)
{
    uint32_t pulses = hub == NULL ? ROOT_RESET_PULSES : 1u;
    uint32_t step = hub == NULL ? 1u : 10u;
    uint32_t status = 0u, pulse, tries;
    usb_result result;

    /* between two pulses of a root port less than 3 ms may pass (USB 7.1.7.5, TRHRSI): no waiting there */
    for (pulse = 0u; pulse < pulses; pulse++) {
        port_feature(bus, hub, port, USB_PORT_RESET, 1);
        for (tries = 0u; ; tries++) {
            if (tries >= 100u)
                return USB_ERR_TIMEOUT;
            delay(bus, step);
            result = port_get(bus, hub, port, &status);
            if (result != USB_OK)
                return result;
            if ((status & USB_PORT_BIT(USB_PORT_CONNECTION)) == 0u)
                return USB_ERR_GONE;
            if ((status & USB_PORT_BIT(USB_C_PORT_RESET)) != 0u)
                break;
        }
        port_feature(bus, hub, port, USB_C_PORT_RESET, 0);
    }
    result = port_get(bus, hub, port, &status);
    if (result != USB_OK)
        return result;
    if ((status & USB_PORT_BIT(USB_PORT_ENABLE)) == 0u)
        return USB_ERR_PROTOCOL;
    *speed = (status & USB_PORT_BIT(USB_PORT_LOW_SPEED)) != 0u ? USB_SPEED_LOW : USB_SPEED_FULL;
    delay(bus, RECOVERY_MS);
    return USB_OK;
}

static uint32_t free_address(usb_bus *bus)
{
    uint32_t tries, i;
    for (tries = 0u; tries < 127u; tries++) {
        uint32_t address = bus->next_address;
        bus->next_address = address >= 127u ? 1u : address + 1u;
        for (i = 0u; i < USB_MAX_DEVICES; i++)
            if (bus->devices[i] != NULL && bus->devices[i]->address == address)
                break;
        if (i == USB_MAX_DEVICES)
            return address;
    }
    return 0u;
}

/* Take the first configuration the port can supply (USB 7.2.1). */
static usb_result choose_configuration(usb_bus *bus, usb_device *dev, uint32_t *index, uint32_t *length)
{
    uint32_t i, count = dev->descriptor.bNumConfigurations;
    if (count == 0u)
        return USB_ERR_PROTOCOL;
    for (i = 0u; i < count && i < 8u; i++) {
        const usb_config_desc *c = (const usb_config_desc *)(const void *)bus->dma;
        uint32_t total, need;
        usb_result result = read_in(bus, dev->pipes[0], USB_DIR_IN, USB_REQ_GET_DESCRIPTOR,
                                    (USB_DESC_CONFIGURATION << 8) | i, 0u, USB_CONFIG_DESC_SIZE,
                                    USB_CONFIG_DESC_SIZE);
        if (result != USB_OK)
            return result;
        total = usb_le16(c->wTotalLength);
        if (c->bDescriptorType != USB_DESC_CONFIGURATION || total < USB_CONFIG_DESC_SIZE
            || total > USB_CONFIG_MAX)
            return USB_ERR_PROTOCOL;
        need = 2u * c->bMaxPower;
        /* a bus-powered hub feeds four ports and itself: it needs a full 500 mA port (USB 7.2.1.1) */
        if (dev->descriptor.bDeviceClass == USB_CLASS_HUB && (c->bmAttributes & USB_CONFIG_SELF_POWERED) == 0u
            && dev->budget_ma < 500u)
            continue;
        if (need <= dev->budget_ma) {
            *index = i;
            *length = total;
            return USB_OK;
        }
    }
    return USB_ERR_POWER;
}

static usb_result configure(usb_bus *bus, usb_device *dev)
{
    const usb_device_desc *d = (const usb_device_desc *)(const void *)bus->dma;
    uint32_t max_packet, address, index = 0u, length = 0u, actual = 0u;
    usb_result result;

    result = open_control(bus, dev, 0u, 8u);
    if (result != USB_OK)
        return result;
    result = read_in(bus, dev->pipes[0], USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, USB_DESC_DEVICE << 8, 0u, 8u, 8u);
    if (result != USB_OK)
        return result;
    max_packet = d->bMaxPacketSize0;
    if (d->bDescriptorType != USB_DESC_DEVICE
        || (max_packet != 8u && max_packet != 16u && max_packet != 32u && max_packet != 64u)
        || (dev->speed == USB_SPEED_LOW && max_packet != 8u))
        return USB_ERR_PROTOCOL;
    address = free_address(bus);
    if (address == 0u)
        return USB_ERR_NO_MEMORY;
    result = control_on(bus, dev->pipes[0], 0u, USB_REQ_SET_ADDRESS, address, 0u, 0u, 0u, &actual);
    if (result != USB_OK)
        return result;
    delay(bus, ADDRESS_SETTLE_MS);
    bus->ops->endpoint_close(bus->hc, dev->pipes[0], USB_ERR_ABORTED);
    dev->pipes[0] = 0u;
    dev->address = (uint8_t)address;
    result = open_control(bus, dev, address, max_packet);
    if (result != USB_OK)
        return result;

    result = read_in(bus, dev->pipes[0], USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, USB_DESC_DEVICE << 8, 0u,
                     USB_DEVICE_DESC_SIZE, USB_DEVICE_DESC_SIZE);
    if (result != USB_OK)
        return result;
    copy(&dev->descriptor, bus->dma, USB_DEVICE_DESC_SIZE);
    if (dev->descriptor.bDeviceClass == USB_CLASS_HUB && dev->depth >= USB_MAX_HUB_DEPTH)
        return USB_ERR_INVALID;         /* reported as USB_PROBLEM_TOO_DEEP */

    result = choose_configuration(bus, dev, &index, &length);
    if (result != USB_OK)
        return result;
    result = read_in(bus, dev->pipes[0], USB_DIR_IN, USB_REQ_GET_DESCRIPTOR,
                     (USB_DESC_CONFIGURATION << 8) | index, 0u, length, length);
    if (result != USB_OK)
        return result;
    dev->config = (uint8_t *)bus->platform.allocate(bus->platform.context, length);
    if (dev->config == NULL)
        return USB_ERR_NO_MEMORY;
    copy(dev->config, bus->dma, length);
    dev->config_length = length;
    dev->configuration = ((const usb_config_desc *)(const void *)dev->config)->bConfigurationValue;
    result = control_on(bus, dev->pipes[0], 0u, USB_REQ_SET_CONFIGURATION, dev->configuration, 0u, 0u, 0u,
                        &actual);
    if (result != USB_OK)
        return result;
    if (dev->descriptor.bDeviceClass == USB_CLASS_HUB)
        return hub_start(bus, dev);
    return USB_OK;
}

static usb_result try_device(usb_bus *bus, usb_device *hub, uint32_t port, usb_port *state)
{
    usb_device *dev;
    usb_speed speed = USB_SPEED_FULL;
    uint32_t slot;
    usb_result result;

    for (slot = 0u; slot < USB_MAX_DEVICES; slot++)
        if (bus->devices[slot] == NULL)
            break;
    if (slot == USB_MAX_DEVICES)
        return USB_ERR_NO_MEMORY;
    result = reset_port(bus, hub, port, &speed);
    if (result != USB_OK)
        return result;
    dev = (usb_device *)bus->platform.allocate(bus->platform.context, (uint32_t)sizeof *dev);
    if (dev == NULL)
        return USB_ERR_NO_MEMORY;
    zero(dev, (uint32_t)sizeof *dev);
    dev->bus = bus;
    dev->parent = hub;
    dev->port = (uint8_t)port;
    dev->slot = (uint8_t)slot;
    dev->speed = speed;
    dev->depth = (uint8_t)(hub == NULL ? 0u : hub->depth + 1u);
    dev->budget_ma = hub != NULL && hub->hub->self_powered == 0u ? 100u : 500u;
    bus->devices[slot] = dev;

    result = configure(bus, dev);
    if (result != USB_OK) {
        if (result == USB_ERR_INVALID && dev->descriptor.bDeviceClass == USB_CLASS_HUB
            && dev->depth >= USB_MAX_HUB_DEPTH)
            report(bus, USB_PROBLEM_TOO_DEEP, hub, port);
        else if (result == USB_ERR_POWER)
            report(bus, USB_PROBLEM_NO_POWER, hub, port);
        free_device(bus, dev);
        return result;
    }
    state->device = dev;
    dev->announced = 1u;
    if (bus->platform.added != NULL)
        bus->platform.added(bus->platform.context, dev);
    return USB_OK;
}

static void enumerate(usb_bus *bus, usb_device *hub, uint32_t port, usb_port *state)
{
    uint32_t attempt, status = 0u;

    for (attempt = 0u; attempt < ENUMERATION_TRIES; attempt++) {
        usb_result result = debounce(bus, hub, port);
        if (result != USB_OK)
            return;
        result = try_device(bus, hub, port, state);
        if (result == USB_OK) {
            state->over_current = 0u;
            if (hub == NULL)
                bus->trips = 0u;
            else
                hub->hub->trips = 0u;
            return;
        }
        if (bus->ops->alive(bus->hc) == 0u)
            return;
        port_feature(bus, hub, port, USB_PORT_ENABLE, 0);   /* nobody else may answer at address 0 */
        if (result == USB_ERR_POWER || result == USB_ERR_NO_MEMORY || result == USB_ERR_INVALID) {
            state->failed = 1u;
            if (result == USB_ERR_NO_MEMORY)
                report(bus, USB_PROBLEM_NO_RESOURCES, hub, port);
            return;
        }
        if (port_get(bus, hub, port, &status) != USB_OK
            || (status & USB_PORT_BIT(USB_PORT_CONNECTION)) == 0u)
            return;
    }
    state->failed = 1u;
    report(bus, USB_PROBLEM_ENUMERATION, hub, port);
}

static void handle_port(usb_bus *bus, usb_device *hub, uint32_t port)
{
    usb_port *state = hub == NULL ? &bus->root[port - 1u] : &hub->hub->ports[port - 1u];
    uint32_t status = 0u;

    if (port_get(bus, hub, port, &status) != USB_OK)
        return;
    if ((status & USB_PORT_BIT(USB_C_PORT_OVER_CURRENT)) != 0u) {
        port_feature(bus, hub, port, USB_C_PORT_OVER_CURRENT, 0);
        remove_at(bus, state);
        report(bus, USB_PROBLEM_OVER_CURRENT, hub, port);
        if (port_get(bus, hub, port, &status) != USB_OK)
            return;
        /* the condition is over: the port lost its power and gets it back a few times (USB 11.12.5) */
        if ((status & USB_PORT_BIT(USB_PORT_OVER_CURRENT)) == 0u && state->over_current < OVER_CURRENT_LIMIT) {
            state->over_current++;
            state->failed = 0u;
            port_feature(bus, hub, port, USB_PORT_POWER, 1);
            delay(bus, (hub == NULL ? 0u : hub->hub->power_good_ms) + DEBOUNCE_STABLE_MS);
            if (port_get(bus, hub, port, &status) != USB_OK)
                return;
        }
    }
    if ((status & USB_PORT_BIT(USB_C_PORT_CONNECTION)) != 0u) {
        port_feature(bus, hub, port, USB_C_PORT_CONNECTION, 0);
        remove_at(bus, state);
        state->failed = 0u;
        state->errors = 0u;
    }
    if ((status & USB_PORT_BIT(USB_C_PORT_ENABLE)) != 0u) {
        port_feature(bus, hub, port, USB_C_PORT_ENABLE, 0);
        if (state->device != NULL && (status & USB_PORT_BIT(USB_PORT_ENABLE)) == 0u) {
            remove_at(bus, state);                      /* the hub shut a misbehaving device off */
            state->errors++;
            if (state->errors >= ENUMERATION_TRIES) {
                state->failed = 1u;
                report(bus, USB_PROBLEM_ENUMERATION, hub, port);
            }
        }
    }
    if ((status & USB_PORT_BIT(USB_C_PORT_SUSPEND)) != 0u)
        port_feature(bus, hub, port, USB_C_PORT_SUSPEND, 0);
    if ((status & USB_PORT_BIT(USB_C_PORT_RESET)) != 0u)
        port_feature(bus, hub, port, USB_C_PORT_RESET, 0);

    if (port_get(bus, hub, port, &status) != USB_OK)
        return;
    if ((status & USB_PORT_BIT(USB_PORT_CONNECTION)) == 0u) {
        remove_at(bus, state);
        state->failed = 0u;
        return;
    }
    if ((status & USB_PORT_BIT(USB_PORT_OVER_CURRENT)) != 0u || state->device != NULL || state->failed != 0u)
        return;
    enumerate(bus, hub, port, state);
}

/*
 * The hub's own supply came or went (USB 2.0 11.24.2.6, C_HUB_LOCAL_POWER; budgets 7.2.1): what each
 * port may give changes. A device whose configuration no longer fits is taken away and looked at again,
 * which picks a smaller configuration or refuses it; ports that were refused get another try.
 */
static void hub_power_source(usb_bus *bus, usb_device *dev, uint32_t status)
{
    usb_hub *hub = dev->hub;
    uint32_t self_powered, budget, port;

    self_powered = (((const usb_config_desc *)(const void *)dev->config)->bmAttributes
                    & USB_CONFIG_SELF_POWERED) != 0u && (status & 1u) == 0u ? 1u : 0u;
    if (self_powered == hub->self_powered)
        return;
    hub->self_powered = self_powered;
    budget = self_powered != 0u ? 500u : 100u;
    for (port = 1u; port <= hub->port_count; port++) {
        usb_port *state = &hub->ports[port - 1u];
        usb_device *child = state->device;
        if (child != NULL) {
            const usb_config_desc *c = (const usb_config_desc *)(const void *)child->config;
            child->budget_ma = budget;
            if (2u * c->bMaxPower > budget
                || (child->hub != NULL && (c->bmAttributes & USB_CONFIG_SELF_POWERED) == 0u && budget < 500u))
                remove_at(bus, state);
        }
        state->failed = 0u;
        hub->changes |= 1u << port;
    }
}

static void hub_change(usb_bus *bus, usb_device *dev)
{
    uint32_t status, port;
    if (read_in(bus, dev->pipes[0], USB_DIR_IN | USB_RT_CLASS, USB_REQ_GET_STATUS, 0u, 0u, 4u, 4u) != USB_OK)
        return;
    status = usb_le16(bus->dma) | (usb_le16(bus->dma + 2) << 16);
    if ((status & (1u << 16)) != 0u) {          /* C_HUB_LOCAL_POWER */
        (void)control_on(bus, dev->pipes[0], USB_RT_CLASS, USB_REQ_CLEAR_FEATURE, USB_C_HUB_LOCAL_POWER, 0u,
                         0u, 0u, NULL);
        hub_power_source(bus, dev, status);
    }
    if ((status & (1u << 17)) != 0u) {          /* C_HUB_OVER_CURRENT */
        (void)control_on(bus, dev->pipes[0], USB_RT_CLASS, USB_REQ_CLEAR_FEATURE, USB_C_HUB_OVER_CURRENT, 0u,
                         0u, 0u, NULL);
        /* every port has lost its power, without a change bit of its own: what was there is gone, and
         * every port is looked at again (USB 2.0 11.12.5) */
        for (port = 1u; port <= dev->hub->port_count; port++) {
            remove_at(bus, &dev->hub->ports[port - 1u]);
            dev->hub->ports[port - 1u].failed = 0u;
        }
        report(bus, USB_PROBLEM_OVER_CURRENT, dev, 0u);
        if ((status & 2u) == 0u && dev->hub->trips < OVER_CURRENT_LIMIT) {
            dev->hub->trips++;
            hub_power_ports(bus, dev);
            dev->hub->changes |= ((1u << dev->hub->port_count) - 1u) << 1;
        }
    }
}

static uint32_t service_hub(usb_bus *bus, usb_device *dev)
{
    usb_hub *hub = dev->hub;
    uint32_t changes = hub->changes, port;

    hub->changes = 0u;
    if ((changes & 1u) != 0u)
        hub_change(bus, dev);
    for (port = 1u; port <= hub->port_count; port++)
        if ((changes & (1u << port)) != 0u)
            handle_port(bus, dev, port);
    hub_listen(dev);
    return changes != 0u ? 1u : 0u;
}

/* ---- the bus -------------------------------------------------------------------------------------- */
usb_result usb_bus_init(usb_bus *bus, const usb_hc_ops *ops, void *hc, const usb_platform *platform,
                        void *dma, uint32_t dma_bus, uint32_t dma_size)
{
    zero(bus, (uint32_t)sizeof *bus);
    if (dma == NULL || dma_size < USB_BUS_DMA_SIZE)
        return USB_ERR_INVALID;
    bus->ops = ops;
    bus->hc = hc;
    bus->platform.context = platform->context;
    bus->platform.allocate = platform->allocate;
    bus->platform.release = platform->release;
    bus->platform.delay_ms = platform->delay_ms;
    bus->platform.added = platform->added;
    bus->platform.removed = platform->removed;
    bus->platform.problem = platform->problem;
    bus->dma = (uint8_t *)dma;
    bus->dma_bus = dma_bus;
    bus->next_address = 1u;
    return USB_OK;
}

static void remove_all(usb_bus *bus)
{
    uint32_t i;
    for (i = 0u; i < USB_MAX_PORTS; i++)
        remove_at(bus, &bus->root[i]);
}

/* A root hub that reports over-current for all its ports together (OpenHCI 7.4.3). */
static void root_over_current(usb_bus *bus)
{
    uint32_t status = bus->ops->port_status(bus->hc, 0u);
    uint32_t port;

    if ((status & (1ul << 17)) == 0u)
        return;
    bus->ops->port_feature(bus->hc, 0u, USB_C_HUB_OVER_CURRENT, 0);
    remove_all(bus);
    report(bus, USB_PROBLEM_OVER_CURRENT, NULL, 0u);
    if ((status & 2u) == 0u && bus->trips < OVER_CURRENT_LIMIT) {
        bus->trips++;
        for (port = 1u; port <= bus->ops->port_count(bus->hc) && port <= USB_MAX_PORTS; port++) {
            bus->root[port - 1u].failed = 0u;
            bus->ops->port_feature(bus->hc, port, USB_PORT_POWER, 1);
        }
        delay(bus, DEBOUNCE_STABLE_MS);
    }
}

void usb_bus_poll(usb_bus *bus)
{
    uint32_t pass, i, work;

    if (bus->busy != 0u || bus->dead != 0u)
        return;
    bus->busy = 1u;
    bus->ops->process(bus->hc);
    if (bus->ops->alive(bus->hc) != 0u && bus->ops->take_port_change(bus->hc) != 0u) {
        root_over_current(bus);
        for (i = 1u; i <= bus->ops->port_count(bus->hc) && i <= USB_MAX_PORTS; i++)
            handle_port(bus, NULL, i);
    }
    for (pass = 0u, work = 1u; work != 0u && pass < 8u; pass++) {
        work = 0u;
        for (i = 0u; i < USB_MAX_DEVICES && bus->ops->alive(bus->hc) != 0u; i++) {
            usb_device *dev = bus->devices[i];
            if (dev != NULL && dev->hub != NULL && dev->gone == 0u)
                work |= service_hub(bus, dev);
        }
    }
    if (bus->ops->alive(bus->hc) == 0u) {
        remove_all(bus);
        bus->dead = 1u;
        report(bus, USB_PROBLEM_CONTROLLER, NULL, 0u);
    }
    bus->busy = 0u;
}

void usb_bus_shutdown(usb_bus *bus)
{
    bus->busy = 1u;
    remove_all(bus);
    bus->busy = 0u;
    bus->dead = 1u;
}
