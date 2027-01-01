/*
 * test_usb_printer.c: host test of usb_printer.c (USBPrinterLib) over a stand-in for USBLib with one printer:
 * finding it, its answers, and that every byte arrives once whatever happens in between.
 */
#define USB_TEST_BARE_MAIN
#include "usb_test_bare.h"
#include "usb_printer.h"
#include "usb_msg.h"

static int checks, failures;

/* the largest message the kernel answers */
typedef char usb_program_data_check[(sizeof(usb_msg) + USB_PROGRAM_DATA == 4096u) ? 1 : -1];

#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

/* ---- the printer, and USBLib in front of it ------------------------------------------------------- */
#define PAPER_SIZE 40000u
static USBDeviceInfo device[3];
static uint32_t device_count, opened, clear_stalls, calls;
static uint8_t  paper[PAPER_SIZE], source_data[PAPER_SIZE];
static uint32_t printed, port_status, gone, stall_pending, per_call, room_left, odd_reset, resets, id_length;
static USBControlRequest last;

static void fresh(void)
{
    static const uint8_t classes[3][3] = { { 8u, 6u, 0x50u }, { 7u, 1u, 2u }, { 7u, 1u, 3u } };
    uint32_t i;

    memset(device, 0, sizeof device);
    for (i = 0u; i < 3u; i++) {
        device[i].id = 0x100u + i;
        device[i].interface_number = i;
        device[i].interface_class = classes[i][0];
        device[i].interface_subclass = classes[i][1];
        device[i].interface_protocol = classes[i][2];
        device[i].endpoint_count = 3u;
        device[i].endpoint_address[0] = 0x82u;
        device[i].endpoint_type[0] = USB_TYPE_BULK;
        device[i].endpoint_address[1] = 0x03u;
        device[i].endpoint_type[1] = USB_TYPE_INTERRUPT;
        device[i].endpoint_address[2] = 0x01u;
        device[i].endpoint_type[2] = USB_TYPE_BULK;
    }
    device_count = 3u;
    opened = clear_stalls = calls = printed = gone = stall_pending = odd_reset = resets = id_length = 0u;
    port_status = USB_PRINTER_SELECTED | USB_PRINTER_NO_ERROR;
    per_call = 0xFFFFFFFFu;
    room_left = PAPER_SIZE;
    memset(paper, 0, sizeof paper);
    for (i = 0u; i < PAPER_SIZE; i++)
        source_data[i] = (uint8_t)((i * 7u + (i >> 8)) & 0xFFu);
}

int32_t USBGetDeviceList(USBDeviceID *ids, uint32_t max, uint32_t *count)
{
    uint32_t i;
    if (gone == 2u)
        return -2550;                               /* no server: a Mac without a card */
    for (i = 0u; i < device_count && i < max; i++)
        ids[i] = device[i].id;
    *count = device_count;
    return (int32_t)USB_OK;
}

int32_t USBGetDeviceInfo(USBDeviceID id, USBDeviceInfo *info)
{
    uint32_t i;
    for (i = 0u; i < device_count; i++)
        if (device[i].id == id && gone == 0u) {
            *info = device[i];
            return (int32_t)USB_OK;
        }
    return (int32_t)USB_ERR_GONE;
}

int32_t USBOpen(USBDeviceID id, USBHandle *handle)
{
    (void)id;
    if (opened != 0u)
        return (int32_t)USB_ERR_INVALID;
    opened = 1u;
    *handle = 77u;
    return (int32_t)USB_OK;
}

int32_t USBClose(USBHandle handle)
{
    if (handle != 77u || opened == 0u)
        return (int32_t)USB_ERR_INVALID;
    opened = 0u;
    return (int32_t)USB_OK;
}

int32_t USBClearStall(USBHandle handle, uint32_t endpoint)
{
    CHECK(handle == 77u && endpoint == 1u);
    clear_stalls++;
    if (stall_pending != 0u)
        stall_pending--;
    return (int32_t)(gone != 0u ? USB_ERR_GONE : USB_OK);
}

