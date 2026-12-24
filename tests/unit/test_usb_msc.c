/*
 * test_usb_msc.c: host test of usb_msc.c against a made-up Bulk-Only disk that stands in for USBLib. The
 * device follows the Bulk-Only Transport 1.0 rules strictly: it counts a host that sends a new command
 * without the recovery it asked for, or clears the halts in the wrong order.
 */

#define USB_TEST_BARE_HEAP
#define USB_TEST_BARE_MAIN
#include "usb_test_bare.h"
#include "usb_msc.h"

static int checks, failures;

#define CHECK(c) do { checks++; if (!(c)) { failures++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

#define BLOCKS 1024u
#define EP_IN  0x81u
#define EP_OUT 0x02u

enum fault {
    F_NONE, F_STALL_CBW, F_STALL_DATA, F_STALL_CSW, F_STALL_CSW_TWICE, F_BAD_SIGNATURE, F_BAD_TAG,
    F_SHORT_CSW, F_PHASE_ERROR, F_BIG_RESIDUE, F_TIMEOUT_DATA, F_TIMEOUT_CSW, F_SHORT_DATA, F_GONE_CBW,
    F_GONE_DATA, F_GONE_CSW, F_CHECK
};

enum { AT_CBW, AT_DATA, AT_CSW };

static struct device {
    uint8_t  disk[BLOCKS * 512u];
    uint32_t capacity_last, block_size, type, protected_medium, no_medium, no_mode_sense, no_sync;
    uint32_t not_ready_left, reset_fails, gone, open;
    /* the command in progress */
    uint8_t  cdb[16];
    uint32_t tag, length, residue, stage, status, dir_in, needs_reset, reset_step;
    uint32_t halted_in, halted_out;
    uint32_t sense_key, asc;
    /* the planted fault: on the `when`th command (0 = next) with opcode `opcode` (0x100 = any) */
    enum fault fault;
    uint32_t fault_opcode, fault_skip, fault_key, fault_asc, fault_repeat;
    enum fault active;
    uint32_t csw_stalls;
    /* what happened */
    uint32_t violations, resets, commands[256], executed_writes, largest, delays;
} dev;

static void reset_device(void)
{
    memset(&dev, 0, sizeof dev);
    dev.capacity_last = BLOCKS - 1u;
    dev.block_size = 512u;
}

static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/* ---- USBLib, as usb_msc.c sees it ---------------------------------------------------------------- */
int32_t USBGetDeviceInfo(USBDeviceID id, USBDeviceInfo *info)
{
    if (dev.gone != 0u || id != 0x100u)
        return (int32_t)USB_ERR_GONE;
    memset(info, 0, sizeof *info);
    info->id = id;
    info->interface_class = 0x08u;
    info->interface_subclass = 0x06u;
    info->interface_protocol = 0x50u;
    info->interface_number = 3u;
    info->endpoint_count = 2u;
    info->endpoint_address[0] = EP_IN;
    info->endpoint_address[1] = EP_OUT;
    info->endpoint_type[0] = info->endpoint_type[1] = USB_TYPE_BULK;
    return (int32_t)USB_OK;
}

int32_t USBOpen(USBDeviceID id, USBHandle *handle)
{
    (void)id;
    dev.open++;
    *handle = 7u;
    return (int32_t)USB_OK;
}

int32_t USBClose(USBHandle handle)
{
    CHECK(handle == 7u);
    dev.open--;
    return (int32_t)USB_OK;
}

int32_t USBControl(USBHandle handle, const USBControlRequest *request, void *buffer, uint32_t *actual)
{
    (void)handle;
    (void)buffer;
    *actual = 0u;
    if (dev.gone != 0u)
        return (int32_t)USB_ERR_GONE;
    CHECK(request->request_type == 0x21u && request->request == 0xFFu && request->value == 0u &&
          request->index == 3u && request->length == 0u);
    if (dev.reset_fails != 0u)
        return (int32_t)USB_ERR_NO_RESPONSE;
    dev.resets++;
    dev.stage = AT_CBW;
    dev.needs_reset = 0u;
    dev.reset_step = 1u;
    return (int32_t)USB_OK;
}

