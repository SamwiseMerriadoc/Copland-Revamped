/*
 * ramdisk_library.c: the shared library "RAMDisk" (Mac OS Folder:System Libraries). Project-authored C99.
 *
 * It asks the server "RAMDiskServer" (ramdisk_server.c) to make or remove the RAM disk's device node; the
 * Block Storage plug-in "BSRAMDisk" does the rest (bs_ram_disk.c). Used by the Memory panel and by "Control
 * Panels Startup". PowerPC programs only. A program cannot announce a device itself: on the first run
 * (2026-12-24) DevNNotifyEvents called from here ended in "Non-priviledged code attempting to use resident
 * pool" and a task exception.
 */
#include <stddef.h>
#include <stdint.h>

#include "ramdisk.h"

typedef int32_t OSStatus;
typedef struct {
    uint32_t contents[4];
} RegEntryID;

/* NameRegistryLib */
extern OSStatus RegistryEntryIDInit(RegEntryID *id);
extern OSStatus RegistryEntryIDDispose(RegEntryID *id);
extern OSStatus RegistryCStrEntryLookup(const RegEntryID *from, const char *path, RegEntryID *found);
extern OSStatus RegistryPropertyGet(const RegEntryID *id, const char *name, void *value, uint32_t *size);
/* Kernel */
extern OSStatus SendMessageSync(uint32_t object, uint32_t type, const void *contents, uint32_t size, void *reply,
                                uint32_t *replySize, uint32_t options, int32_t timeOut);
/* InterfaceLib */
extern int16_t Gestalt(uint32_t selector, int32_t *response);
extern void GetDateTime(uint32_t *seconds);
extern int16_t PBHGetVInfoSync(void *block);

#define RD_PATH "Devices:device-tree:" RD_NODE_NAME
#define RD_FOREVER 0x7FFFFFFF
#define RD_NSV_ERR (-35) /* nsvErr: there is no volume of this index */

/* HParamBlockRec (volume form) with 68K alignment: ioNamePtr at 18, ioVolIndex at 28, ioVCrDate at 30. */
enum { kRDBlockBytes = 122, kRDNameAt = 18, kRDIndexAt = 28, kRDDateAt = 30 };

static void rd_put16(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)v;
}

static void rd_clear(uint8_t *p, uint32_t n)
{
    volatile uint8_t *v = p;
    uint32_t i;
    for (i = 0; i < n; i++)
        v[i] = 0;
}

static uint32_t rd_physical_max(void)
{
    int32_t ram = 0;
    return Gestalt(0x72616D20u /* 'ram ' */, &ram) == 0 && ram > 0 ? rd_max_mb((uint32_t)ram) : 0u;
}

static OSStatus rd_find(RegEntryID *node)
{
    (void)RegistryEntryIDInit(node);
    return RegistryCStrEntryLookup(NULL, RD_PATH, node);
}

static OSStatus rd_get32(const RegEntryID *node, const char *name, uint32_t *value)
{
    uint32_t size = sizeof *value;
    OSStatus err = RegistryPropertyGet(node, name, value, &size);

    if (err == 0 && size != sizeof *value)
        err = kRDParamErr;
    return err;
}

int32_t RDGetInfo(RDInfo *info)
{
    RegEntryID node;
    uint32_t mb = 0, state = 0;

    if (info == NULL)
        return kRDParamErr;
    info->maxMB = rd_physical_max();
    info->sizeMB = 0;
    info->present = 0;
    info->state = RD_STATE_PUBLISHED;
    if (rd_find(&node) != 0)
        return 0;
    info->present = 1;
    if (rd_get32(&node, RD_PROP_MB, &mb) == 0)
        info->sizeMB = mb;
    if (rd_get32(&node, RD_PROP_STATE, &state) == 0)
        info->state = (int32_t)state;
    (void)RegistryEntryIDDispose(&node);
    return 0;
}

/* One request to the server; kRDUnimp if it is not there (the disk then has only part of the package). */
static OSStatus rd_ask(uint32_t selector, uint32_t sizeMB, uint32_t stamp)
{
    RegEntryID server;
    RDRequest request;
    uint32_t object = 0;
    OSStatus err;

    (void)RegistryEntryIDInit(&server);
    if (RegistryCStrEntryLookup(NULL, RD_SERVER_NODE, &server) != 0)
        return kRDUnimp;
    err = rd_get32(&server, RD_SERVER_PROPERTY, &object);
    (void)RegistryEntryIDDispose(&server);
    if (err != 0)
        return kRDUnimp;
    request.selector = selector;
    request.sizeMB = sizeMB;
    request.stamp = stamp;
    return SendMessageSync(object, kRDMessageType, &request, sizeof request, NULL, NULL, 0u, RD_FOREVER);
}

int32_t RDCreate(uint32_t sizeMB)
{
    RegEntryID found;
    uint32_t stamp = 0;

    if (sizeMB < 1u || sizeMB > rd_physical_max())
        return kRDParamErr;
    if (rd_find(&found) == 0) {
        (void)RegistryEntryIDDispose(&found);
        return kRDExists;
    }
    GetDateTime(&stamp);
    return rd_ask(kRDSelCreate, sizeMB, stamp);
}

/*
 * 1 if a mounted volume has this creation date (the RAM disk's own, whatever it is called now), or if the File
 * Manager cannot say. An erased volume has another date: the server's question to Block Storage is for that.
 */
static int rd_mounted(uint32_t stamp)
{
    uint8_t block[kRDBlockBytes];
    uint8_t name[64];
    int index;

    for (index = 1; index < 128; index++) {
        rd_clear(block, sizeof block);
        name[0] = 0;
        {
            uint8_t *n = name;
            volatile uint8_t *at = block + kRDNameAt;
            const uint8_t *src = (const uint8_t *)&n;
            uint32_t i;
            for (i = 0; i < sizeof n && i < 8u; i++)
                at[i] = src[i];
        }
        rd_put16(block + kRDIndexAt, (uint32_t)index);
        {
            int16_t err = PBHGetVInfoSync(block);
            if (err != 0)
                return err == RD_NSV_ERR ? 0 : 1;
        }
        if ((((uint32_t)block[kRDDateAt] << 24) | ((uint32_t)block[kRDDateAt + 1] << 16) |
             ((uint32_t)block[kRDDateAt + 2] << 8) | block[kRDDateAt + 3]) == stamp)
            return 1;
    }
    return 1; /* too many volumes to be sure */
}

int32_t RDDelete(void)
{
    RegEntryID node;
    uint32_t stamp = 0;
    int busy;

    if (rd_find(&node) != 0)
        return kRDFileNotFound;
    busy = rd_get32(&node, RD_PROP_STAMP, &stamp) != 0 || rd_mounted(stamp);
    (void)RegistryEntryIDDispose(&node);
    if (busy)
        return kRDBusy; /* "Put Away" first */
    return rd_ask(kRDSelDelete, 0u, 0u);
}
