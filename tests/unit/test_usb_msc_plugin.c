/*
 * test_usb_msc_plugin.c: host test of the Block Storage plug-in around usb_msc.c (usb_msc_d11e4.c), with
 * stand-ins for the kernel, the registry, the disk server and usb_msc.c. It checks the hand-over of a
 * request to the unit's task, that every request is completed exactly once, the walk over the block list
 * and what Init and Cleanup leave behind.
 */

#ifdef _MSC_VER
/* function address as data pointer (the plug-in's export table), unreachable code after longjmp */
#pragma warning(disable : 4054 4152 4702)
#endif

#define USB_TEST_BARE_HEAP
#define USB_TEST_BARE_MAIN
#include "usb_test_bare.h"
#include "usb_msc_d11e4.c"

static int checks, failures;

#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

/* ---- kernel -------------------------------------------------------------------------------------- */
static struct queue { int live, count; void *p[8][3]; } queues[8];
static int allocations, tasks, notify_fails, create_task_fails;
static void (*task_entry)(void *);
static void *task_parameter;
static jmp_buf task_idle;
static int task_running, task_ended;

void *PoolAllocateResident(uint32_t size, uint8_t clear)
{
    void *p = malloc(size);
    if (p != NULL) {
        memset(p, clear != 0u ? 0 : 0xA5, size);
        allocations++;
    }
    return p;
}

OSStatus PoolDeallocate(void *address)
{
    allocations--;
    free(address);
    return 0;
}

OSStatus CreateKernelQueue(uint32_t options, uint32_t *queue)
{
    uint32_t i;
    (void)options;
    for (i = 1u; i < 8u; i++)
        if (!queues[i].live) {
            queues[i].live = 1;
            queues[i].count = 0;
            *queue = i;
            return 0;
        }
    return -1;
}

OSStatus DeleteKernelQueue(uint32_t queue)
{
    CHECK(queues[queue].live);
    queues[queue].live = 0;
    return 0;
}

OSStatus NotifyKernelQueue(uint32_t queue, void *p1, void *p2, void *p3)
{
    struct queue *q = &queues[queue];
    if (notify_fails != 0) {
        notify_fails--;
        return -1;
    }
    if (!q->live || q->count >= 8)
        return -1;
    q->p[q->count][0] = p1;
    q->p[q->count][1] = p2;
    q->p[q->count][2] = p3;
    q->count++;
    return 0;
}

static void run_task(void)
{
    if (task_running != 0 || task_ended != 0)
        return;
    task_running = 1;
    if (setjmp(task_idle) == 0) {
        task_entry(task_parameter);
        task_ended = 1;
    }
    task_running = 0;
}

OSStatus WaitOnKernelQueue(uint32_t queue, void **p1, void **p2, void **p3, int32_t timeOut)
{
    struct queue *q = &queues[queue];
    int i;
    (void)timeOut;
    if (q->count == 0 && task_running != 0)
        longjmp(task_idle, 1);
    if (q->count == 0)
        run_task();                     /* someone waits for the task to answer */
    if (q->count == 0)
        return -2401;
    *p1 = q->p[0][0];
    *p2 = q->p[0][1];
    *p3 = q->p[0][2];
    q->count--;
    for (i = 0; i < q->count; i++)
        memcpy(q->p[i], q->p[i + 1], sizeof q->p[i]);
    return 0;
}

OSStatus CreateTask(uint32_t name, uint32_t process, const void *entry, void *parameter, void *stack,
                    uint32_t stackSize, const void *notification, uint32_t options, uint32_t *task)
{
    (void)name; (void)process; (void)stack; (void)stackSize; (void)notification; (void)options;
    if (create_task_fails != 0)
        return -1;
    task_entry = (void (*)(void *))(uintptr_t)entry;
    task_parameter = parameter;
    task_ended = 0;
    tasks++;
    *task = 1u;
    return 0;
}

uint32_t CurrentKernelProcessID(void) { return 9u; }
OSStatus DelayFor(int32_t duration) { (void)duration; return 0; }

/* ---- registry and disk server -------------------------------------------------------------------- */
static uint32_t node_class = 8u;
static char node_state[128];
static void *private_data;

OSStatus RegGetProperty(uint32_t txn, const RegRef *entry, const char *name, uint32_t instance, void *value,
                        uint32_t *size)
{
    uint32_t v;
    (void)txn; (void)instance;
    CHECK(entry->word[0] == 11u && entry->word[3] == 14u && *size == 4u);
    if (strcmp(name, "usb-id") == 0) v = 0x100u;
    else if (strcmp(name, "usb-class") == 0) v = node_class;
    else if (strcmp(name, "usb-subclass") == 0) v = 6u;
    else if (strcmp(name, "usb-protocol") == 0) v = 0x50u;
    else return -1;
    memcpy(value, &v, 4u);
    return 0;
}

