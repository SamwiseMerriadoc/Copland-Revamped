/*
 * usb_server_d11e4.c: USBServer (Mac OS Folder:Hardware Support), the D11E4 side of usb_server.c: the
 * family, its one task, its port, the Name Registry and the controller plug-in.
 *
 * DriverFamilyMatching starts it only when a plug-in's description matched a node, so a Mac without a
 * card pays nothing but the reading of two descriptions. There is no notification for restart or shut
 * down in D11E4; the server stops the controllers when a client asks (USBQuiesce).
 */
#include "usb_d11e4.h"
#include "usb_server.h"
#include "usb_mailbox.h"

extern void     AMPGetMessageType(void *contents, uint32_t *type);
extern OSStatus DevNRegisterInterestIn(uint32_t family, uint32_t count, const uint32_t *events,
                                       uint32_t adminObject, uint32_t *registration, void *parm);
extern OSStatus DevNNotifyEvents(uint32_t whatHappened, RegRef *device, uint32_t adminObject,
                                 uint32_t *notification, void *parm);
extern uint32_t DFMReportInitStatus(uint32_t category, uint32_t status);
/* not in the DDK 0.4 headers: as D11E4's BlockStorageServer calls it */
extern OSStatus CFragPrepareFragment(const void *locator, const unsigned char *name, uint32_t flags,
                                     uint32_t *context, uint32_t *connection, void **mainAddress,
                                     void *errorName, uint32_t *extra);
extern OSStatus CFragFindNamedSymbol(uint32_t connection, const unsigned char *name, void **address,
                                     uint8_t *symbolClass);
extern OSStatus SNSCreateConsumer(uint32_t name, uint32_t maxPending, uint32_t *consumer);
extern OSStatus SNSSubscribe(uint32_t consumer, uint32_t service, uint32_t kind, void *subject, uint32_t length,
                             void *refCon);
extern OSStatus SNSUnsubscribe(uint32_t consumer, uint32_t service, uint32_t kind, void *subject,
                               uint32_t length);
extern OSStatus SNSConsumeAsync(uint32_t consumer, void *notification, uint32_t size,
                                const KNotification *completion);

typedef struct MessageBlock {           /* MessageControlBlock */
    uint32_t message, addressSpace, sendingKernelProcess, sendingTask;
    void    *refcon;
    uint32_t options, theType;
    void    *contents;
    uint32_t contentsSize;
    void    *replyBuffer;
    uint32_t replyBufferSize;
    OSStatus currentStatus;
    uint32_t reserved[4];
} MessageBlock;

typedef struct DevNMessage {
    uint32_t adminMessageType, subMessageType, serviceCategory, event;
    const RegRef *device;
    void    *parm;
    uint32_t notRef, returnPermission;
} DevNMessage;

#define ADMIN_TYPE    0x08000000u
#define OTHER_TYPES   0x07FFFFFFu
#define EVENT_ADMIN   1u
#define EVENT_CLIENT  2u
#define EVENT_CARD    3u
#define EVENT_DEATH   4u
#define POLL_MS       500
#define REQUEST_SIZE  (32u + USB_MAX_DATA)
#define DEATH_SIZE    280u              /* service, kind, subject length, 256 of subject, more */

/* TheFamilyDescription: signature, version 0, low-level family, 'usb-' 1.0.0, load option 2 (when a
 * device for it is found), name. */
const uint32_t TheFamilyDescription[29] = {
    OSTYPE('f', 'd', 'e', 's'), 0, 1, USB_CATEGORY, 0x01000000u, 0, 2,
    OSTYPE(9, 'U', 'S', 'B'), OSTYPE('S', 'e', 'r', 'v'), OSTYPE('e', 'r', 0, 0)
};

typedef struct card {
    uint32_t used;
    RegRef   entry;
} card;

