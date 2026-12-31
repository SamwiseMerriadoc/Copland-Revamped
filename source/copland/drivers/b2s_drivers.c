/*
 * b2s_drivers.c — Beta B2-S ("Outer Banks") Modular I/O Driver Implementations
 * Freestanding C99 PowerPC 601/604/G3-compatible CFM PEF & host-portable drivers for:
 *   1. MACE Built-in PCI Ethernet (/bandit/gc/mace@11000) + Open Transport DLPI hook
 *   2. USB 1.0–3.1 Host Controller Bridge (OHCI/EHCI/xHCI PCI Class 0x0C03xx)
 *      + Live PowerPC MMIO binding to DingusPPC OhciUsb BAR0 (1045:C861)
 *   3. Flash Storage Block Driver (USB-MSC / CompactFlash-ATA / SmartMedia FTL)
 */
#include "b2s_drivers.h"
#include <stddef.h>

/*
 * Bulk helpers (code review S8, 2026-12-15): the PowerPC 601 moves a word per instruction, so aligned
 * buffers go through 32-bit loops and everything else (unaligned or odd lengths) falls back to bytes.
 * may_alias keeps the word accesses legal for the uint8_t sector buffers they touch. No libc imports.
 */
#if defined(__GNUC__)
typedef uint32_t __attribute__((may_alias)) b2s_word_t;
#else
typedef uint32_t b2s_word_t;
#endif

static void b2s_memfill(void *dst, uint8_t value, size_t len) {
    uint8_t *p = (uint8_t *)dst;
    if (len >= 4u && (((uintptr_t)p) & 3u) == 0u) {
        uint32_t pattern = (uint32_t)value * 0x01010101u;
        b2s_word_t *w = (b2s_word_t *)p;
        size_t words = len >> 2;
        for (size_t i = 0; i < words; ++i) {
            w[i] = pattern;
        }
        p += words << 2;
        len &= 3u;
    }
    for (size_t i = 0; i < len; ++i) {
        p[i] = value;
    }
}

static void b2s_memzero(void *dst, size_t len) {
    b2s_memfill(dst, 0u, len);
}

static void b2s_memcpy(void *dst, const void *src, size_t len) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    if (len >= 4u && ((((uintptr_t)d) | ((uintptr_t)s)) & 3u) == 0u) {
        b2s_word_t *dw = (b2s_word_t *)d;
        const b2s_word_t *sw = (const b2s_word_t *)s;
        size_t words = len >> 2;
        for (size_t i = 0; i < words; ++i) {
            dw[i] = sw[i];
        }
        d += words << 2;
        s += words << 2;
        len &= 3u;
    }
    for (size_t i = 0; i < len; ++i) {
        d[i] = s[i];
    }
}

#if !(defined(__powerpc__) || defined(__PPC__))
/* Portable byte swap for the host build; PowerPC uses lwbrx/stwbrx in the MMIO accessors below. */
static uint32_t b2s_bswap32(uint32_t v) {
    return ((v & 0x000000FFu) << 24) |
           ((v & 0x0000FF00u) << 8)  |
           ((v & 0x00FF0000u) >> 8)  |
           ((v & 0xFF000000u) >> 24);
}
#endif

static inline void b2s_io_barrier(void) {
#if defined(__powerpc__) || defined(__PPC__)
    __asm__ volatile ("eieio" ::: "memory");
#endif
}

static uint32_t b2s_default_read32_be(uint32_t base, uint32_t offset) {
    volatile uint32_t *reg = (volatile uint32_t *)(uintptr_t)(base + offset);
    uint32_t v = *reg;
    b2s_io_barrier();
    return v;
}

static void b2s_default_write32_be(uint32_t base, uint32_t offset, uint32_t value) {
    volatile uint32_t *reg = (volatile uint32_t *)(uintptr_t)(base + offset);
    *reg = value;
    b2s_io_barrier();
}

#if defined(__powerpc__) || defined(__PPC__)
/* Little-endian registers on the big-endian bus: one byte-reversed load/store (S8, no software swap). */
static uint32_t b2s_default_read32_le(uint32_t base, uint32_t offset) {
    volatile uint32_t *reg = (volatile uint32_t *)(uintptr_t)(base + offset);
    uint32_t v;
    __asm__ volatile ("lwbrx %0,0,%1" : "=r" (v) : "r" (reg), "m" (*reg));
    b2s_io_barrier();
    return v;
}

static void b2s_default_write32_le(uint32_t base, uint32_t offset, uint32_t value) {
    volatile uint32_t *reg = (volatile uint32_t *)(uintptr_t)(base + offset);
    __asm__ volatile ("stwbrx %1,0,%2" : "=m" (*reg) : "r" (value), "r" (reg));
    b2s_io_barrier();
}
#else
static uint32_t b2s_default_read32_le(uint32_t base, uint32_t offset) {
    return b2s_bswap32(b2s_default_read32_be(base, offset));
}

static void b2s_default_write32_le(uint32_t base, uint32_t offset, uint32_t value) {
    b2s_default_write32_be(base, offset, b2s_bswap32(value));
}
#endif

static B2SMmioOps gMmioOps;
static uint8_t    gMmioCustomBound = 0u;

static uint32_t b2s_mmio_rd_le(uint32_t base, uint32_t offset) {
    if (gMmioCustomBound != 0u && gMmioOps.read32_le != NULL) {
        return gMmioOps.read32_le(base, offset);
    }
    return b2s_default_read32_le(base, offset);
}

static void b2s_mmio_wr_le(uint32_t base, uint32_t offset, uint32_t val) {
    if (gMmioCustomBound != 0u && gMmioOps.write32_le != NULL) {
        gMmioOps.write32_le(base, offset, val);
        return;
    }
    b2s_default_write32_le(base, offset, val);
}

