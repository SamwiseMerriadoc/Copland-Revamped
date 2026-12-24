/*
 * usb_test_model.h: a small OpenHCI 1.0a card, root hub, external hubs and USB devices for
 * test_usb_host.c. Written from the specifications, to check the driver core; it is not the project's
 * emulated card. It reads and writes "bus memory" byte by byte, little-endian, so it gives the same
 * answers on a big-endian and a little-endian host.
 *
 * The card works like a real one in one respect that matters: it picks what it will do at the start of a
 * frame and does it at the end. Software that changes an endpoint without waiting for the next frame is
 * caught (gViolations).
 */
#ifndef USB_TEST_MODEL_H
#define USB_TEST_MODEL_H

#define BUS_BASE      0x00100000u
#ifndef MEM_SIZE
#define MEM_SIZE      (256u * 1024u)
#endif
#define MEM_OHCI      0u
#define MEM_USBBUS    4096u
#define MEM_DATA      16384u
#define ROOT_PORTS    2u
#define HUB_PORTS     4u
#define MAX_DEVICES   48u
#define DEVICE_BUFFER 66000u

static uint8_t  gRawMem[MEM_SIZE + 4096u];
static uint8_t *gMem;
static uint32_t gViolations, gToggleErrors, gModelFrames;
static uint32_t gDelayInterrupt[8];

static void violation(const char *what)
{
    gViolations++;
    t_print("MODEL VIOLATION: ");
    t_print(what);
    t_print("\n");
}

static uint8_t *bus_ptr(uint32_t address, uint32_t length)
{
    if (address < BUS_BASE || address - BUS_BASE > MEM_SIZE - length) {
        violation("card access outside memory");
        return gMem;
    }
    return gMem + (address - BUS_BASE);
}

