/*
 * usb_core.h: the bus logic above a host controller core: ports, enumeration, external hubs (USB 2.0
 * chapter 11), power per port, removal. It reaches the controller through usb_hc_ops and the system
 * through usb_platform.
 *
 * One task does all calls. Enumeration waits inside usb_bus_poll() while it polls the controller, so
 * callbacks of other transfers can run during it (they may submit, abort and clear halts; a nested
 * usb_bus_poll() returns at once). added/removed run in the same task.
 *
 * RAM per bus: struct usb_bus (about 300 bytes) and one DMA block of USB_BUS_DMA_SIZE (4096) bytes,
 * physically contiguous and coherent with the card.
 * RAM per device, taken when it is found and returned when it leaves:
 *   struct usb_device (about 100 bytes) + its configuration descriptor (wTotalLength, at most 3840,
 *   usually 25 to 100 bytes) + for a hub struct usb_hub (200 bytes);
 *   in the controller core one endpoint and one transfer descriptor per open pipe (no allocation).
 * At most USB_MAX_DEVICES devices per bus.
 */
#ifndef COPLAND_USB_CORE_H
#define COPLAND_USB_CORE_H

#include "usb_hcd.h"

#define USB_MAX_DEVICES    32u
#define USB_MAX_HUB_DEPTH  5u       /* external hubs one behind another */
#define USB_MAX_PORTS      15u
#define USB_CONFIG_MAX     3840u    /* with the status area the bus block is one page */
#define USB_BUS_DMA_SIZE   (USB_CONFIG_MAX + 8u * USB_MAX_DEVICES)
#define USB_CONTROL_TIMEOUT_MS 5000u    /* USB 2.0 9.2.6.1: the upper limit */

struct usb_bus;
struct usb_device;

typedef struct usb_port {
    struct usb_device *device;
    uint8_t            failed;          /* given up until the device is unplugged */
    uint8_t            over_current;    /* trips since the last successful enumeration */
    uint8_t            errors;          /* times the port disabled itself */
} usb_port;

typedef struct usb_hub {
    uint32_t    port_count;
    uint32_t    power_good_ms;
    uint32_t    self_powered;
    uint32_t    changes;                /* status change bitmap not yet handled: bit 0 the hub */
    uint32_t    pending;                /* the status request is with the controller */
    uint32_t    errors;
    uint32_t    trips;                  /* hub over-current since the last successful enumeration */
    uint32_t    endpoint;               /* address of the status change endpoint */
    usb_request status;
    usb_port    ports[USB_MAX_PORTS];
} usb_hub;

typedef struct usb_device {
    struct usb_bus    *bus;
    struct usb_device *parent;          /* the hub, or NULL at a root port */
    uint8_t            port, address, depth, slot;   /* depth: hubs between it and the root hub */
    uint8_t            gone, announced, configuration, reserved;
    usb_speed          speed;
    uint32_t           budget_ma;       /* what its port can supply */
    usb_device_desc    descriptor;
    uint8_t           *config;          /* the chosen configuration with everything in it */
    uint32_t           config_length;
    uint8_t            pipes[32];       /* controller endpoints: 0 control, number * 2 + in */
    usb_hub           *hub;             /* NULL unless a hub */
    void              *driver_data;     /* for the plug-in that takes the device */
} usb_device;

typedef enum usb_problem {
    USB_PROBLEM_ENUMERATION = 1,        /* the device cannot be talked to */
    USB_PROBLEM_OVER_CURRENT,
    USB_PROBLEM_NO_POWER,               /* needs more than the port supplies */
    USB_PROBLEM_TOO_DEEP,
    USB_PROBLEM_NO_RESOURCES,
    USB_PROBLEM_CONTROLLER              /* card removed or failed */
} usb_problem;

typedef struct usb_platform {
    void *context;
    void *(*allocate)(void *context, uint32_t size);
    void  (*release)(void *context, void *memory);
    void  (*delay_ms)(void *context, uint32_t milliseconds);
    void  (*added)(void *context, usb_device *device);
    void  (*removed)(void *context, usb_device *device);    /* the pointer is invalid afterwards */
    void  (*problem)(void *context, usb_problem what, usb_device *hub, uint32_t port);
} usb_platform;

typedef struct usb_bus {
    const usb_hc_ops *ops;
    void             *hc;
    usb_platform      platform;
    uint8_t          *dma;
    uint32_t          dma_bus;
    uint32_t          next_address;
    uint32_t          busy;
    uint32_t          dead;
    uint32_t          trips;            /* root hub over-current since the last successful enumeration */
    usb_device       *devices[USB_MAX_DEVICES];
    usb_port          root[USB_MAX_PORTS];
} usb_bus;

usb_result usb_bus_init(usb_bus *bus, const usb_hc_ops *ops, void *hc, const usb_platform *platform,
                        void *dma, uint32_t dma_bus, uint32_t dma_size);
/* Call after ohci_interrupt() reported work, and from time to time. */
void       usb_bus_poll(usb_bus *bus);
/* Every device is announced as removed. Not from inside a callback. */
void       usb_bus_shutdown(usb_bus *bus);

/* For plug-ins. A pipe is named by its bEndpointAddress; 0 is the default control pipe. */
usb_result usb_pipe_open(usb_device *device, const usb_endpoint_desc *endpoint);
void       usb_pipe_close(usb_device *device, uint32_t address);
usb_result usb_pipe_submit(usb_device *device, uint32_t address, usb_request *request);
void       usb_pipe_abort(usb_device *device, uint32_t address);
/* Cancels what is pending, sends ClearFeature(ENDPOINT_HALT), restarts at DATA0 (USB 2.0 9.4.5). */
usb_result usb_pipe_clear_halt(usb_device *device, uint32_t address);
/* A control transfer that waits for its end. buffer is a bus address. A short answer is success. */
usb_result usb_control(usb_device *device, uint32_t request_type, uint32_t request, uint32_t value,
                       uint32_t index, uint32_t buffer, uint32_t length, uint32_t *actual);

#endif /* COPLAND_USB_CORE_H */