static usb_server            server;
static card                  cards[USB_SERVER_BUSES];
static const usb_plugin_table *plugin;
static uint32_t              port, queue, admin_object, consumer;
static MessageBlock          admin_block, client_block;
static uint8_t              *request_buffer;
static uint32_t              death_buffer[DEATH_SIZE / 4u];
static uint32_t              milliseconds, microseconds;
static UTime                 last_time;

/* ---- the services usb_server.c asks for ----------------------------------------------------------- */
static void *sys_allocate(void *context, uint32_t size)
{
    (void)context;
    return PoolAllocateResident(size, 0u);
}

static void sys_release(void *context, void *memory)
{
    (void)context;
    (void)PoolDeallocate(memory);
}

static void sys_delay_ms(void *context, uint32_t ms)
{
    (void)context;
    (void)DelayFor((int32_t)ms);
}

static uint32_t sys_now_ms(void *context)
{
    UTime now;
    int32_t passed;
    (void)context;
    UpTime(&now);
    /* a Duration is milliseconds when positive, microseconds when negative */
    passed = AbsoluteDeltaToDuration(now.hi, now.lo, last_time.hi, last_time.lo);
    last_time.hi = now.hi;
    last_time.lo = now.lo;
    if (passed >= 0) {
        milliseconds += (uint32_t)passed;
    } else {
        microseconds += (uint32_t)-passed;
        milliseconds += microseconds / 1000u;
        microseconds %= 1000u;
    }
    return milliseconds;
}

static void sys_reply(void *context, uint32_t message, const void *reply, uint32_t size)
{
    (void)context;
    (void)ReplyToMessage(message, 0, reply, size);
}

static void set_property(const RegRef *node, const char *name, const void *value, uint32_t size)
{
    (void)RegCreateProperty(0u, node, name, value, size, 0u, NULL);
}

static void set_word(const RegRef *node, const char *name, uint32_t value)
{
    set_property(node, name, &value, 4u);
}

static char hex(uint32_t value)
{
    return (char)((value & 15u) < 10u ? '0' + (value & 15u) : 'a' + (value & 15u) - 10u);
}

/* One node per interface, under the card's node. "name" is usb,cCC,sSS,pPP (class, subclass, protocol),
 * which a class driver's description can carry. */
static int publish(uint32_t node_key, const char *path, const usb_node_info *info, RegRef **node)
{
    char name[16] = "usb,c00,s00,p00";
    uint32_t class_code;
    uint32_t notification = 0u;
    RegRef *entry;

    if (node_key == 0u || node_key > USB_SERVER_BUSES || cards[node_key - 1u].used == 0u)
        return -1;
    class_code = info->interface_class;
    name[5] = hex(class_code >> 4);
    name[6] = hex(class_code);
    name[9] = hex(info->interface_subclass >> 4);
    name[10] = hex(info->interface_subclass);
    name[13] = hex(info->interface_protocol >> 4);
    name[14] = hex(info->interface_protocol);

    entry = (RegRef *)PoolAllocateResident((uint32_t)sizeof *entry, 1u);
    if (entry == NULL)
        return -1;
    if (RegCreateEntry(0u, &cards[node_key - 1u].entry, path, 0u, entry) != 0) {
        (void)PoolDeallocate(entry);
        return -1;
    }
    set_property(entry, "name", name, (uint32_t)sizeof name);
    set_word(entry, "usb-id", info->id);
    set_word(entry, "usb-address", info->address);
    set_word(entry, "usb-interface", info->interface_number);
    set_word(entry, "usb-vendor", info->vendor);
    set_word(entry, "usb-product", info->product);
    set_word(entry, "usb-class", info->interface_class);
    set_word(entry, "usb-subclass", info->interface_subclass);
    set_word(entry, "usb-protocol", info->interface_protocol);
    (void)DevNNotifyEvents(0u, entry, admin_object, &notification, NULL);      /* added */
    *node = entry;
    return 0;
}

