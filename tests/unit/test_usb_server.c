/*
 * test_usb_server.c: the whole USB path on the host, without Copland: USBLib's calls -> messages ->
 * USBServer -> proxy -> OpenHCI plug-in table -> controller core -> the model card of usb_test_model.h.
 * The kernel, the registry and the memory services are stand-ins.
 */
#include <stddef.h>
#include <stdint.h>

#define MEM_SIZE (1024u * 1024u)

#include "usb_test_bare.h"

#ifdef USB_TEST_BARE
/* fixed blocks, enough for the messages and device records of this test */
#define HEAP_BLOCKS 96u
#define HEAP_BLOCK  (20u * 1024u)
static uint8_t heap[HEAP_BLOCKS][HEAP_BLOCK] __attribute__((aligned(8)));
static uint8_t heapUsed[HEAP_BLOCKS];
static void *malloc(size_t size)
{
    uint32_t i;
    for (i = 0u; i < HEAP_BLOCKS && size <= HEAP_BLOCK; i++)
        if (heapUsed[i] == 0u) {
            heapUsed[i] = 1u;
            return heap[i];
        }
    return NULL;
}
static void free(void *p)
{
    if (p != NULL)
        heapUsed[(uint32_t)((uint8_t *)p - &heap[0][0]) / HEAP_BLOCK] = 0u;
}
#else
#include <stdlib.h>
#endif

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

#include "usb_server.h"
#include "usb_lib.h"
#include "usb_ohci_glue.h"
#include "usb_test_model.h"

static uint32_t gChecks, gFailures;
static const char *gTest = "";

static void check(int ok, int line, const char *what)
{
    gChecks++;
    if (!ok && ++gFailures < 40u) {
        t_print("FAIL ");
        t_print(gTest);
        t_print(" line ");
        t_number((uint32_t)line);
        t_print(": ");
        t_print(what);
        t_print("\n");
    }
}
#define CHECK(x) check((x) ? 1 : 0, __LINE__, #x)

extern const usb_plugin_table ThePluginDispatchTable;

/* ---- the machine under the plug-in ---------------------------------------------------------------- */
#define PAGES (MEM_SIZE / 4096u)
static uint8_t  gPageUsed[PAGES];
static uint32_t gPagesLive, gDmaFail, gGlueOpen;

static void test_sync(void *c, const volatile void *a, uint32_t n, uint32_t direction)
{
    (void)c; (void)a; (void)n; (void)direction;
}

static void test_delay_us(void *c, uint32_t us) { (void)c; run_us(us); }

/* A card that was pulled out must not be touched: on the real machine that is a machine check. */
static uint32_t gForbidden;

static uint32_t test_read(void *c, uint32_t offset)
{
    if (gForbidden != 0u)
        violation("register read of a removed card");
    return card_read(c, offset);
}

static void test_write(void *c, uint32_t offset, uint32_t value)
{
    if (gForbidden != 0u)
        violation("register write to a removed card");
    card_write(c, offset, value);
}

int usb_glue_open(usb_ohci_card *card, uintptr_t entry, ohci_platform *platform)
{
    (void)card;
    if (entry == 0u)
        return -1;
    platform->context = NULL;
    platform->read32 = test_read;
    platform->write32 = test_write;
    platform->sync = test_sync;
    platform->delay_us = test_delay_us;
    gGlueOpen++;
    return 0;
}

void usb_glue_close(usb_ohci_card *card, int removed) { (void)card; (void)removed; gGlueOpen--; }

usb_result usb_glue_dma_allocate(usb_ohci_card *card, uint32_t size, usb_dma_block *block)
{
    uint32_t pages = (size + 4095u) / 4096u, first, i;
    (void)card;
    if (gDmaFail != 0u)
        return USB_ERR_NO_MEMORY;
    for (first = 0u; first + pages <= PAGES; first++) {
        for (i = 0u; i < pages && gPageUsed[first + i] == 0u; i++)
            ;
        if (i < pages)
            continue;
        for (i = 0u; i < pages; i++)
            gPageUsed[first + i] = (uint8_t)(i == 0u ? 1u : 2u);
        gPagesLive += pages;
        block->cpu = gMem + 4096u * first;
        block->bus = BUS_BASE + 4096u * first;
        block->cookie = pages;
        memset(block->cpu, 0xEE, 4096u * pages);
        return USB_OK;
    }
    return USB_ERR_NO_MEMORY;
}