int32_t USBControl(USBHandle handle, const USBControlRequest *request, void *buffer, uint32_t *actual)
{
    static const char id[] = "MFG:Test;MDL:One;CMD:RAW;";
    uint8_t *p = (uint8_t *)USB_BUFFER_DATA(buffer);
    uint32_t n = 0u;

    last = *request;
    CHECK(handle == 77u && request->length <= USB_PRINTER_PIECE && request->timeout_ms != 0u && request->value == 0u);
    if (gone != 0u)
        return (int32_t)USB_ERR_GONE;
    if (request->request == 0u) {
        n = (uint32_t)sizeof id - 1u + 2u;
        p[0] = 0u;
        p[1] = (uint8_t)(id_length != 0u ? id_length : n);
        memcpy(p + 2, id, sizeof id - 1u);
    } else if (request->request == 1u) {
        n = 1u;
        p[0] = (uint8_t)port_status;
    } else {
        if (odd_reset != 0u && request->request_type == 0x21u)
            return (int32_t)USB_ERR_STALL;
        resets++;
    }
    if (actual != NULL)
        *actual = n;
    return n < request->length ? (int32_t)USB_ERR_SHORT : (int32_t)USB_OK;  /* as USBLib does */
}

int32_t USBTransfer(USBHandle handle, uint32_t endpoint, void *buffer, uint32_t length, uint32_t flags,
                    uint32_t timeout_ms, uint32_t *actual)
{
    uint32_t n = length < per_call ? length : per_call;

    CHECK(handle == 77u && endpoint == 1u && flags == 0u && timeout_ms != 0u && length <= USB_PRINTER_PIECE);
    CHECK(length <= USB_PROGRAM_DATA);      /* a longer message from a program is never answered */
    CHECK(++calls < 100000u);
    *actual = 0u;
    if (gone != 0u)
        return (int32_t)USB_ERR_GONE;
    if (stall_pending != 0u)
        return (int32_t)(stall_pending > 1u ? USB_ERR_HALTED : USB_ERR_STALL);
    if (n > room_left)
        n = room_left;
    memcpy(paper + printed, USB_BUFFER_DATA(buffer), n);
    printed += n;
    room_left -= n;
    *actual = n;
    if (n < length)
        return (int32_t)USB_ERR_TIMEOUT;
    return (int32_t)USB_OK;
}

/* ---- tests ---------------------------------------------------------------------------------------- */
static USBPrinter printer;

static void open_one(void)
{
    fresh();
    CHECK(USBPrinterOpen(0x101u, &printer) == (int32_t)USB_OK);
}

static void test_find_and_open(void)
{
    USBDeviceID ids[2] = { 0u, 0u };
    USBPrinter second;
    uint32_t count = 9u;

    open_one();
    CHECK(USBPrinterFind(ids, 2u, &count) == (int32_t)USB_OK && count == 1u && ids[0] == 0x101u && ids[1] == 0u);
    ids[0] = 0u;
    CHECK(USBPrinterFind(ids, 0u, &count) == (int32_t)USB_OK && count == 1u && ids[0] == 0u);
    CHECK(USBPrinterOpen(0x101u, &second) != (int32_t)USB_OK);              /* one program at a time */
    CHECK(USBPrinterClose(&printer) == (int32_t)USB_OK && opened == 0u);
    CHECK(USBPrinterClose(&printer) != (int32_t)USB_OK);
    CHECK(USBPrinterOpen(0x100u, &printer) == (int32_t)USB_ERR_INVALID);    /* a disk */
    CHECK(USBPrinterOpen(0x102u, &printer) == (int32_t)USB_ERR_INVALID);    /* a protocol we do not speak */
    CHECK(opened == 0u);
    device[1].endpoint_count = 2u;                                          /* no way to send data */
    CHECK(USBPrinterFind(ids, 2u, &count) == (int32_t)USB_OK && count == 0u);
    gone = 2u;
    CHECK(USBPrinterFind(ids, 2u, &count) == -2550 && count == 0u);
}

