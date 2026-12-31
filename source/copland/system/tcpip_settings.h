/* ---------------------------------------------------------------------------------------------------
 * tcpip_settings.h: the logic behind the TCP/IP control panel, apart from the window: the settings file, the
 * checks of typed values, the panel's state from what the network stack reports (IFACE_GET), connect and
 * disconnect through a backend and the list of error texts. (There is no connection log: owner decision 2026-12-25.)
 *
 * Header only, portable C99 (no panel kit, no Toolbox, no ns_abi.h), so a host test can run all of it. The
 * guest side later supplies the backend (control stream "rawip" + I_LINK, the "dnr" stream for IFACE_GET,
 * see the network plan); the window code comes with batch 20's panel kit.
 *
 * Decisions this follows (owner, 2026-12-23/24): TCP/IP is OFF on a fresh install; the address comes by DHCP
 * unless typed; the Mac's name is NEVER sent (so the file has no host name key and the logic has no place for
 * one); at most two name servers, none built in; NO connection log is kept (owner, 2026-12-25: "Nix the log file"). The texts below are PROPOSALS: new texts are shown to the owner before they ship. They are
 * messages and labels, not help texts (help texts are written by a human only).
 *
 * The file "TCP/IP Preferences" is lines of  key=value  ended by CR (CR LF and LF are read too):  (written with connect= LAST, see tc_format)
 *     connect=off|ethernet     which port "Connect via" names (default off)
 *     configure=dhcp|manual    (default dhcp)
 *     address=a.b.c.d  mask=a.b.c.d  router=a.b.c.d      only used when configure=manual
 *     dns=a.b.c.d              up to two lines
 *     search=name              up to three lines
 *     load=always|whenneeded   (default always: the module is loaded at start-up)
 * Unknown keys and bad values are skipped and counted (tc_parse returns the count); a missing file is the defaults.
 *
 * DAMAGE (round 55, power cut): sf_write replaces the file in place (SetEOF(0), one write), so a cut can leave the first k bytes of the NEW text
 * followed by the tail of the OLD one (the catalog may still hold the old length). Two rules make such a file read as connect=off (and the other
 * settings as the defaults) instead of a mixture:
 *   1. a second line of a single-valued key (connect, configure, address, mask, router, load) is damage. (dns= and search= may repeat, up to their limits.)
 *   2. the format written now begins with the line "format=2" and ends with "end=<n>:<crc>": n = the number of bytes before that line, crc = the CRC-32
 *      of those bytes as 8 lower-case hex digits. A file that begins with "format=2" is read only if that end line is there, is the first "end=" line
 *      and is right; everything behind it is ignored. Else damage. A file whose first byte is 'f' but whose first line is not "format=2" is damage too
 *      (no key starts with 'f'; it is the front of "format=2" written over the front of an older text). Files without the "format=2" line
 *      (older ones, hand-made ones) are read as before.
 * (tests/unit/test_tcpip_torn_host.c: every mix new[0..k) + old[k..) of two files; tests/unit/test_tcpip_prefix_host.c: every prefix.)
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_TCPIP_SETTINGS_H
#define COPLAND_TCPIP_SETTINGS_H

#include <stddef.h>
#include <stdint.h>

#define TC_PREFS_NAME "\x12" "TCP/IP Preferences"   /* a Pascal string, in the Preferences folder */
#define TC_MAX_DNS 2
#define TC_MAX_SEARCH 3
#define TC_NAME_MAX 63

#ifndef TC_FN
#define TC_FN static inline
#endif

enum { TC_CONNECT_OFF = 0, TC_CONNECT_ETHERNET = 1 };
enum { TC_CONFIGURE_DHCP = 0, TC_CONFIGURE_MANUAL = 1 };
enum { TC_LOAD_ALWAYS = 0, TC_LOAD_WHEN_NEEDED = 1 };

typedef struct TcSettings {
    int      connect;                        /* TC_CONNECT_x */
    int      configure;                      /* TC_CONFIGURE_x */
    uint32_t address, mask, router;          /* host order; manual only */
    uint32_t dns[TC_MAX_DNS];                /* 0 = none */
    int      nsearch;
    char     search[TC_MAX_SEARCH][TC_NAME_MAX + 1];
    int      load;                           /* TC_LOAD_x */
} TcSettings;

