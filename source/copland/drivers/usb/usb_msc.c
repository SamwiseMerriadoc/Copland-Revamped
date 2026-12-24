/*
 * usb_msc.c: see usb_msc.h.
 *
 * The one rule about writing: a command whose end is unclear (no valid status) may or may not have been
 * carried out. The reset recovery (5.3.4) brings the device back, and the write is then reported as
 * failed; it is not sent again. A write is only sent again when the device says it did not execute it
 * (CHECK CONDITION with UNIT ATTENTION), and never after "the medium may have changed".
 */
#include "usb_msc.h"

#define CBW_LENGTH          31u
#define CSW_LENGTH          13u
#define TIMEOUT_COMMAND     5000u
#define TIMEOUT_DATA        10000u
#define TIMEOUT_FLUSH       30000u
#define READY_TRIES         40u         /* with READY_PAUSE_MS: a slow medium has 10 s to get ready */
#define READY_PAUSE_MS      250u
#define ATTENTION_TRIES     3u
#define RESET_REQUEST       0xFFu       /* Bulk-Only Mass Storage Reset (3.1) */

enum {                                  /* what became of one command */
    CMD_GOOD = 0,
    CMD_CHECK,                          /* a valid status: the command failed */
    CMD_UNCLEAR,                        /* no valid status; the reset recovery succeeded */
    CMD_DEAD                            /* removed, or the reset recovery failed */
};

enum {                                  /* sense keys */
    SENSE_NONE = 0, SENSE_RECOVERED = 1, SENSE_NOT_READY = 2, SENSE_ILLEGAL = 5,
    SENSE_ATTENTION = 6, SENSE_PROTECT = 7
};

#define ASC_MEDIUM_CHANGED  0x28u
#define ASC_NO_MEDIUM       0x3Au

static uint8_t *small_data(usb_msc_unit *unit)
{
    return (uint8_t *)USB_BUFFER_DATA(unit->small);
}

static uint8_t *frame_data(usb_msc_unit *unit)
{
    return (uint8_t *)USB_BUFFER_DATA(unit->frame);
}

static void clear_bytes(uint8_t *p, uint32_t length)
{
    uint32_t i;
    for (i = 0u; i < length; i++)
        p[i] = 0u;
}

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t get_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void put_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t get_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static int gone(int32_t result)
{
    /* a positive value is a USB result; a negative one is the message to the server failing */
    return result == (int32_t)USB_ERR_GONE || result < 0;
}

static int lost(usb_msc_unit *unit, const char *why)
{
    unit->state = USB_MSC_DEAD;
    unit->reason = why;
    return CMD_DEAD;
}

/* 5.3.4: the class reset, then the halt of Bulk-In and of Bulk-Out cleared, in this order. */
static int reset_recovery(usb_msc_unit *unit)
{
    USBControlRequest request;
    uint32_t actual = 0u;
    int32_t a, b, c;

    request.request_type = 0x21u;                       /* class, to the interface, host to device */
    request.request = RESET_REQUEST;
    request.value = 0u;
    request.index = unit->interface_number;
    request.length = 0u;
    request.timeout_ms = TIMEOUT_COMMAND;
    a = USBControl(unit->handle, &request, unit->small, &actual);
    if (gone(a))
        return lost(unit, "the device was removed");
    b = USBClearStall(unit->handle, unit->ep_in);
    c = USBClearStall(unit->handle, unit->ep_out);
    if (a != (int32_t)USB_OK || b != (int32_t)USB_OK || c != (int32_t)USB_OK)
        return lost(unit, "the reset recovery failed");
    return CMD_UNCLEAR;
}