void usb_glue_dma_free(usb_ohci_card *card, usb_dma_block *block)
{
    uint32_t first = (block->bus - BUS_BASE) / 4096u, i;
    (void)card;
    if (block->cpu == NULL || gPageUsed[first] != 1u) {
        violation("memory freed twice or never given");
        return;
    }
    for (i = 0u; i < block->cookie; i++)
        gPageUsed[first + i] = 0u;
    gPagesLive -= block->cookie;
    block->cpu = NULL;
}

int usb_glue_interrupt_start(usb_ohci_card *card) { (void)card; return 0; }
void usb_glue_interrupt_stop(usb_ohci_card *card) { (void)card; }

/* ---- the system under the server ------------------------------------------------------------------ */
static usb_server    gServer;
static uint32_t      gAllocations, gNodes, gNodeFail, gProcess = 100u, gWatched;
static usb_node_info gNode[64];
static uint8_t       gNodeUsed[64];

static void *sys_allocate(void *c, uint32_t size) { (void)c; gAllocations++; return malloc(size); }
static void sys_release(void *c, void *m) { (void)c; gAllocations--; free(m); }
static void sys_delay_ms(void *c, uint32_t ms) { (void)c; run_us(ms * 1000u); }
static uint32_t sys_now_ms(void *c) { (void)c; return gModelFrames; }

typedef struct Message {
    uint8_t  *request;              /* the kernel's copy of what was sent */
    void     *reply;
    uint32_t  cap, size, replied;
    uint32_t *scratch;              /* asynchronous: the reply's size goes here */
} Message;
#define MESSAGES 4096u
static Message  gMessages[MESSAGES];
static uint32_t gMessageCount, gUnanswered;

static void sys_reply(void *c, uint32_t id, const void *reply, uint32_t size)
{
    Message *m = &gMessages[id % MESSAGES];
    (void)c;
    if (m->replied != 0u) {
        violation("a message answered twice");
        return;
    }
    if (size > m->cap)
        violation("reply larger than the client's room");
    else
        memcpy(m->reply, reply, size);
    m->replied = 1u;
    m->size = size;
    gUnanswered--;
    if (m->scratch != NULL)
        m->scratch[0] = size;
    free(m->request);
    m->request = NULL;
}

static int sys_node_add(void *c, uint32_t key, const usb_node_info *info, void **node)
{
    uint32_t i;
    (void)c; (void)key;
    if (gNodeFail != 0u)
        return -1;
    for (i = 0u; i < 64u; i++)
        if (gNodeUsed[i] == 0u) {
            gNodeUsed[i] = 1u;
            gNode[i] = *info;
            *node = &gNodeUsed[i];
            gNodes++;
            return 0;
        }
    return -1;
}

static void sys_node_remove(void *c, void *node)
{
    uint8_t *used = (uint8_t *)node;
    (void)c;
    if (*used != 1u)
        violation("node removed twice");
    *used = 0u;
    gNodes--;
}

/* the process that halts the machine; 0: whoever asks */
static uint32_t gHaltingProcess;

static int sys_may_quiesce(void *c, uint32_t process)
{
    (void)c;
    return gHaltingProcess == 0u || process == gHaltingProcess;
}

static void sys_watch(void *c, uint32_t process, int watch)
{
    (void)c; (void)process;
    if (watch != 0)
        gWatched++;
    else
        gWatched--;
}

