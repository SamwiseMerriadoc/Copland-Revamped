/*
 * usb_lib.h: what USBLib needs from its surroundings (usb_lib_d11e4.c, or the host test).
 */
#ifndef COPLAND_USB_LIB_H
#define COPLAND_USB_LIB_H

#include "usb_msg.h"

/* Send one message and wait for the reply. 0, or the kernel's error. */
int32_t usb_lib_send(const void *message, uint32_t size, void *reply, uint32_t reply_size);
/* The same without waiting; scratch is 16 bytes that live as long as the request. */
int32_t usb_lib_post(const void *message, uint32_t size, void *reply, uint32_t reply_size,
                     const void *notification, uint32_t *scratch);

#endif /* COPLAND_USB_LIB_H */
