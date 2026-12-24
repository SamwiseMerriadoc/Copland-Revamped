/*
 * usb_hcd.h: the table of calls between the bus layer (usb_core.c) and a host controller core
 * (ohci_core.c). Every call is made at task level; none may be made from the interrupt handler.
 */
#ifndef COPLAND_USB_HCD_H
#define COPLAND_USB_HCD_H

#include "usb.h"

typedef struct usb_endpoint_params {
    uint32_t  device;           /* USB address, 0..127 */
    uint32_t  address;          /* bEndpointAddress: number, and USB_DIR_IN */
    uint32_t  type;             /* USB_TYPE_* */
    uint32_t  max_packet;
    uint32_t  interval;         /* interrupt endpoints: bInterval, milliseconds */
    usb_speed speed;
} usb_endpoint_params;

typedef struct usb_hc_ops {
    uint32_t   (*port_count)(void *hc);
    /* wPortStatus | wPortChange << 16. Ports count from 1; port 0 is the root hub itself (wHubStatus). */
    uint32_t   (*port_status)(void *hc, uint32_t port);
    /* SetPortFeature (set != 0) and ClearPortFeature, with the hub class feature numbers. */
    void       (*port_feature)(void *hc, uint32_t port, uint32_t feature, int set);
    usb_result (*endpoint_open)(void *hc, const usb_endpoint_params *params, uint32_t *endpoint);
    /* Cancels what is pending (USB_ERR_GONE or USB_ERR_ABORTED as given), then frees the endpoint. */
    void       (*endpoint_close)(void *hc, uint32_t endpoint, usb_result why);
    usb_result (*submit)(void *hc, uint32_t endpoint, usb_request *request);
    /* Cancels every request of the endpoint; their callbacks have run when it returns. */
    void       (*abort)(void *hc, uint32_t endpoint, usb_result why);
    /* After the device cleared the halt: data toggle back to DATA0, endpoint runs again. */
    usb_result (*reset_halt)(void *hc, uint32_t endpoint);
    void       (*process)(void *hc);            /* finished transfers: runs callbacks */
    uint32_t   (*take_port_change)(void *hc);   /* non-zero once after a root hub change */
    uint32_t   (*alive)(void *hc);              /* 0: the card is gone or has failed */
} usb_hc_ops;

#endif /* COPLAND_USB_HCD_H */
