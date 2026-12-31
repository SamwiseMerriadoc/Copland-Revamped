/*
 * usb_printer.c: USBPrinterLib (Mac OS Folder:System Libraries), the printer class above USBLib. No state of
 * its own. Requests: USB Device Class Definition for Printing Devices 1.1, section 4.2.
 */
#include "usb_printer.h"

#define PROTOCOL_ONE_WAY   1u
#define PROTOCOL_TWO_WAY   2u       /* the way back is not used here */
#define GET_DEVICE_ID      0u
#define GET_PORT_STATUS    1u
#define SOFT_RESET         2u
#define TO_PRINTER         (USB_DIR_OUT | USB_RT_CLASS | USB_RT_INTERFACE)
#define FROM_PRINTER       (USB_DIR_IN | USB_RT_CLASS | USB_RT_INTERFACE)
#define ID_MAX             1024u
#define FIND_MAX           64u      /* USBGetDeviceList gives no more */

/* The interface's bulk OUT endpoint, or 0: not a printer this driver can use. */
static uint32_t data_endpoint(const USBDeviceInfo *info)
{
    uint32_t i;

    if (info->interface_class != USB_CLASS_PRINTER || info->interface_subclass != 1u ||
        (info->interface_protocol != PROTOCOL_ONE_WAY && info->interface_protocol != PROTOCOL_TWO_WAY))
        return 0u;
    for (i = 0u; i < info->endpoint_count && i < 8u; i++)
        if (info->endpoint_type[i] == USB_TYPE_BULK && (info->endpoint_address[i] & USB_DIR_IN) == 0u)
            return info->endpoint_address[i];
    return 0u;
}

int32_t USBPrinterFind(USBDeviceID *ids, uint32_t max, uint32_t *count)
{
    USBDeviceID all[FIND_MAX];
    USBDeviceInfo info;
    uint32_t i, there = 0u, found = 0u;
    int32_t result = USBGetDeviceList(all, FIND_MAX, &there);

    if (result == (int32_t)USB_OK)
        for (i = 0u; i < there && i < FIND_MAX; i++)
            if (USBGetDeviceInfo(all[i], &info) == (int32_t)USB_OK && data_endpoint(&info) != 0u) {
                if (found < max)
                    ids[found] = all[i];
                found++;
            }
    *count = found;
    return result;
}

int32_t USBPrinterOpen(USBDeviceID id, USBPrinter *printer)
{
    USBDeviceInfo info;
    int32_t result = USBGetDeviceInfo(id, &info);

    printer->handle = 0u;
    if (result != (int32_t)USB_OK)
        return result;
    printer->interface_number = info.interface_number;
    printer->endpoint_out = data_endpoint(&info);
    if (printer->endpoint_out == 0u)
        return (int32_t)USB_ERR_INVALID;
    return USBOpen(id, &printer->handle);
}

int32_t USBPrinterClose(USBPrinter *printer)
{
    USBHandle handle = printer->handle;

    printer->handle = 0u;
    return USBClose(handle);
}

static int32_t control(USBPrinter *printer, uint32_t type, uint32_t request, uint32_t index, uint32_t length,
                       uint32_t *actual)
{
    USBControlRequest r;
    int32_t result;

    r.request_type = type;
    r.request = request;
    r.value = 0u;
    r.index = index;
    r.length = length;
    r.timeout_ms = USB_PRINTER_WAIT;
    result = USBControl(printer->handle, &r, printer->buffer, actual);
    return result == (int32_t)USB_ERR_SHORT ? (int32_t)USB_OK : result;     /* an answer may be shorter than its room */
}

int32_t USBPrinterGetDeviceID(USBPrinter *printer, char *text, uint32_t room)
{
    const uint8_t *p = (const uint8_t *)USB_BUFFER_DATA(printer->buffer);
    uint32_t actual = 0u, length, i;
    int32_t result;

    if (room == 0u)
        return (int32_t)USB_ERR_INVALID;
    text[0] = '\0';
    /* here the interface number is the high byte of the index, the alternate setting the low one */
    result = control(printer, FROM_PRINTER, GET_DEVICE_ID, printer->interface_number << 8, ID_MAX, &actual);
    if (result != (int32_t)USB_OK)
        return result;
    if (actual < 2u)
        return (int32_t)USB_ERR_PROTOCOL;
    length = ((uint32_t)p[0] << 8) | p[1];          /* with these two bytes; some printers count wrongly */
    if (length < 2u || length > actual)
        length = actual;
    for (i = 0u; i + 2u < length && i + 1u < room; i++)
        text[i] = (char)p[i + 2u];
    text[i] = '\0';
    return (int32_t)USB_OK;
}

int32_t USBPrinterGetStatus(USBPrinter *printer, uint32_t *status)
{
    uint32_t actual = 0u;
    int32_t result = control(printer, FROM_PRINTER, GET_PORT_STATUS, printer->interface_number, 1u, &actual);

    if (result == (int32_t)USB_OK && actual != 1u)
        result = (int32_t)USB_ERR_PROTOCOL;
    *status = result == (int32_t)USB_OK ? *(const uint8_t *)USB_BUFFER_DATA(printer->buffer) : 0u;
    return result;
}

int32_t USBPrinterWrite(USBPrinter *printer, const void *data, uint32_t length, uint32_t timeout_ms,
                        uint32_t *written)
{
    const uint8_t *from = (const uint8_t *)data;
    uint8_t *to = (uint8_t *)USB_BUFFER_DATA(printer->buffer);
    uint32_t done = 0u, piece, moved, i, stalls = 0u;
    int32_t result = (int32_t)USB_OK;

    if (timeout_ms == 0u)
        timeout_ms = USB_PRINTER_WAIT;
    while (done < length) {
        piece = length - done < USB_PRINTER_PIECE ? length - done : USB_PRINTER_PIECE;
        for (i = 0u; i < piece; i++)
            to[i] = from[done + i];
        moved = 0u;
        result = USBTransfer(printer->handle, printer->endpoint_out, printer->buffer, piece, 0u, timeout_ms, &moved);
        done += moved;
        if (moved != 0u)
            stalls = 0u;
        if (result == (int32_t)USB_ERR_STALL || result == (int32_t)USB_ERR_HALTED) {
            if (++stalls > 2u || USBClearStall(printer->handle, printer->endpoint_out) != (int32_t)USB_OK)
                break;
        } else if (result != (int32_t)USB_OK && (result != (int32_t)USB_ERR_TIMEOUT || moved == 0u)) {
            break;                                  /* a slow printer that still takes bytes is no error */
        } else if (moved == 0u) {
            result = (int32_t)USB_ERR_PROTOCOL;     /* "done" and nothing sent: never go round for that */
            break;
        }
        result = (int32_t)USB_OK;
    }
    if (written != NULL)
        *written = done;
    return result;
}

int32_t USBPrinterReset(USBPrinter *printer)
{
    int32_t result = control(printer, TO_PRINTER, SOFT_RESET, printer->interface_number, 0u, NULL);

    /* revision 1.0 of the class sent it to "other"; printers of that time refuse the right one */
    if (result == (int32_t)USB_ERR_STALL)
        result = control(printer, USB_DIR_OUT | USB_RT_CLASS | USB_RT_OTHER, SOFT_RESET, printer->interface_number,
                         0u, NULL);
    return result;
}
