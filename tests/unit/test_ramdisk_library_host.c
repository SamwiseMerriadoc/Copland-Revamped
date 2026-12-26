/*
 * Host test of the library "RAMDisk" (source/copland/system/ramdisk_library.c) and of the server
 * "RAMDiskServer" (ramdisk_server.c, compiled beside this file), against a made-up Name Registry, File Manager
 * and kernel. SendMessageSync runs the server's own task for one message.
 *
 * The made-up DevNNotifyEvents counts a call from outside the server: on a machine a program that makes one
 * ends in a task exception (pm7500, 2026-12-24). Also: the manifests of the plug-ins that hold resident memory
 * name "Pools" (DriverSupport's routine of that name writes through the pointer of a failed request).
 */
#define _CRT_SECURE_NO_WARNINGS
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../../source/copland/system/ramdisk_library.c"

extern void RAMDiskServerMain(void);

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

/* the Name Registry: the RAM disk's node and the server's */
static int gNode, gAdded, gRemoved, gDeletedNode, gOutsideNotify, gInServer;
static struct { char name[32]; uint32_t value; int set; } gProps[8];
static int gServerNode;
static uint32_t gCallMe;
static int32_t gRam = 32 << 20;
static uint32_t gNow = 0xB0000000u, gVolumeDates[4] = { 0xA0000000u, 0, 0, 0 };
static int gVolumes = 1;
static int gVolumeError;          /* PBHGetVInfoSync's result for every index, if not 0 */
static uint32_t gSoftAnswer;      /* Block Storage's answer to "may it be removed?": 0 granted, 2 denied */
static uint32_t gRemoveStatus;    /* result of the removal notice */
static OSStatus gDeleteStatus;    /* result of RegistryEntryDelete */
static int gAsked;

static int prop(const char *name)
{
    int i;
    for (i = 0; i < 8; i++)
        if (gProps[i].set && strcmp(gProps[i].name, name) == 0)
            return i;
    return -1;
}
OSStatus RegistryEntryIDInit(RegEntryID *id) { memset(id, 0, sizeof *id); return 0; }
OSStatus RegistryEntryIDDispose(RegEntryID *id) { (void)id; return 0; }
OSStatus RegistryCStrEntryLookup(const RegEntryID *from, const char *path, RegEntryID *found)
{
    (void)from;
    if (strcmp(path, "Devices:device-tree") == 0)
        return 0;
    if (strcmp(path, "RAMDiskServer") == 0) {
        found->contents[0] = 9;
        return gServerNode ? 0 : -2540;
    }
    found->contents[0] = 1;
    return gNode ? 0 : -2540;
}
OSStatus RegistryCStrEntryCreate(const RegEntryID *parent, const char *path, RegEntryID *made)
{
    CHECK(parent != NULL && strcmp(path, "BSRAMDisk") == 0 && gInServer);
    made->contents[0] = 2;
    gNode = 1;
    return 0;
}
OSStatus RegistryEntryDelete(const RegEntryID *id)
{
    (void)id;
    if (gDeleteStatus != 0)
        return gDeleteStatus;
    gNode = 0;
    gDeletedNode++;
    memset(gProps, 0, sizeof gProps);
    return 0;
}
OSStatus RegistryPropertyCreate(const RegEntryID *id, const char *name, const void *value, uint32_t size)
{
    int i;
    (void)id;
    if (strcmp(name, "name") == 0)
        return -2553;
    CHECK(size == 4u);
    if (prop(name) >= 0)
        return -2553;
    for (i = 0; i < 8 && gProps[i].set; i++)
        ;
    snprintf(gProps[i].name, sizeof gProps[i].name, "%s", name);
    memcpy(&gProps[i].value, value, 4);
    gProps[i].set = 1;
    return 0;
}
OSStatus RegistryPropertyGet(const RegEntryID *id, const char *name, void *value, uint32_t *size)
{
    int i = prop(name);
    if (id->contents[0] == 9) {
        if (strcmp(name, "call-me") != 0)
            return -2541;
        memcpy(value, &gCallMe, 4);
        *size = 4;
        return 0;
    }
    if (i < 0)
        return -2541;
    memcpy(value, &gProps[i].value, 4);
    *size = 4;
    return 0;
}
OSStatus RegCreateEntry(uint32_t txn, const RegEntryID *parent, const char *path, uint32_t flags, RegEntryID *made)
{
    CHECK(txn == 0u && parent == NULL && flags == 0u && strcmp(path, "RAMDiskServer") == 0);
    made->contents[0] = 9;
    gServerNode = 1;
    return 0;
}
OSStatus RegCreateProperty(uint32_t txn, const RegEntryID *entry, const char *name, const void *value,
                           uint32_t size, uint32_t flags, void *out)
{
    (void)txn; (void)entry; (void)flags; (void)out;
    if (strcmp(name, "call-me") == 0) {
        CHECK(size == 4u);
        memcpy(&gCallMe, value, 4);
    }
    return 0;
}
uint32_t DevNNotifyEvents(uint32_t what, RegEntryID *dev, uint32_t admin, uint32_t *ref, void *parm)
{
    (void)dev; (void)admin; (void)ref; (void)parm;
    if (!gInServer)
        gOutsideNotify++;
    if (what == 0)
        gAdded++;
    else if (what == 0x80000001u) {
        gAsked++;
        return gSoftAnswer;
    } else if (what == 1) {
        CHECK(gAsked > 0); /* never without asking first */
        if (gRemoveStatus != 0)
            return gRemoveStatus;
        gRemoved++;
    }
    return 0;
}
int16_t Gestalt(uint32_t sel, int32_t *r) { CHECK(sel == 0x72616D20u); *r = gRam; return 0; }
void GetDateTime(uint32_t *s) { *s = gNow; }
int16_t PBHGetVInfoSync(void *block)
{
    uint8_t *b = (uint8_t *)block;
    int index = (b[28] << 8) | b[29];
    if (gVolumeError != 0)
        return (int16_t)gVolumeError;
    if (index < 1 || index > gVolumes)
        return -35;
    b[30] = (uint8_t)(gVolumeDates[index - 1] >> 24);
    b[31] = (uint8_t)(gVolumeDates[index - 1] >> 16);
    b[32] = (uint8_t)(gVolumeDates[index - 1] >> 8);
    b[33] = (uint8_t)gVolumeDates[index - 1];
    return 0;
}