static uint32_t b2s_mmio_rd_be(uint32_t base, uint32_t offset) {
    if (gMmioCustomBound != 0u && gMmioOps.read32_be != NULL) {
        return gMmioOps.read32_be(base, offset);
    }
    return b2s_default_read32_be(base, offset);
}

static void b2s_mmio_wr_be(uint32_t base, uint32_t offset, uint32_t val) {
    if (gMmioCustomBound != 0u && gMmioOps.write32_be != NULL) {
        gMmioOps.write32_be(base, offset, val);
        return;
    }
    b2s_default_write32_be(base, offset, val);
}

/* --------------------------------------------------------------------------
 * 1. MACE Built-in PCI Ethernet (/bandit/gc/mace@11000)
 * -------------------------------------------------------------------------- */
typedef struct B2SMaceFrameSlot {
    uint16_t length;
    uint8_t  data[kB2SMaceMaxFrameLen];
} B2SMaceFrameSlot;

typedef struct B2SMaceState {
    uint32_t         mmio_base;
    uint8_t          mac_addr[6];
    uint16_t         link_flags;
    uint32_t         tx_packets;
    uint32_t         rx_packets;
    uint32_t         tx_bytes;
    uint32_t         rx_bytes;
    uint32_t         rx_dropped;
    uint32_t         rx_head;
    uint32_t         rx_tail;
    uint32_t         rx_count;
    B2SMaceFrameSlot rx_ring[kB2SMaceRingDepth];
} B2SMaceState;

static B2SMaceState gMace;

static int b2s_mace_accept_frame(const uint8_t *frame, uint16_t length) {
    if (length < 6u) {
        return 0;
    }
    if ((gMace.link_flags & kB2SMacePromisc) != 0u) {
        return 1;
    }
    if ((frame[0] & 0x01u) != 0u) {
        return 1;
    }
    for (uint32_t i = 0; i < 6u; ++i) {
        if (frame[i] != gMace.mac_addr[i]) {
            return 0;
        }
    }
    return 1;
}

OSStatus B2S_EthernetMACE_Init(uint32_t mmio_base, const uint8_t mac[6]) {
    if (mmio_base == 0u || mac == NULL) {
        return kB2SParamErr;
    }
    b2s_memzero(&gMace, sizeof(gMace));
    gMace.mmio_base = mmio_base;
    for (uint32_t i = 0; i < 6u; ++i) {
        gMace.mac_addr[i] = mac[i];
    }
    gMace.link_flags = kB2SMaceLinkReady;
    return kB2SNoErr;
}

OSStatus B2S_EthernetMACE_SetMode(uint16_t link_flags) {
    if (gMace.mmio_base == 0u) {
        return kB2SNotReadyErr;
    }
    gMace.link_flags = (uint16_t)(kB2SMaceLinkReady | (link_flags & (kB2SMaceLoopback | kB2SMacePromisc)));
    return kB2SNoErr;
}

OSStatus B2S_EthernetMACE_TxPacket(const uint8_t *frame, uint16_t length) {
    if (gMace.mmio_base == 0u || (gMace.link_flags & kB2SMaceLinkReady) == 0u) {
        return kB2SNotReadyErr;
    }
    if (frame == NULL || length < kB2SMaceMinFrameLen || length > kB2SMaceMaxFrameLen) {
        return kB2SParamErr;
    }

    if ((gMace.link_flags & kB2SMaceLoopback) == 0u) {
        /* DEVIATION: no MACE transmit path exists yet (no FIFO/DMA programming). The earlier stub counted
         * the frame and returned success without sending anything; report it as not ready instead
         * (review A1-07, finding 4). Loopback below is the only mode that really moves a frame. */
        return kB2SNotReadyErr;
    }

    gMace.tx_packets++;
    gMace.tx_bytes += length;

    if ((gMace.link_flags & kB2SMaceLoopback) != 0u) {
        if (!b2s_mace_accept_frame(frame, length)) {
            gMace.rx_dropped++;
            return kB2SNoErr;
        }
        if (gMace.rx_count >= kB2SMaceRingDepth) {
            gMace.rx_dropped++;
            return kB2SNoErr;
        }
        B2SMaceFrameSlot *slot = &gMace.rx_ring[gMace.rx_tail];
        slot->length = length;
        b2s_memcpy(slot->data, frame, length);
        gMace.rx_tail = (gMace.rx_tail + 1u) % kB2SMaceRingDepth;
        gMace.rx_count++;
    }
    return kB2SNoErr;
}

OSStatus B2S_EthernetMACE_RxPoll(uint8_t *out_frame, uint16_t max_len, uint16_t *out_len) {
    if (gMace.mmio_base == 0u) {
        return kB2SNotReadyErr;
    }
    if (out_frame == NULL || out_len == NULL || max_len == 0u) {
        return kB2SParamErr;
    }
    if (gMace.rx_count == 0u) {
        *out_len = 0u;
        return kB2SNoErr;
    }

    const B2SMaceFrameSlot *slot = &gMace.rx_ring[gMace.rx_head];
    if (slot->length > max_len) {
        return kB2SParamErr;
    }
    b2s_memcpy(out_frame, slot->data, slot->length);
    *out_len = slot->length;
    gMace.rx_head = (gMace.rx_head + 1u) % kB2SMaceRingDepth;
    gMace.rx_count--;
    gMace.rx_packets++;
    gMace.rx_bytes += *out_len;
    return kB2SNoErr;
}

OSStatus B2S_EthernetMACE_GetStats(B2SMaceStats *out_stats) {
    if (gMace.mmio_base == 0u) {
        return kB2SNotReadyErr;
    }
    if (out_stats == NULL) {
        return kB2SParamErr;
    }
    out_stats->mmio_base = gMace.mmio_base;
    b2s_memcpy(out_stats->mac_addr, gMace.mac_addr, 6u);
    out_stats->link_flags = gMace.link_flags;
    out_stats->tx_packets = gMace.tx_packets;
    out_stats->rx_packets = gMace.rx_packets;
    out_stats->tx_bytes = gMace.tx_bytes;
    out_stats->rx_bytes = gMace.rx_bytes;
    out_stats->rx_dropped = gMace.rx_dropped;
    return kB2SNoErr;
}

