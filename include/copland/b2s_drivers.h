/*
 * b2s_drivers.h — Beta B2-S ("Outer Banks") Modular I/O Driver Interfaces
 * Freestanding C99 PowerPC 601/604/G3-compatible CFM PEF & host-portable API for:
 *   1. MACE Built-in PCI Ethernet (/bandit/gc/mace@11000) + Open Transport DLPI hook
 *   2. USB 1.0–3.1 Host Controller Bridge (OHCI/EHCI/xHCI PCI Class 0x0C03xx)
 *      + Live PowerPC MMIO binding to DingusPPC OhciUsb BAR0 (1045:C861)
 *   3. Flash Storage Block Driver (USB-MSC / CompactFlash-ATA / SmartMedia FTL)
 */
#ifndef COPLAND_B2S_DRIVERS_H
#define COPLAND_B2S_DRIVERS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef COPLAND_OSSTATUS_DEFINED   /* also declared by the other Copland headers; C99 forbids a repeated typedef */
#define COPLAND_OSSTATUS_DEFINED
typedef int32_t OSStatus;
#endif

#define kB2SNoErr            0
#define kB2SParamErr         (-50)
#define kB2SNotReadyErr      (-108)
#define kB2SIOErr            (-36)
#define kB2SBusyErr          (-45)

/* Capability bits returned by B2S_GetDriverCapsMask() */
#define kB2SCapMaceEthernet  0x01u
#define kB2SCapUsbHost       0x02u
#define kB2SCapFlashBlock    0x04u
#define kB2SCapOhciMmioLive  0x08u

/* --------------------------------------------------------------------------
 * 1. MACE Built-in PCI Ethernet (/bandit/gc/mace@11000)
 * -------------------------------------------------------------------------- */
#define MACE_REG_XMTFC       0x00u
#define MACE_REG_XMTFS       0x08u
#define MACE_REG_XMTRC       0x10u
#define MACE_REG_RCVFC       0x18u
#define MACE_REG_RCVFS       0x20u
#define MACE_REG_FIFO        0x28u
#define MACE_REG_IR          0x30u
#define MACE_REG_IMR         0x38u
#define MACE_REG_PR          0x40u
#define MACE_REG_BIUCC       0x48u
#define MACE_REG_FIFOCC      0x50u
#define MACE_REG_MACCC       0x58u
#define MACE_REG_PLSCC       0x60u
#define MACE_REG_PHYCC       0x68u
#define MACE_REG_UTR         0x70u
#define MACE_REG_IAC         0x78u
#define MACE_REG_PADR        0x80u

#define kB2SMaceLinkReady    0x0001u
#define kB2SMaceLoopback     0x0002u
#define kB2SMacePromisc      0x0004u

#define kB2SMaceMinFrameLen  60u
#define kB2SMaceMaxFrameLen  1518u
#define kB2SMaceRingDepth    4u

typedef struct B2SMaceStats {
    uint32_t mmio_base;
    uint8_t  mac_addr[6];
    uint16_t link_flags;
    uint32_t tx_packets;
    uint32_t rx_packets;
    uint32_t tx_bytes;
    uint32_t rx_bytes;
    uint32_t rx_dropped;
} B2SMaceStats;

OSStatus B2S_EthernetMACE_Init(uint32_t mmio_base, const uint8_t mac[6]);
OSStatus B2S_EthernetMACE_SetMode(uint16_t link_flags);
OSStatus B2S_EthernetMACE_TxPacket(const uint8_t *frame, uint16_t length);
OSStatus B2S_EthernetMACE_RxPoll(uint8_t *out_frame, uint16_t max_len, uint16_t *out_len);
OSStatus B2S_EthernetMACE_GetStats(B2SMaceStats *out_stats);

/* --------------------------------------------------------------------------
 * 2. USB 1.0–3.1 Host Controller Bridge & Live OHCI BAR0 MMIO Binding
 * -------------------------------------------------------------------------- */
#define kB2SUsbClassOHCI     0x0C0310u
#define kB2SUsbClassEHCI     0x0C0320u
#define kB2SUsbClassxHCI     0x0C0330u

#define kB2SUsbMaxPorts      16u

/* DingusPPC OhciUsb (OPTi 82C861 1045:C861) BAR0 Register Offsets */
#define B2S_OHCI_REG_REVISION      0x00u
#define B2S_OHCI_REG_CONTROL       0x04u
#define B2S_OHCI_REG_CMD_STATUS    0x08u
#define B2S_OHCI_REG_RH_DESC_A     0x48u
#define B2S_OHCI_REG_RH_STATUS     0x50u
#define B2S_OHCI_REG_RH_PORT1      0x54u
#define B2S_OHCI_REG_RH_PORT2      0x58u

#define B2S_OHCI_RH_PS_CCS         (1u << 0)
#define B2S_OHCI_RH_PS_PES         (1u << 1)
#define B2S_OHCI_RH_PS_PRS         (1u << 4)
#define B2S_OHCI_RH_PS_PPS         (1u << 8)
#define B2S_OHCI_RH_PS_PRSC        (1u << 20)

/* OhciUsb Virtual USB-MSC Mailbox & Sector Window (BAR0 + 0x100..0x3FF) */
#define B2S_OHCI_MSC_REG_LBA       0x100u
#define B2S_OHCI_MSC_REG_SECTORS   0x104u
#define B2S_OHCI_MSC_REG_STATUS    0x108u
#define B2S_OHCI_MSC_DATA_WINDOW   0x200u

