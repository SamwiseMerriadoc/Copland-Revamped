/*
 * Host test of the Start library (source/copland/system/start_library.c) against a fake NVRAM family (parameter
 * RAM and Open Firmware's partition), a fake Name Registry and pool.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../../source/copland/system/start_library.c"

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

#define ROOT 100u /* the fake registry's root entry */
static uint8_t gPRAM[256];
static void strncpy_path(char *to, const char *from, uint32_t room)
{
    uint32_t i = 0;
    while (i + 1 < room && from[i]) {
        to[i] = from[i];
        i++;
    }
    to[i] = 0;
}
static int gCalls, gFailCall;     /* gFailCall: this call fails with -20 (0 = none) */
static int gWrites, gBadWrite;    /* gBadWrite: this write stores one wrong byte and reports success */
static int gBadFrom;              /* 1: every write from gBadWrite on goes wrong */

static uint8_t gOF[0x800];
static int gNoOF;                 /* 1: a Cuda machine: command 8 reads parameter RAM */
static int gOFWrites, gBadOFWrite; /* gBadOFWrite: this write of the partition stores one wrong byte */
static int gReadFails;            /* 1: the server does not answer (time limit) */
uint32_t gNVRAMObjId = 77;

int32_t NVRAMAccessSync(uint32_t offset, void *buffer, uint32_t count, uint32_t command)
{
    CHECK(command == 2 || command == 3 || command == 9); /* a read with 4..11 would never return */
    if (command == 9) {
        CHECK(!gNoOF && offset + count <= 0x7FF); /* never the last byte */
        memcpy(gOF + offset, buffer, count);
        if (++gOFWrites == gBadOFWrite)
            gOF[offset] ^= 0x40;
        return -12345; /* not set on success */
    }
    CHECK(offset + count <= 256);
    if (++gCalls == gFailCall)
        return -20;
    if (command == 2) {
        memcpy(buffer, gPRAM + offset, count);
        return 0;
    }
    memcpy(gPRAM + offset, buffer, count);
    ++gWrites;
    if (gBadWrite && (gWrites == gBadWrite || (gBadFrom && gWrites > gBadWrite)))
        gPRAM[offset] ^= 0x40;
    return 0;
}

int32_t SendMessageSync(uint32_t object, uint32_t type, const void *message, uint32_t size, void *reply,
                        uint32_t *reply_size, uint32_t options, int32_t timeout)
{
    const uint32_t *m = message;
    CHECK(object == 77 && type == 8 && size == 20 && options == 0 && timeout > 0 && timeout < 0x7FFFFFFF);
    CHECK(m[0] == 8 && m[1] == 0x01000000 && m[4] == *reply_size && m[2] + m[4] <= 0x7FF);
    if (gReadFails)
        return -30397;
    if (gNoOF)
        memcpy(reply, gPRAM, m[4] <= 256 ? m[4] : 256);
    else
        memcpy(reply, gOF + m[2], m[4]);
    return 0;
}

static int gBlocks;
void *PoolAllocateDefault(uint32_t size, uint8_t clear)
{
    static uint8_t block[0x2000];
    CHECK(size <= sizeof block && !clear && !gBlocks);
    gBlocks++;
    memset(block, 0xBB, sizeof block);
    return block;
}

void PoolDeallocate(void *block)
{
    CHECK(block != NULL && gBlocks == 1);
    gBlocks--;
}

/* ---- the Name Registry: SCSI targets ---- */
typedef struct {
    const char *path, *type;
    uint8_t bus, target, booted;
    const char *volume; /* what BSDiskRest published: the volume's name, or NULL for nothing */
    int version, startable;
} FakeDisk;

static FakeDisk gDisks[8];
static int gDiskCount;

int32_t RegLookupEntry(uint32_t t, const RegEntryRef *from, const char *path, RegEntryRef *found)
{
    CHECK(t == 0 && from == NULL && !strcmp(path, "Devices:device-tree"));
    found->contents[0] = ROOT;
    return 0;
}

