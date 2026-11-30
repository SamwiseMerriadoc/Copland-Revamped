/*
 * test_usb_storage_os_integration.c — Emulated USB Mass Storage <-> Copland OS Integration Test
 *
 * Exercises the full Beta B2-S storage stack using ADR-0006 verified Apple CFM symbols:
 *   B2S_Drivers (USB Host Bridge + OhciUsb BAR0 MMIO + USB-MSC Flash FTL)
 *     <-> BlockStorageServer (BSStoreRecord, BSStoreRW, BSStoreFlush, DevNNotifyEvents)
 *     <-> DeviceManagerServer (CreatePort, DevNRegisterInterestIn)
 *     <-> LocalDiagnostics (Non-blocking kernel event log)
 */
#include "b2s_drivers.h"
#include "block_storage_server.h"
#include "device_manager_server.h"
#include "copland_local_diag.h"

#include <stdio.h>
#include <string.h>

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "CHECK FAILED (%s:%d): %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                        \
        }                                                                    \
    } while (0)

/* --------------------------------------------------------------------------
 * Emulated NuKernel Kernel / AdminMessagePort / DeviceNotification stubs (ADR-0006)
 * -------------------------------------------------------------------------- */
typedef struct RecordedDeviceEvent {
    FourCharCode familyID;
    uint32_t     eventCode;
    uint32_t     refCon;
} RecordedDeviceEvent;

static PortID              gNextPortID = 100U;
static FourCharCode        gRegisteredPorts[8];
static uint32_t            gRegisteredPortCount = 0U;
static RecordedDeviceEvent gDeviceEvents[32];
static uint32_t            gDeviceEventCount = 0U;

OSStatus CreatePort(FourCharCode serviceTag, PortID *outPort) {
    if (!outPort || gRegisteredPortCount >= 8U) return kParamErr;
    gRegisteredPorts[gRegisteredPortCount++] = serviceTag;
    *outPort = gNextPortID++;
    (void)LocalDiag_Log(kDiagInfo, "CreatePort");
    return noErr;
}

OSStatus ReceiveMessageSync(PortID port, void *buf, ByteCount bufLen, ByteCount *outLen) {
    (void)port; (void)buf; (void)bufLen; (void)outLen;
    return kNotFoundErr;
}

OSStatus AcceptMessage(PortID port, OSStatus status, const void *buf, ByteCount len) {
    (void)port; (void)status; (void)buf; (void)len;
    return noErr;
}

uint32_t AMPGetMessageType(const void *msgBuf, ByteCount msgLen) {
    if (!msgBuf || msgLen < 4U) return 0U;
    return ((const uint32_t *)msgBuf)[0];
}

OSStatus DevNNotifyEvents(FourCharCode familyID, uint32_t eventCode, uint32_t refCon) {
    if (gDeviceEventCount < 32U) {
        gDeviceEvents[gDeviceEventCount].familyID  = familyID;
        gDeviceEvents[gDeviceEventCount].eventCode = eventCode;
        gDeviceEvents[gDeviceEventCount].refCon    = refCon;
        gDeviceEventCount++;
    }
    (void)LocalDiag_Log(kDiagInfo, "DevNNotifyEvents");
    return noErr;
}

OSStatus DevNRegisterInterestIn(FourCharCode familyID, PortID port) {
    return DevNNotifyEvents(0x646D6772U /* 'dmgr' */, 1U, familyID ^ port);
}

/* --------------------------------------------------------------------------
 * USB-MSC <-> BlockStorageServer Mapping Plug-In adapter
 * -------------------------------------------------------------------------- */
static OSStatus UsbMscBlockIO(void *ctx, uint64_t offset, void *buf, ByteCount len, bool isWrite) {
    (void)ctx;
    uint32_t lba   = (uint32_t)(offset / kB2SFlashSectorSize);
    uint32_t count = (uint32_t)(len / kB2SFlashSectorSize);
    if (isWrite) {
        return B2S_FlashBlock_WriteSectors(lba, count, (const uint8_t *)buf);
    }
    return B2S_FlashBlock_ReadSectors(lba, count, (uint8_t *)buf);
}

static void write_be16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)((v >> 8) & 0xFFU);
    p[1] = (uint8_t)(v & 0xFFU);
}

static void write_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xFFU);
    p[1] = (uint8_t)((v >> 16) & 0xFFU);
    p[2] = (uint8_t)((v >> 8) & 0xFFU);
    p[3] = (uint8_t)(v & 0xFFU);
}

static uint16_t read_be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static uint32_t read_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  | (uint32_t)p[3];
}

