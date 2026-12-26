/*
 * ramdisk_server.c: the family server "RAMDiskServer" (Mac OS Folder:Hardware Support). Project-authored C99;
 * no Apple code.
 *
 * It makes and removes the device node of the RAM disk for the library "RAMDisk" (ramdisk_library.c). This has
 * to be done in a server: DevNNotifyEvents does the driver matching in the task that calls it and takes memory
 * from the resident pool, which a program does not have (seen on pm7500, 2026-12-24: two "Non-priviledged code
 * attempting to use resident pool" and two task exceptions). D11E4's SCSIServer and our USBServer publish
 * their devices the same way.
 *
 * The family starts by itself with the computer (load option 4, as PowerServer) and only waits: with no RAM
 * disk asked for it does nothing and takes no pool memory. One task, one kernel queue, no locks.
 */
#include <stddef.h>
#include <stdint.h>

#include "ramdisk.h"

typedef int32_t OSStatus;
typedef struct {
    uint32_t contents[4];
} RegRef;

typedef struct {                /* KernelNotification */
    uint32_t eventGroup, eventMask, swi, queue;
    void *p1, *p2;
} RDNotification;

typedef struct {                /* MessageControlBlock */
    uint32_t message, addressSpace, sendingKernelProcess, sendingTask;
    void *refcon;
    uint32_t options, theType;
    void *contents;
    uint32_t contentsSize;
    void *replyBuffer;
    uint32_t replyBufferSize;
    OSStatus currentStatus;
    uint32_t reserved[4];
} RDControlBlock;

typedef struct {                /* DevNMessage */
    uint32_t adminMessageType, subMessageType, serviceCategory, event;
    const RegRef *device;
    void *parm;
    uint32_t notRef, returnPermission;
} RDAdminMessage;

extern void AMPGetMessageType(void *contents, uint32_t *type);
extern OSStatus CreatePort(uint32_t options, uint32_t *port);
extern OSStatus DeletePort(uint32_t port);
extern OSStatus CreateObject(uint32_t port, void *refcon, uint32_t options, uint32_t *object);
extern OSStatus CreateKernelQueue(uint32_t options, uint32_t *queue);
extern OSStatus WaitOnKernelQueue(uint32_t queue, void **p1, void **p2, void **p3, int32_t timeOut);
extern OSStatus ReceiveMessageAsync(uint32_t port, uint32_t types, RDControlBlock *mcb, void *buffer,
                                    uint32_t size, uint32_t options, const RDNotification *notification,
                                    uint32_t *id);
extern OSStatus ReplyToMessage(uint32_t message, OSStatus status, const void *reply, uint32_t replySize);
extern OSStatus CreateTask(uint32_t name, uint32_t process, const void *entry, void *parameter, void *stack,
                           uint32_t stackSize, void *note, uint32_t options, uint32_t *task);
extern uint32_t CurrentKernelProcessID(void);
extern OSStatus RegCreateEntry(uint32_t txn, const RegRef *parent, const char *path, uint32_t flags, RegRef *made);
extern OSStatus RegCreateProperty(uint32_t txn, const RegRef *entry, const char *name, const void *value,
                                  uint32_t size, uint32_t flags, void *outId);
extern OSStatus RegistryEntryIDInit(RegRef *id);
extern OSStatus RegistryEntryIDDispose(RegRef *id);
extern OSStatus RegistryCStrEntryLookup(const RegRef *from, const char *path, RegRef *found);
extern OSStatus RegistryCStrEntryCreate(const RegRef *parent, const char *path, RegRef *made);
extern OSStatus RegistryEntryDelete(const RegRef *id);
extern OSStatus RegistryPropertyCreate(const RegRef *id, const char *name, const void *value, uint32_t size);
extern OSStatus DevNRegisterInterestIn(uint32_t family, uint32_t count, const uint32_t *events,
                                       uint32_t adminObject, uint32_t *registration, void *parm);
extern uint32_t DevNNotifyEvents(uint32_t whatHappened, RegRef *device, uint32_t adminObject, uint32_t *ref,
                                 void *parm);
extern uint32_t DFMReportInitStatus(uint32_t category, uint32_t status);

#define RD_FOURCC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))
#define RD_FAMILY RD_FOURCC('r', 'd', 's', 'k')
#define RD_FOREVER 0x7FFFFFFF
#define RD_TREE "Devices:device-tree"
#define RD_PATH "Devices:device-tree:" RD_NODE_NAME
#define RD_NR_PROPERTY_EXISTS (-2553)
#define RD_ADMIN_MESSAGE 0x08000000u /* kernel message type of every admin message */
#define RD_TASK_OPTIONS 0x6007u      /* as PowerServer's task */