/* ---- the kernel under USBLib ---------------------------------------------------------------------- */
static uint32_t post(const void *message, uint32_t size, void *reply, uint32_t cap, uint32_t *scratch)
{
    uint32_t id = gMessageCount++ % MESSAGES;
    Message *m = &gMessages[id];
    uint8_t *copy = (uint8_t *)malloc(size != 0u ? size : 1u);
    memcpy(copy, message, size);
    m->request = copy;
    m->reply = reply;
    m->cap = cap;
    m->replied = 0u;
    m->scratch = scratch;
    gUnanswered++;
    usb_server_message(&gServer, id, gProcess, copy, size, cap);
    return id;
}

static void pass(uint32_t ms)
{
    while (ms-- > 0u) {
        run_us(1000u);
        usb_server_poll(&gServer);
    }
}

int32_t usb_lib_send(const void *message, uint32_t size, void *reply, uint32_t reply_size)
{
    uint32_t id = post(message, size, reply, reply_size, NULL), waited;
    for (waited = 0u; gMessages[id].replied == 0u && waited < 20000u; waited++)
        pass(1u);
    return gMessages[id].replied != 0u ? 0 : -1;
}

int32_t usb_lib_post(const void *message, uint32_t size, void *reply, uint32_t reply_size,
                     const void *notification, uint32_t *scratch)
{
    (void)notification;
    (void)post(message, size, reply, reply_size, scratch);
    return 0;
}

/* ---- helpers -------------------------------------------------------------------------------------- */
#define CARD_KEY 7u

static usb_result attach(void)
{
    return usb_server_attach(&gServer, &ThePluginDispatchTable, 1u, 2u, 3u, CARD_KEY);
}

static void fresh(void)
{
    static const usb_server_system system = { NULL, sys_allocate, sys_release, sys_delay_ms, sys_now_ms,
                                              sys_reply, sys_node_add, sys_node_remove, sys_watch, sys_may_quiesce };
    card_power_on();
    memset(gPageUsed, 0, sizeof gPageUsed);
    memset(gNodeUsed, 0, sizeof gNodeUsed);
    memset(gMessages, 0, sizeof gMessages);
    gPagesLive = gDmaFail = gGlueOpen = gAllocations = gNodes = gNodeFail = gWatched = 0u;
    gMessageCount = gUnanswered = 0u;
    gProcess = 100u;
    usb_server_init(&gServer, &system);
}

/* Everything back: after a shutdown or a detach nothing may be left. */
static void expect_nothing(void)
{
    CHECK(gAllocations == 0u);
    CHECK(gPagesLive == 0u);
    CHECK(gNodes == 0u);
    CHECK(gGlueOpen == 0u);
}

static USBDeviceID find_class(uint32_t interface_class)
{
    USBDeviceID ids[64];
    uint32_t count = 0u, i;
    USBDeviceInfo info;
    if (USBGetDeviceList(ids, 64u, &count) != USB_OK)
        return 0u;
    for (i = 0u; i < count && i < 64u; i++)
        if (USBGetDeviceInfo(ids[i], &info) == USB_OK && info.interface_class == interface_class)
            return ids[i];
    return 0u;
}

static uint8_t gBuffer[USB_BUFFER_SIZE(60000u)];
#define DATA ((uint8_t *)USB_BUFFER_DATA(gBuffer))

static void pattern(uint8_t *p, uint32_t n, uint32_t seed)
{
    uint32_t i;
    for (i = 0u; i < n; i++)
        p[i] = (uint8_t)(i * 7u + seed + (i >> 9));
}

static int matches(const uint8_t *p, uint32_t n, uint32_t seed)
{
    uint32_t i;
    for (i = 0u; i < n; i++)
        if (p[i] != (uint8_t)(i * 7u + seed + (i >> 9)))
            return 0;
    return 1;
}

static Dev *disk_on(Dev *parent, uint32_t port)
{
    Dev *d = dev_new(KIND_DISK, 0);
    plug(parent, port, d);
    return d;
}

static USBHandle open_disk(Dev **model)
{
    USBHandle handle = 0u;
    fresh();
    *model = disk_on(NULL, 1u);
    CHECK(attach() == USB_OK);
    pass(1000u);
    CHECK(USBOpen(find_class(8u), &handle) == USB_OK);
    return handle;
}

