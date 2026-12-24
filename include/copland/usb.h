/*
 * usb.h: the USB words shared by programs, plug-ins, the bus layer and the host controller cores:
 * results, speeds, standard descriptors and requests (USB 2.0 chapter 9), hub requests (USB 2.0
 * chapter 11) and the transfer request. Isochronous transfers are not part of this system.
 *
 * Byte order: everything USB puts on the wire is little-endian and the PowerPC is big-endian. The
 * descriptor types below are therefore made of bytes only (no padding, no byte order), and multi-byte
 * fields are read with usb_le16(). The same holds for setup packets (usb_setup_fill).
 */
#ifndef COPLAND_USB_H
#define COPLAND_USB_H

#include <stddef.h>
#include <stdint.h>

typedef enum usb_result {
    USB_OK = 0,
    USB_PENDING,            /* submitted, not finished */
    USB_ERR_STALL,          /* the endpoint answered STALL */
    USB_ERR_NO_RESPONSE,    /* the device did not answer (also: it was just unplugged) */
    USB_ERR_TRANSMISSION,   /* CRC, bit stuffing, PID or data toggle error */
    USB_ERR_OVERRUN,        /* more data than asked for, or the controller could not keep up */
    USB_ERR_SHORT,          /* less data than asked for and USB_XFER_SHORT_OK not set */
    USB_ERR_HALTED,         /* the endpoint is halted: clear the halt first */
    USB_ERR_ABORTED,        /* cancelled by the caller */
    USB_ERR_GONE,           /* the device or the card was removed */
    USB_ERR_TIMEOUT,
    USB_ERR_NO_MEMORY,      /* no memory, or no free endpoint or transfer descriptor */
    USB_ERR_INVALID,        /* a bad argument */
    USB_ERR_HOST,           /* the host controller failed */
    USB_ERR_PROTOCOL,       /* a descriptor or an answer that breaks the specification */
    USB_ERR_POWER           /* the port cannot supply what the device needs */
} usb_result;

typedef enum usb_speed { USB_SPEED_FULL = 0, USB_SPEED_LOW = 1 } usb_speed;

/* Transfer types, the values of bmAttributes bits 0..1 (USB 2.0 table 9-13). */
#define USB_TYPE_CONTROL     0u
#define USB_TYPE_ISOCHRONOUS 1u     /* refused */
#define USB_TYPE_BULK        2u
#define USB_TYPE_INTERRUPT   3u

#define USB_DIR_OUT          0x00u
#define USB_DIR_IN           0x80u

/* bmRequestType (USB 2.0 table 9-2) */
#define USB_RT_STANDARD      0x00u
#define USB_RT_CLASS         0x20u
#define USB_RT_DEVICE        0x00u
#define USB_RT_INTERFACE     0x01u
#define USB_RT_ENDPOINT      0x02u
#define USB_RT_OTHER         0x03u  /* a hub's port */

/* bRequest (USB 2.0 table 9-4) */
#define USB_REQ_GET_STATUS        0u
#define USB_REQ_CLEAR_FEATURE     1u
#define USB_REQ_SET_FEATURE       3u
#define USB_REQ_SET_ADDRESS       5u
#define USB_REQ_GET_DESCRIPTOR    6u
#define USB_REQ_SET_DESCRIPTOR    7u
#define USB_REQ_GET_CONFIGURATION 8u
#define USB_REQ_SET_CONFIGURATION 9u
#define USB_REQ_GET_INTERFACE     10u
#define USB_REQ_SET_INTERFACE     11u

#define USB_FEATURE_ENDPOINT_HALT 0u

#define USB_DESC_DEVICE        1u
#define USB_DESC_CONFIGURATION 2u
#define USB_DESC_STRING        3u
#define USB_DESC_INTERFACE     4u
#define USB_DESC_ENDPOINT      5u
#define USB_DESC_HUB           0x29u

#define USB_CLASS_HID          3u
#define USB_CLASS_MASS_STORAGE 8u
#define USB_CLASS_HUB          9u

#define USB_DEVICE_DESC_SIZE    18u
#define USB_CONFIG_DESC_SIZE    9u
#define USB_INTERFACE_DESC_SIZE 9u
#define USB_ENDPOINT_DESC_SIZE  7u

typedef struct usb_device_desc {            /* USB 2.0 table 9-8 */
    uint8_t bLength, bDescriptorType;
    uint8_t bcdUSB[2];
    uint8_t bDeviceClass, bDeviceSubClass, bDeviceProtocol, bMaxPacketSize0;
    uint8_t idVendor[2], idProduct[2], bcdDevice[2];
    uint8_t iManufacturer, iProduct, iSerialNumber, bNumConfigurations;
} usb_device_desc;

typedef struct usb_config_desc {            /* table 9-10; bMaxPower counts 2 mA */
    uint8_t bLength, bDescriptorType;
    uint8_t wTotalLength[2];
    uint8_t bNumInterfaces, bConfigurationValue, iConfiguration, bmAttributes, bMaxPower;
} usb_config_desc;

