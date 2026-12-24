/*
 * usb_msc.h: a USB mass storage unit, Bulk-Only Transport 1.0 with the SCSI transparent command set
 * (class 08h, subclass 06h, protocol 50h). Portable: it reaches the device through USBLib only, and the
 * surroundings provide the two functions at the end. Not reentrant: one caller at a time per unit.
 *
 * Section numbers are those of "USB Mass Storage Class Bulk-Only Transport" 1.0; SCSI command numbers
 * and sense codes are from SCSI-2/SBC.
 */
#ifndef COPLAND_USB_MSC_H
#define COPLAND_USB_MSC_H

#include "usb_client.h"

#define USB_MSC_BLOCK   512u
#define USB_MSC_CHUNK   65536u          /* bytes of one READ or WRITE command */

enum {                                  /* results */
    USB_MSC_OK = 0,
    USB_MSC_ERR_IO,                     /* the command failed, or its end is unclear */
    USB_MSC_ERR_GONE,                   /* the device was removed, or cannot be recovered */
    USB_MSC_ERR_PROTECTED,
    USB_MSC_ERR_NO_MEDIUM,
    USB_MSC_ERR_CHANGED,                /* the medium may be another one now */
    USB_MSC_ERR_RANGE
};

enum {                                  /* usb_msc_unit.state */
    USB_MSC_READY = 1,
    USB_MSC_EMPTY,                      /* no medium */
    USB_MSC_REFUSED,                    /* a device this driver does not handle; see reason */
    USB_MSC_CHANGED,
    USB_MSC_DEAD                        /* removed, or the reset recovery failed */
};

typedef struct usb_msc_unit {
    uint32_t    state;
    const char *reason;                 /* why the unit is not ready, plain English; NULL when ready */
    USBHandle   handle;
    uint32_t    interface_number, ep_in, ep_out;
    uint32_t    tag;
    uint32_t    blocks;                 /* 512-byte blocks */
    uint32_t    write_protected;
    uint32_t    sense_key, sense_code;  /* of the last REQUEST SENSE */
    void       *context;                /* for usb_msc_copy */
    uint8_t    *buffer;                 /* USB_BUFFER_SIZE(USB_MSC_CHUNK) bytes, 4-byte aligned */
    uint32_t    frame[(USB_BUFFER_HEADER + 32u) / 4u];      /* the command and the status wrapper */
    uint32_t    small[(USB_BUFFER_HEADER + 256u) / 4u];     /* short answers: read after the status */
} usb_msc_unit;

/*
 * Opens the interface and identifies the unit. The caller has cleared *unit and set buffer and context.
 * USB_MSC_OK: state is READY, or says why not (EMPTY, REFUSED). Anything else: nothing is left open.
 */
int32_t usb_msc_start(usb_msc_unit *unit, USBDeviceID id);
void usb_msc_stop(usb_msc_unit *unit);

/* count blocks from lba, as several commands when needed; the data passes through usb_msc_copy. */
int32_t usb_msc_read(usb_msc_unit *unit, uint32_t lba, uint32_t count);
int32_t usb_msc_write(usb_msc_unit *unit, uint32_t lba, uint32_t count);
int32_t usb_msc_flush(usb_msc_unit *unit);

/* ---- provided by the surroundings ---------------------------------------------------------------- */
void usb_msc_delay(uint32_t ms);
/* The next `bytes` of the request: from data to the caller (write == 0), or from the caller into data.
 * 0 on success. */
int32_t usb_msc_copy(void *context, int write, void *data, uint32_t bytes);

#endif /* COPLAND_USB_MSC_H */