static int32_t control(USBHandle handle, uint32_t type, uint32_t request, uint32_t value, uint32_t index,
                       void *buffer, uint32_t length, uint32_t *actual)
{
    USBControlRequest r;
    r.request_type = type;
    r.request = request;
    r.value = value;
    r.index = index;
    r.length = length;
    r.timeout_ms = 0u;
    return USBControl(handle, &r, buffer, actual);
}

/* ---- tests ---------------------------------------------------------------------------------------- */
static void test_list_and_info(void)
{
    Dev *hub;
    USBDeviceID ids[64], disk, keys, hub_id;
    USBDeviceInfo info = { 0 }, above = { 0 }; /* CHECK goes on after a failed call */
    uint32_t count = 0u, actual = 0u;
    USBHandle handle = 0u;

    gTest = "list and info";
    fresh();
    hub = dev_new(KIND_HUB, 0);
    plug(NULL, 1u, hub);
    plug(hub, 2u, dev_new(KIND_KEYBOARD, 1));
    disk_on(NULL, 2u);
    CHECK(attach() == USB_OK);
    CHECK(attach() == USB_OK);                          /* told twice */
    pass(2000u);
    CHECK(USBGetDeviceList(ids, 64u, &count) == USB_OK && count == 3u && gNodes == 3u);
    CHECK(USBGetDeviceList(ids, 1u, &count) == USB_OK && count == 3u);
    disk = find_class(8u);
    keys = find_class(3u);
    hub_id = find_class(9u);
    CHECK(disk != 0u && keys != 0u && hub_id != 0u);
    CHECK(USBGetDeviceInfo(disk, &info) == USB_OK);
    CHECK(info.vendor == 0x1234u && info.product == 0x5678u && info.port == 2u && info.hub == 0u);
    CHECK(info.endpoint_count == 2u && info.endpoint_address[0] == 0x81u && info.endpoint_type[1] == 2u);
    CHECK(USBGetDeviceInfo(keys, &info) == USB_OK && USBGetDeviceInfo(hub_id, &above) == USB_OK);
    CHECK(info.speed == (uint32_t)USB_SPEED_LOW && info.hub == USB_WHOLE_DEVICE(above.id) && info.port == 2u);
    CHECK(USBGetConfiguration(disk, gBuffer, 1000u, &actual) == USB_OK && actual == 32u);
    CHECK(DATA[0] == 9u && DATA[1] == 2u && DATA[2] == 32u);
    CHECK(USBOpen(hub_id, &handle) == USB_ERR_INVALID);
    CHECK(USBGetDeviceInfo(disk + 0x10000u, &info) == USB_ERR_GONE);
    CHECK(USBGetDeviceInfo(0u, &info) == USB_ERR_GONE);
    usb_server_shutdown(&gServer);
    expect_nothing();
}

static void test_open_rules(void)
{
    Dev *disk;
    USBHandle handle = open_disk(&disk), other = 0u;
    USBDeviceID id = find_class(8u);

    gTest = "open rules";
    CHECK(gWatched == 1u);
    CHECK(USBOpen(id, &other) == USB_ERR_INVALID);                          /* in use */
    CHECK(USBOpen(USB_WHOLE_DEVICE(id), &other) == USB_ERR_INVALID);
    gProcess = 101u;
    CHECK(USBClose(handle) == USB_ERR_INVALID);                             /* not its handle */
    CHECK(USBClearStall(handle, 0x81u) == USB_ERR_INVALID);
    gProcess = 100u;
    CHECK(USBClearStall(handle, 0x80u) == USB_ERR_INVALID);                 /* never endpoint 0 */
    CHECK(USBAbort(handle, 0x83u) == USB_ERR_INVALID);
    CHECK(USBClose(handle) == USB_OK && gWatched == 0u);
    CHECK(USBClose(handle) == USB_ERR_INVALID);
    CHECK(USBOpen(id, &other) == USB_OK && other != handle);
    usb_server_shutdown(&gServer);
    CHECK(gWatched == 1u || gWatched == 0u);
    expect_nothing();
}

