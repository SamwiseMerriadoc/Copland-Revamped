/*
 * start_library.c: the Start library of Copland D11E4 (Mac OS Folder:System Libraries:Start), which
 * InterfaceLib re-exports. D11E4's six Get and Set calls only stop in the debugger; here they read and write
 * the parameter RAM through Copland's NVRAM family, and on a machine with Open Firmware its variable
 * "boot-device", which is what Copland's "BootMacOS" reads. The video calls do nothing, as D11E4's do.
 *
 * A wrong write can keep a real Mac from starting, so every write is: read, check, change only what differs,
 * read back, compare, and put the old bytes back if they differ. "boot-device" is written only when the
 * variables are as Copland sets them up (use-nvramrc? true, "nvramrc" defines BootMacOS, "boot-command" runs
 * it) and only for a disk that is attached now. BootMacOS goes on to the other SCSI disks when "boot-device"
 * leads nowhere. On a Beige G3 no choice is offered and only parameter RAM is used, as on the 7100. One case cannot be handled here: when the server's own read-back of a parameter RAM write
 * differed, the call was seen not to return (documentation/failures/F-51_beige-g3-settings-memory.md).
 *
 * Reading Open Firmware's variables: D11E4's NVRAMAccessSync gives the server a reply size of 0, and a read
 * with command 8 never returns. So the message is sent from here with the size that is wanted, with a time
 * limit, and goldenpatch's operation nvram_server_read_reply makes the server answer before it frees what it
 * read (without it the first bytes of the answer are not the variables, and the checks below refuse them).
 *
 * The partition is the last 2 KB of an 8 KB NVRAM. Apple's plugin for these machines refuses a request that
 * reaches the last byte, so that byte is neither read nor written: its value follows from the checksum, and a
 * new value is always stored below the other strings.
 */
#include "start_manager.h"
#include "start_disk_info.h"

/* NVRAM library: commands 2 and 3 read and write the parameter RAM through the server's copy; 9 writes at
 * NVRAM offset 0x1800. On a machine with Cuda parameter RAM only, every command reaches the parameter RAM, so
 * nothing is written with 9 unless the partition's header is there. */
extern int32_t NVRAMAccessSync(uint32_t offset, void *buffer, uint32_t count, uint32_t command);
extern uint32_t gNVRAMObjId; /* NVRAMGlobals */
extern int32_t SendMessageSync(uint32_t object, uint32_t type, const void *message, uint32_t size, void *reply,
                               uint32_t *reply_size, uint32_t options, int32_t timeout); /* Kernel */
extern void *PoolAllocateDefault(uint32_t size, uint8_t clear); /* Pools */
extern void PoolDeallocate(void *block);

/* NameRegistryLib */
typedef struct {
    uint32_t contents[4];
} RegEntryRef;
typedef struct OpaqueRegEntryIterator *RegEntryIterator;
extern int32_t RegLookupEntry(uint32_t transaction, const RegEntryRef *from, const char *path, RegEntryRef *found);
extern int32_t RegCreateEntryIterator(uint32_t transaction, const RegEntryRef *start, uint32_t options,
                                      uint32_t a, uint32_t b, uint32_t c, RegEntryIterator *iterator);
extern int32_t RegIterateEntries(uint32_t transaction, RegEntryIterator iterator, RegEntryRef *next,
                                 uint32_t *changed);
extern int32_t RegDisposeEntryIterator(uint32_t transaction, RegEntryIterator iterator);
extern int32_t RegGetProperty(uint32_t transaction, const RegEntryRef *entry, const char *name, uint32_t instance,
                              void *value, uint32_t *size);
extern int32_t RegGetEntryPath(uint32_t transaction, const RegEntryRef *entry, char *path, uint32_t size);

