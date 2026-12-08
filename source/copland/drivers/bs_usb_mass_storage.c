/*
 * bs_usb_mass_storage.c — Block Storage mapping plug-in for the B2S USB mass-storage device
 * (Mac OS Folder:Hardware Support:BSUSBMassStorage).
 *
 * Project-authored C99 (no Apple code). It follows the D11E4-era Block Storage plug-in interface
 * (assets/reference/d11e4_headers/BlockStoragePlugin.h, Universal Interfaces 3.0d4) and the way
 * D11E4's own mapping plug-ins use it (BSSCSIDisk, BSFloppyGRC: VERIFIED by decompilation,
 * 2026-12-08; listings stay in the git-ignored build/ghidra/out/):
 *
 *   - The fragment exports `BlockStorageMappingPIOps` (16-byte header, version 0x02011996, then ten
 *     TVector pointers) and `TheDriverDescription` ('pdes', service 'blok'). DFM matches the
 *     description's name against the device node's "name" property and lists the fragment in the
 *     node's "driver-ptr"; the Block Storage expert prepares it, calls DeviceExamine on a new
 *     physical Store, and attaches the plug-in with the highest confidence.
 *   - The device node is published by B2S_Drivers (the OHCI ndrv) under its OHCI device entry once
 *     the probe finds a USB-MSC medium: name "BSUSBMassStorage" plus the properties read below, then
 *     DevNNotifyEvents(kDevNAdded) exactly as D11E4's SCSIServer publishes "Target" nodes.
 *   - IO walks the block list with BSBlockListDescriptorGetExtent and moves data through the
 *     prepared memory list with MemListDescriptorDataCopyTo/FromMemory (as BSFloppyGRC does), one
 *     512-byte sector at a time through the device's sector window, and completes synchronously
 *     (kBSIOCompleted).
 *
 * The device is DingusPPC's project OHCI card (devices/common/usb/ohci.cpp): BAR0 + 0x100 selects
 * the LBA and loads that sector into the 512-byte window at BAR0 + 0x200; a write into the window
 * stores the sector back to the host image. The plug-in uses the logical BAR0 address the system
 * mapped for the card (the node's AAPL,address, as B2S_Drivers does).
 */
#include <stddef.h>
#include <stdint.h>

#include "block_storage_server_d11e4.h"

typedef int32_t OSStatus;

/* Block Storage plug-in constants (BlockStoragePlugin.h). */
enum {
    kBSRead  = 0,
    kBSWrite = 1
};
enum {
    kBSMPIDeviceNotSupported   = 0,
    kBSMPIDeviceModelRecognized = 3
};
enum {
    kBSPlugInInterfaceVersion = 0x02011996u
};
enum {
    kBSIOCompleted  = 1,
    kBSIOFailed     = 3,
    kBSIONotStarted = 4
};

/* Device window (DingusPPC ohci.cpp; same constants as b2s_drivers.h). */
#define kUSBMSCRegLBA      0x100u
#define kUSBMSCRegSectors  0x104u
#define kUSBMSCRegStatus   0x108u
#define kUSBMSCDataWindow  0x200u
#define kUSBMSCSectorSize  512u

/* Node properties written by B2S_Drivers (b2s_drivers.c, b2s_publish_msc_node). */
#define kUSBMSCPropBase    "B2S,msc-base"     /* uint32: logical BAR0 address */
#define kUSBMSCPropBlocks  "B2S,msc-blocks"   /* uint32: 512-byte sector count */

/* Result codes: D11E4 Block Storage values (block_storage_server_d11e4.h) and paramErr. */
#define kUSBMSCParamErr    (-50)
#define kUSBMSCIOErr       (-36)

typedef struct Lock {
    uint32_t theInfo[2];
} Lock;

typedef struct USBMSCPrivate {
    Lock     lock;
    uint32_t base;      /* logical BAR0 */
    uint32_t blocks;    /* sector count */
    uint32_t buffer[kUSBMSCSectorSize / 4u];
} USBMSCPrivate;

