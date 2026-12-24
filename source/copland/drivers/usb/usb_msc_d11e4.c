/*
 * usb_msc_d11e4.c: the Block Storage mapping plug-in "USBStorage" around usb_msc.c. The disk server loads
 * it for the interface node the USB server makes ("usb,c08,s06,p50").
 *
 * The server calls IO and Flush from the client's side, and may do so for several clients. All talking to
 * the device therefore happens on one task of our own per unit, started by Init: the request is handed to
 * it, IO answers "pending" (BSTrackOtherFamilyRequest), and the task completes it. The USB handle is
 * opened on the task that runs Init, which is a task of the disk server's process, as the unit's task is.
 *
 * Every request ends: each USB call has a time limit, and a unit that has gone answers at once.
 *
 * A stick without a medium, and a device this driver does not handle, get a record that stays offline; the
 * node's property "usb-storage-state" says why. A medium put in later is not noticed: unplug and plug.
 */
#include "block_storage_server_d11e4.h"
#include "usb_d11e4.h"
#include "usb_msc.h"

#define UNIT_STACK      0x4000u
#define STOP_WAIT       30000       /* ms; with the handle closed, a command ends well before this */

extern BSOSStatus BSBlockListDescriptorGetExtent(void *descriptor, uint32_t requestedLen, BSUInt64 *startingByte,
                                                 uint32_t *extentLen);
extern OSStatus MemListDescriptorDataCopyToMemory(void *srcDescriptor, void *destBuffer, uint32_t bytes);
extern OSStatus MemListDescriptorDataCopyFromMemory(const void *srcBuffer, void *destDescriptor, uint32_t bytes);
extern BSOSStatus BSTrackOtherFamilyRequest(BSStore *store, BSIORequestBlock *request, void *privateData,
                                            BSKernelNotification *notify);
extern OSStatus DeleteKernelQueue(uint32_t queue);

enum { JOB_READ, JOB_WRITE, JOB_FLUSH, JOB_QUIT };

typedef struct msc_job {
    uint32_t kind;
    void    *blocks, *memory;
    uint32_t queue;                 /* where the completion goes */
    void    *request;
} msc_job;

typedef struct msc_private {
    usb_msc_unit unit;
    uint32_t     work, done;        /* kernel queues */
    msc_job      quit;
} msc_private;

/* ---- what usb_msc.c asks of its surroundings ----------------------------------------------------- */
void usb_msc_delay(uint32_t ms)
{
    (void)DelayFor((int32_t)ms);
}

int32_t usb_msc_copy(void *context, int write, void *data, uint32_t bytes)
{
    /* context is the request's memory list descriptor, which remembers how far it has been used */
    if (write != 0)
        return MemListDescriptorDataCopyToMemory(context, data, bytes);
    return MemListDescriptorDataCopyFromMemory(data, context, bytes);
}

/* ---- the unit's task ----------------------------------------------------------------------------- */
static int32_t do_transfer(msc_private *p, const msc_job *job)
{
    BSUInt64 start;
    uint32_t length = 0u;

    p->unit.context = job->memory;
    while (BSBlockListDescriptorGetExtent(job->blocks, 0u, &start, &length) == 0) {
        uint32_t lba, count;
        int32_t result;

        if (start.hi >= USB_MSC_BLOCK || (start.lo % USB_MSC_BLOCK) != 0u || (length % USB_MSC_BLOCK) != 0u)
            return (int32_t)USB_MSC_ERR_RANGE;
        lba = (start.hi << 23) | (start.lo >> 9);
        count = length / USB_MSC_BLOCK;
        result = job->kind == (uint32_t)JOB_READ ? usb_msc_read(&p->unit, lba, count)
                                                 : usb_msc_write(&p->unit, lba, count);
        if (result != (int32_t)USB_MSC_OK)
            return result;
    }
    return (int32_t)USB_MSC_OK;
}