static int gNext;
/* The root's "compatible" list: which board this is. */
static const char *gBoard = "AAPL,7500\0MacRISC";
static uint32_t gBoardSize = sizeof "AAPL,7500\0MacRISC";
int32_t RegCreateEntryIterator(uint32_t t, const RegEntryRef *start, uint32_t options, uint32_t a, uint32_t b,
                               uint32_t c, RegEntryIterator *iterator)
{
    CHECK(t == 0 && start && options == 2 && !a && !b && !c);
    *iterator = (RegEntryIterator)(void *)gDisks;
    gNext = 0;
    return 0;
}

int32_t RegIterateEntries(uint32_t t, RegEntryIterator iterator, RegEntryRef *next, uint32_t *changed)
{
    CHECK(t == 0 && iterator && changed);
    if (gNext >= gDiskCount)
        return -2538;
    next->contents[0] = (uint32_t)gNext++;
    return 0;
}

int32_t RegDisposeEntryIterator(uint32_t t, RegEntryIterator iterator)
{
    CHECK(t == 0 && iterator);
    return 0;
}

int32_t RegGetProperty(uint32_t t, const RegEntryRef *entry, const char *name, uint32_t instance, void *value,
                       uint32_t *size)
{
    const FakeDisk *d;
    CHECK(t == 0 && instance == 0);
    if (entry->contents[0] == ROOT) {
        CHECK(!strcmp(name, "compatible"));
        if (!gBoard || *size < gBoardSize)
            return -2550;
        memcpy(value, gBoard, gBoardSize);
        *size = gBoardSize;
        return 0;
    }
    d = &gDisks[entry->contents[0]];
    if (!strcmp(name, "DeviceID")) {
        uint8_t id[4];
        id[0] = 0;
        id[1] = d->bus;
        id[2] = d->target;
        id[3] = 0;
        if (!d->type)
            return -2550;
        memcpy(value, id, 4);
        *size = 4;
    } else if (!strcmp(name, "Device-Type")) {
        uint32_t n = (uint32_t)strlen(d->type) + 1;
        CHECK(*size >= n);
        memcpy(value, d->type, n);
        *size = n;
    } else if (!strcmp(name, START_DISK_PROPERTY)) {
        StartDiskInfo info;
        if (!d->volume)
            return -2550;
        memset(&info, 0, sizeof info);
        info.version = (uint8_t)d->version;
        info.startable = (uint8_t)d->startable;
        info.name[0] = (uint8_t)strlen(d->volume);
        memcpy(info.name + 1, d->volume, strlen(d->volume));
        CHECK(*size >= sizeof info);
        memcpy(value, &info, sizeof info);
        *size = sizeof info;
    } else if (!strcmp(name, "AAPL,boot-device")) {
        if (!d->booted)
            return -2550;
        CHECK(*size >= 16);
        memset(value, 0, 16);
    } else {
        CHECK(0);
    }
    return 0;
}

int32_t RegGetEntryPath(uint32_t t, const RegEntryRef *entry, char *path, uint32_t size)
{
    const FakeDisk *d = &gDisks[entry->contents[0]];
    CHECK(t == 0 && strlen(d->path) < size);
    strncpy_path(path, d->path, size);
    return 0;
}

#define MESH "Devices:device-tree:bandit:gc:mesh:Target000"

static void add_disk(const char *path, const char *type, uint8_t bus, uint8_t target, uint8_t booted)
{
    FakeDisk *d = &gDisks[gDiskCount++];
    d->path = path;
    d->type = type;
    d->bus = bus;
    d->target = target;
    d->booted = booted;
    d->volume = 0;
    d->version = kStartDiskVersion;
    d->startable = 0;
}

/* ---- the partition ---- */
static uint32_t of16(int at)
{
    return (uint32_t)gOF[at] << 8 | gOF[at + 1];
}

static void of_put(int at, uint32_t v)
{
    gOF[at] = (uint8_t)(v >> 8);
    gOF[at + 1] = (uint8_t)v;
}

