/* ---------------------------------------------------------------------------------------------------
 * input_filter_logic.h: what the InputDevices library does to the records between InputDevicesServer and
 * UserInputServer: mouse tracking, key repeat, Sticky Keys, Slow Keys and Mouse Keys. A state machine
 * without any system call, compiled as it is by the library and by the host tests.
 *
 * A record is what the plug-ins deliver (big-endian on the machine): word 0 its size in bytes, words 1-2
 * the time (AbsoluteTime), word 3 the type; a key (size 20): byte 16 the virtual key code, byte 17 the
 * state (0 up, 1 down, 2 repeated); motion (type 4 relative, size 24): words 4 and 5 are Fixed dx and dy;
 * a button (type 6, size 20): byte 16 is 1 for pressed. Words are read in the machine's own order.
 *
 * The includer defines IF_FIXMUL(a, b) and IF_FIXDIV(a, b) (FixMath's FixMul and FixDiv).
 * Times here are ticks and wrap; they are only compared by their difference.
 *
 * Plain C99, no Toolbox types.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_INPUT_FILTER_LOGIC_H
#define COPLAND_INPUT_FILTER_LOGIC_H

#include <stdint.h>

#include "input_settings.h"

enum {
    kIfRecordWords = 6,     /* the longest record the filter handles: 24 bytes */
    kIfKeyBytes = 20,
    kIfMotionBytes = 24,
    kIfFifo = 32,           /* records waiting to be handed out */
    kIfSlowKeys = 8,        /* keys that can be held back at the same time */
    kIfModifiers = 7,
    kIfMkStepTicks = 4,
    kIfMkRampSteps = 8
};

enum { kIfKey = 1, kIfMotionAbsolute = 2, kIfMotion = 4, kIfButton = 6 };

enum {
    kIfCommand = 0x37, kIfShift = 0x38, kIfCapsLock = 0x39, kIfOption = 0x3A, kIfControl = 0x3B,
    kIfRightShift = 0x3C, kIfRightOption = 0x3D, kIfRightControl = 0x3E, kIfClear = 0x47,
    kIfKp0 = 0x52, kIfKpDecimal = 0x41, kIfKp5 = 0x57
};

/* Sticky Keys, per modifier: what the last thing that happened to it left. */
enum { kIfUp = 0, kIfHeld, kIfUsed, kIfLatched, kIfLocked, kIfUnlocking };

typedef struct {
    InputSettings set;
    uint8_t mod[kIfModifiers];
} IfShared;

typedef struct {
    uint32_t hi, lo, ticks;     /* the time of the records the filter makes, and now */
} IfTime;

typedef struct {
    uint32_t fifo[kIfFifo][kIfRecordWords];
    uint32_t head, count;
    int32_t  repeatCode;        /* -1: no key repeats */
    uint32_t repeatDue;
    int32_t  slowCode[kIfSlowKeys];
    uint32_t slowDue[kIfSlowKeys];
    uint32_t slowCount;
    uint32_t chordHeld;         /* bit 0 shift, bit 1 right shift, bit 2 command: as they really are */
    uint32_t eaten;             /* keypad keys (by bit, see if_keypad) whose release is to be swallowed */
    uint32_t eatenClear;
    uint32_t mkDirections;      /* keypad direction keys that are down, by bit */
    uint32_t mkDue, mkSteps, mkButton;
} IfConn;

static inline void if_conn_reset(IfConn *c)
{
    c->head = c->count = 0;
    c->repeatCode = -1;
    c->repeatDue = 0;
    c->slowCount = 0;
    c->chordHeld = 0;
    c->eaten = 0;
    c->eatenClear = 0;
    c->mkDirections = 0;
    c->mkDue = c->mkSteps = c->mkButton = 0;
}

static inline void if_shared_reset(IfShared *s)
{
    int i;
    is_defaults(&s->set);
    for (i = 0; i < kIfModifiers; i++)
        s->mod[i] = kIfUp;
}

/* The index in mod[] of a modifier that can stick, or -1. */
static inline int if_modifier(uint32_t code)
{
    switch (code) {
    case kIfCommand: return 0;
    case kIfShift: return 1;
    case kIfOption: return 2;
    case kIfControl: return 3;
    case kIfRightShift: return 4;
    case kIfRightOption: return 5;
    case kIfRightControl: return 6;
    default: return -1;
    }
}

static inline uint32_t if_modifier_code(int index)
{
    static const uint8_t codes[kIfModifiers] = {kIfCommand, kIfShift, kIfOption, kIfControl,
                                                kIfRightShift, kIfRightOption, kIfRightControl};
    return codes[index];
}

static inline int if_repeats(uint32_t code)
{
    return if_modifier(code) < 0 && code != kIfCapsLock && code != kIfClear;
}

