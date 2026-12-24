/*
 * usb_server.h: what USBServer does, without the operating system: the buses, the devices and their
 * registry nodes, the clients' opens and transfers. usb_server_d11e4.c puts it on D11E4; the host test
 * puts it on stand-ins. One task makes all calls, so there are no locks.
 *
 * RAM: one struct usb_server (about 6 KB); per card one page (bus block) plus what the plug-in takes; per
 * device what usb_core takes; per transfer in flight one buffer of USB_SLOT_SIZE, allocated when first
 * needed and returned when no device is left.
 */
#ifndef COPLAND_USB_SERVER_H
#define COPLAND_USB_SERVER_H

#include "usb_core.h"
#include "usb_msg.h"
#include "usb_plugin.h"

#define USB_SERVER_BUSES    2u
#define USB_SERVER_DEVICES  32u
#define USB_SERVER_OPENS    32u
#define USB_SERVER_SLOTS    16u
#define USB_SERVER_RECORDS  64u      /* requests with a controller: 16 slots, 32 hubs, control */
#define USB_NODE_INTERFACES 8u       /* registry nodes per device */
#define USB_SLOT_SIZE       (USB_BUFFER_HEADER + USB_MAX_DATA)

/* One registry node: one interface of one device. */
typedef struct usb_node_info {
    USBDeviceID id;
    uint32_t    bus, address, interface_number;
    uint32_t    vendor, product;
    uint32_t    interface_class, interface_subclass, interface_protocol;
} usb_node_info;

typedef struct usb_server_system {
    void *context;
    void *(*allocate)(void *context, uint32_t size);
    void  (*release)(void *context, void *memory);
    void  (*delay_ms)(void *context, uint32_t milliseconds);
    uint32_t (*now_ms)(void *context);                       /* wraps */
    void  (*reply)(void *context, uint32_t message, const void *reply, uint32_t size);
    /* 0 and *node on success. node_key is the value given to usb_server_attach. */
    int   (*node_add)(void *context, uint32_t node_key, const usb_node_info *info, void **node);
    void  (*node_remove)(void *context, void *node);
    /* Start (watch != 0) or stop telling usb_server_process_died about a process. */
    void  (*watch)(void *context, uint32_t process, int watch);
    /* May this process stop every card (QUIESCE)? Only the one that stops the machine. */
    int   (*may_quiesce)(void *context, uint32_t process);
} usb_server_system;

struct usb_server;

typedef struct usb_server_bus {
    struct usb_server      *server;
    const usb_plugin_table *plugin;      /* NULL: slot free */
    uintptr_t               card;        /* the plug-in's handle: an address in the host tests */
    uint32_t                node_key;
    uint32_t                number;
    usb_dma_block           dma;
    usb_hc_ops              ops;         /* the bus layer's view of the plug-in */
    usb_bus                 bus;
} usb_server_bus;

typedef struct usb_server_device {
    usb_device     *device;             /* NULL: slot free */
    usb_server_bus *bus;
    uint32_t        generation;
    uint32_t        nodes;
    void           *node[USB_NODE_INTERFACES];
} usb_server_device;

typedef struct usb_server_open {
    uint32_t process;                   /* 0: slot free */
    uint32_t generation;
    uint32_t id;                        /* what was opened; no longer found when the device left */
} usb_server_open;

typedef struct usb_server_slot {
    struct usb_server *server;
    usb_dma_block      block;           /* block.cpu == NULL: none */
    usb_server_bus    *bus;             /* where the block came from */
    usb_request        request;
    usb_device        *device;
    uint32_t           busy, message, open, endpoint, reply_room, direction_in, deadline, timed_out;
} usb_server_slot;

typedef struct usb_server {
    usb_server_system system;
    uint32_t          quiesced;
    uint32_t          generation;
    usb_server_bus    buses[USB_SERVER_BUSES];
    usb_server_device devices[USB_SERVER_DEVICES];
    usb_server_open   opens[USB_SERVER_OPENS];
    usb_server_slot   slots[USB_SERVER_SLOTS];
} usb_server;

void       usb_server_init(usb_server *server, const usb_server_system *system);
/* A card: opens it through the plug-in, starts its bus and looks at the ports. */
usb_result usb_server_attach(usb_server *server, const usb_plugin_table *plugin, uintptr_t entry, uintptr_t queue,
                             uintptr_t irq_value, uint32_t node_key);
/* The card with this node_key is leaving. removed != 0: it is already gone. */
void       usb_server_detach(usb_server *server, uint32_t node_key, int removed);
/* One request of a client. */
void       usb_server_message(usb_server *server, uint32_t message, uint32_t process, const void *contents,
                              uint32_t size, uint32_t reply_size);
/* On an interrupt and about twice a second. */
void       usb_server_poll(usb_server *server);
void       usb_server_process_died(usb_server *server, uint32_t process);
/* Every transfer ends, every node goes, every controller stops. */
void       usb_server_shutdown(usb_server *server);

/* usb_proxy.c: the usb_hc_ops of a server bus. */
void       usb_proxy_init(usb_server_bus *bus);

#endif /* COPLAND_USB_SERVER_H */