static void test_answers(void)
{
    char text[40];
    uint32_t status = 0u;

    open_one();
    CHECK(USBPrinterGetDeviceID(&printer, text, sizeof text) == (int32_t)USB_OK);
    CHECK(strcmp(text, "MFG:Test;MDL:One;CMD:RAW;") == 0);
    CHECK(last.request_type == 0xA1u && last.index == 0x100u);              /* the interface in the high byte */
    CHECK(USBPrinterGetDeviceID(&printer, text, 5u) == (int32_t)USB_OK && strcmp(text, "MFG:") == 0);
    CHECK(USBPrinterGetDeviceID(&printer, text, 0u) == (int32_t)USB_ERR_INVALID);
    id_length = 200u;                                                       /* counts more than it sends */
    CHECK(USBPrinterGetDeviceID(&printer, text, sizeof text) == (int32_t)USB_OK);
    CHECK(strcmp(text, "MFG:Test;MDL:One;CMD:RAW;") == 0);
    CHECK(USBPrinterGetStatus(&printer, &status) == (int32_t)USB_OK && status == 0x18u);
    CHECK(last.request_type == 0xA1u && last.index == 1u && last.length == 1u);
    CHECK(USBPrinterReset(&printer) == (int32_t)USB_OK && resets == 1u && last.request_type == 0x21u);
    odd_reset = 1u;
    CHECK(USBPrinterReset(&printer) == (int32_t)USB_OK && resets == 2u && last.request_type == 0x23u);
    gone = 1u;
    CHECK(USBPrinterGetStatus(&printer, &status) == (int32_t)USB_ERR_GONE && status == 0u);
    CHECK(USBPrinterGetDeviceID(&printer, text, sizeof text) == (int32_t)USB_ERR_GONE && text[0] == '\0');
}

static void test_write(void)
{
    static const uint32_t sizes[] = { 0u, 1u, 63u, 64u, 4095u, 4096u, 4097u, 30001u };
    uint32_t i, written, part;

    for (i = 0u; i < sizeof sizes / sizeof sizes[0]; i++) {
        open_one();
        written = 99u;
        CHECK(USBPrinterWrite(&printer, source_data, sizes[i], 0u, &written) == (int32_t)USB_OK);
        CHECK(written == sizes[i] && printed == sizes[i] && memcmp(paper, source_data, printed) == 0);
    }
    /* slow: every transfer runs out of time but has moved something */
    open_one();
    per_call = 100u;
    CHECK(USBPrinterWrite(&printer, source_data, 9000u, 50u, NULL) == (int32_t)USB_OK);
    CHECK(printed == 9000u && memcmp(paper, source_data, printed) == 0);
    /* out of paper in the middle: the call ends, the rest goes later, nothing twice and nothing lost */
    open_one();
    room_left = 5000u;
    CHECK(USBPrinterWrite(&printer, source_data, 20000u, 50u, &part) == (int32_t)USB_ERR_TIMEOUT && part == 5000u);
    room_left = PAPER_SIZE - printed;
    CHECK(USBPrinterWrite(&printer, source_data + part, 20000u - part, 50u, &written) == (int32_t)USB_OK);
    CHECK(part + written == 20000u && printed == 20000u && memcmp(paper, source_data, printed) == 0);
    /* a stall is cleared and the rest goes on; one that does not go away ends the call */
    open_one();
    stall_pending = 2u;
    CHECK(USBPrinterWrite(&printer, source_data, 300u, 50u, &written) == (int32_t)USB_OK && clear_stalls == 2u);
    CHECK(printed == 300u && memcmp(paper, source_data, printed) == 0);
    stall_pending = 1000u;
    CHECK(USBPrinterWrite(&printer, source_data, 300u, 50u, &written) == (int32_t)USB_ERR_HALTED && written == 0u);
    CHECK(clear_stalls < 10u);
    /* pulled out */
    open_one();
    gone = 1u;
    CHECK(USBPrinterWrite(&printer, source_data, 300u, 50u, &written) == (int32_t)USB_ERR_GONE && written == 0u);
    CHECK(USBPrinterClose(&printer) == (int32_t)USB_OK);
}

int main(void)
{
    test_find_and_open();
    test_answers();
    test_write();
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
