/*
 * usb_hid_d11e4.c: the Input Devices plug-in around usb_hid.c, built twice: USBKeyboard for the node
 * "usb,c03,s01,p01", and with USB_HID_MOUSE defined USBMouse for "usb,c03,s01,p02".
 *
 * A task of our own reads the interrupt endpoint and fills a queue of events; GetEvents empties it and
 * waits on a kernel queue when it is empty. The device is therefore always talked to from the server's
 * process, whoever calls GetEvents.
 *
 * The family's interface has no argument that names the device in Terminate, GetEvents and the rest, so one
 * copy of the plug-in handles one device: ValidateHardware refuses a second one while the first is in use.
 *
 * The device the Input Devices family sees is not one USB device but "the USB keyboard" (or mouse): the USB
 * server publishes one node for each, and it stays. D11E4's UserInputServer asks for the list of devices once,
 * when it starts, and opens what is there (read in its code: ScanDevices has that one caller), so a device
 * published later is never read. So the reader waits for a keyboard to be there, reads it, and when it goes
 * lets the held keys up and waits for the next. GetEvents reports no error for an unplugged device.
 */
#include "usb_d11e4.h"
#include "usb_client.h"
#include "usb_hid.h"

#define HID_STACK       0x4000u
#define STOP_GRACE      20          /* ms; for the reader's last instructions */
#define ERRORS_IN_ROW   10u
#define LOOK_AGAIN      500         /* ms between looks for a device */
#define LOOK_AT         16u         /* interfaces in one look */
#define ERR_PARAM       (-50)
#define ERR_IO          (-36)

#ifdef USB_HID_MOUSE
#define HID_PROTOCOL    2u
#define HID_BUFFER      USB_HID_MOUSE_BUFFER
#define HID_FLAGS       2u                              /* kInputDevProducesMouseEvents */
#define HID_CLASS       OSTYPE('m', 'o', 'u', 's')
#define HID_IDENTIFIER  "USB Mouse"
#define HID_NODE_NAME   "\017" "usb,c03,s01,p02"
#define HID_NAME        "\010" "USBMouse"
#else
#define HID_PROTOCOL    1u
#define HID_BUFFER      USB_HID_KEYBOARD_BUFFER
#define HID_FLAGS       1u                              /* kInputDevProducesKeyboardEvents */
#define HID_CLASS       OSTYPE('k', 'e', 'y', 'b')
#define HID_IDENTIFIER  "USB Keyboard"
#define HID_NODE_NAME   "\017" "usb,c03,s01,p01"
#define HID_NAME        "\013" "USBKeyboard"
#endif

typedef struct Lock { uint32_t word[2]; } Lock;

extern OSStatus DeleteKernelQueue(uint32_t queue);
extern OSStatus CreateLock(Lock *lock, uint32_t options);
extern OSStatus DeleteLock(Lock *lock);
extern OSStatus BeginLockedSection(Lock *lock);
extern OSStatus EndLockedSection(Lock *lock);

typedef struct InputDevCommonInfo {             /* InputDevices.h */
    uint32_t flags, deviceClass;
    char     identifier[256];
    uint32_t devInfoSize, minGetEventsBufferSize, latency, numElements;
} InputDevCommonInfo;

/* Under the lock: events, waiting. */
static struct {
    Lock      lock;
    usb_hid   events;
    uint32_t  made;                             /* lock and queues exist */
    uint32_t  wake, done;
    uint32_t  waiting;                          /* calls in GetEvents that may sleep */
    uint32_t  in_use, stopping, reader_gone;
    uint32_t  open;                             /* under the lock: handle is to be closed */
    uint32_t  refused;                          /* a device given up on, while it is still there */
    USBHandle handle;
    uint32_t  current;                          /* the device behind handle */
    uint32_t  endpoint, packet, interface_number;
    uint32_t  buffer[(USB_BUFFER_HEADER + 64u) / 4u];
    uint32_t  setup[(USB_BUFFER_HEADER + 512u) / 4u];
} g;

static volatile uint32_t *stopping_flag(void)
{
    return (volatile uint32_t *)&g.stopping;
}

/* Lock held. */
static void wake_sleepers(void)
{
    uint32_t i;
    for (i = 0u; i < g.waiting; i++)
        (void)NotifyKernelQueue(g.wake, NULL, NULL, NULL);
}

static void set_light(void)
{
    USBControlRequest request;
    uint32_t actual = 0u;

    request.request_type = 0x21u;                       /* SET_REPORT, output report 0 (HID 7.2.2) */
    request.request = 0x09u;
    request.value = 0x0200u;
    request.index = g.interface_number;
    request.length = 1u;
    request.timeout_ms = 1000u;
    ((uint8_t *)USB_BUFFER_DATA(g.setup))[0] = g.events.caps_on != 0u ? 2u : 0u;
    (void)USBControl(g.handle, &request, g.setup, &actual);
}