/* A boot keyboard or mouse gets no node of its own: see boot_nodes(). */
static int sys_node_add(void *context, uint32_t node_key, const usb_node_info *info, void **node)
{
    char path[16];
    uint32_t i;
    RegRef *entry = NULL;
    (void)context;

    if (info->interface_class == 3u && info->interface_subclass == 1u &&
        (info->interface_protocol == 1u || info->interface_protocol == 2u))
        return -1;
    path[0] = 'u';
    path[1] = 's';
    path[2] = 'b';
    path[3] = '-';
    for (i = 0u; i < 8u; i++)
        path[4u + i] = hex(info->id >> (28u - 4u * i));
    path[12] = '\0';
    if (publish(node_key, path, info, &entry) != 0)
        return -1;
    *node = entry;
    return 0;
}

/*
 * The one "USB keyboard" and "USB mouse" of the Input Devices family: published with the first card, whether
 * or not a device is there, and never removed. D11E4 reads only the input devices that exist when
 * UserInputServer starts; their plug-ins wait for the real devices (usb_hid_d11e4.c).
 */
static void boot_nodes(uint32_t node_key)
{
    static const usb_node_info keyboard = { .interface_class = 3u, .interface_subclass = 1u, .interface_protocol = 1u };
    static const usb_node_info mouse = { .interface_class = 3u, .interface_subclass = 1u, .interface_protocol = 2u };
    static uint32_t made;
    RegRef *entry = NULL;

    if (made != 0u)
        return;
    made = 1u;
    (void)publish(node_key, "usb-keyboard", &keyboard, &entry);
    (void)publish(node_key, "usb-mouse", &mouse, &entry);
}

static void sys_node_remove(void *context, void *node)
{
    RegRef *entry = (RegRef *)node;
    uint32_t notification = 0u;
    (void)context;
    (void)DevNNotifyEvents(1u, entry, admin_object, &notification, NULL);      /* removed */
    (void)RegDeleteEntry(0u, entry, 0u);
    (void)PoolDeallocate(entry);
}

static void sys_watch(void *context, uint32_t process, int watch)
{
    uint32_t subject = process;
    (void)context;
    if (watch != 0)
        (void)SNSSubscribe(consumer, OSTYPE('d', 'e', 't', 'h'), OSTYPE('k', 'p', 'r', 'c'), &subject, 4u, NULL);
    else
        (void)SNSUnsubscribe(consumer, OSTYPE('d', 'e', 't', 'h'), OSTYPE('k', 'p', 'r', 'c'), &subject, 4u);
}

/*
 * QUIESCE comes from PowerServer as it halts the machine. PowerServer is recognized by its kernel process:
 * the one that owns the port behind the object its registry entry "PowerManagement" publishes. The kernel
 * supplies the sender's process with each message, so a program cannot claim to be another one. This keeps
 * programs from stopping the cards by mistake; it is no guard against one that rewrites the registry.
 *
 * PowerServer does not have that process to itself. DriverFamilyMatching starts the families in its own: it
 * imports no call that makes a process, and it calls a family's main directly. So other families and their
 * plug-ins would pass too. They can drive the hardware anyway. Programs run in other processes.
 */
static int sys_may_quiesce(void *context, uint32_t process)
{
    RegRef node;
    uint32_t object = 0u, size = (uint32_t)sizeof object, port = 0u;
    void *refcon = NULL;
    /* GetPortInformation writes a PortInformation (version 1): its first word is the owning process. Not
     * preset: it is read only after the call succeeded, and a preset would need memset. */
    uint32_t information[16];

    (void)context;
    if (process == 0u || RegLookupEntry(0u, NULL, "PowerManagement", &node) != 0 ||
        RegGetProperty(0u, &node, "call-me", 0u, &object, &size) != 0 || size != (uint32_t)sizeof object ||
        GetObjectInformation(object, &port, &refcon) != 0 || GetPortInformation(port, 1u, information) != 0)
        return 0;
    return information[0] == process;
}