/* The bit of a keypad key that Mouse Keys takes (0-7 the directions, 8 click, 9 hold, 10 release), or -1;
 * *dx and *dy its direction. */
static inline int if_keypad(uint32_t code, int *dx, int *dy)
{
    static const uint8_t codes[11] = {0x53, 0x54, 0x55, 0x56, 0x58, 0x59, 0x5B, 0x5C, kIfKp5, kIfKp0,
                                      kIfKpDecimal};
    static const int8_t xs[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
    static const int8_t ys[8] = {1, 1, 1, 0, 0, -1, -1, -1};
    int i;
    for (i = 0; i < 11; i++) {
        if (codes[i] == code) {
            if (dx && dy) {
                *dx = i < 8 ? xs[i] : 0;
                *dy = i < 8 ? ys[i] : 0;
            }
            return i;
        }
    }
    return -1;
}

/* ---- the queue of records to hand out ---- */
static inline uint32_t *if_new(IfConn *c, uint32_t bytes, uint32_t type, const IfTime *t)
{
    uint32_t *w;
    int i;
    if (c->count >= kIfFifo)
        return 0;
    w = c->fifo[(c->head + c->count++) % kIfFifo];
    for (i = 0; i < kIfRecordWords; i++)
        w[i] = 0;
    w[0] = bytes;
    w[1] = t->hi;
    w[2] = t->lo;
    w[3] = type;
    return w;
}

/* A key record for UserInputServer; a press starts the repeat, the release of that key ends it. */
static inline void if_key_out(const IfShared *s, IfConn *c, uint32_t code, uint32_t state, const IfTime *t)
{
    uint32_t *w = if_new(c, kIfKeyBytes, kIfKey, t);
    if (w) {
        ((uint8_t *)w)[16] = (uint8_t)code;
        ((uint8_t *)w)[17] = (uint8_t)state;
    }
    if (state == 1 && if_repeats(code)) {
        c->repeatCode = -1;
        if (s->set.repeatDelay && s->set.repeatRate) {
            c->repeatCode = (int32_t)code;
            c->repeatDue = t->ticks + s->set.repeatDelay;
        }
    } else if (state == 0 && c->repeatCode == (int32_t)code) {
        c->repeatCode = -1;
    }
}

static inline void if_button_out(IfConn *c, int pressed, const IfTime *t)
{
    uint32_t *w = if_new(c, kIfKeyBytes, kIfButton, t);
    if (w)
        ((uint8_t *)w)[16] = (uint8_t)pressed;
}

/* ---- Sticky Keys ---- */
static inline void if_release_latched(IfShared *s, IfConn *c, int locked_too, const IfTime *t)
{
    int i;
    for (i = 0; i < kIfModifiers; i++) {
        if (s->mod[i] == kIfLatched || (locked_too && s->mod[i] == kIfLocked)) {
            s->mod[i] = kIfUp;
            if_key_out(s, c, if_modifier_code(i), 0, t);
        }
    }
}

static inline void if_sticky(IfShared *s, IfConn *c, uint32_t code, uint32_t state, const IfTime *t)
{
    int m = if_modifier(code), i;

    if (!s->set.stickyOn) {
        if_key_out(s, c, code, state, t);
        return;
    }
    if (m < 0) {
        if (state == 1) {
            for (i = 0; i < kIfModifiers; i++)
                if (s->mod[i] == kIfHeld)
                    s->mod[i] = kIfUsed;
        }
        if_key_out(s, c, code, state, t);
        if (state == 0 && code != kIfCapsLock)
            if_release_latched(s, c, 0, t);
        return;
    }
    if (state == 1) {
        if (s->mod[m] == kIfLatched) {          /* a second press: locked; it is down already */
            s->mod[m] = kIfLocked;
            return;
        }
        if (s->mod[m] == kIfLocked) {           /* a third: this release goes through */
            s->mod[m] = kIfUnlocking;
            return;
        }
        s->mod[m] = kIfHeld;
    } else {
        if (s->mod[m] == kIfHeld) {             /* released alone: it stays down for the next key */
            s->mod[m] = kIfLatched;
            return;
        }
        if (s->mod[m] == kIfLocked)
            return;
        s->mod[m] = kIfUp;
    }
    if_key_out(s, c, code, state, t);
}

/* ---- settings that changed ---- */
static inline void if_settle(IfShared *s, IfConn *c, const IfTime *t)
{
    int i;
    if (!s->set.stickyOn) {
        if_release_latched(s, c, 1, t);
        for (i = 0; i < kIfModifiers; i++)
            s->mod[i] = kIfUp;
    }
    if (!s->set.slowOn)
        c->slowCount = 0;
    if (!s->set.repeatDelay || !s->set.repeatRate)
        c->repeatCode = -1;
    if (!s->set.mouseKeysOn) {
        c->mkDirections = 0;
        if (c->mkButton) {
            c->mkButton = 0;
            if_button_out(c, 0, t);
        }
    }
}

/* ---- the mouse ---- */
static inline void if_curve(const InputSettings *s, int32_t *dx, int32_t *dy)
{
    int32_t ax = *dx < 0 ? -*dx : *dx, ay = *dy < 0 ? -*dy : *dy;
    int32_t m = ax > ay ? ax + (ay >> 1) : ay + (ax >> 1);
    int32_t gain = s->baseGain;

    if (m >= s->threshold && s->maxGain > kIsOne) {
        gain = s->maxGain - IF_FIXDIV(IF_FIXMUL(s->maxGain - kIsOne, s->threshold), m);
        if (s->baseGain != kIsOne)
            gain = IF_FIXMUL(s->baseGain, gain);
    }
    if (gain != kIsOne) {
        *dx = IF_FIXMUL(*dx, gain);
        *dy = IF_FIXMUL(*dy, gain);
    }
}

/* ---- a key as the device reports it ---- */
/* 1: the Mouse Keys shortcut (Shift-Command-Clear) was struck; the caller switches the setting over. */
static inline int if_key_in(IfShared *s, IfConn *c, uint32_t code, uint32_t state, const IfTime *t)
{
    int bit, dx = 0, dy = 0;
    uint32_t i, held = code == kIfShift ? 1u : code == kIfRightShift ? 2u : code == kIfCommand ? 4u : 0u;

    if (held)
        c->chordHeld = state ? c->chordHeld | held : c->chordHeld & ~held;
    if (state == 2) {                                   /* a device that repeats by itself */
        if_key_out(s, c, code, state, t);
        return 0;
    }

    if (code == kIfClear) {
        if (state == 1 && s->set.mouseKeysShortcut && (c->chordHeld & 3u) && (c->chordHeld & 4u)) {
            c->eatenClear = 1;
            return 1;
        }
        if (state == 0 && c->eatenClear) {
            c->eatenClear = 0;
            return 0;
        }
    }

    bit = if_keypad(code, &dx, &dy);
    if (bit >= 0) {
        if (state == 1 && s->set.mouseKeysOn) {
            c->eaten |= 1u << bit;
            if (bit < 8) {
                if (!c->mkDirections) {
                    c->mkSteps = 0;
                    c->mkDue = t->ticks + s->set.mouseKeysDelay;
                }
                c->mkDirections |= 1u << bit;
            } else if (code == kIfKp5) {
                if (!c->mkButton) {
                    if_button_out(c, 1, t);
                    if_button_out(c, 0, t);
                }
            } else if (code == kIfKp0) {
                if (!c->mkButton) {
                    c->mkButton = 1;
                    if_button_out(c, 1, t);
                }
            } else if (c->mkButton) {
                c->mkButton = 0;
                if_button_out(c, 0, t);
            }
            return 0;
        }
        if (state == 0 && (c->eaten & (1u << bit))) {
            c->eaten &= ~(1u << bit);
            if (bit < 8)
                c->mkDirections &= ~(1u << bit);
            return 0;
        }
    }

    if (s->set.slowOn) {
        for (i = 0; i < c->slowCount; i++)
            if (c->slowCode[i] == (int32_t)code)
                break;
        if (state == 1) {
            if (i < c->slowCount)
                return 0;
            if (c->slowCount < kIfSlowKeys) {
                c->slowCode[c->slowCount] = (int32_t)code;
                c->slowDue[c->slowCount] = t->ticks + s->set.slowDelay;
                c->slowCount++;
                return 0;
            }
        } else if (i < c->slowCount) {                  /* let go too soon: it never happened */
            c->slowCount--;
            c->slowCode[i] = c->slowCode[c->slowCount];
            c->slowDue[i] = c->slowDue[c->slowCount];
            return 0;
        }
    }
    if_sticky(s, c, code, state, t);
    return 0;
}

/*
 * One record from the device (w: at least its size; at most kIfRecordWords words are looked at). What is
 * to be handed out goes into the queue. 1: the Mouse Keys shortcut was struck.
 */
static inline int if_feed(IfShared *s, IfConn *c, const uint32_t *w, const IfTime *t)
{
    uint32_t bytes = w[0], i;
    uint32_t *out;

    if (w[3] == kIfKey && bytes >= kIfKeyBytes) {
        IfTime own;
        own.hi = w[1];
        own.lo = w[2];
        own.ticks = t->ticks;
        return if_key_in(s, c, ((const uint8_t *)w)[16], ((const uint8_t *)w)[17], &own);
    }
    if (c->count >= kIfFifo)
        return 0;
    out = c->fifo[(c->head + c->count++) % kIfFifo];
    for (i = 0; i < kIfRecordWords; i++)
        out[i] = i < bytes / 4u ? w[i] : 0;
    if (w[3] == kIfMotion && bytes >= kIfMotionBytes) {
        int32_t dx = (int32_t)out[4], dy = (int32_t)out[5];
        if_curve(&s->set, &dx, &dy);
        out[4] = (uint32_t)dx;
        out[5] = (uint32_t)dy;
    }
    return 0;
}

/* ---- what happens by time alone ---- */
static inline int if_due(uint32_t now, uint32_t due)
{
    return (int32_t)(now - due) >= 0;
}

/* At most one repeat and one step of Mouse Keys a call, so that a late call makes no burst. */
static inline void if_poll(IfShared *s, IfConn *c, const IfTime *t)
{
    uint32_t i = 0;

    while (i < c->slowCount) {
        if (if_due(t->ticks, c->slowDue[i])) {
            uint32_t code = (uint32_t)c->slowCode[i];
            c->slowCount--;
            c->slowCode[i] = c->slowCode[c->slowCount];
            c->slowDue[i] = c->slowDue[c->slowCount];
            if_sticky(s, c, code, 1, t);
        } else {
            i++;
        }
    }
    if (c->repeatCode >= 0 && if_due(t->ticks, c->repeatDue)) {
        if_key_out(s, c, (uint32_t)c->repeatCode, 2, t);
        c->repeatDue = t->ticks + s->set.repeatRate;
    }
    if (c->mkDirections && if_due(t->ticks, c->mkDue)) {
        int32_t step, x = 0, y = 0;
        int bit;
        uint32_t *w;
        if (c->mkSteps < kIfMkRampSteps)
            c->mkSteps++;
        step = (int32_t)((uint32_t)s->set.mouseKeysSpeed * (kIfMkStepTicks * 65536u) / 60u * c->mkSteps /
                         kIfMkRampSteps);
        for (bit = 0; bit < 8; bit++) {
            static const int8_t xs[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
            static const int8_t ys[8] = {1, 1, 1, 0, 0, -1, -1, -1};
            if (c->mkDirections & (1u << bit)) {
                x += xs[bit];
                y += ys[bit];
            }
        }
        w = (x || y) ? if_new(c, kIfMotionBytes, kIfMotion, t) : 0;
        if (w) {
            w[4] = (uint32_t)(x * step);
            w[5] = (uint32_t)(y * step);
        }
        c->mkDue = t->ticks + kIfMkStepTicks;
    }
}

/* 1 and the earliest tick at which if_poll has something to do; 0: nothing waits for time. */
static inline int if_next_deadline(const IfConn *c, uint32_t *due)
{
    int any = 0;
    uint32_t i, best = 0;

    if (c->repeatCode >= 0) {
        best = c->repeatDue;
        any = 1;
    }
    for (i = 0; i < c->slowCount; i++) {
        if (!any || (int32_t)(c->slowDue[i] - best) < 0)
            best = c->slowDue[i];
        any = 1;
    }
    if (c->mkDirections && (!any || (int32_t)(c->mkDue - best) < 0)) {
        best = c->mkDue;
        any = 1;
    }
    if (any)
        *due = best;
    return any;
}

/* Moves records into out[0..bytes); their number, and in *rest the bytes that stay behind. */
static inline uint32_t if_take(IfConn *c, void *out, uint32_t bytes, uint32_t *rest)
{
    uint8_t *to = (uint8_t *)out;
    uint32_t n = 0, used = 0, i;

    while (c->count) {
        const uint32_t *w = c->fifo[c->head];
        uint32_t size = w[0];
        if (size > bytes - used)
            break;
        for (i = 0; i < size; i++)
            to[used + i] = ((const uint8_t *)w)[i];
        used += size;
        n++;
        c->head = (c->head + 1u) % kIfFifo;
        c->count--;
    }
    if (rest) {
        *rest = 0;
        for (i = 0; i < c->count; i++)
            *rest += c->fifo[(c->head + i) % kIfFifo][0];
    }
    return n;
}

/*
 * 1 if buf[0..bytes) holds `count` records that the filter can handle: each a whole number of words, 16 to
 * 24 bytes, all inside the buffer. Anything else is handed on unchanged.
 */
static inline int if_well_formed(const uint32_t *buf, uint32_t bytes, uint32_t count)
{
    uint32_t at = 0, i;
    for (i = 0; i < count; i++) {
        uint32_t size;
        if (at + 16u > bytes)
            return 0;
        size = buf[at / 4u];
        if (size < 16u || size > kIfRecordWords * 4u || (size & 3u) || size > bytes - at)
            return 0;
        at += size;
    }
    return 1;
}

#endif /* COPLAND_INPUT_FILTER_LOGIC_H */
