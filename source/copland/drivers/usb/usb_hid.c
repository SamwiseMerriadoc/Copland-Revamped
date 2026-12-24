/*
 * usb_hid.c: see usb_hid.h.
 *
 * Key codes: HID Usage Tables, keyboard page, to the Macintosh virtual key codes (Inside Macintosh).
 * The ADB path reports no repeats, so this one does not either. Caps Lock on a Mac keyboard is down while
 * the lock is on; a USB key is a plain push button, so each push changes the lock and sends one of the two.
 */
#include "usb_hid.h"

#define NO  USB_HID_NO_KEY
#define CAPS_USAGE  0x39u
#define CAPS_CODE   0x39u

static const uint8_t codes[0x6Bu] = {
    /* 00 */ NO,   NO,   NO,   NO,   0x00, 0x0B, 0x08, 0x02, 0x0E, 0x03, 0x05, 0x04, 0x22, 0x26, 0x28, 0x25,
    /* 10 */ 0x2E, 0x2D, 0x1F, 0x23, 0x0C, 0x0F, 0x01, 0x11, 0x20, 0x09, 0x0D, 0x07, 0x10, 0x06, 0x12, 0x13,
    /* 20 */ 0x14, 0x15, 0x17, 0x16, 0x1A, 0x1C, 0x19, 0x1D, 0x24, 0x35, 0x33, 0x30, 0x31, 0x1B, 0x18, 0x21,
    /* 30 */ 0x1E, 0x2A, 0x2A, 0x29, 0x27, 0x32, 0x2B, 0x2F, 0x2C, 0x39, 0x7A, 0x78, 0x63, 0x76, 0x60, 0x61,
    /* 40 */ 0x62, 0x64, 0x65, 0x6D, 0x67, 0x6F, 0x69, 0x6B, 0x71, 0x72, 0x73, 0x74, 0x75, 0x77, 0x79, 0x7C,
    /* 50 */ 0x7B, 0x7D, 0x7E, 0x47, 0x4B, 0x43, 0x4E, 0x45, 0x4C, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59,
    /* 60 */ 0x5B, 0x5C, 0x52, 0x41, 0x0A, NO,   NO,   0x51, 0x69, 0x6B, 0x71
};

/* left Control, Shift, Option, Command; right Control, Shift, Option, Command (the bits of byte 0) */
static const uint8_t modifier_codes[8] = { 0x3B, 0x38, 0x3A, 0x37, 0x3E, 0x3C, 0x3D, 0x37 };

void usb_hid_reset(usb_hid *hid)
{
    uint8_t *p = (uint8_t *)hid;
    uint32_t i;
    for (i = 0u; i < (uint32_t)sizeof *hid; i++)
        p[i] = 0u;
}

uint32_t usb_hid_key_code(uint32_t usage)
{
    return usage < (uint32_t)sizeof codes ? (uint32_t)codes[usage] : NO;
}

static int push(usb_hid *hid, uint32_t element, int32_t x, int32_t y, uint32_t reserve, uint32_t time_hi,
                uint32_t time_lo)
{
    usb_hid_event *e;

    if (USB_HID_RING - hid->count <= reserve)
        return 0;
    e = &hid->ring[(hid->head + hid->count) % USB_HID_RING];
    e->element = element;
    e->x = x;
    e->y = y;
    e->time_hi = time_hi;
    e->time_lo = time_lo;
    hid->count++;
    return 1;
}

static void set_bit(uint32_t *set, uint32_t code)
{
    set[code >> 5] |= 1u << (code & 31u);
}

static uint32_t bit(const uint32_t *set, uint32_t code)
{
    return (set[code >> 5] >> (code & 31u)) & 1u;
}

/* Sends what differs between what has been reported down and `wanted`. A key whose press does not fit is
 * left out of the set, so it is tried again with the next report. */
static void change_to(usb_hid *hid, const uint32_t *wanted, uint32_t time_hi, uint32_t time_lo)
{
    uint32_t code, i, pass;

    for (code = 0u; code < 128u; code++) {              /* releases first */
        if (bit(hid->down, code) != 0u && bit(wanted, code) == 0u &&
            push(hid, USB_HID_KEY, (int32_t)code, 0, 0u, time_hi, time_lo))
            hid->down[code >> 5] &= ~(1u << (code & 31u));
    }
    for (pass = 0u; pass < 2u; pass++) {                /* presses: the modifiers before the keys */
        for (i = 0u; i < (pass == 0u ? 8u : 6u); i++) {
            code = pass == 0u ? (uint32_t)modifier_codes[i] : usb_hid_key_code(hid->keys[i]);
            if (code == NO || code == CAPS_CODE || bit(wanted, code) == 0u || bit(hid->down, code) != 0u)
                continue;
            if (push(hid, USB_HID_KEY, (int32_t)code, 1, USB_HID_UP_RESERVE, time_hi, time_lo))
                set_bit(hid->down, code);
        }
    }
}

