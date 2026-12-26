/* ---------------------------------------------------------------------------------------------------
 * key_repeat.h: the two sliders of Keyboard, "Key Repeat Rate" and "Delay Until Repeat".
 *
 * The settings are the InputDevices library's (input_settings.h). The panel looks its two calls up while it
 * runs, so that it opens on a disk whose library has not got them; the sliders are then greyed. The stops and
 * the text of "Keyboard Preferences" are input_prefs.h's.
 *
 * Plain C99, no Toolbox types.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_KEY_REPEAT_H
#define COPLAND_KEY_REPEAT_H

#include <stdint.h>

#include "input_prefs.h"

/* The includer's three: whether the library has both calls, and InputDevGetSettings and
 * InputDevSetSettings (called only when it has). No pointers to them are kept, so that the program needs no
 * relocation of its own code. */
static int kr_library_there(void);
static int32_t kr_library_get(InputSettings *out);
static int32_t kr_library_set(const InputSettings *in);

enum { kKrRate, kKrDelay, kKrSliders };

/* A copy by bytes, with no call of memcpy (the programs import none). */
static inline void kr_copy(InputSettings *to, const InputSettings *from)
{
    const unsigned char *f = (const unsigned char *)from;
    unsigned char *t = (unsigned char *)to;
    for (int i = 0; i < kIsBytes; i++) {
        volatile unsigned char b = f[i];
        t[i] = b;
    }
}

/* The settings; 1 when they could be read. */
static inline int kr_read(InputSettings *s)
{
    return kr_library_there() && kr_library_get(s) == 0;
}

/* The stop a slider shows: 0 is Off. */
static inline int kr_stop(const InputSettings *s, int slider)
{
    return slider == kKrRate ? ip_key_stop(kIpKeyRate, s->repeatRate) : ip_key_stop(kIpKeyDelay, s->repeatDelay);
}

/* Asks for one slider at `stop`, leaving the rest as it is now. 1 when the library took it; *s is then what
 * it holds. On 0, *s is unchanged. */
static inline int kr_set(InputSettings *s, int slider, int stop)
{
    InputSettings want, got;
    if (!kr_read(&want))
        return 0;
    if (slider == kKrRate)
        want.repeatRate = kIpKeyRate[stop];
    else
        want.repeatDelay = kIpKeyDelay[stop];
    if (kr_library_set(&want) != 0 || kr_library_get(&got) != 0)
        return 0;
    kr_copy(s, &got);
    return 1;
}

/* The text of "Keyboard Preferences" for these settings; out has 64 bytes. The length. */
static inline int kr_prefs(char *out, const InputSettings *s)
{
    return ip_format_keyboard(out, kr_stop(s, kKrRate), kr_stop(s, kKrDelay));
}

#endif /* COPLAND_KEY_REPEAT_H */
