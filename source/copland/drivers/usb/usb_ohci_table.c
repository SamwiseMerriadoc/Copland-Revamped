/*
 * usb_ohci_table.c: the OpenHCI plug-in as USBServer sees it (usb_plugin.h): ohci_core behind
 * ThePluginDispatchTable.
 */
#include "usb_ohci_glue.h"

static usb_ohci_card cards[USB_OHCI_CARDS];

#define CARD usb_ohci_card *card = (usb_ohci_card *)a
#define UNUSED3 (void)b; (void)c; (void)d

/* The controller core calls this; the server's own completion is in another fragment. */
static void done_over_there(usb_request *request)
{
    usb_proxy_record *record = (usb_proxy_record *)request->context;
    (void)USB_CALL(record->complete, (uintptr_t)request, 0u, 0u, 0u);
}

static uintptr_t plugin_open(uintptr_t entry, uintptr_t queue, uintptr_t irq_value, uintptr_t d)
{
    usb_ohci_card *card = NULL;
    ohci_platform platform;
    uint32_t i;
    (void)d;

    for (i = 0u; i < USB_OHCI_CARDS; i++)
        if (cards[i].used == 0u) {
            card = &cards[i];
            break;
        }
    if (card == NULL)
        return 0u;
    card->queue = queue;
    card->irq_value = irq_value;
    card->irq_installed = 0u;
    card->block.cpu = NULL;
    card->glue = NULL;
    if (usb_glue_open(card, entry, &platform) != 0)
        return 0u;
    if (usb_glue_dma_allocate(card, OHCI_DMA_SIZE, &card->block) == USB_OK) {
        if (ohci_init(&card->hc, &platform, card->block.cpu, card->block.bus, OHCI_DMA_SIZE) == USB_OK) {
            card->used = 1u;
            if (usb_glue_interrupt_start(card) == 0)
                card->irq_installed = 1u;
            /* without an interrupt the server's poll still finds everything, only later */
            return (uintptr_t)card;
        }
        usb_glue_dma_free(card, &card->block);
    }
    usb_glue_close(card, 0);
    return 0u;
}

static uintptr_t plugin_close(uintptr_t a, uintptr_t removed, uintptr_t keep, uintptr_t d)
{
    CARD;
    (void)d;
    if (removed != 0u)
        ohci_card_removed(&card->hc);
    if (keep != 0u)
        return 0u;
    if (removed == 0u)
        ohci_shutdown(&card->hc);
    if (card->irq_installed != 0u)
        usb_glue_interrupt_stop(card);
    card->irq_installed = 0u;
    usb_glue_dma_free(card, &card->block);
    usb_glue_close(card, removed != 0u ? 1 : 0);
    card->used = 0u;
    return 0u;
}

static uintptr_t plugin_dma_allocate(uintptr_t a, uintptr_t size, uintptr_t block, uintptr_t d)
{
    CARD;
    (void)d;
    return (uintptr_t)usb_glue_dma_allocate(card, (uint32_t)size, (usb_dma_block *)block);
}

static uintptr_t plugin_dma_free(uintptr_t a, uintptr_t block, uintptr_t c, uintptr_t d)
{
    CARD;
    (void)c;
    (void)d;
    usb_glue_dma_free(card, (usb_dma_block *)block);
    return 0u;
}

static uintptr_t plugin_port_count(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d)
{
    CARD;
    UNUSED3;
    return card->hc.ops.port_count(&card->hc);
}

static uintptr_t plugin_port_status(uintptr_t a, uintptr_t port, uintptr_t c, uintptr_t d)
{
    CARD;
    (void)c;
    (void)d;
    return card->hc.ops.port_status(&card->hc, (uint32_t)port);
}

static uintptr_t plugin_port_feature(uintptr_t a, uintptr_t port, uintptr_t feature, uintptr_t set)
{
    CARD;
    card->hc.ops.port_feature(&card->hc, (uint32_t)port, (uint32_t)feature, set != 0u ? 1 : 0);
    return 0u;
}

static uintptr_t plugin_endpoint_open(uintptr_t a, uintptr_t params, uintptr_t endpoint, uintptr_t d)
{
    CARD;
    (void)d;
    return (uintptr_t)card->hc.ops.endpoint_open(&card->hc, (const usb_endpoint_params *)params,
                                                 (uint32_t *)endpoint);
}

static uintptr_t plugin_endpoint_close(uintptr_t a, uintptr_t endpoint, uintptr_t why, uintptr_t d)
{
    CARD;
    (void)d;
    card->hc.ops.endpoint_close(&card->hc, (uint32_t)endpoint, (usb_result)why);
    return 0u;
}

static uintptr_t plugin_submit(uintptr_t a, uintptr_t endpoint, uintptr_t request_address, uintptr_t d)
{
    CARD;
    usb_request *request = (usb_request *)request_address;
    (void)d;
    request->done = done_over_there;
    return (uintptr_t)card->hc.ops.submit(&card->hc, (uint32_t)endpoint, request);
}

static uintptr_t plugin_abort(uintptr_t a, uintptr_t endpoint, uintptr_t why, uintptr_t d)
{
    CARD;
    (void)d;
    card->hc.ops.abort(&card->hc, (uint32_t)endpoint, (usb_result)why);
    return 0u;
}

static uintptr_t plugin_reset_halt(uintptr_t a, uintptr_t endpoint, uintptr_t c, uintptr_t d)
{
    CARD;
    (void)c;
    (void)d;
    return (uintptr_t)card->hc.ops.reset_halt(&card->hc, (uint32_t)endpoint);
}

static uintptr_t plugin_process(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d)
{
    CARD;
    UNUSED3;
    ohci_process(&card->hc);
    return 0u;
}

static uintptr_t plugin_take_port_change(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d)
{
    CARD;
    UNUSED3;
    return card->hc.ops.take_port_change(&card->hc);
}

static uintptr_t plugin_alive(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d)
{
    CARD;
    UNUSED3;
    return card->hc.ops.alive(&card->hc);
}

/* Data: the loader makes transition vectors of the addresses. */
const usb_plugin_table ThePluginDispatchTable = {
    USB_PLUGIN_VERSION,
    plugin_open, plugin_close, plugin_dma_allocate, plugin_dma_free, plugin_port_count, plugin_port_status,
    plugin_port_feature, plugin_endpoint_open, plugin_endpoint_close, plugin_submit, plugin_abort,
    plugin_reset_halt, plugin_process, plugin_take_port_change, plugin_alive
};
