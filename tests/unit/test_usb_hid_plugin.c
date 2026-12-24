/*
 * test_usb_hid_plugin.c: host test of the Input Devices plug-in (usb_hid_d11e4.c, the keyboard build) with
 * stand-ins for the kernel, the registry and USBLib. The reader task runs when somebody waits for it: its
 * transfers come from a script, and it goes to sleep (longjmp) when the script has no more, or when it
 * finds no device.
 */

#ifdef _MSC_VER
/* function address as data pointer (the plug-in's export table), unreachable code after longjmp */
#pragma warning(disable : 4054 4152 4702)
#endif

#define USB_TEST_BARE_MAIN
#include "usb_test_bare.h"
#include "usb_hid_d11e4.c"

static int checks, failures;

#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

/* ---- kernel -------------------------------------------------------------------------------------- */
static int queue_count[8], queue_live[8], locked, tasks, create_task_fails;
static void (*task_entry)(void *);
static jmp_buf task_asleep;
static int task_running, task_ended;

OSStatus CreateKernelQueue(uint32_t options, uint32_t *queue)
{
    uint32_t i;
    (void)options;
    for (i = 1u; i < 8u; i++)
        if (!queue_live[i]) {
            queue_live[i] = 1;
            queue_count[i] = 0;
            *queue = i;
            return 0;
        }
    return -1;
}
OSStatus DeleteKernelQueue(uint32_t queue) { queue_live[queue] = 0; return 0; }
OSStatus NotifyKernelQueue(uint32_t queue, void *a, void *b, void *c)
{
    (void)a; (void)b; (void)c;
    CHECK(queue_live[queue]);
    queue_count[queue]++;
    return 0;
}

static void run_task(void)
{
    if (task_running != 0 || task_ended != 0 || task_entry == NULL)
        return;
    task_running = 1;
    if (setjmp(task_asleep) == 0) {
        task_entry(NULL);
        task_ended = 1;
    }
    task_running = 0;
}

static int32_t last_time_out;

/* ---- Terminate while the reader is in a call ------------------------------------------------------ */
enum { IN_NOTHING, IN_TRANSFER, IN_LIGHT, IN_STALL, IN_DELAY, IN_LOCK, IN_TIME, IN_END };
static int stuck_in, stuck_runs, calls_after_close, closed_at_wait, grace;
static int32_t done_time_out;
static uint32_t opened, present = 0x200u;

/* Called by the stand-in of each thing the reader does. Terminate then runs "while the reader is in it". */
static void reached(int where)
{
    if (stuck_in != where || task_running == 0)
        return;
    stuck_in = IN_NOTHING;
    stuck_runs++;
    (void)Terminate();                  /* task_running stays set: the reader does not move meanwhile */
}

OSStatus WaitOnKernelQueue(uint32_t queue, void **p1, void **p2, void **p3, int32_t timeOut)
{
    (void)p1; (void)p2; (void)p3;
    CHECK(locked == 0);                                 /* never wait with the lock held */
    if (queue == g.wake)
        last_time_out = timeOut;
    if (queue == g.done) {
        done_time_out = timeOut;
        closed_at_wait = opened == 0u;
    }
    if (queue_count[queue] == 0)
        run_task();
    if (queue_count[queue] == 0)
        return -2401;                   /* for a wait without limit: the stand-in cannot sleep here */
    queue_count[queue]--;
    return 0;
}

OSStatus CreateTask(uint32_t name, uint32_t process, const void *entry, void *parameter, void *stack,
                    uint32_t stackSize, const void *notification, uint32_t options, uint32_t *task)
{
    (void)name; (void)process; (void)parameter; (void)stack; (void)stackSize; (void)notification; (void)options;
    if (create_task_fails != 0)
        return -1;
    task_entry = (void (*)(void *))(uintptr_t)entry;
    task_ended = 0;
    tasks++;
    *task = 1u;
    return 0;
}
uint32_t CurrentKernelProcessID(void) { return 9u; }
OSStatus DelayFor(int32_t duration)
{
    if (duration == 20)
        grace++;
    reached(IN_DELAY);
    if (duration == 500 && task_running != 0 && *stopping_flag() == 0u && (present == 0u || (g.refused != 0u && opened == 0u)))
        longjmp(task_asleep, 1);                        /* no device: the reader goes on looking */
    return 0;
}

