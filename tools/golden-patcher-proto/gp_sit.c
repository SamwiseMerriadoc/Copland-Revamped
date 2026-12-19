/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * gp_sit.c — the patcher's own reader for classic StuffIt archives (see gp_sit.h).
 *
 * The archive: a 22-byte header ("SIT!", the number of top-level entries, the archive's length,
 * "rLau", a version), then one 112-byte header per entry, each followed by the entry's resource
 * fork and data fork as stored. Entry header: 0 resource-fork method, 1 data-fork method, 2 name
 * length, 3..65 name (Mac OS Roman), 66 type, 70 creator, 74 Finder flags, 76/80 creation and
 * modification dates, 84/88 resource/data length, 92/96 their stored lengths, 100/102 their
 * CRC-16, 110 the header's own CRC-16 over bytes 0..109. Method 32 opens a folder and 33 closes
 * it; 0x10 marks an encrypted fork. The CRC-16 is the ARC form (reflected polynomial 0xA001,
 * starting at 0).
 *
 * Method 13 ("LZ+Huffman"): a first byte whose high nibble picks the codes (0: the codes follow,
 * described with a fixed 37-symbol code; 1..5: one of five built-in sets), then a bit stream read
 * least-significant bit first. One 321-symbol code gives literals (0..255), match lengths and the
 * end; after a match the second code is used instead of the first; a third code gives the bit
 * length of the match offset. Window: 64 KiB.
 *
 * The built-in code lengths and the 37-symbol code are format constants, taken unchanged (by a
 * script, not by hand) from The Unarchiver's library XADMaster, file XADStuffIt13Handle.m at
 * commit 1da801b (Copyright (c) 2017-present, MacPaw Way Ltd.; LGPL-2.1-or-later, which allows
 * their use under the GPL), with the owner's approval (2026-12-19). The decoder is this project's.
 */
#include "gp_sit.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- method-13 format constants, copied by a script from XADStuffIt13Handle.m (commit 1da801b);
 *      see the header comment ---- */

/* the 37-symbol code that describes carried codes: the code (first bit read in bit 0), its length */
static const uint16_t META_CODE[37] = {
    0x5d8, 0x058, 0x040, 0x0c0, 0x000, 0x078, 0x02b, 0x014, 0x00c, 0x01c, 0x01b, 0x00b,
    0x010, 0x020, 0x038, 0x018, 0x0d8, 0xbd8, 0x180, 0x680, 0x380, 0xf80, 0x780, 0x480,
    0x080, 0x280, 0x3d8, 0xfd8, 0x7d8, 0x9d8, 0x1d8, 0x004, 0x001, 0x002, 0x007, 0x003,
    0x008,
};
static const int META_LEN[37] = {
    11, 8, 8, 8, 8, 7, 6, 5, 5, 5, 5, 6, 5, 6, 7, 7, 9, 12, 10, 11, 11, 12, 12, 11,
    11, 11, 12, 12, 12, 12, 12, 5, 2, 2, 3, 4, 5,
};