/* --------------------------------------------------------------------------
 * 2. USB 1.0–3.1 Host Controller Bridge & Live OHCI BAR0 MMIO Binding
 * -------------------------------------------------------------------------- */
typedef struct B2SUsbBridgeState {
    uint32_t         pci_class_prog_if;
    uint32_t         mmio_base;
    uint16_t         usb_spec_bcd;
    uint16_t         port_count;
    uint32_t         active_endpoints;
    uint8_t          ohci_mmio_live;
    uint32_t         ohci_msc_sectors;
    B2SUsbPortStatus ports[kB2SUsbMaxPorts];
} B2SUsbBridgeState;

static B2SUsbBridgeState gUsb;

OSStatus B2S_USB_BindMmioOps(const B2SMmioOps *ops) {
    if (ops == NULL) {
        b2s_memzero(&gMmioOps, sizeof(gMmioOps));
        gMmioCustomBound = 0u;
        return kB2SNoErr;
    }
    if (ops->read32_le == NULL || ops->write32_le == NULL ||
        ops->read32_be == NULL || ops->write32_be == NULL) {
        return kB2SParamErr;
    }
    gMmioOps = *ops;
    gMmioCustomBound = 1u;
    return kB2SNoErr;
}

OSStatus B2S_USB_InitHost(uint32_t pci_class_prog_if, uint32_t mmio_base, uint16_t port_count) {
    if (mmio_base == 0u || port_count == 0u || port_count > kB2SUsbMaxPorts) {
        return kB2SParamErr;
    }
    b2s_memzero(&gUsb, sizeof(gUsb));
    gUsb.pci_class_prog_if = pci_class_prog_if;
    gUsb.mmio_base = mmio_base;
    gUsb.port_count = port_count;

    uint32_t prog_if = pci_class_prog_if & 0xFFu;
    if (prog_if == 0x30u) {
        gUsb.usb_spec_bcd = 0x0310u; /* xHCI USB 3.1 */
    } else if (prog_if == 0x20u) {
        gUsb.usb_spec_bcd = 0x0200u; /* EHCI USB 2.0 */
    } else {
        gUsb.usb_spec_bcd = 0x0110u; /* OHCI USB 1.1 */
    }

    for (uint16_t i = 0u; i < port_count; ++i) {
        gUsb.ports[i].powered = 1u;
    }
    gUsb.active_endpoints = 1u;
    return kB2SNoErr;
}

OSStatus B2S_USB_ProbeOhciHardware(uint32_t mmio_base,
                                   uint32_t *out_revision,
                                   uint32_t *out_port_count,
                                   uint32_t *out_msc_sectors) {
    if (mmio_base == 0u) {
        return kB2SParamErr;
    }
    uint32_t rev = b2s_mmio_rd_le(mmio_base, B2S_OHCI_REG_REVISION);
    if ((rev & 0xFFu) != 0x10u) {
        return kB2SIOErr;
    }
    uint32_t rh_a = b2s_mmio_rd_le(mmio_base, B2S_OHCI_REG_RH_DESC_A);
    uint32_t ndp = rh_a & 0xFFu;
    if (ndp == 0u || ndp > kB2SUsbMaxPorts) {
        return kB2SIOErr;
    }

    OSStatus err = B2S_USB_InitHost(kB2SUsbClassOHCI, mmio_base, (uint16_t)ndp);
    if (err != kB2SNoErr) {
        return err;
    }

    /* Probe Port 1 and issue OHCI Port Reset if a USB-MSC device is attached */
    uint32_t ps1 = b2s_mmio_rd_le(mmio_base, B2S_OHCI_REG_RH_PORT1);
    if ((ps1 & B2S_OHCI_RH_PS_CCS) != 0u) {
        b2s_mmio_wr_le(mmio_base, B2S_OHCI_REG_RH_PORT1, B2S_OHCI_RH_PS_PRS);
        ps1 = b2s_mmio_rd_le(mmio_base, B2S_OHCI_REG_RH_PORT1);
        gUsb.ports[0].connected = 1u;
        gUsb.ports[0].powered = ((ps1 & B2S_OHCI_RH_PS_PPS) != 0u) ? 1u : 0u;
        gUsb.ports[0].enabled = ((ps1 & B2S_OHCI_RH_PS_PES) != 0u) ? 1u : 0u;
        gUsb.ports[0].speed_bcd = 0x0110u;
        gUsb.ports[0].reset_count = 1u;
    }

    uint32_t msc_sectors = b2s_mmio_rd_le(mmio_base, B2S_OHCI_MSC_REG_SECTORS);
    uint32_t msc_status  = b2s_mmio_rd_le(mmio_base, B2S_OHCI_MSC_REG_STATUS);
    gUsb.ohci_mmio_live = 1u;
    gUsb.ohci_msc_sectors = ((msc_status & 0x1u) != 0u) ? msc_sectors : 0u;

    if (gUsb.ohci_msc_sectors > 0u) {
        (void)B2S_FlashBlock_Init(kB2SFlashMediaUsbMsc, gUsb.ohci_msc_sectors);
    }

    if (out_revision != NULL)    *out_revision = rev;
    if (out_port_count != NULL)  *out_port_count = ndp;
    if (out_msc_sectors != NULL) *out_msc_sectors = gUsb.ohci_msc_sectors;
    return kB2SNoErr;
}

