/*
 * port_copland_time.c -- clock and boot seed on the Copland PowerPC target. NOT built on the host.
 *
 * Imports (Copland Timing library, names as other project code imports them):
 *   void UpTime(AbsoluteTime *now)                           -- source/copland/system/power_server.c:83,
 *                                                               input_devices_library.c:24 (result by address)
 *   void AddDurationToAbsolute(AbsoluteTime *result, int32_t duration, uint32_t hi, uint32_t lo)
 *                                                            -- power_server.c:84 (duration in milliseconds)
 * No nanosecond conversion call is imported anywhere in the project yet, so the unit of UpTime is
 * measured at the first call: AddDurationToAbsolute(0 + 1000 ms) gives "absolute units per
 * second" (HYPOTHESIS that a positive Duration is milliseconds, as it is in power_server.c; the
 * first measurement on a machine must confirm the clock runs at the right speed).
 * 64-bit divisions are done by our own routine: the freestanding build has no libgcc __udivdi3.
 */
#include <stdint.h>

#include "net_port.h"

typedef struct NetAbsoluteTime { uint32_t hi, lo; } NetAbsoluteTime;

extern void UpTime(NetAbsoluteTime *now);
extern void AddDurationToAbsolute(NetAbsoluteTime *result, int32_t duration, uint32_t hi, uint32_t lo);

static int      g_started;
static uint64_t g_base;        /* UpTime at first call, absolute units */
static uint32_t g_units_per_ms;

/* q = n / d by shift and subtract; d != 0. 64 iterations: only called a few times per frame at most. */
static uint64_t div64_32(uint64_t n, uint32_t d)
{
    uint64_t q = 0, r = 0;
    int i;
    for (i = 63; i >= 0; i--) {
        r = (r << 1) | ((n >> i) & 1u);
        if (r >= d) {
            r -= d;
            q |= (uint64_t)1 << i;
        }
    }
    return q;
}

static uint64_t abs_now(void)
{
    NetAbsoluteTime t;
    UpTime(&t);
    return ((uint64_t)t.hi << 32) | t.lo;
}

static void start(void)
{
    NetAbsoluteTime one_second;
    uint64_t u;
    AddDurationToAbsolute(&one_second, 1000, 0, 0);
    u = ((uint64_t)one_second.hi << 32) | one_second.lo;
    g_units_per_ms = (uint32_t)div64_32(u, 1000u);
    if (g_units_per_ms == 0)
        g_units_per_ms = 1;
    g_base = abs_now();
    g_started = 1;
}

uint64_t net_port_micros64(void)
{
    uint64_t d;
    if (!g_started)
        start();
    d = abs_now() - g_base;
    return div64_32(d * 1000u, g_units_per_ms);
}

uint32_t net_port_micros(void) { return (uint32_t)net_port_micros64(); }
uint32_t net_port_millis(void) { return (uint32_t)div64_32(net_port_micros64(), 1000u); }

void net_port_copland_seed(const uint8_t mac[6], uint32_t rtc_seconds)
{
    uint8_t buf[6 + 4 + 4 * 8];
    unsigned i;
    int k;
    net_port_set_machine_id(mac);
    for (i = 0; i < 6; i++)
        buf[i] = mac[i];
    for (k = 0; k < 4; k++)
        buf[6 + k] = (uint8_t)(rtc_seconds >> (8 * k));
    for (k = 0; k < 4; k++) {           /* four UpTime reads, separated by the work of the loop itself */
        uint64_t t = abs_now();
        unsigned j;
        for (j = 0; j < 8; j++)
            buf[10 + 8 * k + j] = (uint8_t)(t >> (8 * j));
    }
    /* 8 bits: 4 for the clock seconds (boot time is roughly known), 4 for the UpTime jitter.
     * The MAC and addresses are mixed but earn nothing: an attacker on the LAN sees the MAC. */
    net_port_entropy_mix_credit(buf, sizeof buf, 8);
}
