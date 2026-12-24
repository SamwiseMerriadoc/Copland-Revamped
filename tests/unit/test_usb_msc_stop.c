/*
 * test_usb_msc_stop.c: Cleanup of the mass storage plug-in while the unit's task is inside a call, for each
 * kind of call it makes. The plug-in and usb_msc.c are the real ones; the kernel, the disk server and
 * USBLib are stand-ins. Cleanup is run from inside the stand-in of the call, as another task would run it
 * while this one is there. Checked: the handle is closed before Cleanup waits, the task then ends by
 * itself after a few calls that all return at once, its request is completed once, and Cleanup keeps the
 * memory of a task that has not ended.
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
static const char *at_point = "";

#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL line %d (%s): %s\n", __LINE__, at_point, #c); } } while (0)

/* The places the task can be. */
enum {
    IN_NOTHING, IN_CBW, IN_DATA_IN, IN_DATA_OUT, IN_CSW, IN_RESET, IN_CLEAR_STALL, IN_COPY_IN, IN_COPY_OUT,
    IN_EXTENT, IN_COMPLETION, IN_FREE, PLACES
};
static const char *const names[PLACES] = {
    "nothing", "CBW", "data in", "data out", "CSW", "reset request", "clear stall", "copy from client",
    "copy to client", "extent", "completion", "free"
};

static int stuck_in, stuck_runs, task_running, task_ended, closed, closed_at_wait, calls_after_close;
static void reached(int where);

/* ---- kernel -------------------------------------------------------------------------------------- */
static struct queue { int live, count; void *p[4][3]; } queues[8];
static int allocations;
static void (*task_entry)(void *);
static void *task_parameter, *job_memory;
static jmp_buf task_idle;

void *PoolAllocateResident(uint32_t size, uint8_t clear)
{
    void *p = malloc(size);
    if (p != NULL) {
        memset(p, clear != 0u ? 0 : 0xA5, size);
        allocations++;
        if (size == (uint32_t)sizeof(msc_job))
            job_memory = p;
    }
    return p;
}

OSStatus PoolDeallocate(void *address)
{
    if (address == job_memory)
        reached(IN_FREE);
    allocations--;
    free(address);
    return 0;
}

OSStatus CreateKernelQueue(uint32_t options, uint32_t *queue)
{
    uint32_t i;
    (void)options;
    for (i = 1u; i < 7u; i++)
        if (!queues[i].live) {
            queues[i].live = 1;
            queues[i].count = 0;
            *queue = i;
            return 0;
        }
    return -1;
}

OSStatus DeleteKernelQueue(uint32_t queue) { queues[queue].live = 0; return 0; }

static int completions;
static uint32_t completion_status;