static void of_sum(void)
{
    uint32_t sum = 0;
    int i;
    of_put(4, 0);
    for (i = 0; i < 0x800; i += 2)
        sum += of16(i);
    while (sum > 0xFFFF)
        sum = (sum & 0xFFFF) + (sum >> 16);
    of_put(4, 0xFFFF - sum);
}

/* A string below "top", as Open Firmware stores them. */
static void of_string(int which, const char *text)
{
    uint32_t n = (uint32_t)strlen(text), at = of16(8) - n;
    memcpy(gOF + at - 0x1800, text, n);
    of_put(8, at);
    of_put(0x34 + 4 * which, at);
    of_put(0x34 + 4 * which + 2, n);
}

#define NVRAMRC "200 buffer: BK\r: BootMacOS\rboot-device try\r;\r"

static void of_setup(const char *boot_device, const char *nvramrc, const char *command, int use)
{
    int i;
    memset(gOF, 0, sizeof gOF);
    gOF[0] = 0x12;
    gOF[1] = 0x75;
    gOF[2] = 5;
    gOF[3] = 8;
    of_put(6, 0x185C);
    of_put(8, 0x2000);
    gOF[0x0C] = (uint8_t)(0x20 | (use ? 1 : 0));
    for (i = 0; i < 10; i++)
        of_put(0x34 + 4 * i, 0x2000);
    of_string(0, boot_device);
    of_string(2, "fd:diags");
    of_string(8, nvramrc);
    of_string(9, command);
    of_sum();
}

static int of_value_is(const char *want)
{
    uint32_t at = of16(0x34), n = of16(0x36), sum = 0;
    int i;
    for (i = 0; i < 0x800; i += 2)
        sum += of16(i);
    while (sum > 0xFFFF)
        sum = (sum & 0xFFFF) + (sum >> 16);
    return sum == 0xFFFF && n == strlen(want) && !memcmp(gOF + at - 0x1800, want, n);
}

static void setup(void)
{
    memset(gPRAM, 0, sizeof gPRAM);
    memcpy(gPRAM + 0x0C, "NuMc", 4);
    gPRAM[0x01] = 0x40;
    gPRAM[0x76] = 0x80;
    gPRAM[0x77] = 0x01;
    gCalls = gFailCall = gWrites = gBadWrite = gBadFrom = 0;
    gNoOF = 1;
    gOFWrites = gBadOFWrite = gReadFails = 0;
    gDiskCount = 0;
    gBoard = "AAPL,7500\0MacRISC";
    gBoardSize = sizeof "AAPL,7500\0MacRISC";
}

/* A 7500 as Copland sets it up, started from ID 0, a second disk at ID 1. */
static void setup_of(void)
{
    setup();
    gNoOF = 0;
    of_setup("scsi/sd@0", NVRAMRC, "BootMacOS", 1);
    add_disk(MESH "0", "DASD", 0, 0, 1);
    add_disk(MESH "1", "DASD", 0, 1, 0);
}