/* ---- imports ------------------------------------------------------------------------------------ */
/* BlockStorageServer: the plug-in accessors declared in block_storage_server_d11e4.h. */
/* BlockStorage */
extern BSOSStatus BSBlockListDescriptorGetExtent(void *descriptor, uint32_t requestedLen,
                                                 BSUInt64 *startingByte, uint32_t *extentLen);
/* IOMemoryLists */
extern OSStatus MemListDescriptorDataCopyToMemory(void *srcDescriptor, void *destBuffer, uint32_t bytes);
extern OSStatus MemListDescriptorDataCopyFromMemory(const void *srcBuffer, void *destDescriptor, uint32_t bytes);
/* NameRegistryLib */
extern OSStatus RegistryPropertyGet(const BSRegEntryID *entryID, const char *propertyName,
                                    void *propertyValue, uint32_t *propertySize);
/* Pools / Synchronization */
extern void    *PoolAllocateResident(uint32_t byteSize, uint8_t clear);
extern OSStatus PoolDeallocate(void *address);
extern OSStatus CreateLock(Lock *theLock, uint32_t options);
extern OSStatus DeleteLock(Lock *theLock);
extern OSStatus BeginLockedSection(Lock *theLock);
extern OSStatus EndLockedSection(Lock *theLock);

/* ---- device access ------------------------------------------------------------------------------ */
static inline void usbmsc_barrier(void) {
#if defined(__powerpc__) || defined(__PPC__)
    __asm__ volatile ("eieio" ::: "memory");
#endif
}

static uint32_t usbmsc_swap(uint32_t v) {
    return ((v & 0xFFu) << 24) | ((v & 0xFF00u) << 8) | ((v >> 8) & 0xFF00u) | (v >> 24);
}

/* Registers are little-endian (OHCI); the data window is byte-ordered (big-endian words). */
static void usbmsc_select(const USBMSCPrivate *p, uint32_t lba) {
    volatile uint32_t *reg = (volatile uint32_t *)(uintptr_t)(p->base + kUSBMSCRegLBA);
    *reg = usbmsc_swap(lba);
    usbmsc_barrier();
}

static void usbmsc_read_sector(USBMSCPrivate *p, uint32_t lba) {
    volatile uint32_t *win = (volatile uint32_t *)(uintptr_t)(p->base + kUSBMSCDataWindow);
    usbmsc_select(p, lba);
    for (uint32_t i = 0; i < kUSBMSCSectorSize / 4u; i++) {
        p->buffer[i] = win[i];
        usbmsc_barrier();
    }
}

static void usbmsc_write_sector(USBMSCPrivate *p, uint32_t lba) {
    volatile uint32_t *win = (volatile uint32_t *)(uintptr_t)(p->base + kUSBMSCDataWindow);
    usbmsc_select(p, lba);
    for (uint32_t i = 0; i < kUSBMSCSectorSize / 4u; i++) {
        win[i] = p->buffer[i];
        usbmsc_barrier();
    }
}

static OSStatus usbmsc_node_u32(BSStore *store, const char *property, uint32_t *value) {
    BSStoreMPIComponent component;
    uint32_t size = sizeof(*value);
    OSStatus err;

    if (BSStoreGetNumComponents(store) != 1u) {
        return kBSErrBadComponent;
    }
    err = BSStoreGetComponent(store, 0u, &component);
    if (err != 0) {
        return err;
    }
    if (component.componentType != kBSComponentPhysical) {
        return kBSErrBadComponent;
    }
    err = RegistryPropertyGet(&component.sourceNode, property, value, &size);
    if (err == 0 && size != sizeof(*value)) {
        err = kUSBMSCParamErr;
    }
    return err;
}