/* ---- cards ----------------------------------------------------------------------------------------- */
static void load_plugin(const RegRef *entry)
{
    struct { const void *locator; uint32_t length; } drivers[4];
    uint32_t size = (uint32_t)sizeof drivers, i;

    if (plugin != NULL || RegGetProperty(0u, entry, "driver-ptr", 0u, drivers, &size) != 0)
        return;
    for (i = 0u; i < size / 8u && plugin == NULL; i++) {
        uint32_t context = 0u, connection = 0u, extra = 0u;
        void *main_address = NULL, *symbol = NULL;
        uint8_t symbol_class = 0u;
        if (CFragPrepareFragment(drivers[i].locator, NULL, 3u, &context, &connection, &main_address, NULL,
                                 &extra) == 0
            && CFragFindNamedSymbol(connection, (const unsigned char *)USB_PLUGIN_SYMBOL, &symbol,
                                    &symbol_class) == 0)
            plugin = (const usb_plugin_table *)symbol;
    }
}

static void card_event(const RegRef *entry, uint32_t event)
{
    uint32_t slot, i;

    for (slot = 0u; slot < USB_SERVER_BUSES; slot++)
        if (cards[slot].used != 0u && RegEntryRefIsEqual(&cards[slot].entry, entry) != 0u)
            break;
    if (event == 1u) {                  /* removed */
        if (slot < USB_SERVER_BUSES) {
            usb_server_detach(&server, slot + 1u, 1);
            cards[slot].used = 0u;
        }
        return;
    }
    if (event != 0u || slot < USB_SERVER_BUSES)
        return;
    for (slot = 0u; slot < USB_SERVER_BUSES && cards[slot].used != 0u; slot++)
        ;
    if (slot == USB_SERVER_BUSES)
        return;
    load_plugin(entry);
    if (plugin == NULL)
        return;
    for (i = 0u; i < 4u; i++)
        cards[slot].entry.word[i] = entry->word[i];
    cards[slot].used = 1u;
    if (usb_server_attach(&server, plugin, (uintptr_t)&cards[slot].entry, queue, EVENT_CARD, slot + 1u) != USB_OK)
        cards[slot].used = 0u;
    else
        boot_nodes(slot + 1u);
}

/* ---- the task -------------------------------------------------------------------------------------- */
static void receive(MessageBlock *block, uint32_t types, void *buffer, uint32_t size, uint32_t event)
{
    KNotification n;
    uint32_t id;
    n.eventGroup = n.eventMask = n.swi = 0u;
    n.queue = queue;
    n.p1 = (void *)(uintptr_t)event;
    n.p2 = block;
    (void)ReceiveMessageAsync(port, types, block, buffer, size, 0u, &n, &id);
}

static void consume(void)
{
    KNotification n;
    n.eventGroup = n.eventMask = n.swi = 0u;
    n.queue = queue;
    n.p1 = (void *)(uintptr_t)EVENT_DEATH;
    n.p2 = NULL;
    (void)SNSConsumeAsync(consumer, death_buffer, DEATH_SIZE, &n);
}

static void admin_message(void)
{
    DevNMessage *m = (DevNMessage *)admin_block.contents;
    uint32_t type = 0u, event = 0u, i;
    RegRef entry;
    int act = 0;

    AMPGetMessageType(admin_block.contents, &type);
    if (type == 1u && m->subMessageType == 1u && m->device != NULL) {
        for (i = 0u; i < 4u; i++)
            entry.word[i] = m->device->word[i];
        event = m->event;
        act = 1;
    }
    if (type == 1u)
        m->returnPermission = 0u;
    /* answered first: looking at the ports takes a while and adds registry entries of its own */
    (void)ReplyToMessage(admin_block.message, type == 1u ? 0 : -1, NULL, 0u);
    receive(&admin_block, ADMIN_TYPE, NULL, 0u, EVENT_ADMIN);
    if (act != 0)
        card_event(&entry, event);
}