OSStatus NotifyKernelQueue(uint32_t queue, void *p1, void *p2, void *p3)
{
    struct queue *q = &queues[queue];
    if (queue == 7u) {                                  /* the request's own queue */
        completions++;
        completion_status = (uint32_t)(uintptr_t)p3;
        reached(IN_COMPLETION);
        return 0;
    }
    CHECK(q->live && q->count < 4);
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

static int32_t done_time_out;

OSStatus WaitOnKernelQueue(uint32_t queue, void **p1, void **p2, void **p3, int32_t timeOut)
{
    struct queue *q = &queues[queue];
    int i;

    if (timeOut != USB_FOREVER) {                       /* Cleanup's wait for the task */
        closed_at_wait = closed;
        done_time_out = timeOut;
    }
    if (q->count == 0 && task_running != 0 && timeOut == USB_FOREVER)
        longjmp(task_idle, 1);
    if (q->count == 0)
        return -2401;               /* the task is below us on the stack: it cannot end while we wait */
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
    task_entry = (void (*)(void *))(uintptr_t)entry;
    task_parameter = parameter;
    task_ended = 0;
    *task = 1u;
    return 0;
}

uint32_t CurrentKernelProcessID(void) { return 9u; }
OSStatus DelayFor(int32_t duration) { (void)duration; return 0; }

/* ---- registry and disk server -------------------------------------------------------------------- */
static void *private_data;

OSStatus RegGetProperty(uint32_t txn, const RegRef *entry, const char *name, uint32_t instance, void *value,
                        uint32_t *size)
{
    uint32_t v = 0x100u;
    (void)txn; (void)entry; (void)name; (void)instance; (void)size;
    memcpy(value, &v, 4u);
    return 0;
}

OSStatus RegCreateProperty(uint32_t txn, const RegRef *entry, const char *name, const void *value, uint32_t size,
                           uint32_t options, void *instance)
{
    (void)txn; (void)entry; (void)name; (void)value; (void)size; (void)options; (void)instance;
    return 0;
}

uint32_t BSStoreGetNumComponents(BSStore *store) { (void)store; return 1u; }

BSOSStatus BSStoreGetComponent(BSStore *store, uint32_t n, BSStoreMPIComponent *component)
{
    (void)store; (void)n;
    memset(component, 0, sizeof *component);
    component->componentType = kBSComponentPhysical;
    return 0;
}

void *BSGetMappingPIPrivateData(BSStore *store) { (void)store; return private_data; }
void BSSetMappingPIPrivateData(BSStore *store, void *data) { (void)store; private_data = data; }

static int request_block;

BSOSStatus BSTrackOtherFamilyRequest(BSStore *store, BSIORequestBlock *request, void *privateData,
                                     BSKernelNotification *notify)
{
    (void)store; (void)request; (void)privateData;
    memset(notify, 0, sizeof *notify);
    notify->kernelQueue = 7u;
    notify->queueP1 = &request_block;
    return 0;
}

static uint32_t extents_left;

BSOSStatus BSBlockListDescriptorGetExtent(void *descriptor, uint32_t requestedLen, BSUInt64 *startingByte,
                                          uint32_t *extentLen)
{
    (void)descriptor; (void)requestedLen;
    reached(IN_EXTENT);
    if (extents_left == 0u)
        return 0x14F28001;
    extents_left--;
    startingByte->hi = 0u;
    startingByte->lo = 0u;
    *extentLen = USB_MSC_CHUNK + 512u;                  /* two commands */
    return 0;
}

OSStatus MemListDescriptorDataCopyToMemory(void *src, void *dest, uint32_t bytes)
{
    (void)src; (void)dest; (void)bytes;
    reached(IN_COPY_IN);
    return 0;
}

OSStatus MemListDescriptorDataCopyFromMemory(const void *src, void *dest, uint32_t bytes)
{
    (void)src; (void)dest; (void)bytes;
    reached(IN_COPY_OUT);
    return 0;
}

/* ---- USBLib: a disk that answers ----------------------------------------------------------------- */
static uint8_t opcode, stage_in;
static uint32_t tag, expected;
static int data_done, fail_csw, stall_data;

static void put_be(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

int32_t USBGetDeviceInfo(USBDeviceID id, USBDeviceInfo *info)
{
    (void)id;
    memset(info, 0, sizeof *info);
    info->interface_class = 8u;
    info->interface_subclass = 6u;
    info->interface_protocol = 0x50u;
    info->endpoint_count = 2u;
    info->endpoint_address[0] = 0x81u;
    info->endpoint_type[0] = USB_TYPE_BULK;
    info->endpoint_address[1] = 0x02u;
    info->endpoint_type[1] = USB_TYPE_BULK;
    return 0;
}

int32_t USBOpen(USBDeviceID id, USBHandle *handle) { (void)id; closed = 0; *handle = 5u; return 0; }
int32_t USBClose(USBHandle handle) { CHECK(handle == 5u && closed == 0); closed = 1; return 0; }

/* What a call gets that finds the handle closed, and what one gets that was pending when it was closed. */
static int refused(void)
{
    if (closed == 0)
        return 0;
    calls_after_close++;
    return 1;
}

int32_t USBControl(USBHandle handle, const USBControlRequest *request, void *buffer, uint32_t *actual)
{
    (void)handle; (void)request; (void)buffer;
    *actual = 0u;
    if (refused())
        return (int32_t)USB_ERR_INVALID;
    reached(IN_RESET);                                  /* a control transfer ends by itself */
    return 0;
}

int32_t USBClearStall(USBHandle handle, uint32_t endpoint)
{
    (void)handle; (void)endpoint;
    if (refused())
        return (int32_t)USB_ERR_INVALID;
    reached(IN_CLEAR_STALL);
    return 0;
}

int32_t USBTransfer(USBHandle handle, uint32_t endpoint, void *buffer, uint32_t length, uint32_t flags,
                    uint32_t timeout_ms, uint32_t *actual)
{
    uint8_t *data = (uint8_t *)USB_BUFFER_DATA(buffer);
    int in = (endpoint & USB_DIR_IN) != 0u;

    (void)handle; (void)flags;
    CHECK(timeout_ms != 0u);
    *actual = 0u;
    if (refused())
        return (int32_t)USB_ERR_INVALID;
    if (!in && length == 31u && data_done != 0) {       /* a command block */
        reached(IN_CBW);
        if (closed != 0)
            return (int32_t)USB_ERR_ABORTED;
        tag = (uint32_t)data[4] | ((uint32_t)data[5] << 8) | ((uint32_t)data[6] << 16) | ((uint32_t)data[7] << 24);
        expected = (uint32_t)data[8] | ((uint32_t)data[9] << 8) | ((uint32_t)data[10] << 16) |
                   ((uint32_t)data[11] << 24);
        stage_in = data[12];
        opcode = data[15];
        data_done = expected == 0u;
        *actual = 31u;
        return 0;
    }
    if (data_done == 0) {
        reached(stage_in != 0u ? IN_DATA_IN : IN_DATA_OUT);
        if (closed != 0)
            return (int32_t)USB_ERR_ABORTED;
        data_done = 1;
        if (stall_data != 0) {
            stall_data = 0;
            return (int32_t)USB_ERR_STALL;
        }
        if (in) {
            memset(data, 0, length);
            if (opcode == 0x25u) {                      /* READ CAPACITY */
                put_be(data, 100000u);
                put_be(data + 4, 512u);
            }
        }
        *actual = length;
        return 0;
    }
    reached(IN_CSW);
    if (closed != 0)
        return (int32_t)USB_ERR_ABORTED;
    data[0] = 'U';
    data[1] = 'S';
    data[2] = 'B';
    data[3] = 'S';
    data[4] = (uint8_t)tag;
    data[5] = (uint8_t)(tag >> 8);
    data[6] = (uint8_t)(tag >> 16);
    data[7] = (uint8_t)(tag >> 24);
    memset(data + 8, 0, 5u);
    if (fail_csw != 0) {
        fail_csw = 0;
        data[12] = 2u;                                  /* phase error: the reset recovery */
    }
    *actual = 13u;
    return 0;
}

/* ---- tests --------------------------------------------------------------------------------------- */
typedef int32_t  (*f_store)(BSStore *);
typedef uint32_t (*f_io)(BSStore *, void *, void *, BSIORequestBlock *, uint32_t, BSErrorList **);

#define OP(type, member) ((type)(uintptr_t)BlockStorageMappingPIOps.member)

static void reached(int where)
{
    if (where != stuck_in || task_running == 0)
        return;
    stuck_in = IN_NOTHING;
    stuck_runs++;
    CHECK(OP(f_store, Cleanup)(NULL) == 0);
    CHECK(private_data == NULL && closed == 1 && closed_at_wait == 1 && done_time_out == STOP_WAIT);
}

int main(void)
{
    static int descriptor;
    int where;

    queues[7].live = 1;
    for (where = IN_CBW; where < PLACES; where++) {
        uint32_t options = where == IN_DATA_OUT || where == IN_COPY_IN ? 1u : 0u;
        int before;

        at_point = names[where];
        data_done = 1;
        fail_csw = stall_data = 0;
        stuck_in = IN_NOTHING;
        memset(queues, 0, sizeof queues);
        queues[7].live = 1;
        before = allocations;
        CHECK(OP(f_store, Init)(NULL) == 0 && private_data != NULL && closed == 0);
        run_task();                                     /* to its wait */

        stuck_in = where;
        stuck_runs = calls_after_close = completions = closed_at_wait = 0;
        fail_csw = where == IN_RESET;
        stall_data = where == IN_CLEAR_STALL;
        extents_left = 2u;
        CHECK(OP(f_io, IO)(NULL, &descriptor, &descriptor, NULL, options, NULL) == 2u);
        run_task();

        CHECK(stuck_runs == 1);
        CHECK(task_ended == 1);                         /* by itself, with the job that Cleanup queued */
        CHECK(completions == 1);
        /* at most: the reset request, both stalls cleared and, after a good command, one more CBW */
        CHECK(calls_after_close <= 4);
        CHECK(where == IN_COMPLETION || where == IN_FREE || completion_status == (uint32_t)kBSErrIOFailed);
        CHECK(allocations == before + 2);               /* the unit and its buffer are kept, the job is not */
        CHECK(queues[1].live && queues[2].live);
    }

    printf("usb_msc_stop: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