int32_t USBClearStall(USBHandle handle, uint32_t endpoint)
{
    (void)handle;
    if (dev.gone != 0u)
        return (int32_t)USB_ERR_GONE;
    if (dev.reset_step == 1u) {
        if (endpoint != EP_IN)
            dev.violations++;
        dev.reset_step = 2u;
    } else if (dev.reset_step == 2u) {
        if (endpoint != EP_OUT)
            dev.violations++;
        dev.reset_step = 0u;
    }
    if (endpoint == EP_IN)
        dev.halted_in = 0u;
    else
        dev.halted_out = 0u;
    return (int32_t)USB_OK;
}

static void answer(uint8_t *out, uint32_t room, const uint8_t *data, uint32_t size, uint32_t *actual)
{
    uint32_t n = size < room ? size : room;
    memcpy(out, data, n);
    *actual = n;
}

/* The command has arrived: what it will answer. */
static void accept_command(void)
{
    uint32_t op = dev.cdb[0];

    dev.commands[op]++;
    dev.status = 0u;
    dev.residue = 0u;
    dev.active = F_NONE;
    dev.csw_stalls = 0u;
    if (dev.fault != F_NONE && (dev.fault_opcode == 0x100u || dev.fault_opcode == op)) {
        if (dev.fault_skip != 0u) {
            dev.fault_skip--;
        } else {
            dev.active = dev.fault;
            if (dev.fault_repeat != 0u)
                dev.fault_repeat--;
            else
                dev.fault = F_NONE;
        }
    }
    if (dev.active == F_CHECK) {
        dev.status = 1u;
        dev.sense_key = dev.fault_key;
        dev.asc = dev.fault_asc;
    } else if (op != 0x03u && op != 0x12u && dev.no_medium != 0u) {
        dev.status = 1u;
        dev.sense_key = 2u;
        dev.asc = 0x3Au;
    } else if (op == 0x00u && dev.not_ready_left != 0u) {
        dev.not_ready_left--;
        dev.status = 1u;
        dev.sense_key = 2u;
        dev.asc = 0x04u;
    } else if ((op == 0x1Au && dev.no_mode_sense != 0u) || (op == 0x35u && dev.no_sync != 0u)) {
        dev.status = 1u;
        dev.sense_key = 5u;
        dev.asc = 0x20u;
    } else if (op == 0x2Au && dev.protected_medium != 0u) {
        dev.status = 1u;
        dev.sense_key = 7u;
        dev.asc = 0x27u;
    }
    if (dev.length > dev.largest)
        dev.largest = dev.length;
}

