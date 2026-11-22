/*
 * b2s_drivers.c — Beta B2-S ("Outer Banks") Exploratory Modular I/O Driver Foundations
 * Freestanding C99 PowerPC 601/604/G3-compatible CFM PEF skeletons for:
 *   1. MACE Built-in PCI Ethernet (/bandit/gc/mace@11000) + Open Transport DLPI hook
 *   2. USB 1.0–3.1 Host Controller Bridge (OHCI/EHCI/xHCI PCI Class 0x0C03xx, USB DDK v2.6)
 *   3. Flash Storage Block Driver (USB-MSC / CompactFlash-ATA / SmartMedia FTL)
 */
#include <stdint.h>

typedef int32_t OSStatus;
#define kB2SNoErr        0
#define kB2SParamErr    (-50)
#define kB2SNotReadyErr (-108)

typedef struct B2SMaceState {
    uint32_t mmio_base;      /* /bandit/gc/mace@11000 mapped MMIO */
    uint8_t  mac_addr[6];
    uint16_t link_flags;
    uint32_t tx_packets;
    uint32_t rx_packets;
} B2SMaceState;

typedef struct B2SUsbBridgeState {
    uint32_t pci_class_prog_if; /* 0x0C0310=OHCI, 0x0C0320=EHCI, 0x0C0330=xHCI */
    uint32_t mmio_base;
    uint16_t usb_spec_bcd;      /* 0x0110, 0x0200, 0x0300, 0x0310 */
    uint16_t port_count;
    uint32_t active_endpoints;
} B2SUsbBridgeState;

typedef struct B2SFlashBlockState {
    uint32_t media_kind;        /* 1=USB-MSC, 2=CF-ATA, 3=SmartMedia/NAND */
    uint32_t sector_size;       /* 512 B logical sector */
    uint32_t total_sectors;
    uint32_t wear_erase_count;
} B2SFlashBlockState;

static B2SMaceState       gMace;
static B2SUsbBridgeState  gUsb;
static B2SFlashBlockState gFlash;

OSStatus B2S_EthernetMACE_Init(uint32_t mmio_base, const uint8_t mac[6]) {
    if (!mmio_base || !mac) return kB2SParamErr;
    gMace.mmio_base = mmio_base;
    for (int i = 0; i < 6; ++i) gMace.mac_addr[i] = mac[i];
    gMace.link_flags = 0x0001u; /* 10Base-T MACE ready */
    gMace.tx_packets = 0;
    gMace.rx_packets = 0;
    return kB2SNoErr;
}

OSStatus B2S_USB_InitHost(uint32_t pci_class_prog_if, uint32_t mmio_base, uint16_t port_count) {
    if (!mmio_base || port_count == 0) return kB2SParamErr;
    gUsb.pci_class_prog_if = pci_class_prog_if;
    gUsb.mmio_base = mmio_base;
    gUsb.port_count = port_count;
    if ((pci_class_prog_if & 0xFFu) == 0x30u)      gUsb.usb_spec_bcd = 0x0310u; /* xHCI USB 3.1 */
    else if ((pci_class_prog_if & 0xFFu) == 0x20u) gUsb.usb_spec_bcd = 0x0200u; /* EHCI USB 2.0 */
    else                                           gUsb.usb_spec_bcd = 0x0110u; /* OHCI USB 1.1 */
    gUsb.active_endpoints = 1u; /* Control EP0 */
    return kB2SNoErr;
}

OSStatus B2S_FlashBlock_Init(uint32_t media_kind, uint32_t total_sectors) {
    if (media_kind == 0 || total_sectors == 0) return kB2SParamErr;
    gFlash.media_kind = media_kind;
    gFlash.sector_size = 512u;
    gFlash.total_sectors = total_sectors;
    gFlash.wear_erase_count = 0u;
    return kB2SNoErr;
}

uint32_t B2S_GetDriverCapsMask(void) {
    uint32_t mask = 0;
    if (gMace.mmio_base) mask |= 0x01u;
    if (gUsb.mmio_base)  mask |= 0x02u;
    if (gFlash.total_sectors) mask |= 0x04u;
    return mask;
}