static uint32_t packet_size(uint32_t id, uint32_t endpoint);
static int32_t class_request(uint32_t request_code, uint32_t value);

/* Closes the handle once, whoever comes first: the reader or Terminate. */
static void close_device(void)
{
    uint32_t was;

    (void)BeginLockedSection(&g.lock);
    was = g.open;
    g.open = 0u;
    (void)EndLockedSection(&g.lock);
    if (was != 0u)
        (void)USBClose(g.handle);
}

/* Opens the first boot keyboard (mouse) there is and sets it up. 1: g.handle reads it. */
static int open_device(void)
{
    USBDeviceID ids[LOOK_AT];
    USBDeviceInfo device;
    USBHandle handle;
    uint32_t count = 0u, i, k, id = 0u, refused_there = 0u, stop;

    if (USBGetDeviceList(ids, LOOK_AT, &count) != (int32_t)USB_OK)
        return 0;
    for (i = 0u; i < count && i < LOOK_AT; i++) {
        if (ids[i] == g.refused) {
            refused_there = 1u;
            continue;
        }
        if (id == 0u && USBGetDeviceInfo(ids[i], &device) == (int32_t)USB_OK && device.interface_class == 3u &&
            device.interface_subclass == 1u && device.interface_protocol == HID_PROTOCOL)
            id = ids[i];
    }
    if (refused_there == 0u)
        g.refused = 0u;
    if (id == 0u || USBGetDeviceInfo(id, &device) != (int32_t)USB_OK)
        return 0;
    g.endpoint = 0u;
    for (k = 0u; k < device.endpoint_count && k < 8u; k++)
        if (device.endpoint_type[k] == USB_TYPE_INTERRUPT && (device.endpoint_address[k] & USB_DIR_IN) != 0u &&
            g.endpoint == 0u)
            g.endpoint = device.endpoint_address[k];
    g.interface_number = device.interface_number;
    g.packet = g.endpoint != 0u ? packet_size(id, g.endpoint) : 0u;
    if (g.packet == 0u || g.packet > 64u) {
        g.refused = id;
        return 0;
    }
    if (USBOpen(id, &handle) != (int32_t)USB_OK)
        return 0;                               /* somebody else has it: look again */
    (void)BeginLockedSection(&g.lock);
    stop = *stopping_flag();
    if (stop == 0u) {
        g.handle = handle;
        g.open = 1u;
    }
    (void)EndLockedSection(&g.lock);
    if (stop != 0u) {
        (void)USBClose(handle);
        return 0;
    }
    /* SET_PROTOCOL(boot), then SET_IDLE(0): report only changes; a mouse may refuse the latter */
    if (class_request(0x0Bu, 0u) != (int32_t)USB_OK) {
        g.refused = id;
        close_device();
        return 0;
    }
    (void)class_request(0x0Au, 0u);
    g.current = id;
    return 1;
}

/* Reads the open device until it goes, fails for good or Terminate closes it. */
static void read_device(void)
{
    uint32_t errors = 0u;
    UTime now;

    while (*stopping_flag() == 0u) {
        uint32_t actual = 0u;
        int light = 0;
        int32_t result = USBTransfer(g.handle, g.endpoint, g.buffer, g.packet, USB_XFER_SHORT_OK, 0u, &actual);

        if (result == (int32_t)USB_OK) {
            errors = 0u;
            UpTime(&now);
            (void)BeginLockedSection(&g.lock);
#ifdef USB_HID_MOUSE
            usb_hid_mouse_report(&g.events, (const uint8_t *)USB_BUFFER_DATA(g.buffer), actual, now.hi, now.lo);
#else
            light = usb_hid_keyboard_report(&g.events, (const uint8_t *)USB_BUFFER_DATA(g.buffer), actual, now.hi,
                                            now.lo);
#endif
            if (g.events.count != 0u)
                wake_sleepers();
            (void)EndLockedSection(&g.lock);
            if (light != 0)
                set_light();
            continue;
        }
        if (result == (int32_t)USB_ERR_GONE || result == (int32_t)USB_ERR_ABORTED || result < 0)
            return;
        if (++errors > ERRORS_IN_ROW) {
            g.refused = g.current;              /* left alone until it has been unplugged */
            return;
        }
        if (result == (int32_t)USB_ERR_STALL || result == (int32_t)USB_ERR_HALTED)
            (void)USBClearStall(g.handle, g.endpoint);
        (void)DelayFor(100);
    }
}

