/*
 * USBTest: a test program for the USB family, not part of the system. Run from Startup Items it writes
 * ":USBTest Results" on the startup volume, one line at a time (flushed, so that a stop shows where):
 * the card's registry node, every interface that is plugged in with its descriptors, and the first
 * sector of a USB disk read with plain bulk transfers (USB mass storage, bulk-only transport).
 */
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

#include "usb_client.h"

typedef int16_t OSErr;
#define PACK68K __attribute__((packed, aligned(2)))
typedef struct PACK68K { int16_t vRefNum; int32_t parID; uint8_t name[64]; } FSSpec;
typedef struct { uint32_t w[4]; } RegID;

extern OSErr FSMakeFSSpec(int16_t, int32_t, const uint8_t *, FSSpec *);
extern OSErr FSpCreate(const FSSpec *, uint32_t, uint32_t, int16_t);
extern OSErr FSpOpenDF(const FSSpec *, int8_t, int16_t *);
extern OSErr FSWrite(int16_t, int32_t *, const void *);
extern OSErr SetFPos(int16_t, int16_t, int32_t);
extern OSErr FSClose(int16_t);
extern OSErr FlushVol(const uint8_t *, int16_t);
extern void ExitToShell(void);
extern void LLDebugStr(const uint8_t *message);        /* Debugger */
extern void InitGraf(void *);
extern void InitFonts(void);
extern void InitWindows(void);
extern void InitMenus(void);
extern void TEInit(void);
extern void InitDialogs(void *);
extern void InitCursor(void);
extern uint32_t TickCount(void);
extern void Delay(uint32_t ticks, uint32_t *final);
extern int32_t RegistryEntryIterateCreate(void **cookie);
extern int32_t RegistryEntryIterateDispose(void **cookie);
extern int32_t RegistryEntrySearch(void **cookie, uint32_t relationship, RegID *found, uint8_t *done,
                                   const char *name, const void *value, uint32_t size);
extern int32_t RegistryPropertyGet(const RegID *, const char *, void *, uint32_t *);

void *memset(void *d, int c, size_t n) { unsigned char *p = d; while (n--) *p++ = (unsigned char)c; return d; }
void *memcpy(void *d, const void *s, size_t n)
{
    unsigned char *p = d;
    const unsigned char *q = s;
    while (n--)
        *p++ = *q++;
    return d;
}

static FSSpec g_log;
static uint8_t g_buffer[USB_BUFFER_SIZE(512u)] __attribute__((aligned(8)));
#define DATA ((uint8_t *)USB_BUFFER_DATA(g_buffer))

/* %s, %d, %x (8 hex digits), %h (2), %w (4). */
static void say(const char *fmt, ...)
{
    static char line[300];
    static const char hexd[] = "0123456789ABCDEF";
    int32_t n = 0;
    int16_t ref;
    va_list ap;

    va_start(ap, fmt);
    for (const char *p = fmt; *p && n < 280; p++) {
        if (*p != '%') { line[n++] = *p; continue; }
        p++;
        if (*p == 's') {
            const char *s = va_arg(ap, const char *);
            while (*s && n < 280)
                line[n++] = *s++;
        } else if (*p == 'd') {
            int32_t v = va_arg(ap, int32_t);
            uint32_t u = v < 0 ? 0u - (uint32_t)v : (uint32_t)v;
            char t[12];
            int k = 0;
            if (v < 0)
                line[n++] = '-';
            do { t[k++] = (char)('0' + u % 10u); u /= 10u; } while (u);
            while (k)
                line[n++] = t[--k];
        } else {
            uint32_t u = va_arg(ap, uint32_t);
            for (int sh = *p == 'h' ? 4 : *p == 'w' ? 12 : 28; sh >= 0; sh -= 4)
                line[n++] = hexd[(u >> sh) & 0xFu];
        }
    }
    va_end(ap);
    line[n++] = '\r';
    if (FSpOpenDF(&g_log, 3, &ref) != 0)
        return;
    (void)SetFPos(ref, 2, 0);
    (void)FSWrite(ref, &n, line);
    (void)FSClose(ref);
    (void)FlushVol(0, g_log.vRefNum);
}

/* Without the file there is nowhere to say anything but to the debugger: the message and the File Manager's
 * result, as 8 hex digits. */
static void fail(const char *what, OSErr err)
{
    static uint8_t line[80];                /* a Pascal string */
    static const char hexd[] = "0123456789ABCDEF";
    uint32_t n = 0u, v = (uint32_t)(int32_t)err;
    int sh;

    while (what[n] != '\0' && n < 64u) {
        line[n + 1u] = (uint8_t)what[n];
        n++;
    }
    for (sh = 28; sh >= 0; sh -= 4)
        line[++n] = (uint8_t)hexd[(v >> sh) & 0xFu];
    line[0] = (uint8_t)n;
    LLDebugStr(line);
}