/* ---- the kernel, as much as the server uses ---------------------------------------------------------- */
typedef struct { uint32_t eventGroup, eventMask, swi, queue; void *p1, *p2; } Notify;
typedef struct {
    uint32_t message, addressSpace, sendingKernelProcess, sendingTask;
    void *refcon;
    uint32_t options, theType;
    void *contents;
    uint32_t contentsSize;
    void *replyBuffer;
    uint32_t replyBufferSize;
    OSStatus currentStatus;
    uint32_t reserved[4];
} Mcb;

static void (*gTask)(void);
static Mcb *gRequestMcb;
static Notify gRequestNotify;
static const void *gRequest;
static uint32_t gRequestSize;
static OSStatus gReply;
static int gReplies, gDelivered, gInitStatus = -1;
static jmp_buf gBack;
static Mcb *gAdminMcb;
static Notify gAdminNotify;
static int gAdminNext;            /* the next message is an admin message, delivered by reference */
typedef struct {
    uint32_t adminMessageType, subMessageType, serviceCategory, event;
    const void *device;
    void *parm;
    uint32_t notRef, returnPermission;
} Admin;

OSStatus CreatePort(uint32_t o, uint32_t *port) { (void)o; *port = 11; return 0; }
OSStatus DeletePort(uint32_t port) { (void)port; return 0; }
OSStatus CreateObject(uint32_t port, void *refcon, uint32_t o, uint32_t *object)
{
    static uint32_t next = 100;
    (void)port; (void)refcon; (void)o;
    *object = next++;
    return 0;
}
OSStatus CreateKernelQueue(uint32_t o, uint32_t *q) { (void)o; *q = 12; return 0; }
OSStatus DevNRegisterInterestIn(uint32_t family, uint32_t count, const uint32_t *events, uint32_t admin,
                                uint32_t *reg, void *parm)
{
    (void)family; (void)events; (void)admin; (void)parm;
    CHECK(count == 2u);
    *reg = 13;
    return 0;
}
uint32_t CurrentKernelProcessID(void) { return 14; }
OSStatus CreateTask(uint32_t name, uint32_t process, const void *entry, void *parameter, void *stack,
                    uint32_t stackSize, void *note, uint32_t options, uint32_t *task)
{
    (void)name; (void)process; (void)parameter; (void)stack; (void)stackSize; (void)note; (void)options;
    gTask = (void (*)(void))(uintptr_t)entry;
    *task = 15;
    return 0;
}
uint32_t DFMReportInitStatus(uint32_t category, uint32_t status)
{
    (void)category;
    gInitStatus = (int)status;
    return 0;
}
void AMPGetMessageType(void *contents, uint32_t *type) { *type = *(const uint32_t *)contents; }
OSStatus ReceiveMessageAsync(uint32_t port, uint32_t types, Mcb *mcb, void *buffer, uint32_t size, uint32_t o,
                             const Notify *n, uint32_t *id)
{
    (void)port; (void)size; (void)o;
    if (types == 2u) {
        gRequestMcb = mcb;
        gRequestNotify = *n;
        mcb->contents = buffer;
    } else if (types == 0x08000000u) {
        gAdminMcb = mcb;
        gAdminNotify = *n;
    }
    *id = 16;
    return 0;
}
OSStatus WaitOnKernelQueue(uint32_t q, void **p1, void **p2, void **p3, int32_t timeOut)
{
    (void)q; (void)timeOut;
    if (gDelivered++)
        longjmp(gBack, 1);
    if (gAdminNext) {
        gAdminMcb->contents = (void *)(uintptr_t)gRequest;
        gAdminMcb->contentsSize = gRequestSize;
        gAdminMcb->message = 17;
        *p1 = gAdminNotify.p1;
        *p2 = gAdminNotify.p2;
        *p3 = NULL;
        return 0;
    }
    memcpy(gRequestMcb->contents, gRequest, gRequestSize);
    gRequestMcb->contentsSize = gRequestSize;
    gRequestMcb->message = 17;
    *p1 = gRequestNotify.p1;
    *p2 = gRequestNotify.p2;
    *p3 = NULL;
    return 0;
}
OSStatus ReplyToMessage(uint32_t message, OSStatus status, const void *reply, uint32_t size)
{
    (void)reply; (void)size;
    CHECK(message == 17u);
    gReply = status;
    gReplies++;
    return 0;
}
OSStatus SendMessageSync(uint32_t object, uint32_t type, const void *contents, uint32_t size, void *reply,
                         uint32_t *replySize, uint32_t options, int32_t timeOut)
{
    int before = gReplies;
    (void)reply; (void)replySize; (void)options; (void)timeOut;
    CHECK(object == gCallMe && type == 2u && !gInServer);
    gRequest = contents;
    gRequestSize = size;
    gDelivered = 0;
    gInServer = 1;
    if (setjmp(gBack) == 0)
        gTask();
    gInServer = 0;
    CHECK(gReplies == before + 1); /* a caller is never left waiting */
    return gReply;
}