int usb_hid_keyboard_report(usb_hid *hid, const uint8_t *report, uint32_t length, uint32_t time_hi,
                            uint32_t time_lo)
{
    uint32_t wanted[4] = { 0u, 0u, 0u, 0u };
    uint32_t i, caps = 0u, rollover = 0u;
    int light = 0;

    if (length < 8u)
        return 0;
    for (i = 0u; i < 6u; i++)
        if (report[2u + i] >= 1u && report[2u + i] <= 3u)       /* roll-over, POST fail, undefined */
            rollover = 1u;
    hid->modifiers = report[0];
    for (i = 0u; i < 6u && rollover == 0u; i++)
        hid->keys[i] = report[2u + i];
    for (i = 0u; i < 8u; i++)
        if ((hid->modifiers & (1u << i)) != 0u)
            set_bit(wanted, modifier_codes[i]);
    for (i = 0u; i < 6u; i++) {
        uint32_t code = usb_hid_key_code(hid->keys[i]);
        if (hid->keys[i] == CAPS_USAGE)
            caps = 1u;
        else if (code != NO)
            set_bit(wanted, code);
    }
    if (caps != 0u && hid->caps_held == 0u &&
        push(hid, USB_HID_KEY, (int32_t)CAPS_CODE, hid->caps_on == 0u ? 1 : 0,
             hid->caps_on == 0u ? USB_HID_UP_RESERVE : 0u, time_hi, time_lo)) {
        hid->caps_on = (uint8_t)(hid->caps_on == 0u ? 1u : 0u);
        light = 1;
    }
    hid->caps_held = (uint8_t)caps;
    change_to(hid, wanted, time_hi, time_lo);
    return light;
}

/*
 * The speed-up of D11E4's ADB mouse plug-in: with m = the larger of |dx|, |dy| plus half the smaller, both
 * are multiplied by 1 below m = 4 and by 2 - 4/m from there on.
 */
static int32_t scaled(int32_t delta, uint32_t magnitude)
{
    uint32_t gain = 0x10000u;                                   /* Fixed */

    if (magnitude >= 0x40000u)                                  /* magnitude is Fixed too */
        gain = 0x20000u - (0x40000000u / (magnitude >> 4));     /* 2 - 4/m, as Fixed: 2^34 / magnitude */
    return delta * (int32_t)gain;
}

void usb_hid_mouse_report(usb_hid *hid, const uint8_t *report, uint32_t length, uint32_t time_hi,
                          uint32_t time_lo)
{
    int32_t dx, dy;
    uint32_t ax, ay, magnitude, pressed;

    if (length < 3u)
        return;
    dx = report[1] >= 128u ? (int32_t)report[1] - 256 : (int32_t)report[1];
    dy = report[2] >= 128u ? (int32_t)report[2] - 256 : (int32_t)report[2];
    ax = (uint32_t)(dx < 0 ? -dx : dx);
    ay = (uint32_t)(dy < 0 ? -dy : dy);
    magnitude = ax > ay ? (ax << 16) + (ay << 15) : (ay << 16) + (ax << 15);
    if ((dx != 0 || dy != 0) &&
        !push(hid, USB_HID_MOTION, scaled(dx, magnitude), scaled(dy, magnitude), USB_HID_UP_RESERVE,
              time_hi, time_lo)) {
        /* no room: the movement is added to the newest one, so that the pointer arrives where it should */
        uint32_t i = hid->count;
        while (i != 0u) {
            usb_hid_event *e = &hid->ring[(hid->head + --i) % USB_HID_RING];
            if (e->element == (uint32_t)USB_HID_MOTION) {
                e->x += scaled(dx, magnitude);
                e->y += scaled(dy, magnitude);
                break;
            }
        }
    }
    pressed = report[0] & 1u;           /* the first button; the others and the wheel are dropped for now */
    if (pressed != hid->button &&
        push(hid, USB_HID_BUTTON, 0, (int32_t)pressed, pressed != 0u ? USB_HID_UP_RESERVE : 0u, time_hi,
             time_lo))
        hid->button = (uint8_t)pressed;
}

void usb_hid_release_all(usb_hid *hid, uint32_t time_hi, uint32_t time_lo)
{
    static const uint32_t none[4] = { 0u, 0u, 0u, 0u };
    uint32_t i;

    for (i = 0u; i < 6u; i++)
        hid->keys[i] = 0u;
    hid->modifiers = 0u;
    change_to(hid, none, time_hi, time_lo);
    if (hid->caps_on != 0u && push(hid, USB_HID_KEY, (int32_t)CAPS_CODE, 0, 0u, time_hi, time_lo))
        hid->caps_on = 0u;
    if (hid->button != 0u && push(hid, USB_HID_BUTTON, 0, 0, 0u, time_hi, time_lo))
        hid->button = 0u;
}

uint32_t usb_hid_read(usb_hid *hid, void *buffer, uint32_t size)
{
    uint8_t *out = (uint8_t *)buffer;
    uint32_t written = 0u;

    while (hid->count != 0u) {
        const usb_hid_event *e = &hid->ring[hid->head];
        uint32_t need = e->element == (uint32_t)USB_HID_MOTION ? (uint32_t)sizeof(usb_hid_motion_record)
                                                              : (uint32_t)sizeof(usb_hid_key_record);
        if (size < need)
            break;
        if (e->element == (uint32_t)USB_HID_MOTION) {
            usb_hid_motion_record *r = (usb_hid_motion_record *)(void *)out;
            r->x = e->x;
            r->y = e->y;
        } else if (e->element == (uint32_t)USB_HID_KEY) {
            usb_hid_key_record *r = (usb_hid_key_record *)(void *)out;
            r->key = (uint8_t)e->x;
            r->direction = (uint8_t)e->y;
            r->pad[0] = r->pad[1] = 0u;
        } else {
            usb_hid_button_record *r = (usb_hid_button_record *)(void *)out;
            r->pressed = (uint8_t)e->y;
            r->pad[0] = r->pad[1] = r->pad[2] = 0u;
        }
        {
            usb_hid_key_record *head = (usb_hid_key_record *)(void *)out;  /* the common 16 bytes */
            head->size = need;
            head->time_hi = e->time_hi;
            head->time_lo = e->time_lo;
            head->element = e->element;
        }
        out += need;
        size -= need;
        written++;
        hid->head = (hid->head + 1u) % USB_HID_RING;
        hid->count--;
    }
    return written;
}