/* The status stage (6.7.2): a stall is cleared once and the status asked for again. */
static int read_status(usb_msc_unit *unit, uint32_t length, uint32_t timeout, uint32_t *residue)
{
    const uint8_t *s = frame_data(unit);
    uint32_t actual = 0u, attempt;
    int32_t result = (int32_t)USB_ERR_STALL;

    for (attempt = 0u; attempt < 2u && result == (int32_t)USB_ERR_STALL; attempt++) {
        result = USBTransfer(unit->handle, unit->ep_in, unit->frame, CSW_LENGTH, USB_XFER_SHORT_OK,
                             timeout, &actual);
        if (result == (int32_t)USB_ERR_STALL && attempt == 0u &&
            USBClearStall(unit->handle, unit->ep_in) != (int32_t)USB_OK)
            return reset_recovery(unit);
    }
    if (gone(result))
        return lost(unit, "the device was removed");
    /* 6.3: valid (length, signature, tag) and meaningful (status, residue) */
    if (result != (int32_t)USB_OK || actual != CSW_LENGTH || get_le32(s) != 0x53425355u ||
        get_le32(s + 4) != unit->tag || s[12] > 1u || get_le32(s + 8) > length)
        return reset_recovery(unit);                    /* includes status 2, phase error */
    *residue = get_le32(s + 8);
    return s[12] == 0u ? CMD_GOOD : CMD_CHECK;
}

/*
 * One command: CBW, data, CSW. `data` is a USBTransfer buffer (header included). *moved is what the data
 * stage carried less what the device says it did not use.
 */
static int command(usb_msc_unit *unit, const uint8_t *cdb, uint32_t cdb_length, int data_in, void *data,
                   uint32_t length, uint32_t timeout, uint32_t *moved)
{
    uint8_t *cbw = frame_data(unit);
    uint32_t actual = 0u, carried = 0u, residue = 0u, i;
    int32_t result;
    int outcome;

    *moved = 0u;
    unit->tag++;
    clear_bytes(cbw, CBW_LENGTH);
    put_le32(cbw, 0x43425355u);
    put_le32(cbw + 4, unit->tag);
    put_le32(cbw + 8, length);
    cbw[12] = data_in != 0 ? 0x80u : 0u;
    cbw[14] = (uint8_t)cdb_length;                      /* byte 13: logical unit 0 */
    for (i = 0u; i < cdb_length; i++)
        cbw[15u + i] = cdb[i];
    result = USBTransfer(unit->handle, unit->ep_out, unit->frame, CBW_LENGTH, 0u, TIMEOUT_COMMAND, &actual);
    if (gone(result))
        return lost(unit, "the device was removed");
    if (result != (int32_t)USB_OK || actual != CBW_LENGTH)
        return reset_recovery(unit);                    /* 5.3.1: a CBW the device does not take */

    if (length != 0u) {
        result = USBTransfer(unit->handle, data_in != 0 ? unit->ep_in : unit->ep_out, data, length,
                             data_in != 0 ? USB_XFER_SHORT_OK : 0u, timeout, &carried);
        if (gone(result))
            return lost(unit, "the device was removed");
        if (result == (int32_t)USB_ERR_STALL) {         /* 6.7: the status still follows */
            if (USBClearStall(unit->handle, data_in != 0 ? unit->ep_in : unit->ep_out) != (int32_t)USB_OK)
                return reset_recovery(unit);
        } else if (result != (int32_t)USB_OK) {
            return reset_recovery(unit);
        }
    }
    outcome = read_status(unit, length, timeout, &residue);
    if (outcome == CMD_GOOD || outcome == CMD_CHECK)
        *moved = length - residue < carried ? length - residue : carried;
    return outcome;
}

/* REQUEST SENSE after a CHECK CONDITION. CMD_GOOD: sense_key and sense_code are set. */
static int request_sense(usb_msc_unit *unit)
{
    static const uint8_t cdb[6] = { 0x03u, 0u, 0u, 0u, 18u, 0u };
    uint32_t moved = 0u;
    int outcome;

    outcome = command(unit, cdb, 6u, 1, unit->small, 18u, TIMEOUT_DATA, &moved);
    if (outcome == CMD_GOOD && moved >= 14u) {
        unit->sense_key = small_data(unit)[2] & 0x0Fu;
        unit->sense_code = small_data(unit)[12];
        return CMD_GOOD;
    }
    return outcome == CMD_DEAD ? CMD_DEAD : CMD_UNCLEAR;
}

