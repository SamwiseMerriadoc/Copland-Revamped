/*
 * test_usb_hid.c: host test of usb_hid.c: boot reports to Input Devices events.
 */

#define USB_TEST_BARE_MAIN
#include "usb_test_bare.h"
#include "usb_hid.h"

static int checks, failures;

#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static usb_hid hid;
static uint32_t out[1024];
static char log_text[1024];

/* The queued events as text: "+38" key down, "-38" up, "B1", "M(x,y)". */
static const char *drain(void)
{
    uint32_t n = usb_hid_read(&hid, out, sizeof out), i;
    const uint8_t *p = (const uint8_t *)out;
    size_t used = 0;

    log_text[0] = '\0';
    for (i = 0u; i < n; i++) {
        const usb_hid_key_record *k = (const usb_hid_key_record *)(const void *)p;
        CHECK(k->time_hi == 1u);
        if (k->element == USB_HID_KEY) {
            CHECK(k->size == 20u);
            used += (size_t)snprintf(log_text + used, sizeof log_text - used, "%c%02X ",
                                     k->direction != 0u ? '+' : '-', (unsigned)k->key);
        } else if (k->element == USB_HID_BUTTON) {
            CHECK(k->size == 20u);
            used += (size_t)snprintf(log_text + used, sizeof log_text - used, "B%u ",
                                     (unsigned)((const usb_hid_button_record *)(const void *)p)->pressed);
        } else {
            const usb_hid_motion_record *m = (const usb_hid_motion_record *)(const void *)p;
            CHECK(k->size == 24u && k->element == USB_HID_MOTION);
            used += (size_t)snprintf(log_text + used, sizeof log_text - used, "M(%d,%d) ", (int)m->x, (int)m->y);
        }
        p += k->size;
    }
    return log_text;
}

#define IS(s) do { const char *got = drain(); checks++; if (strcmp(got, s) != 0) { failures++; \
    printf("FAIL line %d: got \"%s\", not \"%s\"\n", __LINE__, got, s); } } while (0)

static int keys(uint8_t modifiers, uint8_t a, uint8_t b, uint8_t c)
{
    uint8_t report[8] = { 0 };
    report[0] = modifiers;
    report[2] = a;
    report[3] = b;
    report[4] = c;
    return usb_hid_keyboard_report(&hid, report, 8u, 1u, 2u);
}

static void mouse(uint8_t buttons, int dx, int dy)
{
    uint8_t report[4];
    report[0] = buttons;
    report[1] = (uint8_t)dx;
    report[2] = (uint8_t)dy;
    report[3] = 1u;                                     /* a wheel: dropped */
    usb_hid_mouse_report(&hid, report, 4u, 1u, 2u);
}

static void test_keyboard(void)
{
    usb_hid_reset(&hid);
    CHECK(keys(0, 4, 0, 0) == 0);
    IS("+00 ");
    keys(0, 4, 0, 0);
    IS("");                                             /* no repeat */
    keys(0, 4, 5, 0);
    IS("+0B ");
    keys(0, 5, 0, 0);
    IS("-00 ");
    keys(0, 0, 0, 0);
    IS("-0B ");
    keys(0x0Fu, 0, 0, 0);                               /* left Control, Shift, Option, Command */
    IS("+3B +38 +3A +37 ");
    keys(0xF0u, 0, 0, 0);                               /* the right ones; Command has one code */
    IS("-38 -3A -3B +3E +3C +3D ");
    keys(0, 0, 0, 0);
    IS("-37 -3C -3D -3E ");
    keys(0x88u, 0, 0, 0);
    keys(0x80u, 0, 0, 0);
    IS("+37 ");                                         /* one Command released, one still held */
    keys(0, 0, 0, 0);
    IS("-37 ");
    keys(0x08u, 0x14, 0, 0);                            /* Command and Q in one report */
    IS("+37 +0C ");
    keys(0, 0, 0, 0);
    IS("-0C -37 ");
    keys(0, 4, 0, 0);
    keys(0x02u, 1, 1, 1);                               /* roll-over: the keys stay, the modifiers count */
    keys(0, 4, 0, 0);
    IS("+00 +38 -38 ");
    keys(0, 0, 0, 0);
    IS("-00 ");
    CHECK(usb_hid_keyboard_report(&hid, (const uint8_t *)"\0\0\4\0\0\0\0", 7u, 1u, 2u) == 0);
    IS("");
    keys(0, 0x65, 0x70, 0);                             /* keys a Mac has not */
    IS("");
    keys(0, 0x50, 0x52, 0x58);                          /* left, up, Enter of the pad */
    IS("+7B +7E +4C ");
    keys(0, 0, 0, 0);
    CHECK(usb_hid_key_code(0x27) == 0x1Du && usb_hid_key_code(0x29) == 0x35u &&
          usb_hid_key_code(0x3A) == 0x7Au && usb_hid_key_code(0x45) == 0x6Fu &&
          usb_hid_key_code(0x62) == 0x52u && usb_hid_key_code(0x6A) == 0x71u &&
          usb_hid_key_code(0x6B) == USB_HID_NO_KEY && usb_hid_key_code(0) == USB_HID_NO_KEY);
}