#define kB2SUsbReqGetStatus        0x00u
#define kB2SUsbReqSetAddress       0x05u
#define kB2SUsbReqGetDescriptor    0x06u
#define kB2SUsbReqSetConfiguration 0x09u

#define kB2SUsbDescDevice          0x01u

typedef uint32_t (*B2SMmioRead32Fn)(uint32_t base, uint32_t offset);
typedef void     (*B2SMmioWrite32Fn)(uint32_t base, uint32_t offset, uint32_t value);

typedef struct B2SMmioOps {
    B2SMmioRead32Fn  read32_le;
    B2SMmioWrite32Fn write32_le;
    B2SMmioRead32Fn  read32_be;
    B2SMmioWrite32Fn write32_be;
} B2SMmioOps;

typedef struct B2SUsbSetupPacket {
    uint8_t  bmRequestType;
    uint8_t  bRequest;
    uint16_t wValue;
    uint16_t wIndex;
    uint16_t wLength;
} B2SUsbSetupPacket;

typedef struct B2SUsbPortStatus {
    uint8_t  connected;
    uint8_t  enabled;
    uint8_t  powered;
    uint8_t  device_addr;
    uint16_t speed_bcd;
    uint16_t reset_count;
    uint8_t  configuration;
    uint8_t  reserved;
} B2SUsbPortStatus;

OSStatus B2S_USB_InitHost(uint32_t pci_class_prog_if, uint32_t mmio_base, uint16_t port_count);
OSStatus B2S_USB_BindMmioOps(const B2SMmioOps *ops);
OSStatus B2S_USB_ProbeOhciHardware(uint32_t mmio_base,
                                   uint32_t *out_revision,
                                   uint32_t *out_port_count,
                                   uint32_t *out_msc_sectors);
OSStatus B2S_USB_MmioReadSector(uint32_t lba, uint8_t out_sector[512]);
OSStatus B2S_USB_MmioWriteSector(uint32_t lba, const uint8_t in_sector[512]);
OSStatus B2S_USB_AttachDevice(uint16_t port_index, uint16_t speed_bcd);
OSStatus B2S_USB_ResetPort(uint16_t port_index);
OSStatus B2S_USB_GetPortStatus(uint16_t port_index, B2SUsbPortStatus *out_status);
OSStatus B2S_USB_SubmitControlTransfer(uint16_t port_index,
                                       const B2SUsbSetupPacket *setup,
                                       uint8_t *data_buf,
                                       uint16_t *io_len);

/* --------------------------------------------------------------------------
 * 3. Flash Storage Block Driver (USB-MSC / CF-ATA / SmartMedia FTL)
 * -------------------------------------------------------------------------- */
#define kB2SFlashMediaUsbMsc     1u
#define kB2SFlashMediaCfAta      2u
#define kB2SFlashMediaSmartMedia 3u

#define kB2SFlashSectorSize        512u
#define kB2SFlashSectorsPerBlock   8u
#define kB2SFlashBackingSectors    16u
#define kB2SFlashMaxTrackedBlocks  64u

typedef struct B2SFlashWearStats {
    uint32_t media_kind;
    uint32_t sector_size;
    uint32_t total_sectors;
    uint32_t total_erases;
    uint32_t max_block_erases;
    uint32_t bad_block_count;
    uint32_t read_sectors;
    uint32_t write_sectors;
} B2SFlashWearStats;

OSStatus B2S_FlashBlock_Init(uint32_t media_kind, uint32_t total_sectors);
OSStatus B2S_FlashBlock_ReadSectors(uint32_t lba, uint32_t count, uint8_t *out_buf);
OSStatus B2S_FlashBlock_WriteSectors(uint32_t lba, uint32_t count, const uint8_t *in_buf);
OSStatus B2S_FlashBlock_EraseBlock(uint32_t block_index);
OSStatus B2S_FlashBlock_MarkBadBlock(uint32_t block_index);
OSStatus B2S_FlashBlock_GetWearStats(B2SFlashWearStats *out_stats);

uint32_t B2S_GetDriverCapsMask(void);

/* --------------------------------------------------------------------------
 * 4. Copland / Mac OS Native Driver (NDRV) Descriptor & Entry Points
 * -------------------------------------------------------------------------- */
typedef struct B2SDriverDescription {
    uint32_t driverDescSignature; /* 'mdev' (0x6D646576) */
    uint32_t driverDescVersion;   /* 0 (kInitialDriverDescriptor) */
    uint8_t  nameInfoStr[32];     /* Pascal string */
    uint32_t version;             /* NumVersion BCD (0x01008000 = 1.0) */
    uint32_t driverRuntime;       /* kDriverIsLoadedUponDiscovery (1) */
    uint8_t  driverName[32];      /* Pascal string */
    uint32_t driverDescReserved[8];
    uint32_t nServices;
    uint32_t serviceCategory;     /* 'ndrv' */
    uint32_t serviceType;         /* 'usbs' */
    uint32_t serviceVersion;      /* 0x01008000 */
} B2SDriverDescription;

extern const B2SDriverDescription TheDriverDescription;
OSStatus B2S_NdrvInit(void);
OSStatus DoDriverIO(uint32_t addressSpaceID,
                    void *ioCommandID,
                    void *ioCommandContents,
                    uint32_t ioCommandCode,
                    uint32_t ioCommandKind);

#ifdef __cplusplus
}
#endif

#endif /* COPLAND_B2S_DRIVERS_H */
