#include "b2s_drivers.h"
#include <stdio.h>
#include <string.h>
#if defined(__linux__)
#include <sys/mman.h>
#endif

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "CHECK FAILED (%s:%d): %s\n", __FILE__, __LINE__, #cond); \
            return 1;                                                        \
        }                                                                    \
    } while (0)

/* Simulated DingusPPC OhciUsb BAR0 (0x81800000) hardware model for host MMIO testing */
static uint32_t gFakePort1 = B2S_OHCI_RH_PS_CCS | B2S_OHCI_RH_PS_PPS | (1u << 16);
static uint32_t gFakeLba = 0u;
static uint8_t  gFakeDisk[4u][512u];

static uint32_t fake_ohci_rd_le(uint32_t base, uint32_t offset) {
    (void)base;
    switch (offset) {
    case B2S_OHCI_REG_REVISION:    return 0x00000010u;
    case B2S_OHCI_REG_RH_DESC_A:   return 0x01000002u;
    case B2S_OHCI_REG_RH_PORT1:    return gFakePort1;
    case B2S_OHCI_MSC_REG_LBA:     return gFakeLba;
    case B2S_OHCI_MSC_REG_SECTORS: return 4u;
    case B2S_OHCI_MSC_REG_STATUS:  return 3u; /* ready + host-backed */
    default:                       return 0u;
    }
}

static void fake_ohci_wr_le(uint32_t base, uint32_t offset, uint32_t val) {
    (void)base;
    if (offset == B2S_OHCI_REG_RH_PORT1 && (val & B2S_OHCI_RH_PS_PRS) != 0u) {
        gFakePort1 |= (B2S_OHCI_RH_PS_PES | B2S_OHCI_RH_PS_PRSC);
    } else if (offset == B2S_OHCI_MSC_REG_LBA && val < 4u) {
        gFakeLba = val;
    }
}

static uint32_t fake_ohci_rd_be(uint32_t base, uint32_t offset) {
    (void)base;
    if (offset >= B2S_OHCI_MSC_DATA_WINDOW && offset < (B2S_OHCI_MSC_DATA_WINDOW + 512u)) {
        uint32_t so = offset - B2S_OHCI_MSC_DATA_WINDOW;
        return ((uint32_t)gFakeDisk[gFakeLba][so + 0u] << 24) |
               ((uint32_t)gFakeDisk[gFakeLba][so + 1u] << 16) |
               ((uint32_t)gFakeDisk[gFakeLba][so + 2u] << 8)  |
               ((uint32_t)gFakeDisk[gFakeLba][so + 3u]);
    }
    return 0u;
}

static void fake_ohci_wr_be(uint32_t base, uint32_t offset, uint32_t val) {
    (void)base;
    if (offset >= B2S_OHCI_MSC_DATA_WINDOW && offset < (B2S_OHCI_MSC_DATA_WINDOW + 512u)) {
        uint32_t so = offset - B2S_OHCI_MSC_DATA_WINDOW;
        gFakeDisk[gFakeLba][so + 0u] = (uint8_t)((val >> 24) & 0xFFu);
        gFakeDisk[gFakeLba][so + 1u] = (uint8_t)((val >> 16) & 0xFFu);
        gFakeDisk[gFakeLba][so + 2u] = (uint8_t)((val >> 8) & 0xFFu);
        gFakeDisk[gFakeLba][so + 3u] = (uint8_t)(val & 0xFFu);
    }
}