/* ------------------------------------------------------------------------------------------- errors and their texts */
enum {
    TC_OK = 0,
    TC_E_NO_ETHERNET,       /* the Mac has no Ethernet port that works */
    TC_E_NO_LINK,           /* the cable is not connected */
    TC_E_ADDRESS,           /* the IP address is not usable */
    TC_E_MASK,              /* the subnet mask is not usable */
    TC_E_ROUTER,            /* the router is not on the Mac's network */
    TC_E_DNS,               /* a name server address is not usable */
    TC_E_SEARCH,            /* a search domain name is not usable */
    TC_E_DHCP_TIMEOUT,      /* nobody answered the request for an address */
    TC_E_CONFLICT,          /* another computer already has the address */
    TC_E_START,             /* the TCP/IP software could not be started */
    TC_E_STOP,              /* ... could not be stopped */
    TC_E_BUSY,              /* a change is going on */
    TC_E_STOPPED,           /* the program that holds TCP/IP on is gone: the panel shows the true state and can start it again */
    TC_E_LAST
};

/* The list, in the order of the enum above. PROPOSAL, not approved. */
TC_FN const char *tc_error_text(int e)
{
    static const char *const text[TC_E_LAST] = {
        "",
        "No Ethernet connection is available on this Mac.",
        "The Ethernet cable is not connected.",
        "The IP address is not valid.",
        "The subnet mask is not valid.",
        "The router address is not on the same network as the IP address.",
        "A name server address is not valid.",
        "A search domain name is not valid.",
        "No DHCP server answered. TCP/IP has no address.",
        "Another computer on the network already uses this address.",
        "TCP/IP could not be started.",
        "TCP/IP could not be stopped.",
        "A change is already going on. Try again in a moment.",
        "TCP/IP stopped. It can be started again."
    };
    return e >= 0 && e < TC_E_LAST ? text[e] : text[TC_E_START];
}

/* ------------------------------------------------------------------------------------------- numbers and names */
/* "a.b.c.d": four decimal numbers 0..255, no sign, no space, no leading zeros beyond a single "0" ("010" is refused: it is read as octal by some programs). 1 = ok. */
TC_FN int tc_parse_ip(const char *s, size_t n, uint32_t *out)
{
    uint32_t v = 0;
    size_t i = 0;
    int part;
    for (part = 0; part < 4; part++) {
        uint32_t x = 0;
        size_t start = i;
        while (i < n && s[i] >= '0' && s[i] <= '9') {
            x = x * 10u + (uint32_t)(s[i] - '0');
            if (x > 255u)
                return 0;
            i++;
        }
        if (i == start || (i - start > 1 && s[start] == '0'))
            return 0;
        v = (v << 8) | x;
        if (part < 3) {
            if (i >= n || s[i] != '.')
                return 0;
            i++;
        }
    }
    if (i != n)
        return 0;
    *out = v;
    return 1;
}

/* out: at least 16 bytes. Returns the length. */
TC_FN int tc_format_ip(char *out, uint32_t ip)
{
    int at = 0, part;
    for (part = 3; part >= 0; part--) {
        uint32_t x = (ip >> (8 * part)) & 255u;
        if (x >= 100u)
            out[at++] = (char)('0' + x / 100u);
        if (x >= 10u)
            out[at++] = (char)('0' + (x / 10u) % 10u);
        out[at++] = (char)('0' + x % 10u);
        if (part)
            out[at++] = '.';
    }
    out[at] = '\0';
    return at;
}

/* Host names as the stack takes them (letters, digits, "-", "."), 1..TC_NAME_MAX characters, no empty label. */
TC_FN int tc_name_ok(const char *s, size_t n)
{
    size_t i;
    if (n == 0 || n > TC_NAME_MAX || s[0] == '.' || s[n - 1] == '.')
        return 0;
    for (i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '.'))
            return 0;
        if (c == '.' && i && s[i - 1] == '.')
            return 0;
    }
    return 1;
}

/* The same rules as the stack's SET_ADDR (ns_eth.c: unicast_host, addr_ok, dns_ok); tests/net/stack ns_eth_tests 5d compares them one by one. */
TC_FN int tc_unicast_host(uint32_t ip)
{
    uint32_t top = ip >> 24;
    return top != 0u && top != 127u && top < 224u;
}
TC_FN int tc_mask_ok(uint32_t mask)
{
    uint32_t inv = ~mask;
    return mask >= 0x80000000u && mask <= 0xFFFFFFFCu && (inv & (inv + 1u)) == 0u;     /* contiguous, /1../30 */
}
TC_FN int tc_address_ok(uint32_t ip, uint32_t mask)
{
    uint32_t inv = ~mask;
    return tc_unicast_host(ip) && tc_mask_ok(mask) && (ip & inv) != 0u && (ip & inv) != inv;
}
TC_FN int tc_router_ok(uint32_t ip, uint32_t mask, uint32_t gw)
{
    uint32_t inv = ~mask;
    if (gw == 0u)
        return 1;                                                                        /* no router is allowed */
    return (gw & mask) == (ip & mask) && gw != ip && (gw & inv) != 0u && (gw & inv) != inv;
}