int32_t USBTransfer(USBHandle handle, uint32_t endpoint, void *buffer, uint32_t length, uint32_t flags,
                    uint32_t timeout_ms, uint32_t *actual)
{
    uint8_t *data = (uint8_t *)USB_BUFFER_DATA(buffer);
    uint32_t op, lba, count;

    (void)handle;
    (void)flags;
    CHECK(timeout_ms != 0u);                            /* nothing may wait for ever */
    *actual = 0u;
    if (dev.gone != 0u)
        return (int32_t)USB_ERR_GONE;
    if ((endpoint == EP_IN && dev.halted_in != 0u) || (endpoint == EP_OUT && dev.halted_out != 0u))
        return (int32_t)USB_ERR_HALTED;

    if (dev.stage == AT_CBW) {
        if (endpoint != EP_OUT || length != 31u || le32(data) != 0x43425355u || dev.needs_reset != 0u ||
            dev.reset_step != 0u) {
            dev.violations++;
            return (int32_t)USB_ERR_TIMEOUT;
        }
        dev.tag = le32(data + 4);
        dev.length = le32(data + 8);
        dev.dir_in = data[12] & 0x80u;
        CHECK(data[13] == 0u && data[14] >= 6u && data[14] <= 16u);
        memcpy(dev.cdb, data + 15, 16u);
        accept_command();
        if (dev.active == F_GONE_CBW) {
            dev.gone = 1u;
            return (int32_t)USB_ERR_GONE;
        }
        if (dev.active == F_STALL_CBW) {
            dev.halted_out = dev.halted_in = 1u;
            dev.needs_reset = 1u;
            return (int32_t)USB_ERR_STALL;
        }
        dev.stage = dev.length != 0u ? AT_DATA : AT_CSW;
        *actual = 31u;
        return (int32_t)USB_OK;
    }

    if (dev.stage == AT_DATA) {
        op = dev.cdb[0];
        lba = ((uint32_t)dev.cdb[2] << 24) | ((uint32_t)dev.cdb[3] << 16) | ((uint32_t)dev.cdb[4] << 8) | dev.cdb[5];
        count = ((uint32_t)dev.cdb[7] << 8) | dev.cdb[8];
        CHECK(length == dev.length && endpoint == (dev.dir_in != 0u ? EP_IN : EP_OUT));
        dev.stage = AT_CSW;
        if (dev.active == F_GONE_DATA) {
            dev.gone = 1u;
            return (int32_t)USB_ERR_GONE;
        }
        if (dev.active == F_TIMEOUT_DATA) {
            if (op == 0x2Au) {                          /* the unclear case: it was written after all */
                memcpy(dev.disk + lba * 512u, data, count * 512u);
                dev.executed_writes++;
            }
            dev.needs_reset = 1u;
            return (int32_t)USB_ERR_TIMEOUT;
        }
        if (dev.status != 0u || dev.active == F_STALL_DATA) {
            if (dev.dir_in != 0u)
                dev.halted_in = 1u;
            else
                dev.halted_out = 1u;
            dev.residue = dev.length;
            dev.status = 1u;
            if (dev.active == F_STALL_DATA) {
                dev.sense_key = 3u;
                dev.asc = 0x11u;
            }
            return (int32_t)USB_ERR_STALL;
        }
        if (op == 0x12u) {
            uint8_t inquiry[36] = { 0 };
            inquiry[0] = (uint8_t)dev.type;
            inquiry[1] = 0x80u;
            answer(data, length, inquiry, 36u, actual);
        } else if (op == 0x03u) {
            uint8_t sense[18] = { 0 };
            sense[0] = 0x70u;
            sense[2] = (uint8_t)dev.sense_key;
            sense[7] = 10u;
            sense[12] = (uint8_t)dev.asc;
            answer(data, length, sense, 18u, actual);
        } else if (op == 0x25u) {
            uint8_t capacity[8];
            be32(capacity, dev.capacity_last);
            be32(capacity + 4, dev.block_size);
            answer(data, length, capacity, 8u, actual);
        } else if (op == 0x1Au) {
            uint8_t header[4] = { 3u, 0u, 0u, 0u };
            header[2] = dev.protected_medium != 0u ? 0x80u : 0u;
            answer(data, length, header, 4u, actual);
        } else if (op == 0x28u || op == 0x2Au) {
            CHECK(count * 512u == length && lba + count <= BLOCKS);
            if (op == 0x28u) {
                uint32_t n = dev.active == F_SHORT_DATA ? length - 512u : length;
                memcpy(data, dev.disk + lba * 512u, n);
                *actual = n;
            } else {
                uint32_t n = dev.active == F_SHORT_DATA ? length - 512u : length;
                memcpy(dev.disk + lba * 512u, data, n);
                dev.executed_writes++;
                *actual = length;
            }
        } else {
            dev.violations++;
        }
        dev.residue = dev.active == F_SHORT_DATA ? 512u : dev.length - *actual;
        return (int32_t)USB_OK;
    }

    /* the status stage */
    if (endpoint != EP_IN || length != 13u) {
        dev.violations++;
        return (int32_t)USB_ERR_TIMEOUT;
    }
    if (dev.active == F_GONE_CSW) {
        dev.gone = 1u;
        return (int32_t)USB_ERR_GONE;
    }
    if (dev.active == F_TIMEOUT_CSW) {
        dev.needs_reset = 1u;
        return (int32_t)USB_ERR_TIMEOUT;
    }
    if ((dev.active == F_STALL_CSW && dev.csw_stalls < 1u) ||
        (dev.active == F_STALL_CSW_TWICE && dev.csw_stalls < 2u)) {
        dev.csw_stalls++;
        dev.halted_in = 1u;
        if (dev.csw_stalls == 2u)
            dev.needs_reset = 1u;
        return (int32_t)USB_ERR_STALL;
    }
    if (dev.cdb[0] == 0x2Au && dev.status == 0u && dev.length != 0u && dev.executed_writes == 0u)
        dev.violations++;
    memset(data, 0, 13u);
    data[0] = 0x55u; data[1] = 0x53u; data[2] = 0x42u; data[3] = 0x53u;
    data[4] = (uint8_t)dev.tag; data[5] = (uint8_t)(dev.tag >> 8);
    data[6] = (uint8_t)(dev.tag >> 16); data[7] = (uint8_t)(dev.tag >> 24);
    data[8] = (uint8_t)dev.residue; data[9] = (uint8_t)(dev.residue >> 8);
    data[10] = (uint8_t)(dev.residue >> 16); data[11] = (uint8_t)(dev.residue >> 24);
    data[12] = (uint8_t)dev.status;
    *actual = 13u;
    if (dev.active == F_BAD_SIGNATURE)
        data[0] = 0u;
    if (dev.active == F_BAD_TAG)
        data[4] ^= 1u;
    if (dev.active == F_SHORT_CSW)
        *actual = 12u;
    if (dev.active == F_PHASE_ERROR)
        data[12] = 2u;
    if (dev.active == F_BIG_RESIDUE) {
        data[11] = 0x7Fu;
    }
    if (dev.active == F_BAD_SIGNATURE || dev.active == F_BAD_TAG || dev.active == F_SHORT_CSW ||
        dev.active == F_PHASE_ERROR || dev.active == F_BIG_RESIDUE)
        dev.needs_reset = 1u;
    dev.stage = AT_CBW;
    return (int32_t)USB_OK;
}