int32_t USBGetDeviceList(USBDeviceID *ids, uint32_t max, uint32_t *count)
{
    CHECK(max >= 1u);
    *count = present != 0u ? 1u : 0u;
    if (present != 0u)
        ids[0] = present;
    return 0;
}
void UpTime(UTime *now) { reached(IN_TIME); now->hi = 1u; now->lo = 2u; }
OSStatus CreateLock(Lock *lock, uint32_t options) { (void)lock; (void)options; return 0; }
OSStatus DeleteLock(Lock *lock) { (void)lock; return 0; }
OSStatus BeginLockedSection(Lock *lock) { (void)lock; reached(IN_LOCK); CHECK(locked == 0); locked = 1; return 0; }
OSStatus EndLockedSection(Lock *lock) { (void)lock; CHECK(locked == 1); locked = 0; return 0; }

static uint32_t node_protocol = 1u;

OSStatus RegGetProperty(uint32_t txn, const RegRef *entry, const char *name, uint32_t instance, void *value,
                        uint32_t *size)
{
    uint32_t v;
    (void)txn; (void)entry; (void)instance; (void)size;
    if (strcmp(name, "usb-id") == 0) v = 0x200u;
    else if (strcmp(name, "usb-class") == 0) v = 3u;
    else if (strcmp(name, "usb-subclass") == 0) v = 1u;
    else if (strcmp(name, "usb-protocol") == 0) v = node_protocol;
    else return -1;
    memcpy(value, &v, 4u);
    return 0;
}

/* ---- USBLib -------------------------------------------------------------------------------------- */
static struct step { int32_t result; uint8_t key; } script[16];
static int protocol_fails;
static uint32_t steps, next_step, lights, light_value, stalls_cleared, requests[8], request_count;

int32_t USBGetDeviceInfo(USBDeviceID id, USBDeviceInfo *info)
{
    CHECK(id == present);
    memset(info, 0, sizeof *info);
    info->interface_class = 3u;
    info->interface_subclass = 1u;
    info->interface_protocol = 1u;
    info->interface_number = 1u;
    info->endpoint_count = 1u;
    info->endpoint_address[0] = 0x81u;
    info->endpoint_type[0] = USB_TYPE_INTERRUPT;
    return 0;
}

/* A configuration of the test's own, or NULL for the keyboard's. As the real call: at most `length` bytes are
 * copied, *actual is the whole configuration's length. */
static const uint8_t *big_config;
static uint32_t big_config_size;

int32_t USBGetConfiguration(USBDeviceID id, void *buffer, uint32_t length, uint32_t *actual)
{
    static const uint8_t d[] = { 9, 2, 25, 0, 1, 1, 0, 0xA0, 50,  9, 4, 1, 0, 1, 3, 1, 1, 0,  7, 5, 0x81, 3, 8, 0, 10 };
    if (big_config != NULL) {
        memcpy(USB_BUFFER_DATA(buffer), big_config, big_config_size < length ? big_config_size : length);
        *actual = big_config_size;
        return 0;
    }
    CHECK(id == USB_WHOLE_DEVICE(present) && length >= sizeof d);
    memcpy(USB_BUFFER_DATA(buffer), d, sizeof d);
    *actual = (uint32_t)sizeof d;
    return 0;
}

/* A flag, not a count: the stand-in starts the task again from its top after it has gone to sleep. */
int32_t USBOpen(USBDeviceID id, USBHandle *handle) { (void)id; opened = 1u; *handle = 5u; return 0; }
int32_t USBClose(USBHandle handle)
{
    CHECK(handle == 5u);
    opened = 0u;
    return 0;
}