static void unit_task(void *parameter)
{
    msc_private *p = (msc_private *)parameter;

    for (;;) {
        void *first = NULL, *second = NULL, *third = NULL;
        msc_job *job;
        int32_t result;

        if (WaitOnKernelQueue(p->work, &first, &second, &third, USB_FOREVER) != 0)
            continue;
        job = (msc_job *)first;
        if (job->kind == (uint32_t)JOB_QUIT)
            break;
        result = job->kind == (uint32_t)JOB_FLUSH ? usb_msc_flush(&p->unit) : do_transfer(p, job);
        (void)NotifyKernelQueue(job->queue, job->request, NULL,
                                (void *)(uintptr_t)(result == (int32_t)USB_MSC_OK ? 0 : kBSErrIOFailed));
        (void)PoolDeallocate(job);
    }
    (void)NotifyKernelQueue(p->done, NULL, NULL, NULL);    /* the last use of p */
}

/* Writable and not static, so that the compiler reads it and the loader makes a transition vector of it. */
void (*usb_msc_unit_task_entry)(void *) = unit_task;

/* ---- Init, Cleanup ------------------------------------------------------------------------------- */
static BSOSStatus node_of(BSStore *store, RegRef *node)
{
    BSStoreMPIComponent component;
    uint32_t i;
    BSOSStatus err;

    if (BSStoreGetNumComponents(store) != 1u)
        return kBSErrBadComponent;
    err = BSStoreGetComponent(store, 0u, &component);
    if (err != 0)
        return err;
    if (component.componentType != kBSComponentPhysical)
        return kBSErrBadComponent;
    for (i = 0u; i < 4u; i++)
        node->word[i] = component.sourceNode.contents[i];
    return 0;
}

static int node_word(const RegRef *node, const char *name, uint32_t *value)
{
    uint32_t size = (uint32_t)sizeof *value;
    return RegGetProperty(0u, node, name, 0u, value, &size) == 0 && size == (uint32_t)sizeof *value;
}

static int32_t USBStorageExamine(BSStore *store, uint32_t *confidence)
{
    RegRef node;
    uint32_t class_code = 0u, subclass = 0u, protocol = 0u, id = 0u;

    *confidence = 0u;
    if (node_of(store, &node) == 0 && node_word(&node, "usb-id", &id) && node_word(&node, "usb-class", &class_code) &&
        node_word(&node, "usb-subclass", &subclass) && node_word(&node, "usb-protocol", &protocol) &&
        class_code == 0x08u && subclass == 0x06u && protocol == 0x50u)
        *confidence = 3u;
    return 0;
}

static void say_why(const RegRef *node, const char *reason)
{
    uint32_t length = 0u;

    while (reason[length] != '\0')
        length++;
    (void)RegCreateProperty(0u, node, "usb-storage-state", reason, length + 1u, 0u, NULL);
}

static void release(msc_private *p)
{
    if (p->work != 0u)
        (void)DeleteKernelQueue(p->work);
    if (p->done != 0u)
        (void)DeleteKernelQueue(p->done);
    if (p->unit.buffer != NULL)
        (void)PoolDeallocate(p->unit.buffer);
    (void)PoolDeallocate(p);
}