/* ---- the surroundings ---------------------------------------------------------------------------- */
static struct request { uint8_t data[BLOCKS * 512u]; uint32_t position, fail; } req;

void usb_msc_delay(uint32_t ms)
{
    dev.delays += ms;
}

int32_t usb_msc_copy(void *context, int write, void *data, uint32_t bytes)
{
    struct request *r = (struct request *)context;
    if (r->fail != 0u || r->position + bytes > sizeof r->data)
        return -1;
    if (write != 0)
        memcpy(data, r->data + r->position, bytes);
    else
        memcpy(r->data + r->position, data, bytes);
    r->position += bytes;
    return 0;
}

/* ---- tests --------------------------------------------------------------------------------------- */
static uint32_t io_buffer[USB_BUFFER_SIZE(USB_MSC_CHUNK) / 4u];
static usb_msc_unit unit;

static int32_t start(void)
{
    memset(&unit, 0, sizeof unit);
    unit.buffer = (uint8_t *)io_buffer;
    unit.context = &req;
    return usb_msc_start(&unit, 0x100u);
}

static void plant(enum fault fault, uint32_t opcode, uint32_t skip, uint32_t repeat)
{
    dev.fault = fault;
    dev.fault_opcode = opcode;
    dev.fault_skip = skip;
    dev.fault_repeat = repeat;
}

static void plant_check(uint32_t opcode, uint32_t key, uint32_t asc, uint32_t repeat)
{
    plant(F_CHECK, opcode, 0u, repeat);
    dev.fault_key = key;
    dev.fault_asc = asc;
}

static void fill_pattern(uint8_t *p, uint32_t length, uint32_t seed)
{
    uint32_t i;
    for (i = 0u; i < length; i++)
        p[i] = (uint8_t)(i * 7u + seed + (i >> 9));
}

static int32_t do_read(uint32_t lba, uint32_t count)
{
    memset(req.data, 0, (size_t)count * 512u);
    req.position = 0u;
    return usb_msc_read(&unit, lba, count);
}

static int32_t do_write(uint32_t lba, uint32_t count, uint32_t seed)
{
    fill_pattern(req.data, count * 512u, seed);
    req.position = 0u;
    return usb_msc_write(&unit, lba, count);
}