static void test_transfers(void)
{
    Dev *disk;
    USBHandle handle = open_disk(&disk);
    uint32_t actual = 0u;

    gTest = "transfers";
    pattern(DATA, 40000u, 3u);
    CHECK(USBTransfer(handle, 0x02u, gBuffer, 40000u, 0u, 0u, &actual) == USB_OK && actual == 40000u);
    CHECK(disk->out_length == 40000u && matches(disk->out, 40000u, 3u));
    CHECK(matches(DATA, 40000u, 3u));                   /* the pieces' headers were put back */

    pattern(disk->in, 40000u, 9u);
    disk->in_length = 40000u;
    memset(DATA, 0, 40000u);
    CHECK(USBTransfer(handle, 0x81u, gBuffer, 40000u, 0u, 0u, &actual) == USB_OK && actual == 40000u);
    CHECK(matches(DATA, 40000u, 9u));

    disk->in_pos = 0u;
    disk->in_length = 20000u;                           /* short in the second piece */
    CHECK(USBTransfer(handle, 0x81u, gBuffer, 40000u, USB_XFER_SHORT_OK, 0u, &actual) == USB_OK
          && actual == 20000u && matches(DATA, 20000u, 9u));
    disk->in_pos = 0u;
    disk->in_length = 100u;
    CHECK(USBTransfer(handle, 0x81u, gBuffer, 512u, 0u, 0u, &actual) == USB_ERR_SHORT && actual == 100u);

    disk->out_length = 0u;
    CHECK(USBTransfer(handle, 0x02u, gBuffer, 0u, 0u, 0u, &actual) == USB_OK && actual == 0u);
    CHECK(USBTransfer(handle, 0x07u, gBuffer, 8u, 0u, 0u, &actual) == USB_ERR_INVALID);

    CHECK(control(handle, USB_DIR_IN, USB_REQ_GET_DESCRIPTOR, USB_DESC_DEVICE << 8, 0u, gBuffer, 18u, &actual) == USB_OK && actual == 18u && DATA[0] == 18u && DATA[1] == 1u);
    CHECK(control(handle, 0u, USB_REQ_SET_ADDRESS, 5u, 0u, gBuffer, 0u, &actual) == USB_ERR_INVALID);
    CHECK(control(handle, 0u, USB_REQ_SET_CONFIGURATION, 0u, 0u, gBuffer, 0u, &actual)
          == USB_ERR_INVALID);
    CHECK(control(handle, USB_RT_ENDPOINT, USB_REQ_CLEAR_FEATURE, 0u, 0x81u, gBuffer, 0u, &actual)
          == USB_ERR_INVALID);
    CHECK(control(handle, USB_DIR_IN | USB_RT_CLASS | USB_RT_INTERFACE, 0xEEu, 0u, 0u, gBuffer, 1u, &actual) == USB_ERR_STALL);

    disk->halted[1u * 2u + 1u] = 1u;
    disk->in_pos = 0u;
    disk->in_length = 512u;
    CHECK(USBTransfer(handle, 0x81u, gBuffer, 512u, 0u, 0u, &actual) == USB_ERR_STALL);
    CHECK(USBTransfer(handle, 0x81u, gBuffer, 512u, 0u, 0u, &actual) == USB_ERR_HALTED);
    CHECK(USBClearStall(handle, 0x81u) == USB_OK);
    CHECK(USBTransfer(handle, 0x81u, gBuffer, 512u, 0u, 0u, &actual) == USB_OK && matches(DATA, 512u, 9u));

    CHECK(USBTransfer(handle, 0x81u, gBuffer, 64u, 0u, 50u, &actual) == USB_ERR_TIMEOUT);

    /* the next user of the interface goes on with the right data toggle */
    CHECK(USBClose(handle) == USB_OK);
    CHECK(USBOpen(find_class(8u), &handle) == USB_OK);
    disk->in_pos = 0u;
    CHECK(USBTransfer(handle, 0x81u, gBuffer, 64u, 0u, 0u, &actual) == USB_OK && actual == 64u);
    CHECK(gToggleErrors == 0u);
    usb_server_shutdown(&gServer);
    expect_nothing();
}

