/*
 * usb_hid.h: boot protocol reports (HID 1.11 appendix B) turned into Input Devices events. Portable: no
 * calls. One side adds reports, the other reads events; the surroundings keep the two apart with a lock.
 *
 * The event records are those D11E4's ADB plug-ins write (read from their code): 20 bytes for a key and a
 * button, 24 for a movement; the sizes and element numbers are InputDevices.h's.
 */
#ifndef COPLAND_USB_HID_H
#define COPLAND_USB_HID_H

#include <stddef.h>
#include <stdint.h>

#define USB_HID_RING            128u
#define USB_HID_UP_RESERVE      20u     /* places kept for releases; more than can be held */
#define USB_HID_NO_KEY          0xFFu

enum { USB_HID_KEY = 1, USB_HID_MOTION = 4, USB_HID_BUTTON = 6 };       /* element numbers */

typedef struct usb_hid_key_record {
    uint32_t size, time_hi, time_lo, element;
    uint8_t  key, direction, pad[2];            /* direction: 1 down, 0 up */
} usb_hid_key_record;

typedef struct usb_hid_button_record {
    uint32_t size, time_hi, time_lo, element;
    uint8_t  pressed, pad[3];
} usb_hid_button_record;

typedef struct usb_hid_motion_record {
    uint32_t size, time_hi, time_lo, element;
    int32_t  x, y;                              /* Fixed */
} usb_hid_motion_record;

#define USB_HID_KEYBOARD_BUFFER ((uint32_t)(2u * sizeof(usb_hid_key_record)))
#define USB_HID_MOUSE_BUFFER    ((uint32_t)(sizeof(usb_hid_motion_record) + sizeof(usb_hid_button_record)))

typedef struct usb_hid_event {
    uint32_t element, time_hi, time_lo;
    int32_t  x, y;                              /* key: x = code, y = direction; button: y = pressed */
} usb_hid_event;

typedef struct usb_hid {
    usb_hid_event ring[USB_HID_RING];
    uint32_t      head, count;
    uint32_t      down[4];              /* virtual key codes reported down and not yet up (Caps Lock not) */
    uint8_t       modifiers, keys[6];   /* of the last report that was not a roll-over */
    uint8_t       caps_on, caps_held, button;
} usb_hid;

void usb_hid_reset(usb_hid *hid);
uint32_t usb_hid_key_code(uint32_t usage);      /* USB_HID_NO_KEY: no such key on a Mac */
/* 1 when the Caps Lock light has to change (hid->caps_on says to what). */
int  usb_hid_keyboard_report(usb_hid *hid, const uint8_t *report, uint32_t length, uint32_t time_hi,
                             uint32_t time_lo);
void usb_hid_mouse_report(usb_hid *hid, const uint8_t *report, uint32_t length, uint32_t time_hi,
                          uint32_t time_lo);
/* Releases every key and button still down: the device is gone. */
void usb_hid_release_all(usb_hid *hid, uint32_t time_hi, uint32_t time_lo);
/* As many whole records as fit; the number written. */
uint32_t usb_hid_read(usb_hid *hid, void *buffer, uint32_t size);

#endif /* COPLAND_USB_HID_H */
