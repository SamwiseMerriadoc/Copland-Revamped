/* ---------------------------------------------------------------------------------------------------
 * cursor_devices_logic.h: the records of the Cursor Device Manager: the system pointer, the records a
 * driver makes with CursorDeviceNewDevice, their order, and the limits of what can be set in them.
 * Plain C99, no Toolbox types; the layout is that of CursorDevices.h (the longs fall on multiples of
 * four, so no special alignment is needed).
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_CURSOR_DEVICES_LOGIC_H
#define COPLAND_CURSOR_DEVICES_LOGIC_H

#include <stdint.h>

enum {
    kCdPool = 8,
    kCdDoubleMin = 8, kCdDoubleMax = 90, /* ticks */
    kCdButtonsMost = 8
};
enum { kCdNoErr = 0, kCdParamErr = -50, kCdMemFullErr = -108, kCdUnimpErr = -4 };
enum { kCdNoOp = 0, kCdSingleClick = 1, kCdDoubleClick = 2, kCdClickLock = 3 };

typedef struct {
    uint32_t next, whichCursor;          /* 32-bit addresses on the machine */
    int32_t  refCon, unused;
    uint32_t devID;
    int32_t  resolution;                 /* Fixed: units an inch */
    uint8_t  devClass, cntButtons, filler1, buttons;
    uint8_t  buttonOp[8];
    uint32_t buttonTicks[8];
    int32_t  buttonData[8];
    uint32_t doubleClickTime;
    int32_t  acceleration;               /* Fixed */
    int16_t  privateFields[15];
} CdDevice;

typedef struct {
    CdDevice system;
    CdDevice pool[kCdPool];
    uint8_t  used[kCdPool];
    uint8_t  ready;
} CdState;

static inline void cd_clear(CdDevice *d)
{
    uint8_t *p = (uint8_t *)d;
    uint32_t i;
    for (i = 0; i < sizeof *d; i++) {
        volatile uint8_t *v = p + i; /* volatile: no call of memset */
        *v = 0;
    }
}

static inline void cd_init(CdState *s)
{
    int i;
    cd_clear(&s->system);
    s->system.resolution = 200 * 0x10000;
    s->system.devClass = 1;              /* mouse */
    s->system.cntButtons = 1;
    s->system.buttonOp[0] = kCdSingleClick;
    s->system.acceleration = 2 * 0x10000;
    for (i = 0; i < kCdPool; i++)
        s->used[i] = 0;
    s->ready = 1;
}

/* The record that `d` names, or 0 where it is not one of ours. */
static inline CdDevice *cd_known(CdState *s, const CdDevice *d)
{
    int i;
    if (d == &s->system)
        return &s->system;
    for (i = 0; i < kCdPool; i++)
        if (d == &s->pool[i] && s->used[i])
            return &s->pool[i];
    return 0;
}

/* *d: 0 for the first. The next one, or 0 after the last; an unknown record is an error and ends it. */
static inline int cd_next(CdState *s, CdDevice **d)
{
    int i = 0;
    if (!*d) {
        *d = &s->system;
        return kCdNoErr;
    }
    if (!cd_known(s, *d)) {
        *d = 0;
        return kCdParamErr;
    }
    if (*d != &s->system)
        i = (int)(*d - s->pool) + 1;
    for (; i < kCdPool; i++) {
        if (s->used[i]) {
            *d = &s->pool[i];
            return kCdNoErr;
        }
    }
    *d = 0;
    return kCdNoErr;
}

static inline int cd_new(CdState *s, CdDevice **d)
{
    int i;
    for (i = 0; i < kCdPool; i++) {
        if (!s->used[i]) {
            cd_clear(&s->pool[i]);
            s->pool[i].resolution = s->system.resolution;
            s->pool[i].cntButtons = 1;
            s->pool[i].buttonOp[0] = kCdSingleClick;
            s->pool[i].acceleration = 0x10000;
            s->used[i] = 1;
            *d = &s->pool[i];
            return kCdNoErr;
        }
    }
    *d = 0;
    return kCdMemFullErr;
}

static inline int cd_dispose(CdState *s, CdDevice *d)
{
    int i;
    for (i = 0; i < kCdPool; i++) {
        if (d == &s->pool[i] && s->used[i]) {
            s->used[i] = 0;
            return kCdNoErr;
        }
    }
    return kCdParamErr;                  /* the system pointer cannot go */
}

static inline int cd_set_buttons(CdDevice *d, int count)
{
    if (count < 1 || count > kCdButtonsMost)
        return kCdParamErr;
    d->cntButtons = (uint8_t)count;
    return kCdNoErr;
}

static inline int cd_button_op(CdDevice *d, int button, int opcode, int32_t data)
{
    if (button < 0 || button >= kCdButtonsMost || opcode < kCdNoOp || opcode > kCdClickLock)
        return kCdParamErr;              /* a custom routine (6) is not carried */
    d->buttonOp[button] = (uint8_t)opcode;
    d->buttonData[button] = data;
    return kCdNoErr;
}

/* Pixels as Fixed, without an overflow. */
static inline int32_t cd_pixels(int32_t n)
{
    if (n > 32767)
        n = 32767;
    if (n < -32767)
        n = -32767;
    return (int32_t)((uint32_t)n << 16);
}

static inline int32_t cd_double_time(int32_t ticks)
{
    return ticks < kCdDoubleMin ? kCdDoubleMin : ticks > kCdDoubleMax ? kCdDoubleMax : ticks;
}

#endif /* COPLAND_CURSOR_DEVICES_LOGIC_H */
