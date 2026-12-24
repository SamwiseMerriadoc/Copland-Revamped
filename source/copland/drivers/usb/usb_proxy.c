/*
 * usb_proxy.c: USBServer's side of the plug-in boundary (usb_plugin.h): a usb_hc_ops that calls the
 * plug-in's table, and the way back for completed requests. Every submit goes through here, so the bus
 * layer's own callbacks run in the server's fragment.
 */
#include "usb_server.h"

static usb_proxy_record records[USB_SERVER_RECORDS];

static uintptr_t proxy_complete(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d)
{
    usb_request *request = (usb_request *)a;
    usb_proxy_record *record = (usb_proxy_record *)request->context;
    usb_complete done = record->done;
    (void)b;
    (void)c;
    (void)d;
    request->done = done;
    request->context = record->context;
    record->done = NULL;                /* free before the call: it may submit again */
    done(request);
    return 0u;
}

/* Data, not code, holds the address: on D11E4 that makes it a transition vector. Not const, so that the
 * compiler reads it from memory. */
usb_plugin_call usb_proxy_completion = proxy_complete;

#define BUS        usb_server_bus *bus = (usb_server_bus *)hc
#define CALL(entry, a, b, c) USB_CALL(bus->plugin->entry, bus->card, (uintptr_t)(a), (uintptr_t)(b), (uintptr_t)(c))

static uint32_t port_count(void *hc)
{
    BUS;
    return (uint32_t)CALL(port_count, 0, 0, 0);
}

static uint32_t port_status(void *hc, uint32_t port)
{
    BUS;
    return (uint32_t)CALL(port_status, port, 0, 0);
}

static void port_feature(void *hc, uint32_t port, uint32_t feature, int set)
{
    BUS;
    (void)CALL(port_feature, port, feature, set != 0 ? 1 : 0);
}

static usb_result endpoint_open(void *hc, const usb_endpoint_params *params, uint32_t *endpoint)
{
    BUS;
    return (usb_result)CALL(endpoint_open, params, endpoint, 0);
}

static void endpoint_close(void *hc, uint32_t endpoint, usb_result why)
{
    BUS;
    (void)CALL(endpoint_close, endpoint, why, 0);
}

static usb_result submit(void *hc, uint32_t endpoint, usb_request *request)
{
    BUS;
    usb_proxy_record *record = NULL;
    usb_complete done = request->done;
    void *context = request->context;
    usb_result result;
    uint32_t i;

    for (i = 0u; i < USB_SERVER_RECORDS; i++)
        if (records[i].done == NULL) {
            record = &records[i];
            break;
        }
    if (record == NULL || done == NULL)
        return USB_ERR_NO_MEMORY;
    record->complete = usb_proxy_completion;
    record->done = done;
    record->context = context;
    request->context = record;
    result = (usb_result)CALL(submit, endpoint, request, 0);
    if (result != USB_OK) {
        request->done = done;
        request->context = context;
        record->done = NULL;
    }
    return result;
}

static void abort_all(void *hc, uint32_t endpoint, usb_result why)
{
    BUS;
    (void)CALL(abort, endpoint, why, 0);
}

static usb_result reset_halt(void *hc, uint32_t endpoint)
{
    BUS;
    return (usb_result)CALL(reset_halt, endpoint, 0, 0);
}

static void process(void *hc)
{
    BUS;
    (void)CALL(process, 0, 0, 0);
}

static uint32_t take_port_change(void *hc)
{
    BUS;
    return (uint32_t)CALL(take_port_change, 0, 0, 0);
}

static uint32_t alive(void *hc)
{
    BUS;
    return (uint32_t)CALL(alive, 0, 0, 0);
}

void usb_proxy_init(usb_server_bus *bus)
{
    bus->ops.port_count = port_count;
    bus->ops.port_status = port_status;
    bus->ops.port_feature = port_feature;
    bus->ops.endpoint_open = endpoint_open;
    bus->ops.endpoint_close = endpoint_close;
    bus->ops.submit = submit;
    bus->ops.abort = abort_all;
    bus->ops.reset_halt = reset_halt;
    bus->ops.process = process;
    bus->ops.take_port_change = take_port_change;
    bus->ops.alive = alive;
}
