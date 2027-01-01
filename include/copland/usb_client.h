/*
 * usb_client.h: the calls of USBLib, for class drivers and programs. The server (USBServer) does the
 * work; a call here is one message to it, and data travels by value in that message.
 *
 * Buffers. Every call that moves data takes a buffer of USB_BUFFER_SIZE(length) bytes, 4-byte aligned;
 * the data is at USB_BUFFER_DATA(buffer) and the bytes before it belong to the library. The card never
 * reads or writes the caller's memory, so a program may quit or crash with a transfer on its way.
 *
 * Names. A USBDeviceID names one interface of one plugged-in device; USB_WHOLE_DEVICE(id) names the
 * device. An id is not used again after the device left. Open gives a handle that only the caller's
 * process may use; an interface has one user at a time. Hubs cannot be opened.
 *
 * Results are usb_result values (usb.h), USB_OK = 0. A negative value is the kernel's own error.
 */
#ifndef COPLAND_USB_CLIENT_H
#define COPLAND_USB_CLIENT_H

#include "usb.h"

typedef uint32_t USBDeviceID;
typedef uint32_t USBHandle;

#define USB_WHOLE_DEVICE(id)    ((id) | 0xFFu)
#define USB_MAX_DATA            16384u      /* of one message; USBTransfer splits longer ones */
/* What a program outside the kernel's address space may SEND at a time: D11E4's kernel never answers a message
 * by value of more than 4096 bytes from there, and the request takes 32 of them (emulator, pm7500 and pmg3dt: 4064
 * data bytes return, 4065 hang). */
#define USB_PROGRAM_DATA        4064u
#define USB_BUFFER_HEADER       48u
#define USB_BUFFER_SIZE(length) (USB_BUFFER_HEADER + (length))
#define USB_BUFFER_DATA(buffer) ((void *)((uint8_t *)(buffer) + USB_BUFFER_HEADER))
#define USB_DEFAULT_TIMEOUT     0u

typedef struct USBDeviceInfo {
    USBDeviceID id;
    USBDeviceID hub;            /* whole-device id of the hub above, 0 at a root port */
    uint32_t    bus, port, address, speed;
    uint32_t    vendor, product, release;
    uint32_t    device_class, device_subclass, device_protocol;
    uint32_t    interface_number, interface_class, interface_subclass, interface_protocol;
    uint32_t    endpoint_count;
    uint8_t     endpoint_address[8];
    uint8_t     endpoint_type[8];       /* USB_TYPE_* */
} USBDeviceInfo;

/* *count is the number of interfaces there are, also when more than max. */
int32_t USBGetDeviceList(USBDeviceID *ids, uint32_t max, uint32_t *count);
int32_t USBGetDeviceInfo(USBDeviceID id, USBDeviceInfo *info);
/* The configuration descriptor as the device sent it; *actual is its whole length. */
int32_t USBGetConfiguration(USBDeviceID id, void *buffer, uint32_t length, uint32_t *actual);

int32_t USBOpen(USBDeviceID id, USBHandle *handle);
/* Ends what the handle has pending. */
int32_t USBClose(USBHandle handle);

typedef struct USBControlRequest {
    uint32_t request_type, request, value, index;  /* the setup packet's fields (USB 2.0 9.3) */
    uint32_t length;                                /* <= USB_MAX_DATA */
    uint32_t timeout_ms;                            /* 0: 5 seconds */
} USBControlRequest;

/* A control transfer on endpoint 0. Refused: SET_ADDRESS, SET_CONFIGURATION,
 * SET_INTERFACE and clearing an endpoint halt (use USBClearStall). (No routine of this library has more
 * than eight word arguments: more would go on the stack across the library boundary.) */
int32_t USBControl(USBHandle handle, const USBControlRequest *request, void *buffer, uint32_t *actual);
/* Bulk or interrupt, as the endpoint is; waits. flags: USB_XFER_*. timeout_ms 0: for ever. */
int32_t USBTransfer(USBHandle handle, uint32_t endpoint, void *buffer, uint32_t length, uint32_t flags,
                    uint32_t timeout_ms, uint32_t *actual);
int32_t USBClearStall(USBHandle handle, uint32_t endpoint);
int32_t USBAbort(USBHandle handle, uint32_t endpoint);

/* The same without waiting: the kernel notification (Kernel.h KernelNotification) is given when the
 * transfer ended; then USBResult reads it. The buffer is the server's until then. length <= USB_MAX_DATA. */
int32_t USBSubmit(USBHandle handle, uint32_t endpoint, void *buffer, uint32_t length, uint32_t flags,
                  uint32_t timeout_ms, const void *notification);
int32_t USBResult(const void *buffer, uint32_t *actual);

/* Stop every USB controller, for restart and shut down. USB is not usable afterwards. */
int32_t USBQuiesce(void);

#endif /* COPLAND_USB_CLIENT_H */