int32_t USBControl(USBHandle handle, const USBControlRequest *request, void *buffer, uint32_t *actual)
{
    (void)handle;
    *actual = 0u;
    if (request->request == 0x09u)
        reached(IN_LIGHT);
    if (opened == 0u) {
        calls_after_close++;
        return (int32_t)USB_ERR_INVALID;
    }
    if (request->request == 0x09u) {
        CHECK(request->value == 0x0200u && request->length == 1u && request->index == 1u);
        lights++;
        light_value = ((const uint8_t *)USB_BUFFER_DATA(buffer))[0];
    } else {
        CHECK(request->value == 0u && request->length == 0u && request->index == 1u);
        requests[request_count++ % 8u] = request->request;
        if (request->request == 0x0Bu && protocol_fails != 0)
            return (int32_t)USB_ERR_STALL;
    }
    return 0;
}

int32_t USBClearStall(USBHandle handle, uint32_t endpoint)
{
    (void)handle;
    (void)endpoint;
    reached(IN_STALL);
    if (opened == 0u) {
        calls_after_close++;
        return (int32_t)USB_ERR_INVALID;
    }
    stalls_cleared++;
    return 0;
}

int32_t USBTransfer(USBHandle handle, uint32_t endpoint, void *buffer, uint32_t length, uint32_t flags,
                    uint32_t timeout_ms, uint32_t *actual)
{
    uint8_t *data = (uint8_t *)USB_BUFFER_DATA(buffer);
    CHECK(handle == 5u && endpoint == 0x81u && length == 8u && flags == USB_XFER_SHORT_OK && timeout_ms == 0u);
    *actual = 0u;
    if (opened == 0u) {
        calls_after_close++;
        return (int32_t)USB_ERR_INVALID;
    }
    reached(IN_TRANSFER);
    if (opened == 0u)
        return (int32_t)USB_ERR_ABORTED;                /* it was pending when the handle was closed */
    if (next_step >= steps)
        longjmp(task_asleep, 1);                        /* no report yet */
    memset(data, 0, 8u);
    data[2] = script[next_step].key;
    if (script[next_step].result == (int32_t)USB_ERR_GONE)
        present = 0u;
    if (script[next_step].result == 0)
        *actual = 8u;
    return script[next_step++].result;
}

static void plan(int32_t result, uint8_t key)
{
    script[steps].result = result;
    script[steps++].key = key;
}

/* ---- tests --------------------------------------------------------------------------------------- */
typedef int32_t (*f_validate)(const RegRef *, uint8_t *, uint32_t *);
typedef int32_t (*f_initialize)(const RegRef *, InputDevCommonInfo *);
typedef int32_t (*f_terminate)(void);
typedef int32_t (*f_events)(int32_t, uint32_t, void *, uint32_t *, uint32_t *);

#define OP(type, member) ((type)(uintptr_t)ThePluginDispatchTable.member)

static uint32_t out[64], count, additional;

static int32_t get(uint32_t size)
{
    return OP(f_events, get_events)(1234, size, out, &count, &additional);
}

static uint32_t code(uint32_t i)
{
    const usb_hid_key_record *r = (const usb_hid_key_record *)(const void *)out;
    return (uint32_t)r[i].key | ((uint32_t)r[i].direction << 8);
}

static void start(void)
{
    static InputDevCommonInfo info;
    RegRef node = { { 0, 0, 0, 0 } };

    steps = next_step = 0u;
    request_count = 0u;
    task_entry = NULL;
    memset(&info, 0xAA, sizeof info);
    CHECK(OP(f_initialize, initialize)(&node, &info) == 0 && opened == 0u);
    CHECK(info.flags == 1u && info.deviceClass == 0x6B657962u && strcmp(info.identifier, "USB Keyboard") == 0);
    CHECK(info.devInfoSize == 0u && info.minGetEventsBufferSize == 40u && info.numElements == 0u);
    run_task();                                         /* finds the device and waits for its first report */
    CHECK(opened == (present != 0u ? 1u : 0u));
    if (present == 0u)
        return;
    CHECK(request_count == 2u && requests[0] == 0x0Bu && requests[1] == 0x0Au);
}

