/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * gp_selfstart.h — what makes a built disk start by itself: nothing on it but Copland, no key held,
 * nothing typed, the machine's settings memory empty.
 *
 *   - our own 'boot' 2 program for Open Firmware Macs, with the start settings behind its code
 *     (the settings table is made here, at patch time);
 *   - two driver partitions after the volume: our own small loader, which the ROM calls, and the
 *     SCSI Manager 4.3 driver of the user's own D11E4 release ('MDVR' 48 of "Drive Setup").
 *
 * Nothing here needs libhfs; gp_core.c puts the parts into the volume.
 */
#ifndef GP_SELFSTART_H
#define GP_SELFSTART_H

#include <stddef.h>
#include <stdint.h>

/* Open Firmware's settings memory has this many bytes for all its strings. */
#define GP_SS_HEAP (0x800 - 0x5C)
/* The two bits of the settings block's flag word that the program writes. */
#define GP_SS_AUTO_BOOT 0x20000000u
#define GP_SS_USE_NVRAMRC 0x01000000u

/* One machine family's settings. A length of -1 leaves that string as it is. */
typedef struct {
    uint32_t mask, value;
    int has_load_base;
    uint32_t load_base;
    const unsigned char *nvramrc;
    long nvramrc_len;
    const unsigned char *boot_command;
    long boot_command_len;
} gp_ss_set;

/* The start script of a ".fs" file as the boot command: lines that begin "\ " are the file's own
 * comments and are dropped, but "\ load-base=0x600000" also sets load-base; the remaining lines are
 * joined with CR, without one at the end. out must hold n bytes. Returns the length. */
size_t gp_ss_forth_text(const unsigned char *in, size_t n, unsigned char *out, int *has_load_base,
                        uint32_t *load_base);

/* The 'boot' 2 resource: the program's code, then the table of the two sets (first the Power Surge
 * Macs', then the beige G3's). *out is from malloc(). -1 with a reason when a set does not fit the
 * settings memory, or when code_n is odd (the program reads the table behind its code with long moves,
 * and a 68000-family processor stops at an odd address). */
int gp_ss_boot2(const unsigned char *code, size_t code_n, const gp_ss_set sets[2], unsigned char **out,
                size_t *outn, char *why, size_t whyn);

/* Whether one of the two tracked programs may go on a disk: 0 when its SHA-256 is the tested one;
 * 1 when it is not but the files are a developer's own checkout (note it); -1 when it is not and
 * they are not (the build must stop: these programs run at start-up, and one writes into the
 * settings memory of a real Mac). */
int gp_ss_check_code(const unsigned char *p, size_t n, const char *sha256, int local_files);

/* pmBootCksum: add each byte, rotate left by one, 16 bits; 0 is stored as 0xFFFF. */
uint16_t gp_ss_boot_checksum(const unsigned char *p, size_t n);

/* Appends the two driver partitions to the disk image and writes the driver map in block 0 and the
 * partition map entries. The image must have no Apple_Driver43 partition yet. loader_at and mdvr_at
 * (may be NULL) get the first block of each. */
int gp_ss_add_drivers(const char *img, const unsigned char *loader, size_t loader_n,
                      const unsigned char *mdvr, size_t mdvr_n, uint32_t *loader_at, uint32_t *mdvr_at,
                      char *why, size_t whyn);

#endif
