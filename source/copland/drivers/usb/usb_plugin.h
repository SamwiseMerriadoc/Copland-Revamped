/*
 * usb_plugin.h: the boundary between USBServer and a host controller plug-in (USBOHCIPlugIn). They are two
 * code fragments, so every call across is a CFM transition vector: the plug-in's table is data (the loader
 * makes transition vectors of it), and the server calls through it with USBCallTVector, which switches the
 * table of contents. All entries take and return machine words, so one calling stub serves them all.
 *
 * Inside one fragment function pointers are plain code addresses (the "code_addresses" key of elf2pef).
 * A host build (USB_HOST) has one program, so the calls are plain calls and the whole path can be tested.
 */
#ifndef COPLAND_USB_PLUGIN_H
#define COPLAND_USB_PLUGIN_H

#include "usb_hcd.h"

#define USB_PLUGIN_VERSION 1u

typedef uintptr_t (*usb_plugin_call)(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d);

#ifdef USB_HOST
#define USB_CALL(f, a, b, c, d) ((f)((a), (b), (c), (d)))
#else
uintptr_t USBCallTVector(uintptr_t tvector, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d);
#define USB_CALL(f, a, b, c, d) USBCallTVector((uintptr_t)(f), (a), (b), (c), (d))
#endif

/*
 * What the server puts into usb_request.context before it hands a request to the plug-in, which takes
 * usb_request.done for itself. The plug-in's completion calls `complete` (a transition vector into the
 * server) with the request.
 */
typedef struct usb_proxy_record {
    usb_plugin_call complete;
    usb_complete    done;       /* the bus layer's own, for the server to call */
    void           *context;
} usb_proxy_record;

/* A block the card can reach: contiguous, page aligned, resident. */
typedef struct usb_dma_block {
    uint8_t *cpu;
    uint32_t bus;
    uint32_t cookie;            /* the plug-in's */
} usb_dma_block;

typedef struct usb_plugin_table {
    uint32_t        version;
    /* (registry entry of the card, server queue, value to post) -> card, 0 on failure. On an interrupt
     * the plug-in does NotifyKernelQueue(queue, value, word, 0), with one such notification outstanding
     * per card: word points to its mailbox (usb_mailbox.h), which the server empties with usb_mail_take()
     * when it has taken the notification, before it handles the card. */
    usb_plugin_call open;
    /* (card, removed, keep). removed: the hardware is gone, no register is touched from now on; every
     * request ends. keep: only that, the card stays for the endpoint closes that follow. */
    usb_plugin_call close;
    usb_plugin_call dma_allocate;       /* (card, size, usb_dma_block *) -> usb_result */
    usb_plugin_call dma_free;           /* (card, usb_dma_block *) */
    usb_plugin_call port_count;         /* (card) */
    usb_plugin_call port_status;        /* (card, port) */
    usb_plugin_call port_feature;       /* (card, port, feature, set) */
    usb_plugin_call endpoint_open;      /* (card, params, endpoint *) */
    usb_plugin_call endpoint_close;     /* (card, endpoint, why) */
    usb_plugin_call submit;             /* (card, endpoint, request) */
    usb_plugin_call abort;              /* (card, endpoint, why) */
    usb_plugin_call reset_halt;         /* (card, endpoint) */
    usb_plugin_call process;            /* (card) */
    usb_plugin_call take_port_change;   /* (card) */
    usb_plugin_call alive;              /* (card) */
} usb_plugin_table;

#endif /* COPLAND_USB_PLUGIN_H */
