/* dhcp_scan.h -- test helper: which DHCP options does an Ethernet frame carry? Returns -1 when the frame is not a DHCP message of a client
 * (IPv4/UDP 68 -> 67), else a bit mask: bit 0 option 12 (host name), bit 1 option 81 (client FQDN), bit 2 option 61 (client id), bit 3 option 60 (vendor class),
 * bit 4 option 77 (user class), bit 5 any option 0xFF terminated cleanly. Owner decision: the computer's name is NEVER sent: bits 0 and 1 must be 0. */
#ifndef DHCP_SCAN_H
#define DHCP_SCAN_H
#include <stdint.h>
static int dhcp_scan_opts(const uint8_t *f, unsigned n)
{
    unsigned hl, o, e;
    int mask = 0;
    if (n < 14u + 20u + 8u + 240u || f[12] != 0x08 || f[13] != 0x00 || f[23] != 17) return -1;
    hl = (unsigned)(f[14] & 15u) * 4u;
    o = 14u + hl;
    if (hl < 20u || o + 8u + 240u > n) return -1;
    if (!(f[o] == 0 && f[o + 1] == 68 && f[o + 2] == 0 && f[o + 3] == 67)) return -1;
    o += 8u;                                            /* BOOTP */
    if (f[o + 236] != 99 || f[o + 237] != 130 || f[o + 238] != 83 || f[o + 239] != 99) return -1;
    for (e = o + 240u; e < n;) {
        unsigned c = f[e];
        if (c == 255u) { mask |= 32; break; }
        if (c == 0u) { e++; continue; }
        if (e + 1u >= n || e + 2u + f[e + 1] > n) break;
        if (c == 12u) mask |= 1;
        else if (c == 81u) mask |= 2;
        else if (c == 61u) mask |= 4;
        else if (c == 60u) mask |= 8;
        else if (c == 77u) mask |= 16;
        e += 2u + f[e + 1];
    }
    return mask;
}
/* option 53 (DHCP message type) of a client DHCP frame: 1 DISCOVER, 3 REQUEST, 7 RELEASE ...; -1 when not a client DHCP frame or no option 53 */
static int dhcp_scan_type(const uint8_t *f, unsigned n)
{
    unsigned hl, o, e;
    if (dhcp_scan_opts(f, n) < 0) return -1;
    hl = (unsigned)(f[14] & 15u) * 4u;
    o = 14u + hl + 8u;
    for (e = o + 240u; e < n;) {
        unsigned c = f[e];
        if (c == 255u) break;
        if (c == 0u) { e++; continue; }
        if (e + 1u >= n || e + 2u + f[e + 1] > n) break;
        if (c == 53u && f[e + 1] == 1u) return (int)f[e + 2];
        e += 2u + f[e + 1];
    }
    return -1;
}
#endif