static void test_start(void)
{
    reset_device();
    CHECK(start() == USB_MSC_OK && unit.state == USB_MSC_READY && unit.reason == NULL);
    CHECK(unit.blocks == BLOCKS && unit.write_protected == 0u && dev.open == 1u);
    CHECK(dev.commands[0x12] == 1u && dev.commands[0x25] == 1u && dev.violations == 0u);
    usb_msc_stop(&unit);
    CHECK(dev.open == 0u && usb_msc_read(&unit, 0u, 1u) == USB_MSC_ERR_GONE);

    reset_device();
    plant_check(0x00u, 6u, 0x29u, 0u);                  /* unit attention after power on */
    CHECK(start() == USB_MSC_OK && unit.state == USB_MSC_READY && dev.commands[0x00] == 2u && dev.delays == 0u);

    reset_device();
    dev.not_ready_left = 3u;
    CHECK(start() == USB_MSC_OK && unit.state == USB_MSC_READY && dev.delays == 750u);

    reset_device();
    dev.not_ready_left = 1000u;
    CHECK(start() == USB_MSC_ERR_IO && dev.open == 0u && dev.delays == 10000u);

    reset_device();
    dev.no_medium = 1u;
    CHECK(start() == USB_MSC_OK && unit.state == USB_MSC_EMPTY && unit.reason != NULL);
    CHECK(do_read(0u, 1u) == USB_MSC_ERR_NO_MEDIUM && dev.commands[0x25] == 0u && dev.violations == 0u);
    CHECK(usb_msc_flush(&unit) == USB_MSC_ERR_NO_MEDIUM);

    reset_device();
    dev.block_size = 2048u;
    CHECK(start() == USB_MSC_OK && unit.state == USB_MSC_REFUSED && unit.reason != NULL);
    CHECK(do_read(0u, 1u) == USB_MSC_ERR_IO && dev.commands[0x28] == 0u);

    reset_device();
    dev.type = 5u;                                      /* CD-ROM */
    CHECK(start() == USB_MSC_OK && unit.state == USB_MSC_REFUSED && dev.commands[0x25] == 0u);

    reset_device();
    dev.capacity_last = 0xFFFFFFFFu;
    CHECK(start() == USB_MSC_OK && unit.state == USB_MSC_REFUSED);

    reset_device();
    dev.protected_medium = 1u;
    CHECK(start() == USB_MSC_OK && unit.write_protected == 1u);
    CHECK(do_write(0u, 1u, 1u) == USB_MSC_ERR_PROTECTED && dev.commands[0x2A] == 0u);
    CHECK(do_read(0u, 1u) == USB_MSC_OK);

    reset_device();
    dev.no_mode_sense = 1u;
    CHECK(start() == USB_MSC_OK && unit.state == USB_MSC_READY && unit.write_protected == 0u &&
          dev.violations == 0u);
}

static void test_transfers(void)
{
    static uint8_t expect[1000u * 512u];

    reset_device();
    CHECK(start() == USB_MSC_OK);
    CHECK(do_write(3u, 1000u, 9u) == USB_MSC_OK);       /* several commands of 64 KB at most */
    fill_pattern(expect, sizeof expect, 9u);
    CHECK(memcmp(dev.disk + 3u * 512u, expect, sizeof expect) == 0);
    CHECK(dev.commands[0x2A] == 8u && dev.largest == USB_MSC_CHUNK);
    CHECK(do_read(3u, 1000u) == USB_MSC_OK && memcmp(req.data, expect, sizeof expect) == 0);
    CHECK(dev.commands[0x28] == 8u && dev.violations == 0u);
    CHECK(do_read(BLOCKS - 1u, 1u) == USB_MSC_OK);
    CHECK(do_read(BLOCKS, 1u) == USB_MSC_ERR_RANGE && do_read(BLOCKS - 1u, 2u) == USB_MSC_ERR_RANGE);
    CHECK(do_write(BLOCKS, 1u, 0u) == USB_MSC_ERR_RANGE && dev.commands[0x2A] == 8u);
    CHECK(do_read(5u, 0u) == USB_MSC_OK && dev.commands[0x28] == 9u);
    req.fail = 1u;
    CHECK(do_read(0u, 1u) == USB_MSC_ERR_IO);
    CHECK(do_write(0u, 1u, 0u) == USB_MSC_ERR_IO && dev.commands[0x2A] == 8u);
    req.fail = 0u;
    CHECK(usb_msc_flush(&unit) == USB_MSC_OK && dev.commands[0x35] == 1u);
    dev.no_sync = 1u;
    CHECK(usb_msc_flush(&unit) == USB_MSC_OK);
    dev.no_sync = 0u;
    plant_check(0x35u, 3u, 0x0Cu, 0u);
    CHECK(usb_msc_flush(&unit) == USB_MSC_ERR_IO);
    CHECK(dev.violations == 0u && dev.resets == 0u);
}