static void test_packet_size(void)
{
    static uint8_t c[600];
    static const uint8_t endpoint[7] = { 7, 5, 0x81, 3, 8, 0, 10 };
    uint32_t at;

    /* 600 bytes of 8-byte descriptors, the endpoint behind the 512 the driver asks for: in a real call those
     * bytes are not in the buffer, so they must not be looked at */
    memset(c, 0, sizeof c);
    for (at = 0u; at + 8u <= sizeof c; at += 8u) {
        c[at] = 8u;
        c[at + 1u] = 0x24u;
    }
    memcpy(c + 560, endpoint, sizeof endpoint);
    CHECK(endpoint_packet(c, (uint32_t)sizeof c, 0x81u) == 0u);
    big_config = c;
    big_config_size = (uint32_t)sizeof c;
    CHECK(packet_size(present, 0x81u) == 0u);
    /* the same endpoint inside the copy is found */
    memcpy(c + 504, endpoint, sizeof endpoint);
    CHECK(packet_size(present, 0x81u) == 8u);
    big_config = NULL;
    /* a descriptor cut off by the configuration's end, and one of length 0 */
    CHECK(endpoint_packet(endpoint, 6u, 0x81u) == 0u);
    CHECK(endpoint_packet(endpoint, 7u, 0x81u) == 8u);
    c[0] = 0u;
    CHECK(endpoint_packet(c, (uint32_t)sizeof c, 0x81u) == 0u);
}