int main(void) {
    /* 0. Uninitialized guards */
    CHECK(B2S_GetDriverCapsMask() == 0u);
    CHECK(B2S_EthernetMACE_SetMode(kB2SMaceLoopback) == kB2SNotReadyErr);
    CHECK(B2S_USB_ResetPort(0u) == kB2SNotReadyErr);
    CHECK(B2S_FlashBlock_EraseBlock(0u) == kB2SNotReadyErr);

    /* 1. MACE Ethernet (/bandit/gc/mace@11000) */
    const uint8_t mac[6] = {0x00u, 0x05u, 0x02u, 0xB2u, 0x53u, 0x01u};
    CHECK(B2S_EthernetMACE_Init(0u, mac) == kB2SParamErr);
    CHECK(B2S_EthernetMACE_Init(0xF3011000u, mac) == kB2SNoErr);
    CHECK(B2S_GetDriverCapsMask() == kB2SCapMaceEthernet);
    CHECK(B2S_EthernetMACE_SetMode(kB2SMaceLoopback) == kB2SNoErr);

    uint8_t tx_frame[64];
    memset(tx_frame, 0xA5, sizeof(tx_frame));
    memcpy(tx_frame, mac, 6u);
    memcpy(tx_frame + 6u, mac, 6u);
    tx_frame[12] = 0x08u;
    tx_frame[13] = 0x00u;

    CHECK(B2S_EthernetMACE_TxPacket(tx_frame, 32u) == kB2SParamErr);
    CHECK(B2S_EthernetMACE_TxPacket(tx_frame, sizeof(tx_frame)) == kB2SNoErr);

    uint8_t foreign_frame[64];
    memcpy(foreign_frame, tx_frame, sizeof(foreign_frame));
    foreign_frame[0] = 0x02u;
    foreign_frame[5] = 0x99u;
    CHECK(B2S_EthernetMACE_TxPacket(foreign_frame, sizeof(foreign_frame)) == kB2SNoErr);

    uint8_t rx_frame[128];
    uint16_t rx_len = 0u;
    CHECK(B2S_EthernetMACE_RxPoll(rx_frame, sizeof(rx_frame), &rx_len) == kB2SNoErr);
    CHECK(rx_len == sizeof(tx_frame));
    CHECK(memcmp(rx_frame, tx_frame, sizeof(tx_frame)) == 0);

    CHECK(B2S_EthernetMACE_RxPoll(rx_frame, sizeof(rx_frame), &rx_len) == kB2SNoErr);
    CHECK(rx_len == 0u);

    B2SMaceStats mstats;
    CHECK(B2S_EthernetMACE_GetStats(&mstats) == kB2SNoErr);
    CHECK(mstats.tx_packets == 2u && mstats.rx_packets == 1u && mstats.rx_dropped == 1u);

    /* Finding 4 (A1-07): outside loopback there is no transmit path, so Tx must not claim success or count. */
    CHECK(B2S_EthernetMACE_SetMode(0u) == kB2SNoErr);
    CHECK(B2S_EthernetMACE_TxPacket(tx_frame, sizeof(tx_frame)) == kB2SNotReadyErr);
    CHECK(B2S_EthernetMACE_GetStats(&mstats) == kB2SNoErr);
    CHECK(mstats.tx_packets == 2u && mstats.tx_bytes == 2u * sizeof(tx_frame));
    CHECK(B2S_EthernetMACE_SetMode(kB2SMaceLoopback) == kB2SNoErr);
    /* Finding 7 (S8): odd length and unaligned frame buffers take the byte fallback and still round-trip. */
    {
        uint8_t odd_src[kB2SMaceMinFrameLen + 8u];
        uint8_t odd_dst[kB2SMaceMinFrameLen + 8u];
        uint16_t odd_len = 0u;
        for (uint32_t i = 0u; i < sizeof(odd_src); ++i) {
            odd_src[i] = (uint8_t)(0x40u + i);
        }
        odd_src[1] = 0x01u;                          /* multicast bit: accepted in loopback */
        CHECK(B2S_EthernetMACE_TxPacket(odd_src + 1, 61u) == kB2SNoErr);
        CHECK(B2S_EthernetMACE_RxPoll(odd_dst + 3, 61u, &odd_len) == kB2SNoErr);
        CHECK(odd_len == 61u && memcmp(odd_dst + 3, odd_src + 1, 61u) == 0);
    }

    /* 2. USB 1.0–3.1 Host Controller Bridge (xHCI 0x0C0330) */
    CHECK(B2S_USB_InitHost(kB2SUsbClassxHCI, 0x80800000u, 4u) == kB2SNoErr);
    CHECK(B2S_USB_AttachDevice(1u, 0x0310u) == kB2SNoErr);
    CHECK(B2S_USB_ResetPort(1u) == kB2SNoErr);

    B2SUsbPortStatus pstatus;
    CHECK(B2S_USB_GetPortStatus(1u, &pstatus) == kB2SNoErr);
    CHECK(pstatus.connected == 1u && pstatus.enabled == 1u && pstatus.speed_bcd == 0x0310u);

    B2SUsbSetupPacket set_addr = {0x00u, kB2SUsbReqSetAddress, 5u, 0u, 0u};
    uint16_t xfer_len = 0u;
    CHECK(B2S_USB_SubmitControlTransfer(1u, &set_addr, NULL, &xfer_len) == kB2SNoErr);

    B2SUsbSetupPacket get_desc = {0x80u, kB2SUsbReqGetDescriptor, 0x0100u, 0u, 18u};
    uint8_t dev_desc[18];
    xfer_len = sizeof(dev_desc);
    CHECK(B2S_USB_SubmitControlTransfer(1u, &get_desc, dev_desc, &xfer_len) == kB2SNoErr);
    CHECK(xfer_len == 18u && dev_desc[2] == 0x10u && dev_desc[3] == 0x03u);

    B2SUsbSetupPacket set_cfg = {0x00u, kB2SUsbReqSetConfiguration, 1u, 0u, 0u};
    CHECK(B2S_USB_SubmitControlTransfer(1u, &set_cfg, NULL, NULL) == kB2SNoErr);

    /* 3. Flash Storage Block Driver (SmartMedia FTL) */
    CHECK(B2S_FlashBlock_Init(kB2SFlashMediaSmartMedia, 512u) == kB2SNoErr);
    uint8_t sec_wr[kB2SFlashSectorSize];
    uint8_t sec_rd[kB2SFlashSectorSize];
    for (uint32_t i = 0u; i < kB2SFlashSectorSize; ++i) {
        sec_wr[i] = (uint8_t)(i ^ 0x5Au);
    }
    CHECK(B2S_FlashBlock_WriteSectors(3u, 1u, sec_wr) == kB2SNoErr);
    CHECK(B2S_FlashBlock_ReadSectors(3u, 1u, sec_rd) == kB2SNoErr);
    CHECK(memcmp(sec_wr, sec_rd, kB2SFlashSectorSize) == 0);

    CHECK(B2S_FlashBlock_EraseBlock(0u) == kB2SNoErr);
    CHECK(B2S_FlashBlock_ReadSectors(3u, 1u, sec_rd) == kB2SNoErr);
    CHECK(sec_rd[0] == 0xFFu && sec_rd[511] == 0xFFu);

    CHECK(B2S_FlashBlock_MarkBadBlock(1u) == kB2SNoErr);
    CHECK(B2S_FlashBlock_ReadSectors(8u, 1u, sec_rd) == kB2SIOErr);

    /* Finding 7 (S8): word-loop fast path, byte fallback, and the 0xFF fill. A fresh Init fills the whole
     * backing store with 0xFF; an unaligned buffer (offset 1) must round-trip byte for byte. */
    CHECK(B2S_FlashBlock_Init(kB2SFlashMediaSmartMedia, 512u) == kB2SNoErr);
    {
        static uint32_t wbuf[kB2SFlashSectorSize / 4u + 2u];
        static uint32_t rbuf[kB2SFlashSectorSize / 4u + 2u];
        uint8_t *wp = (uint8_t *)wbuf + 1;
        uint8_t *rp = (uint8_t *)rbuf + 1;
        for (uint32_t i = 0u; i < kB2SFlashSectorSize; ++i) {
            wp[i] = (uint8_t)(i * 7u + 1u);
        }
        CHECK(B2S_FlashBlock_ReadSectors(0u, 1u, rp) == kB2SNoErr);
        for (uint32_t i = 0u; i < kB2SFlashSectorSize; ++i) {
            CHECK(rp[i] == 0xFFu);
        }
        CHECK(B2S_FlashBlock_WriteSectors(5u, 1u, wp) == kB2SNoErr);           /* unaligned source */
        CHECK(B2S_FlashBlock_ReadSectors(5u, 1u, rp) == kB2SNoErr);            /* unaligned destination */
        CHECK(memcmp(wp, rp, kB2SFlashSectorSize) == 0);
        CHECK(B2S_FlashBlock_WriteSectors(6u, 1u, (uint8_t *)wbuf) == kB2SNoErr);  /* aligned source */
        CHECK(B2S_FlashBlock_ReadSectors(6u, 1u, (uint8_t *)rbuf) == kB2SNoErr);   /* aligned destination */
        CHECK(memcmp(wbuf, rbuf, kB2SFlashSectorSize) == 0);
        CHECK(B2S_FlashBlock_EraseBlock(0u) == kB2SNoErr);
        CHECK(B2S_FlashBlock_ReadSectors(5u, 1u, rp) == kB2SNoErr);
        for (uint32_t i = 0u; i < kB2SFlashSectorSize; ++i) {
            CHECK(rp[i] == 0xFFu);
        }
    }
    CHECK(B2S_FlashBlock_Init(kB2SFlashMediaSmartMedia, 512u) == kB2SNoErr);  /* leave state as before */

    /* 4. Live OHCI BAR0 MMIO Hardware Binding (DingusPPC OhciUsb 0x81800000) */
    memset(gFakeDisk, 0, sizeof(gFakeDisk));
    memcpy(gFakeDisk[0], "ER\x02\x00", 4u);
    memcpy(gFakeDisk[2], "OHCI-MMIO-BINDING-OK", 20u);

    B2SMmioOps fakeOps = {fake_ohci_rd_le, fake_ohci_wr_le, fake_ohci_rd_be, fake_ohci_wr_be};
    CHECK(B2S_USB_BindMmioOps(&fakeOps) == kB2SNoErr);

    uint32_t rev = 0u, ports = 0u, msc_secs = 0u;
    CHECK(B2S_USB_ProbeOhciHardware(0x81800000u, &rev, &ports, &msc_secs) == kB2SNoErr);
    CHECK(rev == 0x10u && ports == 2u && msc_secs == 4u);
    CHECK((B2S_GetDriverCapsMask() & kB2SCapOhciMmioLive) != 0u);
    CHECK(B2S_USB_GetPortStatus(0u, &pstatus) == kB2SNoErr);
    CHECK(pstatus.connected == 1u && pstatus.enabled == 1u);

    /* Verify FlashBlock R/W routes directly through OHCI BAR0 MMIO window */
    CHECK(B2S_FlashBlock_ReadSectors(2u, 1u, sec_rd) == kB2SNoErr);
    CHECK(memcmp(sec_rd, "OHCI-MMIO-BINDING-OK", 20u) == 0);

    memset(sec_wr, 0, sizeof(sec_wr));
    memcpy(sec_wr, "COPLAND-MMIO-WRITE!", 19u);
    CHECK(B2S_FlashBlock_WriteSectors(3u, 1u, sec_wr) == kB2SNoErr);
    CHECK(memcmp(gFakeDisk[3], "COPLAND-MMIO-WRITE!", 19u) == 0);

    CHECK(B2S_USB_BindMmioOps(NULL) == kB2SNoErr);

#if defined(__linux__) && defined(MAP_32BIT)
    /* Finding 8 (S8): the default (unbound) little-endian MMIO path on a host page below 4 GB. The portable
     * byte swap runs here; PowerPC builds use lwbrx/stwbrx instead, which this host test cannot execute.
     * Host default read32_le = swap of a native load, so a word stored natively as 0x10000000 reads 0x10. */
    {
        volatile uint32_t *page = (volatile uint32_t *)mmap(NULL, 4096, PROT_READ | PROT_WRITE,
                                                            MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
        if (page != (volatile uint32_t *)MAP_FAILED) {
            page[B2S_OHCI_REG_REVISION / 4u] = 0x10000000u;
            page[B2S_OHCI_REG_RH_DESC_A / 4u] = 0x02000000u;
            page[B2S_OHCI_MSC_REG_SECTORS / 4u] = 0x08000000u;
            page[B2S_OHCI_MSC_REG_STATUS / 4u] = 0x01000000u;
            uint32_t rev2 = 0u, ports2 = 0u, secs2 = 0u;
            CHECK(B2S_USB_ProbeOhciHardware((uint32_t)(uintptr_t)page, &rev2, &ports2, &secs2) == kB2SNoErr);
            CHECK(rev2 == 0x10u && ports2 == 2u && secs2 == 8u);
            munmap((void *)page, 4096);
        }
    }
#endif

    printf("[HOST UNIT TEST PASS] B2S_Drivers (incl. OHCI BAR0 MMIO): caps=0x%x rev=0x%x sectors=%u\n",
           B2S_GetDriverCapsMask(), rev, msc_secs);
    return 0;
}