static OSStatus admin_send(const void *contents, uint32_t size)
{
    int before = gReplies;

    gRequest = contents;
    gRequestSize = size;
    gDelivered = 0;
    gInServer = 1;
    gAdminNext = 1;
    if (setjmp(gBack) == 0)
        gTask();
    gAdminNext = 0;
    gInServer = 0;
    CHECK(gReplies == before + 1);
    return gReply;
}

static void admin(void)
{
    Admin full;
    uint32_t tiny[1] = { 1u }; /* says "type 1" and is too short to hold the rest */

    memset(&full, 0, sizeof full);
    full.adminMessageType = 1u;
    full.returnPermission = 0xFFu;
    CHECK(admin_send(&full, sizeof full) == 0 && full.returnPermission == 0u);
    CHECK(admin_send(tiny, sizeof tiny) == kRDParamErr);
    CHECK(admin_send(&full, 12u) == kRDParamErr);
    full.returnPermission = 0xFFu;
    CHECK(admin_send(&full, 16u) == kRDParamErr && full.returnPermission == 0xFFu);
    CHECK(admin_send(NULL, 0u) == kRDParamErr);
    CHECK(admin_send(NULL, sizeof full) == kRDParamErr);
}

static void delete_refusals(void)
{
    CHECK(RDCreate(4) == 0 && gNode == 1);
    gRemoved = gDeletedNode = 0;
    /* erased while mounted: another creation date, but Block Storage still counts the File Manager's client */
    gVolumes = 2;
    gVolumeDates[1] = gNow + 100u;
    gSoftAnswer = 2u;
    CHECK(RDDelete() == kRDBusy && gNode == 1 && gRemoved == 0 && gDeletedNode == 0);
    gSoftAnswer = 0u;
    gVolumes = 1;
    /* the File Manager cannot say: assume mounted */
    gVolumeError = -36;
    CHECK(RDDelete() == kRDBusy && gNode == 1 && gRemoved == 0);
    gVolumeError = 0;
    gRemoveStatus = 9u;
    CHECK(RDDelete() == kRDBusy && gNode == 1 && gDeletedNode == 0);
    gRemoveStatus = 0u;
    gDeleteStatus = -2538;
    CHECK(RDDelete() == -2538 && gNode == 1);
    gDeleteStatus = 0;
    CHECK(RDDelete() == 0 && gNode == 0);
}