/* ---- mapping plug-in operations ----------------------------------------------------------------- */
OSStatus USBMSCExamine(BSStore *store, uint32_t *confidence) {
    uint32_t base = 0u, blocks = 0u;

    *confidence = kBSMPIDeviceNotSupported;
    if (usbmsc_node_u32(store, kUSBMSCPropBase, &base) == 0 &&
        usbmsc_node_u32(store, kUSBMSCPropBlocks, &blocks) == 0 && base != 0u && blocks != 0u) {
        *confidence = kBSMPIDeviceModelRecognized;
    }
    return 0;
}

OSStatus USBMSCInit(BSStore *store) {
    USBMSCPrivate *p;
    uint32_t base = 0u, blocks = 0u;
    OSStatus err;

    err = usbmsc_node_u32(store, kUSBMSCPropBase, &base);
    if (err == 0) {
        err = usbmsc_node_u32(store, kUSBMSCPropBlocks, &blocks);
    }
    if (err != 0) {
        return err;
    }
    if (base == 0u || blocks == 0u) {
        return kUSBMSCParamErr;
    }
    p = (USBMSCPrivate *)PoolAllocateResident(sizeof(*p), 1u);
    if (p == NULL) {
        return kBSErrNoMemory;
    }
    err = CreateLock(&p->lock, 0u);
    if (err != 0) {
        PoolDeallocate(p);
        return err;
    }
    p->base = base;
    p->blocks = blocks;
    BSSetMappingPIPrivateData(store, p);
    return 0;
}

OSStatus USBMSCCleanup(BSStore *store) {
    USBMSCPrivate *p = (USBMSCPrivate *)BSGetMappingPIPrivateData(store);
    if (p != NULL) {
        BSSetMappingPIPrivateData(store, NULL);
        DeleteLock(&p->lock);
        PoolDeallocate(p);
    }
    return 0;
}

BSIOStatus USBMSCIO(BSStore *store, void *blocks, void *memory, void *parentRequest, uint32_t options,
                    BSErrorList **errors) {
    USBMSCPrivate *p = (USBMSCPrivate *)BSGetMappingPIPrivateData(store);
    BSUInt64 start;
    uint32_t len = 0u;
    OSStatus err = 0;
    BSOSStatus ext;

    (void)parentRequest;
    if (errors != NULL) {
        *errors = NULL;
    }
    if (p == NULL || (options != kBSRead && options != kBSWrite)) {
        return kBSIONotStarted;
    }
    BeginLockedSection(&p->lock);
    for (;;) {
        ext = BSBlockListDescriptorGetExtent(blocks, 0u, &start, &len);
        if (ext != 0) {
            break;                       /* end of the block list (D11E4: 0x14F28001) or an error */
        }
        if (start.hi != 0u || (start.lo % kUSBMSCSectorSize) != 0u || (len % kUSBMSCSectorSize) != 0u) {
            err = kUSBMSCParamErr;
            break;
        }
        uint32_t lba = start.lo / kUSBMSCSectorSize;
        uint32_t count = len / kUSBMSCSectorSize;
        if (lba >= p->blocks || count > p->blocks - lba) {
            err = kUSBMSCParamErr;
            break;
        }
        for (uint32_t i = 0; i < count && err == 0; i++) {
            if (options == kBSRead) {
                usbmsc_read_sector(p, lba + i);
                err = MemListDescriptorDataCopyFromMemory(p->buffer, memory, kUSBMSCSectorSize);
            } else {
                err = MemListDescriptorDataCopyToMemory(memory, p->buffer, kUSBMSCSectorSize);
                if (err == 0) {
                    usbmsc_write_sector(p, lba + i);
                }
            }
        }
        if (err != 0) {
            break;
        }
    }
    EndLockedSection(&p->lock);
    return err == 0 ? kBSIOCompleted : kBSIOFailed;
}

BSIOStatus USBMSCFlush(BSStore *store, void *parentRequest, BSErrorList **errors) {
    (void)store;
    (void)parentRequest;
    if (errors != NULL) {
        *errors = NULL;
    }
    return kBSIOCompleted;               /* every sector write reaches the device immediately */
}