/* the five built-in sets: number of offset symbols, then code lengths */
static const int OFFSET_SIZE[5] = {11, 13, 14, 11, 11};
static const int FIRST_LEN[5][321] = {
    { /* set 1 */
        4, 5, 7, 8, 8, 9, 9, 9, 9, 7, 9, 9, 9, 8, 9, 9, 9, 9, 9, 9, 9, 9, 9, 10,
        9, 9, 10, 10, 9, 10, 9, 9, 5, 9, 9, 9, 9, 10, 9, 9, 9, 9, 9, 9, 9, 9, 7, 9,
        9, 8, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 8, 9, 9, 8, 8, 9, 9,
        9, 9, 9, 9, 9, 7, 8, 9, 7, 9, 9, 7, 7, 9, 9, 9, 9, 10, 9, 10, 10, 10, 9, 9,
        9, 5, 9, 8, 7, 5, 9, 8, 8, 7, 9, 9, 8, 8, 5, 5, 7, 10, 5, 8, 5, 8, 9, 9,
        9, 9, 9, 10, 9, 9, 10, 9, 9, 10, 10, 10, 10, 10, 10, 10, 9, 10, 10, 10, 10, 10, 10, 10,
        9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 9, 10, 10, 10, 10, 10, 10, 10,
        9, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 9, 10, 10, 10, 10, 10,
        9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10,
        10, 10, 10, 10, 10, 10, 10, 10, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 9, 9, 10, 10,
        9, 10, 10, 10, 10, 10, 10, 10, 9, 10, 10, 10, 9, 10, 9, 5, 6, 5, 5, 8, 9, 9, 9, 9,
        9, 9, 10, 10, 10, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10,
        10, 10, 10, 9, 10, 9, 9, 9, 10, 9, 10, 9, 10, 9, 10, 9, 10, 10, 10, 9, 10, 9, 10, 10,
        9, 9, 9, 6, 9, 9, 10, 9, 5,
    },
    { /* set 2 */
        4, 7, 7, 8, 7, 8, 8, 8, 8, 7, 8, 7, 8, 7, 9, 8, 8, 8, 9, 9, 9, 9, 10, 10,
        9, 10, 10, 10, 10, 10, 9, 9, 5, 9, 8, 9, 9, 11, 10, 9, 8, 9, 9, 9, 8, 9, 7, 8,
        8, 8, 9, 9, 9, 9, 9, 10, 9, 9, 9, 10, 9, 9, 10, 9, 8, 8, 7, 7, 7, 8, 8, 9,
        8, 8, 9, 9, 8, 8, 7, 8, 7, 10, 8, 7, 7, 9, 9, 9, 9, 10, 10, 11, 11, 11, 10, 9,
        8, 6, 8, 7, 7, 5, 7, 7, 7, 6, 9, 8, 6, 7, 6, 6, 7, 9, 6, 6, 6, 7, 8, 8,
        8, 8, 9, 10, 9, 10, 9, 9, 8, 9, 10, 10, 9, 10, 10, 9, 9, 10, 10, 10, 10, 10, 10, 10,
        9, 10, 10, 11, 10, 10, 10, 10, 10, 10, 10, 11, 10, 11, 10, 10, 9, 11, 10, 10, 10, 10, 10, 10,
        9, 9, 10, 11, 10, 11, 10, 11, 10, 12, 10, 11, 10, 12, 11, 12, 10, 12, 10, 11, 10, 11, 11, 11,
        9, 10, 11, 11, 11, 12, 12, 10, 10, 10, 11, 11, 10, 11, 10, 10, 9, 11, 10, 11, 10, 11, 11, 11,
        10, 11, 11, 12, 11, 11, 10, 10, 10, 11, 10, 10, 11, 11, 12, 10, 10, 11, 11, 12, 11, 11, 10, 11,
        9, 12, 10, 11, 11, 11, 10, 11, 10, 11, 10, 11, 9, 10, 9, 7, 3, 5, 6, 6, 7, 7, 8, 8,
        8, 9, 9, 9, 11, 10, 10, 10, 12, 13, 11, 12, 12, 11, 13, 12, 12, 11, 12, 12, 13, 12, 14, 13,
        14, 13, 15, 13, 14, 15, 15, 14, 13, 15, 15, 14, 15, 14, 15, 15, 14, 15, 13, 13, 14, 15, 15, 14,
        14, 16, 16, 15, 15, 15, 12, 15, 10,
    },
    { /* set 3 */
        6, 6, 6, 6, 6, 9, 8, 8, 4, 9, 8, 9, 8, 9, 9, 9, 8, 9, 9, 10, 8, 10, 10, 10,
        9, 10, 10, 10, 9, 10, 10, 9, 9, 9, 8, 10, 9, 10, 9, 10, 9, 10, 9, 10, 9, 9, 8, 9,
        8, 9, 9, 9, 10, 10, 10, 10, 9, 9, 9, 10, 9, 10, 9, 9, 7, 8, 8, 9, 8, 9, 9, 9,
        8, 9, 9, 10, 9, 9, 8, 9, 8, 9, 8, 8, 8, 9, 9, 9, 9, 9, 10, 10, 10, 10, 10, 9,
        8, 8, 9, 8, 9, 7, 8, 8, 9, 8, 10, 10, 8, 9, 8, 8, 8, 10, 8, 8, 8, 8, 9, 9,
        9, 9, 10, 10, 10, 10, 10, 9, 7, 9, 9, 10, 10, 10, 10, 10, 9, 10, 10, 10, 10, 10, 10, 9,
        9, 10, 10, 10, 10, 10, 10, 10, 10, 9, 10, 10, 10, 10, 10, 10, 9, 10, 10, 10, 10, 10, 10, 10,
        9, 9, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 9, 10, 10, 10, 10, 9,
        8, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 9, 10, 10, 10, 9, 10, 10, 10, 10, 10, 10, 10,
        10, 10, 10, 10, 10, 10, 10, 9, 9, 10, 10, 10, 10, 10, 10, 9, 10, 10, 10, 10, 10, 10, 9, 9,
        9, 10, 10, 10, 10, 10, 10, 9, 9, 10, 9, 9, 8, 9, 8, 9, 4, 6, 6, 6, 7, 8, 8, 9,
        9, 10, 10, 10, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 7, 10,
        10, 10, 7, 10, 10, 7, 7, 7, 7, 7, 6, 7, 10, 7, 7, 10, 7, 7, 7, 6, 7, 6, 6, 7,
        7, 6, 6, 9, 6, 9, 10, 6, 10,
    },
    { /* set 4 */
        2, 6, 6, 7, 7, 8, 7, 8, 7, 8, 8, 9, 8, 9, 9, 9, 8, 8, 9, 9, 9, 10, 10, 9,
        8, 10, 9, 10, 9, 10, 9, 9, 6, 9, 8, 9, 9, 10, 9, 9, 9, 10, 9, 9, 9, 9, 8, 8,
        8, 8, 8, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 10, 10, 9, 7, 7, 8, 8, 8, 8, 9, 9,
        7, 8, 9, 10, 8, 8, 7, 8, 8, 10, 8, 8, 8, 9, 8, 9, 9, 10, 9, 11, 10, 11, 9, 9,
        8, 7, 9, 8, 8, 6, 8, 8, 8, 7, 10, 9, 7, 8, 7, 7, 8, 10, 7, 7, 7, 8, 9, 9,
        9, 9, 10, 11, 9, 11, 10, 9, 7, 9, 10, 10, 10, 11, 11, 10, 10, 11, 10, 10, 10, 11, 11, 10,
        9, 10, 10, 11, 10, 11, 10, 11, 10, 10, 10, 11, 10, 11, 10, 10, 9, 10, 10, 11, 10, 10, 10, 10,
        9, 10, 10, 10, 10, 11, 10, 11, 10, 11, 10, 11, 11, 11, 10, 12, 10, 11, 10, 11, 10, 11, 11, 10,
        8, 10, 10, 11, 10, 11, 11, 11, 10, 11, 10, 11, 10, 11, 11, 11, 9, 10, 11, 11, 10, 11, 11, 11,
        10, 11, 11, 11, 10, 10, 10, 10, 10, 11, 10, 10, 11, 11, 10, 10, 9, 11, 10, 10, 11, 11, 10, 10,
        10, 11, 10, 10, 10, 10, 10, 10, 9, 11, 10, 10, 8, 10, 8, 6, 5, 6, 6, 7, 7, 8, 8, 8,
        9, 10, 11, 10, 10, 11, 11, 12, 12, 10, 11, 12, 12, 12, 12, 13, 13, 13, 13, 13, 12, 13, 13, 15,
        14, 12, 14, 15, 16, 12, 12, 13, 15, 14, 16, 15, 17, 18, 15, 17, 16, 15, 15, 15, 15, 13, 13, 10,
        14, 12, 13, 17, 17, 18, 10, 17, 4,
    },
    { /* set 5 */
        7, 9, 9, 9, 9, 9, 9, 9, 9, 8, 9, 9, 9, 7, 9, 9, 9, 9, 9, 9, 9, 9, 9, 10,
        9, 10, 9, 10, 9, 10, 9, 9, 5, 9, 7, 9, 9, 9, 9, 9, 7, 7, 7, 9, 7, 7, 8, 7,
        8, 8, 7, 7, 9, 9, 9, 9, 7, 7, 7, 9, 9, 9, 9, 9, 9, 7, 9, 7, 7, 7, 7, 9,
        9, 7, 9, 9, 7, 7, 7, 7, 7, 9, 7, 8, 7, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9,
        9, 7, 8, 7, 7, 7, 8, 8, 6, 7, 9, 7, 7, 8, 7, 5, 6, 9, 5, 7, 5, 6, 7, 7,
        9, 8, 9, 9, 9, 9, 9, 9, 9, 9, 10, 9, 10, 10, 10, 9, 9, 10, 10, 10, 10, 10, 10, 10,
        9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 9, 10, 10, 10, 9, 10, 10, 10, 9, 9, 10, 9,
        9, 9, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10,
        9, 10, 10, 10, 9, 10, 10, 10, 9, 9, 9, 10, 10, 10, 10, 10, 9, 10, 9, 10, 10, 9, 10, 10,
        9, 10, 10, 10, 10, 10, 10, 10, 9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10,
        9, 10, 10, 10, 10, 10, 10, 10, 9, 10, 9, 10, 9, 10, 10, 9, 5, 6, 8, 8, 7, 7, 7, 9,
        9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9, 9,
        9, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10, 10,
        9, 10, 10, 5, 10, 8, 9, 8, 9,
    },
};
static const int SECOND_LEN[5][321] = {
    { /* set 1 */
        4, 5, 6, 6, 7, 7, 6, 7, 7, 7, 6, 8, 7, 8, 8, 8, 8, 9, 6, 9, 8, 9, 8, 9,
        9, 9, 8, 10, 5, 9, 7, 9, 6, 9, 8, 10, 9, 10, 8, 8, 9, 9, 7, 9, 8, 9, 8, 9,
        8, 8, 6, 9, 9, 8, 8, 9, 9, 10, 8, 9, 9, 10, 8, 10, 8, 8, 8, 8, 8, 9, 7, 10,
        6, 9, 9, 11, 7, 8, 8, 9, 8, 10, 7, 8, 6, 9, 10, 9, 9, 10, 8, 11, 9, 11, 9, 10,
        9, 8, 9, 8, 8, 8, 8, 10, 9, 9, 10, 10, 8, 9, 8, 8, 8, 11, 9, 8, 8, 9, 9, 10,
        8, 11, 10, 10, 8, 10, 9, 10, 8, 9, 9, 11, 9, 11, 9, 10, 10, 11, 10, 12, 9, 12, 10, 11,
        10, 11, 9, 10, 10, 11, 10, 11, 10, 11, 10, 11, 10, 10, 10, 9, 9, 9, 8, 7, 6, 8, 11, 11,
        9, 12, 10, 12, 9, 11, 11, 11, 10, 12, 11, 11, 10, 12, 10, 11, 10, 10, 10, 11, 10, 11, 11, 11,
        9, 12, 10, 12, 11, 12, 10, 11, 10, 12, 11, 12, 11, 12, 11, 12, 10, 12, 11, 12, 11, 11, 10, 12,
        10, 11, 10, 12, 10, 12, 10, 12, 10, 11, 11, 11, 10, 11, 11, 11, 10, 12, 11, 12, 10, 10, 11, 11,
        9, 12, 11, 12, 10, 11, 10, 12, 10, 11, 10, 12, 10, 11, 10, 7, 5, 4, 6, 6, 7, 7, 7, 8,
        8, 7, 7, 6, 8, 6, 7, 7, 9, 8, 9, 9, 10, 11, 11, 11, 12, 11, 10, 11, 12, 11, 12, 11,
        12, 12, 12, 12, 11, 12, 12, 11, 12, 11, 12, 11, 13, 11, 12, 10, 13, 10, 14, 14, 13, 14, 15, 14,
        16, 15, 15, 18, 18, 18, 9, 18, 8,
    },
    { /* set 2 */
        5, 6, 6, 6, 6, 7, 7, 7, 7, 7, 7, 8, 7, 8, 7, 7, 7, 8, 8, 8, 8, 9, 8, 9,
        8, 9, 9, 9, 7, 9, 8, 8, 6, 9, 8, 9, 8, 9, 8, 9, 8, 9, 8, 9, 8, 9, 8, 8,
        8, 8, 8, 9, 8, 9, 8, 9, 9, 10, 8, 10, 8, 9, 9, 8, 8, 8, 7, 8, 8, 9, 8, 9,
        7, 9, 8, 10, 8, 9, 8, 9, 8, 9, 8, 8, 8, 9, 9, 9, 9, 10, 9, 11, 9, 10, 9, 10,
        8, 8, 8, 9, 8, 8, 8, 9, 9, 8, 9, 10, 8, 9, 8, 8, 8, 11, 8, 7, 8, 9, 9, 9,
        9, 10, 9, 10, 9, 10, 9, 8, 8, 9, 9, 10, 9, 10, 9, 10, 8, 10, 9, 10, 9, 11, 10, 11,
        9, 11, 10, 10, 10, 11, 9, 11, 9, 10, 9, 11, 9, 11, 10, 10, 9, 10, 9, 9, 8, 10, 9, 11,
        9, 9, 9, 11, 10, 11, 9, 11, 9, 11, 9, 11, 10, 11, 10, 11, 10, 11, 9, 10, 10, 11, 10, 10,
        8, 10, 9, 10, 10, 11, 9, 11, 9, 10, 10, 11, 9, 10, 10, 9, 9, 10, 9, 10, 9, 10, 9, 10,
        9, 11, 9, 11, 10, 10, 9, 10, 9, 11, 9, 11, 9, 11, 9, 10, 9, 11, 9, 11, 9, 11, 9, 10,
        8, 11, 9, 10, 9, 10, 9, 10, 8, 10, 8, 9, 8, 9, 8, 7, 4, 4, 5, 6, 6, 6, 7, 7,
        7, 7, 8, 8, 8, 7, 8, 8, 9, 9, 10, 10, 10, 10, 10, 10, 11, 11, 10, 10, 12, 11, 11, 12,
        12, 11, 12, 12, 11, 12, 12, 12, 12, 12, 12, 11, 12, 11, 13, 12, 13, 12, 13, 14, 14, 14, 15, 13,
        14, 13, 14, 18, 18, 17, 7, 16, 9,
    },
    { /* set 3 */
        5, 6, 6, 6, 6, 7, 7, 7, 6, 8, 7, 8, 7, 9, 8, 8, 7, 7, 8, 9, 9, 9, 9, 10,
        8, 9, 9, 10, 8, 10, 9, 8, 6, 10, 8, 10, 8, 10, 9, 9, 9, 9, 9, 10, 9, 9, 8, 9,
        8, 9, 8, 9, 9, 10, 9, 10, 9, 9, 8, 10, 9, 11, 10, 8, 8, 8, 8, 9, 7, 9, 9, 10,
        8, 9, 8, 11, 9, 10, 9, 10, 8, 9, 9, 9, 9, 8, 9, 9, 10, 10, 10, 12, 10, 11, 10, 10,
        8, 9, 9, 9, 8, 9, 8, 8, 10, 9, 10, 11, 8, 10, 9, 9, 8, 12, 8, 9, 9, 9, 9, 8,
        9, 10, 9, 12, 10, 10, 10, 8, 7, 11, 10, 9, 10, 11, 9, 11, 7, 11, 10, 12, 10, 12, 10, 11,
        9, 11, 9, 12, 10, 12, 10, 12, 10, 9, 11, 12, 10, 12, 10, 11, 9, 10, 9, 10, 9, 11, 11, 12,
        9, 10, 8, 12, 11, 12, 9, 12, 10, 12, 10, 13, 10, 12, 10, 12, 10, 12, 10, 9, 10, 12, 10, 9,
        8, 11, 10, 12, 10, 12, 10, 12, 10, 11, 10, 12, 8, 12, 10, 11, 10, 10, 10, 12, 9, 11, 10, 12,
        10, 12, 11, 12, 10, 9, 10, 12, 9, 10, 10, 12, 10, 11, 10, 11, 10, 12, 8, 12, 9, 12, 8, 12,
        8, 11, 10, 11, 10, 11, 9, 10, 8, 10, 9, 9, 8, 9, 8, 7, 4, 3, 5, 5, 6, 5, 6, 6,
        7, 7, 8, 8, 8, 7, 7, 7, 9, 8, 9, 9, 11, 9, 11, 9, 8, 9, 9, 11, 12, 11, 12, 12,
        13, 13, 12, 13, 14, 13, 14, 13, 14, 13, 13, 13, 12, 13, 13, 12, 13, 13, 14, 14, 13, 13, 14, 14,
        14, 14, 15, 18, 17, 18, 8, 16, 10,
    },
    { /* set 4 */
        4, 5, 6, 6, 6, 6, 7, 7, 6, 7, 7, 9, 6, 8, 8, 7, 7, 8, 8, 8, 6, 9, 8, 8,
        7, 9, 8, 9, 8, 9, 8, 9, 6, 9, 8, 9, 8, 10, 9, 9, 8, 10, 8, 10, 8, 9, 8, 9,
        8, 8, 7, 9, 9, 9, 9, 9, 8, 10, 9, 10, 9, 10, 9, 8, 7, 8, 9, 9, 8, 9, 9, 9,
        7, 10, 9, 10, 9, 9, 8, 9, 8, 9, 8, 8, 8, 9, 9, 10, 9, 9, 8, 11, 9, 11, 10, 10,
        8, 8, 10, 8, 8, 9, 9, 9, 10, 9, 10, 11, 9, 9, 9, 9, 8, 9, 8, 8, 8, 10, 10, 9,
        9, 8, 10, 11, 10, 11, 11, 9, 8, 9, 10, 11, 9, 10, 11, 11, 9, 12, 10, 10, 10, 12, 11, 11,
        9, 11, 11, 12, 9, 11, 9, 10, 10, 10, 10, 12, 9, 11, 10, 11, 9, 11, 11, 11, 10, 11, 11, 12,
        9, 10, 10, 12, 11, 11, 10, 11, 9, 11, 10, 11, 10, 11, 9, 11, 11, 9, 8, 11, 10, 11, 11, 10,
        7, 12, 11, 11, 11, 11, 11, 12, 10, 12, 11, 13, 11, 10, 12, 11, 10, 11, 10, 11, 10, 11, 11, 11,
        10, 12, 11, 11, 10, 11, 10, 10, 10, 11, 10, 12, 11, 12, 10, 11, 9, 11, 10, 11, 10, 11, 10, 12,
        9, 11, 11, 11, 9, 11, 10, 10, 9, 11, 10, 10, 9, 10, 9, 7, 4, 5, 5, 5, 6, 6, 7, 6,
        8, 7, 8, 9, 9, 7, 8, 8, 10, 9, 10, 10, 12, 10, 11, 11, 11, 11, 10, 11, 12, 11, 11, 11,
        11, 11, 13, 12, 11, 12, 13, 12, 12, 12, 13, 11, 9, 12, 13, 7, 13, 11, 13, 11, 10, 11, 13, 15,
        15, 12, 14, 15, 15, 15, 6, 15, 5,
    },
    { /* set 5 */
        8, 10, 11, 11, 11, 12, 11, 11, 12, 6, 11, 12, 10, 5, 12, 12, 12, 12, 12, 12, 12, 13, 13, 14,
        13, 13, 12, 13, 12, 13, 12, 15, 4, 10, 7, 9, 11, 11, 10, 9, 6, 7, 8, 9, 6, 7, 6, 7,
        8, 7, 7, 8, 8, 8, 8, 8, 8, 9, 8, 7, 10, 9, 10, 10, 11, 7, 8, 6, 7, 8, 8, 9,
        8, 7, 10, 10, 8, 7, 8, 8, 7, 10, 7, 6, 7, 9, 9, 8, 11, 11, 11, 10, 11, 11, 11, 8,
        11, 6, 7, 6, 6, 6, 6, 8, 7, 6, 10, 9, 6, 7, 6, 6, 7, 10, 6, 5, 6, 7, 7, 7,
        10, 8, 11, 9, 13, 7, 14, 16, 12, 14, 14, 15, 15, 16, 16, 14, 15, 15, 15, 15, 15, 15, 15, 15,
        14, 15, 13, 14, 14, 16, 15, 17, 14, 17, 15, 17, 12, 14, 13, 16, 12, 17, 13, 17, 14, 13, 13, 14,
        14, 12, 13, 15, 15, 14, 15, 17, 14, 17, 15, 14, 15, 16, 12, 16, 15, 14, 15, 16, 15, 16, 17, 17,
        15, 15, 17, 17, 13, 14, 15, 15, 13, 12, 16, 16, 17, 14, 15, 16, 15, 15, 13, 13, 15, 13, 16, 17,
        15, 17, 17, 17, 16, 17, 14, 17, 14, 16, 15, 17, 15, 15, 14, 17, 15, 17, 15, 16, 15, 15, 16, 16,
        14, 17, 17, 15, 15, 16, 15, 17, 15, 14, 16, 16, 16, 16, 16, 12, 4, 4, 5, 5, 6, 6, 6, 7,
        7, 7, 8, 8, 8, 8, 9, 9, 9, 9, 9, 10, 10, 10, 11, 10, 11, 11, 11, 11, 11, 12, 12, 12,
        13, 13, 12, 13, 12, 14, 14, 12, 13, 13, 13, 13, 14, 12, 13, 13, 14, 14, 14, 13, 14, 14, 15, 15,
        13, 15, 13, 17, 17, 17, 9, 17, 7,
    },
};
static const int OFFSET_LEN[5][14] = {
    { /* set 1 */
        5, 6, 3, 3, 3, 3, 3, 3, 3, 4, 6, 0, 0, 0,
    },
    { /* set 2 */
        5, 6, 4, 4, 3, 3, 3, 3, 3, 4, 4, 4, 6, 0,
    },
    { /* set 3 */
        6, 7, 4, 4, 3, 3, 3, 3, 3, 4, 4, 4, 5, 7,
    },
    { /* set 4 */
        3, 6, 5, 4, 2, 3, 3, 3, 4, 4, 6, 0, 0, 0,
    },
    { /* set 5 */
        6, 7, 7, 6, 4, 3, 2, 2, 3, 3, 6, 0, 0, 0,
    },
};