/* The nodes whose class code is OpenHCI's: what the plug-in's two names have to match. */
static void report_cards(void)
{
    static const uint32_t class_code = 0x000C0310u;
    void *cookie;
    RegID node;
    uint8_t done = 0;
    uint32_t relation = 5u;             /* all descendants, then "go on" */
    int32_t count = 0;

    if (RegistryEntryIterateCreate(&cookie) != 0) {
        say("CARD search failed");
        return;
    }
    while (count < 4 && RegistryEntrySearch(&cookie, relation, &node, &done, "class-code", &class_code, 4u) == 0
           && !done) {
        static char text[128];
        uint32_t size, ist[6], i;
        relation = 1u;
        count++;
        size = sizeof text - 1u;
        memset(text, 0, sizeof text);
        say("CARD name=%s", RegistryPropertyGet(&node, "name", text, &size) == 0 ? text : "(none)");
        size = sizeof text - 1u;
        memset(text, 0, sizeof text);
        if (RegistryPropertyGet(&node, "compatible", text, &size) == 0) {
            for (i = 0; i + 1u < size; i++)
                if (text[i] == 0)
                    text[i] = ' ';
            say("CARD compatible=%s", text);
        } else {
            say("CARD compatible=(none)");
        }
        size = sizeof ist;
        if (RegistryPropertyGet(&node, "driver-ist", ist, &size) == 0)
            say("CARD driver-ist set=%x member=%d", ist[0], (int32_t)ist[1]);
        else
            say("CARD driver-ist=(none)");
    }
    (void)RegistryEntryIterateDispose(&cookie);
    say("CARDS %d", count);
}

static void report_device(const USBDeviceInfo *d)
{
    uint32_t i;
    say("DEVICE bus=%d port=%d address=%d speed=%d hub=%x vid=%w pid=%w release=%w class=%h/%h/%h "
        "interface=%d class=%h/%h/%h endpoints=%d",
        (int32_t)d->bus, (int32_t)d->port, (int32_t)d->address, (int32_t)d->speed, d->hub, d->vendor, d->product,
        d->release, d->device_class, d->device_subclass, d->device_protocol, (int32_t)d->interface_number,
        d->interface_class, d->interface_subclass, d->interface_protocol, (int32_t)d->endpoint_count);
    for (i = 0; i < d->endpoint_count; i++)
        say("  ENDPOINT %h type=%d", (uint32_t)d->endpoint_address[i], (int32_t)d->endpoint_type[i]);
}

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

/* One bulk-only command (Mass Storage Class Bulk-Only Transport 1.0, sections 5 and 6): 31-byte command
 * block wrapper, data in, 13-byte status wrapper. The data is left in DATA. Returns the status byte,
 * or -1 with a line said. */
static int32_t command(USBHandle handle, uint32_t in, uint32_t out, const uint8_t *cdb, uint32_t cdb_length,
                       uint32_t length, uint32_t *got)
{
    static uint8_t status[USB_BUFFER_SIZE(64u)] __attribute__((aligned(8)));
    static uint32_t tag;
    uint8_t *s = (uint8_t *)USB_BUFFER_DATA(status);
    uint32_t actual = 0;
    int32_t r;

    tag++;
    memset(DATA, 0, 31u);
    put_le32(DATA, 0x43425355u);
    put_le32(DATA + 4, tag);
    put_le32(DATA + 8, length);
    DATA[12] = 0x80u;
    DATA[14] = (uint8_t)cdb_length;
    memcpy(DATA + 15, cdb, cdb_length);
    r = USBTransfer(handle, out, g_buffer, 31u, 0, 2000u, &actual);
    if (r != USB_OK) {
        say("COMMAND %h: command not sent, result=%d", (uint32_t)cdb[0], r);
        return -1;
    }
    *got = 0;
    if (length != 0) {
        r = USBTransfer(handle, in, g_buffer, length, USB_XFER_SHORT_OK, 5000u, got);
        if (r == USB_ERR_STALL)
            (void)USBClearStall(handle, in);
        else if (r != USB_OK) {
            say("COMMAND %h: data phase result=%d", (uint32_t)cdb[0], r);
            return -1;
        }
    }
    r = USBTransfer(handle, in, status, 13u, USB_XFER_SHORT_OK, 5000u, &actual);
    if (r != USB_OK || actual != 13u || s[0] != 0x55u || s[1] != 0x53u || s[2] != 0x42u || s[3] != 0x53u) {
        say("COMMAND %h: status phase result=%d length=%d", (uint32_t)cdb[0], r, (int32_t)actual);
        return -1;
    }
    return s[12];
}