static void test_pram(void)
{
    StartDevice device = {{0, 0, 0xFF, 0xDF}}, got;
    StartOS os = {7, 2}, gotOS;
    int16_t count = 77;
    uint8_t before[256];

    setup();
    GetTimeout(&count);
    CHECK(StartStatus() == 0 && count == 0);
    GetOSDefault(&gotOS);
    CHECK(gotOS.reserved == 0 && gotOS.osType == 1);
    memcpy(before, gPRAM, 256);
    SetDefaultStartup(&device);
    CHECK(StartStatus() == 0 && gWrites == 1 && !memcmp(gPRAM + 0x78, device.byte, 4));
    CHECK(!memcmp(gPRAM, before, 0x78) && !memcmp(gPRAM + 0x7C, before + 0x7C, 256 - 0x7C));
    GetDefaultStartup(&got);
    CHECK(!memcmp(got.byte, device.byte, 4));
    SetDefaultStartup(&device); /* unchanged: nothing written */
    CHECK(StartStatus() == 0 && gWrites == 1);
    SetOSDefault(&os);
    CHECK(StartStatus() == 0 && gPRAM[0x77] == 2 && gPRAM[0x76] == 0x80);
    SetTimeout(5);
    CHECK(StartStatus() == 0 && gPRAM[0x01] == 0x45);
    SetTimeout(200);
    CHECK(gPRAM[0x01] == 0x5F);
    GetTimeout(&count);
    CHECK(count == 31);
    SetTimeout(256); /* the low byte only, as the ROM */
    CHECK(StartStatus() == 0 && gPRAM[0x01] == 0x40);
    SetTimeout(-1);
    CHECK(gPRAM[0x01] == 0x5F);
    SetTimeout(31);
    GetVideoDefault((StartVideo *)before);
    SetVideoDefault((StartVideo *)before);

    setup(); /* no signature: nothing is written */
    gPRAM[0x0C] = 0;
    SetDefaultStartup(&device);
    CHECK(StartStatus() == kStartBadAreaErr && gWrites == 0);

    for (int call = 1; call <= 2; call++) { /* the server fails before the write */
        setup();
        gFailCall = call;
        SetDefaultStartup(&device);
        CHECK(StartStatus() == -20 && gWrites == 0);
    }
    setup();
    gFailCall = 1;
    got = device;
    GetDefaultStartup(&got);
    CHECK(StartStatus() == -20 && got.byte[2] == 0 && got.byte[3] == 0);
    setup();
    gFailCall = 1;
    SetTimeout(3);
    CHECK(StartStatus() == -20 && gWrites == 0);

    setup(); /* the write stores a wrong byte: the old bytes come back */
    gBadWrite = 1;
    memcpy(before, gPRAM, 256);
    SetDefaultStartup(&device);
    CHECK(StartStatus() == kStartRestoredErr && !memcmp(before, gPRAM, 256));
    setup();
    gBadWrite = 1;
    gBadFrom = 1;
    SetDefaultStartup(&device);
    CHECK(StartStatus() == kStartDamagedErr);
}

/* Every setting changed and put back: the parameter RAM is byte for byte as before. */
static void test_round_trip(void)
{
    StartDevice device, other = {{0, 0, 0xFF, 0xDE}};
    StartOS os, two = {0, 2};
    int16_t count = -1;
    uint8_t before[256];

    setup();
    gPRAM[0x7A] = 0xFF;
    gPRAM[0x7B] = 0xDF;
    memcpy(before, gPRAM, 256);
    GetDefaultStartup(&device);
    GetOSDefault(&os);
    GetTimeout(&count);
    SetDefaultStartup(&other);
    SetOSDefault(&two);
    SetTimeout(9);
    CHECK(memcmp(before, gPRAM, 256) != 0);
    SetDefaultStartup(&device);
    CHECK(StartStatus() == 0);
    SetOSDefault(&os);
    CHECK(StartStatus() == 0);
    SetTimeout(count);
    CHECK(StartStatus() == 0 && !memcmp(before, gPRAM, 256));
}

static const StartDevice kDisk0 = {{0, 0, 0xFF, 0xDF}}, kDisk1 = {{0, 0, 0xFF, 0xDE}};

