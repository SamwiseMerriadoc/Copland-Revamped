/*
 * cursor_devices_library.c: the CursorDevices library (Mac OS Folder:System Libraries), D11E4's sixteen
 * names. D11E4's own only calls DebugStr ("... is not implemented, yet") in each of them; none does here.
 *
 * The system pointer's settings are the input settings (input_settings.h: acceleration is the largest
 * gain of mouse tracking) and the double-click time. Records that a driver makes are bookkeeping only.
 * Move, MoveTo and CrsrDevMoveTo move the cursor with UserInput's UpdateSystemCursorPosition; whether
 * that alone redraws it and makes mouse events is not yet seen on a machine. ButtonDown and ButtonUp
 * cannot be carried out from here (unimpErr).
 *
 * InterfaceLib imports this library, so it is in every PowerPC program: it imports only libraries that
 * such a program has or can load, and its data is small.
 */
#define INPUT_SETTINGS_REGISTRY
#include "input_settings.h"
#include "cursor_devices_logic.h"

typedef int16_t CdErr;

extern uint32_t LMGetDoubleTime(void);                                  /* LowMem */
extern void LMSetDoubleTime(uint32_t value);
extern int UpdateSystemCursorPosition(int32_t dx, int32_t dy, int relative); /* UserInputPreemptive */

static CdState g_cd;

static void cd_ready(void)
{
    if (!g_cd.ready)
        cd_init(&g_cd);
}

/* What the system pointer's record shows is what is set now. */
static void cd_refresh(void)
{
    InputSettings s;
    cd_ready();
    (void)is_read(&s);
    g_cd.system.acceleration = s.maxGain;
    g_cd.system.doubleClickTime = LMGetDoubleTime();
}

static CdDevice *cd_of(CdDevice *d)
{
    cd_ready();
    return cd_known(&g_cd, d);
}

CdErr CursorDeviceNextDevice(CdDevice **device)
{
    if (!device)
        return kCdParamErr;
    cd_refresh();
    return (CdErr)cd_next(&g_cd, device);
}

CdErr CrsrDevNextDevice(CdDevice **device)
{
    return CursorDeviceNextDevice(device);
}

CdErr CursorDeviceNewDevice(CdDevice **device)
{
    cd_ready();
    return (CdErr)(device ? cd_new(&g_cd, device) : kCdParamErr);
}

CdErr CursorDeviceDisposeDevice(CdDevice *device)
{
    cd_ready();
    return (CdErr)cd_dispose(&g_cd, device);
}

CdErr CursorDeviceSetAcceleration(CdDevice *device, int32_t acceleration)
{
    CdDevice *d = cd_of(device);
    if (!d)
        return kCdParamErr;
    d->acceleration = acceleration;
    if (d == &g_cd.system) {
        InputSettings s;
        int32_t err;
        err = is_read(&s);
        if (err == 0) {
            s.maxGain = acceleration;
            err = is_write(&s);
        }
        d->acceleration = is_clamp(acceleration, kIsMaxGainMin, kIsMaxGainMax);
        return (CdErr)err;
    }
    return kCdNoErr;
}

CdErr CursorDeviceDoubleTime(CdDevice *device, int32_t ticks)
{
    CdDevice *d = cd_of(device);
    if (!d)
        return kCdParamErr;
    if (d == &g_cd.system) {
        ticks = cd_double_time(ticks);
        LMSetDoubleTime((uint32_t)ticks);
    }
    d->doubleClickTime = (uint32_t)ticks;
    return kCdNoErr;
}

CdErr CursorDeviceUnitsPerInch(CdDevice *device, int32_t resolution)
{
    CdDevice *d = cd_of(device);
    if (!d)
        return kCdParamErr;
    d->resolution = resolution;
    return kCdNoErr;
}

CdErr CursorDeviceSetButtons(CdDevice *device, int16_t count)
{
    CdDevice *d = cd_of(device);
    return (CdErr)(d ? cd_set_buttons(d, count) : kCdParamErr);
}

CdErr CursorDeviceButtons(CdDevice *device, int16_t buttons)
{
    CdDevice *d = cd_of(device);
    if (!d)
        return kCdParamErr;
    d->buttons = (uint8_t)buttons;
    return kCdNoErr;
}

CdErr CursorDeviceButtonOp(CdDevice *device, int16_t button, int16_t opcode, int32_t data)
{
    CdDevice *d = cd_of(device);
    return (CdErr)(d ? cd_button_op(d, button, opcode, data) : kCdParamErr);
}

CdErr CursorDeviceMove(CdDevice *device, int32_t deltaX, int32_t deltaY)
{
    if (!cd_of(device))
        return kCdParamErr;
    (void)UpdateSystemCursorPosition(cd_pixels(deltaX), cd_pixels(deltaY), 1);
    return kCdNoErr;
}

CdErr CursorDeviceMoveTo(CdDevice *device, int32_t absX, int32_t absY)
{
    if (!cd_of(device))
        return kCdParamErr;
    (void)UpdateSystemCursorPosition(cd_pixels(absX), cd_pixels(absY), 0);
    return kCdNoErr;
}

CdErr CrsrDevMoveTo(CdDevice *device, int32_t absX, int32_t absY)
{
    return CursorDeviceMoveTo(device, absX, absY);
}

CdErr CursorDeviceFlush(CdDevice *device)
{
    return (CdErr)(cd_of(device) ? kCdNoErr : kCdParamErr); /* nothing is held back */
}

CdErr CursorDeviceButtonDown(CdDevice *device)
{
    return (CdErr)(cd_of(device) ? kCdUnimpErr : kCdParamErr);
}

CdErr CursorDeviceButtonUp(CdDevice *device)
{
    return (CdErr)(cd_of(device) ? kCdUnimpErr : kCdParamErr);
}

/* D11E4's library has a main routine that returns 0. */
int32_t CursorDevicesMain(void);
int32_t CursorDevicesMain(void)
{
    return 0;
}