enum { kReadPRAM = 2, kWritePRAM = 3, kReadOF = 8, kWriteOF = 9 };
enum { kReadTimeLimit = 5000, kRegEmbedded = 2, kMaxEntries = 1024, kMaxDisks = 16, kEntryPath = 200 };
enum {
    kOFBase = 0x1800, kOFSize = 0x800, kOFReach = 0x7FF, /* bytes the plugin lets us have */
    kOFChecksum = 4, kOFHere = 6, kOFTop = 8, kOFFlags = 0x0C, kOFStrings = 0x34, kOFStringCount = 10,
    kOFLowestHere = 0x185C, kOFEnd = 0x2000, kOFUseNvramrc = 0x01 /* first byte of the flags */
};
enum { kBootDevice = 0, kNvramrc = 8, kBootCommand = 9 };
enum { kXPRAMTimeout = 0x01, kXPRAMSignature = 0x0C, kXPRAMOSType = 0x77, kXPRAMStartup = 0x78 };

static StartStatusCode gStatus;

static void copy_bytes(uint8_t *to, const uint8_t *from, uint32_t count)
{
    while (count--)
        *to++ = *from++;
}

static int same_bytes(const uint8_t *a, const uint8_t *b, uint32_t count)
{
    while (count--)
        if (*a++ != *b++)
            return 0;
    return 1;
}

StartStatusCode StartStatus(void)
{
    return gStatus;
}

/* ---- parameter RAM --------------------------------------------------------------------------------- */
static StartStatusCode pram_read(uint32_t offset, uint8_t *bytes, uint32_t count)
{
    return NVRAMAccessSync(offset, bytes, count, kReadPRAM);
}

/* Up to 4 bytes. Only the span that differs is written. */
static StartStatusCode pram_write(uint32_t offset, const uint8_t *value, uint32_t count)
{
    uint8_t old[4], now[4], wanted[4], signature[4];
    uint32_t first = 0, end = count;
    StartStatusCode err = pram_read(kXPRAMSignature, signature, 4);
    if (err)
        return err;
    if (!same_bytes(signature, (const uint8_t *)"NuMc", 4))
        return kStartBadAreaErr;
    err = pram_read(offset, old, count);
    if (err)
        return err;
    while (first < end && old[first] == value[first])
        first++;
    while (end > first && old[end - 1] == value[end - 1])
        end--;
    if (first == end)
        return kStartNoErr;
    copy_bytes(wanted, value, count);
    err = NVRAMAccessSync(offset + first, wanted + first, end - first, kWritePRAM);
    if (!err)
        err = pram_read(offset, now, count);
    if (!err && same_bytes(now, value, count))
        return kStartNoErr;
    NVRAMAccessSync(offset + first, old + first, end - first, kWritePRAM);
    if (pram_read(offset, now, count) || !same_bytes(now, old, count))
        return kStartDamagedErr;
    return kStartRestoredErr;
}

static void pram_get(uint32_t offset, uint8_t *bytes, uint32_t count)
{
    uint8_t read[4] = {0, 0, 0, 0};
    gStatus = pram_read(offset, read, count);
    if (gStatus)
        read[0] = read[1] = read[2] = read[3] = 0;
    copy_bytes(bytes, read, count);
}

void GetOSDefault(StartOS *os)
{
    os->reserved = 0;
    pram_get(kXPRAMOSType, &os->osType, 1);
}

void SetOSDefault(const StartOS *os)
{
    gStatus = pram_write(kXPRAMOSType, &os->osType, 1);
}

void GetTimeout(int16_t *count)
{
    uint8_t byte;
    pram_get(kXPRAMTimeout, &byte, 1);
    *count = byte & 31;
}

/* As the ROM's _InternalWait does (7500 ROM, file offset 0x2868): only the low byte of the count is looked at
 * (256 is 0, -1 is 255), more than 31 becomes 31, and the upper three bits of the stored byte stay. */
void SetTimeout(int16_t count)
{
    uint8_t byte, wanted = (uint8_t)count;
    if (wanted > 31)
        wanted = 31;
    gStatus = pram_read(kXPRAMTimeout, &byte, 1);
    if (gStatus)
        return;
    wanted = (uint8_t)((byte & 0xE0) | wanted);
    gStatus = pram_write(kXPRAMTimeout, &wanted, 1);
}