/* ---- cases ----------------------------------------------------------------------------------------- */
static void library(void)
{
    RDInfo info;
    RDRequest bad = { 1u, 65u, 0u };

    memset(gProps, 0, sizeof gProps);
    gNode = gAdded = gRemoved = gDeletedNode = 0;
    /* without the server: no node, and it says so */
    CHECK(RDCreate(4) == kRDUnimp && gNode == 0 && gAdded == 0);
    RAMDiskServerMain();
    CHECK(gServerNode == 1 && gCallMe != 0 && gTask != NULL && gInitStatus == 0);
    if (gTask == NULL)
        return;
    CHECK(RDGetInfo(&info) == 0 && info.maxMB == 8 && !info.present);
    CHECK(RDCreate(0) == kRDParamErr && RDCreate(9) == kRDParamErr && gNode == 0 && gAdded == 0);
    CHECK(RDDelete() == kRDFileNotFound);
    CHECK(RDCreate(8) == 0 && gNode == 1 && gAdded == 1);
    CHECK(RDCreate(4) == kRDExists);
    CHECK(RDGetInfo(&info) == 0 && info.present && info.sizeMB == 8 && info.state == RD_STATE_PUBLISHED);
    gVolumes = 2;
    gVolumeDates[1] = gNow; /* our volume is mounted */
    CHECK(RDDelete() == kRDBusy && gNode == 1 && gRemoved == 0);
    gVolumes = 1;
    CHECK(RDDelete() == 0 && gNode == 0 && gRemoved == 1 && gDeletedNode == 1);
    gRam = 3 << 20;
    CHECK(RDCreate(1) == kRDParamErr);
    gRam = 32 << 20;
    /* a request past the outer limit makes nothing */
    CHECK(SendMessageSync(gCallMe, 2u, &bad, sizeof bad, NULL, NULL, 0u, 0) == kRDParamErr && gNode == 0);
    CHECK(SendMessageSync(gCallMe, 2u, &bad, 4u, NULL, NULL, 0u, 0) == kRDParamErr && gNode == 0);
    admin();
    delete_refusals();
    CHECK(gOutsideNotify == 0);
}

static void manifest(const char *name)
{
    static char text[4096];
    char path[512];
    FILE *f;
    size_t n;

    snprintf(path, sizeof path, "%s/config/pef/%s", RD_SOURCE_DIR, name);
    f = fopen(path, "rb");
    CHECK(f != NULL);
    if (f == NULL)
        return;
    n = fread(text, 1, sizeof text - 1, f);
    text[n] = 0;
    fclose(f);
    CHECK(strstr(text, "\"PoolAllocateResident\": \"Pools\"") != NULL);
    CHECK(strstr(text, "\"PoolDeallocate\": \"Pools\"") != NULL);
}

int main(void)
{
    library();
    manifest("bs_ram_disk.json");
    manifest("bs_pc_substore.json");
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