static void reader_task(void *parameter)
{
    UTime now;

    (void)parameter;
    while (*stopping_flag() == 0u) {
        if (open_device() != 0) {
            read_device();
            close_device();
            UpTime(&now);
            (void)BeginLockedSection(&g.lock);
            usb_hid_release_all(&g.events, now.hi, now.lo);     /* no key may stay held */
            if (g.events.count != 0u)
                wake_sleepers();
            (void)EndLockedSection(&g.lock);
        }
        if (*stopping_flag() == 0u)
            (void)DelayFor(LOOK_AGAIN);
    }
    UpTime(&now);
    (void)BeginLockedSection(&g.lock);
    usb_hid_release_all(&g.events, now.hi, now.lo);
    g.reader_gone = 1u;
    wake_sleepers();
    (void)EndLockedSection(&g.lock);
    (void)NotifyKernelQueue(g.done, NULL, NULL, NULL);
}

/* Writable and not static, so that the compiler reads it and the loader makes a transition vector of it. */
void (*usb_hid_reader_entry)(void *) = reader_task;

static int node_word(const RegRef *node, const char *name, uint32_t *value)
{
    uint32_t size = (uint32_t)sizeof *value;
    return RegGetProperty(0u, node, name, 0u, value, &size) == 0 && size == (uint32_t)sizeof *value;
}

static int suits(const RegRef *node)
{
    uint32_t class_code = 0u, subclass = 0u, protocol = 0u;

    return node_word(node, "usb-class", &class_code) &&
           node_word(node, "usb-subclass", &subclass) && node_word(node, "usb-protocol", &protocol) &&
           class_code == 3u && subclass == 1u && protocol == HID_PROTOCOL;
}

static int32_t Validate(const RegRef *node, uint8_t *matched, uint32_t *priority)
{
    *matched = 0u;
    *priority = 0u;
    if (g.in_use == 0u && suits(node)) {
        *matched = 1u;
        *priority = 1u;
    }
    return 0;
}

/* The endpoint's packet size in a configuration of `actual` bytes of which at most 512, what was asked for,
 * are at d. */
static uint32_t endpoint_packet(const uint8_t *d, uint32_t actual, uint32_t endpoint)
{
    uint32_t at;

    if (actual > 512u)      /* the whole configuration's length, not what was copied */
        actual = 512u;
    for (at = 0u; at + 7u <= actual && d[at] >= 2u; at += d[at]) {
        if (d[at + 1u] == 5u && d[at] >= 7u && d[at + 2u] == endpoint)
            return (uint32_t)d[at + 4u] | ((uint32_t)d[at + 5u] << 8);
    }
    return 0u;
}

/* The packet size of the interrupt IN endpoint: a transfer of exactly that ends with each report. */
static uint32_t packet_size(uint32_t id, uint32_t endpoint)
{
    uint32_t actual = 0u;

    if (USBGetConfiguration(USB_WHOLE_DEVICE(id), g.setup, 512u, &actual) != (int32_t)USB_OK)
        return 0u;
    return endpoint_packet((const uint8_t *)USB_BUFFER_DATA(g.setup), actual, endpoint);
}

static int32_t class_request(uint32_t request_code, uint32_t value)
{
    USBControlRequest request;
    uint32_t actual = 0u;

    request.request_type = 0x21u;
    request.request = request_code;
    request.value = value;
    request.index = g.interface_number;
    request.length = 0u;
    request.timeout_ms = 1000u;
    return USBControl(g.handle, &request, g.setup, &actual);
}

static int32_t Initialize(const RegRef *node, InputDevCommonInfo *info)
{
    static const char identifier[] = HID_IDENTIFIER;
    uint32_t i, task = 0u;

    if (g.in_use != 0u || !suits(node))
        return ERR_PARAM;
    if (g.made == 0u) {
        if (CreateLock(&g.lock, 0u) != 0 || CreateKernelQueue(0u, &g.wake) != 0 ||
            CreateKernelQueue(0u, &g.done) != 0)
            return ERR_IO;
        g.made = 1u;
    }
    usb_hid_reset(&g.events);
    *stopping_flag() = 0u;
    g.reader_gone = 0u;
    g.open = 0u;
    g.refused = 0u;
    if (CreateTask(OSTYPE('U', 'S', 'B', 'h'), CurrentKernelProcessID(), (const void *)(uintptr_t)usb_hid_reader_entry,
                   NULL, NULL, HID_STACK, NULL, 0u, &task) != 0)
        return ERR_IO;
    g.in_use = 1u;
    info->flags = HID_FLAGS;
    info->deviceClass = HID_CLASS;
    for (i = 0u; i < (uint32_t)sizeof identifier; i++)
        info->identifier[i] = identifier[i];
    info->devInfoSize = 0u;
    info->minGetEventsBufferSize = HID_BUFFER;
    info->latency = 0u;
    info->numElements = 0u;
    return 0;
}