/* Every fault of the transport: reads go once more after the recovery, writes never. */
static void test_faults(void)
{
    static const struct { enum fault fault; uint32_t resets; int write_ok; } table[] = {
        { F_STALL_CBW, 1u, 0 }, { F_STALL_CSW_TWICE, 1u, 0 }, { F_BAD_SIGNATURE, 1u, 0 }, { F_BAD_TAG, 1u, 0 },
        { F_SHORT_CSW, 1u, 0 }, { F_PHASE_ERROR, 1u, 0 }, { F_BIG_RESIDUE, 1u, 0 }, { F_TIMEOUT_DATA, 1u, 0 },
        { F_TIMEOUT_CSW, 1u, 0 }, { F_STALL_CSW, 0u, 1 }
    };
    uint32_t i;

    for (i = 0u; i < sizeof table / sizeof table[0]; i++) {
        uint8_t expect[1024];
        int32_t result;

        reset_device();
        CHECK(start() == USB_MSC_OK);
        fill_pattern(dev.disk, 4096u, 3u);
        fill_pattern(expect, sizeof expect, 3u);

        plant(table[i].fault, 0x28u, 0u, 0u);
        result = do_read(0u, 2u);
        CHECK(result == USB_MSC_OK && memcmp(req.data, expect, sizeof expect) == 0);
        CHECK(dev.resets == table[i].resets && dev.violations == 0u);
        CHECK(dev.commands[0x28] == 1u + table[i].resets);

        dev.resets = 0u;
        plant(table[i].fault, 0x2Au, 0u, 0u);
        result = do_write(0u, 2u, 5u);
        CHECK(result == (table[i].write_ok != 0 ? USB_MSC_OK : USB_MSC_ERR_IO));
        CHECK(dev.commands[0x2A] == 1u);                /* never sent again */
        CHECK(dev.resets == table[i].resets && dev.violations == 0u);
        CHECK(unit.state == USB_MSC_READY && do_read(0u, 1u) == USB_MSC_OK);

        /* a read that stays broken ends after one repeat */
        if (table[i].resets != 0u) {
            dev.commands[0x28] = 0u;
            plant(table[i].fault, 0x28u, 0u, 100u);
            CHECK(do_read(0u, 1u) == USB_MSC_ERR_IO && dev.commands[0x28] == 2u && dev.violations == 0u);
            dev.fault = F_NONE;
        }
    }

    /* a stall in the data stage: clear it, read the status, then the sense */
    reset_device();
    CHECK(start() == USB_MSC_OK);
    plant(F_STALL_DATA, 0x28u, 0u, 0u);
    CHECK(do_read(0u, 2u) == USB_MSC_ERR_IO && unit.sense_key == 3u && dev.resets == 0u);
    plant(F_STALL_DATA, 0x2Au, 0u, 0u);
    CHECK(do_write(0u, 2u, 1u) == USB_MSC_ERR_IO && dev.commands[0x2A] == 1u && dev.resets == 0u);
    CHECK(do_read(0u, 2u) == USB_MSC_OK && dev.violations == 0u);

    /* good status but less data than asked for */
    plant(F_SHORT_DATA, 0x28u, 0u, 0u);
    CHECK(do_read(0u, 2u) == USB_MSC_ERR_IO);
    plant(F_SHORT_DATA, 0x2Au, 0u, 0u);
    CHECK(do_write(0u, 2u, 1u) == USB_MSC_ERR_IO && dev.violations == 0u);

    /* the second of several commands fails: the request fails, nothing further is sent */
    reset_device();
    CHECK(start() == USB_MSC_OK);
    plant(F_TIMEOUT_CSW, 0x2Au, 1u, 0u);
    CHECK(do_write(0u, 500u, 2u) == USB_MSC_ERR_IO && dev.commands[0x2A] == 2u);
}