/* What Apply may send: TC_OK or the first error found (address, mask, router, name servers, search names). Only a manual configuration has an address to check. */
TC_FN int tc_validate(const TcSettings *s)
{
    int i;
    if (s->configure == TC_CONFIGURE_MANUAL) {
        if (!tc_unicast_host(s->address))
            return TC_E_ADDRESS;
        if (!tc_mask_ok(s->mask))
            return TC_E_MASK;
        if (!tc_address_ok(s->address, s->mask))
            return TC_E_ADDRESS;
        if (!tc_router_ok(s->address, s->mask, s->router))
            return TC_E_ROUTER;
    }
    for (i = 0; i < TC_MAX_DNS; i++)
        if (s->dns[i] != 0u && !tc_unicast_host(s->dns[i]))
            return TC_E_DNS;
    if (s->nsearch < 0 || s->nsearch > TC_MAX_SEARCH)
        return TC_E_SEARCH;
    for (i = 0; i < s->nsearch; i++) {
        size_t n = 0;
        while (n <= TC_NAME_MAX && s->search[i][n])
            n++;
        if (!tc_name_ok(s->search[i], n))
            return TC_E_SEARCH;
    }
    return TC_OK;
}

/* ------------------------------------------------------------------------------------------- the file */
TC_FN void tc_defaults(TcSettings *s)
{
    size_t i;
    unsigned char *p = (unsigned char *)s;
    for (i = 0; i < sizeof *s; i++)
        p[i] = 0;
    s->connect = TC_CONNECT_OFF;                 /* a fresh Mac has the network off (owner, 2026-12-24) */
    s->configure = TC_CONFIGURE_DHCP;
    s->load = TC_LOAD_ALWAYS;
}

TC_FN int tc_eq(const char *s, size_t n, const char *word)
{
    size_t k = 0;
    while (word[k] && k < n && s[k] == word[k])
        k++;
    return word[k] == '\0' && k == n;
}

TC_FN int tc_has_prefix(const char *line, size_t n, const char *key, size_t *value_at)
{
    size_t k = 0;
    while (key[k]) {
        if (k >= n || line[k] != key[k])
            return 0;
        k++;
    }
    *value_at = k;
    return 1;
}

/* CRC-32 (IEEE 802.3, reflected, as zlib) of buf[0..n); bitwise, no table: the panel and the start-up program have no C library */
TC_FN uint32_t tc_crc32(const char *buf, size_t n)
{
    uint32_t crc = 0xFFFFFFFFu;
    size_t i;
    int b;
    for (i = 0; i < n; i++) {
        crc ^= (uint32_t)(unsigned char)buf[i];
        for (b = 0; b < 8; b++)
            crc = (crc & 1u) ? (crc >> 1) ^ 0xEDB88320u : (crc >> 1);
    }
    return ~crc;
}

/* the line "end=<n>:<crc>" (value = line + v, length len) names the n bytes before it (at = its offset in the file) and their CRC-32: 1 = right */
TC_FN int tc_end_ok(const char *buf, size_t at, const char *val, size_t len)
{
    size_t i = 0, digits = 0, k;
    uint32_t claim = 0u, want = 0u;
    while (i < len && val[i] >= '0' && val[i] <= '9' && digits < 6) { claim = claim * 10u + (uint32_t)(val[i] - '0'); i++; digits++; }
    if (digits == 0 || i >= len || val[i] != ':' || len - i - 1 != 8u || claim != (uint32_t)at)
        return 0;
    for (k = 0; k < 8; k++) {
        char c = val[i + 1 + k];
        uint32_t d;
        if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') d = (uint32_t)(c - 'a') + 10u;
        else return 0;
        want = (want << 4) | d;
    }
    return want == tc_crc32(buf, at);
}