static void test_boot_device(void)
{
    StartDevice device = kDisk1, got;
    StartDisk disks[4];
    uint8_t before[0x800];
    uint32_t top;
    int i;

    setup_of();
    CHECK(StartCanChoose() == kStartNoErr);
    CHECK(StartListDisks(disks, 4) == 2 && disks[0].booted && !disks[1].booted && disks[1].target == 1);
    /* nothing published: not known to be startable, no name */
    CHECK(!disks[0].startable && !disks[0].name[0] && !disks[1].startable && !disks[1].name[0]);
    CHECK(!disks[0].known && !disks[1].known);
    gDisks[0].volume = "Copland HD";
    gDisks[0].startable = 1;
    gDisks[1].volume = "Data";
    CHECK(StartListDisks(disks, 4) == 2 && disks[0].startable && !strcmp(disks[0].name, "Copland HD"));
    CHECK(!disks[1].startable && !strcmp(disks[1].name, "Data"));
    CHECK(disks[0].known && disks[1].known);
    gDisks[0].version = 9; /* another layout: not used */
    CHECK(StartListDisks(disks, 4) == 2 && !disks[0].startable && !disks[0].name[0] && !disks[0].known);
    gDisks[0].version = kStartDiskVersion;
    CHECK(!strcmp(disks[1].path, "/bandit/gc/mesh/sd@1"));
    GetDefaultStartup(&got);
    CHECK(StartStatus() == 0 && !memcmp(got.byte, kDisk0.byte, 4));
    SetDefaultStartup(&device); /* the longer value */
    CHECK(StartStatus() == 0 && of_value_is("/bandit/gc/mesh/sd@1") && !memcmp(gPRAM + 0x78, kDisk1.byte, 4));
    GetDefaultStartup(&got);
    CHECK(!memcmp(got.byte, kDisk1.byte, 4));
    top = of16(8);
    device = kDisk0;
    SetDefaultStartup(&device); /* same length: the same room */
    CHECK(StartStatus() == 0 && of_value_is("/bandit/gc/mesh/sd@0") && of16(8) == top);
    i = gOFWrites;
    SetDefaultStartup(&device);
    CHECK(StartStatus() == 0 && gOFWrites == i);

    setup_of(); /* a shorter value: the longer one gives its room back */
    of_setup("scsi/sd@0", NVRAMRC, "BootMacOS", 1);
    gDisks[0].path = "Devices:device-tree:mesh:Target0000";
    of_string(0, "/a/very/long/path/to/some/disk/sd@0");
    of_sum();
    top = of16(8);
    device = kDisk0;
    SetDefaultStartup(&device);
    CHECK(StartStatus() == 0 && of_value_is("/mesh/sd@0") && of16(8) == top + 35 - 10);

    setup_of(); /* the factory's "/AAPL,ROM" ends on the unreachable byte */
    of_setup("/AAPL,ROM", NVRAMRC, "BootMacOS", 1);
    memcpy(before, gOF, sizeof before);
    device = kDisk1;
    SetDefaultStartup(&device);
    CHECK(StartStatus() == 0 && of_value_is("/bandit/gc/mesh/sd@1") && gOF[0x7FF] == before[0x7FF]);

    setup_of(); /* full variable area */
    of_put(6, of16(8));
    of_sum();
    memcpy(before, gOF, sizeof before);
    device = kDisk1;
    SetDefaultStartup(&device);
    CHECK(StartStatus() == kStartFullErr && gOFWrites == 0 && gWrites == 0 && !memcmp(before, gOF, sizeof before));

    setup_of(); /* wrong checksum */
    gOF[5] ^= 1;
    gOF[0x200] ^= 0xFF;
    SetDefaultStartup(&device);
    CHECK(StartStatus() == kStartBadAreaErr && gOFWrites == 0 && gWrites == 0);
    CHECK(StartCanChoose() == kStartBadAreaErr);

    setup_of(); /* untouched firmware */
    of_setup("/AAPL,ROM", "", "boot", 0);
    memcpy(before, gOF, sizeof before);
    SetDefaultStartup(&device);
    CHECK(StartStatus() == kStartNotHereErr && gOFWrites == 0 && gWrites == 0);
    CHECK(StartCanChoose() == kStartNotHereErr);
    GetDefaultStartup(&got);
    CHECK(StartStatus() == 0 && got.byte[2] == 0 && got.byte[3] == 0);

    setup_of(); /* each of the three marks is needed */
    of_setup("scsi/sd@0", NVRAMRC, "BootMacOS", 0);
    CHECK(StartCanChoose() == kStartNotHereErr);
    of_setup("scsi/sd@0", "other words", "BootMacOS", 1);
    CHECK(StartCanChoose() == kStartNotHereErr);
    of_setup("scsi/sd@0", NVRAMRC, "boot", 1);
    CHECK(StartCanChoose() == kStartNotHereErr);

    setup_of(); /* missing disk, two disks with one number, a record that is not a SCSI disk */
    device.byte[3] = 0xDD;
    SetDefaultStartup(&device);
    CHECK(StartStatus() == kStartNoDiskErr && gOFWrites == 0 && gWrites == 0);
    add_disk("Devices:device-tree:bandit:gc:53c94:Target0101", "DASD", 1, 1, 0);
    device = kDisk1;
    SetDefaultStartup(&device);
    CHECK(StartStatus() == kStartNoDiskErr && gOFWrites == 0);
    memset(device.byte, 0, 4);
    SetDefaultStartup(&device);
    CHECK(StartStatus() == kStartNoDiskErr && gOFWrites == 0 && gWrites == 0);

    setup_of(); /* not a disk, and a bus Open Firmware has no known name for */
    gDiskCount = 0;
    add_disk(MESH "1", "CDROM", 0, 1, 0);
    add_disk("Devices:device-tree:pci:usb:Target0002", "DASD", 2, 2, 0);
    CHECK(StartListDisks(disks, 4) == 1 && !disks[0].path[0]);
    device = kDisk1;
    SetDefaultStartup(&device);
    CHECK(StartStatus() == kStartNoDiskErr && gOFWrites == 0);

    for (i = 1; i <= 4; i++) { /* each of the four writes can go wrong: the old bytes come back */
        setup_of();
        memcpy(before, gOF, sizeof before);
        gBadOFWrite = i;
        device = kDisk1;
        SetDefaultStartup(&device);
        CHECK(StartStatus() == kStartRestoredErr && of_value_is("scsi/sd@0") && gWrites == 0);
    }

    setup_of(); /* no answer from the server */
    gReadFails = 1;
    SetDefaultStartup(&device);
    CHECK(StartStatus() == -30397 && gOFWrites == 0 && gWrites == 0);

    setup(); /* the 7100: parameter RAM only, and no choice offered */
    CHECK(StartCanChoose() == kStartNotHereErr);
    SetDefaultStartup(&device);
    CHECK(StartStatus() == 0 && gOFWrites == 0 && !memcmp(gPRAM + 0x78, device.byte, 4));
    CHECK(gBlocks == 0);
}

