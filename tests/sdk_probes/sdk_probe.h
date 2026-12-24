/*
 * sdk_probe.h -- what the step 0 test programs of the developer kit share (Copland D11E4): basic types
 * and a small text buffer. No calls into the system here.
 */
#ifndef SDK_PROBE_H
#define SDK_PROBE_H

#include <stdint.h>

typedef int16_t OSErr;
typedef int32_t OSStatus;
typedef uint8_t Boolean;

#define FOURCC(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

/* One log line, built without the C library. */
typedef struct {
    char text[192];
    uint32_t len;
} Line;

static inline void line_str(Line *l, const char *s)
{
    while (*s && l->len < sizeof l->text - 2)
        l->text[l->len++] = *s++;
}

static inline void line_dec(Line *l, int32_t v)
{
    char d[12];
    uint32_t u = v < 0 ? (uint32_t)0 - (uint32_t)v : (uint32_t)v;
    int n = 0;
    do {
        d[n++] = (char)('0' + u % 10u);
        u /= 10u;
    } while (u);
    if (v < 0)
        line_str(l, "-");
    while (n && l->len < sizeof l->text - 2)
        l->text[l->len++] = d[--n];
}

static inline void line_hex(Line *l, uint32_t v)
{
    static const char digits[] = "0123456789ABCDEF";
    line_str(l, "0x");
    for (int s = 28; s >= 0; s -= 4)
        if (l->len < sizeof l->text - 2)
            l->text[l->len++] = digits[(v >> s) & 15u];
}

#endif /* SDK_PROBE_H */
