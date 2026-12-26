/*
 * Host test of the CursorDevices library (source/copland/system/cursor_devices_library.c), compiled as
 * it is against a fake registry, low memory and cursor. No call of it may reach DebugStr: the library
 * does not declare one. Asset-free.
 */
#ifdef _MSC_VER
#pragma warning(disable : 4127)
#endif
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../../source/copland/system/cursor_devices_library.c"

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static uint8_t gProperty[kIsBytes];
static int gHaveProperty, gMoves, gLastRelative;
static uint32_t gDouble = 32;
static int32_t gLastX, gLastY;

int32_t RegLookupEntry(uint32_t txn, const IsRegRef *root, const char *path, IsRegRef *entry)
{
    (void)txn; (void)root; (void)entry;
    CHECK(strcmp(path, IS_ENTRY_PATH) == 0);
    return 0;
}

int32_t RegGetProperty(uint32_t txn, const IsRegRef *entry, const char *name, uint32_t instance, void *value,
                       uint32_t *size)
{
    (void)txn; (void)entry; (void)instance;
    CHECK(strcmp(name, IS_PROPERTY_NAME) == 0 && *size == kIsBytes);
    if (!gHaveProperty)
        return -2547;
    memcpy(value, gProperty, kIsBytes);
    return 0;
}

int32_t RegSetProperty(uint32_t txn, const IsRegRef *entry, const char *name, uint32_t instance, const void *value,
                       uint32_t size)
{
    (void)txn; (void)entry; (void)name; (void)instance;
    CHECK(size == kIsBytes);
    if (!gHaveProperty)
        return -2547;
    memcpy(gProperty, value, kIsBytes);
    return 0;
}

int32_t RegCreateProperty(uint32_t txn, const IsRegRef *entry, const char *name, const void *value, uint32_t size,
                          uint32_t options, void *instance)
{
    (void)txn; (void)entry; (void)name; (void)options; (void)instance;
    CHECK(size == kIsBytes);
    memcpy(gProperty, value, kIsBytes);
    gHaveProperty = 1;
    return 0;
}

uint32_t LMGetDoubleTime(void)
{
    return gDouble;
}

void LMSetDoubleTime(uint32_t value)
{
    gDouble = value;
}

int UpdateSystemCursorPosition(int32_t dx, int32_t dy, int relative)
{
    gLastX = dx;
    gLastY = dy;
    gLastRelative = relative;
    gMoves++;
    return 1;
}

static InputSettings stored(void)
{
    InputSettings s;
    memcpy(&s, gProperty, sizeof s);
    return s;
}

int main(void)
{
    CdDevice *sys = 0, *d = 0, *made[kCdPool], *other, stranger;
    int i;

    CHECK(sizeof(CdDevice) == 140);
    CHECK(CursorDeviceNextDevice(&sys) == 0 && sys != 0);
    CHECK(sys->devClass == 1 && sys->cntButtons == 1 && sys->resolution == 200 * 0x10000);
    CHECK(sys->acceleration == 0x20000 && sys->doubleClickTime == 32);
    d = sys;
    CHECK(CrsrDevNextDevice(&d) == 0 && d == 0);
    CHECK(CursorDeviceNextDevice(0) == kCdParamErr);
    d = &stranger;
    CHECK(CursorDeviceNextDevice(&d) == kCdParamErr && d == 0);

    for (i = 0; i < kCdPool; i++)
        CHECK(CursorDeviceNewDevice(&made[i]) == 0);
    CHECK(CursorDeviceNewDevice(&other) == kCdMemFullErr && other == 0);
    d = sys;
    for (i = 0; i < kCdPool; i++)
        CHECK(CursorDeviceNextDevice(&d) == 0 && d == made[i]);
    CHECK(CursorDeviceNextDevice(&d) == 0 && d == 0);
    CHECK(CursorDeviceDisposeDevice(made[0]) == 0 && CursorDeviceDisposeDevice(made[0]) == kCdParamErr);
    CHECK(CursorDeviceDisposeDevice(sys) == kCdParamErr);
    d = sys;
    CHECK(CursorDeviceNextDevice(&d) == 0 && d == made[1]);
    CHECK(CursorDeviceFlush(made[0]) == kCdParamErr && CursorDeviceFlush(made[1]) == 0);

    CHECK(CursorDeviceSetAcceleration(sys, 0x30000) == 0);
    CHECK(gHaveProperty && stored().maxGain == 0x30000 && sys->acceleration == 0x30000);
    CHECK(CursorDeviceSetAcceleration(sys, 0) == 0 && stored().maxGain == 0x10000);
    CHECK(CursorDeviceSetAcceleration(sys, 0x7FFF0000) == 0 && stored().maxGain == 0x80000);
    CHECK(stored().generation == 3 && stored().repeatDelay == 30);
    CHECK(CursorDeviceSetAcceleration(made[1], 5) == 0 && made[1]->acceleration == 5 && stored().maxGain == 0x80000);
    CHECK(CursorDeviceDoubleTime(sys, 1000) == 0 && gDouble == 90);
    CHECK(CursorDeviceDoubleTime(sys, 0) == 0 && gDouble == 8);
    CHECK(CursorDeviceDoubleTime(made[1], 5) == 0 && gDouble == 8 && made[1]->doubleClickTime == 5);
    CHECK(CursorDeviceUnitsPerInch(made[1], 400 * 0x10000) == 0 && made[1]->resolution == 400 * 0x10000);
    CHECK(CursorDeviceSetButtons(made[1], 3) == 0 && made[1]->cntButtons == 3);
    CHECK(CursorDeviceSetButtons(made[1], 0) == kCdParamErr && CursorDeviceSetButtons(made[1], 9) == kCdParamErr);
    CHECK(CursorDeviceButtons(made[1], 5) == 0 && made[1]->buttons == 5);
    CHECK(CursorDeviceButtonOp(made[1], 1, kCdDoubleClick, 7) == 0 && made[1]->buttonOp[1] == kCdDoubleClick &&
          made[1]->buttonData[1] == 7);
    CHECK(CursorDeviceButtonOp(made[1], 1, 6, 0) == kCdParamErr &&
          CursorDeviceButtonOp(made[1], 8, kCdNoOp, 0) == kCdParamErr);
    CHECK(CursorDeviceMove(sys, 10, -2) == 0 && gLastX == 10 * 0x10000 && gLastY == -2 * 0x10000 &&
          gLastRelative == 1);
    CHECK(CursorDeviceMove(sys, 100000, -100000) == 0 && gLastX == 32767 * 0x10000 && gLastY == -32767 * 0x10000);
    CHECK(CrsrDevMoveTo(sys, 100, 200) == 0 && gLastX == 100 * 0x10000 && gLastRelative == 0);
    CHECK(CursorDeviceMoveTo(&stranger, 1, 1) == kCdParamErr && gMoves == 3);
    CHECK(CursorDeviceButtonDown(sys) == kCdUnimpErr && CursorDeviceButtonUp(sys) == kCdUnimpErr);
    CHECK(CursorDevicesMain() == 0);
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
