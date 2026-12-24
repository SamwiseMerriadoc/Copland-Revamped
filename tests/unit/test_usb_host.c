/*
 * Host test of the USB core (source/copland/drivers/usb): the OpenHCI core and the bus logic, compiled
 * as they are, against the model in usb_test_model.h. No assets, no C library needed beyond output:
 * with -DUSB_TEST_BARE the same test is built freestanding for PowerPC and run under qemu-ppc, which
 * covers a big-endian host.
 */
#include <stddef.h>
#include <stdint.h>

#include "usb_test_bare.h"

static void t_number(uint32_t value)
{
    char text[12];
    uint32_t i = 11u;
    text[11] = '\0';
    do {
        text[--i] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value != 0u);
    t_print(text + i);
}

#include "usb_core.h"
#include "ohci_core.h"
#include "usb_test_model.h"

static uint32_t gChecks, gFailures;
static const char *gTest = "";

static void check(int ok, int line, const char *what)
{
    gChecks++;
    if (!ok) {
        gFailures++;
        if (gFailures < 40u) {
            t_print("FAIL ");
            t_print(gTest);
            t_print(" line ");
            t_number((uint32_t)line);
            t_print(": ");
            t_print(what);
            t_print("\n");
        }
    }
}
#define CHECK(x) check((x) ? 1 : 0, __LINE__, #x)

/* ---- the system the driver sees ------------------------------------------------------------------- */
#define BLOCKS 96u
static uint32_t gHeap[BLOCKS][1024];
static uint8_t  gHeapUsed[BLOCKS];
static uint32_t gLive, gAllocations, gFailAt;
static ohci     gHc;
static usb_bus  gBus;
static uint32_t gAdded, gRemoved, gProblems[8], gInterrupts, gUseInterrupt;
static usb_device *gList[64];
static uint32_t gCount;
static char gRemovedOrder[64];
static uint32_t gRemovedCount;
static Dev *gUnplugLater;
static uint32_t gCardGoneAt;
static uint32_t gUnplugAt;

static void platform_sync(void *c, const volatile void *a, uint32_t n, uint32_t direction)
{
    (void)c;
    (void)a;
    (void)n;
    (void)direction;
}

static void tick(uint32_t us)
{
    run_us(us);
    if (gUnplugLater != NULL && gModelFrames >= gUnplugAt) {
        unplug(gUnplugLater);
        gUnplugLater = NULL;
    }
    if (gCardGoneAt != 0u && gModelFrames >= gCardGoneAt) {
        gCard.gone = 1u;
        gCardGoneAt = 0u;
    }
    if (gUseInterrupt && ohci_interrupt(&gHc) != 0u)
        gInterrupts++;
}

static void platform_delay_us(void *c, uint32_t us) { (void)c; tick(us); }
static void platform_delay_ms(void *c, uint32_t ms)
{
    (void)c;
    while (ms-- > 0u)
        tick(1000u);
}

static void *platform_allocate(void *c, uint32_t size)
{
    uint32_t i;
    (void)c;
    gAllocations++;
    if (gFailAt != 0u && gAllocations == gFailAt)
        return NULL;
    if (size > sizeof gHeap[0])
        return NULL;
    for (i = 0u; i < BLOCKS; i++)
        if (!gHeapUsed[i]) {
            gHeapUsed[i] = 1u;
            gLive++;
            memset(gHeap[i], 0xA5, sizeof gHeap[i]);
            return gHeap[i];
        }
    return NULL;
}

static void platform_release(void *c, void *memory)
{
    uint32_t i;
    (void)c;
    for (i = 0u; i < BLOCKS; i++)
        if (memory == (void *)gHeap[i] && gHeapUsed[i]) {
            gHeapUsed[i] = 0u;
            gLive--;
            memset(gHeap[i], 0x5A, sizeof gHeap[i]);
            return;
        }
    violation("release of memory that was not allocated");
}

static void platform_added(void *c, usb_device *d)
{
    (void)c;
    gAdded++;
    if (gCount < 64u)
        gList[gCount++] = d;
}

static void platform_removed(void *c, usb_device *d)
{
    uint32_t i;
    (void)c;
    gRemoved++;
    if (gRemovedCount < 63u)
        gRemovedOrder[gRemovedCount++] = (char)('0' + d->depth);
    for (i = 0u; i < gCount; i++)
        if (gList[i] == d) {
            gList[i] = gList[--gCount];
            return;
        }
    violation("removed a device that was never added");
}

static void platform_problem(void *c, usb_problem what, usb_device *hub, uint32_t port)
{
    (void)c;
    (void)hub;
    (void)port;
    gProblems[what]++;
}

static const ohci_platform kCard = { NULL, card_read, card_write, platform_sync, platform_delay_us };
static const usb_platform kSystem = { NULL, platform_allocate, platform_release, platform_delay_ms,
                                      platform_added, platform_removed, platform_problem };

static void poll_for(uint32_t ms)
{
    while (ms-- > 0u) {
        tick(1000u);
        usb_bus_poll(&gBus);
    }
}

static void fresh(void)
{
    uint32_t i;
    card_power_on();
    memset(gMem, 0xEE, MEM_SIZE);
    memset(gHeapUsed, 0, sizeof gHeapUsed);
    memset(gProblems, 0, sizeof gProblems);
    gLive = gAllocations = gFailAt = 0u;
    gAdded = gRemoved = gCount = gRemovedCount = gInterrupts = 0u;
    for (i = 0u; i < sizeof gRemovedOrder; i++)
        gRemovedOrder[i] = 0;
    gUnplugLater = NULL;
    gCardGoneAt = 0u;
    gUseInterrupt = 1u;
}

static void start(void)
{
    CHECK(ohci_init(&gHc, &kCard, gMem + MEM_OHCI, BUS_BASE + MEM_OHCI, OHCI_DMA_SIZE) == USB_OK);
    CHECK(usb_bus_init(&gBus, &gHc.ops, &gHc, &kSystem, gMem + MEM_USBBUS, BUS_BASE + MEM_USBBUS,
                       USB_BUS_DMA_SIZE) == USB_OK);
}

/* Everything is unplugged and the bus has noticed: nothing may be left over. */
static void expect_empty(void)
{
    uint32_t i, used = 0u;
    for (i = 0u; i < OHCI_MAX_ENDPOINTS; i++)
        used += gHc.endpoints[i].used != 0u ? 1u : 0u;
    CHECK(gLive == 0u);
    CHECK(used == 0u);
    CHECK(gHc.free_tds == OHCI_MAX_TDS);
    CHECK(gAdded == gRemoved);
    CHECK(gHc.bad_done_entries == 0u);
}

