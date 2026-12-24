/*
 * usb_msg.h: the message between USBLib and USBServer. Both run on the same PowerPC, so the words are in
 * the machine's order. A request is the 32-byte usb_msg, followed by the data of an OUT transfer; the
 * reply is the 16-byte usb_reply, followed by the data of an IN transfer. In a client's buffer the
 * request starts at 16 and the reply at 32, so the data is at USB_BUFFER_HEADER (48) both ways; the
 * first 16 bytes are the library's.
 */
#ifndef COPLAND_USB_MSG_H
#define COPLAND_USB_MSG_H

#include "usb_client.h"

#define USB_MESSAGE_TYPE   0x00000002u  /* kernel message type: one bit, not the admin one (0x08000000) */
#define USB_MSG_VERSION    1u
#define USB_REQUEST_OFFSET 16u
#define USB_REPLY_OFFSET   32u
#define USB_REPLY_SIZE     16u

typedef enum usb_op {
    USB_OP_LIST = 1,        /* length: room for ids in bytes; reply value: count */
    USB_OP_INFO,            /* handle: id; data: USBDeviceInfo */
    USB_OP_CONFIG,          /* handle: id; data: configuration descriptor */
    USB_OP_OPEN,            /* handle: id; reply value: handle */
    USB_OP_CLOSE,
    USB_OP_CONTROL,         /* setup, length */
    USB_OP_TRANSFER,        /* arg: endpoint address */
    USB_OP_CLEAR_STALL,     /* arg: endpoint address */
    USB_OP_ABORT,           /* arg: endpoint address */
    USB_OP_QUIESCE
} usb_op;

typedef struct usb_msg {
    uint32_t version_op;    /* USB_MSG_VERSION << 16 | usb_op */
    uint32_t handle;
    uint32_t arg;
    uint32_t flags;
    uint32_t length;        /* bytes of data sent (OUT) or wanted (IN) */
    uint32_t timeout_ms;
    uint8_t  setup[8];
} usb_msg;

typedef struct usb_reply {
    uint32_t result;        /* usb_result */
    uint32_t actual;        /* bytes moved */
    uint32_t value;
    uint32_t reserved;
} usb_reply;

#endif /* COPLAND_USB_MSG_H */