void GetVideoDefault(StartVideo *video)
{
    (void)video;
}

void SetVideoDefault(const StartVideo *video)
{
    (void)video;
}

/* ---- Open Firmware's partition --------------------------------------------------------------------- */
/* Three copies of the partition, taken from the pool for the length of one call. */
typedef struct {
    uint8_t area[kOFSize]; /* as read */
    uint8_t next[kOFSize]; /* as it should become */
    uint8_t spare[kOFSize];
} Buffers;

static uint32_t be16(const uint8_t *p)
{
    return (uint32_t)p[0] << 8 | p[1];
}

static void put16(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)(value >> 8);
    p[1] = (uint8_t)value;
}

/* One's complement sum of the partition's words. */
static uint32_t area_sum(const uint8_t *area)
{
    uint32_t sum = 0;
    for (int i = 0; i < kOFSize; i += 2)
        sum += be16(area + i);
    while (sum > 0xFFFF)
        sum = (sum & 0xFFFF) + (sum >> 16);
    return sum;
}

/* The server's read (command 8). "count" bytes from "offset" within the partition. */
static StartStatusCode of_get(uint32_t offset, uint8_t *bytes, uint32_t count)
{
    uint32_t message[5], size = count;
    uint8_t ready[4];
    StartStatusCode err = pram_read(kXPRAMSignature, ready, 4); /* also connects the NVRAM library */
    if (err)
        return err;
    message[0] = kReadOF;
    message[1] = 0x01000000; /* as the NVRAM library sets it */
    message[2] = offset;
    message[3] = (uint32_t)(uintptr_t)bytes;
    message[4] = count;
    err = SendMessageSync(gNVRAMObjId, kReadOF, message, sizeof message, bytes, &size, 0, kReadTimeLimit);
    if (!err && size != count)
        err = kStartBadAreaErr;
    return err;
}

static StartStatusCode area_read(uint8_t *area)
{
    area[kOFReach] = 0;
    return of_get(0, area, kOFReach);
}

static uint32_t string_at(const uint8_t *area, int which)
{
    return be16(area + kOFStrings + 4 * which);
}

static uint32_t string_length(const uint8_t *area, int which)
{
    return be16(area + kOFStrings + 4 * which + 2);
}

/* The Beige G3 (root "compatible" holds "AAPL,Gossamer"): the words that start Copland there name SCSI ID 0
 * themselves and never read "boot-device", so a choice written there would have no effect. */
static int beige_g3(void)
{
    static const char name[] = "AAPL,Gossamer";
    RegEntryRef root;
    char list[256];
    uint32_t size = sizeof list;
    if (RegLookupEntry(0, 0, "Devices:device-tree", &root) != 0 ||
        RegGetProperty(0, &root, "compatible", 0, list, &size) != 0 || size > sizeof list)
        return 0;
    for (uint32_t at = 0; at + sizeof name <= size; at++)
        if ((!at || !list[at - 1]) && same_bytes((const uint8_t *)list + at, (const uint8_t *)name, sizeof name))
            return 1;
    return 0;
}

/* Read the partition into b->area and check it; the unreachable last byte is filled in from the checksum.
 * kStartNoOpenFirmwareErr: there is none to choose a disk with (the 7100, which has none; the Beige G3). */