static usb_device *find(const Dev *model)
{
    uint32_t i;
    for (i = 0u; i < gCount; i++)
        if (gList[i]->address == model->address && model->address != 0u)
            return gList[i];
    return NULL;
}

/* ---- transfers ------------------------------------------------------------------------------------ */
typedef struct Xfer {
    usb_request r;
    uint32_t    finished;
    usb_result  result;
    uint32_t    actual, order;
} Xfer;
static uint32_t gFinishOrder;

static void xfer_done(usb_request *r)
{
    Xfer *x = (Xfer *)r->context;
    x->finished++;
    x->result = r->result;
    x->actual = r->actual;
    x->order = ++gFinishOrder;
}

static void xfer_init(Xfer *x, uint32_t offset, uint32_t length, uint32_t flags)
{
    memset(x, 0, sizeof *x);
    x->r.bus = BUS_BASE + MEM_DATA + offset;
    x->r.length = length;
    x->r.flags = flags;
    x->r.done = xfer_done;
    x->r.context = x;
}

static uint8_t *data_at(uint32_t offset) { return gMem + MEM_DATA + offset; }

static void pattern(uint8_t *p, uint32_t n, uint32_t seed)
{
    uint32_t i;
    for (i = 0u; i < n; i++)
        p[i] = (uint8_t)(i * 7u + (i >> 8) * 13u + seed);
}

static void wait_for(Xfer *x, uint32_t ms)
{
    while (ms-- > 0u && x->finished == 0u) {
        tick(1000u);
        usb_bus_poll(&gBus);
    }
}

static usb_result open_all(usb_device *d)
{
    uint32_t offset = 0u;
    const uint8_t *p;
    while ((p = usb_next_descriptor(d->config, d->config_length, &offset)) != NULL)
        if (p[1] == USB_DESC_ENDPOINT) {
            usb_result result = usb_pipe_open(d, (const usb_endpoint_desc *)(const void *)p);
            if (result != USB_OK)
                return result;
        }
    return USB_OK;
}

/* A disk on root port 1, enumerated, its pipes open. */
static usb_device *one_disk(Dev **model)
{
    usb_device *d;
    fresh();
    *model = dev_new(KIND_DISK, 0);
    plug(NULL, 1u, *model);
    start();
    poll_for(400u);
    d = find(*model);
    CHECK(d != NULL);
    if (d != NULL)
        CHECK(open_all(d) == USB_OK);
    return d;
}

/* ---- tests ---------------------------------------------------------------------------------------- */
static void test_takeover(void)
{
    gTest = "takeover";
    fresh();
    start();
    CHECK((gCard.control & 0x100u) == 0u);              /* InterruptRouting given up */
    CHECK((gCard.control & 0xC0u) == 0x80u);
    CHECK((gCard.control & 0x3Cu) == 0x34u);            /* PLE, CLE, BLE; no isochronous */
    CHECK((gCard.fm_interval & 0x3FFFu) == 11999u);
    CHECK(((gCard.fm_interval >> 16) & 0x7FFFu) == ((11999u - 210u) * 6u) / 7u);
    CHECK((gCard.fm_interval >> 31) == 1u);             /* FrameIntervalToggle */
    CHECK(gCard.periodic_start == 10799u);
    CHECK(gCard.ls_threshold == 0x628u);
    CHECK(gCard.hcca == BUS_BASE);
    CHECK((gCard.port[0] & ST_POWER) != 0u && (gCard.port[1] & ST_POWER) != 0u);
    CHECK((gCard.enable & 0x80000052u) == 0x80000052u); /* MIE, WDH, UE, RHSC */

    /* firmware left it running, no SMM */
    fresh();
    gCard.control = 0x80u | 0x20u;
    start();
    CHECK((gCard.control & 0xC0u) == 0x80u);
    CHECK(gCard.bus_resets == 1u);

    /* what the firmware set and what is reserved stays (OpenHCI 7, 7.1.2), through start and stop */
    fresh();
    gCard.control = 0x80u | 0x200u | 0x00010000u;
    gCard.fm_remaining = 0x80000000u;
    start();
    CHECK((gCard.control & 0x00010200u) == 0x00010200u);
    CHECK((gCard.fm_interval >> 31) == 0u);             /* inverse of FrameRemainingToggle (5.4) */
    ohci_shutdown(&gHc);
    CHECK((gCard.control & 0x000102C0u) == 0x00010200u);

    fresh();
    gCard.revision = 0x20u;
    CHECK(ohci_init(&gHc, &kCard, gMem, BUS_BASE, OHCI_DMA_SIZE) == USB_ERR_HOST);
    CHECK(ohci_init(&gHc, &kCard, gMem, BUS_BASE + 16u, OHCI_DMA_SIZE) == USB_ERR_INVALID);
}

static uint32_t gReports;
static uint8_t  gReportData[64];
static void report_done(usb_request *r)
{
    usb_device *d = (usb_device *)r->context;
    if (r->result != USB_OK)
        return;
    memcpy(gReportData + 8u * (gReports & 7u), data_at(0u), 8u);
    gReports++;
    CHECK(r->actual == 8u);
    CHECK(usb_pipe_submit(d, 0x81u, r) == USB_OK);      /* from inside the callback */
}

static void test_enumeration(void)
{
    Dev *disk, *keys;
    usb_device *a, *b;
    static usb_request reports;
    uint32_t i;

    gTest = "enumeration";
    fresh();
    disk = dev_new(KIND_DISK, 0);
    keys = dev_new(KIND_KEYBOARD, 1);
    plug(NULL, 1u, disk);
    plug(NULL, 2u, keys);
    start();
    poll_for(600u);
    CHECK(gAdded == 2u);
    a = find(disk);
    b = find(keys);
    CHECK(a != NULL && b != NULL);
    if (a == NULL || b == NULL)
        return;
    CHECK(a->address != b->address);
    CHECK(a->speed == USB_SPEED_FULL && b->speed == USB_SPEED_LOW);
    CHECK(usb_le16(a->descriptor.idVendor) == 0x1234u && usb_le16(a->descriptor.idProduct) == 0x5678u);
    CHECK(a->config_length == 32u && a->configuration == 1u && disk->configuration == 1u);
    CHECK(b->depth == 0u && b->parent == NULL && b->port == 2u);
    CHECK(gInterrupts > 0u);

    CHECK(open_all(b) == USB_OK);
    gReports = 0u;
    memset(&reports, 0, sizeof reports);
    reports.bus = BUS_BASE + MEM_DATA;
    reports.length = 8u;
    reports.done = report_done;
    reports.context = b;
    CHECK(usb_pipe_submit(b, 0x81u, &reports) == USB_OK);
    CHECK(usb_pipe_submit(b, 0x81u, &reports) == USB_ERR_INVALID);      /* already pending */
    for (i = 0u; i < 5u; i++) {
        pattern(keys->in + keys->in_length, 8u, i);
        keys->in_length += 8u;
        poll_for(30u);
    }
    CHECK(gReports == 5u);
    for (i = 0u; i < 5u; i++)
        CHECK(memcmp(gReportData + 8u * i, keys->in + 8u * i, 8u) == 0);
    unplug(keys);
    unplug(disk);
    poll_for(100u);
    expect_empty();
}