static void test_caps_lock(void)
{
    usb_hid_reset(&hid);
    CHECK(keys(0, 0x39, 0, 0) == 1 && hid.caps_on == 1u);
    IS("+39 ");
    CHECK(keys(0, 0x39, 0, 0) == 0);
    CHECK(keys(0, 0, 0, 0) == 0);                       /* letting go changes nothing */
    IS("");
    CHECK(keys(0, 0x39, 4, 0) == 1 && hid.caps_on == 0u);
    IS("-39 +00 ");
    keys(0, 0, 0, 0);
    CHECK(keys(0, 0x39, 0, 0) == 1);
    drain();
    usb_hid_release_all(&hid, 1u, 2u);
    IS("-39 ");
    CHECK(hid.caps_on == 0u);
}

static void test_mouse(void)
{
    usb_hid_reset(&hid);
    mouse(0, 3, 0);
    IS("M(196608,0) ");                                 /* below 4: as it is */
    mouse(0, -2, 1);
    IS("M(-131072,65536) ");
    mouse(0, 8, 0);                                     /* 2 - 4/8 = 1.5 */
    IS("M(786432,0) ");
    mouse(0, 0, -16);                                   /* 2 - 4/16 = 1.75 */
    IS("M(0,-1835008) ");
    mouse(0, -128, -128);                               /* m = 192: 2 - 4/192 */
    IS("M(-16602496,-16602496) ");
    mouse(1, 0, 0);
    IS("B1 ");
    mouse(3, 0, 0);
    IS("");
    mouse(2, 1, 0);                                     /* the second button alone is dropped */
    IS("M(65536,0) B0 ");
    mouse(1, 1, 0);
    drain();
    usb_hid_release_all(&hid, 1u, 2u);
    IS("B0 ");
    usb_hid_mouse_report(&hid, (const uint8_t *)"\1\1", 2u, 1u, 2u);
    IS("");
}

/* A queue nobody reads: presses are refused, releases always fit, movement is added up. */
static void test_full(void)
{
    uint32_t i, ups = 0u, downs = 0u;

    usb_hid_reset(&hid);
    for (i = 0u; i < 200u; i++) {
        keys(0x02u, 4, 5, 6);
        keys(0, 0, 0, 0);
    }
    keys(0xFFu, 4, 5, 6);
    usb_hid_release_all(&hid, 1u, 2u);
    for (i = 0u; i < hid.count; i++) {
        const usb_hid_event *e = &hid.ring[(hid.head + i) % USB_HID_RING];
        if (e->y != 0)
            downs++;
        else
            ups++;
    }
    CHECK(downs == ups && downs > 40u && hid.count <= USB_HID_RING);
    CHECK(hid.down[0] == 0u && hid.down[1] == 0u && hid.down[2] == 0u && hid.down[3] == 0u);
    drain();
    keys(0, 4, 0, 0);
    IS("+00 ");

    usb_hid_reset(&hid);
    for (i = 0u; i < 300u; i++)
        mouse(0, 1, 0);
    mouse(1, 0, 0);
    usb_hid_release_all(&hid, 1u, 2u);
    {
        int64_t sum = 0;
        for (i = 0u; i < hid.count; i++)
            sum += hid.ring[(hid.head + i) % USB_HID_RING].x;
        CHECK(sum == (int64_t)300 * 65536);
    }

    /* a short buffer takes whole records only */
    usb_hid_reset(&hid);
    keys(0, 4, 5, 6);
    CHECK(usb_hid_read(&hid, out, 19u) == 0u && usb_hid_read(&hid, out, 40u) == 2u && hid.count == 1u);
}

/* The limits of the queue one by one, what release_all forgets, and the mouse between the tested points. */
static void test_edges(void)
{
    uint32_t i;

    /* the places kept for releases: presses stop before them, a release still gets one */
    usb_hid_reset(&hid);
    keys(0, 4, 0, 0);
    for (i = 0u; i < 200u; i++)
        mouse(0, 1, 0);
    CHECK(hid.count == USB_HID_RING - USB_HID_UP_RESERVE);
    keys(0, 4, 5, 0);
    CHECK(hid.count == USB_HID_RING - USB_HID_UP_RESERVE);
    keys(0, 0, 0, 0);
    CHECK(hid.count == USB_HID_RING - USB_HID_UP_RESERVE + 1u);

    /* a full queue takes nothing more, and a release that did not fit is not forgotten */
    usb_hid_reset(&hid);
    keys(0, 4, 0, 0);
    hid.count = USB_HID_RING;
    keys(0, 0, 0, 0);
    CHECK(hid.count == USB_HID_RING && hid.down[0] != 0u);
    hid.count = USB_HID_RING - 1u;
    keys(0, 0, 0, 0);
    CHECK(hid.count == USB_HID_RING && hid.down[0] == 0u);

    /* after release_all a roll-over report brings nothing back */
    usb_hid_reset(&hid);
    keys(0, 4, 0, 0);
    usb_hid_release_all(&hid, 1u, 2u);
    drain();
    keys(0, 1, 1, 1);
    IS("");

    /* many times round the queue */
    usb_hid_reset(&hid);
    for (i = 0u; i < 3u * USB_HID_RING; i++) {
        mouse(0, 1, 0);
        IS("M(65536,0) ");
    }
    CHECK(hid.head < USB_HID_RING);

    mouse(0, 6, 0);                                     /* 2 - 4/6 */
    IS("M(524292,0) ");
    mouse(0, 8, 8);                                     /* m = 12, not 16: 2 - 4/12 */
    IS("M(873816,873816) ");
    mouse(0, 8, 6);                                     /* the larger and half the smaller: m = 11 */
    IS("M(857928,643446) ");
    mouse(0, 6, 8);
    IS("M(643446,857928) ");
}

int main(void)
{
    test_edges();
    test_keyboard();
    test_caps_lock();
    test_mouse();
    test_full();
    printf("usb_hid: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
