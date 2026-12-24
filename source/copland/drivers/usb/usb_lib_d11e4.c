/*
 * usb_lib_d11e4.c: USBLib (Mac OS Folder:System Libraries), how usb_lib.c reaches USBServer. The server's
 * object is in the Name Registry; on a Mac without the card there is no server and every call returns the
 * registry's error.
 */
#include "usb_d11e4.h"
#include "usb_lib.h"

static uint32_t server_object;

static OSStatus find_server(void)
{
    RegRef entry;
    uint32_t object = 0u, size = 4u;
    OSStatus err;

    if (server_object != 0u)
        return 0;
    err = RegLookupEntry(0u, NULL, USB_SERVER_NODE, &entry);
    if (err == 0)
        err = RegGetProperty(0u, &entry, "call-me", 0u, &object, &size);
    if (err == 0)
        server_object = object;
    return err;
}

int32_t usb_lib_send(const void *message, uint32_t size, void *reply, uint32_t reply_size)
{
    uint32_t got = reply_size;
    OSStatus err = find_server();
    if (err != 0)
        return err;
    return SendMessageSync(server_object, USB_MESSAGE_TYPE, message, size, reply, &got, USB_KSEND_BY_VALUE,
                           USB_FOREVER);
}

int32_t usb_lib_post(const void *message, uint32_t size, void *reply, uint32_t reply_size,
                     const void *notification, uint32_t *scratch)
{
    uint32_t id = 0u;
    OSStatus err = find_server();
    if (err != 0)
        return err;
    return SendMessageAsync(server_object, USB_MESSAGE_TYPE, message, size, reply, reply_size,
                            USB_KSEND_BY_VALUE, (const KNotification *)notification, scratch, &id);
}
