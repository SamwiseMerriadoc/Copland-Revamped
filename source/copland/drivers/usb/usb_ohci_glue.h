/*
 * usb_ohci_glue.h: what the OpenHCI plug-in needs from the machine, between its table (usb_ohci_table.c,
 * portable) and D11E4 (usb_ohci_d11e4.c, or the host test).
 */
#ifndef COPLAND_USB_OHCI_GLUE_H
#define COPLAND_USB_OHCI_GLUE_H

#include "ohci_core.h"
#include "usb_plugin.h"

#define USB_OHCI_CARDS 2u

typedef struct usb_ohci_card {
    ohci      hc;
    uint32_t  used;
    uint32_t  irq_installed;
    uintptr_t queue, irq_value;     /* where the interrupt is told */
    volatile uint32_t mail;         /* usb_mailbox.h; not reset on reuse: a notification may be queued */
    usb_dma_block block;            /* the controller core's page */
    void     *glue;                 /* the machine's */
} usb_ohci_card;

/* Find the card's registers, switch its memory and bus master access on, fill in platform. 0: done. */
int        usb_glue_open(usb_ohci_card *card, uintptr_t entry, ohci_platform *platform);
/* Undo it. removed: the card is gone. */
void       usb_glue_close(usb_ohci_card *card, int removed);
/* Contiguous, page aligned, resident memory the card can reach. */
usb_result usb_glue_dma_allocate(usb_ohci_card *card, uint32_t size, usb_dma_block *block);
void       usb_glue_dma_free(usb_ohci_card *card, usb_dma_block *block);
/* After ohci_init(); 0: the handler is installed and enabled. */
int        usb_glue_interrupt_start(usb_ohci_card *card);
void       usb_glue_interrupt_stop(usb_ohci_card *card);

#endif /* COPLAND_USB_OHCI_GLUE_H */