static void test_without_waiting(void)
{
    Dev *disk;
    USBHandle handle = open_disk(&disk);
    static uint8_t buffers[20][USB_BUFFER_SIZE(64u)];
    uint32_t actual = 0u, i, refused = 0u;
    int dummy = 0;

    gTest = "without waiting";
    CHECK(USBSubmit(handle, 0x81u, buffers[0], 64u, 0u, 0u, &dummy) == 0);
    CHECK(USBResult(buffers[0], &actual) == USB_PENDING);
    pass(20u);
    CHECK(USBResult(buffers[0], &actual) == USB_PENDING);
    pattern(disk->in, 64u, 5u);
    disk->in_length = 64u;
    pass(20u);
    CHECK(USBResult(buffers[0], &actual) == USB_OK && actual == 64u);
    CHECK(matches((const uint8_t *)USB_BUFFER_DATA(buffers[0]), 64u, 5u));
    CHECK(USBSubmit(handle, 0x81u, buffers[0], USB_MAX_DATA + 1u, 0u, 0u, &dummy) == USB_ERR_INVALID);
    CHECK(USBSubmit(handle, 0x81u, buffers[0], 64u, 0u, 0u, NULL) == USB_ERR_INVALID);

    /* more at once than there are buffers: the rest are refused, not lost */
    for (i = 0u; i < 20u; i++)
        CHECK(USBSubmit(handle, 0x81u, buffers[i], 64u, 0u, 0u, &dummy) == 0);
    for (i = 0u; i < 20u; i++)
        if (USBResult(buffers[i], &actual) == USB_ERR_NO_MEMORY)
            refused++;
    CHECK(refused == 4u && gUnanswered == 16u);
    CHECK(USBAbort(handle, 0x81u) == USB_OK);
    CHECK(gUnanswered == 0u && USBResult(buffers[0], &actual) == USB_ERR_ABORTED);
    usb_server_shutdown(&gServer);
    expect_nothing();
}

static void test_client_dies(void)
{
    Dev *disk;
    USBHandle handle = open_disk(&disk), again = 0u;
    static uint8_t buffer[USB_BUFFER_SIZE(4096u)];
    uint32_t round, actual = 0u, pages;
    int dummy = 0;

    gTest = "client dies";
    disk->out_limit = 64u;                              /* NAKs for ever: stays in flight */
    CHECK(USBSubmit(handle, 0x02u, buffer, 4096u, 0u, 0u, &dummy) == 0);
    CHECK(USBSubmit(handle, 0x81u, buffer, 64u, 0u, 0u, &dummy) == 0);
    pass(10u);
    CHECK(gUnanswered == 2u);
    usb_server_process_died(&gServer, gProcess);
    CHECK(gUnanswered == 0u && gWatched == 0u);         /* both ended, in the server's memory */
    pages = gPagesLive;
    for (round = 0u; round < 100u; round++) {
        gProcess = 200u + round;
        CHECK(USBOpen(find_class(8u), &again) == USB_OK);
        CHECK(USBSubmit(again, 0x02u, buffer, 4096u, 0u, 0u, &dummy) == 0);
        pass(3u);
        usb_server_process_died(&gServer, gProcess);
    }
    CHECK(gPagesLive == pages && gUnanswered == 0u && gWatched == 0u);
    disk->out_limit = 0u;
    CHECK(USBOpen(find_class(8u), &again) == USB_OK);
    CHECK(USBTransfer(again, 0x02u, buffer, 128u, 0u, 1000u, &actual) == USB_OK && actual == 128u);
    usb_server_shutdown(&gServer);
    expect_nothing();
}