/* buf[0..n): the file. s must hold the defaults (or an older state) already. Returns the number of lines skipped (unknown key, bad value, too many). 0 = a clean file. */
TC_FN int tc_parse(const char *buf, size_t n, TcSettings *s)
{
    size_t i = 0;
    int bad = 0, ndns = 0, damaged = 0, v2 = 0, end_ok = 0;
    unsigned seen = 0u;                            /* one bit per single-valued key: a second line of one is damage */
    s->nsearch = 0;
    {   size_t e = 0;
        while (e < n && buf[e] != '\r' && buf[e] != '\n')
            e++;
        v2 = tc_eq(buf, e, "format=2");            /* the first line of the current format */
        if (!v2 && n > 0 && buf[0] == 'f')         /* no key of any format starts with 'f': this is the front of "format=2" torn off, with the rest of an older text behind it */
            damaged = 1, bad++;
    }
    while (i < n) {
        size_t start = i, end, v;
        const char *line;
        while (i < n && buf[i] != '\r' && buf[i] != '\n')
            i++;
        end = i;
        while (i < n && (buf[i] == '\r' || buf[i] == '\n'))
            i++;
        line = buf + start;
        end -= start;                              /* the line's length */
        if (end == 0)
            continue;
        if (v2 && start == 0)
            continue;                              /* "format=2" itself */
        if (v2 && tc_has_prefix(line, end, "end=", &v)) {
            end_ok = tc_end_ok(buf, start, line + v, end - v);
            break;                                 /* the verified text ends here; what follows (the tail of an older, longer file) is not read */
        }
#define TC_ONCE(bit) if (seen & (bit)) { damaged = 1; bad++; continue; } else seen |= (bit)      /* a plain if/else: `continue` must reach the while loop */
        if (tc_has_prefix(line, end, "connect=", &v)) {
            TC_ONCE(1u);
            if (tc_eq(line + v, end - v, "off")) s->connect = TC_CONNECT_OFF;
            else if (tc_eq(line + v, end - v, "ethernet")) s->connect = TC_CONNECT_ETHERNET;
            else bad++;
        } else if (tc_has_prefix(line, end, "configure=", &v)) {
            TC_ONCE(2u);
            if (tc_eq(line + v, end - v, "dhcp")) s->configure = TC_CONFIGURE_DHCP;
            else if (tc_eq(line + v, end - v, "manual")) s->configure = TC_CONFIGURE_MANUAL;
            else bad++;
        } else if (tc_has_prefix(line, end, "address=", &v)) {
            TC_ONCE(4u);
            if (!tc_parse_ip(line + v, end - v, &s->address)) bad++;
        } else if (tc_has_prefix(line, end, "mask=", &v)) {
            TC_ONCE(8u);
            if (!tc_parse_ip(line + v, end - v, &s->mask)) bad++;
        } else if (tc_has_prefix(line, end, "router=", &v)) {
            TC_ONCE(16u);
            if (!tc_parse_ip(line + v, end - v, &s->router)) bad++;
        } else if (tc_has_prefix(line, end, "dns=", &v)) {
            uint32_t ip;
            if (ndns < TC_MAX_DNS && tc_parse_ip(line + v, end - v, &ip)) s->dns[ndns++] = ip;
            else bad++;
        } else if (tc_has_prefix(line, end, "search=", &v)) {
            if (s->nsearch < TC_MAX_SEARCH && tc_name_ok(line + v, end - v)) {
                size_t k;
                for (k = 0; k < end - v; k++)
                    s->search[s->nsearch][k] = line[v + k];
                s->search[s->nsearch][end - v] = '\0';
                s->nsearch++;
            } else bad++;
        } else if (tc_has_prefix(line, end, "load=", &v)) {
            TC_ONCE(32u);
            if (tc_eq(line + v, end - v, "always")) s->load = TC_LOAD_ALWAYS;
            else if (tc_eq(line + v, end - v, "whenneeded")) s->load = TC_LOAD_WHEN_NEEDED;
            else bad++;
        } else
            bad++;
    }
#undef TC_ONCE
    if (v2 && !end_ok) { damaged = 1; bad++; }     /* a file of the current format that does not end in its right end line was not written completely */
    if (damaged) {                                 /* nothing of a damaged file is trusted: the defaults, and connect=off */
        tc_defaults(s);
        s->connect = TC_CONNECT_OFF;
    }
    return bad;
}

/* A file that is read leaves a configuration the panel can show: a manual configuration with bad numbers goes back to DHCP (and is counted as one more problem). */
TC_FN int tc_load(const char *buf, size_t n, TcSettings *s)
{
    int bad;
    tc_defaults(s);
    bad = tc_parse(buf, n, s);
    if (tc_validate(s) != TC_OK) {
        TcSettings d;
        int connect_kept = s->connect, load_kept = s->load;
        tc_defaults(&d);
        {   /* a byte copy: a struct assignment would call memcpy, which a panel without the C library does not have */
            size_t k;
            for (k = 0; k < sizeof d; k++)
                ((unsigned char *)s)[k] = ((const unsigned char *)&d)[k];
            s->connect = connect_kept;
            s->load = load_kept;
        }
        bad++;
    }
    return bad;
}