enum { kDevNAdded = 0, kDevNRemoved = 1 };
#define RD_SOFT_REMOVE (0x80000000u | kDevNRemoved) /* kDevNSoftRequestMask: "may it be removed?" */
enum { kRDEventAdmin = 1, kRDEventRequest = 2, kRDEventOther = 3 };

typedef struct {
    RDControlBlock mcb;
    uint32_t event, types, id;
    void *buffer;
    uint32_t size;
} RDReceiver;

static struct {
    uint32_t port, queue;
    RDReceiver admin, request, other;
    RDRequest requestBuffer;
} g;

/* TheFamilyDescription: signature, version 0, low-level family, 'rdsk' 1.0.0, load option 4 (at start), name. */
const uint32_t TheFamilyDescription[29] = {
    RD_FOURCC('f', 'd', 'e', 's'), 0, 1, RD_FAMILY, 0x01000000u, 0, 4,
    RD_FOURCC(13, 'R', 'A', 'M'), RD_FOURCC('D', 'i', 's', 'k'), RD_FOURCC('S', 'e', 'r', 'v'),
    RD_FOURCC('e', 'r', 0, 0)
};

static OSStatus rd_find(RegRef *node)
{
    (void)RegistryEntryIDInit(node);
    return RegistryCStrEntryLookup(NULL, RD_PATH, node);
}

static OSStatus rd_new_property(const RegRef *node, const char *name, uint32_t value)
{
    return RegistryPropertyCreate(node, name, &value, sizeof value);
}

/* The library has held the size against this computer's memory; here only the outer limit is left. */
static OSStatus rd_create(uint32_t sizeMB, uint32_t stamp)
{
    RegRef tree, node, found;
    uint32_t ref = 0;
    OSStatus err;

    if (sizeMB < 1u || sizeMB > RD_MAX_MB)
        return kRDParamErr;
    if (rd_find(&found) == 0) {
        (void)RegistryEntryIDDispose(&found);
        return kRDExists;
    }
    (void)RegistryEntryIDInit(&tree);
    err = RegistryCStrEntryLookup(NULL, RD_TREE, &tree);
    if (err != 0)
        return err;
    (void)RegistryEntryIDInit(&node);
    err = RegistryCStrEntryCreate(&tree, RD_NODE_NAME, &node);
    (void)RegistryEntryIDDispose(&tree);
    if (err != 0)
        return err;
    /* A new entry has "name" already in D11E4's Name Registry; an older one gets it here. */
    err = RegistryPropertyCreate(&node, "name", RD_NODE_NAME, sizeof RD_NODE_NAME);
    if (err == RD_NR_PROPERTY_EXISTS)
        err = 0;
    if (err == 0)
        err = rd_new_property(&node, RD_PROP_MB, sizeMB);
    if (err == 0)
        err = rd_new_property(&node, RD_PROP_STAMP, stamp);
    if (err != 0) {
        (void)RegistryEntryDelete(&node);
        return err;
    }
    (void)DevNNotifyEvents(kDevNAdded, &node, 0u, &ref, NULL);
    (void)RegistryEntryIDDispose(&node);
    return 0;
}

/*
 * The library has looked through the mounted volumes; that look goes by the creation date, which an erased
 * volume no longer has. So Block Storage is asked first: its expert refuses while the node's Store has a client,
 * which a mounted volume's File Manager connection is, whatever the volume is called. Anything but 0 refuses.
 * The store's memory is the plug-in's and goes with the removal notice, so nothing is told or removed before
 * that answer, and the node stays if the notice is not taken.
 */
static OSStatus rd_delete(void)
{
    RegRef node;
    uint32_t ref = 0;
    OSStatus err = 0;

    if (rd_find(&node) != 0)
        return kRDFileNotFound;
    if (DevNNotifyEvents(RD_SOFT_REMOVE, &node, 0u, &ref, NULL) != 0 ||
        DevNNotifyEvents(kDevNRemoved, &node, 0u, &ref, NULL) != 0)
        err = kRDBusy;
    else
        err = RegistryEntryDelete(&node);
    (void)RegistryEntryIDDispose(&node);
    return err;
}

static void rd_request_message(const RDControlBlock *mcb)
{
    OSStatus result = kRDParamErr;

    if (mcb->contents != NULL && mcb->contentsSize == sizeof(RDRequest)) {
        const RDRequest *r = (const RDRequest *)mcb->contents;
        if (r->selector == kRDSelCreate)
            result = rd_create(r->sizeMB, r->stamp);
        else if (r->selector == kRDSelDelete)
            result = rd_delete();
    }
    (void)ReplyToMessage(mcb->message, result, NULL, 0u);
}