static void test_polled(void)
{
    Dev *disk;
    usb_device *d;
    Xfer x;
    uint32_t i, work;

    gTest = "interrupt entry";
    d = one_disk(&disk);
    if (d == NULL)
        return;
    CHECK(ohci_interrupt(&gHc) == 0u);                  /* nothing pending */
    gUseInterrupt = 0u;
    xfer_init(&x, 0u, 128u, 0u);
    CHECK(usb_pipe_submit(d, 0x02u, &x.r) == USB_OK);
    for (i = 0u; i < 5u; i++)
        tick(1000u);
    work = ohci_interrupt(&gHc);
    CHECK((work & OHCI_IRQ_DONE) != 0u);
    CHECK((gCard.enable & 0x80000000u) == 0u);          /* masked until the task has looked */
    CHECK(ohci_interrupt(&gHc) == 0u);
    CHECK(x.finished == 0u);                            /* no callback from the handler */
    ohci_process(&gHc);
    CHECK(x.finished == 1u && x.result == USB_OK);
    CHECK((gCard.enable & 0x80000000u) != 0u);
    unplug(disk);
    poll_for(100u);
    expect_empty();
}

static void test_bulk_pages(void)
{
    static uint32_t pages[6];
    Dev *disk;
    usb_device *d;
    Xfer x;
    uint32_t i, offset = 0x700u, length = 17000u;

    gTest = "bulk over pages";
    d = one_disk(&disk);
    if (d == NULL)
        return;
    /* five pages that are not in order and not next to each other */
    for (i = 0u; i < 6u; i++)
        pages[i] = BUS_BASE + MEM_DATA + (10u - 2u * i) * 4096u;
    for (i = 0u; i < length; i++) {
        uint32_t at = offset + i;
        *(gMem + (pages[at / 4096u] - BUS_BASE) + at % 4096u) = (uint8_t)(i * 3u + (i >> 9));
    }
    xfer_init(&x, 0u, length, 0u);
    x.r.bus = offset;
    x.r.pages = pages;
    CHECK(usb_pipe_submit(d, 0x02u, &x.r) == USB_OK);
    wait_for(&x, 200u);
    CHECK(x.finished == 1u && x.result == USB_OK && x.actual == length);
    CHECK(disk->out_length == length);
    for (i = 0u; i < length; i++)
        if (disk->out[i] != (uint8_t)(i * 3u + (i >> 9)))
            break;
    CHECK(i == length);

    pattern(disk->in, length, 9u);
    disk->in_length = length;
    xfer_init(&x, 0u, length, 0u);
    x.r.bus = offset;
    x.r.pages = pages;
    CHECK(usb_pipe_submit(d, 0x81u, &x.r) == USB_OK);
    wait_for(&x, 200u);
    CHECK(x.finished == 1u && x.result == USB_OK && x.actual == length);
    for (i = 0u; i < length; i++) {
        uint32_t at = offset + i;
        if (*(gMem + (pages[at / 4096u] - BUS_BASE) + at % 4096u) != disk->in[i])
            break;
    }
    CHECK(i == length);

    /* one contiguous block, several descriptors, starting near the end of a page */
    disk->out_length = 0u;
    pattern(data_at(4000u), 40000u, 3u);
    xfer_init(&x, 4000u, 40000u, 0u);
    CHECK(usb_pipe_submit(d, 0x02u, &x.r) == USB_OK);
    wait_for(&x, 300u);
    CHECK(x.finished == 1u && x.result == USB_OK && x.actual == 40000u);
    CHECK(disk->out_length == 40000u && memcmp(disk->out, data_at(4000u), 40000u) == 0);

    /* a buffer that no page boundary splits into whole packets: only the last packet may be short */
    disk->out_length = disk->out_short = 0u;
    xfer_init(&x, 100u, 30000u, 0u);
    pattern(data_at(100u), 30000u, 4u);
    CHECK(usb_pipe_submit(d, 0x02u, &x.r) == USB_OK);
    wait_for(&x, 300u);
    CHECK(x.result == USB_OK && disk->out_length == 30000u && disk->out_short == 1u);
    disk->in_length = disk->in_pos = 0u;
    pattern(disk->in, 30000u, 6u);
    disk->in_length = 30000u;
    xfer_init(&x, 100u, 30000u, 0u);
    CHECK(usb_pipe_submit(d, 0x81u, &x.r) == USB_OK);
    wait_for(&x, 300u);
    CHECK(x.result == USB_OK && x.actual == 30000u && memcmp(data_at(100u), disk->in, 30000u) == 0);

    /* a short packet in a descriptor that reaches over two pages that are not neighbours */
    {
        uint32_t cut;
        for (cut = 100u; cut < 12000u; cut += 1301u) {
            disk->in_length = disk->in_pos = 0u;
            disk->in_length = cut;
            xfer_init(&x, 0u, length, USB_XFER_SHORT_OK);
            x.r.bus = offset;
            x.r.pages = pages;
            CHECK(usb_pipe_submit(d, 0x81u, &x.r) == USB_OK);
            wait_for(&x, 200u);
            CHECK(x.finished == 1u && x.result == USB_OK && x.actual == cut);
        }
    }

    /* more than there are descriptors for */
    xfer_init(&x, 0u, 8u * 1024u * 1024u, 0u);
    CHECK(usb_pipe_submit(d, 0x02u, &x.r) == USB_ERR_NO_MEMORY);
    unplug(disk);
    poll_for(100u);
    expect_empty();
}