static void read_first_sector(const USBDeviceInfo *d)
{
    static const uint8_t test_unit_ready[6] = { 0x00 };
    static const uint8_t request_sense[6] = { 0x03, 0, 0, 0, 18, 0 };
    static const uint8_t read10[10] = { 0x28, 0, 0, 0, 0, 0, 0, 0, 1, 0 };
    USBHandle handle;
    uint32_t in = 0, out = 0, i, got = 0, sum = 0;
    int32_t r, try_count;

    for (i = 0; i < d->endpoint_count; i++)
        if (d->endpoint_type[i] == USB_TYPE_BULK) {
            if ((d->endpoint_address[i] & USB_DIR_IN) != 0)
                in = d->endpoint_address[i];
            else
                out = d->endpoint_address[i];
        }
    r = USBOpen(d->id, &handle);
    say("OPEN disk result=%d in=%h out=%h", r, in, out);
    if (r != USB_OK || in == 0 || out == 0)
        return;
    /* a disk reports "unit attention" first; ask what it has to say and try again */
    for (try_count = 0; try_count < 5; try_count++) {
        uint32_t final;
        r = command(handle, in, out, test_unit_ready, 6u, 0u, &got);
        if (r <= 0)
            break;
        (void)command(handle, in, out, request_sense, 6u, 18u, &got);
        say("SENSE key=%h asc=%h", (uint32_t)(DATA[2] & 15u), (uint32_t)DATA[12]);
        Delay(30u, &final);
    }
    say("READY status=%d", r);
    r = command(handle, in, out, read10, 10u, 512u, &got);
    say("READ sector 0 status=%d bytes=%d", r, (int32_t)got);
    if (r == 0 && got == 512u) {
        for (i = 0; i < 512u; i++)
            sum = (sum << 1 | sum >> 31) ^ DATA[i];
        say("SECTOR first=%h%h%h%h%h%h%h%h signature=%h%h check=%x", (uint32_t)DATA[0], (uint32_t)DATA[1],
            (uint32_t)DATA[2], (uint32_t)DATA[3], (uint32_t)DATA[4], (uint32_t)DATA[5], (uint32_t)DATA[6],
            (uint32_t)DATA[7], (uint32_t)DATA[510], (uint32_t)DATA[511], sum);
    }
    say("CLOSE result=%d", USBClose(handle));
}

void USBTest_Main(void)
{
    static uint32_t quickdraw[64];
    static const uint8_t name[] = "\017USBTest Results";  /* 017: the 15 characters */
    static USBDeviceID ids[32];
    static USBDeviceInfo info, disk;
    uint32_t count = 0, i, final, wait;
    int32_t r;
    OSErr err;

    InitGraf(&quickdraw[63]);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    err = FSMakeFSSpec(0, 2, name, &g_log);             /* in the startup volume's top folder */
    if (err == -43)                                     /* not there yet: the FSSpec is good */
        err = FSpCreate(&g_log, 0x74747874u /* ttxt */, 0x54455854u /* TEXT */, 0);
    else if (err == 0)
        err = -48;                                      /* a second start does nothing */
    if (err != 0) {
        fail("USBTest: no results file, error ", err);
        ExitToShell();
    }
    say("USBTEST BEGIN");
    report_cards();
    /* the family may still be looking at the ports */
    for (wait = 0; wait < 20u; wait++) {
        r = USBGetDeviceList(ids, 32u, &count);
        if (r == USB_OK && count != 0)
            break;
        Delay(60u, &final);
    }
    Delay(180u, &final);
    r = USBGetDeviceList(ids, 32u, &count);
    say("LIST result=%d count=%d", r, (int32_t)count);
    disk.endpoint_count = 0;
    disk.id = 0;
    for (i = 0; r == USB_OK && i < count && i < 32u; i++) {
        int32_t got = USBGetDeviceInfo(ids[i], &info);
        if (got != USB_OK) {
            say("INFO result=%d", got);
            continue;
        }
        report_device(&info);
        if (disk.id == 0 && info.interface_class == USB_CLASS_MASS_STORAGE && info.interface_protocol == 0x50u)
            memcpy(&disk, &info, sizeof disk);
    }
    if (disk.id != 0)
        read_first_sector(&disk);
    else
        say("NO DISK");
    say("USBTEST END");
    ExitToShell();
}