OSStatus B2S_USB_MmioReadSector(uint32_t lba, uint8_t out_sector[512]) {
    if (gUsb.ohci_mmio_live == 0u || gUsb.mmio_base == 0u) {
        return kB2SNotReadyErr;
    }
    if (out_sector == NULL || lba >= gUsb.ohci_msc_sectors) {
        return kB2SParamErr;
    }
    b2s_mmio_wr_le(gUsb.mmio_base, B2S_OHCI_MSC_REG_LBA, lba);
    for (uint32_t i = 0u; i < 128u; ++i) {
        uint32_t w = b2s_mmio_rd_be(gUsb.mmio_base, B2S_OHCI_MSC_DATA_WINDOW + (i * 4u));
        out_sector[i * 4u + 0u] = (uint8_t)((w >> 24) & 0xFFu);
        out_sector[i * 4u + 1u] = (uint8_t)((w >> 16) & 0xFFu);
        out_sector[i * 4u + 2u] = (uint8_t)((w >> 8) & 0xFFu);
        out_sector[i * 4u + 3u] = (uint8_t)(w & 0xFFu);
    }
    return kB2SNoErr;
}

OSStatus B2S_USB_MmioWriteSector(uint32_t lba, const uint8_t in_sector[512]) {
    if (gUsb.ohci_mmio_live == 0u || gUsb.mmio_base == 0u) {
        return kB2SNotReadyErr;
    }
    if (in_sector == NULL || lba >= gUsb.ohci_msc_sectors) {
        return kB2SParamErr;
    }
    b2s_mmio_wr_le(gUsb.mmio_base, B2S_OHCI_MSC_REG_LBA, lba);
    for (uint32_t i = 0u; i < 128u; ++i) {
        uint32_t w = ((uint32_t)in_sector[i * 4u + 0u] << 24) |
                     ((uint32_t)in_sector[i * 4u + 1u] << 16) |
                     ((uint32_t)in_sector[i * 4u + 2u] << 8)  |
                     ((uint32_t)in_sector[i * 4u + 3u]);
        b2s_mmio_wr_be(gUsb.mmio_base, B2S_OHCI_MSC_DATA_WINDOW + (i * 4u), w);
    }
    return kB2SNoErr;
}

OSStatus B2S_USB_AttachDevice(uint16_t port_index, uint16_t speed_bcd) {
    if (gUsb.mmio_base == 0u) {
        return kB2SNotReadyErr;
    }
    if (port_index >= gUsb.port_count) {
        return kB2SParamErr;
    }
    if (speed_bcd != 0x0100u && speed_bcd != 0x0110u &&
        speed_bcd != 0x0200u && speed_bcd != 0x0300u && speed_bcd != 0x0310u) {
        return kB2SParamErr;
    }
    gUsb.ports[port_index].connected = 1u;
    gUsb.ports[port_index].enabled = 0u;
    gUsb.ports[port_index].device_addr = 0u;
    gUsb.ports[port_index].configuration = 0u;
    gUsb.ports[port_index].speed_bcd = (speed_bcd <= gUsb.usb_spec_bcd) ? speed_bcd : gUsb.usb_spec_bcd;
    return kB2SNoErr;
}

OSStatus B2S_USB_ResetPort(uint16_t port_index) {
    if (gUsb.mmio_base == 0u) {
        return kB2SNotReadyErr;
    }
    if (port_index >= gUsb.port_count) {
        return kB2SParamErr;
    }
    B2SUsbPortStatus *p = &gUsb.ports[port_index];
    p->reset_count++;
    p->device_addr = 0u;
    p->configuration = 0u;
    if (p->connected != 0u) {
        p->enabled = 1u;
        if (p->speed_bcd == 0u) {
            p->speed_bcd = gUsb.usb_spec_bcd;
        }
    } else {
        p->enabled = 0u;
    }
    return kB2SNoErr;
}

OSStatus B2S_USB_GetPortStatus(uint16_t port_index, B2SUsbPortStatus *out_status) {
    if (gUsb.mmio_base == 0u) {
        return kB2SNotReadyErr;
    }
    if (port_index >= gUsb.port_count || out_status == NULL) {
        return kB2SParamErr;
    }
    *out_status = gUsb.ports[port_index];
    return kB2SNoErr;
}

OSStatus B2S_USB_SubmitControlTransfer(uint16_t port_index,
                                       const B2SUsbSetupPacket *setup,
                                       uint8_t *data_buf,
                                       uint16_t *io_len) {
    if (gUsb.mmio_base == 0u) {
        return kB2SNotReadyErr;
    }
    if (port_index >= gUsb.port_count || setup == NULL) {
        return kB2SParamErr;
    }
    B2SUsbPortStatus *p = &gUsb.ports[port_index];
    if (p->connected == 0u || p->enabled == 0u) {
        return kB2SNotReadyErr;
    }

    if (setup->bRequest == kB2SUsbReqSetAddress) {
        uint16_t addr = setup->wValue;
        if (addr == 0u || addr > 127u) {
            return kB2SParamErr;
        }
        p->device_addr = (uint8_t)addr;
        if (io_len != NULL) {
            *io_len = 0u;
        }
        return kB2SNoErr;
    }

    if (setup->bRequest == kB2SUsbReqSetConfiguration) {
        p->configuration = (uint8_t)(setup->wValue & 0xFFu);
        if (p->configuration != 0u && gUsb.active_endpoints < 2u) {
            gUsb.active_endpoints = 2u;
        }
        if (io_len != NULL) {
            *io_len = 0u;
        }
        return kB2SNoErr;
    }

    if (setup->bRequest == kB2SUsbReqGetDescriptor) {
        uint8_t desc_type = (uint8_t)((setup->wValue >> 8) & 0xFFu);
        if (desc_type != kB2SUsbDescDevice || data_buf == NULL || io_len == NULL || *io_len < 18u) {
            return kB2SParamErr;
        }
        uint16_t bcd = p->speed_bcd ? p->speed_bcd : gUsb.usb_spec_bcd;
        uint8_t dev_desc[18] = {
            18u,
            kB2SUsbDescDevice,
            (uint8_t)(bcd & 0xFFu),
            (uint8_t)((bcd >> 8) & 0xFFu),
            0x00u, 0x00u, 0x00u,
            (bcd >= 0x0300u) ? 9u : 64u,
            0xACu, 0x05u,
            0x20u, 0xB2u,
            0x00u, 0x01u,
            1u, 2u, 3u,
            1u
        };
        uint16_t copy_len = (setup->wLength > 0u && setup->wLength < 18u) ? setup->wLength : 18u;
        b2s_memcpy(data_buf, dev_desc, copy_len);
        *io_len = copy_len;
        return kB2SNoErr;
    }

    return kB2SParamErr;
}