static void test_short_packets(void)
{
    Dev *disk;
    usb_device *d;
    Xfer x, y;

    gTest = "short packets";
    d = one_disk(&disk);
    if (d == NULL)
        return;
    pattern(disk->in, 100u, 1u);
    disk->in_length = 100u;
    xfer_init(&x, 0u, 8192u, USB_XFER_SHORT_OK);
    CHECK(usb_pipe_submit(d, 0x81u, &x.r) == USB_OK);
    wait_for(&x, 50u);
    CHECK(x.finished == 1u && x.result == USB_OK && x.actual == 100u);
    CHECK(memcmp(data_at(0u), disk->in, 100u) == 0);

    /* short in the middle of a long transfer: the next request still runs */
    disk->in_length = disk->in_pos = 0u;
    pattern(disk->in, 5000u, 2u);
    xfer_init(&x, 0u, 30000u, USB_XFER_SHORT_OK);
    xfer_init(&y, 40000u, 64u, USB_XFER_SHORT_OK);
    CHECK(usb_pipe_submit(d, 0x81u, &x.r) == USB_OK);
    CHECK(usb_pipe_submit(d, 0x81u, &y.r) == USB_OK);
    disk->in_length = 5000u;
    wait_for(&x, 100u);
    CHECK(x.finished == 1u && x.result == USB_OK && x.actual == 5000u && y.finished == 0u);
    CHECK(memcmp(data_at(0u), disk->in, 5000u) == 0);
    pattern(disk->in + 5000u, 64u, 3u);
    disk->in_length = 5064u;
    wait_for(&y, 50u);
    CHECK(y.finished == 1u && y.result == USB_OK && y.actual == 64u);
    CHECK(memcmp(data_at(40000u), disk->in + 5000u, 64u) == 0);

    /* short not allowed: an error, but the endpoint stays usable */
    disk->in_length = disk->in_pos = 0u;
    disk->in_length = 10u;
    xfer_init(&x, 0u, 20000u, 0u);
    CHECK(usb_pipe_submit(d, 0x81u, &x.r) == USB_OK);
    wait_for(&x, 50u);
    CHECK(x.finished == 1u && x.result == USB_ERR_SHORT && x.actual == 10u);
    disk->in_length = 74u;
    xfer_init(&x, 0u, 64u, 0u);
    CHECK(usb_pipe_submit(d, 0x81u, &x.r) == USB_OK);
    wait_for(&x, 50u);
    CHECK(x.finished == 1u && x.result == USB_OK && x.actual == 64u);

    /* a zero-length packet ends an OUT transfer that fills its packets */
    xfer_init(&x, 0u, 128u, USB_XFER_ZERO_PACKET);
    CHECK(usb_pipe_submit(d, 0x02u, &x.r) == USB_OK);
    wait_for(&x, 50u);
    CHECK(x.finished == 1u && x.result == USB_OK && x.actual == 128u);
    CHECK(disk->toggle[4] == 1u);                       /* three packets */

    /* a short control answer */
    {
        uint32_t actual = 0u;
        CHECK(usb_control(d, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, USB_DESC_DEVICE << 8, 0u,
                          BUS_BASE + MEM_DATA, 64u, &actual) == USB_OK);
        CHECK(actual == 18u);
    }
    unplug(disk);
    poll_for(100u);
    expect_empty();
}

static void test_stall(void)
{
    Dev *disk;
    usb_device *d;
    Xfer x, y, z;
    uint32_t actual = 0u;

    gTest = "stall";
    d = one_disk(&disk);
    if (d == NULL)
        return;
    xfer_init(&x, 0u, 64u, 0u);                         /* one packet: the toggle is now 1 */
    CHECK(usb_pipe_submit(d, 0x02u, &x.r) == USB_OK);
    wait_for(&x, 50u);
    CHECK(x.result == USB_OK);

    disk->halted[4] = 1u;
    xfer_init(&x, 0u, 640u, 0u);
    xfer_init(&y, 1000u, 64u, 0u);
    CHECK(usb_pipe_submit(d, 0x02u, &x.r) == USB_OK);
    CHECK(usb_pipe_submit(d, 0x02u, &y.r) == USB_OK);
    wait_for(&x, 50u);
    wait_for(&y, 5u);
    CHECK(x.finished == 1u && x.result == USB_ERR_STALL && x.actual == 0u);
    CHECK(y.finished == 1u && y.result == USB_ERR_HALTED && y.order > x.order);
    xfer_init(&z, 0u, 64u, 0u);
    CHECK(usb_pipe_submit(d, 0x02u, &z.r) == USB_ERR_HALTED);
    CHECK(usb_pipe_clear_halt(d, 0x02u) == USB_OK);
    CHECK(disk->halted[4] == 0u && disk->toggle[4] == 0u);
    disk->out_length = 0u;
    pattern(data_at(0u), 192u, 5u);
    xfer_init(&z, 0u, 192u, 0u);
    CHECK(usb_pipe_submit(d, 0x02u, &z.r) == USB_OK);
    wait_for(&z, 50u);
    CHECK(z.result == USB_OK && disk->out_length == 192u && memcmp(disk->out, data_at(0u), 192u) == 0);

    /* clear halt with a toggle that was odd and no stall at all */
    xfer_init(&z, 0u, 64u, 0u);
    CHECK(usb_pipe_submit(d, 0x02u, &z.r) == USB_OK);
    wait_for(&z, 50u);
    CHECK(usb_pipe_clear_halt(d, 0x02u) == USB_OK);
    xfer_init(&z, 0u, 64u, 0u);
    disk->out_length = 0u;
    CHECK(usb_pipe_submit(d, 0x02u, &z.r) == USB_OK);
    wait_for(&z, 50u);
    CHECK(z.result == USB_OK && disk->out_length == 64u);

    /* a control stall clears itself */
    CHECK(usb_control(d, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, USB_DESC_STRING << 8, 0u, BUS_BASE + MEM_DATA,
                      16u, &actual) == USB_ERR_STALL);
    CHECK(usb_control(d, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, USB_DESC_DEVICE << 8, 0u, BUS_BASE + MEM_DATA,
                      18u, &actual) == USB_OK);
    CHECK(actual == 18u);
    unplug(disk);
    poll_for(100u);
    expect_empty();
}

