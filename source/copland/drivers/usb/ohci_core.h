/*
 * ohci_core.h: core of an OpenHCI 1.0a USB host controller driver. Independent of the operating system:
 * everything it touches is reached through ohci_platform.
 *
 * RAM per card:
 *   one DMA block of OHCI_DMA_SIZE (4096) bytes, physically contiguous, 256-byte aligned:
 *     HCCA 256, 48 endpoint descriptors 768, 128 transfer descriptors 2048, 128 setup packets 1024;
 *   one struct ohci (3 KB on PowerPC), static or allocated by the glue once.
 * RAM per device: nothing here is allocated. An open endpoint takes one of the 48 endpoint descriptors
 * and one of the 128 transfer descriptors (its empty tail), 16 + 16 + 8 bytes of the block above.
 *
 * Interrupts: ohci_interrupt() only reads the status, turns the controller's master interrupt enable off
 * and reports what is pending. ohci_process() (task level) does the work and turns it on again.
 * Nothing is ever allocated. One task must do all calls except ohci_interrupt().
 */
#ifndef COPLAND_OHCI_CORE_H
#define COPLAND_OHCI_CORE_H

#include "usb_hcd.h"

/* Operational registers (OpenHCI 1.0a chapter 7), byte offsets. */
#define OHCI_REVISION           0x00u
#define OHCI_CONTROL            0x04u
#define OHCI_COMMAND_STATUS     0x08u
#define OHCI_INTERRUPT_STATUS   0x0Cu
#define OHCI_INTERRUPT_ENABLE   0x10u
#define OHCI_INTERRUPT_DISABLE  0x14u
#define OHCI_HCCA               0x18u
#define OHCI_PERIOD_CURRENT_ED  0x1Cu
#define OHCI_CONTROL_HEAD_ED    0x20u
#define OHCI_CONTROL_CURRENT_ED 0x24u
#define OHCI_BULK_HEAD_ED       0x28u
#define OHCI_BULK_CURRENT_ED    0x2Cu
#define OHCI_DONE_HEAD          0x30u
#define OHCI_FM_INTERVAL        0x34u
#define OHCI_FM_REMAINING       0x38u
#define OHCI_FM_NUMBER          0x3Cu
#define OHCI_PERIODIC_START     0x40u
#define OHCI_LS_THRESHOLD       0x44u
#define OHCI_RH_DESCRIPTOR_A    0x48u
#define OHCI_RH_DESCRIPTOR_B    0x4Cu
#define OHCI_RH_STATUS          0x50u
#define OHCI_RH_PORT_STATUS     0x54u   /* + 4 * (port - 1) */

#define OHCI_DMA_SIZE      4096u
#define OHCI_MAX_ENDPOINTS 48u
#define OHCI_MAX_TDS       128u
#define OHCI_MAX_PORTS     15u

#define OHCI_SYNC_FOR_CARD 1u   /* the CPU wrote; the card is about to read */
#define OHCI_SYNC_FOR_CPU  2u   /* the card wrote; the CPU is about to read */

typedef struct ohci_platform {
    void *context;
    /* Register access by byte offset. Values are CPU values: on PowerPC these use lwbrx/stwbrx. */
    uint32_t (*read32)(void *context, uint32_t offset);
    void     (*write32)(void *context, uint32_t offset, uint32_t value);
    /* Memory barrier and, where the bus is not coherent, cache write-back or invalidate. */
    void     (*sync)(void *context, const volatile void *address, uint32_t length, uint32_t direction);
    void     (*delay_us)(void *context, uint32_t microseconds);
} ohci_platform;

/* What ohci_interrupt() found. */
#define OHCI_IRQ_DONE  1u   /* transfers finished */
#define OHCI_IRQ_PORT  2u   /* a root hub port changed */
#define OHCI_IRQ_ERROR 4u   /* unrecoverable error, scheduling overrun, or the card is gone */
#define OHCI_IRQ_OTHER 8u

typedef struct ohci_td_shadow {
    usb_request *request;
    uint32_t     length;
    uint8_t      state, flags, endpoint, next;
} ohci_td_shadow;

typedef struct ohci_endpoint {
    usb_request *first, *last;   /* pending requests, oldest first */
    uint32_t     type, direction_in, max_packet;
    uint8_t      used, halted, head, tail, period, phase;
} ohci_endpoint;

typedef struct ohci {
    ohci_platform    platform;
    usb_hc_ops       ops;       /* for the bus layer; the context is this structure */
    uint8_t         *dma;
    uint32_t         dma_bus;
    uint32_t         dead;      /* card removed or unrecoverable error */
    uint32_t         operational;
    uint32_t         port_count;
    uint32_t         port_change;
    uint32_t         global_power_ports;     /* ports the hub's global power switch feeds: bit 1..15 */
    uint32_t         control_value;          /* HcControl as we last wrote it */
    uint32_t         free_tds;
    uint32_t         scheduling_overruns;
    uint32_t         bad_done_entries;       /* done queue entries that were not ours */
    usb_request     *complete_first, *complete_last;
    ohci_endpoint    endpoints[OHCI_MAX_ENDPOINTS];
    ohci_td_shadow   tds[OHCI_MAX_TDS];
} ohci;

/*
 * Take the controller over from the firmware, reset it and the bus, and start it (OpenHCI 1.0a 5.1.1).
 * dma is a zeroable block of at least OHCI_DMA_SIZE bytes with bus address dma_bus (256-byte aligned).
 */
usb_result ohci_init(ohci *hc, const ohci_platform *platform, void *dma, uint32_t dma_bus, uint32_t dma_size);
/* Interrupts off, bus in reset, pending requests end with USB_ERR_ABORTED. */
void       ohci_shutdown(ohci *hc);
/* The card has been removed: no register is touched again, pending requests end with USB_ERR_GONE. */
void       ohci_card_removed(ohci *hc);
/* Interrupt handler entry. 0: not our interrupt. Otherwise OHCI_IRQ_* bits; call ohci_process() soon. */
uint32_t   ohci_interrupt(ohci *hc);
/* Task level. Also safe to call when no interrupt happened (polling). */
void       ohci_process(ohci *hc);

#endif /* COPLAND_OHCI_CORE_H */
