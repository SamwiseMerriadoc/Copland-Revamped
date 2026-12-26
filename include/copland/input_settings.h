/*
 * input_settings.h: the settings of mouse tracking, key repeat and Easy Access, and where they are kept:
 * the property "InputSettings" of the registry entry ":Families:family-tree:InputDev". The InputDevices
 * library reads them; the control panels, "Control Panels Startup" and CursorDevices write them.
 *
 * The record is 48 bytes, big-endian on the machine. Plain C99, no Toolbox types. With
 * INPUT_SETTINGS_REGISTRY defined before the include, the functions that read and write the property are
 * compiled as well (NameRegistryLib).
 */
#ifndef COPLAND_INPUT_SETTINGS_H
#define COPLAND_INPUT_SETTINGS_H

#include <stdint.h>

#define IS_ENTRY_PATH    ":Families:family-tree:InputDev"
#define IS_PROPERTY_NAME "InputSettings"

enum {
    kIsVersion = 1,
    kIsBytes = 48,
    kIsOne = 0x10000,                       /* 1.0 as Fixed */
    kIsBaseGainMin = 0x4000, kIsBaseGainMax = 0x40000,
    kIsMaxGainMin = 0x10000, kIsMaxGainMax = 0x80000,
    kIsThresholdMin = 0x10000, kIsThresholdMax = 0x100000,
    kIsDelayMin = 6, kIsDelayMax = 120,     /* ticks; 0 is off */
    kIsRateMin = 1, kIsRateMax = 30,        /* ticks between repeats; 0 is off */
    kIsSlowDelayMin = 6, kIsSlowDelayMax = 120,
    kIsMkDelayMax = 120,
    kIsMkSpeedMin = 50, kIsMkSpeedMax = 800 /* pixels a second */
};

typedef struct {
    uint16_t version, generation;
    int32_t  baseGain, maxGain, threshold;  /* Fixed; the threshold is in pixels */
    uint16_t repeatDelay, repeatRate;
    uint16_t stickyOn, stickyBeep;
    uint16_t slowOn, slowClick, slowDelay;
    uint16_t mouseKeysOn, mouseKeysShortcut, mouseKeysDelay, mouseKeysSpeed;
    uint16_t reserved[5];
} InputSettings;

typedef char is_size_check[sizeof(InputSettings) == kIsBytes ? 1 : -1];

/* D11E4's mouse (gain 1 below 4 pixels, 2 - 4/m from there on), with key repeat; everything else off. */
static inline void is_defaults(InputSettings *s)
{
    int i;
    s->version = kIsVersion;
    s->generation = 0;
    s->baseGain = kIsOne;
    s->maxGain = 2 * kIsOne;
    s->threshold = 4 * kIsOne;
    s->repeatDelay = 30;
    s->repeatRate = 4;
    s->stickyOn = 0;
    s->stickyBeep = 0;
    s->slowOn = 0;
    s->slowClick = 0;
    s->slowDelay = 30;
    s->mouseKeysOn = 0;
    s->mouseKeysShortcut = 0;
    s->mouseKeysDelay = 15;
    s->mouseKeysSpeed = 300;
    for (i = 0; i < 5; i++)
        s->reserved[i] = 0;
}

static inline int32_t is_clamp(int32_t v, int32_t low, int32_t high)
{
    return v < low ? low : v > high ? high : v;
}