static void test_abort(void)
{
    Dev *disk;
    usb_device *d;
    Xfer x, y;
    uint32_t packets;

    gTest = "abort";
    for (packets = 10u; packets <= 11u; packets++) {    /* even and odd: the toggle must follow */
        d = one_disk(&disk);
        if (d == NULL)
            return;
        disk->out_limit = packets * 64u;
        pattern(data_at(0u), 20000u, packets);
        xfer_init(&x, 0u, 20000u, 0u);
        xfer_init(&y, 30000u, 64u, 0u);
        CHECK(usb_pipe_submit(d, 0x02u, &x.r) == USB_OK);
        CHECK(usb_pipe_submit(d, 0x02u, &y.r) == USB_OK);
        poll_for(10u);
        CHECK(x.finished == 0u);
        usb_pipe_abort(d, 0x02u);
        CHECK(x.finished == 1u && x.result == USB_ERR_ABORTED && x.actual == packets * 64u);
        CHECK(y.finished == 1u && y.result == USB_ERR_ABORTED && y.actual == 0u);
        disk->out_limit = 0u;
        disk->out_length = 0u;
        pattern(data_at(0u), 200u, 77u);
        xfer_init(&x, 0u, 200u, 0u);
        CHECK(usb_pipe_submit(d, 0x02u, &x.r) == USB_OK);
        wait_for(&x, 50u);
        CHECK(x.result == USB_OK && disk->out_length == 200u && memcmp(disk->out, data_at(0u), 200u) == 0);

        /* abort while the card is moving data, at many moments inside a transfer */
        {
            uint32_t us;
            for (us = 500u; us < 12000u; us += 700u) {
                disk->out_length = 0u;
                xfer_init(&x, 0u, 30000u, 0u);
                CHECK(usb_pipe_submit(d, 0x02u, &x.r) == USB_OK);
                tick(us);
                usb_pipe_abort(d, 0x02u);
                CHECK(x.finished == 1u);
                CHECK(x.result == USB_ERR_ABORTED || x.result == USB_OK);
                CHECK(x.actual <= disk->out_length && disk->out_length - x.actual <= 64u * 24u);
                poll_for(3u);
            }
        }
        disk->out_length = 0u;
        xfer_init(&x, 0u, 64u, 0u);
        CHECK(usb_pipe_submit(d, 0x02u, &x.r) == USB_OK);
        wait_for(&x, 50u);
        CHECK(x.result == USB_OK && disk->out_length == 64u);
        unplug(disk);
        poll_for(100u);
        expect_empty();
    }
}

static void test_removal_in_flight(void)
{
    Dev *disk;
    usb_device *d;
    Xfer x;

    gTest = "removal in flight";
    d = one_disk(&disk);
    if (d == NULL)
        return;
    disk->out_limit = 640u;
    xfer_init(&x, 0u, 8192u, 0u);
    CHECK(usb_pipe_submit(d, 0x02u, &x.r) == USB_OK);
    poll_for(10u);
    CHECK(x.finished == 0u);
    unplug(disk);
    poll_for(100u);
    CHECK(x.finished == 1u);
    CHECK(x.result == USB_ERR_NO_RESPONSE || x.result == USB_ERR_GONE);
    CHECK(gRemoved == 1u);
    expect_empty();

    /* and with nothing arriving at all: the port change comes before any transfer error */
    d = one_disk(&disk);
    if (d == NULL)
        return;
    disk->out_limit = 64u;
    xfer_init(&x, 0u, 4096u, 0u);
    CHECK(usb_pipe_submit(d, 0x02u, &x.r) == USB_OK);
    poll_for(10u);
    unplug(disk);
    usb_bus_poll(&gBus);
    CHECK(x.finished == 1u);
    poll_for(50u);
    expect_empty();
}

/* Never answers: the synchronous control call must give up and leave nothing behind. */
static void test_control_timeout(void)
{
    Dev *disk;
    usb_device *d;
    uint32_t actual = 0u, before;

    gTest = "control timeout";
    d = one_disk(&disk);
    if (d == NULL)
        return;
    disk->control_nak = 1u;
    before = gModelFrames;
    CHECK(usb_control(d, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, USB_DESC_DEVICE << 8, 0u, BUS_BASE + MEM_DATA,
                      18u, &actual) == USB_ERR_TIMEOUT);
    CHECK(gModelFrames - before >= 5000u && gModelFrames - before < 5100u);
    disk->control_nak = 0u;
    CHECK(usb_control(d, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, USB_DESC_DEVICE << 8, 0u, BUS_BASE + MEM_DATA,
                      18u, &actual) == USB_OK);
    CHECK(actual == 18u);
    unplug(disk);
    poll_for(100u);
    expect_empty();
}

/* A callback that aborts, clears a halt and submits again, while the bus layer itself is waiting. */
static usb_device *gRecoverOn;
static Xfer        gRetry;
static void recover_done(usb_request *r)
{
    xfer_done(r);
    if (r->result == USB_ERR_STALL) {
        CHECK(usb_pipe_clear_halt(gRecoverOn, 0x02u) == USB_OK);
        xfer_init(&gRetry, 0u, 64u, 0u);
        CHECK(usb_pipe_submit(gRecoverOn, 0x02u, &gRetry.r) == USB_OK);
        usb_bus_poll(&gBus);                            /* nested: must do no harm */
    }
}

static void test_recovery_in_callback(void)
{
    Dev *disk;
    Xfer x;
    uint32_t actual = 0u;

    gTest = "recovery inside a callback";
    gRecoverOn = one_disk(&disk);
    if (gRecoverOn == NULL)
        return;
    disk->halted[4] = 1u;
    xfer_init(&x, 0u, 64u, 0u);
    x.r.done = recover_done;
    gUseInterrupt = 0u;
    CHECK(usb_pipe_submit(gRecoverOn, 0x02u, &x.r) == USB_OK);
    /* the stall arrives while a control transfer of ours is being waited for */
    CHECK(usb_control(gRecoverOn, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, USB_DESC_DEVICE << 8, 0u,
                      BUS_BASE + MEM_DATA + 100u, 18u, &actual) == USB_OK);
    CHECK(actual == 18u);
    wait_for(&gRetry, 50u);
    CHECK(x.finished == 1u && gRetry.finished == 1u && gRetry.result == USB_OK);
    unplug(disk);
    poll_for(100u);
    expect_empty();
}

static void build_hub(Dev **hub, Dev **disk, Dev **keys)
{
    fresh();
    *hub = dev_new(KIND_HUB, 0);
    *disk = dev_new(KIND_DISK, 0);
    *keys = dev_new(KIND_KEYBOARD, 1);
    plug(*hub, 1u, *disk);
    plug(*hub, 3u, *keys);
    plug(NULL, 1u, *hub);
    start();
    poll_for(1200u);
}