OSStatus RegCreateProperty(uint32_t txn, const RegRef *entry, const char *name, const void *value, uint32_t size,
                           uint32_t options, void *instance)
{
    (void)txn; (void)entry; (void)options; (void)instance;
    CHECK(strcmp(name, "usb-storage-state") == 0 && size <= sizeof node_state);
    memcpy(node_state, value, size);
    return 0;
}

uint32_t BSStoreGetNumComponents(BSStore *store) { (void)store; return 1u; }

BSOSStatus BSStoreGetComponent(BSStore *store, uint32_t n, BSStoreMPIComponent *component)
{
    uint32_t i;
    (void)store; (void)n;
    memset(component, 0, sizeof *component);
    component->componentType = kBSComponentPhysical;
    for (i = 0u; i < 4u; i++)
        component->sourceNode.contents[i] = 11u + i;
    return 0;
}

void *BSGetMappingPIPrivateData(BSStore *store) { (void)store; return private_data; }
void BSSetMappingPIPrivateData(BSStore *store, void *data) { (void)store; private_data = data; }

static int tracked, request_block, track_fails;

BSOSStatus BSTrackOtherFamilyRequest(BSStore *store, BSIORequestBlock *request, void *privateData,
                                     BSKernelNotification *notify)
{
    (void)store; (void)request; (void)privateData;
    if (track_fails != 0)
        return -1;
    tracked++;
    memset(notify, 0, sizeof *notify);
    notify->kernelQueue = 7u;
    notify->queueP1 = &request_block;
    return 0;
}

static struct { uint32_t hi, lo, length; } extents[4];
static uint32_t extent_count, extent_next;

BSOSStatus BSBlockListDescriptorGetExtent(void *descriptor, uint32_t requestedLen, BSUInt64 *startingByte,
                                          uint32_t *extentLen)
{
    (void)descriptor; (void)requestedLen;
    if (extent_next >= extent_count)
        return 0x14F28001;
    startingByte->hi = extents[extent_next].hi;
    startingByte->lo = extents[extent_next].lo;
    *extentLen = extents[extent_next].length;
    extent_next++;
    return 0;
}

OSStatus MemListDescriptorDataCopyToMemory(void *src, void *dest, uint32_t bytes)
{
    (void)src; (void)dest; (void)bytes;
    return 0;
}

OSStatus MemListDescriptorDataCopyFromMemory(const void *src, void *dest, uint32_t bytes)
{
    (void)src; (void)dest; (void)bytes;
    return 0;
}

/* ---- usb_msc.c ----------------------------------------------------------------------------------- */
static struct { uint32_t lba, count; int write; } calls[8];
static uint32_t call_count, stops, start_state = USB_MSC_READY;
static int32_t start_result, io_result, flushes;
static uint32_t start_protected;

int32_t usb_msc_start(usb_msc_unit *unit, USBDeviceID id)
{
    CHECK(id == 0x100u && unit->buffer != NULL);
    unit->state = start_state;
    unit->reason = start_state == USB_MSC_READY ? NULL : "no medium";
    unit->write_protected = start_protected;
    unit->blocks = 0x01000000u;                         /* 8 GB: more than 32 bits of bytes */
    return start_result;
}

void usb_msc_stop(usb_msc_unit *unit) { unit->state = USB_MSC_DEAD; stops++; }

static int32_t io(usb_msc_unit *unit, int write, uint32_t lba, uint32_t count)
{
    CHECK(unit->context == &extents);
    calls[call_count].write = write;
    calls[call_count].lba = lba;
    calls[call_count++].count = count;
    return io_result;
}

int32_t usb_msc_read(usb_msc_unit *unit, uint32_t lba, uint32_t count) { return io(unit, 0, lba, count); }
int32_t usb_msc_write(usb_msc_unit *unit, uint32_t lba, uint32_t count) { return io(unit, 1, lba, count); }
int32_t usb_msc_flush(usb_msc_unit *unit) { (void)unit; flushes++; return io_result; }

/* ---- tests --------------------------------------------------------------------------------------- */
typedef int32_t  (*f_examine)(BSStore *, uint32_t *);
typedef int32_t  (*f_store)(BSStore *);
typedef uint32_t (*f_io)(BSStore *, void *, void *, BSIORequestBlock *, uint32_t, BSErrorList **);
typedef uint32_t (*f_flush)(BSStore *, BSIORequestBlock *, BSErrorList **);
typedef int32_t  (*f_info)(BSStore *, BSStoreMPIInfo *);
typedef uint32_t (*f_done)(BSStore *, void *, BSErrorList *, int32_t, BSErrorList **);

#define OP(type, member) ((type)(uintptr_t)BlockStorageMappingPIOps.member)

/* The one completion that must have arrived at the request's queue: its status. */
static uint32_t completion(void)
{
    void *p1 = NULL, *p2 = NULL, *p3 = NULL;
    CHECK(queues[7].count == 1);
    (void)WaitOnKernelQueue(7u, &p1, &p2, &p3, 0);
    CHECK(p1 == &request_block);
    return (uint32_t)(uintptr_t)p3;
}

