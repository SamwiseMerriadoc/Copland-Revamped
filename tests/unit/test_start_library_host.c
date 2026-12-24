/*
 * Host test of the Start library (source/copland/system/start_library.c) against a fake NVRAM family: the
 * parameter RAM.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../../source/copland/system/start_library.c"

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static uint8_t gPRAM[256];
static int gCalls, gFailCall;     /* gFailCall: this call fails with -20 (0 = none) */
static int gWrites, gBadWrite;    /* gBadWrite: this write stores one wrong byte and reports success */
static int gBadFrom;              /* 1: every write from gBadWrite on goes wrong */

int32_t NVRAMAccessSync(uint32_t offset, void *buffer, uint32_t count, uint32_t command)
{
    CHECK(command == 2 || command == 3); /* any other command may never return */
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

static void setup(void)
{
    memset(gPRAM, 0, sizeof gPRAM);
    memcpy(gPRAM + 0x0C, "NuMc", 4);
    gPRAM[0x01] = 0x40;
    gPRAM[0x76] = 0x80;
    gPRAM[0x77] = 0x01;
    gCalls = gFailCall = gWrites = gBadWrite = gBadFrom = 0;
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

int main(void)
{
    test_pram();
    test_round_trip();
    printf("start library: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