/* --------------------------------------------------------------------------
 * 3. Flash Storage Block Driver (USB-MSC / CF-ATA / SmartMedia FTL)
 * -------------------------------------------------------------------------- */
typedef struct B2SFlashBlockState {
    uint32_t media_kind;
    uint32_t sector_size;
    uint32_t total_sectors;
    uint32_t total_erases;
    uint32_t read_sectors;
    uint32_t write_sectors;
    uint32_t block_erases[kB2SFlashMaxTrackedBlocks];
    uint8_t  bad_blocks[kB2SFlashMaxTrackedBlocks];
    uint8_t  block_dirty[kB2SFlashMaxTrackedBlocks];
    uint8_t  backing[kB2SFlashBackingSectors][kB2SFlashSectorSize];
} B2SFlashBlockState;

static B2SFlashBlockState gFlash;

static uint32_t b2s_flash_total_blocks(void) {
    if (gFlash.total_sectors == 0u) {
        return 0u;
    }
    return (gFlash.total_sectors + kB2SFlashSectorsPerBlock - 1u) / kB2SFlashSectorsPerBlock;
}

OSStatus B2S_FlashBlock_Init(uint32_t media_kind, uint32_t total_sectors) {
    if (media_kind < kB2SFlashMediaUsbMsc || media_kind > kB2SFlashMediaSmartMedia || total_sectors == 0u) {
        return kB2SParamErr;
    }
    b2s_memzero(&gFlash, sizeof(gFlash));
    gFlash.media_kind = media_kind;
    gFlash.sector_size = kB2SFlashSectorSize;
    gFlash.total_sectors = total_sectors;
    b2s_memfill(gFlash.backing, 0xFFu, sizeof(gFlash.backing));
    return kB2SNoErr;
}

OSStatus B2S_FlashBlock_MarkBadBlock(uint32_t block_index) {
    if (gFlash.total_sectors == 0u) {
        return kB2SNotReadyErr;
    }
    if (block_index >= b2s_flash_total_blocks() || block_index >= kB2SFlashMaxTrackedBlocks) {
        return kB2SParamErr;
    }
    gFlash.bad_blocks[block_index] = 1u;
    return kB2SNoErr;
}

OSStatus B2S_FlashBlock_EraseBlock(uint32_t block_index) {
    if (gFlash.total_sectors == 0u) {
        return kB2SNotReadyErr;
    }
    if (block_index >= b2s_flash_total_blocks() || block_index >= kB2SFlashMaxTrackedBlocks) {
        return kB2SParamErr;
    }
    if (gFlash.bad_blocks[block_index] != 0u) {
        return kB2SIOErr;
    }
    uint32_t start_lba = block_index * kB2SFlashSectorsPerBlock;
    for (uint32_t i = 0u; i < kB2SFlashSectorsPerBlock; ++i) {
        uint32_t lba = start_lba + i;
        if (lba < kB2SFlashBackingSectors) {
            b2s_memfill(gFlash.backing[lba], 0xFFu, kB2SFlashSectorSize);
        }
    }
    gFlash.block_dirty[block_index] = 0u;
    gFlash.block_erases[block_index]++;
    gFlash.total_erases++;
    return kB2SNoErr;
}

OSStatus B2S_FlashBlock_ReadSectors(uint32_t lba, uint32_t count, uint8_t *out_buf) {
    if (gFlash.total_sectors == 0u) {
        return kB2SNotReadyErr;
    }
    if (out_buf == NULL || count == 0u || lba >= gFlash.total_sectors || count > (gFlash.total_sectors - lba)) {
        return kB2SParamErr;
    }
    for (uint32_t i = 0u; i < count; ++i) {
        uint32_t cur_lba = lba + i;
        uint32_t blk = cur_lba / kB2SFlashSectorsPerBlock;
        if (blk < kB2SFlashMaxTrackedBlocks && gFlash.bad_blocks[blk] != 0u) {
            return kB2SIOErr;
        }
        uint8_t *dst = out_buf + (i * kB2SFlashSectorSize);
        if (gFlash.media_kind == kB2SFlashMediaUsbMsc &&
            gUsb.ohci_mmio_live != 0u && cur_lba < gUsb.ohci_msc_sectors) {
            OSStatus merr = B2S_USB_MmioReadSector(cur_lba, dst);
            if (merr != kB2SNoErr) {
                return merr;
            }
        } else if (cur_lba < kB2SFlashBackingSectors) {
            b2s_memcpy(dst, gFlash.backing[cur_lba], kB2SFlashSectorSize);
        } else {
            b2s_memfill(dst, 0xFFu, kB2SFlashSectorSize);
        }
    }
    gFlash.read_sectors += count;
    return kB2SNoErr;
}