/* ------------------------------------------------------------------------------- small pieces */

static uint32_t be32(const unsigned char *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static unsigned be16(const unsigned char *p) { return (unsigned)p[0] << 8 | p[1]; }

typedef struct {
    uint16_t t[256];
} crc_t;

static void crc_init(crc_t *c)
{
    unsigned i, k;
    for (i = 0; i < 256; i++) {
        unsigned v = i;
        for (k = 0; k < 8; k++)
            v = v & 1 ? (v >> 1) ^ 0xA001u : v >> 1;
        c->t[i] = (uint16_t)v;
    }
}

static unsigned crc16(const crc_t *c, const unsigned char *p, size_t n)
{
    unsigned v = 0;
    while (n--)
        v = (v >> 8) ^ c->t[(v ^ *p++) & 0xFF];
    return v;
}

/* bits, least-significant first */
typedef struct {
    const unsigned char *p;
    size_t n, pos; /* bytes; position in bits */
    int over;      /* a read went past the end */
} bits_t;

static unsigned bit1(bits_t *b)
{
    size_t i = b->pos >> 3;
    unsigned v;
    if (i >= b->n) {
        b->over = 1;
        return 0;
    }
    v = (unsigned)(b->p[i] >> (b->pos & 7)) & 1u;
    b->pos++;
    return v;
}

static unsigned bitsn(bits_t *b, int k) /* the first bit read is bit 0 */
{
    unsigned v = 0;
    int i;
    for (i = 0; i < k; i++)
        v |= bit1(b) << i;
    return v;
}

/* --------------------------------------------------------------------------------- prefix codes */

enum { NSYM = 321, MAXLEN = 32, NODES = NSYM * MAXLEN + 1 };

/* a binary tree walked one bit at a time: 0 no branch, > 0 a node, < 0 the leaf -(symbol + 1) */
typedef struct {
    int16_t t[NODES][2];
    int nodes;
} code_t;

static void code_clear(code_t *c)
{
    c->t[0][0] = c->t[0][1] = 0;
    c->nodes = 1;
}

/* bits: the code in reading order (its first bit in bit 0) */
static int code_add(code_t *c, int sym, uint32_t bits, int len)
{
    int node = 0, i;
    for (i = 0; i < len; i++) {
        int16_t *slot = &c->t[node][(bits >> i) & 1u];
        if (i == len - 1) {
            if (*slot != 0)
                return -1; /* the code is taken, or it is the start of a longer one */
            *slot = (int16_t)-(sym + 1);
        } else {
            if (*slot < 0)
                return -1; /* a shorter code is its start */
            if (*slot == 0) {
                if (c->nodes >= NODES)
                    return -1;
                *slot = (int16_t)c->nodes;
                c->t[c->nodes][0] = c->t[c->nodes][1] = 0;
                c->nodes++;
            }
            node = *slot;
        }
    }
    return 0;
}

/* canonical codes from lengths: the shortest code is all zeros, codes of one length follow the
 * symbol order, and a code's most significant bit is read first. Lengths of 0 or less: unused. */
static int code_from_lengths(code_t *c, const int *len, int nsym)
{
    uint64_t code = 0;
    int l, s, minl = MAXLEN + 1, maxl = 0;
    code_clear(c);
    for (s = 0; s < nsym; s++) {
        if (len[s] > MAXLEN)
            return -1;
        if (len[s] > 0) {
            if (len[s] < minl)
                minl = len[s];
            if (len[s] > maxl)
                maxl = len[s];
        }
    }
    for (l = minl; l <= maxl; l++) {
        for (s = 0; s < nsym; s++) {
            uint32_t rev = 0;
            int k;
            if (len[s] != l)
                continue;
            if (code >> l)
                return -1; /* more codes than this length allows */
            for (k = 0; k < l; k++)
                if ((code >> (l - 1 - k)) & 1u)
                    rev |= 1u << k;
            if (code_add(c, s, rev, l) != 0)
                return -1;
            code++;
        }
        code <<= 1;
    }
    return 0;
}

static int code_sym(const code_t *c, bits_t *b)
{
    int node = 0, k;
    for (k = 0; k <= MAXLEN; k++) {
        int v = c->t[node][bit1(b)];
        if (b->over)
            return -1;
        if (v < 0)
            return -v - 1;
        if (v == 0)
            return -1;
        node = v;
    }
    return -1;
}

/* ----------------------------------------------------------------------------------- method 13 */

enum { MAXDEPTH = 32 };

typedef struct {
    code_t meta, first, second, offset;
    crc_t crc;
    char names[MAXDEPTH + 1][64]; /* the current path, one name per folder level */
} ctx_t;

/* a code carried in the stream, described with the 37-symbol code */
static int parse_code(ctx_t *x, code_t *c, int n, bits_t *b)
{
    int len[NSYM + 80]; /* room for a repeat that runs past the end, which is then left unused */
    int i, k, length = 0, v;
    for (i = 0; i < n; i++) {
        v = code_sym(&x->meta, b);
        if (v < 0)
            return -1;
        switch (v) {
        case 31: length = -1; break;
        case 32: length++; break;
        case 33: length--; break;
        case 34:
            if (bit1(b))
                len[i++] = length;
            break;
        case 35:
            for (k = (int)bitsn(b, 3) + 2; k > 0 && i < NSYM + 79; k--)
                len[i++] = length;
            break;
        case 36:
            for (k = (int)bitsn(b, 6) + 10; k > 0 && i < NSYM + 79; k--)
                len[i++] = length;
            break;
        default: length = v + 1; break;
        }
        if (i >= NSYM + 79 || b->over)
            return -1;
        len[i] = length;
    }
    return code_from_lengths(c, len, n);
}

static int unsit13(ctx_t *x, const unsigned char *in, size_t inlen, unsigned char *out, size_t outlen)
{
    bits_t b;
    const code_t *first = &x->first, *second = &x->second, *cur;
    size_t o = 0;
    int kind;
    if (outlen == 0)
        return 0;
    if (inlen < 1)
        return -1;
    kind = in[0] >> 4;
    b.p = in + 1;
    b.n = inlen - 1;
    b.pos = 0;
    b.over = 0;
    if (kind == 0) {
        if (parse_code(x, &x->first, NSYM, &b) != 0)
            return -1;
        if (in[0] & 0x08)
            second = first;
        else if (parse_code(x, &x->second, NSYM, &b) != 0)
            return -1;
        if (parse_code(x, &x->offset, (in[0] & 0x07) + 10, &b) != 0)
            return -1;
    } else if (kind <= 5) {
        if (code_from_lengths(&x->first, FIRST_LEN[kind - 1], NSYM) != 0 ||
            code_from_lengths(&x->second, SECOND_LEN[kind - 1], NSYM) != 0 ||
            code_from_lengths(&x->offset, OFFSET_LEN[kind - 1], OFFSET_SIZE[kind - 1]) != 0)
            return -1;
    } else {
        return -1;
    }
    cur = first;
    while (o < outlen) {
        int s = code_sym(cur, &b), bl;
        size_t len, off;
        if (s < 0)
            return -1;
        if (s < 0x100) {
            out[o++] = (unsigned char)s;
            cur = first;
            continue;
        }
        cur = second;
        if (s < 0x13e)
            len = (size_t)(s - 0x100 + 3);
        else if (s == 0x13e)
            len = bitsn(&b, 10) + 65;
        else if (s == 0x13f)
            len = bitsn(&b, 15) + 65;
        else
            break; /* the end */
        bl = code_sym(&x->offset, &b);
        if (bl < 0)
            return -1;
        off = bl == 0 ? 1 : bl == 1 ? 2 : ((size_t)1 << (bl - 1)) + bitsn(&b, bl - 1) + 1;
        if (b.over)
            return -1;
        for (; len > 0 && o < outlen; len--, o++)
            out[o] = o >= off ? out[o - off] : 0; /* the window starts as zeros */
    }
    return o == outlen ? 0 : -1;
}

/* ------------------------------------------------------------------------------------- archive */

static int fork_read(ctx_t *x, int method, const unsigned char *in, size_t inlen, size_t outlen,
                     unsigned crc, unsigned char **out, char *why, size_t whyn, const char *what)
{
    unsigned char *p;
    *out = NULL;
    if (outlen == 0)
        return 0;
    p = malloc(outlen);
    if (!p) {
        snprintf(why, whyn, "out of memory");
        return -1;
    }
    if (method == 0) {
        if (inlen != outlen) {
            free(p);
            snprintf(why, whyn, "the stored %s has the wrong length", what);
            return -1;
        }
        memcpy(p, in, outlen);
    } else if (method == 13) {
        if (unsit13(x, in, inlen, p, outlen) != 0) {
            free(p);
            snprintf(why, whyn, "the %s cannot be unpacked (damaged data)", what);
            return -1;
        }
    } else {
        free(p);
        snprintf(why, whyn, "the %s uses StuffIt method %d, which this reader does not know", what, method);
        return -1;
    }
    if (crc16(&x->crc, p, outlen) != crc) {
        free(p);
        snprintf(why, whyn, "the %s fails its CRC-16 check", what);
        return -1;
    }
    *out = p;
    return 0;
}

int gp_sit_read(const unsigned char *p, size_t n, gp_sit_cb cb, void *ud, char *why, size_t whyn)
{
    const char *parts[MAXDEPTH + 1];
    char (*names)[64];
    ctx_t *x;
    size_t pos = 22, total;
    int depth = 0, i, rc = -1;

    if (n < 22 || memcmp(p, "SIT!", 4) != 0 || memcmp(p + 10, "rLau", 4) != 0) {
        snprintf(why, whyn, "not a classic StuffIt archive");
        return -1;
    }
    total = be32(p + 6);
    if (total > n || total < 22) {
        snprintf(why, whyn, "the archive is cut short (%zu of %zu bytes)", n, total);
        return -1;
    }
    x = malloc(sizeof *x);
    if (!x) {
        snprintf(why, whyn, "out of memory");
        return -1;
    }
    names = x->names;
    crc_init(&x->crc);
    code_clear(&x->meta);
    for (i = 0; i < 37; i++)
        if (code_add(&x->meta, i, (uint32_t)META_CODE[i], META_LEN[i]) != 0) {
            snprintf(why, whyn, "internal error: the 37-symbol code is not a prefix code");
            goto out;
        }
    for (i = 0; i <= MAXDEPTH; i++)
        parts[i] = names[i];

    while (pos < total) {
        const unsigned char *h = p + pos;
        unsigned rm, dm, nl;
        if (total - pos < 112) {
            snprintf(why, whyn, "an entry header at byte %zu is cut short", pos);
            goto out;
        }
        if (crc16(&x->crc, h, 110) != be16(h + 110)) {
            snprintf(why, whyn, "the entry header at byte %zu fails its CRC-16 check", pos);
            goto out;
        }
        rm = h[0];
        dm = h[1];
        nl = h[2];
        if (rm == 33 || dm == 33) { /* the end of a folder */
            if (depth == 0) {
                snprintf(why, whyn, "a folder ends that never began (byte %zu)", pos);
                goto out;
            }
            depth--;
            pos += 112;
            continue;
        }
        if (nl == 0 || nl > 63 || depth >= MAXDEPTH) {
            snprintf(why, whyn, "the entry header at byte %zu is not valid", pos);
            goto out;
        }
        memcpy(names[depth], h + 3, nl);
        names[depth][nl] = 0;
        if (memchr(names[depth], 0, nl) != NULL) {
            snprintf(why, whyn, "the name at byte %zu holds a NUL", pos);
            goto out;
        }
        if (rm == 32 || dm == 32) { /* a folder */
            gp_sit_entry e;
            memset(&e, 0, sizeof e);
            e.name = parts;
            e.depth = ++depth;
            e.is_dir = 1;
            if ((rc = cb(ud, &e)) != 0)
                goto out_rc;
            rc = -1;
            pos += 112;
            continue;
        }
        {
            uint32_t rl = be32(h + 84), dl = be32(h + 88), rcl = be32(h + 92), dcl = be32(h + 96);
            gp_sit_entry e;
            if ((rm & 0x10) || (dm & 0x10)) {
                snprintf(why, whyn, "\"%s\" is encrypted", names[depth]);
                goto out;
            }
            if ((uint64_t)rcl + dcl > total - pos - 112) {
                snprintf(why, whyn, "\"%s\" runs past the end of the archive", names[depth]);
                goto out;
            }
            memset(&e, 0, sizeof e);
            e.name = parts;
            e.depth = depth + 1;
            if (fork_read(x, (int)(rm & 0x0F), h + 112, rcl, rl, be16(h + 100), &e.rsrc, why, whyn,
                          "resource fork") != 0 ||
                fork_read(x, (int)(dm & 0x0F), h + 112 + rcl, dcl, dl, be16(h + 102), &e.data, why,
                          whyn, "data fork") != 0) {
                size_t k = strlen(why);
                snprintf(why + k, whyn > k ? whyn - k : 0, " in \"%s\"", names[depth]);
                free(e.rsrc);
                goto out;
            }
            e.rsrc_len = rl;
            e.data_len = dl;
            memcpy(e.finfo, h + 66, 10); /* type, creator, Finder flags */
            rc = cb(ud, &e);
            free(e.data);
            free(e.rsrc);
            if (rc != 0)
                goto out_rc;
            rc = -1;
            pos += 112 + (size_t)rcl + dcl;
        }
    }
    if (depth != 0) {
        snprintf(why, whyn, "the archive ends inside a folder");
        goto out;
    }
    rc = 0;
    goto out_rc;
out:
    rc = -1;
out_rc:
    free(x);
    return rc;
}

/* --------------------------------------------------------------------------------- Mac OS Roman */

/* Unicode code points of Mac OS Roman 0x80..0xFF (same table as Python's mac_roman codec). */
const uint16_t gp_macroman_hi[128] = {
    0x00C4, 0x00C5, 0x00C7, 0x00C9, 0x00D1, 0x00D6, 0x00DC, 0x00E1, 0x00E0, 0x00E2, 0x00E4, 0x00E3,
    0x00E5, 0x00E7, 0x00E9, 0x00E8, 0x00EA, 0x00EB, 0x00ED, 0x00EC, 0x00EE, 0x00EF, 0x00F1, 0x00F3,
    0x00F2, 0x00F4, 0x00F6, 0x00F5, 0x00FA, 0x00F9, 0x00FB, 0x00FC, 0x2020, 0x00B0, 0x00A2, 0x00A3,
    0x00A7, 0x2022, 0x00B6, 0x00DF, 0x00AE, 0x00A9, 0x2122, 0x00B4, 0x00A8, 0x2260, 0x00C6, 0x00D8,
    0x221E, 0x00B1, 0x2264, 0x2265, 0x00A5, 0x00B5, 0x2202, 0x2211, 0x220F, 0x03C0, 0x222B, 0x00AA,
    0x00BA, 0x03A9, 0x00E6, 0x00F8, 0x00BF, 0x00A1, 0x00AC, 0x221A, 0x0192, 0x2248, 0x2206, 0x00AB,
    0x00BB, 0x2026, 0x00A0, 0x00C0, 0x00C3, 0x00D5, 0x0152, 0x0153, 0x2013, 0x2014, 0x201C, 0x201D,
    0x2018, 0x2019, 0x00F7, 0x25CA, 0x00FF, 0x0178, 0x2044, 0x20AC, 0x2039, 0x203A, 0xFB01, 0xFB02,
    0x2021, 0x00B7, 0x201A, 0x201E, 0x2030, 0x00C2, 0x00CA, 0x00C1, 0x00CB, 0x00C8, 0x00CD, 0x00CE,
    0x00CF, 0x00CC, 0x00D3, 0x00D4, 0xF8FF, 0x00D2, 0x00DA, 0x00DB, 0x00D9, 0x0131, 0x02C6, 0x02DC,
    0x00AF, 0x02D8, 0x02D9, 0x02DA, 0x00B8, 0x02DD, 0x02DB, 0x02C7,
};

size_t gp_macroman_to_utf8(const char *in, char *out, size_t outn)
{
    size_t o = 0;
    if (outn == 0)
        return 0;
    for (; *in; in++) {
        unsigned c = (unsigned char)*in, cp = c < 0x80 ? c : gp_macroman_hi[c - 0x80];
        unsigned char u[3];
        size_t k;
        if (cp < 0x80) {
            u[0] = (unsigned char)cp;
            k = 1;
        } else if (cp < 0x800) {
            u[0] = (unsigned char)(0xC0 | cp >> 6);
            u[1] = (unsigned char)(0x80 | (cp & 0x3F));
            k = 2;
        } else {
            u[0] = (unsigned char)(0xE0 | cp >> 12);
            u[1] = (unsigned char)(0x80 | ((cp >> 6) & 0x3F));
            u[2] = (unsigned char)(0x80 | (cp & 0x3F));
            k = 3;
        }
        if (o + k >= outn)
            break;
        memcpy(out + o, u, k);
        o += k;
    }
    out[o] = 0;
    return o;
}