static StartStatusCode area_load(Buffers *b)
{
    uint8_t *area = b->area;
    uint8_t head[16];
    uint32_t here, top, missing;
    int ends = 0;
    StartStatusCode err;
    if (beige_g3())
        return kStartNoOpenFirmwareErr;
    err = of_get(0, head, sizeof head);
    if (err)
        return err;
    if (head[0] != 0x12 || head[1] != 0x75)
        return kStartNoOpenFirmwareErr;
    if (head[2] != 5 || head[3] != 8)
        return kStartBadAreaErr;
    err = area_read(area);
    if (!err)
        err = area_read(b->spare);
    if (err)
        return err;
    if (!same_bytes(area, b->spare, kOFReach) || !same_bytes(area, head, sizeof head))
        return kStartBadAreaErr;
    here = be16(area + kOFHere);
    top = be16(area + kOFTop);
    if (here < kOFLowestHere || top < here || top > kOFEnd)
        return kStartBadAreaErr;
    for (int i = 0; i < kOFStringCount; i++) {
        uint32_t at = string_at(area, i), length = string_length(area, i);
        if (length && (at < top || at + length > kOFEnd))
            return kStartBadAreaErr;
        if (length && at + length == kOFEnd)
            ends = 1;
    }
    area[kOFReach] = 0;
    missing = 0xFFFF - area_sum(area);
    if (missing > 0xFF)
        return kStartBadAreaErr;
    if (ends && missing && missing != '\r' && missing != '\n' && missing != '\t' && (missing < ' ' || missing > '~'))
        return kStartBadAreaErr;
    area[kOFReach] = (uint8_t)missing;
    return kStartNoErr;
}

static int string_holds(const uint8_t *area, int which, const char *text, uint32_t n)
{
    uint32_t at = string_at(area, which), length = string_length(area, which);
    for (uint32_t i = 0; length >= n && i <= length - n; i++)
        if (same_bytes(area + (at - kOFBase) + i, (const uint8_t *)text, n))
            return 1;
    return 0;
}

/* The variables as Copland's installer leaves them. A machine with untouched firmware has use-nvramrc? false,
 * an empty nvramrc and boot-command "boot". */
static int copland_setup(const uint8_t *area)
{
    return (area[kOFFlags] & kOFUseNvramrc) && string_holds(area, kNvramrc, ": BootMacOS", 11) &&
           string_holds(area, kBootCommand, "BootMacOS", 9);
}

/* The parts a new boot-device changes, in the order they are written: string, top, entry, checksum. */
typedef struct {
    uint32_t offset, count;
} Part;

/* What the server answers a write with is not set on success, so only the read-back counts. */
static void write_parts(const Part *parts, const uint8_t *area, uint8_t *out)
{
    for (int i = 0; i < 4; i++) {
        copy_bytes(out, area + parts[i].offset, parts[i].count);
        (void)NVRAMAccessSync(parts[i].offset, out, parts[i].count, kWriteOF);
    }
}

static int reads_back(const uint8_t *area, uint8_t *now)
{
    return !area_read(now) && same_bytes(now, area, kOFReach);
}

/* b->area holds the checked partition. */
static StartStatusCode set_boot_device(Buffers *b, const char *value, uint32_t n)
{
    uint8_t *area = b->area, *next = b->next;
    uint32_t at = string_at(area, kBootDevice), length = string_length(area, kBootDevice);
    uint32_t top = be16(area + kOFTop), new_at;
    Part parts[4];
    if (length == n && same_bytes(area + (at - kOFBase), (const uint8_t *)value, n))
        return kStartNoErr;
    /* A value that is the lowest string gives its room back, unless another entry points into it. */
    if (length && at == top) {
        int shared = 0;
        for (int i = 1; i < kOFStringCount; i++)
            if (string_length(area, i) && string_at(area, i) < at + length)
                shared = 1;
        if (!shared)
            top += length;
    }
    if (top > kOFBase + kOFReach) /* never over the last byte */
        top = kOFBase + kOFReach;
    if (top < be16(area + kOFHere) + n)
        return kStartFullErr;
    new_at = top - n;
    copy_bytes(next, area, kOFSize);
    copy_bytes(next + (new_at - kOFBase), (const uint8_t *)value, n);
    put16(next + kOFTop, new_at);
    put16(next + kOFStrings, new_at);
    put16(next + kOFStrings + 2, n);
    put16(next + kOFChecksum, 0);
    put16(next + kOFChecksum, 0xFFFF - area_sum(next));
    parts[0].offset = new_at - kOFBase;
    parts[0].count = n;
    parts[1].offset = kOFTop;
    parts[1].count = 2;
    parts[2].offset = kOFStrings;
    parts[2].count = 4;
    parts[3].offset = kOFChecksum;
    parts[3].count = 2;
    write_parts(parts, next, b->spare);
    if (reads_back(next, b->spare))
        return kStartNoErr;
    write_parts(parts, area, b->spare);
    return reads_back(area, b->spare) ? kStartRestoredErr : kStartDamagedErr;
}