static void test_hub(void)
{
    Dev *hub, *disk, *keys, *late;
    usb_device *h, *a, *b;
    Xfer x;

    gTest = "hub";
    build_hub(&hub, &disk, &keys);
    CHECK(gAdded == 3u);
    h = find(hub);
    a = find(disk);
    b = find(keys);
    CHECK(h != NULL && a != NULL && b != NULL);
    if (h == NULL || a == NULL || b == NULL)
        return;
    CHECK(h->hub != NULL && h->hub->port_count == 4u && h->hub->self_powered == 1u);
    CHECK(a->parent == h && a->depth == 1u && a->port == 1u);
    CHECK(b->parent == h && b->port == 3u && b->speed == USB_SPEED_LOW);
    CHECK(open_all(a) == USB_OK && open_all(b) == USB_OK);
    pattern(data_at(0u), 9000u, 8u);
    xfer_init(&x, 0u, 9000u, 0u);
    CHECK(usb_pipe_submit(a, 0x02u, &x.r) == USB_OK);
    wait_for(&x, 100u);
    CHECK(x.result == USB_OK && disk->out_length == 9000u);

    /* plug and unplug on the running hub */
    late = dev_new(KIND_DISK, 0);
    plug(hub, 2u, late);
    poll_for(500u);
    CHECK(gAdded == 4u && find(late) != NULL);
    unplug(late);
    poll_for(100u);
    CHECK(gRemoved == 1u && gCount == 3u);

    /* the hub goes, with a transfer running on a device behind it */
    disk->out_limit = disk->out_length + 64u;
    xfer_init(&x, 0u, 4096u, 0u);
    CHECK(usb_pipe_submit(a, 0x02u, &x.r) == USB_OK);
    poll_for(5u);
    gRemovedCount = 0u;
    unplug(hub);
    poll_for(100u);
    CHECK(x.finished == 1u && x.result != USB_OK);
    CHECK(gRemovedCount == 3u && gRemovedOrder[0] == '1' && gRemovedOrder[1] == '1' && gRemovedOrder[2] == '0');
    expect_empty();
}

static void test_hub_local_power(void)
{
    Dev *hub, *disk, *keys;
    usb_device *h, *a;

    gTest = "hub loses its own supply";
    build_hub(&hub, &disk, &keys);
    unplug(disk);
    poll_for(100u);
    disk->max_power = 100u;                             /* 200 mA */
    plug(hub, 1u, disk);
    poll_for(500u);
    h = find(hub);
    CHECK(h != NULL && find(disk) != NULL && find(keys) != NULL);
    if (h == NULL)
        return;
    hub_local_power(hub, 1);
    poll_for(500u);
    CHECK(h->hub->self_powered == 0u);
    CHECK(find(disk) == NULL && gProblems[USB_PROBLEM_NO_POWER] == 1u);
    a = find(keys);
    CHECK(a != NULL && a->budget_ma == 100u);
    hub_local_power(hub, 0);
    poll_for(500u);
    CHECK(h->hub->self_powered == 1u);
    a = find(disk);
    CHECK(a != NULL && a->budget_ma == 500u && find(keys) != NULL);
    unplug(hub);
    poll_for(100u);
    expect_empty();
}

/* Intermediate descriptors of a long request ask for no interrupt of their own but must not ask for
 * none at all (7): a finished one would then stay in the card until something else wrote the queue. */
static void test_delay_interrupt(void)
{
    Dev *disk;
    usb_device *d;
    Xfer x;
    uint32_t i;

    gTest = "delay interrupt";
    d = one_disk(&disk);
    if (d == NULL)
        return;
    for (i = 0u; i < 8u; i++)
        gDelayInterrupt[i] = 0u;
    xfer_init(&x, 0u, 32768u, 0u);
    CHECK(usb_pipe_submit(d, 0x02u, &x.r) == USB_OK);
    wait_for(&x, 200u);
    CHECK(x.result == USB_OK);
    CHECK(gDelayInterrupt[0] >= 1u && gDelayInterrupt[6] >= 3u);
    CHECK(gDelayInterrupt[1] + gDelayInterrupt[2] + gDelayInterrupt[3] + gDelayInterrupt[4]
          + gDelayInterrupt[5] + gDelayInterrupt[7] == 0u);
}

static void test_over_current(void)
{
    Dev *disk, *hub, *keys;
    usb_device *d;

    gTest = "over-current";
    d = one_disk(&disk);
    if (d == NULL)
        return;
    over_current(NULL, 1u, 1);
    poll_for(100u);
    CHECK(gRemoved == 1u && gProblems[USB_PROBLEM_OVER_CURRENT] >= 1u);
    CHECK((gCard.port[0] & ST_POWER) == 0u);            /* left off while the fault lasts */
    over_current(NULL, 1u, 0);
    poll_for(500u);
    CHECK((gCard.port[0] & ST_POWER) != 0u);
    CHECK(gAdded == 2u && gCount == 1u);

    /* a short circuit that trips as soon as the port has power: left alone after three tries */
    unplug(disk);
    poll_for(100u);
    expect_empty();
    gCard.shorted = 1u;
    gCard.power_ons = 0u;
    over_current(NULL, 1u, 1);
    over_current(NULL, 1u, 0);
    poll_for(2000u);
    CHECK(gCard.power_ons == 3u && (gCard.port[0] & ST_POWER) == 0u);
    expect_empty();

    build_hub(&hub, &disk, &keys);
    CHECK(gAdded == 3u);
    over_current(hub, 1u, 1);
    poll_for(200u);
    CHECK(gRemoved == 1u && find(disk) == NULL && gCount == 2u);
    over_current(hub, 1u, 0);
    poll_for(600u);
    CHECK(gAdded == 4u && find(disk) != NULL);
    CHECK(gCount == 3u);
    hub_over_current(hub, 1);                           /* the whole hub trips: all its devices go */
    poll_for(200u);
    CHECK(gCount == 1u && gAdded == 4u && gProblems[USB_PROBLEM_OVER_CURRENT] >= 2u);
    CHECK((hub->status[0] & ST_POWER) == 0u);
    hub_over_current(hub, 0);                           /* over it: power again, everything is found again */
    poll_for(1200u);
    CHECK(hub->hub_change == 0u && gCount == 3u && gAdded == 6u && find(disk) != NULL && find(keys) != NULL);
    unplug(hub);
    poll_for(100u);
    expect_empty();

    d = one_disk(&disk);
    if (d == NULL)
        return;
    global_over_current(1);
    poll_for(100u);
    CHECK(gRemoved == 1u && gProblems[USB_PROBLEM_OVER_CURRENT] == 1u && (gCard.rh_status & 0x20000u) == 0u);
    global_over_current(0);
    poll_for(600u);
    CHECK(gAdded == 2u && gCount == 1u && (gCard.port[0] & ST_POWER) != 0u);
    unplug(disk);
    poll_for(100u);
    expect_empty();
}

