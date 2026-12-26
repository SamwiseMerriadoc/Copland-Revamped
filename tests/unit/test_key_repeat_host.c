/*
 * Host test of source/copland/system/key_repeat.h against a stand-in for the InputDevices library's two
 * calls, and without them.
 */
#include <stdio.h>
#include <string.h>

#include "../../source/copland/system/key_repeat.h"

static int gChecks, gFailures;
#define CHECK(x) do { gChecks++; if (!(x)) { gFailures++; printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static InputSettings g_library;
static int g_read_fails, g_write_fails, g_writes;

static int g_there = 1;

static int kr_library_there(void)
{
    return g_there;
}

static int32_t kr_library_get(InputSettings *out)
{
    if (g_read_fails)
        return -1;
    *out = g_library;
    return 0;
}

static int32_t kr_library_set(const InputSettings *in)
{
    if (g_write_fails)
        return -1;
    g_library = *in;
    is_clamp_all(&g_library);
    g_writes++;
    return 0;
}

int main(void)
{
    InputSettings s;
    char text[64];
    is_defaults(&g_library);
    g_there = 0;
    CHECK(!kr_read(&s) && !kr_set(&s, kKrRate, 2) && g_writes == 0);
    g_there = 1;
    g_library.repeatRate = 0;
    g_library.repeatDelay = 0;
    CHECK(kr_read(&s) && kr_stop(&s, kKrRate) == 0 && kr_stop(&s, kKrDelay) == 0);
    CHECK(kr_set(&s, kKrRate, 3) && s.repeatRate == 4 && s.repeatDelay == 0 && g_library.repeatRate == 4);
    g_library.stickyOn = 1; /* set by another panel meanwhile: kept */
    CHECK(kr_set(&s, kKrDelay, 4) && s.repeatDelay == 20 && s.stickyOn == 1 && s.repeatRate == 4);
    int n = kr_prefs(text, &s);
    CHECK(n > 0 && n < 64 && !memcmp(text, "keyrate=3", 9) && ip_stop(text, n, "keydelay", kIpStops) == 4);
    g_write_fails = 1;
    CHECK(!kr_set(&s, kKrRate, 1) && s.repeatRate == 4);
    g_write_fails = 0;
    g_read_fails = 1;
    CHECK(!kr_set(&s, kKrRate, 1) && !kr_read(&s) && g_library.repeatRate == 4);
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