/* Init succeeds even when the unit cannot be used: the record then stays offline (GetInfo). */
static int32_t USBStorageInit(BSStore *store)
{
    msc_private *p;
    RegRef node;
    uint32_t id = 0u, task = 0u;
    BSOSStatus err = node_of(store, &node);

    if (err != 0 || !node_word(&node, "usb-id", &id))
        return err != 0 ? err : kBSErrBadComponent;
    p = (msc_private *)PoolAllocateResident((uint32_t)sizeof *p, 1);
    if (p == NULL)
        return kBSErrNoMemory;
    p->unit.buffer = (uint8_t *)PoolAllocateResident(USB_BUFFER_SIZE(USB_MSC_CHUNK), 0);
    if (p->unit.buffer == NULL || CreateKernelQueue(0u, &p->work) != 0 || CreateKernelQueue(0u, &p->done) != 0) {
        release(p);
        return kBSErrNoMemory;
    }
    if (usb_msc_start(&p->unit, id) != (int32_t)USB_MSC_OK) {
        p->unit.state = USB_MSC_DEAD;
        p->unit.reason = "the device did not answer as a disk";
    }
    if (p->unit.reason != NULL)
        say_why(&node, p->unit.reason);
    if (CreateTask(OSTYPE('U', 'S', 'B', 'd'), CurrentKernelProcessID(), (const void *)(uintptr_t)usb_msc_unit_task_entry,
                   p, NULL, UNIT_STACK, NULL, 0u, &task) != 0) {
        usb_msc_stop(&p->unit);
        release(p);
        return kBSErrNoMemory;
    }
    BSSetMappingPIPrivateData(store, p);
    return 0;
}

/*
 * The last call. The server makes it once no request of the store is left, also for a device that has gone.
 *
 * The handle is closed first: the USB server ends the bulk transfer that is pending and refuses every later
 * call, so the task runs out quickly wherever it is (a control transfer ends by its own time limit).
 * Should the task still not end, its memory is kept and it stays runnable, because this fragment is never
 * unloaded: BlockStorageServer loads plug-ins with CFragPrepareFragment, imports no call that closes the
 * connection, and does not read what Cleanup returns. A server that did unload would have to change that.
 */
static int32_t USBStorageCleanup(BSStore *store)
{
    msc_private *p = (msc_private *)BSGetMappingPIPrivateData(store);
    void *first = NULL, *second = NULL, *third = NULL;

    if (p == NULL)
        return 0;
    BSSetMappingPIPrivateData(store, NULL);
    usb_msc_stop(&p->unit);
    p->quit.kind = (uint32_t)JOB_QUIT;
    if (NotifyKernelQueue(p->work, &p->quit, NULL, NULL) != 0 ||
        WaitOnKernelQueue(p->done, &first, &second, &third, STOP_WAIT) != 0)
        return 0;                               /* the task still runs: keep its memory */
    release(p);
    return 0;
}

/* ---- requests ------------------------------------------------------------------------------------ */
static uint32_t queue_job(BSStore *store, BSIORequestBlock *request, uint32_t kind, void *blocks, void *memory)
{
    msc_private *p = (msc_private *)BSGetMappingPIPrivateData(store);
    BSKernelNotification notify;
    msc_job *job;

    if (p == NULL)
        return 4u;                                          /* not started */
    job = (msc_job *)PoolAllocateResident((uint32_t)sizeof *job, 1);
    if (job == NULL)
        return 3u;
    if (BSTrackOtherFamilyRequest(store, request, NULL, &notify) != 0) {
        (void)PoolDeallocate(job);
        return 3u;
    }
    job->kind = kind;
    job->blocks = blocks;
    job->memory = memory;
    job->queue = notify.kernelQueue;
    job->request = notify.queueP1;
    if (NotifyKernelQueue(p->work, job, NULL, NULL) != 0) {
        (void)NotifyKernelQueue(job->queue, job->request, NULL, (void *)(uintptr_t)kBSErrIOFailed);
        (void)PoolDeallocate(job);
    }
    return 2u;                                              /* pending */
}

static uint32_t USBStorageIO(BSStore *store, void *blocks, void *memory, BSIORequestBlock *request,
                             uint32_t options, BSErrorList **errors)
{
    if (errors != NULL)
        *errors = NULL;
    if (options > 1u)
        return 4u;
    return queue_job(store, request, options == 0u ? (uint32_t)JOB_READ : (uint32_t)JOB_WRITE, blocks, memory);
}