/*
 * May be called while GetEvents waits, and ends that wait. Closing the handle ends the reader's transfer.
 *
 * The server unloads this fragment after Terminate whatever Terminate returns, so Terminate must not come
 * back while the reader still runs in it: the wait has no time limit. It is short, because with the handle
 * closed every USB call of the reader ends at once or by its own time limit. The delay that follows lets
 * the task leave the fragment after its last message.
 */
static int32_t Terminate(void)
{
    void *first = NULL, *second = NULL, *third = NULL;

    if (g.in_use == 0u)
        return 0;
    (void)BeginLockedSection(&g.lock);
    *stopping_flag() = 1u;
    (void)EndLockedSection(&g.lock);
    close_device();                     /* ends the reader's transfer */
    if (WaitOnKernelQueue(g.done, &first, &second, &third, USB_FOREVER) == 0) {
        (void)DelayFor(STOP_GRACE);
        g.in_use = 0u;
    }
    (void)BeginLockedSection(&g.lock);
    wake_sleepers();
    (void)EndLockedSection(&g.lock);
    return 0;
}

static int32_t GetEvents(int32_t timeOut, uint32_t size, void *buffer, uint32_t *count, uint32_t *additional)
{
    if (count != NULL)
        *count = 0u;
    if (additional != NULL)
        *additional = 0u;
    if (size < HID_BUFFER || buffer == NULL || count == NULL || g.made == 0u)
        return ERR_PARAM;
    for (;;) {
        void *first = NULL, *second = NULL, *third = NULL;
        uint32_t ended;
        int32_t err;

        (void)BeginLockedSection(&g.lock);
        *count = usb_hid_read(&g.events, buffer, size);
        ended = *stopping_flag() | g.reader_gone;
        if (*count == 0u && ended == 0u)
            g.waiting++;
        (void)EndLockedSection(&g.lock);
        if (*count != 0u)
            return 0;                           /* what is queued goes out before the end is reported */
        if (ended != 0u)
            return ERR_IO;
        err = WaitOnKernelQueue(g.wake, &first, &second, &third, timeOut);
        (void)BeginLockedSection(&g.lock);
        g.waiting--;
        (void)EndLockedSection(&g.lock);
        if (err != 0)
            return err;                         /* the time limit */
    }
}

static int32_t NoDeviceInfo(uint32_t offset, uint32_t length, void *info)
{
    (void)offset;
    (void)length;
    (void)info;
    return 0;                                   /* as D11E4's ADB plug-ins: devInfoSize is 0 */
}

/* The fragment's termination routine: nobody is in the plug-in any more. */
void usb_hid_unload(void);
void usb_hid_unload(void)
{
    if (g.made != 0u && g.in_use == 0u) {
        (void)DeleteKernelQueue(g.wake);
        (void)DeleteKernelQueue(g.done);
        (void)DeleteLock(&g.lock);
        g.made = 0u;
    }
}

typedef struct hid_dispatch_table {
    uint32_t    version, reserved[3];
    const void *validate, *initialize, *terminate, *get_events, *get_info, *set_info;
} hid_dispatch_table;

/* Writable, so that the pointers stay relocations which elf2pef turns into transition vectors. */
hid_dispatch_table ThePluginDispatchTable = {
    1u, { 0u, 0u, 0u },
    (const void *)Validate, (const void *)Initialize, (const void *)Terminate, (const void *)GetEvents,
    (const void *)NoDeviceInfo, (const void *)NoDeviceInfo
};

/* 'pdes', as D11E4's InputDevADBKeyboards has it: runtime flags 4, one service 'InDv' of type 'genr'. */
typedef struct hid_description {
    uint32_t signature, version;
    uint8_t  nameInfoStr[32];
    uint32_t numVersion, runtimeFlags;
    uint8_t  driverName[32];
    uint32_t reserved[8];
    uint32_t nServices, serviceCategory, serviceType, serviceVersion;
} hid_description;

const hid_description TheDriverDescription = {
    0x70646573u, 1u, HID_NODE_NAME, 0x01000000u, 4u, HID_NAME,
    { 0u }, 1u, OSTYPE('I', 'n', 'D', 'v'), OSTYPE('g', 'e', 'n', 'r'), 0u
};