static void test_unplug_in_flight(void)
{
    Dev *disk;
    USBHandle handle = open_disk(&disk), again = 0u;
    static uint8_t buffer[USB_BUFFER_SIZE(64u)];
    USBDeviceID old = find_class(8u);
    uint32_t actual = 0u;
    int dummy = 0;

    gTest = "unplug in flight";
    CHECK(USBSubmit(handle, 0x81u, buffer, 64u, 0u, 0u, &dummy) == 0);
    pass(10u);
    unplug(disk);
    pass(300u);
    CHECK(USBResult(buffer, &actual) == USB_ERR_GONE || USBResult(buffer, &actual) == USB_ERR_NO_RESPONSE);
    CHECK(gNodes == 0u && gAllocations == 0u);
    CHECK(gPagesLive == 2u);                            /* the bus's and the controller's */
    CHECK(USBTransfer(handle, 0x81u, buffer, 64u, 0u, 0u, &actual) == USB_ERR_GONE);
    CHECK(USBClose(handle) == USB_OK);
    CHECK(USBOpen(old, &again) == USB_ERR_GONE);
    plug(NULL, 1u, disk);
    pass(1000u);
    CHECK(find_class(8u) != 0u && find_class(8u) != old);
    usb_server_shutdown(&gServer);
    expect_nothing();
}

static void test_plug_rounds(void)
{
    Dev *hub, *disk, *keys;
    uint32_t round, actual = 0u, pages, allocations;
    USBHandle handle = 0u;

    gTest = "200 plug rounds";
    fresh();
    CHECK(attach() == USB_OK);
    pass(10u);
    pages = gPagesLive;
    allocations = gAllocations;
    CHECK(pages == 2u && allocations == 0u);
    hub = dev_new(KIND_HUB, 0);
    disk = dev_new(KIND_DISK, 0);
    keys = dev_new(KIND_KEYBOARD, 1);
    for (round = 0u; round < 200u; round++) {
        plug(NULL, 1u, hub);
        plug(hub, 1u, disk);
        plug(NULL, 2u, keys);
        pass(1500u);
        CHECK(gNodes == 3u);
        CHECK(USBOpen(find_class(8u), &handle) == USB_OK);
        disk->out_length = 0u;
        CHECK(USBTransfer(handle, 0x02u, gBuffer, 512u, 0u, 1000u, &actual) == USB_OK && actual == 512u);
        unplug(disk);
        unplug(hub);
        unplug(keys);
        pass(300u);
        CHECK(USBClose(handle) == USB_OK);
        CHECK(gNodes == 0u && gAllocations == allocations && gPagesLive == pages);
        if (gFailures != 0u)
            break;
    }
    usb_server_shutdown(&gServer);
    expect_nothing();
}