/* ---- identification ------------------------------------------------------------------------------ */
static int inquiry(usb_msc_unit *unit)
{
    static const uint8_t cdb[6] = { 0x12u, 0u, 0u, 0u, 36u, 0u };
    uint32_t moved = 0u, type, attempt;
    int outcome = CMD_UNCLEAR;

    for (attempt = 0u; attempt < ATTENTION_TRIES && outcome != CMD_GOOD && outcome != CMD_DEAD; attempt++) {
        outcome = command(unit, cdb, 6u, 1, unit->small, 36u, TIMEOUT_DATA, &moved);
        if (outcome == CMD_CHECK)
            (void)request_sense(unit);
    }
    if (outcome != CMD_GOOD || moved < 1u)
        return 0;
    type = small_data(unit)[0] & 0x1Fu;
    if (type != 0u && type != 0x0Eu) {                  /* direct access, or the reduced block set */
        unit->state = USB_MSC_REFUSED;
        unit->reason = "not a disk (SCSI device type is neither 00h nor 0Eh)";
    }
    return 1;
}

static int test_unit_ready(usb_msc_unit *unit)
{
    static const uint8_t cdb[6] = { 0u, 0u, 0u, 0u, 0u, 0u };
    uint32_t moved = 0u, attempt;

    for (attempt = 0u; attempt < READY_TRIES && unit->state != USB_MSC_DEAD; attempt++) {
        int outcome = command(unit, cdb, 6u, 0, unit->small, 0u, TIMEOUT_COMMAND, &moved);
        if (outcome == CMD_GOOD)
            return 1;
        if (outcome == CMD_CHECK && request_sense(unit) == CMD_GOOD) {
            if (unit->sense_key == SENSE_NOT_READY && unit->sense_code == ASC_NO_MEDIUM) {
                unit->state = USB_MSC_EMPTY;
                unit->reason = "no medium";
                return 1;
            }
            if (unit->sense_key == SENSE_ATTENTION)
                continue;                               /* reported once; ask again at once */
        }
        usb_msc_delay(READY_PAUSE_MS);
    }
    return 0;
}

static int read_capacity(usb_msc_unit *unit)
{
    static const uint8_t cdb[10] = { 0x25u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u };
    uint32_t moved = 0u, attempt, last;
    int outcome = CMD_UNCLEAR;

    for (attempt = 0u; attempt < ATTENTION_TRIES && outcome != CMD_GOOD && outcome != CMD_DEAD; attempt++) {
        outcome = command(unit, cdb, 10u, 1, unit->small, 8u, TIMEOUT_DATA, &moved);
        if (outcome == CMD_CHECK)
            (void)request_sense(unit);
    }
    if (outcome != CMD_GOOD || moved != 8u)
        return 0;
    last = get_be32(small_data(unit));
    if (get_be32(small_data(unit) + 4) != USB_MSC_BLOCK) {
        unit->state = USB_MSC_REFUSED;
        unit->reason = "the block size is not 512 bytes";
    } else if (last == 0xFFFFFFFFu) {
        unit->state = USB_MSC_REFUSED;
        unit->reason = "larger than READ CAPACITY(10) can say (2 TB)";
    } else {
        unit->blocks = last + 1u;
    }
    return 1;
}

/* Byte 2, bit 7 of the MODE SENSE(6) header. A device that refuses the command is taken as writable: a
 * write to a protected medium then fails by itself (DATA PROTECT). */
static void mode_sense(usb_msc_unit *unit)
{
    static const uint8_t cdb[6] = { 0x1Au, 0u, 0x3Fu, 0u, 192u, 0u };
    uint32_t moved = 0u;
    int outcome = command(unit, cdb, 6u, 1, unit->small, 192u, TIMEOUT_DATA, &moved);

    if (outcome == CMD_GOOD && moved >= 4u)
        unit->write_protected = (small_data(unit)[2] & 0x80u) != 0u ? 1u : 0u;
    else if (outcome == CMD_CHECK)
        (void)request_sense(unit);
}