/* a byte copy (a struct assignment would call memcpy, which a program without the C library does not have) */
TC_FN void tc_copy(TcSettings *to, const TcSettings *from)
{
    size_t k;
    if (to == from) return;
    for (k = 0; k < sizeof *to; k++)
        ((unsigned char *)to)[k] = ((const unsigned char *)from)[k];
}

TC_FN size_t tc_put(char *out, size_t at, const char *text)
{
    while (*text)
        out[at++] = *text++;
    return at;
}

TC_FN size_t tc_put_dec(char *out, size_t at, uint32_t v)
{
    char d[11];
    int n = 0;
    do { d[n++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (n)
        out[at++] = d[--n];
    return at;
}

/* Round 55: the text now begins with "format=2" and ends with an end line "end=<n>:<crc>" (see DAMAGE at the top): a prefix never has the end line, and a mix of the first bytes of this text with the rest of an older one fails the CRC.
 * Power cut: sf_write replaces the file in place, so a cut can leave any PREFIX of this text. "connect=" is therefore the
 * LAST line: a prefix that lacks it reads as connect=off (nothing starts, the user switches it on again), and a prefix that
 * has it (the line end may be missing: the loader does not need it) is the whole file. Before this order (connect first) a
 * prefix such as "connect=ethernet\rconfigure=manual\r" started DHCP although the file said manual (tests/unit/test_tcpip_prefix_host.c).
 * Files written earlier (connect first) still load as before. */
/* out: TC_FORMAT_MAX bytes. Returns the length. Only keys that matter are written (manual numbers only with configure=manual). */
#define TC_FORMAT_MAX 512
TC_FN size_t tc_format(char *out, const TcSettings *s)
{
    size_t at = 0;
    int i, sh;
    uint32_t crc;
    char ip[20];
    at = tc_put(out, at, "format=2\r");                                                              /* the current format: see the DAMAGE note at the top */
    at = tc_put(out, at, s->configure == TC_CONFIGURE_MANUAL ? "configure=manual\r" : "configure=dhcp\r");
    if (s->configure == TC_CONFIGURE_MANUAL) {
        (void)tc_format_ip(ip, s->address); at = tc_put(out, at, "address="); at = tc_put(out, at, ip); out[at++] = '\r';
        (void)tc_format_ip(ip, s->mask);    at = tc_put(out, at, "mask=");    at = tc_put(out, at, ip); out[at++] = '\r';
        if (s->router) { (void)tc_format_ip(ip, s->router); at = tc_put(out, at, "router="); at = tc_put(out, at, ip); out[at++] = '\r'; }
    }
    for (i = 0; i < TC_MAX_DNS; i++)
        if (s->dns[i]) { (void)tc_format_ip(ip, s->dns[i]); at = tc_put(out, at, "dns="); at = tc_put(out, at, ip); out[at++] = '\r'; }
    for (i = 0; i < s->nsearch && i < TC_MAX_SEARCH; i++) { at = tc_put(out, at, "search="); at = tc_put(out, at, s->search[i]); out[at++] = '\r'; }
    at = tc_put(out, at, s->load == TC_LOAD_WHEN_NEEDED ? "load=whenneeded\r" : "load=always\r");
    at = tc_put(out, at, s->connect == TC_CONNECT_ETHERNET ? "connect=ethernet\r" : "connect=off\r");   /* the last setting on purpose (power cut): see below */
    crc = tc_crc32(out, at);
    {   uint32_t len = (uint32_t)at;                                                                /* the end line: the length (below 1000: the text fits one sector) and the CRC-32 of everything before it */
        at = tc_put(out, at, "end=");
        if (len >= 100u) out[at++] = (char)('0' + (len / 100u) % 10u);
        if (len >= 10u) out[at++] = (char)('0' + (len / 10u) % 10u);
        out[at++] = (char)('0' + len % 10u);
    }
    out[at++] = ':';
    for (sh = 28; sh >= 0; sh -= 4)
        out[at++] = "0123456789abcdef"[(crc >> sh) & 15u];
    out[at++] = '\r';
    out[at] = '\0';
    return at;
}

/* ------------------------------------------------------------------------------------------- state from the stack */
/* What IFACE_GET (and the last DHCP event) say: the same fields and flag values as ns_ifinfo / NS_IFF_x / NS_DHCP_x in net/stack/ns_abi.h (a test compares the numbers). */
#define TC_IFF_UP    0x01u
#define TC_IFF_LINK  0x02u
#define TC_IFF_DHCP  0x04u
#define TC_IFF_LEASE 0x08u
#define TC_IFF_SUSP  0x10u
#define TC_DHCP_BOUND       10u
#define TC_DHCP_BACKING_OFF 12u

typedef struct TcInfo {
    int      have;                          /* 0: no answer at all (the dnr stream could not be asked) */
    int      on;                            /* the module says a control stream is open (STATUS_GET word 3); 0 while have = 1: TCP/IP is not on */
    uint32_t flags, ip, mask, gw, dns0, dns1, lease_s;
    uint8_t  mac[6];
    uint16_t mtu;
    uint32_t dhcp_state;                    /* last NS_DHCP_x seen, 0 = none */
    uint32_t holder_state;                  /* what the holder program last said (STATUS_GET): 0 none, 1 starting, 2 running, 3 sleeping, 4 failed */
    uint32_t holder_error;                  /* TC_E_x when holder_state is 4 */
} TcInfo;
/* holder_error with holder_state 0 after the module switched TCP/IP off because the holder program stopped; must equal DNRC_HE_HELPER_GONE (dnrcalls.h; a host test checks it) */
#define TC_HE_HELPER_GONE 0x4F30u
#define TC_HE_CLOSING     0x4F31u       /* = DNRC_HE_CLOSING */
#define TC_HE_ACK_GONE    0x4F32u       /* = DNRC_HE_ACK_GONE */
enum { TC_HS_NONE = 0, TC_HS_STARTING = 1, TC_HS_RUNNING = 2, TC_HS_SLEEPING = 3, TC_HS_FAILED = 4 };

enum { TC_STATE_OFF = 0, TC_STATE_STARTING, TC_STATE_CONNECTED, TC_STATE_NO_LINK, TC_STATE_FAILED, TC_STATE_SLEEPING };

typedef struct TcView {
    int state;                              /* TC_STATE_x */
    int error;                              /* TC_E_x when state is FAILED or NO_LINK, else TC_OK */
    int can_connect, can_disconnect;        /* which button is active */
    int fields_editable;                    /* the address fields can be typed in: manual configuration and off */
} TcView;

#define TC_START_WAIT_S 10u                 /* after Connect: the holder shows itself within this time, or the start failed */
#define TC_DHCP_WAIT_S 45u                  /* DISCOVER, offer, request and the address check take about 10 s; later than this there is no server (proposal) */

/* The panel's picture: `wanted_on` is what the user asked for (Connect via not Off and Apply done); elapsed_s = seconds since the switch-on. */
TC_FN void tc_view_seen(const TcSettings *s, const TcInfo *i, int wanted_on, uint32_t elapsed_s, int seen, TcView *v)
{
    int holder_live = i->have && (i->holder_state == TC_HS_STARTING || i->holder_state == TC_HS_RUNNING || i->holder_state == TC_HS_SLEEPING);
    int eff_on = wanted_on || (i->have && (i->on || holder_live));       /* a holder started at start-up counts, also for a panel that was just opened */
    v->error = TC_OK;
    v->fields_editable = s->configure == TC_CONFIGURE_MANUAL && !eff_on;
    if (wanted_on && !holder_live && !(i->have && i->on) && !(i->have && (i->holder_state == TC_HS_FAILED || i->holder_error == TC_HE_HELPER_GONE))) {
        if (elapsed_s < TC_START_WAIT_S) {                              /* just switched on: the holder is not seen yet (switch_on does not wait) */
            v->state = TC_STATE_STARTING; v->can_connect = 0; v->can_disconnect = 1; return;
        }
        if (!i->have) { v->state = TC_STATE_FAILED; v->error = seen ? TC_E_STOPPED : TC_E_START; v->can_connect = 1; v->can_disconnect = 0; return; }   /* silent module: never seen up = could not start; seen up before = it went away */
    }
    if (i->have && !i->on) {                                            /* the control stream is not open: the holder program says why */
        if (i->holder_state == TC_HS_STARTING || i->holder_state == TC_HS_RUNNING) {          /* reading the disk, setting the address, linking: not "stopped" (RUNNING without the stream is the moment before it opens) */
            v->state = TC_STATE_STARTING; v->can_connect = 0; v->can_disconnect = 1; return;
        }
        if (i->holder_state == TC_HS_SLEEPING) { v->state = TC_STATE_SLEEPING; v->can_connect = 0; v->can_disconnect = 1; return; }
        if (wanted_on && i->holder_state == TC_HS_FAILED) {           /* it failed and said why: that reason is shown, never "stopped" */
            v->state = TC_STATE_FAILED; v->error = i->holder_error != 0u ? (int)i->holder_error : TC_E_START; v->can_connect = 1; v->can_disconnect = 0; return;
        }
        if (i->holder_state == TC_HS_NONE && i->holder_error == TC_HE_HELPER_GONE) {     /* the module itself says the holder stopped (record kept while anything keeps the module loaded): also for a panel opened afterwards */
            v->state = TC_STATE_FAILED; v->error = TC_E_STOPPED; v->can_connect = 1; v->can_disconnect = 0;
            return;
        }
        if (wanted_on) {                                                /* no holder and the module is off, but the panel was on: it went away (seen up before: STOPPED) or never came up (TC_E_START) */
            v->state = TC_STATE_FAILED; v->error = seen ? TC_E_STOPPED : TC_E_START; v->can_connect = 1; v->can_disconnect = 0;
            return;
        }
    }
    if (!eff_on || !i->have) {
        v->state = TC_STATE_OFF;
        v->can_connect = s->connect == TC_CONNECT_ETHERNET;
        v->can_disconnect = 0;
        return;
    }
    v->can_connect = 0;
    v->can_disconnect = 1;
    if (i->flags & TC_IFF_SUSP) { v->state = TC_STATE_SLEEPING; return; }
    if (!(i->flags & TC_IFF_LINK)) { v->state = TC_STATE_NO_LINK; v->error = TC_E_NO_LINK; return; }
    if ((i->flags & TC_IFF_UP) && i->ip != 0u) { v->state = TC_STATE_CONNECTED; return; }
    if (i->dhcp_state == TC_DHCP_BACKING_OFF) { v->state = TC_STATE_FAILED; v->error = TC_E_CONFLICT; return; }
    if (s->configure == TC_CONFIGURE_DHCP && elapsed_s >= TC_DHCP_WAIT_S) { v->state = TC_STATE_FAILED; v->error = TC_E_DHCP_TIMEOUT; return; }
    v->state = TC_STATE_STARTING;
}

/* tc_view for a caller without a session: the holder is taken to have been up. */
TC_FN void tc_view(const TcSettings *s, const TcInfo *i, int wanted_on, uint32_t elapsed_s, TcView *v)
{
    tc_view_seen(s, i, wanted_on, elapsed_s, 1, v);
}

/* One line for the status area. PROPOSAL, not approved. out: at least 96 bytes. */
TC_FN void tc_status_text(char *out, const TcView *v, const TcInfo *i)
{
    size_t at = 0;
    char ip[20];
    switch (v->state) {
    case TC_STATE_OFF:       at = tc_put(out, at, "TCP/IP is off."); break;
    case TC_STATE_STARTING:  at = tc_put(out, at, "Getting an address..."); break;
    case TC_STATE_SLEEPING:  at = tc_put(out, at, "TCP/IP is waiting for the Mac to wake up."); break;
    case TC_STATE_CONNECTED: (void)tc_format_ip(ip, i->ip); at = tc_put(out, at, "Connected. Your address is "); at = tc_put(out, at, ip); at = tc_put(out, at, "."); break;
    default:                 at = tc_put(out, at, tc_error_text(v->error)); break;
    }
    out[at] = '\0';
}

/* "00:11:22:33:44:55" into out (at least 18 bytes). */
TC_FN void tc_format_mac(char *out, const uint8_t mac[6])
{
    static const char hex[] = "0123456789abcdef";
    int k, at = 0;
    for (k = 0; k < 6; k++) {
        out[at++] = hex[mac[k] >> 4];
        out[at++] = hex[mac[k] & 15u];
        if (k < 5)
            out[at++] = ':';
    }
    out[at] = '\0';
}

/* "Never" is not a lease: 0 = "none". "2 h 30 min", "45 min", "30 s". out: at least 24 bytes. */
TC_FN void tc_format_lease(char *out, uint32_t seconds)
{
    size_t at = 0;
    uint32_t h = seconds / 3600u, m = (seconds / 60u) % 60u;
    if (seconds == 0u) { (void)tc_put(out, 0, "none"); out[4] = '\0'; return; }
    if (h) { at = tc_put_dec(out, at, h); at = tc_put(out, at, " h"); if (m) { out[at++] = ' '; } }
    if (m) { at = tc_put_dec(out, at, m); at = tc_put(out, at, " min"); }
    if (!h && !m) { at = tc_put_dec(out, at, seconds); at = tc_put(out, at, " s"); }
    out[at] = '\0';
}

/* ------------------------------------------------------------------------------------------- connect and disconnect */
/* The guest supplies these (one program, one stack): every call returns 0 or a TC_E_x. */
typedef struct TcBackend {
    void *ctx;
    int (*ports)(void *ctx);                                            /* number of Ethernet ports that work (0: none, TC_E_NO_ETHERNET; negative: NOT KNOWN YET, the first reply is not in: Connect goes on, the start wait TC_START_WAIT_S bounds it) */
    int (*switch_on)(void *ctx, const TcSettings *s);                   /* link the lower streams, IFACE_UP(DHCP) or SET_ADDR + IFACE_UP */
    int (*switch_off)(void *ctx);                                       /* IFACE_DOWN, unlink */
    int (*get)(void *ctx, TcInfo *info);                                /* IFACE_GET; info->have = 0 when the stack is not running */
} TcBackend;

typedef struct TcSession {
    int      on;                            /* the user switched it on and it was accepted */
    int      busy;                          /* a call is running (the guest is single threaded; a second Apply while busy is refused) */
    uint32_t t_on;                          /* seconds clock at switch-on */
    int      seen;                          /* since the switch-on the holder / stack was seen up at least once (tc_poll sets it): tells 'never came up' from 'went away' */
} TcSession;

/* Apply with "Connect via: Ethernet": check, start. Nothing is sent when a check fails. */
TC_FN int tc_connect(const TcBackend *b, TcSession *ses, const TcSettings *s, uint32_t now_s)
{
    int e;
    if (ses->busy)
        return TC_E_BUSY;
    if (s->connect != TC_CONNECT_ETHERNET)
        return TC_OK;                                                   /* "Off" is not a connection */
    if (ses->on)
        return TC_OK;
    { TcInfo cur;                                                       /* a holder that is already there (started at start-up, or by a click a moment ago) is never started a second time */
      cur.have = 0; cur.on = 0; cur.holder_state = 0u;
      if (b->get(b->ctx, &cur) == 0 && cur.have && (cur.on || cur.holder_state == TC_HS_STARTING || cur.holder_state == TC_HS_RUNNING || cur.holder_state == TC_HS_SLEEPING)) {
          ses->on = 1; ses->t_on = now_s; ses->seen = 1;
          return TC_OK;
      } }
    e = tc_validate(s);
    if (e != TC_OK)
        return e;
    if (b->ports(b->ctx) == 0)
        return TC_E_NO_ETHERNET;                                        /* only a real 'none'; negative = not known yet: go on */
    ses->busy = 1;
    e = b->switch_on(b->ctx, s);
    ses->busy = 0;
    if (e != TC_OK)
        return e;
    ses->on = 1;
    ses->t_on = now_s;
    ses->seen = 0;
    return TC_OK;
}

TC_FN int tc_disconnect(const TcBackend *b, TcSession *ses)
{
    int e;
    if (ses->busy)
        return TC_E_BUSY;
    if (!ses->on)
        return TC_OK;
    ses->busy = 1;
    e = b->switch_off(b->ctx);
    ses->busy = 0;
    if (e != TC_OK)
        return TC_E_STOP;
    ses->on = 0;
    return TC_OK;
}

/* A change of the settings while on: the panel disconnects, then connects again (the stack takes a new address only from down). */
TC_FN int tc_reapply(const TcBackend *b, TcSession *ses, const TcSettings *s, uint32_t now_s)
{
    int e = tc_validate(s);
    if (e != TC_OK)
        return e;                                                       /* a bad entry leaves the running connection alone */
    e = tc_disconnect(b, ses);
    if (e != TC_OK)
        return e;
    return tc_connect(b, ses, s, now_s);
}

/* The panel saw TC_E_STOPPED: forget that it was on, so tc_connect starts it again (the holder is started by the panel through the backend's switch_on). */
TC_FN void tc_mark_stopped(TcSession *ses) { ses->on = 0; }

/* The poll the panel runs every second or two. */
TC_FN void tc_poll(const TcBackend *b, TcSession *ses, const TcSettings *s, uint32_t now_s, TcInfo *info, TcView *v)
{
    info->have = 0;
    info->holder_state = 0u; info->holder_error = 0u;
    if (b->get(b->ctx, info) != 0)                                       /* always asked, also before the panel itself switched anything on */
        info->have = 0;
    if (info->have && (info->on || info->holder_state == TC_HS_STARTING || info->holder_state == TC_HS_RUNNING || info->holder_state == TC_HS_SLEEPING)) ses->seen = 1;
    tc_view_seen(s, info, ses->on, now_s - ses->t_on, ses->seen, v);
}

#endif
