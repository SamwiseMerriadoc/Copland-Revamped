/*
 * usb_printer.h: the calls of USBPrinterLib, the driver for USB printers (printer class 07h, subclass 01h,
 * protocol 01h or 02h). It carries bytes to the printer, nothing more: the program sends the printer's own
 * language (PostScript, PCL, ESC/P, plain text). Copland's Chooser and Print command do not use it.
 *
 * A printer is one program's at a time: from USBPrinterOpen until USBPrinterClose, or until that program ends.
 * No call waits for ever, also when the printer is pulled out, switched off or out of paper. The calls wait,
 * so a program with windows makes them from a task, or writes a little at a time.
 *
 * Results are usb_result values (usb.h), USB_OK = 0; a negative value is the kernel's own error, which is also
 * what a Mac without a USB card gives. After USB_ERR_GONE or USB_ERR_NO_RESPONSE close the printer and look
 * for it again.
 */
#ifndef COPLAND_USB_PRINTER_H
#define COPLAND_USB_PRINTER_H

#include "usb_client.h"

#define USB_CLASS_PRINTER         7u
#define USB_PRINTER_PIECE         4032u     /* bytes sent at a time: whole packets, and see USB_PROGRAM_DATA */
#define USB_PRINTER_WAIT          5000u     /* ms, when timeout_ms is 0 */

/* USBPrinterGetStatus: the three bits a printer reports. Good is SELECTED | NO_ERROR. */
#define USB_PRINTER_NO_ERROR      0x08u
#define USB_PRINTER_SELECTED      0x10u
#define USB_PRINTER_PAPER_EMPTY   0x20u

/* The program's own memory; about 4 KB, so not on a small stack. Its fields belong to the library. */
typedef struct USBPrinter {
    USBHandle handle;
    uint32_t  interface_number, endpoint_out;
    uint32_t  buffer[USB_BUFFER_SIZE(USB_PRINTER_PIECE) / 4u];
} USBPrinter;

/* The printers plugged in now; *count is how many there are, also when more than max. */
int32_t USBPrinterFind(USBDeviceID *ids, uint32_t max, uint32_t *count);
int32_t USBPrinterOpen(USBDeviceID id, USBPrinter *printer);
int32_t USBPrinterClose(USBPrinter *printer);

/* What the printer says it is, as a C string: "MFG:maker;MDL:model;CMD:languages;...". */
int32_t USBPrinterGetDeviceID(USBPrinter *printer, char *text, uint32_t room);
int32_t USBPrinterGetStatus(USBPrinter *printer, uint32_t *status);

/*
 * Sends length bytes. *written is what the printer has taken, also after an error, so the rest can be sent
 * later. USB_ERR_TIMEOUT: the printer took nothing for timeout_ms; ask for its status (no paper?), then go on
 * with the rest.
 */
int32_t USBPrinterWrite(USBPrinter *printer, const void *data, uint32_t length, uint32_t timeout_ms,
                        uint32_t *written);
/* The printer forgets what it has received and not printed. */
int32_t USBPrinterReset(USBPrinter *printer);

#endif /* COPLAND_USB_PRINTER_H */