static int find_endpoints(usb_msc_unit *unit, const USBDeviceInfo *info)
{
    uint32_t i;

    for (i = 0u; i < info->endpoint_count && i < 8u; i++) {
        uint32_t address = info->endpoint_address[i];
        if (info->endpoint_type[i] != USB_TYPE_BULK)
            continue;
        if ((address & USB_DIR_IN) != 0u && unit->ep_in == 0u)
            unit->ep_in = address;
        else if ((address & USB_DIR_IN) == 0u && unit->ep_out == 0u)
            unit->ep_out = address;
    }
    return unit->ep_in != 0u && unit->ep_out != 0u;
}

int32_t usb_msc_start(usb_msc_unit *unit, USBDeviceID id)
{
    USBDeviceInfo info;

    if (USBGetDeviceInfo(id, &info) != (int32_t)USB_OK)
        return (int32_t)USB_MSC_ERR_GONE;
    if (info.interface_class != 0x08u || info.interface_subclass != 0x06u || info.interface_protocol != 0x50u ||
        !find_endpoints(unit, &info))
        return (int32_t)USB_MSC_ERR_IO;
    unit->interface_number = info.interface_number;
    if (USBOpen(id, &unit->handle) != (int32_t)USB_OK)
        return (int32_t)USB_MSC_ERR_IO;
    unit->state = USB_MSC_READY;
    /* each step may end the matter by itself: EMPTY or REFUSED */
    if (inquiry(unit) && (unit->state != USB_MSC_READY || test_unit_ready(unit)) &&
        (unit->state != USB_MSC_READY || read_capacity(unit))) {
        if (unit->state == USB_MSC_READY)
            mode_sense(unit);
        if (unit->state != USB_MSC_DEAD)
            return (int32_t)USB_MSC_OK;
    }
    usb_msc_stop(unit);
    return (int32_t)USB_MSC_ERR_IO;
}

void usb_msc_stop(usb_msc_unit *unit)
{
    if (unit->handle != 0u)
        (void)USBClose(unit->handle);
    unit->handle = 0u;
    unit->state = USB_MSC_DEAD;
}

/* ---- reading and writing ------------------------------------------------------------------------- */
static int32_t state_result(const usb_msc_unit *unit)
{
    switch (unit->state) {
    case USB_MSC_READY:   return (int32_t)USB_MSC_OK;
    case USB_MSC_EMPTY:   return (int32_t)USB_MSC_ERR_NO_MEDIUM;
    case USB_MSC_CHANGED: return (int32_t)USB_MSC_ERR_CHANGED;
    case USB_MSC_DEAD:    return (int32_t)USB_MSC_ERR_GONE;
    default:              return (int32_t)USB_MSC_ERR_IO;
    }
}

/*
 * One command that may be sent again, within the rules at the top. repeat_unclear: the command changes
 * nothing that a second execution could spoil (reading, flushing), so once after a recovery it goes again.
 */