/* The SCSI ID a "boot-device" names at its end ("sd@N"), or -1. */
static int boot_target(const uint8_t *area)
{
    uint32_t at = string_at(area, kBootDevice), length = string_length(area, kBootDevice);
    const uint8_t *end;
    if (length < 4)
        return -1;
    end = area + (at - kOFBase) + length;
    if (end[-4] != 's' || end[-3] != 'd' || end[-2] != '@' || end[-1] < '0' || end[-1] > '6')
        return -1;
    return end[-1] - '0';
}

/* ---- the attached disks ----------------------------------------------------------------------------- */
static int same_text(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

/* "Devices:device-tree:bandit:gc:mesh:Target0001" and ID 1: "/bandit/gc/mesh/sd@1". Only the two SCSI
 * controllers Copland has drivers for on these machines. */
static void disk_path(const char *entry, uint8_t target, char *out, uint32_t room)
{
    static const char prefix[] = "Devices:device-tree:";
    const char *p = entry, *last = 0, *bus = 0;
    uint32_t n = 0;
    out[0] = 0;
    for (uint32_t i = 0; prefix[i]; i++, p++)
        if (*p != prefix[i])
            return;
    bus = p;
    for (const char *q = p; *q; q++)
        if (*q == ':')
            last = q;
    if (!last)
        return;
    for (const char *q = p; q < last; q++)
        if (*q == ':')
            bus = q + 1;
    if (!((bus[0] == 'm' && bus[1] == 'e' && bus[2] == 's' && bus[3] == 'h') ||
          (bus[0] == '5' && bus[1] == '3' && bus[2] == 'c' && bus[3] == '9')))
        return;
    out[n++] = '/';
    for (; p < last; p++) {
        if (*p <= ' ' || *p > '~' || n + 8 > room) {
            out[0] = 0;
            return;
        }
        out[n++] = *p == ':' ? '/' : *p;
    }
    out[n++] = '/';
    out[n++] = 's';
    out[n++] = 'd';
    out[n++] = '@';
    out[n++] = (char)('0' + target);
    out[n] = 0;
}

int StartListDisks(StartDisk *disks, int max)
{
    RegEntryRef root, entry;
    RegEntryIterator iterator = 0;
    uint32_t changed = 0;
    int count = 0;
    if (!disks || max <= 0 || RegLookupEntry(0, 0, "Devices:device-tree", &root) != 0)
        return 0;
    if (RegCreateEntryIterator(0, &root, kRegEmbedded, 0, 0, 0, &iterator) != 0)
        return 0;
    for (int n = 0; n < kMaxEntries && count < max; n++) {
        uint8_t id[4] = {0, 0, 0, 0};
        uint32_t boot[4];
        char type[8], path[kEntryPath];
        uint32_t size;
        StartDisk *disk = disks + count;
        if (RegIterateEntries(0, iterator, &entry, &changed) != 0)
            break;
        size = sizeof id;
        if (RegGetProperty(0, &entry, "DeviceID", 0, id, &size) != 0 || size != sizeof id)
            continue;
        size = sizeof type - 1;
        if (RegGetProperty(0, &entry, "Device-Type", 0, type, &size) != 0)
            continue;
        type[size < sizeof type ? size : sizeof type - 1] = 0;
        if (!same_text(type, "DASD") || id[2] > 6)
            continue;
        disk->bus = id[1];
        disk->target = id[2];
        disk->unit = id[3];
        size = sizeof boot;
        disk->booted = RegGetProperty(0, &entry, "AAPL,boot-device", 0, boot, &size) == 0;
        {
            StartDiskInfo info;
            uint32_t n_name = 0;
            disk->startable = 0;
            disk->known = 0;
            size = sizeof info;
            if (!disk->unit && RegGetProperty(0, &entry, START_DISK_PROPERTY, 0, &info, &size) == 0 &&
                size == sizeof info && info.version == kStartDiskVersion && info.name[0] <= kStartDiskNameMax) {
                disk->known = 1;
                disk->startable = info.startable == 1;
                for (; n_name < info.name[0]; n_name++)
                    disk->name[n_name] = (char)info.name[1 + n_name];
            }
            disk->name[n_name] = 0;
        }
        disk->path[0] = 0;
        if (!disk->unit && RegGetEntryPath(0, &entry, path, sizeof path) == 0) {
            path[sizeof path - 1] = 0;
            disk_path(path, disk->target, disk->path, sizeof disk->path);
        }
        count++;
    }
    (void)RegDisposeEntryIterator(0, iterator);
    return count;
}

/* The one attached disk with this SCSI ID; kStartNoDiskErr for none, or for two buses that both have it. */
static StartStatusCode find_disk(uint32_t target, StartDisk *found)
{
    StartDisk disks[kMaxDisks];
    int count = StartListDisks(disks, kMaxDisks), hits = 0;
    for (int i = 0; i < count; i++) {
        if (disks[i].target != target || !disks[i].path[0])
            continue;
        copy_bytes((uint8_t *)found, (const uint8_t *)&disks[i], sizeof *found);
        hits++;
    }
    return hits == 1 ? kStartNoErr : kStartNoDiskErr;
}

/* ---- the calls -------------------------------------------------------------------------------------- */
StartStatusCode StartCanChoose(void)
{
    Buffers *b = PoolAllocateDefault(sizeof *b, 0);
    StartStatusCode err;
    if (!b)
        return kStartNoMemoryErr;
    err = area_load(b);
    if (!err && !copland_setup(b->area))
        err = kStartNotHereErr;
    if (err == kStartNoOpenFirmwareErr)
        err = kStartNotHereErr;
    PoolDeallocate(b);
    return err;
}

/* A machine without Open Firmware, and the Beige G3: parameter RAM only. Otherwise "boot-device", then parameter RAM;
 * nothing at all when the variables are not Copland's or the record names no attached disk. */
static StartStatusCode set_default(Buffers *b, const uint8_t *record)
{
    StartDisk disk;
    uint32_t n = 0, target;
    StartStatusCode err = area_load(b);
    if (err == kStartNoOpenFirmwareErr)
        return pram_write(kXPRAMStartup, record, 4);
    if (err)
        return err;
    if (!copland_setup(b->area))
        return kStartNotHereErr;
    if (record[0] || record[1] || record[2] != 0xFF || record[3] > 0xDF || record[3] < 0xDF - 6)
        return kStartNoDiskErr;
    target = 0xDFu - record[3];
    err = find_disk(target, &disk);
    if (err)
        return err;
    while (n < sizeof disk.path - 1 && disk.path[n])
        n++;
    err = set_boot_device(b, disk.path, n);
    if (err)
        return err;
    return pram_write(kXPRAMStartup, record, 4);
}

void GetDefaultStartup(StartDevice *device)
{
    Buffers *b;
    pram_get(kXPRAMStartup, device->byte, 4);
    if (gStatus)
        return;
    b = PoolAllocateDefault(sizeof *b, 0);
    if (!b)
        return;
    if (!area_load(b) && copland_setup(b->area)) {
        int target = boot_target(b->area);
        if (target >= 0) {
            device->byte[0] = device->byte[1] = 0;
            device->byte[2] = 0xFF;
            device->byte[3] = (uint8_t)(0xDF - target);
        }
    }
    PoolDeallocate(b);
}

void SetDefaultStartup(const StartDevice *device)
{
    Buffers *b = PoolAllocateDefault(sizeof *b, 0);
    if (!b) {
        gStatus = kStartNoMemoryErr;
        return;
    }
    gStatus = set_default(b, device->byte);
    PoolDeallocate(b);
}