OSStatus B2S_FlashBlock_WriteSectors(uint32_t lba, uint32_t count, const uint8_t *in_buf) {
    if (gFlash.total_sectors == 0u) {
        return kB2SNotReadyErr;
    }
    if (in_buf == NULL || count == 0u || lba >= gFlash.total_sectors || count > (gFlash.total_sectors - lba)) {
        return kB2SParamErr;
    }
    for (uint32_t i = 0u; i < count; ++i) {
        uint32_t cur_lba = lba + i;
        uint32_t blk = cur_lba / kB2SFlashSectorsPerBlock;
        if (blk < kB2SFlashMaxTrackedBlocks) {
            if (gFlash.bad_blocks[blk] != 0u) {
                return kB2SIOErr;
            }
            if (gFlash.block_dirty[blk] == 0u) {
                gFlash.block_dirty[blk] = 1u;
            }
        }
        const uint8_t *src = in_buf + (i * kB2SFlashSectorSize);
        if (gFlash.media_kind == kB2SFlashMediaUsbMsc &&
            gUsb.ohci_mmio_live != 0u && cur_lba < gUsb.ohci_msc_sectors) {
            OSStatus merr = B2S_USB_MmioWriteSector(cur_lba, src);
            if (merr != kB2SNoErr) {
                return merr;
            }
        } else if (cur_lba < kB2SFlashBackingSectors) {
            b2s_memcpy(gFlash.backing[cur_lba], src, kB2SFlashSectorSize);
        }
    }
    gFlash.write_sectors += count;
    return kB2SNoErr;
}

OSStatus B2S_FlashBlock_GetWearStats(B2SFlashWearStats *out_stats) {
    if (gFlash.total_sectors == 0u) {
        return kB2SNotReadyErr;
    }
    if (out_stats == NULL) {
        return kB2SParamErr;
    }
    uint32_t max_erases = 0u;
    uint32_t bad_count = 0u;
    uint32_t tracked = b2s_flash_total_blocks();
    if (tracked > kB2SFlashMaxTrackedBlocks) {
        tracked = kB2SFlashMaxTrackedBlocks;
    }
    for (uint32_t i = 0u; i < tracked; ++i) {
        if (gFlash.block_erases[i] > max_erases) {
            max_erases = gFlash.block_erases[i];
        }
        if (gFlash.bad_blocks[i] != 0u) {
            bad_count++;
        }
    }
    out_stats->media_kind = gFlash.media_kind;
    out_stats->sector_size = gFlash.sector_size;
    out_stats->total_sectors = gFlash.total_sectors;
    out_stats->total_erases = gFlash.total_erases;
    out_stats->max_block_erases = max_erases;
    out_stats->bad_block_count = bad_count;
    out_stats->read_sectors = gFlash.read_sectors;
    out_stats->write_sectors = gFlash.write_sectors;
    return kB2SNoErr;
}

/* --------------------------------------------------------------------------
 * 4. Driver Capability Mask
 * -------------------------------------------------------------------------- */
uint32_t B2S_GetDriverCapsMask(void) {
    uint32_t mask = 0u;
    if (gMace.mmio_base != 0u) {
        mask |= kB2SCapMaceEthernet;
    }
    if (gUsb.mmio_base != 0u) {
        mask |= kB2SCapUsbHost;
    }
    if (gFlash.total_sectors != 0u) {
        mask |= kB2SCapFlashBlock;
    }
    if (gUsb.ohci_mmio_live != 0u) {
        mask |= kB2SCapOhciMmioLive;
    }
    return mask;
}

/* --------------------------------------------------------------------------
 * 5. Copland / Mac OS Native Driver (NDRV) Descriptor & Entry Points
 * -------------------------------------------------------------------------- */
const B2SDriverDescription TheDriverDescription = {
    0x6D646576u, /* 'mdev' */
    0u,          /* kInitialDriverDescriptor */
    "\x0b""B2S_Drivers",
    0x01008000u, /* 1.0 */
    1u,          /* kDriverIsLoadedUponDiscovery */
    "\x0c"".B2S_OhciUsb",
    {0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u},
    1u,
    0x6E647276u, /* 'ndrv' */
    0x75736273u, /* 'usbs' */
    0x01008000u
};

#if defined(__powerpc__) || defined(__PPC__)
typedef struct {
    uint32_t contents[4];
} B2SRegEntryID;

extern OSStatus RegistryEntryIDInit(B2SRegEntryID *id);
extern OSStatus RegistryCStrEntryLookup(const B2SRegEntryID *searchPointID,
                                        const char *pathName,
                                        B2SRegEntryID *foundEntry);
extern OSStatus RegistryPropertyGet(const B2SRegEntryID *entryID,
                                    const char *propertyName,
                                    void *propertyValue,
                                    uint32_t *propertySize);
extern OSStatus RegistryPropertyGetSize(const B2SRegEntryID *entryID,
                                        const char *propertyName,
                                        uint32_t *propertySize);
extern OSStatus RegistryCStrEntryCreate(const B2SRegEntryID *parentEntry,
                                        const char *name,
                                        B2SRegEntryID *newEntry);
extern OSStatus RegistryPropertyCreate(const B2SRegEntryID *entryID,
                                       const char *propertyName,
                                       const void *propertyValue,
                                       uint32_t propertySize);
/* Exported by D11E4's NameRegistryLib (STRONGLY SUPPORTED: the name is in the library's export-name table,
 * NameRegistry.h signature; not called live yet). Used to take back a half-built MSC node. */
extern OSStatus RegistryEntryDelete(const B2SRegEntryID *entryID);
/* DeviceNotify.h: DevNNotifyEvents(whatHappened, whichDevice, adminMessageObj, notRef, parm). */
extern uint32_t DevNNotifyEvents(uint32_t whatHappened, B2SRegEntryID *whichDevice,
                                 uint32_t adminMessageObj, uint32_t *notRef, void *parm);
extern void LLDebugStr(const unsigned char *debuggerMsg);