static void test_cycles(void)
{
    static Xfer x;
    static usb_request reports;
    uint32_t i, submitted = 0u, finished = 0u;
    Dev *disk, *keys, *hub;
    usb_device *d;

    gTest = "200 connect and disconnect cycles";
    fresh();
    start();
    for (i = 0u; i < 200u; i++) {
        uint32_t port = 1u + (i % 2u);
        memset(gDevs, 0, sizeof gDevs);
        disk = dev_new(KIND_DISK, 0);
        keys = dev_new(KIND_KEYBOARD, 1);
        hub = dev_new(KIND_HUB, 0);
        if (i % 4u == 3u) {
            plug(hub, 1u + i % 3u, disk);
            plug(hub, 4u, keys);
            plug(NULL, port, hub);
            poll_for(900u);
            CHECK(gCount == 3u);
        } else {
            plug(NULL, port, i % 4u == 1u ? keys : disk);
            poll_for(400u);
            CHECK(gCount == 1u);
        }
        d = find(i % 4u == 1u ? keys : disk);
        CHECK(d != NULL);
        if (d != NULL) {
            CHECK(open_all(d) == USB_OK);
            if (i % 4u == 1u) {
                memset(&reports, 0, sizeof reports);
                reports.bus = BUS_BASE + MEM_DATA;
                reports.length = 8u;
                CHECK(usb_pipe_submit(d, 0x81u, &reports) == USB_OK);
            } else {
                disk->out_limit = i % 3u == 0u ? 64u : 0u;
                xfer_init(&x, 0u, 500u + i * 97u, 0u);
                CHECK(usb_pipe_submit(d, 0x02u, &x.r) == USB_OK);
                submitted++;
                poll_for(i % 7u);
            }
        }
        unplug(i % 4u == 3u ? hub : i % 4u == 1u ? keys : disk);
        poll_for(60u);
        if (i % 4u != 1u) {
            finished += x.finished;
            CHECK(x.finished == 1u);
        }
        CHECK(gLive == 0u && gCount == 0u && gHc.free_tds == OHCI_MAX_TDS);
    }
    CHECK(submitted == finished);
    expect_empty();
}

static void test_card_removed(void)
{
    Dev *hub, *disk, *keys;
    usb_device *a;
    Xfer x, y;

    gTest = "card removed";
    build_hub(&hub, &disk, &keys);
    a = find(disk);
    CHECK(a != NULL);
    if (a == NULL)
        return;
    CHECK(open_all(a) == USB_OK);
    disk->out_limit = 64u;
    xfer_init(&x, 0u, 8192u, 0u);
    xfer_init(&y, 0u, 8192u, 0u);
    CHECK(usb_pipe_submit(a, 0x02u, &x.r) == USB_OK);
    CHECK(usb_pipe_submit(a, 0x02u, &y.r) == USB_OK);
    poll_for(5u);
    gCard.gone = 1u;
    CHECK(ohci_interrupt(&gHc) == OHCI_IRQ_ERROR);
    usb_bus_poll(&gBus);
    CHECK(x.finished == 1u && x.result == USB_ERR_GONE);
    CHECK(y.finished == 1u && y.result == USB_ERR_GONE);
    CHECK(gRemoved == 3u && gProblems[USB_PROBLEM_CONTROLLER] == 1u);
    CHECK(ohci_interrupt(&gHc) == 0u);
    expect_empty();

    /* told by the system instead, in the middle of a frame wait */
    one_disk(&disk);
    ohci_card_removed(&gHc);
    usb_bus_poll(&gBus);
    CHECK(gRemoved == 1u);
    expect_empty();

    /* unrecoverable error */
    a = one_disk(&disk);
    if (a == NULL)
        return;
    disk->out_limit = 64u;
    xfer_init(&x, 0u, 8192u, 0u);
    CHECK(usb_pipe_submit(a, 0x02u, &x.r) == USB_OK);
    poll_for(3u);
    gCard.status |= 0x10u;
    usb_bus_poll(&gBus);
    CHECK(x.finished == 1u && x.result == USB_ERR_HOST);
    CHECK((gCard.control & 0xC0u) == 0u);
    expect_empty();

    /* orderly shutdown */
    a = one_disk(&disk);
    if (a == NULL)
        return;
    disk->out_limit = 64u;
    xfer_init(&x, 0u, 8192u, 0u);
    CHECK(usb_pipe_submit(a, 0x02u, &x.r) == USB_OK);
    poll_for(3u);
    usb_bus_shutdown(&gBus);
    ohci_shutdown(&gHc);
    CHECK(x.finished == 1u && gRemoved == 1u);
    expect_empty();
}

static void test_enumeration_failures(void)
{
    Dev *disk;
    uint32_t k;

    gTest = "enumeration failures";
    fresh();
    disk = dev_new(KIND_DISK, 0);
    disk->silent_setups = 2u;
    plug(NULL, 1u, disk);
    start();
    poll_for(1500u);
    CHECK(gAdded == 1u && gProblems[USB_PROBLEM_ENUMERATION] == 0u);
    unplug(disk);
    poll_for(100u);
    expect_empty();

    fresh();
    disk = dev_new(KIND_DISK, 0);
    disk->silent_setups = 1000u;
    plug(NULL, 1u, disk);
    start();
    poll_for(2000u);
    CHECK(gAdded == 0u && gProblems[USB_PROBLEM_ENUMERATION] == 1u);
    CHECK((gCard.port[0] & ST_ENABLE) == 0u);
    CHECK(disk->silent_setups == 997u);                 /* three tries, then left alone */
    disk->silent_setups = 0u;
    unplug(disk);
    poll_for(50u);
    plug(NULL, 1u, disk);
    poll_for(600u);
    CHECK(gAdded == 1u);
    unplug(disk);
    poll_for(100u);
    expect_empty();

    /* no memory, at each allocation a hub with two devices makes */
    for (k = 1u; k <= 7u; k++) {
        Dev *hub, *keys;
        fresh();
        hub = dev_new(KIND_HUB, 0);
        disk = dev_new(KIND_DISK, 0);
        keys = dev_new(KIND_KEYBOARD, 1);
        plug(hub, 1u, disk);
        plug(hub, 2u, keys);
        plug(NULL, 1u, hub);
        gFailAt = k;
        start();
        poll_for(1500u);
        CHECK(gProblems[USB_PROBLEM_NO_RESOURCES] == 1u);
        unplug(hub);
        poll_for(100u);
        expect_empty();
    }

    /* unplugged at every moment of its enumeration */
    for (k = 1u; k < 700u; k += 3u) {
        Dev *hub = NULL;
        fresh();
        disk = dev_new(KIND_DISK, 0);
        if (k % 2u == 0u) {
            hub = dev_new(KIND_HUB, 0);
            plug(hub, 2u, disk);
            plug(NULL, 1u, hub);
        } else {
            plug(NULL, 1u, disk);
        }
        start();
        gUnplugLater = hub != NULL ? hub : disk;
        gUnplugAt = gModelFrames + k;
        poll_for(1200u);
        CHECK(gCount == 0u);
        expect_empty();
    }
}