/* A Beige G3 has Copland's variables, but its start words name SCSI ID 0 themselves: no choice is offered and
 * "boot-device" is neither read nor written, as on the 7100. */
static void test_beige_g3(void)
{
    StartDevice device = kDisk1, got;
    uint8_t before[0x800];

    setup_of();
    gBoard = "AAPL,Gossamer\0MacRISC";
    gBoardSize = sizeof "AAPL,Gossamer\0MacRISC";
    memcpy(before, gOF, sizeof before);
    CHECK(StartCanChoose() == kStartNotHereErr);
    SetDefaultStartup(&device);
    CHECK(StartStatus() == 0 && gOFWrites == 0 && !memcmp(before, gOF, sizeof before));
    CHECK(!memcmp(gPRAM + 0x78, kDisk1.byte, 4));
    GetDefaultStartup(&got); /* the parameter RAM's record, not the disk "boot-device" names */
    CHECK(StartStatus() == 0 && !memcmp(got.byte, kDisk1.byte, 4));

    setup_of(); /* the second name of a list counts too */
    gBoard = "MacRISC\0AAPL,Gossamer";
    gBoardSize = sizeof "MacRISC\0AAPL,Gossamer";
    CHECK(StartCanChoose() == kStartNotHereErr);

    setup_of(); /* a longer name is another board; no list at all leaves the choice as it was */
    gBoard = "AAPL,Gossamer2";
    gBoardSize = sizeof "AAPL,Gossamer2";
    CHECK(StartCanChoose() == kStartNoErr);
    gBoard = 0;
    CHECK(StartCanChoose() == kStartNoErr);
    CHECK(gBlocks == 0);
}

int main(void)
{
    test_pram();
    test_round_trip();
    test_boot_device();
    test_beige_g3();
    printf("start library: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