static void b2s_ndrv_log_hex(const char *prefix, uint32_t val) {
    static const char hex[] = "0123456789ABCDEF";
    unsigned char pstr[64];
    uint32_t i = 0u;
    while (prefix[i] != '\0' && i < 48u) {
        pstr[1u + i] = (unsigned char)prefix[i];
        i++;
    }
    for (int shift = 28; shift >= 0; shift -= 4) {
        pstr[1u + i++] = (unsigned char)hex[(val >> shift) & 0xFu];
    }
    pstr[0] = (unsigned char)i;
    LLDebugStr(pstr);
}
#endif

/*
 * Native driver entry points as D11E4's DeviceManagerServer (the 'ndrv' family) calls them.
 * VERIFIED from DeviceManagerServer (sha256 24ac7b38...6038, code +0x6DEC DMInitializePlugin and
 * +0x6D38 DMFinalizePlugin): DoDriverIO(addressSpaceID, ioCommandID = plug-in table entry,
 * ioCommandContents, ioCommandCode, ioCommandKind) with code 7 (kInitializeCommand) or
 * 8 (kFinalizeCommand) and kind 4 (kImmediateIOCommandKind). For both, ioCommandContents points
 * at a DriverInitInfo built on the caller's stack: SInt16 refNum at +0, the device's 16-byte
 * RegEntryID at +2 (68K alignment, so it is copied bytewise here).
 *
 * The driver therefore binds to the device entry it is given and no longer looks up a fixed
 * NameRegistry path (both paths returned nrPathNotFound, -2550, live on 2026-11-29). Initialisation
 * reads the entry's AAPL,address and runs the OHCI probe through it.
 */
#define kB2SOpenCommand        0u
#define kB2SCloseCommand       1u
#define kB2SInitializeCommand  7u
#define kB2SFinalizeCommand    8u
#define kB2SImmediateIOCommandKind 4u
#define kB2SDriverInitInfoEntryOffset 2u

#if defined(__powerpc__) || defined(__PPC__)
static B2SRegEntryID gB2SDeviceEntry;
static int16_t       gB2SRefNum;
static uint32_t      gB2SBound;
static uint32_t      gB2SAaplAddress;

/*
 * USB mass-storage publication (B3, owner 2026-12-08). The medium becomes a Block Storage device the
 * way D11E4's SCSIServer publishes a SCSI target (VERIFIED from SCSIServer, 2026-12-08): a child entry
 * of the bus device with a "name" property, then DevNNotifyEvents(kDevNAdded). DeviceNotification
 * (VERIFIED, DevNNotifyEvents code +0xE20) asks DFM for the node's service categories
 * (DFMResolveServiceCategories: DFM matches the "name" against the plug-ins' descriptions and records
 * them in "driver-ptr") and notifies each category's subscribers; Block Storage subscribes to 'blok'.
 * The matching plug-in is BSUSBMassStorage (bs_usb_mass_storage.c), which reads the two B2S
 * properties and does the sector I/O itself. The admin object is only used for soft (permission)
 * requests, so an added event passes 0.
 */
#define kB2SMscNodeName "BSUSBMassStorage"
#define kB2SDevNAdded   0u
#define kB2SNrPropertyAlreadyExists (-2553)

static OSStatus b2s_publish_msc_node(uint32_t base, uint32_t sectors) {
    B2SRegEntryID node;
    uint32_t ref = 0u;
    uint32_t entryCreated = 0u;
    OSStatus err;

    (void)RegistryEntryIDInit(&node);
    err = RegistryCStrEntryCreate(&gB2SDeviceEntry, kB2SMscNodeName, &node);
    if (err == 0) {
        entryCreated = 1u;
        /* Entry creation already sets "name" to the entry's name (live, 2026-12-08: creating it again returned
         * nrPropertyAlreadyExists, -2553); an older NameRegistry without it gets the property here. */
        err = RegistryPropertyCreate(&node, "name", kB2SMscNodeName, sizeof(kB2SMscNodeName));
        if (err == kB2SNrPropertyAlreadyExists) {
            err = 0;
        }
    }
    if (err == 0) {
        err = RegistryPropertyCreate(&node, "B2S,msc-base", &base, sizeof(base));
    }
    if (err == 0) {
        err = RegistryPropertyCreate(&node, "B2S,msc-blocks", &sectors, sizeof(sectors));
    }
    if (err != 0) {
        b2s_ndrv_log_hex("B2S_Drivers USB-MSC node err=", (uint32_t)err);
        /* DEVIATION: D11E4's SCSIServer has no such path to copy. A node whose properties are incomplete
         * would be matched by Block Storage later, so delete the entry (and with it any property made
         * so far) instead of leaving it behind (review A1-07, finding 5). If the entry itself could not
         * be created there is nothing to delete. */
        if (entryCreated != 0) {
            OSStatus derr = RegistryEntryDelete(&node);
            if (derr != 0) {
                b2s_ndrv_log_hex("B2S_Drivers USB-MSC node rollback err=", (uint32_t)derr);
            }
        }
        return err;
    }
    b2s_ndrv_log_hex("B2S_Drivers USB-MSC node published ", 0u);
    uint32_t resp = DevNNotifyEvents(kB2SDevNAdded, &node, 0u, &ref, NULL);
    b2s_ndrv_log_hex("B2S_Drivers USB-MSC DevN resp=", resp);
    return 0;
}