#define USB_CONFIG_SELF_POWERED  0x40u
#define USB_CONFIG_REMOTE_WAKEUP 0x20u

typedef struct usb_interface_desc {         /* table 9-12 */
    uint8_t bLength, bDescriptorType, bInterfaceNumber, bAlternateSetting, bNumEndpoints;
    uint8_t bInterfaceClass, bInterfaceSubClass, bInterfaceProtocol, iInterface;
} usb_interface_desc;

typedef struct usb_endpoint_desc {          /* table 9-13 */
    uint8_t bLength, bDescriptorType, bEndpointAddress, bmAttributes;
    uint8_t wMaxPacketSize[2];
    uint8_t bInterval;
} usb_endpoint_desc;

typedef struct usb_hub_desc {               /* table 11-13, for hubs of up to 15 ports */
    uint8_t bDescLength, bDescriptorType, bNbrPorts;
    uint8_t wHubCharacteristics[2];
    uint8_t bPwrOn2PwrGood;                 /* counts 2 ms */
    uint8_t bHubContrCurrent;
    uint8_t variable[4];                    /* DeviceRemovable, PortPwrCtrlMask */
} usb_hub_desc;

/* Hub and port features (USB 2.0 table 11-17). A change feature's number is its bit in the status word. */
#define USB_PORT_CONNECTION       0u
#define USB_PORT_ENABLE           1u
#define USB_PORT_SUSPEND          2u
#define USB_PORT_OVER_CURRENT     3u
#define USB_PORT_RESET            4u
#define USB_PORT_POWER            8u
#define USB_PORT_LOW_SPEED        9u
#define USB_C_PORT_CONNECTION     16u
#define USB_C_PORT_ENABLE         17u
#define USB_C_PORT_SUSPEND        18u
#define USB_C_PORT_OVER_CURRENT   19u
#define USB_C_PORT_RESET          20u
#define USB_C_HUB_LOCAL_POWER     0u     /* hub features have their own numbers */
#define USB_C_HUB_OVER_CURRENT    1u

/* A port status word as used here: wPortStatus in bits 0..15, wPortChange in bits 16..31. */
#define USB_PORT_BIT(feature)     (1ul << (feature))

#define USB_PAGE_SIZE 4096u         /* the page of an OpenHCI buffer, and of the PowerPC */

/* Transfer flags (usb_request.flags). */
#define USB_XFER_SHORT_OK    1u      /* IN: fewer bytes than asked for is success */
#define USB_XFER_ZERO_PACKET 2u      /* OUT: end with a zero-length packet when length is a multiple of the packet size */

struct usb_request;
typedef void (*usb_complete)(struct usb_request *request);

/*
 * One transfer. The caller owns it and the data until `done` is called; it may submit it again from
 * inside `done`. The buffer is given by bus address: either one contiguous block (pages == NULL, bus is
 * its address) or a list of 4 KB pages (pages[i] is the bus address of page i, bus is the offset of the
 * first byte inside pages[0]), which is what a locked virtual buffer is. The host controller core never
 * touches the data itself; making it coherent for the card is the caller's business.
 */
typedef struct usb_request {
    uint32_t        bus;
    const uint32_t *pages;
    uint32_t        length;
    uint32_t        flags;
    uint8_t         setup[8];       /* control transfers only; wLength must equal length */
    usb_complete    done;
    void           *context;
    /* result */
    usb_result      result;
    uint32_t        actual;         /* bytes moved */
    /* private to the host controller core: zero before the first submit */
    struct usb_request *next;
    uint32_t        state;
} usb_request;

static inline uint32_t usb_le16(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static inline void usb_put_le16(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)(value & 0xFFu);
    p[1] = (uint8_t)((value >> 8) & 0xFFu);
}

static inline void usb_setup_fill(uint8_t setup[8], uint32_t request_type, uint32_t request,
                                  uint32_t value, uint32_t index, uint32_t length)
{
    setup[0] = (uint8_t)(request_type & 0xFFu);
    setup[1] = (uint8_t)(request & 0xFFu);
    usb_put_le16(setup + 2, value);
    usb_put_le16(setup + 4, index);
    usb_put_le16(setup + 6, length);
}

/*
 * Walk a configuration descriptor. *offset starts at 0 and moves past one descriptor per call; returns
 * NULL at the end or at a descriptor whose length does not fit.
 */
static inline const uint8_t *usb_next_descriptor(const uint8_t *config, uint32_t length, uint32_t *offset)
{
    const uint8_t *d;
    if (*offset >= length || length - *offset < 2u)
        return NULL;
    d = config + *offset;
    if (d[0] < 2u || d[0] > length - *offset)
        return NULL;
    *offset += d[0];
    return d;
}

#endif /* COPLAND_USB_H */