static inline void is_clamp_all(InputSettings *s)
{
    s->version = kIsVersion;
    s->baseGain = is_clamp(s->baseGain, kIsBaseGainMin, kIsBaseGainMax);
    s->maxGain = is_clamp(s->maxGain, kIsMaxGainMin, kIsMaxGainMax);
    s->threshold = is_clamp(s->threshold, kIsThresholdMin, kIsThresholdMax);
    if (s->repeatDelay != 0)
        s->repeatDelay = (uint16_t)is_clamp(s->repeatDelay, kIsDelayMin, kIsDelayMax);
    if (s->repeatRate != 0)
        s->repeatRate = (uint16_t)is_clamp(s->repeatRate, kIsRateMin, kIsRateMax);
    s->stickyOn = (uint16_t)(s->stickyOn != 0);
    s->stickyBeep = (uint16_t)(s->stickyBeep != 0);
    s->slowOn = (uint16_t)(s->slowOn != 0);
    s->slowClick = (uint16_t)(s->slowClick != 0);
    s->slowDelay = (uint16_t)is_clamp(s->slowDelay, kIsSlowDelayMin, kIsSlowDelayMax);
    s->mouseKeysOn = (uint16_t)(s->mouseKeysOn != 0);
    s->mouseKeysShortcut = (uint16_t)(s->mouseKeysShortcut != 0);
    s->mouseKeysDelay = (uint16_t)is_clamp(s->mouseKeysDelay, 0, kIsMkDelayMax);
    s->mouseKeysSpeed = (uint16_t)is_clamp(s->mouseKeysSpeed, kIsMkSpeedMin, kIsMkSpeedMax);
}

#endif /* COPLAND_INPUT_SETTINGS_H */

#if defined(INPUT_SETTINGS_REGISTRY) && !defined(COPLAND_INPUT_SETTINGS_REGISTRY_H)
#define COPLAND_INPUT_SETTINGS_REGISTRY_H

typedef struct IsRegRef { uint32_t word[4]; } IsRegRef; /* RegEntryRef */

extern int32_t RegLookupEntry(uint32_t txn, const IsRegRef *root, const char *path, IsRegRef *entry);
extern int32_t RegGetProperty(uint32_t txn, const IsRegRef *entry, const char *name, uint32_t instance, void *value,
                              uint32_t *size);
extern int32_t RegSetProperty(uint32_t txn, const IsRegRef *entry, const char *name, uint32_t instance,
                              const void *value, uint32_t size);
extern int32_t RegCreateProperty(uint32_t txn, const IsRegRef *entry, const char *name, const void *value,
                                 uint32_t size, uint32_t options, void *instance);

/* A copy by bytes (may stand for any type), with no call of memcpy. */
static inline void is_copy(InputSettings *to, const InputSettings *from)
{
    const unsigned char *f = (const unsigned char *)from;
    unsigned char *t = (unsigned char *)to;
    uint32_t i;
    for (i = 0; i < kIsBytes; i++) {
        volatile unsigned char b = f[i];
        t[i] = b;
    }
}

/*
 * The settings; the defaults where the property is missing or not a record of this version. The result is
 * 0 unless the registry entry itself cannot be found (the defaults then too).
 */
static inline int32_t is_read(InputSettings *out)
{
    IsRegRef entry;
    InputSettings got;
    uint32_t size = kIsBytes;
    int32_t err;

    is_defaults(out);
    is_copy(&got, out);
    err = RegLookupEntry(0, 0, IS_ENTRY_PATH, &entry);
    if (err != 0)
        return err;
    if (RegGetProperty(0, &entry, IS_PROPERTY_NAME, 0, &got, &size) == 0 && size == kIsBytes &&
        got.version == kIsVersion) {
        is_clamp_all(&got);
        is_copy(out, &got);
    }
    return 0;
}

/* Writes *in, clamped, with the generation after the one that is there; makes the property if needed. */
static inline int32_t is_write(const InputSettings *in)
{
    IsRegRef entry;
    InputSettings old, s;
    int32_t err;
    err = RegLookupEntry(0, 0, IS_ENTRY_PATH, &entry);
    if (err != 0)
        return err;
    is_copy(&s, in);
    is_clamp_all(&s);
    (void)is_read(&old);
    s.generation = (uint16_t)(old.generation + 1u);
    err = RegSetProperty(0, &entry, IS_PROPERTY_NAME, 0, &s, kIsBytes);
    if (err != 0)
        err = RegCreateProperty(0, &entry, IS_PROPERTY_NAME, &s, kIsBytes, 0, 0);
    return err;
}

#endif /* INPUT_SETTINGS_REGISTRY */
