/*
 * pc_volume_probe.h: what the first bytes of a disk or partition say. One text for the reader core
 * (source/copland/pcdisk) and for the partitioning plug-ins (BSPCPar, BSPCVolPar), which must not take the
 * core with them: a partition that the plug-ins mark is one the core recognizes.
 *
 * The offsets are fixed, so the callers read once: pcvp_mac and pcvp_fat_boot look at the first 2,048 bytes,
 * pcvp_iso at the 2,048 bytes that begin at byte 32,768.
 */
#ifndef COPLAND_PC_VOLUME_PROBE_H
#define COPLAND_PC_VOLUME_PROBE_H

#include <stdint.h>

enum { PCVP_HEAD_BYTES = 2048, PCVP_ISO_AT = 32768, PCVP_ISO_BYTES = 2048 };

static inline uint32_t pcvp_le16(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static inline uint32_t pcvp_le32(const uint8_t *p)
{
    return pcvp_le16(p) | (pcvp_le16(p + 2) << 16);
}

/* An HFS or HFS Plus volume header: m is the sector at byte 1,024. */
static inline int pcvp_hfs_header(const uint8_t *m)
{
    uint32_t size = ((uint32_t)m[20] << 24) | ((uint32_t)m[21] << 16) | ((uint32_t)m[22] << 8) | m[23];

    if (m[0] == 'H' && (m[1] == '+' || m[1] == 'X'))
        return 1;
    return m[0] == 'B' && m[1] == 'D' && size != 0u && (size % 512u) == 0u;
}

/* A disk of the Mac's own, from its first 2,048 bytes: a driver descriptor, boot blocks, a partition map (of a
 * disk or of a CD) or a volume header. Stricter than the core needs: what this says yes to is left alone. */
static inline int pcvp_mac(const uint8_t *head)
{
    if ((head[0] == 'E' && head[1] == 'R') || (head[0] == 'L' && head[1] == 'K'))
        return 1;
    if (head[512] == 'P' && head[513] == 'M')
        return 1;
    return (head[1024] == 'B' && head[1025] == 'D') || (head[1024] == 'H' && (head[1025] == '+' || head[1025] == 'X'));
}

/* The boot sector of a FAT volume (b: 512 bytes). */
static inline int pcvp_fat_boot(const uint8_t *b)
{
    uint32_t bps = pcvp_le16(b + 11), spc = b[13], reserved = pcvp_le16(b + 14), fats = b[16];
    uint32_t total = pcvp_le16(b + 19), fatsz = pcvp_le16(b + 22);

    if (b[0] != 0xE9 && !(b[0] == 0xEB && b[2] == 0x90))
        return 0;
    if (bps < 512u || bps > 4096u || (bps & (bps - 1u)) != 0u || spc == 0u || (spc & (spc - 1u)) != 0u ||
        reserved == 0u)
        return 0;
    if (fats < 1u || fats > 4u || b[21] < 0xF0)
        return 0;
    if (total == 0u)
        total = pcvp_le32(b + 32);
    if (fatsz == 0u)
        fatsz = pcvp_le32(b + 36);
    return total != 0u && fatsz != 0u;
}

/* A volume descriptor of ISO 9660 (d: the sector at byte 32,768). */
static inline int pcvp_iso(const uint8_t *d)
{
    return d[1] == 'C' && d[2] == 'D' && d[3] == '0' && d[4] == '0' && d[5] == '1' && d[6] == 1;
}

#endif /* COPLAND_PC_VOLUME_PROBE_H */