int main(void) {
    /* 1. Boot LocalDiagnostics & DeviceManagerServer */
    CHECK(LocalDiag_Init() == 0);
    CHECK(DeviceManager_Init() == noErr);
    CHECK(gRegisteredPortCount == 1U);
    CHECK(gRegisteredPorts[0] == 0x646D6772U); /* 'dmgr' */

    /* Register BlockStorage ('blks') and USB Storage ('usbs') families */
    CHECK(DeviceManager_RegisterFamily(0x626C6B73U, 200U) == noErr);
    CHECK(DeviceManager_RegisterFamily(0x75736273U, 201U) == noErr);
    CHECK(gDeviceEventCount == 2U);

    /* 2. Bring up PCI xHCI USB Host Controller & hot-plug a USB 2.0 MSC flash drive */
    CHECK(B2S_USB_InitHost(kB2SUsbClassxHCI, 0x80800000U, 4U) == kB2SNoErr);
    CHECK(B2S_USB_AttachDevice(0U, 0x0200U) == kB2SNoErr);
    CHECK(B2S_USB_ResetPort(0U) == kB2SNoErr);

    /* Standard USB EP0 enumeration: SET_ADDRESS -> GET_DESCRIPTOR -> SET_CONFIGURATION */
    B2SUsbSetupPacket set_addr = {0x00U, kB2SUsbReqSetAddress, 3U, 0U, 0U};
    uint16_t io_len = 0U;
    CHECK(B2S_USB_SubmitControlTransfer(0U, &set_addr, NULL, &io_len) == kB2SNoErr);

    B2SUsbSetupPacket get_desc = {0x80U, kB2SUsbReqGetDescriptor, 0x0100U, 0U, 18U};
    uint8_t dev_desc[18];
    io_len = (uint16_t)sizeof(dev_desc);
    CHECK(B2S_USB_SubmitControlTransfer(0U, &get_desc, dev_desc, &io_len) == kB2SNoErr);
    CHECK(io_len == 18U);
    CHECK(dev_desc[8] == 0xACU && dev_desc[9] == 0x05U);
    CHECK(dev_desc[10] == 0x20U && dev_desc[11] == 0xB2U);

    B2SUsbSetupPacket set_cfg = {0x00U, kB2SUsbReqSetConfiguration, 1U, 0U, 0U};
    CHECK(B2S_USB_SubmitControlTransfer(0U, &set_cfg, NULL, NULL) == kB2SNoErr);

    B2SUsbPortStatus pstat;
    CHECK(B2S_USB_GetPortStatus(0U, &pstat) == kB2SNoErr);
    CHECK(pstat.connected == 1U && pstat.enabled == 1U);
    CHECK(pstat.device_addr == 3U && pstat.configuration == 1U);

    /* 3. Bind USB-MSC Flash Block Driver to BlockStorageServer BSStoreRecord */
    const uint32_t kTotalSectors = 16U;
    CHECK(B2S_FlashBlock_Init(kB2SFlashMediaUsbMsc, kTotalSectors) == kB2SNoErr);
    CHECK((B2S_GetDriverCapsMask() & (kB2SCapUsbHost | kB2SCapFlashBlock)) ==
          (kB2SCapUsbHost | kB2SCapFlashBlock));

    BSBlockBackingOps usbOps;
    memset(&usbOps, 0, sizeof(usbOps));
    usbOps.magic      = kBSBlockBackingMagic;
    usbOps.sectorSize = kB2SFlashSectorSize;
    usbOps.totalBytes = (uint64_t)kTotalSectors * kB2SFlashSectorSize;
    usbOps.ctx        = NULL;
    usbOps.ioFn       = UsbMscBlockIO;

    BSStoreRecord usbStore;
    memset(&usbStore, 0, sizeof(usbStore));
    usbStore.storeID       = 0x55534230U; /* 'USB0' */
    usbStore.numComponents = 1U;
    CHECK(BSSetMappingPIPrivateData(&usbStore, &usbOps) == noErr);

    uint8_t sec[kB2SFlashSectorSize];
    memset(sec, 0, sizeof(sec));
    CHECK(BSStoreRW(&usbStore, 0U, sec, sizeof(sec), false) == kMemFullErr);

    CHECK(BSMPIRequestStoreStateChange(&usbStore, 1U) == noErr);
    CHECK(BSStoreSetNumPartitions(&usbStore, 1U) == noErr);

    /* 4. Format synthetic Apple Partition Map + HFS volume through BlockStorageServer */
    memset(sec, 0, sizeof(sec));
    write_be16(sec + 0, 0x4552U);
    write_be16(sec + 2, 512U);
    write_be32(sec + 4, kTotalSectors);
    CHECK(BSStoreRW(&usbStore, 0ULL * 512ULL, sec, 512U, true) == noErr);

    memset(sec, 0, sizeof(sec));
    write_be16(sec + 0, 0x504DU);
    write_be32(sec + 4, 1U);
    write_be32(sec + 8, 2U);
    write_be32(sec + 12, 14U);
    memcpy(sec + 16, "Copland_USB", 12U);
    memcpy(sec + 48, "Apple_HFS", 10U);
    CHECK(BSStoreRW(&usbStore, 1ULL * 512ULL, sec, 512U, true) == noErr);

    memset(sec, 0, sizeof(sec));
    write_be16(sec + 0, 0x4244U);
    write_be16(sec + 18, 10U);
    write_be32(sec + 20, 512U);
    write_be16(sec + 34, 9U);
    sec[36] = 10U;
    memcpy(sec + 37, "CoplandUSB", 10U);
    CHECK(BSStoreRW(&usbStore, 4ULL * 512ULL, sec, 512U, true) == noErr);

    const char *kPayload = "COPLAND-B2S-USB-MSC-VERIFIED";
    memset(sec, 0, sizeof(sec));
    memcpy(sec, kPayload, strlen(kPayload));
    CHECK(BSStoreRW(&usbStore, 6ULL * 512ULL, sec, 512U, true) == noErr);

    CHECK(BSStoreFlush(&usbStore) == noErr);
    CHECK(gDeviceEvents[gDeviceEventCount - 1U].familyID == 0x626C6B73U);
    CHECK(gDeviceEvents[gDeviceEventCount - 1U].eventCode == 0x0100U);
    CHECK(gDeviceEvents[gDeviceEventCount - 1U].refCon == 0x55534230U);

    /* 5. Read back & verify via BSStoreRW */
    uint8_t rd[kB2SFlashSectorSize];
    CHECK(BSStoreRW(&usbStore, 0ULL * 512ULL, rd, 512U, false) == noErr);
    CHECK(read_be16(rd + 0) == 0x4552U && read_be32(rd + 4) == kTotalSectors);

    CHECK(BSStoreRW(&usbStore, 1ULL * 512ULL, rd, 512U, false) == noErr);
    CHECK(read_be16(rd + 0) == 0x504DU && read_be32(rd + 8) == 2U);
    CHECK(memcmp(rd + 48, "Apple_HFS", 9U) == 0);

    CHECK(BSStoreRW(&usbStore, 4ULL * 512ULL, rd, 512U, false) == noErr);
    CHECK(read_be16(rd + 0) == 0x4244U);
    CHECK(rd[36] == 10U && memcmp(rd + 37, "CoplandUSB", 10U) == 0);

    CHECK(BSStoreRW(&usbStore, 6ULL * 512ULL, rd, 512U, false) == noErr);
    CHECK(memcmp(rd, kPayload, strlen(kPayload)) == 0);

    CHECK(BSStoreRW(&usbStore, 128ULL, rd, 512U, false) == kParamErr);
    CHECK(BSStoreRW(&usbStore, (uint64_t)kTotalSectors * 512ULL, rd, 512U, false) == kParamErr);

    /* 6. Bad-block error propagation & erase */
    CHECK(B2S_FlashBlock_MarkBadBlock(1U) == kB2SNoErr);
    CHECK(BSStoreRW(&usbStore, 8ULL * 512ULL, rd, 512U, false) == kB2SIOErr);
    CHECK(BSStoreRW(&usbStore, 4ULL * 512ULL, rd, 512U, false) == noErr);

    CHECK(B2S_FlashBlock_EraseBlock(0U) == kB2SNoErr);
    CHECK(BSStoreRW(&usbStore, 6ULL * 512ULL, rd, 512U, false) == noErr);
    CHECK(rd[0] == 0xFFU && rd[511] == 0xFFU);

    B2SFlashWearStats wstats;
    CHECK(B2S_FlashBlock_GetWearStats(&wstats) == kB2SNoErr);
    CHECK(wstats.total_erases == 1U && wstats.bad_block_count == 1U);

    CHECK(BSMPINotifyFamilyStoreChangedState(&usbStore, 0U) == noErr);
    DeviceManager_Term();

    LocalDiagStats dstats;
    CHECK(LocalDiag_GetStats(&dstats) == 0);
    CHECK(dstats.totalLogged >= 6U);

    /* BSUInt64ModUInt32 must equal the C '%' operator (checked on the host, where libgcc exists) */
    {
        static const uint64_t ns[] = {
            0ULL, 1ULL, 511ULL, 512ULL, 513ULL, 0xFFFFFFFFULL, 0x100000000ULL, 0x100000003ULL,
            0x123456789ABCDEFULL, 0xFFFFFFFFFFFFFFFFULL, 4ULL * 1024ULL * 1024ULL * 1024ULL + 512ULL
        };
        static const uint32_t ds[] = { 1U, 2U, 3U, 512U, 2048U, 4096U, 0x7FFFFFFFU, 0x80000000U, 0xFFFFFFFFU };
        for (size_t i = 0; i < sizeof(ns) / sizeof(ns[0]); i++) {
            for (size_t j = 0; j < sizeof(ds) / sizeof(ds[0]); j++) {
                CHECK(BSUInt64ModUInt32(ns[i], ds[j]) == (uint32_t)(ns[i] % ds[j]));
            }
        }
        CHECK(BSUInt64ModUInt32(12345ULL, 0U) == 0U);
    }

    printf("[OS INTEGRATION PASS] ADR-0006 symbols + USB-MSC <-> BlockStorage('USB0') writes=%u reads=%u events=%u\n",
           wstats.write_sectors, wstats.read_sectors, gDeviceEventCount);
    return 0;
}