/* The card pulled out at every moment of the bus coming up. */
static void test_card_removed_any_time(void)
{
    uint32_t k;

    gTest = "card removed at any moment";
    for (k = 1u; k < 900u; k += 3u) {
        Dev *hub, *disk;
        fresh();
        hub = dev_new(KIND_HUB, 0);
        disk = dev_new(KIND_DISK, 0);
        plug(hub, 2u, disk);
        plug(NULL, 1u, hub);
        start();
        gCardGoneAt = gModelFrames + k;
        poll_for(1200u);
        CHECK(gCount == 0u);
        CHECK(gProblems[USB_PROBLEM_CONTROLLER] == 1u);
        expect_empty();
    }
}

static void test_power_and_depth(void)
{
    Dev *hub, *disk, *inner, *chain[6];
    uint32_t i;

    gTest = "power and depth";
    fresh();
    hub = dev_new(KIND_HUB, 0);
    hub->self_powered = 0u;
    hub->max_power = 50u;
    disk = dev_new(KIND_DISK, 0);
    disk->self_powered = 0u;
    disk->max_power = 100u;                             /* 200 mA from a 100 mA port */
    inner = dev_new(KIND_HUB, 0);
    inner->self_powered = 0u;
    inner->max_power = 50u;                             /* fits the number, but not the rule */
    plug(hub, 1u, disk);
    plug(hub, 2u, inner);
    plug(NULL, 1u, hub);
    start();
    poll_for(1500u);
    CHECK(gAdded == 1u && gProblems[USB_PROBLEM_NO_POWER] == 2u);
    unplug(disk);
    disk->max_power = 50u;
    plug(hub, 1u, disk);
    poll_for(500u);
    CHECK(gAdded == 2u);
    unplug(hub);
    poll_for(100u);
    expect_empty();

    fresh();
    for (i = 0u; i < 6u; i++) {
        chain[i] = dev_new(KIND_HUB, 0);
        if (i > 0u)
            plug(chain[i - 1u], 1u, chain[i]);
    }
    disk = dev_new(KIND_DISK, 0);
    plug(chain[4], 2u, disk);                           /* a disk behind five hubs is fine */
    plug(NULL, 1u, chain[0]);
    start();
    poll_for(6000u);
    CHECK(gAdded == 6u && gProblems[USB_PROBLEM_TOO_DEEP] == 1u);
    CHECK(find(disk) != NULL && find(disk)->depth == 5u);
    CHECK(find(chain[5]) == NULL);
    unplug(chain[0]);
    poll_for(200u);
    expect_empty();
}

/* The list of interrupt endpoints: each one is served as often as it asks. */
static void test_interrupt_schedule(void)
{
    static const uint32_t intervals[4] = { 1u, 3u, 8u, 255u };
    static const uint32_t expected[4] = { 32u, 16u, 4u, 1u };
    uint32_t endpoint[4], i, f;
    usb_endpoint_params p;

    gTest = "interrupt schedule";
    fresh();
    start();
    for (i = 0u; i < 4u; i++) {
        p.device = 9u + i;
        p.address = 0x81u;
        p.type = USB_TYPE_INTERRUPT;
        p.max_packet = 8u;
        p.interval = intervals[i];
        p.speed = USB_SPEED_FULL;
        CHECK(gHc.ops.endpoint_open(&gHc, &p, &endpoint[i]) == USB_OK);
    }
    for (i = 0u; i < 4u; i++) {
        uint32_t served = 0u;
        for (f = 0u; f < 32u; f++) {
            uint32_t ed = rd(BUS_BASE + 4u * f), guard = 0u;
            while (ed != 0u && guard++ < 10u) {
                if ((rd(ed) & 0x7Fu) == 9u + i)
                    served++;
                ed = rd(ed + 12u);
            }
        }
        CHECK(served == expected[i]);
    }
    p.speed = USB_SPEED_LOW;
    p.type = USB_TYPE_BULK;
    CHECK(gHc.ops.endpoint_open(&gHc, &p, &i) == USB_ERR_INVALID);
    p.speed = USB_SPEED_FULL;
    p.type = USB_TYPE_ISOCHRONOUS;
    CHECK(gHc.ops.endpoint_open(&gHc, &p, &i) == USB_ERR_INVALID);
    for (i = 0u; i < 4u; i++)
        gHc.ops.endpoint_close(&gHc, endpoint[i], USB_ERR_ABORTED);
    for (f = 0u; f < 32u; f++)
        CHECK(rd(BUS_BASE + 4u * f) == 0u);
    expect_empty();
}

static int run(void)
{
    gMem = gRawMem + (4096u - (uint32_t)((uintptr_t)gRawMem & 4095u));
    test_takeover();
    test_enumeration();
    test_polled();
    test_bulk_pages();
    test_short_packets();
    test_stall();
    test_abort();
    test_removal_in_flight();
    test_control_timeout();
    test_recovery_in_callback();
    test_hub();
    test_over_current();
    test_hub_local_power();
    test_delay_interrupt();
    test_cycles();
    test_card_removed();
    test_card_removed_any_time();
    test_enumeration_failures();
    test_power_and_depth();
    test_interrupt_schedule();
    gTest = "model";
    CHECK(gViolations == 0u);
    CHECK(gToggleErrors == 0u);
    t_print("USB core: ");
    t_number(gChecks);
    t_print(" checks, ");
    t_number(gFailures);
    t_print(" failed\n");
    return gFailures == 0u ? 0 : 1;
}

#ifdef USB_TEST_BARE
void _start(void)
{
    (void)system_call(1, run(), 0, 0);
}
#else
int main(void)
{
    return run();
}
#endif