static int32_t run(usb_msc_unit *unit, const uint8_t *cdb, int data_in, void *data, uint32_t length,
                   uint32_t timeout, int repeat_unclear)
{
    uint32_t attention = 0u, unclear = 0u, moved = 0u;

    for (;;) {
        int outcome = command(unit, cdb, 10u, data_in, data, length, timeout, &moved);

        if (outcome == CMD_CHECK) {
            outcome = request_sense(unit);
            if (outcome == CMD_GOOD) {
                if (unit->sense_key == SENSE_ATTENTION) {
                    if (unit->sense_code == ASC_MEDIUM_CHANGED) {
                        unit->state = USB_MSC_CHANGED;
                        unit->reason = "the medium may have changed";
                        return (int32_t)USB_MSC_ERR_CHANGED;
                    }
                    if (++attention < ATTENTION_TRIES)
                        continue;                       /* not executed */
                    return (int32_t)USB_MSC_ERR_IO;
                }
                if (unit->sense_key == SENSE_RECOVERED && moved == length)
                    return (int32_t)USB_MSC_OK;
                if (unit->sense_key == SENSE_NOT_READY && unit->sense_code == ASC_NO_MEDIUM) {
                    unit->state = USB_MSC_EMPTY;
                    unit->reason = "no medium";
                    return (int32_t)USB_MSC_ERR_NO_MEDIUM;
                }
                if (unit->sense_key == SENSE_PROTECT) {
                    unit->write_protected = 1u;
                    return (int32_t)USB_MSC_ERR_PROTECTED;
                }
                return (int32_t)USB_MSC_ERR_IO;
            }
            if (outcome == CMD_DEAD)
                return (int32_t)USB_MSC_ERR_GONE;
            return (int32_t)USB_MSC_ERR_IO;
        }
        if (outcome == CMD_GOOD)                        /* a short transfer is not a success */
            return moved == length ? (int32_t)USB_MSC_OK : (int32_t)USB_MSC_ERR_IO;
        if (outcome == CMD_DEAD)
            return (int32_t)USB_MSC_ERR_GONE;
        if (repeat_unclear == 0 || unclear++ != 0u)
            return (int32_t)USB_MSC_ERR_IO;
    }
}

static int32_t blocks(usb_msc_unit *unit, int write, uint32_t lba, uint32_t count)
{
    uint8_t cdb[10];
    int32_t result = state_result(unit);

    if (result != (int32_t)USB_MSC_OK)
        return result;
    if (lba > unit->blocks || count > unit->blocks - lba)
        return (int32_t)USB_MSC_ERR_RANGE;
    if (write != 0 && unit->write_protected != 0u)
        return (int32_t)USB_MSC_ERR_PROTECTED;
    while (count != 0u && result == (int32_t)USB_MSC_OK) {
        uint32_t now = count > USB_MSC_CHUNK / USB_MSC_BLOCK ? USB_MSC_CHUNK / USB_MSC_BLOCK : count;
        uint32_t bytes = now * USB_MSC_BLOCK;

        clear_bytes(cdb, 10u);
        cdb[0] = write != 0 ? 0x2Au : 0x28u;            /* WRITE(10), READ(10) */
        put_be32(cdb + 2, lba);
        cdb[7] = (uint8_t)(now >> 8);
        cdb[8] = (uint8_t)now;
        if (write != 0 && usb_msc_copy(unit->context, 1, USB_BUFFER_DATA(unit->buffer), bytes) != 0)
            return (int32_t)USB_MSC_ERR_IO;
        result = run(unit, cdb, write == 0, unit->buffer, bytes, TIMEOUT_DATA, write == 0);
        if (result == (int32_t)USB_MSC_OK && write == 0 &&
            usb_msc_copy(unit->context, 0, USB_BUFFER_DATA(unit->buffer), bytes) != 0)
            return (int32_t)USB_MSC_ERR_IO;
        lba += now;
        count -= now;
    }
    return result;
}

int32_t usb_msc_read(usb_msc_unit *unit, uint32_t lba, uint32_t count)
{
    return blocks(unit, 0, lba, count);
}

int32_t usb_msc_write(usb_msc_unit *unit, uint32_t lba, uint32_t count)
{
    return blocks(unit, 1, lba, count);
}

/* SYNCHRONIZE CACHE(10). A device without a cache refuses it as an illegal request: nothing to do. */
int32_t usb_msc_flush(usb_msc_unit *unit)
{
    static const uint8_t cdb[10] = { 0x35u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u };
    int32_t result = state_result(unit);

    if (result != (int32_t)USB_MSC_OK)
        return result;
    unit->sense_key = SENSE_NONE;
    result = run(unit, cdb, 0, unit->small, 0u, TIMEOUT_FLUSH, 1);
    if (result == (int32_t)USB_MSC_ERR_IO && unit->sense_key == SENSE_ILLEGAL)
        return (int32_t)USB_MSC_OK;
    return result;
}