static uint32_t request(uint32_t options)
{
    BSErrorList *errors = NULL;
    uint32_t r;

    extent_next = 0u;
    call_count = 0u;
    r = OP(f_io, IO)(NULL, &extents, &extents, NULL, options, &errors);
    run_task();
    return r;
}

int main(void)
{
    BSStore *store = NULL;
    BSStoreMPIInfo info;
    BSErrorList *errors = NULL;
    uint32_t confidence = 0u;

    queues[7].live = 1;                                 /* the request's own queue */
    CHECK(OP(f_examine, DeviceExamine)(store, &confidence) == 0 && confidence == 3u);
    node_class = 3u;
    CHECK(OP(f_examine, DeviceExamine)(store, &confidence) == 0 && confidence == 0u);
    node_class = 8u;

    CHECK(OP(f_store, Init)(store) == 0 && private_data != NULL && tasks == 1);
    CHECK(OP(f_info, GetInfo)(store, &info) == 0 && info.curState == kBSStateOnline && info.isWriteable == 1u);
    CHECK(info.storeSize.hi == 2u && info.storeSize.lo == 0u && info.readBlockSize.lo == 512u);

    extents[0].hi = 0u; extents[0].lo = 1024u; extents[0].length = 4096u;
    extents[1].hi = 1u; extents[1].lo = 512u; extents[1].length = 512u;
    extent_count = 2u;
    CHECK(request(0u) == 2u && tracked == 1 && completion() == 0u);
    CHECK(call_count == 2u && calls[0].write == 0 && calls[0].lba == 2u && calls[0].count == 8u);
    CHECK(calls[1].lba == 0x00800001u && calls[1].count == 1u);
    CHECK(request(1u) == 2u && completion() == 0u && calls[0].write == 1);
    io_result = USB_MSC_ERR_GONE;
    CHECK(request(1u) == 2u && completion() == (uint32_t)kBSErrIOFailed && call_count == 1u);
    io_result = 0;
    extents[0].lo = 100u;                               /* not on a block */
    CHECK(request(0u) == 2u && completion() == (uint32_t)kBSErrIOFailed && call_count == 0u);
    extents[0].lo = 0u;
    extents[0].hi = 512u;                               /* beyond 32-bit block numbers */
    CHECK(request(0u) == 2u && completion() == (uint32_t)kBSErrIOFailed && call_count == 0u);
    extents[0].hi = 0u;

    CHECK(OP(f_flush, Flush)(store, NULL, &errors) == 2u);
    run_task();
    CHECK(completion() == 0u && flushes == 1);
    CHECK(request(2u) == 4u);

    /* the hand-over fails: the tracked request is completed with an error at once */
    notify_fails = 1;
    CHECK(request(0u) == 2u && completion() == (uint32_t)kBSErrIOFailed && call_count == 0u);

    CHECK(OP(f_done, ioCompletion)(store, NULL, NULL, 0, &errors) == 1u && errors == NULL);
    CHECK(OP(f_done, ioCompletion)(store, NULL, NULL, kBSErrIOFailed, &errors) == 3u && errors != NULL);
    CHECK(errors->error == kBSErrIOFailed && errors->status == 3u && errors->next == NULL);
    (void)PoolDeallocate(errors);

    CHECK(OP(f_store, Cleanup)(store) == 0 && private_data == NULL && task_ended == 1 && stops == 1u);
    CHECK(allocations == 0 && !queues[1].live && !queues[2].live);
    CHECK(request(0u) == 4u && OP(f_store, Cleanup)(store) == 0);

    start_protected = 1u;
    CHECK(OP(f_store, Init)(store) == 0);
    CHECK(OP(f_info, GetInfo)(store, &info) == 0 && info.curState == kBSStateOnline && info.isWriteable == 0u);
    track_fails = 1;                                    /* the server does not take the request: nothing is queued */
    CHECK(request(0u) == 3u && queues[1].count == 0 && queues[7].count == 0 && call_count == 0u);
    track_fails = 0;
    CHECK(OP(f_store, Cleanup)(store) == 0 && allocations == 0);
    start_protected = 0u;

    /* no medium: a record that stays offline, and the node says why */
    start_state = USB_MSC_EMPTY;
    CHECK(OP(f_store, Init)(store) == 0 && strcmp(node_state, "no medium") == 0);
    CHECK(OP(f_info, GetInfo)(store, &info) == 0 && info.curState == kBSStateOffline && info.storeSize.lo == 0u);
    CHECK(OP(f_store, Cleanup)(store) == 0 && allocations == 0);

    /* the device fails while being identified */
    start_state = USB_MSC_READY;
    start_result = USB_MSC_ERR_IO;
    CHECK(OP(f_store, Init)(store) == 0);
    CHECK(OP(f_info, GetInfo)(store, &info) == 0 && info.curState == kBSStateOffline);
    CHECK(OP(f_store, Cleanup)(store) == 0 && allocations == 0);
    start_result = 0;

    create_task_fails = 1;
    private_data = NULL;
    CHECK(OP(f_store, Init)(store) != 0 && private_data == NULL && allocations == 0);

    printf("usb_msc_plugin: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