static void test_sense(void)
{
    reset_device();
    CHECK(start() == USB_MSC_OK);
    plant_check(0x2Au, 6u, 0x29u, 0u);                  /* not executed: sent again */
    CHECK(do_write(0u, 1u, 1u) == USB_MSC_OK && dev.commands[0x2A] == 2u && dev.executed_writes == 1u);
    plant_check(0x28u, 6u, 0x29u, 100u);
    CHECK(do_read(0u, 1u) == USB_MSC_ERR_IO && dev.commands[0x28] == 3u);
    dev.fault = F_NONE;
    plant_check(0x2Au, 3u, 0x0Cu, 0u);
    CHECK(do_write(0u, 1u, 1u) == USB_MSC_ERR_IO && dev.commands[0x2A] == 3u);
    plant_check(0x28u, 1u, 0x17u, 0u);                  /* recovered error without the data */
    CHECK(do_read(0u, 1u) == USB_MSC_ERR_IO);
    plant_check(0x2Au, 7u, 0x27u, 0u);
    CHECK(do_write(0u, 1u, 1u) == USB_MSC_ERR_PROTECTED && unit.write_protected == 1u);

    reset_device();
    CHECK(start() == USB_MSC_OK);
    plant_check(0x2Au, 6u, 0x28u, 0u);                  /* the medium may have changed */
    CHECK(do_write(0u, 1u, 1u) == USB_MSC_ERR_CHANGED && dev.commands[0x2A] == 1u && dev.executed_writes == 0u);
    CHECK(do_write(0u, 1u, 1u) == USB_MSC_ERR_CHANGED && do_read(0u, 1u) == USB_MSC_ERR_CHANGED);
    CHECK(usb_msc_flush(&unit) == USB_MSC_ERR_CHANGED && dev.commands[0x2A] == 1u);

    reset_device();
    CHECK(start() == USB_MSC_OK);
    dev.no_medium = 1u;
    CHECK(do_read(0u, 1u) == USB_MSC_ERR_NO_MEDIUM && unit.state == USB_MSC_EMPTY && dev.violations == 0u);
}

static void test_removal(void)
{
    static const enum fault where[] = { F_GONE_CBW, F_GONE_DATA, F_GONE_CSW };
    uint32_t i;

    for (i = 0u; i < 3u; i++) {
        reset_device();
        CHECK(start() == USB_MSC_OK);
        plant(where[i], 0x28u, 1u, 0u);                 /* during the second command of a long read */
        CHECK(do_read(0u, 500u) == USB_MSC_ERR_GONE && unit.state == USB_MSC_DEAD);
        CHECK(do_read(0u, 1u) == USB_MSC_ERR_GONE && do_write(0u, 1u, 0u) == USB_MSC_ERR_GONE);
        CHECK(usb_msc_flush(&unit) == USB_MSC_ERR_GONE && dev.resets == 0u && dev.commands[0x28] == 2u);

        reset_device();
        CHECK(start() == USB_MSC_OK);
        plant(where[i], 0x2Au, 0u, 0u);
        CHECK(do_write(0u, 500u, 1u) == USB_MSC_ERR_GONE && dev.commands[0x2A] == 1u);
        usb_msc_stop(&unit);
        CHECK(dev.open == 0u);

        reset_device();
        plant(where[i], 0x12u, 0u, 0u);                 /* removed while being identified */
        CHECK(start() != USB_MSC_OK && dev.open == 0u);
    }

    /* the recovery itself fails: the unit is given up, and everything ends at once */
    reset_device();
    CHECK(start() == USB_MSC_OK);
    dev.reset_fails = 1u;
    plant(F_TIMEOUT_DATA, 0x2Au, 0u, 0u);
    CHECK(do_write(0u, 1u, 1u) == USB_MSC_ERR_GONE && unit.state == USB_MSC_DEAD);
    CHECK(do_read(0u, 1u) == USB_MSC_ERR_GONE && dev.commands[0x28] == 0u);
}

int main(void)
{
    test_start();
    test_transfers();
    test_faults();
    test_sense();
    test_removal();
    printf("usb_msc: %d checks, %d failed\n", checks, failures);
    return failures != 0;
}