OSStatus USBMSCAddComponent(BSStore *store, BSStoreMPIComponent *component, BSStore *storeNewInfo) {
    (void)store;
    (void)component;
    (void)storeNewInfo;
    return 0;
}

OSStatus USBMSCGotoState(BSStore *store, BSAccessibilityState state) {
    (void)store;
    (void)state;
    return 0;                            /* not ejectable; every state is the online state */
}

OSStatus USBMSCFormat(BSStore *store, uint32_t formatType) {
    (void)store;
    (void)formatType;
    return kBSErrUnimplemented;
}

OSStatus USBMSCGetInfo(BSStore *store, BSStoreMPIInfo *info) {
    static const char name[] = "USB-MSC";
    USBMSCPrivate *p = (USBMSCPrivate *)BSGetMappingPIPrivateData(store);
    uint8_t *raw = (uint8_t *)info;

    for (uint32_t i = 0; i < sizeof(*info); i++) {
        raw[i] = 0u;
    }
    info->curState = kBSStateOnline;
    if (p != NULL) {
        info->storeSize.hi = p->blocks >> 23;                    /* blocks * 512, 64-bit */
        info->storeSize.lo = p->blocks << 9;
    }
    info->readBlockSize.lo = kUSBMSCSectorSize;
    info->writeBlockSize.lo = kUSBMSCSectorSize;
    info->isWriteable = 1u;
    info->isPartitionable = 1u;          /* Apple partition map, like a SCSI disk */
    for (uint32_t i = 0; i < sizeof(name); i++) {
        info->name[i] = name[i];
    }
    return 0;
}

OSStatus USBMSCIOCompletion(BSStore *store, void *privateData, BSErrorList *returned, OSStatus status,
                            BSErrorList **newErrors) {
    (void)store;
    (void)privateData;
    (void)returned;
    if (newErrors != NULL) {
        *newErrors = NULL;
    }
    return status;                       /* IO completes synchronously; nothing is ever pending */
}

/* ---- exported data -------------------------------------------------------------------------------- */
/* Writable, like BSD11E4EntryPoints, so the function pointers stay relocations that elf2pef turns
 * into internal TVectors. */
BSStoreMappingOps BlockStorageMappingPIOps = {
    { kBSPlugInInterfaceVersion, 0u, 0u, 0u },
    (const void *)USBMSCExamine,
    (const void *)USBMSCInit,
    (const void *)USBMSCCleanup,
    (const void *)USBMSCIO,
    (const void *)USBMSCFlush,
    (const void *)USBMSCAddComponent,
    (const void *)USBMSCGotoState,
    (const void *)USBMSCFormat,
    (const void *)USBMSCGetInfo,
    (const void *)USBMSCIOCompletion
};

/* 'pdes' plug-in description, laid out as D11E4's Block Storage plug-ins lay theirs out (BSSCSIDisk
 * data +0x148, VERIFIED): signature, version 1, Str31 match name, NumVersion, runtime flags 0x24,
 * Str31 name, 32 reserved bytes, one service: 'blok', type 0, version 0. */
typedef struct BSPlugInDescription {
    uint32_t signature;
    uint32_t version;
    uint8_t  nameInfoStr[32];
    uint32_t numVersion;
    uint32_t runtimeFlags;
    uint8_t  driverName[32];
    uint32_t reserved[8];
    uint32_t nServices;
    uint32_t serviceCategory;
    uint32_t serviceType;
    uint32_t serviceVersion;
} BSPlugInDescription;
BSD_STATIC_ASSERT(sizeof(BSPlugInDescription) == 0x80, plugin_desc);

const BSPlugInDescription TheDriverDescription = {
    0x70646573u,                         /* 'pdes' */
    1u,
    "\x10" "BSUSBMassStorage",
    0x01000000u,
    0x24u,
    "\x10" "BSUSBMassStorage",
    { 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u },
    1u,
    0x626C6F6Bu,                         /* 'blok' */
    0u,
    0u
};