static OSStatus b2s_ndrv_bind(const uint8_t *initInfo) {
    uint32_t aapl_addrs[4] = {0u, 0u, 0u, 0u};
    uint32_t prop_sz = (uint32_t)sizeof(aapl_addrs);
    OSStatus err;

    if (initInfo == NULL) {
        b2s_ndrv_log_hex("B2S_Drivers init: no DriverInitInfo ", 0u);
        return kB2SParamErr;
    }
    gB2SRefNum = (int16_t)(((uint32_t)initInfo[0] << 8) | (uint32_t)initInfo[1]);
    b2s_memcpy(&gB2SDeviceEntry, initInfo + kB2SDriverInitInfoEntryOffset, sizeof(gB2SDeviceEntry));
    gB2SBound = 0u;     /* set only once the probe below has finished (review A1-07, finding 6) */
    b2s_ndrv_log_hex("B2S_Drivers init refNum=", (uint32_t)(uint16_t)gB2SRefNum);

    err = RegistryPropertyGet(&gB2SDeviceEntry, "AAPL,address", aapl_addrs, &prop_sz);
    if (err == 0) {
        gB2SAaplAddress = aapl_addrs[0];
        b2s_ndrv_log_hex("B2S_Drivers init AAPL,address=", aapl_addrs[0]);
        if (aapl_addrs[0] != 0u) {
            /* AAPL,address is the logical address the system mapped for BAR0 (live on pmg3dt
             * 2026-12-06: 0x63BE8000 for physical 0x81800000), so the OHCI probe runs through it. */
            uint32_t rev = 0u, ndp = 0u, sectors = 0u;
            OSStatus perr = B2S_USB_ProbeOhciHardware(aapl_addrs[0], &rev, &ndp, &sectors);
            if (perr == kB2SNoErr) {
                b2s_ndrv_log_hex("B2S_Drivers OHCI rev=", rev);
                b2s_ndrv_log_hex("B2S_Drivers OHCI ports=", ndp);
                b2s_ndrv_log_hex("B2S_Drivers USB-MSC sectors=", sectors);
                if (sectors != 0u) {
                    (void)b2s_publish_msc_node(aapl_addrs[0], sectors);
                }
                gB2SBound = 1u;
            } else {
                b2s_ndrv_log_hex("B2S_Drivers OHCI probe err=", (uint32_t)perr);
            }
        }
    } else {
        b2s_ndrv_log_hex("B2S_Drivers init AAPL,address err=", (uint32_t)err);
    }
    return kB2SNoErr;
}
#endif

/* CFM initialisation routine (manifest "init"). DFMInit runs it when it prepares the fragment;
 * binding happens later, in DoDriverIO(kInitializeCommand). */
/* Diagnostic (G2, 2026-12-06): DoDriverIO(kInitializeCommand) has not been seen live, so the CFM init
 * reports what the Name Registry holds at that point: each path's lookup result (B2S_Drivers NR<i>) and,
 * for the device entry, the sizes of the properties DeviceManagerServer's device-add handler reads
 * (driver-description, driver-ptr) and the one DFM writes (AAPL,DFMServiceCategories). */
#if defined(__powerpc__) || defined(__PPC__)
static void b2s_ndrv_registry_report(void) {
    static const char *const paths[] = {
        "Devices",
        "Devices:device-tree",
        "Devices:device-tree:pci",
        "Devices:device-tree:pci:pci1045,c861",
        "Devices:device-tree:bandit",
        "Devices:device-tree:bandit:pci1045,c861",
    };
    static const char *const props[] = {
        "driver-description", "driver-ptr", "AAPL,DFMServiceCategories",
        "driver,AAPL,MacOS,PowerPC", "AAPL,address", "name",
    };
    char tag[] = "B2S_Drivers NR0 err=";
    char ptag[] = "B2S_Drivers P0 size/err=";
    B2SRegEntryID entry;
    int found = 0;
    for (uint32_t i = 0u; i < sizeof(paths) / sizeof(paths[0]); ++i) {
        B2SRegEntryID e;
        (void)RegistryEntryIDInit(&e);
        OSStatus err = RegistryCStrEntryLookup(NULL, paths[i], &e);
        tag[14] = (char)('0' + i);
        b2s_ndrv_log_hex(tag, (uint32_t)err);
        if (err == 0 && (i == 3u || i == 5u) && !found) {
            entry = e;
            found = 1;
        }
    }
    if (!found) {
        return;
    }
    for (uint32_t j = 0u; j < sizeof(props) / sizeof(props[0]); ++j) {
        uint32_t sz = 0u;
        OSStatus err = RegistryPropertyGetSize(&entry, props[j], &sz);
        ptag[13] = (char)('0' + j);
        b2s_ndrv_log_hex(ptag, err == 0 ? sz : (uint32_t)err);
    }
}
#endif

OSStatus B2S_NdrvInit(void) {
#if defined(__powerpc__) || defined(__PPC__)
    b2s_ndrv_log_hex("B2S_Drivers CFM init ", 0u);
    b2s_ndrv_registry_report();
#endif
    return kB2SNoErr;
}

OSStatus DoDriverIO(uint32_t addressSpaceID,
                    void *ioCommandID,
                    void *ioCommandContents,
                    uint32_t ioCommandCode,
                    uint32_t ioCommandKind) {
    (void)addressSpaceID;
    (void)ioCommandID;
    (void)ioCommandKind;
    switch (ioCommandCode) {
    case kB2SInitializeCommand:
#if defined(__powerpc__) || defined(__PPC__)
        return b2s_ndrv_bind((const uint8_t *)ioCommandContents);
#else
        (void)ioCommandContents;
        return kB2SNoErr;
#endif
    case kB2SFinalizeCommand:
#if defined(__powerpc__) || defined(__PPC__)
        gB2SBound = 0u;
        b2s_ndrv_log_hex("B2S_Drivers finalize refNum=", (uint32_t)(uint16_t)gB2SRefNum);
#endif
        return kB2SNoErr;
    case kB2SOpenCommand:
    case kB2SCloseCommand:
        return kB2SNoErr;
    default:
#if defined(__powerpc__) || defined(__PPC__)
        b2s_ndrv_log_hex("B2S_Drivers DoDriverIO code=", ioCommandCode);
#endif
        return kB2SNoErr;
    }
}