static void test_ends(void)
{
    Dev *disk;
    USBHandle handle = open_disk(&disk);
    static uint8_t buffer[USB_BUFFER_SIZE(64u)];
    USBDeviceID ids[4];
    uint32_t count = 0u, actual = 0u;
    int dummy = 0;

    gTest = "quiesce, removal, failures";
    CHECK(USBSubmit(handle, 0x81u, buffer, 64u, 0u, 0u, &dummy) == 0);
    /* any other process is refused and nothing stops */
    gHaltingProcess = 0x7001u;
    CHECK(USBQuiesce() == USB_ERR_INVALID);
    CHECK((gCard.control & 0xC0u) == 0x80u && USBGetDeviceList(ids, 4u, &count) == USB_OK && count != 0u);
    gHaltingProcess = 0u;
    CHECK(USBQuiesce() == USB_OK);
    CHECK(gUnanswered == 0u && USBResult(buffer, &actual) != USB_PENDING);
    CHECK((gCard.control & 0xC0u) == 0u);               /* USBRESET: no list, no bus master cycle */
    CHECK(USBGetDeviceList(ids, 4u, &count) == USB_ERR_GONE);
    CHECK(attach() == USB_ERR_INVALID);
    expect_nothing();

    handle = open_disk(&disk);
    CHECK(USBSubmit(handle, 0x81u, buffer, 64u, 0u, 0u, &dummy) == 0);
    pass(5u);
    gCard.gone = 1u;                                    /* the card is pulled out */
    gForbidden = 1u;
    usb_server_detach(&gServer, CARD_KEY, 1);
    gForbidden = 0u;
    CHECK(gUnanswered == 0u && USBResult(buffer, &actual) == USB_ERR_GONE);
    expect_nothing();

    handle = open_disk(&disk);
    CHECK(USBSubmit(handle, 0x81u, buffer, 64u, 0u, 0u, &dummy) == 0);
    gCard.gone = 1u;                                    /* noticed by the poll first */
    pass(20u);
    CHECK(gUnanswered == 0u && gNodes == 0u);
    usb_server_detach(&gServer, CARD_KEY, 1);
    expect_nothing();

    fresh();
    gDmaFail = 1u;
    CHECK(attach() != USB_OK);
    expect_nothing();
    CHECK(usb_server_attach(&gServer, &ThePluginDispatchTable, 0u, 2u, 3u, CARD_KEY) == USB_ERR_HOST);
    expect_nothing();

    handle = open_disk(&disk);
    gDmaFail = 1u;                                      /* no buffer for a transfer */
    CHECK(USBTransfer(handle, 0x81u, buffer, 64u, 0u, 0u, &actual) == USB_ERR_NO_MEMORY);
    usb_server_shutdown(&gServer);
    expect_nothing();

    fresh();
    gNodeFail = 1u;                                     /* no registry node: the device still works */
    disk_on(NULL, 1u);
    CHECK(attach() == USB_OK);
    pass(1000u);
    CHECK(gNodes == 0u && find_class(8u) != 0u);
    usb_server_shutdown(&gServer);
    expect_nothing();
}

static void test_bad_messages(void)
{
    usb_msg m;
    uint8_t reply[64];
    uint32_t i;

    gTest = "bad messages";
    fresh();
    disk_on(NULL, 1u);
    CHECK(attach() == USB_OK);
    pass(1000u);
    memset(&m, 0xFF, sizeof m);
    for (i = 0u; i <= sizeof m; i += 4u)
        CHECK(usb_lib_send(&m, i, reply, sizeof reply) == 0);
    for (i = 0u; i < 20u; i++) {
        m.version_op = (USB_MSG_VERSION << 16) | i;
        CHECK(usb_lib_send(&m, sizeof m, reply, i < 10u ? (uint32_t)sizeof reply : 8u) == 0);
        if (i == USB_OP_QUIESCE)
            break;
    }
    /* an OUT transfer that claims more data than it sends */
    fresh();
    {
        Dev *disk;
        USBHandle handle = open_disk(&disk);
        memset(&m, 0, sizeof m);
        m.version_op = (USB_MSG_VERSION << 16) | USB_OP_TRANSFER;
        m.handle = handle;
        m.arg = 0x02u;
        m.length = 512u;
        CHECK(usb_lib_send(&m, sizeof m, reply, sizeof reply) == 0);
        CHECK(((const usb_reply *)(const void *)reply)->result == (uint32_t)USB_ERR_INVALID);
        CHECK(disk->out_length == 0u);
    }
    usb_server_shutdown(&gServer);
    expect_nothing();
}

static int run(void)
{
    gMem = gRawMem + (4096u - ((uintptr_t)gRawMem & 4095u));
    (void)over_current; (void)global_over_current; (void)hub_over_current; (void)hub_local_power;   /* the host test's */
    test_list_and_info();
    test_open_rules();
    test_transfers();
    test_without_waiting();
    test_client_dies();
    test_unplug_in_flight();
    test_plug_rounds();
    test_ends();
    test_bad_messages();
    CHECK(gViolations == 0u);
    t_print("USB server: ");
    t_number(gChecks);
    t_print(" checks, ");
    t_number(gFailures);
    t_print(" failed\n");
    return gFailures != 0u ? 1 : 0;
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