static void task(void)
{
    receive(&admin_block, ADMIN_TYPE, NULL, 0u, EVENT_ADMIN);
    receive(&client_block, OTHER_TYPES, request_buffer, REQUEST_SIZE, EVENT_CLIENT);
    consume();
    for (;;) {
        void *p1 = NULL, *p2 = NULL, *p3 = NULL;
        if (WaitOnKernelQueue(queue, &p1, &p2, &p3, POLL_MS) == 0) {
            OSStatus status = (OSStatus)(intptr_t)p3;
            switch ((uint32_t)(uintptr_t)p1) {
            case EVENT_ADMIN:
                if (status == 0)
                    admin_message();
                else
                    receive(&admin_block, ADMIN_TYPE, NULL, 0u, EVENT_ADMIN);
                break;
            case EVENT_CLIENT:
                if (status == 0)
                    usb_server_message(&server, client_block.message, client_block.sendingKernelProcess,
                                       client_block.contents, client_block.contentsSize,
                                       client_block.replyBufferSize);
                receive(&client_block, OTHER_TYPES, request_buffer, REQUEST_SIZE, EVENT_CLIENT);
                break;
            case EVENT_DEATH:
                if (status == 0)
                    usb_server_process_died(&server, death_buffer[3]);
                consume();
                break;
            case EVENT_CARD:
                /* before the card is handled below (usb_mailbox.h) */
                (void)usb_mail_take((volatile uint32_t *)p2);
                break;
            default:
                break;                  /* a card: the poll below does the work */
            }
        }
        usb_server_poll(&server);
    }
}

/* CreateTask takes a transition vector: the loader relocates this pointer to the task's. */
void (*USBServerTaskEntry)(void) = task;

void USBServerMain(void)
{
    static const uint32_t events[2] = { 0, 1 };
    usb_server_system system;
    uint32_t api_object = 0u, registration, task_id;
    RegRef node;
    OSStatus err;

    system.context = NULL;
    system.allocate = sys_allocate;
    system.release = sys_release;
    system.delay_ms = sys_delay_ms;
    system.now_ms = sys_now_ms;
    system.reply = sys_reply;
    system.node_add = sys_node_add;
    system.node_remove = sys_node_remove;
    system.watch = sys_watch;
    system.may_quiesce = sys_may_quiesce;
    usb_server_init(&server, &system);
    UpTime(&last_time);

    request_buffer = (uint8_t *)PoolAllocateResident(REQUEST_SIZE, 0u);
    err = request_buffer != NULL ? 0 : -1;
    if (!err) err = CreatePort(0u, &port);
    if (!err) err = CreateObject(port, (void *)(uintptr_t)OSTYPE('a', 'd', 'm', 'n'), 0u, &admin_object);
    if (!err) err = CreateObject(port, (void *)(uintptr_t)OSTYPE('f', 'u', 'n', 'c'), 0u, &api_object);
    if (!err) err = CreateKernelQueue(0u, &queue);
    if (!err) err = SNSCreateConsumer(USB_CATEGORY, 8u, &consumer);
    if (!err) err = RegCreateEntry(0u, NULL, USB_SERVER_NODE, 0u, &node);
    if (!err) err = RegCreateProperty(0u, &node, "call-me", &api_object, 4u, 0u, NULL);
    if (!err) err = RegCreateProperty(0u, &node, "name", USB_SERVER_NODE, (uint32_t)sizeof USB_SERVER_NODE, 0u,
                                      NULL);
    if (!err) err = DevNRegisterInterestIn(USB_CATEGORY, 2u, events, admin_object, &registration, NULL);
    if (!err) err = CreateTask(USB_CATEGORY, CurrentKernelProcessID(),
                               (const void *)(uintptr_t)USBServerTaskEntry, NULL, NULL, 20000u, NULL,
                               USB_OPTIONS_TASK, &task_id);
    (void)DFMReportInitStatus(USB_CATEGORY, err ? 1u : 0u);
}