static uint32_t USBStorageFlush(BSStore *store, BSIORequestBlock *request, BSErrorList **errors)
{
    if (errors != NULL)
        *errors = NULL;
    return queue_job(store, request, (uint32_t)JOB_FLUSH, NULL, NULL);
}

/* The completion of a queued request: the server takes a failure from the error list and the result. */
static uint32_t USBStorageIOCompletion(BSStore *store, void *privateData, BSErrorList *errors, int32_t status,
                                       BSErrorList **newErrors)
{
    BSErrorList *e;

    (void)store;
    (void)privateData;
    (void)errors;
    if (newErrors != NULL)
        *newErrors = NULL;
    if (status == 0)
        return 1u;
    e = (BSErrorList *)PoolAllocateResident((uint32_t)sizeof *e, 1);
    if (e != NULL && newErrors != NULL) {
        e->status = 3u;
        e->error = status;
        *newErrors = e;
    }
    return 3u;
}

static int32_t USBStorageAddComponent(BSStore *store, BSStoreMPIComponent *component, BSStore *newInfo)
{
    (void)store;
    (void)component;
    (void)newInfo;
    return 0;
}

static int32_t USBStorageGotoState(BSStore *store, uint32_t state)
{
    (void)store;
    (void)state;                        /* the server has flushed before it takes a store offline */
    return 0;
}

static int32_t USBStorageFormat(BSStore *store, uint32_t type)
{
    (void)store;
    (void)type;
    return kBSErrUnimplemented;
}

static int32_t USBStorageGetInfo(BSStore *store, BSStoreMPIInfo *info)
{
    static const char name[] = "USB disk";
    const msc_private *p = (const msc_private *)BSGetMappingPIPrivateData(store);
    uint8_t *raw = (uint8_t *)info;
    uint32_t i;

    for (i = 0u; i < (uint32_t)sizeof *info; i++)
        raw[i] = 0u;
    for (i = 0u; i < (uint32_t)sizeof name; i++)
        info->name[i] = name[i];
    info->curState = kBSStateOffline;
    info->readBlockSize.lo = USB_MSC_BLOCK;
    info->writeBlockSize.lo = USB_MSC_BLOCK;
    info->isEjectable = 1u;
    info->isPartitionable = 1u;
    if (p != NULL && p->unit.state == USB_MSC_READY) {
        info->curState = kBSStateOnline;
        info->storeSize.hi = p->unit.blocks >> 23;
        info->storeSize.lo = p->unit.blocks << 9;
        info->isWriteable = (BSBoolean)(p->unit.write_protected != 0u ? 0u : 1u);
    }
    return 0;
}

/* ---- exported data ------------------------------------------------------------------------------- */
/* Writable, so that the pointers stay relocations which elf2pef turns into transition vectors. */
BSStoreMappingOps BlockStorageMappingPIOps = {
    { 0x02011996u, 0u, 0u, 0u },
    (const void *)USBStorageExamine, (const void *)USBStorageInit, (const void *)USBStorageCleanup,
    (const void *)USBStorageIO, (const void *)USBStorageFlush, (const void *)USBStorageAddComponent,
    (const void *)USBStorageGotoState, (const void *)USBStorageFormat, (const void *)USBStorageGetInfo,
    (const void *)USBStorageIOCompletion
};

/* 'pdes', laid out as the other disk plug-ins' (bs_usb_mass_storage.c). nameInfoStr is the node's name. */
typedef struct msc_description {
    uint32_t signature, version;
    uint8_t  nameInfoStr[32];
    uint32_t numVersion, runtimeFlags;
    uint8_t  driverName[32];
    uint32_t reserved[8];
    uint32_t nServices, serviceCategory, serviceType, serviceVersion;
} msc_description;

const msc_description TheDriverDescription = {
    0x70646573u, 1u, "\017" "usb,c08,s06,p50", 0x01000000u, 0x24u, "\012" "USBStorage",
    { 0u }, 1u, OSTYPE('b', 'l', 'o', 'k'), 0u, 0u
};