static uint32_t rd(uint32_t address)
{
    const uint8_t *p = bus_ptr(address, 4u);
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr(uint32_t address, uint32_t value)
{
    uint8_t *p = bus_ptr(address, 4u);
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

/* ---- devices -------------------------------------------------------------------------------------- */
enum { KIND_DISK = 1, KIND_KEYBOARD, KIND_HUB };

typedef struct Dev {
    int      used, kind, low, connected;
    struct Dev *parent;             /* NULL: on a root port */
    uint32_t port;
    uint32_t address, configuration;
    uint32_t max_power;             /* units of 2 mA */
    uint32_t self_powered;
    uint32_t nports;
    struct Dev *child[HUB_PORTS];
    uint32_t status[HUB_PORTS], change[HUB_PORTS], reset_left[HUB_PORTS];
    uint32_t hub_status, hub_change;
    /* default pipe */
    uint8_t  setup[8], response[128];
    uint32_t response_length, response_pos, control_toggle, control_stall;
    uint32_t silent_setups;         /* this many SETUPs get no answer */
    uint32_t control_nak;           /* data and status stages are NAKed for ever */
    /* other endpoints: index number * 2 + in */
    uint32_t toggle[32], halted[32];
    uint32_t out_length, out_limit; /* NAK once this much has arrived (0: never) */
    uint32_t out_short;             /* packets shorter than 64 bytes: each ends a transfer for a device */
    uint32_t in_length, in_pos;
    uint8_t  out[DEVICE_BUFFER], in[DEVICE_BUFFER];
} Dev;

static Dev gDevs[MAX_DEVICES];

static Dev *dev_new(int kind, int low)
{
    uint32_t i;
    for (i = 0u; i < MAX_DEVICES; i++)
        if (!gDevs[i].used) {
            Dev *d = &gDevs[i];
            memset(d, 0, sizeof *d);
            d->used = 1;
            d->kind = kind;
            d->low = low;
            d->max_power = 25u;
            d->self_powered = 1u;
            d->nports = kind == KIND_HUB ? HUB_PORTS : 0u;
            return d;
        }
    violation("out of model devices");
    return &gDevs[0];
}

static void dev_bus_reset(Dev *d)
{
    uint32_t i;
    d->address = 0u;
    d->configuration = 0u;
    d->control_stall = 0u;
    d->response_length = d->response_pos = 0u;
    for (i = 0u; i < 32u; i++)
        d->toggle[i] = d->halted[i] = 0u;
    for (i = 0u; i < HUB_PORTS; i++)
        d->status[i] = d->change[i] = d->reset_left[i] = 0u;
}

/* ---- root hub and registers ----------------------------------------------------------------------- */
typedef struct Card {
    uint32_t revision, control, command, status, enable, hcca, control_head, bulk_head, done_head;
    uint32_t fm_remaining;
    uint32_t control_current, bulk_current, fm_interval, fm_number, periodic_start, ls_threshold;
    uint32_t rh_a, rh_b, rh_status;
    uint32_t port[ROOT_PORTS], reset_left[ROOT_PORTS];
    Dev     *child[ROOT_PORTS];
    uint32_t done_delay, microseconds, gone, bus_resets;
    uint32_t shorted, power_ons;    /* shorted: port mask that trips as soon as it gets power */
} Card;

static Card gCard;

#define ST_CONNECT   0x00001u
#define ST_ENABLE    0x00002u
#define ST_SUSPEND   0x00004u
#define ST_OVERCUR   0x00008u
#define ST_RESET     0x00010u
#define ST_POWER     0x00100u
#define ST_LOWSPEED  0x00200u

static void port_connect(uint32_t *status, uint32_t *change, const Dev *d)
{
    if (d != NULL && (*status & ST_POWER) != 0u && (*status & ST_OVERCUR) == 0u) {
        *status |= ST_CONNECT | (d->low ? ST_LOWSPEED : 0u);
        *change |= 1u;
    }
}

static void root_port_event(uint32_t i, uint32_t before)
{
    if ((gCard.port[i] >> 16) != (before >> 16))
        gCard.status |= 0x40u;          /* RootHubStatusChange */
}

/* ---- plugging ------------------------------------------------------------------------------------- */
static void plug(Dev *parent, uint32_t port, Dev *d)
{
    d->parent = parent;
    d->port = port;
    d->connected = 1;
    dev_bus_reset(d);
    if (parent == NULL) {
        uint32_t i = (port - 1u) % ROOT_PORTS;
        uint32_t low = gCard.port[i] & 0xFFFFu, high = gCard.port[i] >> 16;
        uint32_t before = gCard.port[i];
        gCard.child[i] = d;
        port_connect(&low, &high, d);
        gCard.port[i] = low | (high << 16);
        root_port_event(i, before);
    } else {
        parent->child[port - 1u] = d;
        port_connect(&parent->status[port - 1u], &parent->change[port - 1u], d);
    }
}

static void unplug(Dev *d)
{
    uint32_t i = (d->port - 1u) % (d->parent == NULL ? ROOT_PORTS : HUB_PORTS);
    if (!d->connected)
        return;
    d->connected = 0;
    if (d->parent == NULL) {
        uint32_t before = gCard.port[i];
        gCard.child[i] = NULL;
        if (before & ST_CONNECT) {
            gCard.port[i] &= ~(ST_CONNECT | ST_ENABLE | ST_RESET | ST_LOWSPEED);
            gCard.port[i] |= 1u << 16;
            root_port_event(i, before);
        }
        gCard.reset_left[i] = 0u;
    } else {
        d->parent->child[i] = NULL;
        if (d->parent->status[i] & ST_CONNECT) {
            d->parent->status[i] &= ~(ST_CONNECT | ST_ENABLE | ST_RESET | ST_LOWSPEED);
            d->parent->change[i] |= 1u;
        }
        d->parent->reset_left[i] = 0u;
    }
}

static void over_current(Dev *parent, uint32_t port, int on)
{
    uint32_t i = port - 1u;
    if (parent == NULL) {
        uint32_t before = gCard.port[i];
        if (on) {
            gCard.port[i] &= ~(ST_CONNECT | ST_ENABLE | ST_POWER | ST_LOWSPEED);
            gCard.port[i] |= ST_OVERCUR | (1u << 19) | (1u << 16);
        } else {
            gCard.port[i] &= ~ST_OVERCUR;
            gCard.port[i] |= 1u << 19;
        }
        root_port_event(i, before ^ 0x80000000u);
    } else {
        if (on) {
            parent->status[i] &= ~(ST_CONNECT | ST_ENABLE | ST_POWER | ST_LOWSPEED);
            parent->status[i] |= ST_OVERCUR;
            parent->change[i] |= (1u << 3) | 1u;
        } else {
            parent->status[i] &= ~ST_OVERCUR;
            parent->change[i] |= 1u << 3;
        }
    }
}

/* The root hub's common over-current (all ports lose power). */
static void global_over_current(int on)
{
    uint32_t i;
    if (on) {
        for (i = 0u; i < ROOT_PORTS; i++) {
            gCard.port[i] &= ~(ST_CONNECT | ST_ENABLE | ST_POWER | ST_LOWSPEED);
            gCard.port[i] |= 1u << 16;
        }
        gCard.rh_status |= 0x00020002u;
    } else {
        gCard.rh_status = (gCard.rh_status & ~2u) | 0x00020000u;
    }
    gCard.status |= 0x40u;
}

/* An external hub's common over-current: all ports lose power, no port change bit (USB 2.0 11.12.5). */
static void hub_over_current(Dev *hub, int on)
{
    uint32_t i;
    if (on) {
        for (i = 0u; i < hub->nports; i++)
            hub->status[i] = 0u;
        hub->hub_status |= 2u;
    } else {
        hub->hub_status &= ~2u;
    }
    hub->hub_change |= 2u;
}

/* The hub's own power supply is unplugged (lost) or plugged in again. */
static void hub_local_power(Dev *hub, int lost)
{
    hub->hub_status = lost ? hub->hub_status | 1u : hub->hub_status & ~1u;
    hub->hub_change |= 1u;
}

/* ---- which device hears a packet ------------------------------------------------------------------ */
static int reachable(const Dev *d)
{
    while (d != NULL) {
        uint32_t status;
        if (!d->connected)
            return 0;
        status = d->parent == NULL ? gCard.port[d->port - 1u] : d->parent->status[d->port - 1u];
        if ((status & ST_ENABLE) == 0u || (status & ST_RESET) != 0u)
            return 0;
        d = d->parent;
    }
    return 1;
}

static Dev *device_at(uint32_t address)
{
    Dev *found = NULL;
    uint32_t i;
    for (i = 0u; i < MAX_DEVICES; i++)
        if (gDevs[i].used && gDevs[i].address == address && reachable(&gDevs[i])) {
            if (found != NULL)
                violation("two devices answer the same address");
            found = &gDevs[i];
        }
    return found;
}

/* ---- descriptors ---------------------------------------------------------------------------------- */
static uint32_t device_descriptor(const Dev *d, uint8_t *out)
{
    static const uint8_t base[18] = { 18, 1, 0x10, 0x01, 0, 0, 0, 8, 0x34, 0x12, 0x78, 0x56, 0, 1, 0, 0, 0, 1 };
    memcpy(out, base, 18u);
    out[4] = (uint8_t)(d->kind == KIND_HUB ? 9u : 0u);
    out[7] = (uint8_t)(d->low || d->kind == KIND_HUB ? 8u : 64u);
    return 18u;
}

static uint32_t config_descriptor(const Dev *d, uint8_t *out)
{
    uint32_t n = 9u, endpoints = d->kind == KIND_DISK ? 2u : 1u;
    uint8_t *p;
    static const uint8_t head[9] = { 9, 2, 0, 0, 1, 1, 0, 0x80, 0 };
    memcpy(out, head, 9u);
    if (d->self_powered)
        out[7] = 0xC0u;
    out[8] = (uint8_t)d->max_power;
    p = out + n;
    p[0] = 9; p[1] = 4; p[2] = 0; p[3] = 0; p[4] = (uint8_t)endpoints;
    p[5] = (uint8_t)(d->kind == KIND_HUB ? 9u : d->kind == KIND_DISK ? 8u : 3u);
    p[6] = p[7] = p[8] = 0;
    n += 9u;
    p = out + n;
    if (d->kind == KIND_DISK) {
        static const uint8_t bulk[14] = { 7, 5, 0x81, 2, 64, 0, 0, 7, 5, 0x02, 2, 64, 0, 0 };
        memcpy(p, bulk, 14u);
        n += 14u;
    } else {
        static const uint8_t interrupt[7] = { 7, 5, 0x81, 3, 8, 0, 10 };
        memcpy(p, interrupt, 7u);
        if (d->kind == KIND_HUB) {
            p[4] = 1;
            p[6] = 32;
        }
        n += 7u;
    }
    out[2] = (uint8_t)n;
    return n;
}

/* ---- the default pipe ----------------------------------------------------------------------------- */
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void control_setup(Dev *d)
{
    const uint8_t *s = d->setup;
    uint32_t type = s[0], request = s[1], value = s[2] | (s[3] << 8), index = s[4] | (s[5] << 8);
    uint32_t length = s[6] | (s[7] << 8), n = 0u;

    d->control_toggle = 1u;
    d->control_stall = 0u;
    d->response_pos = 0u;
    if (type == 0x80u && request == 6u && value == 0x0100u)
        n = device_descriptor(d, d->response);
    else if (type == 0x80u && request == 6u && value == 0x0200u)
        n = config_descriptor(d, d->response);
    else if (type == 0xA0u && request == 6u && value == 0x2900u && d->kind == KIND_HUB) {
        uint8_t hub[9] = { 9, 0x29, HUB_PORTS, 0, 0, 10, 50, 0, 0xFF };
        memcpy(d->response, hub, 9u);
        n = 9u;
    } else if (type == 0xA0u && request == 0u && d->kind == KIND_HUB) {
        put32(d->response, d->hub_status | (d->hub_change << 16));
        n = 4u;
    } else if (type == 0xA3u && request == 0u && d->kind == KIND_HUB && index >= 1u && index <= d->nports) {
        put32(d->response, d->status[index - 1u] | (d->change[index - 1u] << 16));
        n = 4u;
    } else if (!((type == 0x00u && (request == 5u || request == 9u)) || (type == 0x02u && request == 1u)
                 || (d->kind == KIND_HUB && (type == 0x23u || type == 0x20u) && (request == 1u || request == 3u)))) {
        d->control_stall = 1u;
    }
    d->response_length = n < length ? n : length;
}

/* A request without a data stage takes effect at its status stage. */
static void control_status(Dev *d)
{
    const uint8_t *s = d->setup;
    uint32_t type = s[0], request = s[1], value = s[2] | (s[3] << 8), index = s[4] | (s[5] << 8);

    if (type == 0x00u && request == 5u) {
        d->address = value;
    } else if (type == 0x00u && request == 9u) {
        uint32_t i;
        d->configuration = value;
        for (i = 0u; i < 32u; i++)
            d->toggle[i] = d->halted[i] = 0u;
    } else if (type == 0x02u && request == 1u && value == 0u) {
        uint32_t i = (index & 0x0Fu) * 2u + ((index & 0x80u) != 0u ? 1u : 0u);
        d->halted[i] = 0u;
        d->toggle[i] = 0u;
    } else if (type == 0x20u && request == 1u) {
        d->hub_change &= ~(1u << value);
    } else if (type == 0x23u && index >= 1u && index <= d->nports) {
        uint32_t i = index - 1u;
        if (request == 3u) {
            if (value == 8u && !(d->status[i] & ST_POWER)) {
                d->status[i] |= ST_POWER;
                port_connect(&d->status[i], &d->change[i], d->child[i]);
            } else if (value == 4u && (d->status[i] & ST_CONNECT)) {
                d->status[i] = (d->status[i] | ST_RESET) & ~ST_ENABLE;
                d->reset_left[i] = 10u;
            }
        } else {
            if (value >= 16u)
                d->change[i] &= ~(1u << (value - 16u));
            else if (value == 1u)
                d->status[i] &= ~ST_ENABLE;
        }
    }
}

/* ---- one transaction: 0 ACK, 1 NAK, 2 STALL, 3 no answer ------------------------------------------- */
#define PID_SETUP 0u
#define PID_OUT   1u
#define PID_IN    2u

static int transaction(Dev *d, uint32_t ep, uint32_t pid, uint32_t toggle, uint8_t *data, uint32_t *n,
                       uint32_t max_packet)
{
    uint32_t i = ep * 2u + (pid == PID_IN ? 1u : 0u), length = *n;

    if (ep == 0u) {
        if (pid == PID_SETUP) {
            if (d->silent_setups > 0u) {
                d->silent_setups--;
                return 3;
            }
            if (toggle != 0u || length != 8u)
                violation("bad SETUP");
            memcpy(d->setup, data, 8u);
            control_setup(d);
            return 0;
        }
        if (d->control_nak != 0u)
            return 1;
        if (d->control_stall)
            return 2;
        if (pid == PID_IN && (d->setup[0] & 0x80u) != 0u) {          /* data stage */
            uint32_t left = d->response_length - d->response_pos;
            uint32_t packet = d->low || d->kind == KIND_HUB ? 8u : 64u;
            if (toggle != d->control_toggle)
                gToggleErrors++;
            *n = left < packet ? left : packet;
            if (*n > max_packet)
                violation("endpoint packet size smaller than the device's");
            memcpy(data, d->response + d->response_pos, *n);
            d->response_pos += *n;
            d->control_toggle ^= 1u;
            return 0;
        }
        if (toggle != 1u)
            gToggleErrors++;
        if (pid == PID_IN) {
            *n = 0u;
            control_status(d);
        }
        return 0;
    }
    if (d->configuration == 0u)
        return 3;
    if (d->halted[i])
        return 2;
    if (pid == PID_OUT) {
        if (d->out_limit != 0u && d->out_length >= d->out_limit)
            return 1;
        if (toggle != d->toggle[i]) {
            gToggleErrors++;
            return 0;
        }
        if (d->out_length + length > DEVICE_BUFFER) {
            violation("device buffer full");
            return 1;
        }
        memcpy(d->out + d->out_length, data, length);
        if (length < 64u)
            d->out_short++;
        d->out_length += length;
    } else if (d->kind == KIND_HUB) {
        uint32_t p, bits = d->hub_change ? 1u : 0u;
        for (p = 0u; p < d->nports; p++)
            if (d->change[p])
                bits |= 2u << p;
        if (bits == 0u)
            return 1;
        if (toggle != d->toggle[i])
            gToggleErrors++;
        data[0] = (uint8_t)bits;
        *n = 1u;
    } else {
        uint32_t left = d->in_length - d->in_pos;
        if (left == 0u)
            return 1;
        if (toggle != d->toggle[i])
            gToggleErrors++;
        *n = left < max_packet ? left : max_packet;
        memcpy(data, d->in + d->in_pos, *n);
        d->in_pos += *n;
    }
    d->toggle[i] ^= 1u;
    return 0;
}

/* ---- transfer lists ------------------------------------------------------------------------------- */
typedef struct Latch { uint32_t ed, td, type; } Latch;
static Latch    gLatch[96];
static uint32_t gLatched;

static void retire_td(uint32_t ed, uint32_t td, uint32_t cc, uint32_t carry)
{
    uint32_t control = rd(td), delay = (control >> 21) & 7u, next = rd(td + 8u);
    wr(td, (control & 0x0FFFFFFFu) | (cc << 28));
    wr(ed + 8u, (next & 0xFFFFFFF0u) | (carry << 1) | (cc != 0u ? 1u : 0u));
    wr(td + 8u, gCard.done_head);
    gCard.done_head = td;
    if (cc != 0u)
        delay = 0u;
    else
        gDelayInterrupt[delay]++;       /* as the driver wrote it, for descriptors without an error */
    if (delay < gCard.done_delay)
        gCard.done_delay = delay;
}

static uint32_t page_address(uint32_t cbp, uint32_t be, uint32_t offset)
{
    uint32_t a = cbp + offset;
    if ((a ^ cbp) & 0xFFFFF000u)
        a = (be & 0xFFFFF000u) | (a & 0xFFFu);
    return a;
}

static void serve(const Latch *l)
{
    uint32_t ed = l->ed, budget = l->type == 3u ? 1u : l->type == 0u ? 8u : 12u;

    if (l->td != (rd(ed + 8u) & 0xFFFFFFF0u)) {
        violation("an endpoint the card was working on was changed without waiting for the frame");
        return;
    }
    while (budget-- > 0u) {
        uint32_t ec = rd(ed), head = rd(ed + 8u), td, control, cbp, be, left, direction, toggle, mps;
        uint32_t n, i, ep, carry;
        uint8_t packet[64];
        Dev *d;
        int answer;

        if ((head & 1u) != 0u || (head & 0xFFFFFFF0u) == (rd(ed + 4u) & 0xFFFFFFF0u))
            return;
        td = head & 0xFFFFFFF0u;
        control = rd(td);
        cbp = rd(td + 4u);
        be = rd(td + 12u);
        direction = (ec >> 11) & 3u;
        direction = direction == 1u ? PID_OUT : direction == 2u ? PID_IN : (control >> 19) & 3u;
        toggle = (control & (2u << 24)) ? (control >> 24) & 1u : (head >> 1) & 1u;
        carry = toggle;
        mps = (ec >> 16) & 0x7FFu;
        ep = (ec >> 7) & 0xFu;
        if (cbp == 0u)
            left = 0u;
        else if (((cbp ^ be) & 0xFFFFF000u) == 0u)
            left = be - cbp + 1u;
        else
            left = 4096u - (cbp & 0xFFFu) + (be & 0xFFFu) + 1u;
        if (left > 8192u || mps > 64u) {
            violation("impossible descriptor");
            return;
        }
        d = device_at(ec & 0x7Fu);
        if (d == NULL) {
            retire_td(ed, td, 5u, carry);
            return;
        }
        if ((int)((ec >> 13) & 1u) != d->low)
            violation("wrong speed bit");
        n = left < mps ? left : mps;
        if (direction != PID_IN)
            for (i = 0u; i < n; i++)
                packet[i] = *bus_ptr(page_address(cbp, be, i), 1u);
        answer = transaction(d, ep, direction, toggle, packet, &n, mps);
        if (answer == 1)
            return;
        if (answer == 2) {
            retire_td(ed, td, 4u, carry);
            return;
        }
        if (answer == 3) {
            retire_td(ed, td, 5u, carry);
            return;
        }
        if (direction == PID_IN) {
            if (n > left) {
                retire_td(ed, td, 8u, carry);
                return;
            }
            for (i = 0u; i < n; i++)
                *bus_ptr(page_address(cbp, be, i), 1u) = packet[i];
        }
        carry = toggle ^ 1u;
        control = (control & ~(3u << 24)) | ((2u | carry) << 24);
        wr(td, control);
        if (n == left) {
            wr(td + 4u, 0u);
            retire_td(ed, td, 0u, carry);
            continue;
        }
        wr(td + 4u, page_address(cbp, be, n));
        if (direction == PID_IN && n < mps) {
            retire_td(ed, td, (control & 0x00040000u) ? 0u : 9u, carry);
            if (!(control & 0x00040000u))
                return;
            continue;
        }
    }
}

static void latch_list(uint32_t ed, uint32_t type)
{
    uint32_t guard = 0u;
    while (ed != 0u && guard++ < 64u) {
        uint32_t control, head;
        if (ed & 15u)
            violation("endpoint descriptor not aligned");
        control = rd(ed);
        head = rd(ed + 8u);
        if (!(control & 0x4000u) && !(head & 1u) && (head & 0xFFFFFFF0u) != (rd(ed + 4u) & 0xFFFFFFF0u)
            && gLatched < 96u) {
            gLatch[gLatched].ed = ed;
            gLatch[gLatched].td = head & 0xFFFFFFF0u;
            gLatch[gLatched].type = type;
            gLatched++;
        }
        ed = rd(ed + 12u) & 0xFFFFFFF0u;
    }
    if (guard >= 64u)
        violation("a transfer list loops");
}

static void port_timers(void)
{
    uint32_t i, p;
    for (i = 0u; i < ROOT_PORTS; i++)
        if (gCard.reset_left[i] != 0u && --gCard.reset_left[i] == 0u) {
            uint32_t before = gCard.port[i];
            gCard.port[i] = (gCard.port[i] & ~ST_RESET) | ST_ENABLE | (1u << 20);
            root_port_event(i, before);
            if (gCard.child[i] != NULL)
                dev_bus_reset(gCard.child[i]);
        }
    for (i = 0u; i < MAX_DEVICES; i++)
        for (p = 0u; p < gDevs[i].nports && gDevs[i].used; p++)
            if (gDevs[i].reset_left[p] != 0u && --gDevs[i].reset_left[p] == 0u) {
                gDevs[i].status[p] = (gDevs[i].status[p] & ~ST_RESET) | ST_ENABLE;
                gDevs[i].change[p] |= 1u << 4;
                if (gDevs[i].child[p] != NULL)
                    dev_bus_reset(gDevs[i].child[p]);
            }
}

static void frame(void)
{
    uint32_t i;
    if (gCard.gone)
        return;
    port_timers();
    if ((gCard.control & 0xC0u) != 0x80u) {
        gLatched = 0u;
        return;
    }
    for (i = 0u; i < gLatched; i++)
        serve(&gLatch[i]);
    gLatched = 0u;
    if (gCard.done_head != 0u && gCard.done_delay == 0u && !(gCard.status & 2u)) {
        wr(gCard.hcca + 0x84u, gCard.done_head | ((gCard.status & gCard.enable) ? 1u : 0u));
        gCard.status |= 2u;
        gCard.done_head = 0u;
        gCard.done_delay = 7u;
    } else if (gCard.done_delay != 7u && gCard.done_delay != 0u) {
        gCard.done_delay--;
    }
    /* next start of frame */
    gModelFrames++;
    gCard.fm_number = (gCard.fm_number + 1u) & 0xFFFFu;
    wr(gCard.hcca + 0x80u, gCard.fm_number);
    gCard.status |= 4u;
    if (gCard.control & 0x04u)
        latch_list(rd(gCard.hcca + 4u * (gCard.fm_number & 31u)), 3u);
    if (gCard.control & 0x10u)
        latch_list(gCard.control_head, 0u);
    if (gCard.control & 0x20u)
        latch_list(gCard.bulk_head, 2u);
}

static void run_us(uint32_t us)
{
    gCard.microseconds += us;
    while (gCard.microseconds >= 1000u) {
        gCard.microseconds -= 1000u;
        frame();
    }
}

static uint32_t card_read(void *context, uint32_t offset)
{
    (void)context;
    if (gCard.gone)
        return 0xFFFFFFFFu;
    switch (offset) {
    case 0x00: return gCard.revision;
    case 0x04: return gCard.control;
    case 0x08: return gCard.command;
    case 0x0C: return gCard.status;
    case 0x10: return gCard.enable;
    case 0x14: return gCard.enable;
    case 0x18: return gCard.hcca;
    case 0x20: return gCard.control_head;
    case 0x28: return gCard.bulk_head;
    case 0x34: return gCard.fm_interval;
    case 0x38: return gCard.fm_remaining;
    case 0x3C: return gCard.fm_number;
    case 0x40: return gCard.periodic_start;
    case 0x44: return gCard.ls_threshold;
    case 0x48: return gCard.rh_a;
    case 0x4C: return gCard.rh_b;
    case 0x50: return gCard.rh_status;
    default:
        if (offset >= 0x54u && offset < 0x54u + 4u * ROOT_PORTS)
            return gCard.port[(offset - 0x54u) / 4u];
        return 0u;
    }
}

static void card_write(void *context, uint32_t offset, uint32_t value)
{
    (void)context;
    if (gCard.gone)
        return;
    switch (offset) {
    case 0x04:
        if ((value & 0xC0u) == 0u && (gCard.control & 0xC0u) != 0u) {
            uint32_t i;
            gCard.bus_resets++;
            for (i = 0u; i < ROOT_PORTS; i++) {
                gCard.port[i] &= ~ST_ENABLE;
                if (gCard.child[i] != NULL)
                    dev_bus_reset(gCard.child[i]);
            }
        }
        gCard.control = value;
        break;
    case 0x08:
        if (value & 1u) {                   /* HostControllerReset: registers to defaults, suspended */
            gCard.control = 0xC0u | (gCard.control & 0x300u);    /* IR and RWC stay (OpenHCI 7.1.2) */
            gCard.enable = gCard.status = gCard.hcca = 0u;
            gCard.control_head = gCard.bulk_head = gCard.done_head = 0u;
            gCard.fm_interval = 0x2EDFu;
            gCard.ls_threshold = 0x628u;
            gCard.done_delay = 7u;
            gLatched = 0u;
        }
        if (value & 8u) {                   /* OwnershipChangeRequest: the firmware lets go */
            gCard.control &= ~0x100u;
            gCard.status |= 0x40000000u;
        }
        break;
    case 0x0C:
        if (value & ~0x4000007Fu)
            violation("reserved bits written to HcInterruptStatus");
        gCard.status &= ~value;
        break;
    case 0x10:
        if (value & ~0xC000007Fu)
            violation("reserved bits written to HcInterruptEnable");
        gCard.enable |= value;
        break;
    case 0x14:
        if (value & ~0xC000007Fu)
            violation("reserved bits written to HcInterruptDisable");
        gCard.enable &= ~value;
        break;
    case 0x18:
        if (value & 0xFFu)
            violation("HCCA not aligned");
        gCard.hcca = value;
        break;
    case 0x20: gCard.control_head = value; break;
    case 0x24: gCard.control_current = value; break;
    case 0x28: gCard.bulk_head = value; break;
    case 0x2C: gCard.bulk_current = value; break;
    case 0x34: gCard.fm_interval = value; break;
    case 0x40: gCard.periodic_start = value; break;
    case 0x44: violation("HcLSThreshold written"); break;
    case 0x50:
        if (value & 0x10000u) {
            uint32_t i;
            for (i = 0u; i < ROOT_PORTS; i++)        /* OpenHCI 7.4.2: PortPowerControlMask */
                if (!(gCard.rh_a & 0x100u) || !(gCard.rh_b & (0x20000u << i)))
                    card_write(context, 0x54u + 4u * i, ST_POWER);
        }
        if (value & 0x20000u)
            gCard.rh_status &= ~0x20000u;
        break;
    default:
        if (offset >= 0x54u && offset < 0x54u + 4u * ROOT_PORTS) {
            uint32_t i = (offset - 0x54u) / 4u, before = gCard.port[i];
            if (value & 0x001u)
                gCard.port[i] &= ~ST_ENABLE;
            if ((value & ST_ENABLE) && (gCard.port[i] & ST_CONNECT))
                gCard.port[i] |= ST_ENABLE;
            if ((value & ST_RESET) && (gCard.port[i] & ST_CONNECT)) {
                gCard.port[i] = (gCard.port[i] | ST_RESET) & ~ST_ENABLE;
                gCard.reset_left[i] = 10u;
            }
            if ((value & ST_POWER) && !(gCard.port[i] & ST_POWER)) {
                uint32_t low, high;
                gCard.power_ons++;
                if (gCard.shorted & (1u << i)) {
                    gCard.port[i] |= (1u << 19);
                    gCard.status |= 0x40u;
                    break;
                }
                gCard.port[i] |= ST_POWER;
                low = gCard.port[i] & 0xFFFFu;
                high = gCard.port[i] >> 16;
                port_connect(&low, &high, gCard.child[i]);
                gCard.port[i] = low | (high << 16);
            }
            if (value & 0x200u)
                gCard.port[i] &= ~(ST_POWER | ST_CONNECT | ST_ENABLE);
            gCard.port[i] &= ~(value & 0x001F0000u);
            if ((gCard.port[i] & 0x00010000u) && !(before & 0x00010000u))
                gCard.status |= 0x40u;
        }
        break;
    }
}

static void card_power_on(void)
{
    uint32_t i;
    memset(&gCard, 0, sizeof gCard);
    memset(gDevs, 0, sizeof gDevs);
    gCard.revision = 0x10u;
    gCard.control = 0x100u;             /* owned by firmware */
    gCard.fm_interval = 0x2EDFu;
    gCard.ls_threshold = 0x628u;
    gCard.rh_a = ROOT_PORTS | 0x100u | (5u << 24);      /* per-port power, 10 ms to power good */
    gCard.rh_b = 0x00060000u;           /* both ports switched one by one */
    gCard.done_delay = 7u;
    for (i = 0u; i < ROOT_PORTS; i++)
        gCard.port[i] = 0u;
    gLatched = 0u;
}

#endif /* USB_TEST_MODEL_H */