/*
 * No plug-in of this family exists; a device notification is only answered. Any program can send to the port,
 * and this task is the server's only one, so nothing is read or written before the size is known.
 */
static void rd_admin_message(const RDControlBlock *mcb)
{
    RDAdminMessage *m = (RDAdminMessage *)mcb->contents;
    uint32_t type = 0;
    OSStatus result = kRDParamErr;

    if (m != NULL && mcb->contentsSize >= offsetof(RDAdminMessage, event)) {
        AMPGetMessageType(mcb->contents, &type);
        result = -1;
        if (type == 1) {
            if (mcb->contentsSize >= sizeof(RDAdminMessage)) {
                m->returnPermission = 0;
                result = 0;
            } else {
                result = kRDParamErr;
            }
        }
    }
    (void)ReplyToMessage(mcb->message, result, NULL, 0u);
}

static void rd_receive(RDReceiver *r)
{
    RDNotification n;

    n.eventGroup = 0;
    n.eventMask = 0;
    n.swi = 0;
    n.queue = g.queue;
    n.p1 = (void *)(uintptr_t)r->event;
    n.p2 = r;
    (void)ReceiveMessageAsync(g.port, r->types, &r->mcb, r->buffer, r->size, 0u, &n, &r->id);
}

/* One entry of the kernel queue: p1 says what arrived, p2 which record, status how it went. */
static void rd_event(uint32_t event, RDReceiver *r, OSStatus status)
{
    if (status == 0) {
        if (event == kRDEventAdmin)
            rd_admin_message(&r->mcb);
        else if (event == kRDEventRequest)
            rd_request_message(&r->mcb);
        else
            (void)ReplyToMessage(r->mcb.message, -1, NULL, 0u);
    }
    rd_receive(r);
}

static void rd_start_receiving(void)
{
    g.admin.event = kRDEventAdmin;
    g.admin.types = RD_ADMIN_MESSAGE;
    g.request.event = kRDEventRequest;
    g.request.types = kRDMessageType;
    g.request.buffer = &g.requestBuffer;
    g.request.size = sizeof g.requestBuffer;
    g.other.event = kRDEventOther;
    g.other.types = ~(RD_ADMIN_MESSAGE | (uint32_t)kRDMessageType);
    rd_receive(&g.admin);
    rd_receive(&g.request);
    rd_receive(&g.other);
}

static void rd_task(void)
{
    rd_start_receiving();
    for (;;) {
        void *event, *object, *status;
        if (WaitOnKernelQueue(g.queue, &event, &object, &status, RD_FOREVER) == 0)
            rd_event((uint32_t)(uintptr_t)event, (RDReceiver *)object, (OSStatus)(intptr_t)status);
    }
}

/* CreateTask takes a transition vector: the loader relocates this pointer to the task's. External and
 * writable, so the compiler reads it from memory instead of putting the code address in its place. */
void (*RAMDiskServerTaskEntry)(void) = rd_task;

void RAMDiskServerMain(void)
{
    static const uint32_t events[2] = { 0, 1 };
    uint32_t adminObject = 0, requestObject = 0, registration = 0, task = 0;
    RegRef node;
    OSStatus err;

    err = CreatePort(0u, &g.port);
    if (!err) err = CreateObject(g.port, (void *)(uintptr_t)RD_FOURCC('a', 'd', 'm', 'n'), 0u, &adminObject);
    if (!err) err = CreateObject(g.port, (void *)(uintptr_t)RD_FOURCC('f', 'u', 'n', 'c'), 0u, &requestObject);
    if (!err) err = CreateKernelQueue(0u, &g.queue);
    if (!err) err = RegCreateEntry(0u, NULL, RD_SERVER_NODE, 0u, &node);
    if (!err) err = RegCreateProperty(0u, &node, RD_SERVER_PROPERTY, &requestObject, 4u, 0u, NULL);
    if (!err) err = RegCreateProperty(0u, &node, "name", RD_SERVER_NODE, (uint32_t)sizeof RD_SERVER_NODE - 1u,
                                      0u, NULL);
    if (!err) err = DevNRegisterInterestIn(RD_FAMILY, 2u, events, adminObject, &registration, NULL);
    if (!err) err = CreateTask(RD_FAMILY, CurrentKernelProcessID(),
                               (const void *)(uintptr_t)RAMDiskServerTaskEntry, NULL, NULL, 20000u, NULL,
                               RD_TASK_OPTIONS, &task);
    if (err && g.port != 0u)
        (void)DeletePort(g.port);
    (void)DFMReportInitStatus(RD_FAMILY, err ? 1u : 0u);
}
