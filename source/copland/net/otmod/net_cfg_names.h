/*
 * net_cfg_names.h -- which STREAMS path a configuration stands for (pure functions: net_configurator.c, which runs inside Open Transport, and the
 * host tests in tests/net/otmod).  Freestanding C99, MSVC-clean, no library calls.
 *
 * ROUND 4 (live loop3 / loop3_quit, VERIFIED in the logs): OT calls OTSetupConfigurator's create() ONCE and reuses the configurator object for every
 * configuration it later asks the library to open: all three "NETTEST: obj CreateStream(slot4) args=0x02e7c604,..." lines of loop3_quit have the SAME
 * object (the one create() stored for the first claim, "tcp"), while the configuration (cfg) differs in its name field (cfg+52: "tcp", "tcp", "udp").
 * So the object's own index (struct NtObject.idx) is only the name of the FIRST claim; the name inside cfg is the authority.  Taking the object's index
 * made every OTOpenEndpoint("udp") open a TCP stream.
 */
#ifndef NET_CFG_NAMES_H
#define NET_CFG_NAMES_H

#include <stddef.h>
#include <stdint.h>

enum {
    NCFG_NAME_OFFSET = 52,        /* protocol name inside the configuration object (VERIFIED in Apple's) */
    NCFG_MAX_NAME = 31,
    NCFG_NNAMES = 6               /* index 0 is not a name */
};

/* the names this library may claim; index 0 is not a name. Only "nettest" is claimed unconditionally. */
static const char *const ncfg_names[NCFG_NNAMES] = { "", "nettest", "tcp", "udp", "rawip", "dnr" };

static int ncfg_same(const char *a, const char *b)
{
    while (*a != '\0' && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

/* 1..NCFG_NNAMES-1 = `name` is one of ncfg_names, 0 = not ours (NULL included) */
static int ncfg_index_of(const char *name)
{
    int i;
    if (name == NULL) return 0;
    for (i = 1; i < NCFG_NNAMES; i++)
        if (ncfg_same(name, ncfg_names[i])) return i;
    return 0;
}

/* copy the protocol name out of a configuration (cfg + NCFG_NAME_OFFSET) into out[NCFG_MAX_NAME + 1]: printable ASCII only, '%' and anything else -> '?',
 * so the log lines stay clean.  cfg == NULL gives "". */
static void ncfg_read_name(const void *cfg, char *out)
{
    int k = 0;
    if (cfg != NULL) {
        const char *src = (const char *)cfg + NCFG_NAME_OFFSET;
        for (k = 0; k < NCFG_MAX_NAME && src[k] != '\0'; k++) {
            unsigned char c = (unsigned char)src[k];
            out[k] = (c >= 0x20 && c < 0x7F && c != '%') ? (char)c : '?';
        }
    }
    out[k] = '\0';
}

/* where a path index came from */
enum { NCFG_BY_CFG = 1, NCFG_BY_SELF = 2, NCFG_BY_DEFAULT = 3 };

/* The STREAMS path index (1..5) for CreateStream: the name in the configuration if it is one of ours, else the object's own index when that is 1..5,
 * else "nettest" (1; what the first configurator did).  `cfg_name` may be NULL (no configuration); `self_idx` is whatever the object says (garbage is fine). */
static int ncfg_path_index(const char *cfg_name, uint32_t self_idx, int *by)
{
    int i = ncfg_index_of(cfg_name);
    if (i != 0) { if (by != NULL) *by = NCFG_BY_CFG; return i; }
    if (self_idx >= 1u && self_idx < (uint32_t)NCFG_NNAMES) { if (by != NULL) *by = NCFG_BY_SELF; return (int)self_idx; }
    if (by != NULL) *by = NCFG_BY_DEFAULT;
    return 1;
}

#endif /* NET_CFG_NAMES_H */