int main(void)
{
    RegRef node = { { 0, 0, 0, 0 } };
    InputDevCommonInfo info;
    uint8_t matched = 9u;
    uint32_t priority = 9u;
    int before;

    CHECK(OP(f_validate, validate)(&node, &matched, &priority) == 0 && matched == 1u && priority == 1u);
    node_protocol = 2u;
    CHECK(OP(f_validate, validate)(&node, &matched, &priority) == 0 && matched == 0u);
    node_protocol = 1u;

    start();
    CHECK(OP(f_validate, validate)(&node, &matched, &priority) == 0 && matched == 0u);    /* one per copy */
    CHECK(OP(f_initialize, initialize)(&node, &info) == -50 && opened == 1u);
    CHECK(get(39u) == -50);

    /* reports arrive while GetEvents waits */
    plan(0, 4u);
    plan(0, 0u);
    CHECK(get(80u) == 0 && count == 2u && code(0) == 0x100u && code(1) == 0x000u && additional == 0u);
    CHECK(last_time_out == 1234 && locked == 0);
    CHECK(get(80u) == -2401 && count == 0u);            /* the time limit, passed on */
    CHECK(g.waiting == 0u);

    /* Caps Lock: the light follows; a stall is cleared and reading goes on */
    plan(0, 0x39u);
    plan((int32_t)USB_ERR_STALL, 0u);
    plan(0, 4u);
    CHECK(get(80u) == 0 && count == 2u && code(0) == 0x139u && lights == 1u && light_value == 2u);
    CHECK(stalls_cleared == 1u);

    /* the device goes: the held keys come up, no error; the next one plugged in is read */
    plan((int32_t)USB_ERR_GONE, 0u);            /* and it is gone from the list */
    CHECK(get(80u) == 0 && count == 2u && code(0) == 0x000u && code(1) == 0x039u && task_ended == 0 && opened == 0u);
    CHECK(get(80u) == -2401 && count == 0u);
    present = 0x300u;
    request_count = 0u;
    plan(0, 4u);
    CHECK(get(80u) == 0 && count == 1u && code(0) == 0x100u && opened == 1u && request_count == 2u);
    CHECK(OP(f_terminate, terminate)() == 0 && g.in_use == 0u && opened == 0u && task_ended == 1);
    CHECK(get(80u) == 0 && count == 1u && code(0) == 0x000u);
    CHECK(get(80u) == -36);
    present = 0x200u;

    /* started with nothing plugged in */
    present = 0u;
    start();
    CHECK(get(80u) == -2401 && g.reader_gone == 0u);
    present = 0x200u;
    plan(0, 4u);
    CHECK(get(80u) == 0 && count == 1u && opened == 1u);
    CHECK(OP(f_terminate, terminate)() == 0 && g.in_use == 0u);

    /* Terminate while the reader is in a transfer: it ends, and a later GetEvents does not wait */
    start();
    plan(0, 5u);
    CHECK(get(80u) == 0 && count == 1u);
    before = tasks;
    CHECK(OP(f_terminate, terminate)() == 0 && task_ended == 1 && g.in_use == 0u && opened == 0u);
    CHECK(tasks == before);
    CHECK(get(80u) == 0 && count == 1u && code(0) == 0x00Bu);       /* the release is still delivered */
    CHECK(get(80u) == -36);

    /* errors without end: the device is left alone until it has gone */
    start();
    {
        uint32_t i;
        for (i = 0u; i < 11u; i++)
            plan((int32_t)USB_ERR_TRANSMISSION, 0u);
    }
    present = 0x200u;
    CHECK(get(80u) == -2401 || count == 0u);
    CHECK(next_step == 11u && g.refused == 0x200u && opened == 0u);
    CHECK(OP(f_terminate, terminate)() == 0 && g.in_use == 0u);
    CHECK(OP(f_terminate, terminate)() == 0);

    /* Terminate while the reader is inside each call it makes: the handle is closed before the wait, the
     * wait has no time limit, and the reader then ends by itself with next to no calls. */
    {
        static const struct { int where; int32_t result; uint8_t key; } stuck[] = {
            { IN_TRANSFER, 0, 4u }, { IN_LIGHT, 0, 0x39u }, { IN_STALL, (int32_t)USB_ERR_STALL, 0u },
            { IN_DELAY, (int32_t)USB_ERR_TRANSMISSION, 0u }, { IN_LOCK, 0, 4u }, { IN_TIME, 0, 4u }
        };
        uint32_t i;
        for (i = 0u; i < sizeof stuck / sizeof stuck[0]; i++) {
            start();
            plan(stuck[i].result, stuck[i].key);
            stuck_in = stuck[i].where;
            stuck_runs = calls_after_close = closed_at_wait = grace = 0;
            done_time_out = 0;
            run_task();
            CHECK(stuck_runs == 1 && closed_at_wait == 1 && done_time_out == USB_FOREVER);
            CHECK(task_ended == 1 && queue_count[g.done] == 1 && calls_after_close <= 1);
            CHECK(g.in_use == 1u && grace == 0);        /* the stand-in's wait gave up: still taken */
            CHECK(OP(f_terminate, terminate)() == 0 && g.in_use == 0u && grace == 1);
        }
    }

    /* errors now and then are no reason to give up: a good report starts the count again */
    start();
    {
        uint32_t i;
        for (i = 0u; i < 13u; i++)
            plan(i == 6u ? 0 : (int32_t)USB_ERR_TRANSMISSION, 4u);
    }
    run_task();
    CHECK(next_step == 13u && task_ended == 0 && g.reader_gone == 0u);

    /* an unload while the device is in use leaves the queues alone */
    usb_hid_unload();
    CHECK(g.made == 1u && queue_live[g.wake] && queue_live[g.done]);
    CHECK(OP(f_terminate, terminate)() == 0 && g.in_use == 0u);

    protocol_fails = 1;                                 /* a device that refuses the boot protocol */
    steps = next_step = 0u;
    task_entry = NULL;
    CHECK(OP(f_initialize, initialize)(&node, &info) == 0);
    run_task();
    CHECK(g.refused == 0x200u && opened == 0u);
    CHECK(OP(f_terminate, terminate)() == 0 && g.in_use == 0u);
    protocol_fails = 0;

    create_task_fails = 1;
    CHECK(OP(f_initialize, initialize)(&node, &info) == -36 && g.in_use == 0u && opened == 0u);

    present = 0x200u;
    test_packet_size();

    usb_hid_unload();
    CHECK(g.made == 0u && !queue_live[1] && !queue_live[2]);

    printf("usb_hid_plugin: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
